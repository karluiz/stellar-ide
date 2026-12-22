// The person directs the game (Nebula). What the crew leaves for them in files (src/core/direction.hpp)
// shows on the Stage as choices: three pictures to choose the look from, the crew's questions as cards,
// and one next move with its reason. Stellar also photographs the running game itself, so what it says
// of the look does not rest on an agent's word, and a place of the game can be pointed at.
#include "app.hpp"
#include "controls.hpp"

#include <raven_web.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>

namespace stellar {
namespace fs = std::filesystem;
namespace {

constexpr auto kLookAgain = std::chrono::seconds(1);        // how often the crew's files are looked at
constexpr auto kSettle = std::chrono::seconds(9);           // a game that has just loaded is not played yet
constexpr auto kPhotographAgain = std::chrono::seconds(30);
constexpr float kPictureWidest = 1040.0f;

void show(Rid widget, bool on) {
    if ((Rwidget_get_visibility(widget) == R_VISIBLE) != on) Rwidget_set_visibility(widget, on ? R_VISIBLE : R_COLLAPSED);
}

void set_text(Rid label, const std::string& text) {
    const char* shown = Rlabel_get_text(label);
    if (!shown || text != shown) Rlabel_set_text(label, text.c_str());
}

void clear(Rid box) { while (Rwidget_get_child_count(box) > 0) Rwidget_destroy(Rwidget_get_child(box, 0)); }

Rid words(Rid parent, const std::string& said, const char* style, float size, bool wrap = false) {
    const auto item = Rwidget_add_child(parent, Rlabel_create(said.c_str()));
    if (style) Rwidget_set_class(item, style);
    Rlabel_set_text_size(item, size);
    if (wrap) Rlabel_set_wrap(item, R_TRUE);
    return item;
}

Rid box(Rid parent, bool vertical, float spacing) {
    const auto item = Rwidget_add_child(parent, Rwidget_create(vertical ? R_WIDGET_VBOX : R_WIDGET_HBOX));
    Rpanel_set_spacing(item, spacing);
    Rslot_set_halign(item, R_HALIGN_FILL);
    return item;
}

Rid card(Rid parent, bool accent) {
    const auto item = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_BORDER));
    Rborder_set_padding(item, 12, 11, 12, 12);
    Rborder_set_corner_radius(item, 12, 12, 12, 12);
    Rwidget_set_color_role(item, R_COLOR_PANEL, accent ? R_COLOR_ACCENT : R_COLOR_INPUT, accent ? 0.08f : 1.0f);
    Rborder_set_outline_role(item, 1, accent ? R_COLOR_ACCENT : R_COLOR_BORDER, accent ? 0.45f : 1.0f);
    Rslot_set_halign(item, R_HALIGN_FILL);
    return box(item, true, 8.0f);
}

std::string stamp(const fs::path& file) {
    std::error_code error;
    const auto time = fs::last_write_time(file, error);
    return error ? std::string("-") : std::to_string(static_cast<long long>(time.time_since_epoch().count()));
}

} // namespace

void App::direction_workspace_changed() {
    look_board_ = {};
    look_review_ = {};
    decisions_.clear();
    next_move_ = {};
    scene_ = {};
    scene_taken_ = looks_open_ = looks_later_ = call_aside_ = false;
    direction_signature_.clear();
    call_signature_.clear();
    looks_drawn_.clear();
    looks_shown_.clear();
    direction_checked_ = {};
    scene_at_ = {};
    set_stage_pointing(false);
}

