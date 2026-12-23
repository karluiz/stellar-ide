// Builds, and the day's work (Nebula). Under the game on the Stage: how to play it (the keys, from
// the game's controls.json or read out of its code), what it said while it ran (errors, frame rate,
// how heavy it is to load), and every build with the photograph Stellar takes of it. A build can be
// looked at again, alone or beside another, noted ("more fun"), and gone back to through Review.
// While the person plays, F8 drops a note at that moment with its photograph, and a run the game
// reports is kept among the playtester's as theirs.
#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include "app.hpp"
#include "controls.hpp"

#include <nlohmann/json.hpp>
#include <raven_web.h>

#include <ctime>

namespace stellar {

namespace fs = std::filesystem;

void paint_no_photo(Rid widget, RPainter* painter, float x, float y, float w, float h, float radius, float scale);

namespace {
// What the game says, sent to Stellar: its errors, and the lines it prints for the studio
// ("stellar:fps …", "stellar:load …", "stellar:run {…}").
constexpr const char* kHears = R"js((function () {
  if (window.__stellarGame) return;
  window.__stellarGame = true;
  var sent = 0;
  function tell(level, message, source, line) {
    if (sent++ > 200 || !window.raven) return;
    try { window.raven.postMessage('stellar-game:' + JSON.stringify({ level: level, message: String(message || '').slice(0, 60000), source: String(source || ''), line: line || 0 })); } catch (error) {}
  }
  addEventListener('error', function (event) { if (!event.target || event.target === window) tell('error', event.message, event.filename, event.lineno); });
  addEventListener('unhandledrejection', function (event) { tell('error', (event.reason && event.reason.message) || event.reason, '', 0); });
  var error = console.error, log = console.log;
  console.error = function () { try { tell('error', Array.prototype.map.call(arguments, function (one) { return one instanceof Error ? one.message : typeof one === 'string' ? one : JSON.stringify(one); }).join(' '), '', 0); } catch (e) {} return error.apply(this, arguments); };
  console.log = function () { try { if (typeof arguments[0] === 'string' && arguments[0].indexOf('stellar:') === 0) { if (arguments[0].indexOf('stellar:run') === 0) own = true, began = 0; tell('log', Array.prototype.join.call(arguments, ' '), '', 0); } } catch (e) {} return log.apply(this, arguments); };
  // A play the game does not report itself is still kept: from the first key to fifteen seconds without
  // one (or the page's end), with the hero's path when the game keeps it where games usually do
  // (window.player, game.player, state.hero…). How it ended is not known, so it is kept as left.
  var own = false, began = 0, last = 0, points = [];
  function hero() {
    var homes = [window, window.game, window.state, window.world, window.scene], names = ['player', 'hero', 'ship', 'avatar'];
    for (var h = 0; h < homes.length; h++) for (var n = 0; n < names.length; n++) {
      try { var one = homes[h] && homes[h][names[n]]; if (one && typeof one.x === 'number' && typeof one.y === 'number') return one; } catch (e) {}
    }
    return null;
  }
  function close() {
    if (!began || own) { began = 0; return; }
    var seconds = (last - began) / 1000;
    began = 0;
    if (seconds >= 3) tell('log', 'stellar:run ' + JSON.stringify({ seconds: Math.round(seconds * 100) / 100, end: 'quit', points: points }), '', 0);
    points = [];
  }
  addEventListener('keydown', function (event) { if (own || event.key === 'F8') return; var now = performance.now(); if (!began) began = now, points = []; last = now; }, true);
  setInterval(function () {
    if (!began) return;
    var now = performance.now(), one = hero();
    if (now - last > 15000) return close();
    if (one && points.length < 4000 && isFinite(one.x) && isFinite(one.y)) points.push([Math.round((now - began) / 10) / 100, Math.round(one.x), Math.round(one.y)]);
  }, 250);
  addEventListener('pagehide', close);
})())js";

std::string ago_words(std::int64_t when) {
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    const auto past = std::max<std::int64_t>(0, now - when);
    if (past < 90) return "just now";
    if (past < 3600) return std::to_string(past / 60) + " min ago";
    if (past < 86400) return std::to_string(past / 3600) + " h ago";
    return std::to_string(past / 86400) + " d ago";
}