// Once a frame, in a game's workspace; the files are looked at once a second.
void App::pump_direction() {
    if (!project_store_.game) return show(id("studio.call.row"), false);
    const auto now = std::chrono::steady_clock::now();
    if (now - direction_checked_ >= kLookAgain) {
        direction_checked_ = now;
        const auto root = workspace_.root();
        const auto signature = root.string() + stamp(look_board_file(root)) + stamp(root / "notes" / "look" / "review.json") + stamp(decisions_file(root)) + stamp(style_lock_file(root));
        if (signature != direction_signature_) {
            direction_signature_ = signature;
            const bool waited = look_board_.waits();
            look_board_ = read_look_board(root);
            look_review_ = read_look_review(root);
            decisions_ = read_decisions(root);
            if (look_board_.waits() && !waited) looks_later_ = call_aside_ = false;   // (new pictures ask again)
        }
        photograph_stage();
        StudioState state;
        state.starts = !project_store_.run.empty();
        for (const auto& checkpoint : checkpoint_store_.checkpoints()) if (!checkpoint.changes.empty()) ++state.builds;
        state.board = look_board_;
        state.review = look_review_;
        state.scene = scene_;
        state.photographed = scene_taken_;
        state.plays = playtest_verdict_.plays;
        state.stuck = static_cast<int>(playtest_verdict_.problems.size());
        if (!project_store_.next.empty()) state.task = project_store_.next.front().title, state.task_note = project_store_.next.front().note;
        next_move_ = studio_next_move(state);
        if (stage_shown()) build_call();
    }
    // The pictures open over the game when they arrive, and again when they are asked for.
    const bool looks = stage_shown() && !look_board_.options.empty() && (looks_open_ || (look_board_.waits() && !looks_later_));
    show(id("stage.looks"), looks);
    if (looks) show(id("stage.call.box"), false);
    else if (stage_shown() && Rwidget_get_visibility(id("stage.call.box")) != R_VISIBLE) call_signature_ += " ", build_call();   // (their turn now)
    if (looks) {
        show(id("stage.screen"), false);
        show(id("stage.empty"), false);
        build_looks();
    }
    show(id("stage.point"), stage_shown() && !looks && Rwidget_is_valid(stage_web_) && Rwidget_get_visibility(id("stage.screen")) == R_VISIBLE);
    if (stage_pointing_ && Rwidget_get_visibility(id("stage.point")) != R_VISIBLE) set_stage_pointing(false);
    refresh_call_row();
}

// What listens on this computer is looked at while the Stage waits for the game: one that runs from this
// game's folder and answers with a page is the game.
void App::find_stage_game(bool running) {
    const auto root = workspace_.root();
    if (stage_find_root_ != root) stage_find_root_ = root, stage_found_ = 0, stage_find_at_ = {};
    if (stage_find_.valid()) {
        if (stage_find_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        int found = 0;
        try { found = stage_find_.get(); } catch (const std::exception&) {}
        stage_found_ = stage_find_at_ == std::chrono::steady_clock::time_point{} ? 0 : found;   // (asked for another workspace)
    }
    if (running || project_store_.run.empty()) { stage_found_ = 0; return; }
    const auto now = std::chrono::steady_clock::now();
    if (now - stage_find_at_ < std::chrono::seconds(4)) return;
    stage_find_at_ = now;
    stage_find_ = std::async(std::launch::async, [root] {
        for (const auto& one : local_listeners()) {
            const auto rest = one.folder.lexically_relative(root);
            if (rest.empty() || *rest.begin() == "..") continue;
            if (port_answers(one.port) && look_at_port(one.port).page) return one.port;
        }
        return 0;
    });
}

// ---- The photograph ------------------------------------------------------------------------------

// The game as it runs on the Stage, looked at now and then: how much of it is one flat colour.
void App::photograph_stage() {
    if (!stage_shown() || !Rwidget_is_valid(stage_web_) || Rwidget_get_visibility(id("stage.screen")) != R_VISIBLE) return;
    const auto now = std::chrono::steady_clock::now();
    if (Rweb_view_is_loading(stage_web_) || !Rweb_view_is_ready(stage_web_)) { scene_at_ = now; return; }
    if (scene_at_ == std::chrono::steady_clock::time_point{}) scene_at_ = now;
    if (now - scene_at_ < (scene_taken_ ? std::chrono::duration_cast<std::chrono::seconds>(kPhotographAgain) : kSettle)) return;
    scene_at_ = now;
    float x = 0, y = 0, width = 0, height = 0;
    Rwidget_get_rect(stage_web_, &x, &y, &width, &height);
    int wide = 0, high = 0;
    auto* pixels = Rweb_view_copy_picture(stage_web_, 0.0f, 0.0f, width, height, &wide, &high);
    if (!pixels) return;
    const auto scene = measure_scene(pixels, wide, high);
    if (!scene.blank) keep_build_photo(pixels, wide, high);   // (the build on stage gets its photograph, once)
    Rpixels_free(pixels);
    if (!scene.blank) scene_ = scene, scene_taken_ = true;
}

// ---- Pointing ------------------------------------------------------------------------------------

void App::set_stage_pointing(bool on) {
    if (stage_pointing_ == on) return;
    stage_pointing_ = on;
    Rbutton_set_text(id("stage.point"), on ? "Press a place" : "Point at it");
    if (on) set_status("Press the place of the game you want to talk about · Esc to leave it");
}

// The game's own events, while a place is being pointed at: the press is Stellar's, not the game's.
bool App::stage_pointed(const REvent* event) {
    if (!stage_pointing_) return false;
    if (event->type == R_EVENT_KEY_DOWN && event->key == R_KEY_ESCAPE) { encore_pending_.push_back([this] { set_stage_pointing(false); }); return true; }
    if (event->type == R_EVENT_MOUSE_UP) return true;
    if (event->type != R_EVENT_MOUSE_DOWN) return false;
    float x = 0, y = 0, width = 0, height = 0;
    Rwidget_get_rect(stage_web_, &x, &y, &width, &height);
    const float across = width > 0 ? std::clamp((event->x - x) / width, 0.0f, 1.0f) : 0.0f, down = height > 0 ? std::clamp((event->y - y) / height, 0.0f, 1.0f) : 0.0f;
    encore_pending_.push_back([this, across, down, width, height] {
        set_stage_pointing(false);
        int wide = 0, high = 0;
        auto* pixels = Rweb_view_copy_picture(stage_web_, 0.0f, 0.0f, width, height, &wide, &high);
        if (!pixels) return set_status("The game has no picture yet");
        // A ring where it was pressed: white in a dark line, so it shows on any game.
        const float at_x = across * static_cast<float>(wide), at_y = down * static_cast<float>(high), radius = std::max(18.0f, static_cast<float>(high) * 0.045f);
        for (int py = std::max(0, static_cast<int>(at_y - radius - 5)); py < std::min(high, static_cast<int>(at_y + radius + 6)); ++py)
            for (int px = std::max(0, static_cast<int>(at_x - radius - 5)); px < std::min(wide, static_cast<int>(at_x + radius + 6)); ++px) {
                const float off = std::abs(std::hypot(static_cast<float>(px) - at_x, static_cast<float>(py) - at_y) - radius);
                if (off > 4.0f) continue;
                auto* p = pixels + (static_cast<size_t>(py) * static_cast<size_t>(wide) + static_cast<size_t>(px)) * 4;
                p[0] = p[1] = p[2] = off <= 2.0f ? 255 : 0, p[3] = 255;
            }
        const auto file = workspace_.root() / "notes" / "look" / "pointed.png";
        std::error_code error;
        fs::create_directories(file.parent_path(), error);
        const int saved = Rimage_save_png(file.string().c_str(), pixels, wide, high);
        Rpixels_free(pixels);
        if (!saved) return set_status("The picture of the place could not be saved");
        direct_with("The place I ringed in @notes/look/pointed.png: ");
        set_status("Say what is wrong there, or what you want");
    });
    return true;
}

// Words for the crew in the Stage's line, the cursor after them.
void App::direct_with(const std::string& prompt) {
    const auto field = id("stage.prompt");
    Rtext_editor_set_text(field, prompt.c_str());
    Rtext_editor_set_cursor(field, 0, static_cast<int>(prompt.size()));
    Rwidget_focus(field);
}

// ---- Your call -----------------------------------------------------------------------------------

void App::build_call() {
    const auto rows = id("stage.call");
    if (!Rwidget_is_valid(rows)) return;
    const bool working = run_working();
    std::vector<const Decision*> open;
    int answered = 0;
    for (const auto& one : decisions_) {
        if (one.open()) { if (open.size() < 3) open.push_back(&one); }
        else if (!one.sent) ++answered;
    }
    bool changes = false;
    decisions_prompt(decisions_, changes);
    const bool looking = next_move_.kind == NextMove::Kind::ChooseLook && !looks_later_;   // (the pictures are on screen: they say it)
    const bool move = next_move_.kind != NextMove::Kind::None && !looking && !working && open.empty() && !(answered && changes);
    std::string signature = (working ? "w" : "-") + std::to_string(answered) + (changes ? "c" : "") + (move ? next_move_.title + next_move_.why : std::string());
    for (const auto* one : open) signature += "|" + one->id + one->question;
    // One decision at a time: while the look is being chosen, the crew's questions wait their turn.
    const bool choosing = Rwidget_get_visibility(id("stage.looks")) == R_VISIBLE;
    show(id("stage.call.box"), !choosing && (move || !open.empty() || (answered && changes)));
    if (signature == call_signature_) return;
    call_signature_ = signature;
    clear(rows);
    call_presses_.clear();
    const auto press = [&](Rid button, std::function<void()> work) {
        call_presses_.push_back(std::move(work));
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(call_presses_.size()));
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (at > 0 && at <= app.call_presses_.size()) app.encore_pending_.push_back(app.call_presses_[at - 1]);
        }, this);
    };
    set_text(id("stage.call.title"), !open.empty() || (answered && changes) ? "Your call" : "Next move");
    set_text(id("stage.call.count"), open.empty() ? "" : open.size() == 1 ? "1 question" : std::to_string(open.size()) + " questions");
    for (const auto* one : open) {
        const auto inner = card(rows, false);
        Rwidget_set_accessible_name(Rwidget_get_parent(inner), one->question.c_str());
        words(inner, one->question, nullptr, 14.0f, true);
        if (!one->why.empty()) words(inner, one->why, "muted", 12.0f, true);
        for (const auto& option : one->options) {
            const auto button = Rwidget_add_child(inner, controls::button("", controls::Button::Secondary));
            Rslot_set_halign(button, R_HALIGN_FILL);
            Rwidget_set_size(button, -1.0f, -1.0f);
            Rwidget_set_metric(button, R_METRIC_PADDING_X, 10.0f);
            Rwidget_set_accessible_name(button, (option.label + (option.effect.empty() ? "" : ": " + option.effect)).c_str());
            const auto lines = box(button, true, 2.0f);
            Rwidget_set_hit_testable(lines, R_FALSE);
            Rslot_set_padding(lines, 0, 7, 0, 7);
            const auto head = box(lines, false, 8.0f);
            Rslot_set_fill(words(head, option.label, nullptr, 13.0f, true), 1.0f);
            if (option.recommended || option.current) {
                const auto mark = words(head, option.recommended ? "Recommended" : "As it is now", option.recommended ? nullptr : "muted", 11.0f);
                Rslot_set_valign(mark, R_VALIGN_CENTER);
                if (option.recommended) Rwidget_set_color_role(mark, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
            }
            if (!option.effect.empty()) words(lines, option.effect, "muted", 12.0f, true);
            press(button, [this, key = one->id, label = option.label, question = one->question, why = option.effect.empty() ? one->why : option.effect] {
                try {
                    answer_decision(workspace_.root(), key, label);
                    log_decision(question, label, why);
                    direction_checked_ = {};
                    set_status("Decided · " + label);
                } catch (const std::exception& error) { set_status(error.what()); }
            });
        }
        const auto other = Rwidget_add_child(inner, controls::button("Something else…", controls::Button::Inline));
        Rslot_set_halign(other, R_HALIGN_LEFT);
        Rwidget_set_tooltip(other, "Say it in your own words, in the line below the game");
        press(other, [this, question = one->question] { direct_with("“" + question + "” My answer: "); });
    }
    if (open.empty() && answered && changes) {
        const auto inner = card(rows, true);
        words(inner, answered == 1 ? "Your answer is ready for the crew" : "Your " + std::to_string(answered) + " answers are ready for the crew", nullptr, 14.0f, true);
        words(inner, working ? "The crew is busy; it hears them when this run ends." : "The game changes to match, then plays here.", "muted", 12.0f, true);
        const auto tell = Rwidget_add_child(inner, controls::button("Make it so", controls::Button::Primary));
        Rbutton_set_icon(tell, icon_texture("check"), 0.0f);
        Rslot_set_halign(tell, R_HALIGN_LEFT);
        Rwidget_set_enabled(tell, working ? R_FALSE : R_TRUE);
        press(tell, [this] { tell_decisions(); });
    }
    if (move) {
        const auto inner = card(rows, true);
        words(inner, next_move_.title, nullptr, 14.0f, true);
        if (!next_move_.why.empty()) words(inner, next_move_.why, "muted", 12.0f, true);
        const auto go = Rwidget_add_child(inner, controls::button(next_move_.button.c_str(), controls::Button::Primary));
        Rslot_set_halign(go, R_HALIGN_LEFT);
        press(go, [this] { take_next_move(); });
    }
}