#ifndef _WIN32
// A port nobody listens at, asked of the system.
int free_local_port() {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return 0;
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof(at);
    const bool good = bind(fd, reinterpret_cast<sockaddr*>(&at), sizeof(at)) == 0 && getsockname(fd, reinterpret_cast<sockaddr*>(&at), &size) == 0;
    const int port = good ? ntohs(at.sin_port) : 0;
    close(fd);
    return port;
}
#else
int free_local_port() { return 0; }
#endif
} // namespace

void App::setup_stage_web() {
    // The earlier build's page, when it is the one being made: it says only its plays.
    if (Rwidget_is_valid(build_web_) && !build_web_ready_) {
        build_web_ready_ = true;
        Rweb_view_add_start_script(build_web_, kHears);
        Rweb_view_set_message_callback(build_web_, [](Rid, const char* said, void* user) {
            auto& app = *static_cast<App*>(user);
            const std::string words = said ? said : "";
            if (words.size() > 262144 || words.rfind("stellar-game:", 0) != 0) return;
            app.encore_pending_.push_back([&app, rest = words.substr(13)] { app.hear_game(rest, true); });
        }, this);
        return;
    }
    Rweb_view_add_start_script(stage_web_, kHears);
    Rweb_view_add_start_script(stage_web_, runtime_probe_js().c_str());
    Rweb_view_set_message_callback(stage_web_, [](Rid, const char* said, void* user) {
        auto& app = *static_cast<App*>(user);
        const std::string words = said ? said : "";
        if (words.size() > 262144 || words.rfind("stellar-game:", 0) != 0) return;
        app.encore_pending_.push_back([&app, rest = words.substr(13)] { app.hear_game(rest); });
    }, this);
    // F8 while playing drops a note at that moment (pointing at a place keeps its own presses).
    Rweb_view_set_input_callback(stage_web_, [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type == R_EVENT_KEY_DOWN && event->key == R_KEY_F8) { app.encore_pending_.push_back([&app] { app.drop_moment_note(); }); return R_TRUE; }
        return app.stage_pointed(event) ? R_TRUE : R_FALSE;
    }, this);
}

void App::hear_game(const std::string& said, bool earlier) {
    try {
        const auto data = nlohmann::json::parse(said);
        const auto message = data.value("message", std::string());
        if (earlier && message.rfind("stellar:run", 0) != 0) return;   // (its errors are not the game's of today)
        if (!earlier) game_runtime_known_ = true;
        // A play the game reports itself: {"seconds": 41, "end": "won" | "fell" | "quit", "points": [[t, x, y], …]}
        if (message.rfind("stellar:run", 0) == 0) {
            const auto run = nlohmann::json::parse(message.substr(11));
            OwnRun own;
            own.seconds = run.value("seconds", 0.0);
            own.end = run.value("end", std::string("quit"));
            if (run.contains("points") && run["points"].is_array())
                for (const auto& point : run["points"])
                    if (point.is_array() && point.size() >= 3 && point[0].is_number() && point[1].is_number() && point[2].is_number())
                        own.points.push_back({point[0].get<float>(), point[1].get<float>(), point[2].get<float>()});
            own.build = earlier ? build_played_ : builds_.empty() ? 0 : builds_.back().number;
            if (append_own_run(workspace_.root(), own).empty()) set_status("Your play is kept among the playtester's, as yours: " + own.end + " after " + std::to_string(static_cast<int>(own.seconds)) + " s");
            return;
        }
        add_console_line(game_runtime_, data.value("level", std::string()), message, data.value("source", std::string()), data.value("line", 0));
        builds_painted_.clear();
        facts_checked_ = {};
    } catch (const std::exception&) {}
}

// The build on stage gets its photograph once, the first time it is seen whole.
void App::keep_build_photo(const std::uint8_t* rgba, int width, int height) {
    if (stage_played_.empty() || !rgba) return;
    for (const auto& build : builds_) {
        if (build.checkpoint != stage_played_) continue;
        if (!build.photo.empty()) return;
        if (set_build_photo(workspace_.root(), stage_played_, rgba, width, height).empty()) builds_recorded_.clear(), builds_painted_.clear();
        return;
    }
}

// F8 while the game plays: the moment is photographed and kept with how far into the play it was,
// and the line under the game waits for the person's words about it.
void App::drop_moment_note() {
    if (!Rwidget_is_valid(stage_web_)) return;
    const auto root = workspace_.root();
    float x = 0, y = 0, width = 0, height = 0;
    Rwidget_get_rect(stage_web_, &x, &y, &width, &height);
    int wide = 0, high = 0;
    MomentNote note;
    note.when = static_cast<std::int64_t>(std::time(nullptr));
    note.build = builds_.empty() ? 0 : builds_.back().number;
    note.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - stage_loaded_).count();
    if (auto* pixels = Rweb_view_copy_picture(stage_web_, 0.0f, 0.0f, width, height, &wide, &high)) {
        try {
            const auto name = "moment-" + std::to_string(note.when) + ".png";
            fs::create_directories(root / "notes" / "playtests");
            write_file(root / "notes" / "playtests" / name, encode_png(pixels, wide, high));
            note.photo = name;
        } catch (const std::exception&) {}
        Rpixels_free(pixels);
    }
    note.words = "(say what you saw)";
    if (const auto problem = add_moment_note(root, note); !problem.empty()) return set_status(problem);
    Rtext_editor_set_text(id("stage.prompt"), moment_note_prompt(note).c_str());
    Rwidget_focus(id("stage.prompt"));
    set_status("A note at " + std::to_string(static_cast<int>(note.seconds)) + " s into the play, with its photograph · say what you saw and send it to the crew");
}