void App::tell_decisions() {
    bool changes = false;
    const auto prompt = decisions_prompt(decisions_, changes);
    if (prompt.empty() || run_working()) return;
    Rtext_editor_set_text(id("stage.prompt"), prompt.c_str());
    direct_studio();
    if (!run_working()) return;   // refused: the answers wait
    try { decisions_were_sent(workspace_.root()); } catch (const std::exception& error) { set_status(error.what()); }
    direction_checked_ = {};
}

void App::take_next_move() {
    const auto move = next_move_;
    if (run_working()) return set_status("The crew is working · this waits for it to end");
    switch (move.kind) {
    case NextMove::Kind::None: return;
    case NextMove::Kind::ChooseLook: return show_looks(true);
    case NextMove::Kind::Playtest: return open_studio_tab(0);
    case NextMove::Kind::Task: start_project_task(false); break;
    case NextMove::Kind::Prompt:
        Rtext_editor_set_text(id("stage.prompt"), move.prompt.c_str());
        return direct_studio();
    }
    if (run_working()) place_run_ = "stage", show_stage();
}

// The same in Chat, over its composer: the person need not be on the Stage to hear they are needed.
void App::refresh_call_row() {
    int open = 0;
    for (const auto& one : decisions_) if (one.open()) ++open;
    const bool move = next_move_.kind != NextMove::Kind::None && next_move_.kind != NextMove::Kind::Task;
    const bool on = !call_aside_ && !encore_.on && !run_working() && question_.text.empty() && (open > 0 || move);
    const auto row = id("studio.call.row");
    if ((Rwidget_get_visibility(row) == R_VISIBLE) != on) {
        keep_chat_end();
        Rwidget_set_visibility(row, on ? R_VISIBLE : R_COLLAPSED);
    }
    if (!on) return;
    const std::string questions = open == 1 ? "1 question from the crew" : std::to_string(open) + " questions from the crew";
    const bool looks = next_move_.kind == NextMove::Kind::ChooseLook;
    set_text(id("studio.call.lead"), open || looks ? "Your call" : "Next");
    set_text(id("studio.call.title"), open && !looks ? questions : next_move_.title);
    set_text(id("studio.call.note"), open && !looks ? std::string("Each changes the game; answer with one press on the Stage.") : next_move_.why + (open ? " Also " + questions + "." : ""));
    const std::string button = open && !looks ? "Answer them" : next_move_.button;
    if (button == call_button_) return;
    call_button_ = button;
    Rbutton_set_text(id("studio.call.go"), button.c_str());
    Rwidget_set_accessible_name(id("studio.call.go"), button.c_str());
}