void App::fill_builds() {
    if (!project_store_.game) return;
    const auto root = workspace_.root();
    // Every run that changed the game is a build: numbered once, oldest first.
    std::string recorded;
    const auto& checkpoints = checkpoint_store_.checkpoints();
    for (const auto& checkpoint : checkpoints) if (!checkpoint.changes.empty()) recorded += checkpoint.id + "|";
    if (recorded != builds_recorded_) {
        builds_recorded_ = recorded;
        const auto known = read_builds(root);
        for (auto it = checkpoints.rbegin(); it != checkpoints.rend(); ++it) {
            if (it->changes.empty()) continue;
            bool there = false;
            for (const auto& build : known) there = there || build.checkpoint == it->id;
            if (there) continue;
            BuildEntry entry;
            entry.checkpoint = it->id;
            entry.when = it->finished_at ? it->finished_at : it->created_at;
            entry.title = it->title;
            entry.files = static_cast<int>(it->changes.size());
            record_build(root, entry);
        }
        builds_ = read_builds(root);
        builds_painted_.clear();
    }
    // How to play: the game's own controls.json, else what its code reads.
    const auto now = std::chrono::steady_clock::now();
    if (now - controls_checked_ > std::chrono::seconds(5)) {
        controls_checked_ = now;
        const auto said = read_controls(root);
        const auto guessed = said.found ? std::vector<GameControl>() : guess_controls(root);
        const auto line = controls_line(said.found ? said.controls : guessed);
        const std::string words = line.empty() ? "How to play is not written down yet: ask the engine engineer for a controls.json"
                                               : "How to play: " + line + (said.found ? "" : " (read from the code)") + " · F8 drops a note while you play";
        if (words != controls_line_) controls_line_ = words, builds_painted_.clear();
    }
    std::string key = std::to_string(build_shown_) + "|" + std::to_string(build_beside_) + "|" + controls_line_ + "|" + runtime_line(game_runtime_) + (game_runtime_known_ ? "k" : "-") + "|" + std::to_string(game_runtime_.errors.size()) + "|" + std::to_string(theme_index_);
    for (const auto& build : builds_) key += "|" + std::to_string(build.number) + build.photo + build.note;
    if (key == builds_painted_) return;
    builds_painted_ = key;

    Rwidget_set_visibility(id("stage.day"), R_VISIBLE);
    Rlabel_set_text(id("stage.howto"), controls_line_.c_str());
    Rwidget_set_tooltip(id("stage.howto"), controls_line_.c_str());
    const auto said = game_runtime_known_ ? runtime_line(game_runtime_) : std::string();   // (nothing is said of a game that has not run here)
    Rlabel_set_text(id("stage.runtime"), said.c_str());
    Rwidget_set_color_role(id("stage.runtime"), R_COLOR_TEXT, game_runtime_.errors.empty() ? R_COLOR_TEXT_DISABLED : R_COLOR_WARNING, 1.0f);
    // An error the game stopped on is a card: what it said, where, and the one thing to do about it.
    Rwidget_set_visibility(id("stage.crash.card"), game_runtime_.errors.empty() ? R_COLLAPSED : R_VISIBLE);
    if (!game_runtime_.errors.empty()) {
        const auto& first = game_runtime_.errors.front();
        const auto more = game_runtime_.errors.size() - 1;
        Rwidget_set_color_role(id("stage.crash.card"), R_COLOR_PANEL, R_COLOR_DANGER, 0.10f);
        Rwidget_set_color_role(id("stage.crash.card"), R_COLOR_BORDER, R_COLOR_DANGER, 0.45f);
        Rimage_set_tint_role(id("stage.crash.sign"), R_COLOR_DANGER, 1.0f);
        Rlabel_set_text(id("stage.crash.words"), ("The game stopped: " + first.message).c_str());
        Rwidget_set_tooltip(id("stage.crash.words"), first.message.c_str());
        const auto where = (first.source.empty() ? std::string("The game did not say where") : first.source + ":" + std::to_string(first.line)) +
            (more > 0 ? " · and " + std::to_string(more) + (more == 1 ? " more error" : " more errors") : "");
        Rlabel_set_text(id("stage.crash.where"), where.c_str());
        Rwidget_set_tooltip(id("stage.runtime"), (first.message + (first.source.empty() ? "" : "\n" + first.source + ":" + std::to_string(first.line))).c_str());
    }

    // The strip: the newest builds first, each its photograph, its number and when.
    const auto strip = id("stage.builds");
    Rwidget_clear_children(strip);
    // Folded until asked for, and open while one of them is being looked at: its line says how many there are.
    const bool unfolded = builds_open_ || build_shown_ || build_beside_;
    Rwidget_set_visibility(strip, builds_.empty() || !unfolded ? R_COLLAPSED : R_VISIBLE);
    const auto fold = id("stage.builds.fold");
    Rwidget_set_visibility(fold, builds_.empty() ? R_COLLAPSED : R_VISIBLE);
    Rbutton_set_text(fold, (builds_.size() == 1 ? std::string("1 build") : std::to_string(builds_.size()) + " builds").c_str());
    if (const auto texture = icon_texture(unfolded ? "chevron" : "chevron-right"); texture != R_INVALID_ID) Rbutton_set_icon(fold, texture, 11.0f);
    Rwidget_set_accessible_name(fold, unfolded ? "Hide the builds" : "Show the builds");
    int shown = unfolded ? 0 : 12;   // (folded: none of them is made)
    for (auto it = builds_.rbegin(); it != builds_.rend() && shown < 12; ++it, ++shown) {
        const auto& build = *it;
        const auto button = Rwidget_add_child(strip, controls::button("", build.number == build_shown_ || build.number == build_beside_ ? controls::Button::Secondary : controls::Button::Quiet));
        Rwidget_set_size(button, 118.0f, 84.0f);
        Rwidget_set_metric(button, R_METRIC_PADDING_X, 4.0f);
        Rwidget_set_metric(button, R_METRIC_PADDING_Y, 4.0f);
        Rwidget_set_metric(button, R_METRIC_CORNER_RADIUS, 10.0f);
        const std::string name = "Build " + std::to_string(build.number) + ", " + ago_words(build.when) + (build.title.empty() ? "" : ": " + build.title) + (build.note.empty() ? "" : ". Your note: " + build.note);
        Rwidget_set_accessible_name(button, name.c_str());
        Rwidget_set_tooltip(button, name.c_str());
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(static_cast<std::uintptr_t>(build.number)));
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const int number = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender)));
            app.encore_pending_.push_back([&app, number] {
                app.build_shown_ = app.build_shown_ == number ? 0 : number;
                app.build_beside_ = 0;
                app.builds_painted_.clear();
                app.stage_checked_ = {};
            });
        }, this);
        const auto inner = Rwidget_add_child(button, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(inner, 3);
        Rwidget_set_hit_testable(inner, R_FALSE);
        const auto photo = build_photo_path(root, build);
        std::error_code error;
        if (!photo.empty() && fs::is_regular_file(photo, error)) {
            auto& texture = build_textures_[photo.string()];
            if (!Rtexture_is_valid(texture)) texture = Rtexture_create_from_file(photo.string().c_str());
            const auto image = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_IMAGE));
            Rimage_set_texture(image, texture);
            Rwidget_set_size(image, 108.0f, 56.0f);
            Rwidget_set_accessible_hidden(image, R_TRUE);
        } else {
            // No photograph: a quiet plate with a picture that is not there, not two words in a box.
            const auto none = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_CUSTOM));
            Rwidget_set_size(none, 108.0f, 56.0f);
            Rwidget_set_hit_testable(none, R_FALSE);
            Rwidget_set_accessible_name(none, "No photograph");
            Rcustom_set_paint_callback(none, [](Rid widget, RPainter* painter, float width, float height, void*) {
                paint_no_photo(widget, painter, 0.0f, 0.0f, width, height, 6.0f, 1.0f);
            }, nullptr);
        }
        const auto under = room_words(inner, "Build " + std::to_string(build.number) + " · " + (build.note.empty() ? ago_words(build.when) : build.note), build.note.empty() ? "muted" : nullptr, 11.0f);
        Rlabel_set_ellipsis(under, R_TRUE);
    }

    Rwidget_set_visibility(id("stage.old"), build_played_ ? R_VISIBLE : R_COLLAPSED);
    if (build_played_) {
        std::string line;
        for (const auto& build : builds_) if (build.number == build_played_) line = build.title;
        Rlabel_set_text(id("stage.old.words"), ((build_played_alone_ ? "Playing build " + std::to_string(build_played_) + " as it was, alone: both asked for the same address, so the game as it is waits"
                                                                    : "Left, build " + std::to_string(build_played_) + " as it was" + (line.empty() ? "" : " (" + line + ")") + " · right, the game as it is now") + " · your game is not changed").c_str());
    }

    // A build looked at again: its photograph over the game, alone or beside another.
    const BuildEntry* one = nullptr;
    const BuildEntry* other = nullptr;
    for (const auto& build : builds_) { if (build.number == build_shown_) one = &build; if (build.number == build_beside_) other = &build; }
    const auto over = id("stage.builds.over");
    Rwidget_set_visibility(over, one ? R_VISIBLE : R_COLLAPSED);
    if (!one) { build_shown_ = build_beside_ = 0; return; }
    Rlabel_set_text(id("stage.builds.title"), (other ? "Build " + std::to_string(one->number) + " beside build " + std::to_string(other->number) : "Build " + std::to_string(one->number) + " · " + ago_words(one->when)).c_str());
    Rlabel_set_text(id("stage.builds.line"), (one->title.empty() ? std::to_string(one->files) + " files changed" : one->title).c_str());
    Rtext_input_set_text(id("stage.builds.note"), one->note.c_str());
    // (the latest is the game on the Stage already; an earlier one plays only when the game has a command)
    Rwidget_set_visibility(id("stage.builds.play"), !builds_.empty() && builds_.back().number != one->number && !project_store_.run.empty() && build_played_ != one->number ? R_VISIBLE : R_COLLAPSED);
    Rbutton_set_text(id("stage.builds.play"), "Play it beside the game");
    Rwidget_set_visibility(id("stage.builds.beside"), !builds_.empty() && builds_.back().number != one->number ? R_VISIBLE : R_COLLAPSED);
    Rbutton_set_text(id("stage.builds.beside"), other ? "Alone" : "Beside the latest");
    Rcustom_set_paint_callback(id("stage.builds.picture"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_builds(widget, painter, width, height);
    }, this);
    Rtext_input_set_committed_callback(id("stage.builds.note"), [](Rid input, const char* text, void* user) {
        auto& app = *static_cast<App*>(user);
        (void)input;
        const std::string words = text ? text : "";
        const int number = app.build_shown_;
        app.encore_pending_.push_back([&app, number, words] {
            const auto problem = set_build_note(app.workspace_.root(), number, words);
            app.set_status(problem.empty() ? "Noted on build " + std::to_string(number) : problem);
            app.builds_ = read_builds(app.workspace_.root());
            app.builds_painted_.clear();
        });
    }, this);
    Rwidget_invalidate(id("stage.builds.picture"));
}

// A build with no photograph: a soft plate and, in its middle, a picture frame with a line through
// it. `scale` is 1 for a thumbnail; the big one draws it above its words.
void paint_no_photo(Rid widget, RPainter* painter, float x, float y, float w, float h, float radius, float scale) {
    float ink[4], line[4];
    Rwidget_get_color(widget, R_COLOR_TEXT, &ink[0], &ink[1], &ink[2], &ink[3]);
    Rwidget_get_color(widget, R_COLOR_BORDER, &line[0], &line[1], &line[2], &line[3]);
    Rdraw_rect(painter, x, y, w, h, radius, ink[0], ink[1], ink[2], 0.035f);
    Rdraw_rect_outline(painter, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, radius, 1.0f, line[0], line[1], line[2], line[3]);
    const float fw = 22.0f * scale, fh = 16.0f * scale, cx = x + w * 0.5f, cy = y + h * 0.5f - (scale > 1.5f ? 22.0f : 0.0f);
    const float left = cx - fw * 0.5f, top = cy - fh * 0.5f, thick = scale > 1.5f ? 1.6f : 1.2f, a = 0.42f;
    Rdraw_rect_outline(painter, left, top, fw, fh, 3.0f * scale, thick, ink[0], ink[1], ink[2], a);
    Rdraw_circle(painter, left + fw * 0.3f, top + fh * 0.34f, 1.6f * scale, ink[0], ink[1], ink[2], a);
    Rdraw_line(painter, left + fw * 0.16f, top + fh * 0.84f, left + fw * 0.46f, top + fh * 0.52f, thick, ink[0], ink[1], ink[2], a);
    Rdraw_line(painter, left + fw * 0.46f, top + fh * 0.52f, left + fw * 0.62f, top + fh * 0.68f, thick, ink[0], ink[1], ink[2], a);
    Rdraw_line(painter, left + fw * 0.62f, top + fh * 0.68f, left + fw * 0.84f, top + fh * 0.46f, thick, ink[0], ink[1], ink[2], a);
    Rdraw_line(painter, left - 2.0f * scale, top + fh + 2.0f * scale, left + fw + 2.0f * scale, top - 2.0f * scale, thick + 0.4f, ink[0], ink[1], ink[2], 0.6f);
}