// ---- The look, chosen by eye ------------------------------------------------------------------

void App::show_looks(bool on) {
    looks_open_ = on;
    looks_later_ = !on;
    if (on) {
        show_stage();
        if (const auto* pick = look_board_.pick()) looks_shown_ = pick->id;
    }
    stage_checked_ = {};
}

// One picture large, the three under it; the words, the colours and the choice are the large one's.
void App::build_looks() {
    const auto page = id("stage.looks.page");
    float x = 0, y = 0, width = 0, height = 0;
    Rwidget_get_rect(id("stage.frame"), &x, &y, &width, &height);
    if (width < 2.0f) return;
    const LookOption* large = nullptr;
    for (const auto& one : look_board_.options) if (one.id == looks_shown_) large = &one;
    if (!large) for (const auto& one : look_board_.options) if (one.recommended && !large) large = &one;
    if (!large) large = &look_board_.options.front();
    const bool working = run_working();
    const float room = std::min(width - 44.0f, kPictureWidest);
    std::string signature = direction_signature_ + large->id + (working ? "w" : "-") + std::to_string(static_cast<int>(width / 8)) + "x" + std::to_string(static_cast<int>(height / 8));
    if (signature == looks_drawn_) return;
    looks_drawn_ = signature;
    clear(page);
    looks_presses_.clear();
    for (const auto texture : looks_textures_) if (Rtexture_is_valid(texture)) Rtexture_destroy(texture);
    looks_textures_.clear();
    const auto press = [&](Rid button, std::function<void()> work) {
        looks_presses_.push_back(std::move(work));
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(looks_presses_.size()));
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (at > 0 && at <= app.looks_presses_.size()) app.encore_pending_.push_back(app.looks_presses_[at - 1]);
        }, this);
    };
    const auto picture = [&](Rid parent, const LookOption& look, float wide, float most, float radius) {
        const auto texture = Rtexture_create_from_file(look.picture.string().c_str());
        float tall = wide * 9.0f / 16.0f;
        int tw = 0, th = 0;
        if (Rtexture_is_valid(texture)) {
            looks_textures_.push_back(texture);
            Rtexture_get_size(texture, &tw, &th);
            if (tw > 0 && th > 0) tall = wide * static_cast<float>(th) / static_cast<float>(tw);
        }
        if (tall > most) wide *= most / tall, tall = most;
        const auto item = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(item, wide, tall);
        Rimage_set_stretch(item, R_STRETCH_FIT);
        Rimage_set_corner_radius(item, radius);
        if (Rtexture_is_valid(texture)) Rimage_set_texture(item, texture);
        Rwidget_set_accessible_name(item, ("The game as " + look.name).c_str());
        Rwidget_set_hit_testable(item, R_FALSE);
        Rslot_set_halign(item, R_HALIGN_CENTER);
        return item;
    };
    const bool waits = look_board_.waits();
    const auto head = box(page, false, 12.0f);
    const auto titles = box(head, true, 4.0f);
    Rslot_set_fill(titles, 1.0f);
    words(titles, waits ? "Choose how your game looks" : "The look you chose", "title display", 26.0f, true);
    words(titles, (look_board_.scene.empty() ? std::string("The same scene, " + std::to_string(look_board_.options.size()) + " ways") : look_board_.scene) + (waits ? ". The crew builds the one you choose." : "."), "muted", 13.0f, true);
    const auto later = Rwidget_add_child(head, controls::button(waits ? "Not now" : "Back to the game", controls::Button::Flat));
    Rslot_set_valign(later, R_VALIGN_TOP);
    press(later, [this] { show_looks(false); });
    // The large one, as tall as leaves the choice itself on the page.
    picture(page, *large, room, std::max(220.0f, height - 330.0f), 12.0f);
    const auto said = box(page, false, 16.0f);
    const auto what = box(said, true, 4.0f);
    Rslot_set_fill(what, 1.0f);
    const auto name = box(what, false, 8.0f);
    words(name, large->name, "title", 18.0f);
    if (large->id == look_board_.chosen || large->recommended) {
        const auto mark = words(name, large->id == look_board_.chosen ? "Chosen" : "Recommended", nullptr, 12.0f);
        Rwidget_set_color_role(mark, R_COLOR_TEXT, large->id == look_board_.chosen ? R_COLOR_SUCCESS : R_COLOR_ACCENT, 1.0f);
        Rslot_set_valign(mark, R_VALIGN_CENTER);
    }
    if (!large->why.empty()) words(what, large->why, nullptr, 13.0f, true);
    if (!large->cost.empty()) words(what, "It takes: " + large->cost, "muted", 12.0f, true);
    if (!large->palette.empty()) {
        const auto strip = box(what, false, 0.0f);
        Rslot_set_padding(strip, 0, 4, 0, 0);
        Rwidget_set_accessible_name(strip, (std::to_string(large->palette.size()) + " colours").c_str());
        for (const auto& [colour, hex] : large->palette) {
            const auto swatch = Rwidget_add_child(strip, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_size(swatch, 14.0f, 14.0f);
            const auto value = std::stoul(hex.substr(1), nullptr, 16);
            // (the game's own colour, from its file: no role of the theme)
            Rwidget_set_color(swatch, R_COLOR_PANEL, static_cast<float>((value >> 16) & 255) / 255.0f, static_cast<float>((value >> 8) & 255) / 255.0f, static_cast<float>(value & 255) / 255.0f, 1.0f);
            Rwidget_set_tooltip(swatch, colour.c_str());
        }
    }
    const auto choose = box(said, true, 6.0f);
    Rslot_set_halign(choose, R_HALIGN_RIGHT);
    const bool chosen = large->id == look_board_.chosen;
    const auto build = Rwidget_add_child(choose, controls::button(chosen ? "Build it again" : "Build this one", controls::Button::Primary));
    Rbutton_set_icon(build, icon_texture("check"), 0.0f);
    Rwidget_set_enabled(build, working ? R_FALSE : R_TRUE);
    Rwidget_set_tooltip(build, working ? "The crew is working: choose when it ends" : "The style lock takes its colours and light, and the crew builds it into the game");
    press(build, [this, key = large->id] {
        if (run_working()) return set_status("The crew is working · choose when it ends");
        try { choose_look(workspace_.root(), key); } catch (const std::exception& error) { return set_status(error.what()); }
        direction_checked_ = {};
        looks_open_ = false;
        Rtext_editor_set_text(id("stage.prompt"), "/look build");
        direct_studio();
    });
    const auto other = Rwidget_add_child(choose, controls::button("None, or a mix…", controls::Button::Flat));
    Rwidget_set_tooltip(other, "Say what to keep of each, and three new pictures are drawn");
    press(other, [this] { direct_with("/look directions "); set_status("Say what you want: \"the light of the first with the colours of the third\""); });
    // All of them, to compare.
    const auto thumbs = box(page, false, 12.0f);
    Rslot_set_halign(thumbs, R_HALIGN_CENTER);
    for (const auto& one : look_board_.options) {
        const auto button = Rwidget_add_child(thumbs, controls::row_button(-1.0f, 6.0f, &one == large));
        Rwidget_set_accessible_name(button, ("Show " + one.name).c_str());
        const auto inside = box(button, true, 6.0f);
        Rwidget_set_hit_testable(inside, R_FALSE);
        Rslot_set_padding(inside, 0, 6, 0, 6);
        picture(inside, one, 168.0f, 96.0f, 8.0f);
        const auto title = words(inside, one.name, &one == large ? nullptr : "muted", 12.0f);
        Rslot_set_halign(title, R_HALIGN_CENTER);
        press(button, [this, key = one.id] { looks_shown_ = key; });
    }
}

bool App::direction_action(const std::string& name) {
    if (name == "stage.point") set_stage_pointing(!stage_pointing_);
    else if (name == "studio.call.aside") call_aside_ = true;
    else if (name == "studio.call.go") encore_pending_.push_back([this] {
        bool open = false;
        for (const auto& one : decisions_) open = open || one.open();
        if (open && next_move_.kind != NextMove::Kind::ChooseLook) return show_stage();
        take_next_move();
    });
    else return false;
    return true;
}

} // namespace stellar