void App::paint_builds(Rid widget, RPainter* painter, float width, float height) {
    float ink[4];
    Rwidget_get_color(widget, R_COLOR_TEXT, &ink[0], &ink[1], &ink[2], &ink[3]);
    const auto root = workspace_.root();
    const auto draw = [&](int number, float x, float w) {
        const BuildEntry* build = nullptr;
        for (const auto& entry : builds_) if (entry.number == number) build = &entry;
        if (!build) return;
        const auto photo = build_photo_path(root, *build);
        std::error_code error;
        const std::string caption = "Build " + std::to_string(build->number) + (build->note.empty() ? "" : " · " + build->note);
        Rdraw_text(painter, R_INVALID_ID, 12, x, 0, caption.c_str(), ink[0], ink[1], ink[2], 0.8f);
        if (photo.empty() || !fs::is_regular_file(photo, error)) {
            // An empty state like the studio's others: the sign, what is missing, and how to get it.
            paint_no_photo(widget, painter, x, 24.0f, w, height - 24.0f, 12.0f, 2.4f);
            const float middle = 24.0f + (height - 24.0f) * 0.5f;
            const auto centred = [&](Rid font, float size, float y, const std::string& text, float alpha) {
                float wide = 0.0f, high = 0.0f;
                Rfont_measure_text(font, size, text.c_str(), &wide, &high);
                Rdraw_text(painter, font, size, x + std::max(12.0f, (w - wide) * 0.5f), y, text.c_str(), ink[0], ink[1], ink[2], alpha);
            };
            centred(display_font(), 22, middle + 34.0f, "No photograph of build " + std::to_string(build->number), 0.92f);
            if (w > 420.0f) centred(R_INVALID_ID, 13, middle + 68.0f, "It was never open on the Stage. Go back to it and start the game: the Stage takes one.", 0.6f);
            else centred(R_INVALID_ID, 13, middle + 68.0f, "It was never open on the Stage.", 0.6f);
            return;
        }
        auto& texture = build_textures_[photo.string()];
        if (!Rtexture_is_valid(texture)) texture = Rtexture_create_from_file(photo.string().c_str());
        int wide = 0, high = 0;
        Rtexture_get_size(texture, &wide, &high);
        if (wide <= 0 || high <= 0) return;
        const float scale = std::min(w / static_cast<float>(wide), (height - 24) / static_cast<float>(high));
        const float pw = static_cast<float>(wide) * scale, ph = static_cast<float>(high) * scale;
        Rdraw_image_rounded(painter, texture, x + (w - pw) * 0.5f, 24 + (height - 24 - ph) * 0.5f, pw, ph, 10, 1, 1, 1, 1);
    };
    if (build_beside_) {
        const float half = (width - 16) * 0.5f;
        draw(build_shown_, 0, half);
        draw(build_beside_, half + 16, half);
    } else draw(build_shown_, 0, width);
}

// Plays an earlier build (0: none). The game as it was is laid out in a folder of its own and started
// there with the game's own command, asked to answer at another address so it plays beside the game as
// it is. `alone`: that did not work (both asked for one address), so the game as it is stops meanwhile.
void App::play_build(int number, bool alone) {
    const auto root = workspace_.root();
    // Whatever earlier build is up stops first.
    for (auto it = served_.begin(); it != served_.end();) {
        if (!(*it)->project && !build_played_folder_.empty() && (*it)->folder == build_played_folder_) (*it)->process.stop(), it = served_.erase(it);
        else ++it;
    }
    if (!build_played_folder_.empty()) { std::error_code error; fs::remove_all(build_played_folder_, error); }
    const bool was_alone = build_played_ && build_played_alone_;
    build_played_ = 0, build_played_alone_ = false, build_played_checkpoint_.clear(), build_played_folder_.clear(), build_address_.clear();
    stage_checked_ = {};
    const BuildEntry* build = nullptr;
    for (const auto& entry : builds_) if (entry.number == number) build = &entry;
    if (!build || (!builds_.empty() && builds_.back().number == number)) {
        if (was_alone) ++stage_turn_, stage_address_.clear(), start_game();   // (it had the game's address)
        return;
    }
    if (project_store_.run.empty()) return set_status("This game says no command that starts it, so no build of it can be played here");
    const auto folder = fs::temp_directory_path() / "stellar-builds" / (std::to_string(std::hash<std::string>{}(root.string())) + "-" + std::to_string(number));
    if (const auto problem = lay_out_build(root, checkpoint_store_, build->checkpoint, folder); !problem.empty()) return set_status(problem);
    served_.push_back(std::make_unique<Served>());
    auto* served = served_.back().get();
    served->root = root, served->folder = folder;
    served->command = project_store_.run;
    const int port = alone ? 0 : free_local_port();
    if (alone) {
        for (const auto& one : served_) if (one->project && one->root == root && one->process.running()) one->process.stop();
        stage_address_.clear();
        ++stage_turn_;
    } else if (port) {
        bool named = false;
        served->command = command_at_port(project_store_.run, port, named);
        if (named) served->port = port;
    }
    served->since = std::chrono::steady_clock::now();
    if (!served->process.start(folder, served->command, served->error)) {
        const auto error = served->error;
        served_.pop_back();
        return set_status("Build " + std::to_string(number) + " could not be started · " + error);
    }
    build_played_ = number, build_played_alone_ = alone, build_played_checkpoint_ = build->checkpoint, build_played_folder_ = folder;
    set_status("Playing build " + std::to_string(number) + " as it was" + (alone ? "" : ", beside the game as it is"));
}

bool App::builds_action(const std::string& name) {
    if (name == "stage.builds.close") build_shown_ = build_beside_ = 0;
    else if (name == "stage.builds.play") {
        const int number = build_shown_;
        build_shown_ = build_beside_ = 0;
        encore_pending_.push_back([this, number] { play_build(number); builds_painted_.clear(); });
    } else if (name == "stage.builds.latest") encore_pending_.push_back([this] { play_build(0); builds_painted_.clear(); });
    else if (name == "stage.builds.fold") {
        builds_open_ = !(builds_open_ || build_shown_ || build_beside_);
        if (!builds_open_) build_shown_ = build_beside_ = 0;
    }
    else if (name == "stage.builds.show") build_shown_ = builds_.empty() ? 0 : builds_.back().number;
    else if (name == "stage.builds.beside") build_beside_ = build_beside_ || builds_.empty() ? 0 : builds_.back().number;
    else if (name == "stage.builds.review") {
        for (const auto& build : builds_) if (build.number == build_shown_) {
            run_close_checkpoint_id_ = build.checkpoint;
            build_shown_ = build_beside_ = 0;
            Raction_fire("checkpoint.review", id("stage.more.button"));
        }
    } else if (name == "stage.crash") {
        const auto prompt = crash_prompt(game_runtime_);
        if (prompt.empty()) return true;
        Rtext_editor_set_text(id("stage.prompt"), prompt.c_str());
        Rwidget_focus(id("stage.prompt"));
    } else return false;
    builds_painted_.clear();
    stage_checked_ = {};
    return true;
}

} // namespace stellar
