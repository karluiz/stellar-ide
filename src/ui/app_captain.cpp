// The Captain: one voice that knows the whole workspace. Ctrl+J opens it on a briefing; typing
// searches everything the workspace holds, at once and without a model; Enter asks. An answer cites
// what it is based on, and the work it proposes runs only when the person launches it.
// What is read, searched and proposed is in src/core/captain.cpp; this is how it is shown and run.
#include "app.hpp"
#include "automata.hpp"
#include "controls.hpp"
#include "shortcut_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

namespace stellar {
namespace {

constexpr float kHead = 68.0f + 42.0f + 4.0f;   // the field, the foot and the lines between

std::int64_t wall_now() { return static_cast<std::int64_t>(std::time(nullptr)); }

std::string cut(const std::string& text, size_t bytes) {
    if (text.size() <= bytes) return text;
    while (bytes > 0 && (static_cast<unsigned char>(text[bytes]) & 0xC0) == 0x80) --bytes;
    auto out = text.substr(0, bytes);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out + "…";
}

std::string one_line(std::string text) {
    std::replace(text.begin(), text.end(), '\n', ' ');
    return text;
}

std::string clock_words(double seconds) {
    const int whole = std::max(0, static_cast<int>(seconds));
    char text[16];
    std::snprintf(text, sizeof text, "%d:%02d", whole / 60, whole % 60);
    return text;
}

std::string hour_words(std::int64_t at) {
    const std::time_t time = at;
    std::tm local{};
    localtime_r(&time, &local);
    char text[8];
    std::strftime(text, sizeof text, "%H:%M", &local);
    return text;
}

Rid label(Rid parent, const std::string& text, const char* style = nullptr, float size = 0.0f, bool wrap = false) {
    const auto item = Rwidget_add_child(parent, Rlabel_create(text.c_str()));
    if (style) Rwidget_set_class(item, style);
    if (size > 0.0f) Rlabel_set_text_size(item, size);
    if (wrap) Rlabel_set_wrap(item, R_TRUE);
    Rslot_set_valign(item, R_VALIGN_CENTER);
    return item;
}

Rid box(Rid parent, bool vertical, float spacing) {
    const auto item = Rwidget_add_child(parent, Rwidget_create(vertical ? R_WIDGET_VBOX : R_WIDGET_HBOX));
    Rpanel_set_spacing(item, spacing);
    return item;
}

// A card on the panel: the theme's control fill, quieter than a button's.
void raise_card(Rid frame) {
    Rwidget_set_color_role(frame, R_COLOR_PANEL, R_COLOR_CONTROL, 0.7f);
    Rwidget_set_color(frame, R_COLOR_BORDER, 0.0f, 0.0f, 0.0f, 0.0f);
}

bool installed(Harness harness) {
    const char* path = std::getenv("PATH");
    std::string folders = path ? path : "", folder;
    for (size_t start = 0; start <= folders.size();) {
        const auto end = std::min(folders.find(':', start), folders.size());
        folder = folders.substr(start, end - start);
        std::error_code error;
        if (!folder.empty() && std::filesystem::exists(std::filesystem::path(folder) / harness_executable(harness), error)) return true;
        start = end + 1;
    }
    return false;
}

// The file a step of a run writes, relative to the workspace; "" for one that writes none.
std::string written_file(const ClaudeEvent& event, const std::filesystem::path& root) {
    if (event.kind != EventKind::ToolStarted) return {};
    std::string name = event.name;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name.find("edit") == std::string::npos && name.find("write") == std::string::npos && name.find("patch") == std::string::npos &&
        name.find("replace") == std::string::npos) return {};
    auto file = event.detail;
    if (file.empty() || file.size() > 300 || file.find('\n') != std::string::npos) return {};
    const auto prefix = root.string() + "/";
    if (file.rfind(prefix, 0) == 0) file.erase(0, prefix.size());
    return file;
}

// Whether the checks a run made last, of each kind, all passed.
bool checks_hold(const std::vector<ClaudeEvent>& events) {
    std::map<std::string, std::string> kinds;
    std::map<std::string, bool> last;
    for (const auto& event : events) {
        if (event.kind == EventKind::ToolStarted) {
            auto command = tool_command(event.text);
            if (command.empty()) command = event.detail;
            if (const auto kind = verification_command_kind(one_line(command)); !kind.empty()) kinds[event.tool_id] = kind;
        } else if (event.kind == EventKind::ToolFinished && kinds.count(event.tool_id)) {
            last[kinds[event.tool_id]] = !event.is_error;
        }
    }
    return std::all_of(last.begin(), last.end(), [](const auto& check) { return check.second; });
}

const char* state_words(const std::string& state) {
    if (state == "running") return "Working";
    if (state == "waiting") return "Waits its turn";
    if (state == "landed") return "Landed";
    if (state == "failed") return "Failed";
    if (state == "stopped") return "Stopped";
    if (state == "held") return "Held";
    return "Ready";
}

} // namespace

// ---- The panel ----------------------------------------------------------------------------------

void App::setup_captain() {
    const auto paint = [](const char* name, RPaintCallback callback, App* app) { Rcustom_set_paint_callback(app->id(name), callback, app); };
    paint("captain.scrim", controls::paint_scrim, this);
    // The cards that stand over the page share one veil of the same look; a press on it leaves the card.
    paint("card.scrim", controls::paint_scrim, this);
    Rwidget_set_event_callback(id("card.scrim"), [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type == R_EVENT_MOUSE_DOWN) app.encore_pending_.push_back([&app] {
            app.close_palette();
            app.close_recall();
            app.close_solo_picker();
        });
        return event->type == R_EVENT_MOUSE_DOWN || event->type == R_EVENT_MOUSE_WHEEL ? R_TRUE : R_FALSE;
    }, this);
    Rwidget_set_event_callback(id("captain.scrim"), [](Rid, const REvent* event, void* user) -> int {
        if (event->type == R_EVENT_MOUSE_DOWN) static_cast<App*>(user)->close_captain();
        return event->type == R_EVENT_MOUSE_DOWN || event->type == R_EVENT_MOUSE_WHEEL ? R_TRUE : R_FALSE;
    }, this);
    const auto emblem = [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        const float time = std::chrono::duration<float>(std::chrono::steady_clock::now() - app.captain_started_).count();
        const auto mood = widget == app.id("captain.emblem") ? app.captain_mood()
            : widget == app.id("captain.hail.mark") || (widget == app.id("captain.mark") && !app.captain_hails_.empty()) ? CaptainMood::Hail
            : widget == app.id("captain.mark") && app.captain_away() ? app.captain_mood() : CaptainMood::Rest;
        // The open panel moves; the header's compass only while it works with the panel closed.
        const bool still = Raccessibility_get_reduce_motion() != 0 || (widget == app.id("captain.mark") && !app.captain_away()) || widget == app.id("settings.captain.mark");
        // Pointed at, the header's compass finds its bearing: the dial swings an eighth round and settles.
        float pose = 0.0f;
        if (widget == app.id("captain.mark")) {
            const auto button = app.id("captain.button");
            const bool wanted = Rwidget_is_hovered(button) || Rwidget_is_focus_visible(button);
            pose = Rdraw_spring(painter, &app.captain_mark_hover_, wanted ? 1.0f : 0.0f, R_MOTION_BOUNCY);
            if (Raccessibility_get_reduce_motion()) pose = 0.0f;
        }
        paint_captain_mark(widget, painter, width * 0.5f, height * 0.5f, std::min(width, height) * 0.5f, mood, time, still, pose);
        if (widget == app.id("captain.mark") && (!app.captain_hails_.empty() || app.captain_unread_)) {
            float c[4];
            Rwidget_get_color(widget, app.captain_hails_.empty() ? R_COLOR_ACCENT : R_COLOR_WARNING, &c[0], &c[1], &c[2], &c[3]);
            Rdraw_circle(painter, width - 2.5f, 2.5f, 3.0f, c[0], c[1], c[2], c[3]);
        }
    };
    for (const char* name : {"captain.emblem", "captain.mark", "captain.hail.mark", "settings.captain.mark"}) paint(name, emblem, this);

    const auto field = id("captain.ask");
    Rwidget_set_metric(field, R_METRIC_FONT_SIZE, 20.0f);
    Rwidget_set_metric(field, R_METRIC_PADDING_X, 0.0f);
    Rwidget_set_font(field, display_font());
    Rtext_input_set_changed_callback(field, [](Rid, const char*, void* user) { static_cast<App*>(user)->captain_changed(); }, this);
    Rtext_input_set_committed_callback(field, [](Rid input, const char*, void* user) {
        auto& app = *static_cast<App*>(user);
        if (!app.captain_open()) return;
        if (app.project_view() && app.captain_selected_ < 0) return app.encore_pending_.push_back([&app, text = std::string(Rtext_input_get_text(input))] { app.project_commit(text); });
        if (app.captain_selected_ >= 0 && app.captain_selected_ < static_cast<int>(app.captain_rows_.size())) {
            app.encore_pending_.push_back(app.captain_rows_[static_cast<size_t>(app.captain_selected_)].run);
        } else if (const std::string text = Rtext_input_get_text(input); app.captain_view_ == CaptainView::Find && !text.empty()) {
            app.encore_pending_.push_back([&app, text] { app.ask_captain(text); });
        }
    }, this);
    Rwidget_set_event_callback(field, [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
        if (event->key == R_KEY_ESCAPE) { app.close_captain(); return R_TRUE; }
        if ((event->key == R_KEY_ENTER || event->key == R_KEY_KP_ENTER) && (event->modifiers & R_MOD_CTRL)) { app.captain_action(app.id("captain.ask"), "run.send"); return R_TRUE; }
        if ((event->key == R_KEY_DOWN || event->key == R_KEY_UP) && !app.captain_rows_.empty()) {
            const int count = static_cast<int>(app.captain_rows_.size());
            const int next = app.captain_selected_ < 0 ? (event->key == R_KEY_DOWN ? 0 : count - 1) : app.captain_selected_ + (event->key == R_KEY_DOWN ? 1 : -1);
            app.select_captain_row(std::clamp(next, 0, count - 1));
            return R_TRUE;
        }
        // Beginning a space, an empty field leaves them free to turn the ideas.
        if (app.captain_view_ == CaptainView::Begin && (event->key == R_KEY_LEFT || event->key == R_KEY_RIGHT) && (event->modifiers & R_MOD_ALT) == 0 && !*Rtext_input_get_text(app.id("captain.ask"))) {
            app.turn_ideas(app.new_project_.page + (event->key == R_KEY_LEFT ? -1 : 1));
            return R_TRUE;
        }
        // In the log an empty field leaves the side arrows free to turn the days.
        if (app.captain_view_ == CaptainView::Log && (event->key == R_KEY_LEFT || event->key == R_KEY_RIGHT) && (event->modifiers & R_MOD_ALT) == 0) {
            const auto end = (app.captain_log_end_ ? app.captain_log_end_ : wall_now()) + (event->key == R_KEY_LEFT ? -7 : 7) * 86400;
            app.captain_log_end_ = end >= wall_now() ? 0 : end;
            app.encore_pending_.push_back([&app] { app.render_captain(); });
            return R_TRUE;
        }
        return R_FALSE;
    }, this);
    mark_brand_items(id("captain.set.harness"));
    captain_process_ = std::make_unique<HostedRun>(*core_);
    captain_started_ = std::chrono::steady_clock::now();
    captain_root_ = workspace_.root();
    captain_store_ = CaptainStore(workspace_.root());
    captain_store_.load();
    restyle_captain();
}

void App::restyle_captain() {
    if (!Rwindow_is_valid(window_)) return;
    Rlabel_set_font(id("captain.placeholder"), display_font());
    Rwidget_clear_children(id("captain.escape"));
    Rwidget_add_child(id("captain.escape"), controls::keycaps(window_, "Esc"));
    Rwidget_set_font(id("captain.hail.title"), title_font());
    if (captain_open()) captain_dirty_ = true;
}

bool App::captain_open() const { return Rwidget_get_visibility(id("captain.panel")) == R_VISIBLE; }

bool App::captain_away() const { return captain_process_ && captain_process_->running() && !captain_open(); }

void App::refresh_captain_status() {
    std::string words, whole;
    if (captain_away() && !captain_turns_.empty()) {
        const auto& turn = captain_turns_.back();
        words = whole = turn.text.empty() ? turn.doing : "Answering…";
        // The header has room for a file's name, not for its path.
        const std::string looking = "Looking at ";
        if (const auto slash = words.rfind('/'); words.rfind(looking, 0) == 0 && slash != std::string::npos) words = looking + words.substr(slash + 1);
        whole = "“" + cut(turn.question, 90) + "”\n" + whole + "\nOpen it to follow along (Ctrl+J)";
    } else if (captain_unread_ && !captain_turns_.empty()) {
        const auto& turn = captain_turns_.back();
        words = turn.error.empty() ? "Answer ready" : "No answer";
        whole = "“" + cut(turn.question, 90) + "”\n" + (turn.error.empty() ? turn.reply.headline : turn.error);
    }
    float x, y, width = 0.0f, height;
    Rwidget_get_rect(Rwindow_get_content(window_), &x, &y, &width, &height);
    const bool room = width >= 1180.0f && !words.empty();
    const auto now = words + (room ? "|" : "") + whole + (captain_hails_.empty() ? "" : "!");
    if (now == captain_status_) return;
    captain_status_ = now;
    const auto label = id("captain.status");
    Rlabel_set_text(label, words.c_str());
    // While it works the room only grows, so the compass does not jump with every file it opens.
    float wide = 0.0f, tall = 0.0f;
    Rfont_measure_text(Rwidget_get_font(label), 13.0f, words.c_str(), &wide, &tall);
    wide = std::min(std::ceil(wide) + 2.0f, 190.0f);
    captain_status_width_ = captain_away() ? std::max(wide, captain_status_width_) : words.empty() ? 0.0f : wide;
    Rwidget_set_size(label, captain_status_width_, -1.0f);
    Rwidget_set_color_role(label, R_COLOR_TEXT, captain_unread_ && captain_turns_.back().error.empty() ? R_COLOR_ACCENT : R_COLOR_TEXT_DISABLED, 1.0f);
    Rwidget_set_visibility(label, room ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_tooltip(id("captain.button"), !captain_hails_.empty() ? "The Captain has something to tell you"
        : !whole.empty() ? native_shortcut_text(whole).c_str() : native_shortcut_text("Ask the Captain about this workspace (Ctrl+J)").c_str());
    Rwidget_set_accessible_name(id("captain.button"), words.empty() ? "Captain" : ("Captain: " + words).c_str());
    Rwidget_invalidate(id("captain.mark"));
}

CaptainMood App::captain_mood() const {
    if (new_project_.working && project_view()) return new_project_.turn.text.empty() ? CaptainMood::Think : CaptainMood::Answer;
    if (captain_process_ && captain_process_->running()) {
        return !captain_turns_.empty() && !captain_turns_.back().text.empty() ? CaptainMood::Answer : CaptainMood::Think;
    }
    if (std::chrono::steady_clock::now() - captain_typed_ < std::chrono::milliseconds(1600)) return CaptainMood::Listen;
    return CaptainMood::Rest;
}

void App::open_captain() {
    if (splash_.active()) return;
    remember_overlay_focus();
    for (const char* other : {"command.palette", "recall.palette", "run.setup", "agent.picker", "theme.gallery"}) Rwidget_set_visibility(id(other), R_COLLAPSED);
    close_chip_picker();
    // It is here now: what it called for shows in the briefing.
    while (!captain_hails_.empty()) end_captain_hail(-1);
    captain_visit_ = captain_store_.last_seen;
    captain_log_end_ = 0;
    // What is on screen reaches the stores before they are read.
    save_thread();
    read_captain_library();
    Rtext_input_set_text(id("captain.ask"), "");
    // Back to what it is working on, or to the answer that came meanwhile.
    const bool answering = (captain_process_->running() || std::exchange(captain_unread_, false)) && !captain_turns_.empty();
    captain_view_ = answering ? CaptainView::Answer : CaptainView::Brief;
    if (answering) captain_turn_ = captain_turns_.size() - 1;
    Rwidget_set_visibility(id("captain.scrim"), R_VISIBLE);
    Rwidget_set_visibility(id("captain.panel"), R_VISIBLE);
    render_captain();
    Rwidget_focus(id("captain.ask"));
}

void App::close_captain() {
    if (!captain_open()) return;
    Rwidget_set_visibility(id("captain.panel"), R_COLLAPSED);
    Rwidget_set_visibility(id("captain.scrim"), R_COLLAPSED);
    captain_store_.last_seen = wall_now();
    try { captain_store_.save(); } catch (const std::exception&) {}
    if (!restore_overlay_focus()) Rwidget_focus(id("composer"));
}

bool App::captain_action(Rid sender, const std::string& name) {
    if (name == "run.send" && captain_open()) {
        if (project_view()) {
            if (captain_view_ == CaptainView::Plan) encore_pending_.push_back([this] { make_project(); });
            return true;
        }
        // Ctrl+Enter launches what is proposed; nothing is sent from the chat behind the panel.
        if (captain_view_ == CaptainView::Answer && captain_turn_ < captain_turns_.size()) {
            const auto count = captain_turns_[captain_turn_].reply.plan.orders.size();
            if (count > 0 && captain_turns_[captain_turn_].finished) encore_pending_.push_back([this, count] { launch_captain_plan(count); });
            // One thing proposed, and nothing else: the same keys say yes to it.
            const auto& creations = captain_turns_[captain_turn_].reply.creations;
            if (count == 0 && creations.size() == 1 && creations[0].state == "proposed" && captain_turns_[captain_turn_].finished)
                encore_pending_.push_back([this, turn = captain_turn_] { make_captain_creation(turn, 0); });
        }
        return true;
    }
    if (name.rfind("captain.", 0) != 0) return false;
    if (name == "captain.open") { if (captain_open()) close_captain(); else open_captain(); }
    else if (name == "captain.hail.yes") end_captain_hail(1);
    else if (name == "captain.hail.no") end_captain_hail(0);
    else if (name == "captain.hail.dismiss") end_captain_hail(-1);
    else if (name == "captain.set") change_captain_settings(sender);
    return true;
}

void App::captain_workspace_changed() {
    if (!captain_process_ || captain_root_ == workspace_.root()) return;
    // The Captain of the workspace that was left keeps its seat, and goes on with what it was asked.
    CaptainSeat left;
    left.process = std::move(captain_process_);
    left.turns = std::exchange(captain_turns_, {});
    left.turn = std::exchange(captain_turn_, 0);
    left.unread = std::exchange(captain_unread_, false);
    left.read_once = std::exchange(captain_read_once_, false);
    left.library = std::exchange(captain_library_, {});
    left.hails = std::exchange(captain_hails_, {});
    left.hailed = std::exchange(captain_hailed_, {});
    left.editing = std::exchange(captain_editing_, {});
    captain_seats_[captain_root_] = std::move(left);
    captain_root_ = workspace_.root();
    if (const auto here = captain_seats_.find(captain_root_); here != captain_seats_.end()) {
        auto& seat = here->second;
        captain_process_ = std::move(seat.process);
        captain_turns_ = std::move(seat.turns);
        captain_turn_ = seat.turn;
        captain_unread_ = seat.unread;
        captain_read_once_ = seat.read_once;
        captain_library_ = std::move(seat.library);
        captain_hails_ = std::move(seat.hails);
        captain_hailed_ = std::move(seat.hailed);
        captain_editing_ = std::move(seat.editing);
        captain_seats_.erase(here);
    } else {
        captain_process_ = std::make_unique<HostedRun>(*core_);
    }
    captain_left_ = 0;
    captain_selected_ = -1;
    captain_log_end_ = 0;
    captain_live_signature_.clear();
    captain_store_ = CaptainStore(workspace_.root());
    captain_store_.load();
    captain_visit_ = captain_store_.last_seen;
    // With the panel open across the change, it shows what this Captain is on.
    const bool answering = !captain_turns_.empty() && (captain_process_->running() || captain_unread_);
    if (captain_open()) captain_unread_ = false;
    if (answering) captain_turn_ = captain_turns_.size() - 1;
    captain_view_ = answering ? CaptainView::Answer : CaptainView::Brief;
    captain_dirty_ = true;
    workspace_tabs_dirty_ = true;
    show_captain_hail();
}

App::CaptainSeat* App::captain_seat(const std::filesystem::path& root) {
    const auto found = captain_seats_.find(root);
    return found != captain_seats_.end() && (found->second.working() || found->second.unread) ? &found->second : nullptr;
}

void App::pump_captain_seats() {
    for (auto it = captain_seats_.begin(); it != captain_seats_.end();) {
        auto& [root, seat] = *it;
        // A workspace that was closed takes its Captain with it.
        if (std::find(session_.tabs().begin(), session_.tabs().end(), root) == session_.tabs().end()) {
            it = captain_seats_.erase(it);
            continue;
        }
        const bool open = !seat.turns.empty() && !seat.turns.back().finished;
        if (seat.process && drain_captain(*seat.process, seat.turns, root) && open && seat.turns.back().finished) {
            seat.unread = true;
            seat.turn = seat.turns.size() - 1;
            workspace_tabs_dirty_ = true;
            set_status(seat.turns.back().error.empty() ? "The Captain of " + root.filename().string() + " has answered" : "The Captain of " + root.filename().string() + " could not answer");
            if (profile_store_.data.captain_sound && !Rwindow_is_active(window_) && landing_cue_.load(ui_dir() / "audio" / "landing.wav")) landing_cue_.play();
        }
        if (seat.working() && Rwidget_is_valid(seat.mark) && Rwindow_is_active(window_) && !Raccessibility_get_reduce_motion()) {
            Rwidget_invalidate(seat.mark);
            Rwindow_request_redraw(window_);
        }
        ++it;
    }
}

void App::paint_captain_seat(Rid widget, RPainter* painter, float width, float height) {
    for (const auto& [root, seat] : captain_seats_) {
        if (seat.mark != widget) continue;
        const float time = std::chrono::duration<float>(std::chrono::steady_clock::now() - captain_started_).count();
        const auto mood = !seat.working() ? CaptainMood::Rest : seat.turns.empty() || seat.turns.back().text.empty() ? CaptainMood::Think : CaptainMood::Answer;
        paint_captain_mark(widget, painter, width * 0.5f, height * 0.5f, std::min(width, height) * 0.5f, mood, time, !seat.working() || Raccessibility_get_reduce_motion() != 0);
        if (!seat.unread) return;
        float c[4];
        Rwidget_get_color(widget, seat.turns.back().error.empty() ? R_COLOR_ACCENT : R_COLOR_DANGER, &c[0], &c[1], &c[2], &c[3]);
        Rdraw_circle(painter, width - 2.0f, 2.0f, 2.8f, c[0], c[1], c[2], c[3]);
        return;
    }
}

// Every store is read again off the interface thread; what was read before shows meanwhile.
void App::read_captain_library() {
    if (captain_reading_.valid()) return;
    const auto& profile = profile_store_.data;
    const CaptainReads reads{profile.captain_chats, profile.captain_changes, profile.captain_knowledge, profile.captain_archived};
    std::vector<std::filesystem::path> places{workspace_.root()};
    if (profile.captain_workspaces) for (const auto& tab : session_.tabs()) if (tab != workspace_.root()) places.push_back(tab);
    captain_reading_root_ = workspace_.root();
    captain_reading_ = std::async(std::launch::async, [places, reads] {
        CaptainLibrary library;
        for (const auto& place : places) library.add(captain_read(place, reads));
        return library;
    });
}

// Chats working or finished in the background are ahead of what is stored: a run writes its answer
// to the chat when it is opened.
void App::apply_captain_live() {
    for (const auto& run : encore_runs_) {
        if (run->root != workspace_.root() || !run->finished || run->curating) continue;
        const auto chat = std::find_if(captain_library_.chats.begin(), captain_library_.chats.end(), [&](const auto& item) { return item.id == run->thread_id; });
        if (chat == captain_library_.chats.end()) continue;
        const auto digest = digest_run(run->events);
        chat->updated_at = wall_now() - static_cast<std::int64_t>(std::chrono::duration<double>(std::chrono::steady_clock::now() - run->finished_at).count());
        chat->failed = run->failed;
        chat->error = digest.error;
        chat->question = digest.messages.empty() ? std::string() : captain_question(digest.messages.back().text);
        for (const auto& message : digest.messages) {
            auto text = message.text;
            if (const auto note = split_team_note(text); !note.empty()) chat->note = one_line(note);
        }
        // What was checked before this run says nothing about what it changed.
        chat->proof_failed = !checks_hold(run->events);
        chat->proof = chat->proof_failed ? "A check failed" : "";
        chat->changed = std::any_of(run->events.begin(), run->events.end(), [&](const auto& event) { return !written_file(event, workspace_.root()).empty(); });
        chat->reviewed = false;
    }
    std::stable_sort(captain_library_.chats.begin(), captain_library_.chats.end(), [](const auto& a, const auto& b) { return a.updated_at > b.updated_at; });
}

void App::captain_changed() {
    captain_typed_ = std::chrono::steady_clock::now();
    Rwidget_set_visibility(id("captain.placeholder"), *Rtext_input_get_text(id("captain.ask")) ? R_COLLAPSED : R_VISIBLE);
    if (!captain_open()) return;
    if (project_view()) {
        captain_selected_ = -1;
        if (captain_view_ == CaptainView::Begin) ideas_follow(Rtext_input_get_text(id("captain.ask")));
        return;
    }   // its field holds the sentence, not a search
    const std::string text = Rtext_input_get_text(id("captain.ask"));
    const bool blank = text.find_first_not_of(" \t") == std::string::npos;
    if (blank) {
        // An empty field under an answer is room for the next question, not a way out of it.
        if (captain_view_ != CaptainView::Find) return;
        captain_view_ = captain_under_;   // what was there before the words were typed
    } else {
        if (captain_view_ != CaptainView::Find) captain_under_ = captain_view_;
        captain_view_ = CaptainView::Find;
    }
    captain_selected_ = -1;
    captain_dirty_ = true;
}

void App::captain_go(CaptainView view) {
    captain_view_ = view;
    // What was asked moves over its answer; the field is free for the next question.
    if (view != CaptainView::Find) Rtext_input_set_text(id("captain.ask"), "");
    Rscroll_box_set_offset(id("captain.scroll"), 0.0f, 0.0f);
    render_captain();
    Rwidget_focus(id("captain.ask"));
}

// ---- Building blocks ----------------------------------------------------------------------------

std::uintptr_t App::captain_callback(std::function<void()> run) {
    captain_callbacks_.push_back(std::move(run));
    return captain_callbacks_.size();
}

Rid App::captain_button(const char* text, controls::Button kind, std::function<void()> run, const char* tooltip) {
    const auto button = controls::button(text, kind);
    if (tooltip) Rwidget_set_tooltip(button, tooltip);
    Rwidget_set_user_handle(button, reinterpret_cast<void*>(captain_callback(std::move(run))));
    Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
        // Run once this click is over: most of them rebuild the panel.
        if (at > 0 && at <= app.captain_callbacks_.size()) app.encore_pending_.push_back(app.captain_callbacks_[at - 1]);
    }, this);
    Rslot_set_valign(button, R_VALIGN_CENTER);
    return button;
}

// A line the arrows can reach. Returns the row's content, to be filled.
Rid App::captain_row(Rid parent, std::function<void()> run, const std::string& name) {
    const auto row = Rwidget_add_child(parent, controls::row_button(-1.0f, 10.0f, true));
    Rwidget_set_color(row, R_COLOR_CONTROL, 0.0f, 0.0f, 0.0f, 0.0f);
    Rwidget_set_color(row, R_COLOR_CONTROL_BORDER, 0.0f, 0.0f, 0.0f, 0.0f);
    Rwidget_set_metric(row, R_METRIC_PADDING_Y, 7.0f);
    Rwidget_set_accessible_name(row, name.c_str());
    Rwidget_set_user_handle(row, reinterpret_cast<void*>(captain_callback(run)));
    Rbutton_set_clicked_callback(row, [](Rid sender, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
        if (at > 0 && at <= app.captain_callbacks_.size()) app.encore_pending_.push_back(app.captain_callbacks_[at - 1]);
    }, this);
    captain_rows_.push_back({row, std::move(run), true});
    const auto content = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(content, 12.0f);
    Rwidget_set_hit_testable(content, R_FALSE);
    Rslot_set_halign(content, R_HALIGN_FILL);
    Rslot_set_valign(content, R_VALIGN_CENTER);
    return content;
}

void App::select_captain_row(int index) {
    captain_selected_ = index;
    for (size_t i = 0; i < captain_rows_.size(); ++i) {
        const auto row = captain_rows_[i].row;
        if (!Rwidget_is_valid(row)) continue;
        if (!captain_rows_[i].line) {
            Rwidget_set_color_role(row, R_COLOR_CONTROL_BORDER, R_COLOR_TEXT, static_cast<int>(i) == index ? 1.0f : 0.0f);
            if (static_cast<int>(i) == index) Rwidget_scroll_into_view(row);
            continue;
        }
        Rwidget_set_color_role(row, R_COLOR_CONTROL, R_COLOR_SELECTION, static_cast<int>(i) == index ? 1.0f : 0.0f);
        if (static_cast<int>(i) == index) Rwidget_scroll_into_view(row);
    }
}

// ---- What the panel shows -----------------------------------------------------------------------

void App::render_captain() {
    captain_dirty_ = false;
    if (!captain_open()) return;
    Rwidget_set_visibility(id("captain.placeholder"), *Rtext_input_get_text(id("captain.ask")) ? R_COLLAPSED : R_VISIBLE);
    // (while it listens the bar says so: App::voice_show writes it, and puts these words back after)
    const std::string words = project_view() ? project_placeholder() : captain_view_ == CaptainView::Answer ? "Ask a follow-up, or look for anything" : "Ask the Captain, or look for anything";
    if (voice_view_ != 0 && voice_inline_ == "captain") voice_captain_words_ = words;
    else Rlabel_set_text(id("captain.placeholder"), words.c_str());
    const auto body = id("captain.body");
    Rwidget_clear_children(body);
    captain_callbacks_.clear();
    captain_rows_.clear();
    captain_head_ = captain_text_ = captain_doing_ = R_INVALID_ID;
    int window_width = 0, window_height = 0;
    Rwindow_get_size(window_, &window_width, &window_height);
    const bool wide = captain_view_ == CaptainView::Log || (captain_view_ == CaptainView::Answer && captain_turn_ < captain_turns_.size() && !captain_turns_[captain_turn_].reply.sources.empty());
    const auto content = Rwindow_get_content(window_);
    float x, y, width = 0.0f, height = 0.0f;
    Rwidget_get_rect(content, &x, &y, &width, &height);
    Rwidget_set_size(id("captain.panel"), std::min(captain_view_ == CaptainView::Plan || captain_view_ == CaptainView::Game ? 1120.0f : wide ? 1040.0f : 880.0f, std::max(560.0f, width - 40.0f)), -1.0f);
    switch (captain_view_) {
    case CaptainView::Brief: render_captain_brief(body); break;
    case CaptainView::Find: render_captain_find(body); break;
    case CaptainView::Answer: render_captain_answer(body); break;
    case CaptainView::Log: render_captain_log(body); break;
    case CaptainView::Begin: render_project_begin(body); break;
    case CaptainView::Drawing: render_project_drawing(body); break;
    case CaptainView::Plan: render_project_plan(body); break;
    case CaptainView::Clone: render_project_clone(body); break;
    case CaptainView::Game: render_game_steps(body); break;
    }
    render_project_edges();
    Rtext_input_set_read_only(id("captain.ask"), captain_view_ == CaptainView::Drawing || (captain_view_ == CaptainView::Clone && new_project_.clone.running()));
    render_captain_foot();
    select_captain_row(std::min(captain_selected_, static_cast<int>(captain_rows_.size()) - 1));
}

void App::render_captain_foot() {
    const auto foot = id("captain.foot");
    Rwidget_clear_children(foot);
    Rwidget_set_size(foot, -1.0f, captain_view_ == CaptainView::Plan ? 54.0f : 42.0f);
    if (project_view()) return render_project_foot(foot);
    const auto key = [&](const char* keys, const char* does) {
        const auto pair = box(foot, false, 7.0f);
        Rslot_set_valign(pair, R_VALIGN_CENTER);
        Rwidget_add_child(pair, controls::keycaps(window_, keys));
        label(pair, does, "muted", 12.0f);
    };
    const bool working = captain_view_ == CaptainView::Answer && captain_turn_ < captain_turns_.size() && !captain_turns_[captain_turn_].finished;
    if (working) key("Esc", "leave it working");
    else key("↑↓", "choose");
    if (captain_view_ == CaptainView::Log) key("←→", "another week");
    if (!working) key("Enter", captain_view_ == CaptainView::Find ? "open" : "open it");
    if (captain_view_ == CaptainView::Answer && captain_turn_ < captain_turns_.size() && !captain_turns_[captain_turn_].reply.plan.orders.empty()) key("Ctrl+Enter", "launch the orders");
    else if (captain_view_ == CaptainView::Answer && captain_turn_ < captain_turns_.size() && captain_turns_[captain_turn_].reply.creations.size() == 1 && captain_turns_[captain_turn_].reply.creations[0].state == "proposed") key("Ctrl+Enter", "make it");
    // (the palette's way in, said where people already read keys: the Captain finds things, the palette does them)
    if (voice_installed_) key(voice_key_text("voice.dictate").c_str(), "ask aloud");
    if (captain_view_ != CaptainView::Answer) key("Ctrl+Shift+P", "commands");
    const auto space = Rwidget_add_child(foot, Rwidget_create(R_WIDGET_SPACER));
    Rslot_set_fill(space, 1.0f);
    std::string note = "Changes nothing until you approve";
    if (captain_view_ == CaptainView::Find) note = "Found on this computer, no model used";
    else if (captain_view_ == CaptainView::Answer && captain_turn_ < captain_turns_.size()) {
        const auto& turn = captain_turns_[captain_turn_];
        note = std::string(harness_label(turn.harness)) + " · " + std::to_string(turn.sources.size()) + (turn.sources.size() == 1 ? " record read" : " records read");
        if (turn.cost >= 0.0) {
            char cost[32];
            std::snprintf(cost, sizeof cost, turn.cost < 0.01 ? " · under $0.01" : " · $%.2f", turn.cost);
            note += cost;
        }
    }
    label(foot, note, "muted", 12.0f);
}

void App::render_captain_brief(Rid body) {
    const auto now = wall_now();
    const auto add_button = [&](Rid parent, Rid button) { return Rwidget_add_child(parent, button); };
    if (!captain_read_once_) {
        const auto head = label(body, "Reading the log…", "title display", 26.0f);
        Rlabel_set_font(head, display_font());
        return;
    }
    // Who works now: this chat, the ones in the background, other workspaces, a mission.
    struct Flight { std::string title, doing, thread; std::filesystem::path root; double seconds; };
    std::vector<Flight> flights;
    const auto clock = std::chrono::steady_clock::now();
    if (lead_process_->running()) flights.push_back({run_title_.empty() ? "New chat" : run_title_, captain_doing(run_events_), current_thread_id_, workspace_.root(), std::chrono::duration<double>(clock - run_started_).count()});
    for (const auto* runs : {&encore_runs_, &detached_runs_}) for (const auto& run : *runs) {
        if (run->finished || run->curating) continue;
        const bool here = run->root == workspace_.root();
        flights.push_back({run->title.empty() ? "A chat" : run->title, (here ? "" : run->root.filename().string() + " · ") + captain_doing(run->events), run->thread_id, run->root, std::chrono::duration<double>(clock - run->started).count()});
    }
    const auto flying = [&](const CaptainChat& chat) {
        return std::any_of(flights.begin(), flights.end(), [&](const auto& flight) { return flight.thread == chat.id; });
    };
    auto brief = captain_brief(captain_library_, captain_visit_, now, captain_store_.set_aside);
    brief.needs.erase(std::remove_if(brief.needs.begin(), brief.needs.end(), [&](const auto& need) { return flying(captain_library_.chats[need.chat]); }), brief.needs.end());
    brief.landed.erase(std::remove_if(brief.landed.begin(), brief.landed.end(), [&](const auto chat) { return flying(captain_library_.chats[chat]); }), brief.landed.end());
    const auto* mission = endurance_.active_run();
    const bool approval = mission && std::any_of(mission->steps.begin(), mission->steps.end(), [](const auto& step) { return step.second.status == "waiting"; });
    // What those who live here did by themselves, from their own log: changes, not turns.
    nlohmann::json away = nlohmann::json::object();
    try {
        Automata automata(workspace_.root());
        automata.load();
        if (!automata.automatons().empty()) away = automata.recap(captain_visit_ > 0 ? captain_visit_ : now - 86400, now);
    } catch (const std::exception&) {}
    const size_t made = static_cast<size_t>(away.value("made", 0) + away.value("merged", 0));
    const size_t theirs = static_cast<size_t>(away.value("needs", 0));
    const size_t needs = brief.needs.size() + (approval ? 1 : 0) + (proposal_ ? 1 : 0) + (theirs > 0 ? 1 : 0);
    const size_t landed = (brief.since_last ? brief.landed.size() : 0) + made;

    const auto headline = label(body, captain_headline(landed, landed > 0, needs, flights.size() + (mission && !approval ? 1 : 0)), "title display", 26.0f, true);
    Rlabel_set_font(headline, display_font());

    // Orders under way come first: they are what the person set going from here.
    if (captain_store_.plan.live()) render_captain_orders(body, captain_store_.plan, true);

    if (needs > 0) {
        const auto list = box(body, true, 6.0f);
        label(list, "Needs you", "section", 12.0f);
        bool first = true;   // one accent: the need that matters most
        const auto card = [&](int role, const std::string& title, const std::string& why, const char* main, std::function<void()> act, const char* other, std::function<void()> then) {
            const auto frame = Rwidget_add_child(list, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_class(frame, "section-header");
            Rborder_set_padding(frame, 14, 10, 10, 10);
            Rborder_set_corner_radius(frame, 12.0f, 12.0f, 12.0f, 12.0f);
            raise_card(frame);
            const auto row = box(frame, false, 12.0f);
            const auto dot = label(row, "●", nullptr, 11.0f);
            Rwidget_set_color_role(dot, R_COLOR_TEXT, static_cast<RColorRole>(role), 1.0f);
            const auto words = box(row, true, 2.0f);
            Rslot_set_fill(words, 1.0f);
            Rslot_set_valign(words, R_VALIGN_CENTER);
            Rlabel_set_ellipsis(label(words, title), R_TRUE);
            label(words, why, "muted", 13.0f, true);
            if (other) add_button(row, captain_button(other, controls::Button::Flat, std::move(then)));
            const auto button = add_button(row, captain_button(main, first ? controls::Button::Primary : controls::Button::Secondary, act));
            first = false;
            Rwidget_set_accessible_name(button, (std::string(main) + ", " + title).c_str());
            captain_rows_.push_back({button, std::move(act), false});
        };
        size_t shown = 0;
        for (const auto& need : brief.needs) {
            if (shown++ >= 4) break;
            const auto chat = captain_library_.chats[need.chat];
            const auto aside = [this, key = need.key] {
                captain_store_.set_aside.push_back(key);
                try { captain_store_.save(); } catch (const std::exception&) {}
                render_captain();
            };
            const bool here = chat.workspace == workspace_.root();
            const auto title = (here ? "" : chat.workspace.filename().string() + " · ") + chat.title;
            const bool unread = encore_run(chat.id) != nullptr;   // its task is recorded once it is opened
            if (need.why == CaptainNeed::Why::Checks && here && !unread && checkpoint_store_.find(chat.checkpoint)) {
                card(R_COLOR_DANGER, title, need.text, "Send it back", [this, chat] {
                    close_captain();
                    fix_failed_check(chat.checkpoint);
                }, "Set aside", aside);
            } else {
                card(need.why == CaptainNeed::Why::Question ? R_COLOR_WARNING : R_COLOR_DANGER, title,
                     need.why == CaptainNeed::Why::Question ? "It asks: " + need.text : need.text,
                     need.why == CaptainNeed::Why::Question ? "Answer" : "Open chat", [this, chat] { open_captain_chat(chat.workspace, chat.id); }, "Set aside", aside);
            }
        }
        if (brief.needs.size() > 4) label(list, "and " + std::to_string(brief.needs.size() - 4) + " more in Recent", "muted", 12.0f);
        if (approval) card(R_COLOR_WARNING, mission->workflow_name, "The mission waits for your approval to go on.", "Review it", [this] { close_captain(); open_endurance(); }, nullptr, {});
        if (theirs > 0) card(R_COLOR_WARNING, "Automata", theirs == 1 ? "One of them asks you something it could not settle by itself." : std::to_string(theirs) + " of them ask you something they could not settle by themselves.",
                             "Open", [this] { close_captain(); open_automata_view(); automata_one_.clear(); automata_pane_open_ = true; automata_shown_.clear(); }, nullptr, {});
        if (proposal_) card(R_COLOR_WARNING, "Knowledge review", proposal_->summary.empty() ? "Something learned waits for your word." : cut(one_line(proposal_->summary), 160), "Review it", [this] { close_captain(); open_proposal(); }, nullptr, {});
    }

    // What the orders above already show is not said twice.
    if (captain_store_.plan.live()) flights.erase(std::remove_if(flights.begin(), flights.end(), [&](const auto& flight) {
        return std::any_of(captain_store_.plan.orders.begin(), captain_store_.plan.orders.end(), [&](const auto& order) { return order.thread == flight.thread; });
    }), flights.end());
    const auto columns = box(body, false, 28.0f);
    Rslot_set_padding(columns, -10, 0, -10, 0);   // a row's words stand under the headline; its ground reaches past them
    if (!flights.empty() || mission) {
        const auto column = box(columns, true, 2.0f);
        Rslot_set_fill(column, 1.0f);
        const auto heading = label(column, "In flight", "section", 12.0f);
        Rslot_set_padding(heading, 10, 0, 0, 4);
        for (const auto& flight : flights) {
            const auto row = captain_row(column, [this, flight] { open_captain_chat(flight.root, flight.thread); }, flight.title + ", working");
            Rwidget_add_child(row, controls::status_dot(window_, "running"));
            const auto words = box(row, true, 1.0f);
            Rwidget_set_hit_testable(words, R_FALSE);
            Rslot_set_fill(words, 1.0f);
            Rlabel_set_ellipsis(label(words, flight.title), R_TRUE);
            Rlabel_set_ellipsis(label(words, flight.doing, "muted", 12.0f), R_TRUE);
            const auto time = label(row, clock_words(flight.seconds), "muted", 12.0f);
            Rlabel_set_font(time, Rfont_get_monospace());
        }
        if (mission && !approval) {
            const auto row = captain_row(column, [this] { close_captain(); open_endurance(); }, mission->workflow_name + ", in flight");
            Rwidget_add_child(row, controls::status_dot(window_, "running"));
            const auto words = box(row, true, 1.0f);
            Rslot_set_fill(words, 1.0f);
            label(words, mission->workflow_name);
            label(words, "Mission in flight", "muted", 12.0f);
        }
    }
    std::vector<nlohmann::json> did;
    if (away.contains("lines")) for (const auto& line : away["lines"]) {
        const std::string kind = line.value("kind", "");
        if (kind == "ready" || kind == "landed" || kind == "dropped" || kind == "asked" || kind == "stuck") did.push_back(line);
    }
    std::reverse(did.begin(), did.end());
    if (did.size() > 4) did.resize(4);
    if (!did.empty()) {
        const auto column = box(columns, true, 2.0f);
        Rslot_set_fill(column, 1.0f);
        const int waiting = away.value("waiting", 0);
        const auto heading = label(column, "By themselves" + (waiting > 0 ? " · " + std::to_string(waiting) + (waiting == 1 ? " change waits for you" : " changes wait for you") : std::string()), "section", 12.0f);
        Rslot_set_padding(heading, 10, 0, 0, 4);
        for (const auto& line : did) {
            const std::string slug = line.value("slug", ""), text = line.value("text", ""), kind = line.value("kind", "");
            const auto row = captain_row(column, [this, slug] {
                close_captain();
                open_automata_view();
                automata_one_ = slug;
                automata_tab_ = "review";
                automata_pane_open_ = true;
                automata_shown_.clear();
            }, text);
            const bool bad = kind == "stuck" || kind == "dropped";
            const auto tick = label(row, bad ? "·" : "✓", nullptr, 13.0f);
            Rwidget_set_color_role(tick, R_COLOR_TEXT, bad ? R_COLOR_WARNING : R_COLOR_SUCCESS, 1.0f);
            const auto title = label(row, text);
            Rlabel_set_ellipsis(title, R_TRUE);
            Rslot_set_fill(title, 1.0f);
            label(row, captain_when(line.value("at", now), now), "muted", 12.0f);
        }
    }
    if (!brief.landed.empty()) {
        const auto column = box(columns, true, 2.0f);
        Rslot_set_fill(column, 1.0f);
        auto since = std::string("Last things done");
        if (brief.since_last) {
            auto day = captain_when(captain_visit_, now);
            since = "Landed since " + (day == "today" ? std::string() : day + ", ") + hour_words(captain_visit_);
        }
        const auto heading = label(column, since, "section", 12.0f);
        Rslot_set_padding(heading, 10, 0, 0, 4);
        size_t shown = 0;
        for (const auto index : brief.landed) {
            if (shown++ >= 6) { label(column, "and " + std::to_string(brief.landed.size() - 6) + " more", "muted", 12.0f); break; }
            const auto chat = captain_library_.chats[index];
            const auto row = captain_row(column, [this, chat] { open_captain_chat(chat.workspace, chat.id); }, chat.title + ", landed");
            const auto tick = label(row, "✓", nullptr, 13.0f);
            Rwidget_set_color_role(tick, R_COLOR_TEXT, R_COLOR_SUCCESS, 1.0f);
            const auto title = label(row, (chat.workspace == workspace_.root() ? "" : chat.workspace.filename().string() + " · ") + chat.title);
            Rlabel_set_ellipsis(title, R_TRUE);
            Rslot_set_fill(title, 1.0f);
            const auto detail = !chat.proof.empty() ? chat.proof : chat.changed && !chat.reviewed ? std::string("not reviewed") : captain_when(chat.updated_at, now);
            label(row, detail, "muted", 12.0f);
        }
    }
    if (Rwidget_get_child_count(columns) == 0) {
        Rwidget_destroy(columns);
        if (captain_library_.chats.empty()) label(body, "Nothing has been done here yet. Once chats have worked, this is where you find what they did, why, and what is left.", "muted", 0.0f, true);
    }

    // Ways to begin.
    const auto chips = box(body, false, 8.0f);
    const auto chip = [&](const std::string& text, std::function<void()> act) {
        const auto button = captain_button(cut(text, 46).c_str(), controls::Button::Secondary, act, text.size() > 46 ? text.c_str() : nullptr);
        Rwidget_set_metric(button, R_METRIC_CORNER_RADIUS, 16.0f);
        Rwidget_add_child(chips, button);
        captain_rows_.push_back({button, std::move(act), false});
    };
    if (!captain_library_.chats.empty()) chip("What have we been working on?", [this] { captain_go(CaptainView::Log); });
    if (!captain_turns_.empty()) {
        captain_turn_ = captain_turns_.size() - 1;
        chip("Back to “" + cut(captain_turns_.back().question, 30) + "”", [this] { captain_go(CaptainView::Answer); });
    } else if (!captain_store_.asked.empty()) {
        chip(captain_store_.asked.front(), [this, question = captain_store_.asked.front()] { ask_captain(question); });
    }
    if (!captain_library_.chats.empty() && captain_turns_.empty()) chip("What should we do next?", [this] { ask_captain("What should we do next?"); });
    if (Rwidget_get_child_count(chips) == 0) Rwidget_destroy(chips);
}

void App::render_captain_find(Rid body) {
    const std::string query = Rtext_input_get_text(id("captain.ask"));
    const auto list = box(body, true, 14.0f);
    const auto ask = captain_row(list, [this, query] { ask_captain(query); }, "Ask the Captain: " + query);
    captain_selected_ = std::max(0, captain_selected_);
    const auto mark = Rwidget_add_child(ask, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(mark, 20.0f, 20.0f);
    Rslot_set_valign(mark, R_VALIGN_CENTER);
    Rcustom_set_paint_callback(mark, [](Rid widget, RPainter* painter, float width, float height, void*) {
        paint_captain_mark(widget, painter, width * 0.5f, height * 0.5f, width * 0.5f, CaptainMood::Rest, 0.0f, true);
    }, nullptr);
    const auto words = label(ask, "Ask the Captain: “" + cut(query, 90) + "”");
    Rlabel_set_ellipsis(words, R_TRUE);
    Rslot_set_fill(words, 1.0f);
    Rwidget_add_child(ask, controls::keycaps(window_, "Enter"));

    const auto hits = captain_search(captain_library_, query, 4);
    if (hits.empty()) {
        const auto none = label(list, captain_read_once_ ? "Nothing recorded here holds those words. Ask, and the Captain will also look in the files." : "Reading the log…", "muted", 0.0f, true);
        Rslot_set_padding(none, 10, 0, 10, 0);
        return;
    }
    const auto now = wall_now();
    // Kinds stand in the order of their best match.
    std::vector<CaptainKind> kinds;
    for (const auto& hit : hits) {
        const auto kind = captain_library_.records[hit.record].kind;
        if (std::find(kinds.begin(), kinds.end(), kind) == kinds.end()) kinds.push_back(kind);
    }
    for (const auto kind : kinds) {
        const auto group = box(list, false, 8.0f);
        const auto heading = label(group, captain_kind_heading(kind), "section", 12.0f);
        Rwidget_set_size(heading, 92.0f, -1.0f);
        Rslot_set_valign(heading, R_VALIGN_TOP);
        Rslot_set_padding(heading, 10, 10, 0, 0);
        const auto rows = box(group, true, 0.0f);
        Rslot_set_fill(rows, 1.0f);
        for (const auto& hit : hits) {
            const auto& record = captain_library_.records[hit.record];
            if (record.kind != kind) continue;
            const auto row = captain_row(rows, [this, record] { open_captain_record(record); }, std::string(captain_kind_label(kind)) + ", " + record.title);
            const auto text = box(row, true, 1.0f);
            Rwidget_set_hit_testable(text, R_FALSE);
            Rslot_set_fill(text, 1.0f);
            // The words found in the title wear the accent.
            const auto title = box(text, false, 0.0f);
            size_t at = 0;
            const auto piece = [&](size_t from, size_t to, bool found) {
                if (to <= from) return;
                // A label drops the spaces at its ends; these stand between two pieces.
                auto words = record.title.substr(from, to - from);
                if (words.front() == ' ') words.replace(0, 1, "\u00A0");
                if (words.back() == ' ') words.replace(words.size() - 1, 1, "\u00A0");
                const auto part = label(title, words);
                if (!found) return;
                Rwidget_set_color_role(part, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
            };
            if (record.title.size() < 96) for (const auto& [from, length] : hit.title_marks) {
                if (from < at) continue;
                piece(at, from, false);
                piece(from, from + length, true);
                at = from + length;
            }
            if (at == 0) {
                const auto whole = label(title, record.title);
                Rlabel_set_ellipsis(whole, R_TRUE);
                Rslot_set_fill(whole, 1.0f);
            }
            else piece(at, record.title.size(), false);
            Rlabel_set_ellipsis(label(text, one_line(hit.excerpt), "muted", 12.0f), R_TRUE);
            auto when = record.at > 0 ? captain_when(record.at, now) : std::string();
            if (record.workspace != workspace_.root()) when = record.workspace.filename().string() + (when.empty() ? "" : " · " + when);
            if (!when.empty()) label(row, when, "muted", 12.0f);
        }
    }
}

void App::render_captain_answer(Rid body) {
    if (captain_turn_ >= captain_turns_.size()) return render_captain_brief(body);
    auto& turn = captain_turns_[captain_turn_];
    const bool working = !turn.finished;
    // What was asked before stays one line each, a click away.
    if (captain_turns_.size() > 1) {
        const auto before = box(body, true, 0.0f);
        for (size_t i = captain_turns_.size() > 4 ? captain_turns_.size() - 4 : 0; i < captain_turns_.size(); ++i) {
            if (i == captain_turn_) continue;
            const auto row = captain_row(before, [this, i] { captain_turn_ = i; captain_go(CaptainView::Answer); }, "Earlier: " + captain_turns_[i].question);
            const auto asked = label(row, captain_turns_[i].question, nullptr, 13.0f);
            Rlabel_set_ellipsis(asked, R_TRUE);
            Rslot_set_fill(asked, 0.7f);
            const auto said = label(row, captain_turns_[i].reply.headline, "muted", 13.0f);
            Rlabel_set_ellipsis(said, R_TRUE);
            Rslot_set_fill(said, 1.0f);
        }
    }
    const auto columns = box(body, false, 28.0f);
    const auto left = box(columns, true, 14.0f);
    Rslot_set_fill(left, 1.0f);
    const auto asked = label(left, turn.question, "muted", 14.0f, true);
    Rlabel_set_selectable(asked, R_TRUE);
    captain_head_ = label(left, turn.reply.headline, "title display", 22.0f, true);
    Rlabel_set_font(captain_head_, display_font());
    captain_text_ = label(left, turn.reply.body, nullptr, 0.0f, true);
    Rlabel_set_markdown(captain_text_, R_TRUE);
    Rlabel_set_selectable(captain_text_, R_TRUE);
    Rlabel_set_link_callback(captain_text_, [](Rid sender, const char* url, void* user) {
        auto& app = *static_cast<App*>(user);
        const std::string target = url;
        if (target.rfind("captain:", 0) != 0) return App::wiki_link(sender, url, user);
        const auto number = static_cast<size_t>(std::atoi(target.c_str() + 8));
        if (app.captain_turn_ >= app.captain_turns_.size()) return;
        const auto& sources = app.captain_turns_[app.captain_turn_].reply.sources;
        if (number >= 1 && number <= sources.size()) app.encore_pending_.push_back([&app, record = sources[number - 1]] { app.open_captain_record(record); });
    }, this);
    Rwidget_set_visibility(captain_head_, turn.reply.headline.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(captain_text_, turn.reply.body.empty() ? R_COLLAPSED : R_VISIBLE);
    if (working) {
        const auto row = box(left, false, 12.0f);
        captain_doing_ = label(row, turn.doing, "muted");
        Rlabel_set_ellipsis(captain_doing_, R_TRUE);
        Rslot_set_fill(captain_doing_, 1.0f);
        Rwidget_add_child(row, captain_button("Stop", controls::Button::Inline, [this] { stop_captain(); render_captain(); }));
    }
    if (!turn.error.empty()) {
        label(left, turn.error, "muted", 0.0f, true);
        const auto row = box(left, false, 8.0f);
        Rwidget_add_child(row, captain_button("Ask again", controls::Button::Primary, [this, question = turn.question] { captain_turns_.pop_back(); ask_captain(question); }));
        Rwidget_add_child(row, captain_button("Change its harness", controls::Button::Flat, [this] {
            close_captain();
            open_settings();
            Rwidget_scroll_into_view(id("settings.captain"));
        }));
    }
    if (!working && turn.error.empty() && turn.reply.plan.orders.empty() && turn.reply.creations.empty()) {
        const auto row = box(left, false, 8.0f);
        const auto find = [&](CaptainKind kind) {
            return std::find_if(turn.reply.sources.begin(), turn.reply.sources.end(), [&](const auto& source) { return source.kind == kind; });
        };
        if (const auto chat = find(CaptainKind::Chat); chat != turn.reply.sources.end())
            Rwidget_add_child(row, captain_button("Pick it up in that chat", controls::Button::Primary, [this, record = *chat] { open_captain_record(record); }, chat->title.c_str()));
        if (const auto change = find(CaptainKind::Change); change != turn.reply.sources.end())
            Rwidget_add_child(row, captain_button("Show the change", controls::Button::Secondary, [this, record = *change] { open_captain_record(record); }, change->title.c_str()));
        Rwidget_add_child(row, captain_button("Copy", controls::Button::Flat, [this, text = turn.text] {
            Rclipboard_set_text(text.c_str());
            set_status("The Captain's answer is on the clipboard");
        }));
    }
    if (!turn.reply.sources.empty()) {
        const auto right = box(columns, true, 2.0f);
        Rwidget_set_size(right, 336.0f, -1.0f);
        const auto heading = label(right, "How I know", "section", 12.0f);
        Rslot_set_padding(heading, 10, 0, 0, 4);
        const auto now = wall_now();
        for (size_t i = 0; i < turn.reply.sources.size(); ++i) {
            const auto& source = turn.reply.sources[i];
            const auto row = captain_row(right, [this, source] { open_captain_record(source); }, "Source " + std::to_string(i + 1) + ", " + source.title);
            const auto number = label(row, std::to_string(i + 1), nullptr, 12.0f);
            Rslot_set_valign(number, R_VALIGN_TOP);
            Rwidget_set_color_role(number, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
            Rwidget_set_size(number, 12.0f, -1.0f);
            const auto words = box(row, true, 1.0f);
            Rwidget_set_hit_testable(words, R_FALSE);
            Rslot_set_fill(words, 1.0f);
            auto kind = std::string(captain_kind_label(source.kind));
            if (source.at > 0) kind += " · " + captain_when(source.at, now) + (now - source.at < 7 * 86400 ? " " + hour_words(source.at) : "");
            if (source.workspace != workspace_.root()) kind += " · " + source.workspace.filename().string();
            label(words, kind, "muted", 12.0f);
            Rlabel_set_ellipsis(label(words, source.title), R_TRUE);
            Rlabel_set_ellipsis(label(words, one_line(source.summary), "muted", 12.0f), R_TRUE);
        }
    }
    if (!turn.reply.creations.empty()) render_captain_creations(body, captain_turn_);
    if (!turn.reply.plan.orders.empty()) render_captain_orders(body, turn.reply.plan, false);
}

// What the Captain proposes to make with Stellar itself. Each card says all that would come to be,
// can be changed in place, and makes it only when its button is pressed.
void App::render_captain_creations(Rid body, size_t turn) {
    auto& creations = captain_turns_[turn].reply.creations;
    const auto list = box(body, true, 8.0f);
    const auto now = wall_now();
    bool first = true;
    for (size_t i = 0; i < creations.size(); ++i) {
        auto& creation = creations[i];
        const auto frame = Rwidget_add_child(list, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_class(frame, "section-header");
        Rborder_set_padding(frame, 16, 14, 14, 14);
        Rborder_set_corner_radius(frame, 12.0f, 12.0f, 12.0f, 12.0f);
        raise_card(frame);
        const auto stack = box(frame, true, 10.0f);
        const auto row = box(stack, false, 14.0f);
        const bool knowledge = creation.kind == CaptainCreation::Kind::Knowledge, design = creation.kind == CaptainCreation::Kind::Design;
        const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
        Rimage_set_texture(sign, icon_texture(knowledge ? "nav-knowledge" : design ? "nav-canvas" : "nav-workflows"));
        Rimage_set_tint_text(sign, R_TRUE);
        Rwidget_set_size(sign, 18.0f, 18.0f);
        Rslot_set_valign(sign, R_VALIGN_TOP);
        Rslot_set_padding(sign, 0, 2, 0, 0);
        const auto words = box(row, true, 4.0f);
        Rslot_set_fill(words, 1.0f);
        const auto accepted = workspace_.knowledge().entities();
        const auto replaced = std::find_if(accepted.begin(), accepted.end(), [&](const auto& one) { return knowledge && one.id == creation.fact.id; });
        const bool made = creation.state == "made";
        std::string what = design ? "Tesseract design" : knowledge ? "Knowledge · " + creation.fact.entity_type : creation.mission.recurrence.enabled ? "Scheduled mission" : "Mission";
        if (made) what += knowledge ? " · kept" : design ? " · started" : " · saved";
        label(words, what, "muted", 12.0f);
        label(words, creation.title, nullptr, 16.0f, true);
        if (knowledge) {
            if (const auto reason = creation.fact.properties.find("rationale"); reason != creation.fact.properties.end()) label(words, cut(reason->second, 600), "muted", 13.0f, true);
            if (!made) {
                if (replaced != accepted.end()) label(words, "Replaces “" + cut(replaced->name, 120) + "”", nullptr, 13.0f, true);
                for (const auto& link : creation.links) {
                    const auto other = std::find_if(accepted.begin(), accepted.end(), [&](const auto& one) { return one.id == link.target_id; });
                    if (other == accepted.end()) continue;
                    const bool clash = knowledge_conflict(link);
                    const auto reason = link.properties.find("reason");
                    const auto line = label(words, (clash ? "Disagrees with “" : "About “") + cut(other->name, 110) + "”" + (clash && reason != link.properties.end() ? ": " + reason->second : ""), clash ? nullptr : "muted", 13.0f, true);
                    if (!clash) continue;
                    Rwidget_set_color_role(line, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
                }
                label(words, "Agents read it in the runs it has to do with, and you find it under Knowledge.", "muted", 12.0f, true);
            }
        } else if (design) {
            label(words, cut(creation.brief, 420), "muted", 13.0f, true);
            if (!made) label(words, tesseract_.empty() ? "Opens Tesseract in a chat of its own and starts drawing." : "Opens Tesseract in a chat of its own and adds to the document that is there.", "muted", 12.0f, true);
        } else {
            const auto& mission = creation.mission;
            if (mission.recurrence.enabled && creation.error.empty()) {
                auto when = captain_schedule_words(mission.recurrence);
                try {
                    const auto next = endurance_next_cron(mission.recurrence.expression, now, mission.recurrence.timezone);
                    const std::time_t time = next;
                    std::tm local{};
                    localtime_r(&time, &local);
                    char day[32];
                    std::strftime(day, sizeof day, "%A %d %b, %H:%M", &local);
                    when += std::string(" · first on ") + day;
                } catch (const std::exception&) {
                }
                label(words, when, nullptr, 14.0f, true);
            }
            for (size_t step = 0; step < mission.steps.size() && step < 8; ++step) {
                const auto& one = mission.steps[step];
                const auto line = box(words, false, 8.0f);
                const auto name = label(line, std::to_string(step + 1) + "  " + one.id, nullptr, 13.0f);
                Rwidget_set_size(name, 150.0f, -1.0f);
                Rlabel_set_ellipsis(name, R_TRUE);
                const auto who = label(line, one.type == "approval" ? "Waits for you" : one.agent + (one.mode == "build" ? ", changes files" : ", reads only"), "muted", 13.0f);
                Rwidget_set_size(who, 230.0f, -1.0f);
                Rlabel_set_ellipsis(who, R_TRUE);
                const auto does = label(line, one_line(one.prompt), "muted", 13.0f);
                Rlabel_set_ellipsis(does, R_TRUE);
                Rslot_set_fill(does, 1.0f);
            }
            if (!made && creation.error.empty()) {
                std::string effects = captain_mission_effects(mission);
                if (mission.recurrence.enabled) {
                    const int runs = captain_runs_a_month(mission.recurrence, now);
                    effects += " About " + std::to_string(runs) + (runs == 1 ? " run" : " runs") + " a month with " + harness_label(harness_from_key(mission.default_harness, harness_)) +
                        ", while Stellar is open on this workspace; a run missed while it is closed " + (mission.recurrence.missed_runs == "run_once" ? "starts when it opens again." : "is skipped.");
                }
                label(words, effects, "muted", 12.0f, true);
            }
        }
        if (!creation.error.empty()) {
            const auto wrong = label(words, "Cannot be made yet: " + cut(creation.error, 240), nullptr, 13.0f, true);
            Rwidget_set_color_role(wrong, R_COLOR_TEXT, R_COLOR_DANGER, 1.0f);
        }
        const auto tools = box(stack, false, 8.0f);
        Rslot_set_padding(tools, 32, 0, 0, 0);
        if (made) {
            const auto open = Rwidget_add_child(tools, captain_button(knowledge ? "Open in Knowledge" : design ? "Open Tesseract" : "Open the mission", controls::Button::Secondary, [this, creation] { open_captain_creation(creation); }));
            captain_rows_.push_back({open, [this, creation] { open_captain_creation(creation); }, false});
            continue;
        }
        const auto act = [this, turn, i] { make_captain_creation(turn, i); };
        const auto make = Rwidget_add_child(tools, captain_button(knowledge ? (replaced != accepted.end() ? "Replace it" : "Keep it") : design ? "Start the design" : creation.mission.recurrence.enabled ? "Save and schedule" : "Save the mission",
            first ? controls::Button::Primary : controls::Button::Secondary, act));
        Rwidget_set_enabled(make, creation.error.empty());
        if (creation.error.empty()) captain_rows_.push_back({make, act, false});
        first = false;
        const auto key = "create:" + std::to_string(i);
        const bool editing = std::find(captain_editing_.begin(), captain_editing_.end(), key) != captain_editing_.end();
        Rwidget_add_child(tools, captain_button(editing ? "Done" : "Edit", controls::Button::Flat, [this, key, editing] {
            if (editing) captain_editing_.erase(std::remove(captain_editing_.begin(), captain_editing_.end(), key), captain_editing_.end());
            else captain_editing_.push_back(key);
            render_captain();
        }, knowledge ? "The first line is the record, the rest its reason" : design ? "Change what Tesseract is asked for" : "Change the mission as YAML"));
        Rwidget_add_child(tools, captain_button("Drop", controls::Button::Flat, [this, turn, i] {
            if (turn >= captain_turns_.size() || i >= captain_turns_[turn].reply.creations.size()) return;
            auto& all = captain_turns_[turn].reply.creations;
            all.erase(all.begin() + static_cast<std::ptrdiff_t>(i));
            captain_editing_.clear();
            render_captain();
        }, "Leave this out"));
        if (!editing) continue;
        const auto editor = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_TEXT_EDITOR));
        Rtext_editor_set_line_numbers(editor, R_FALSE);
        Rtext_editor_set_word_wrap(editor, R_TRUE);
        Rwidget_set_size(editor, -1.0f, knowledge ? 110.0f : 220.0f);
        Rwidget_set_accessible_name(editor, ("Edit " + creation.title).c_str());
        Rtext_editor_set_text(editor, captain_creation_text(creation).c_str());
        Rwidget_set_user_handle(editor, reinterpret_cast<void*>(static_cast<std::uintptr_t>(turn << 8 | i)));
        Rtext_editor_set_changed_callback(editor, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if ((at >> 8) >= app.captain_turns_.size()) return;
            auto& all = app.captain_turns_[at >> 8].reply.creations;
            if ((at & 0xff) < all.size()) captain_edit_creation(all[at & 0xff], Rtext_editor_get_text(sender));
        }, this);
    }
}

void App::make_captain_creation(size_t turn, size_t index) {
    if (turn >= captain_turns_.size() || index >= captain_turns_[turn].reply.creations.size()) return;
    auto& creation = captain_turns_[turn].reply.creations[index];
    if (creation.state == "made" || !creation.error.empty()) return render_captain();
    try {
        if (creation.kind == CaptainCreation::Kind::Knowledge) {
            if (!change_knowledge({creation.fact.id}, [&](KnowledgeGraph& graph) { captain_keep(graph, creation.fact, creation.links); })) throw std::runtime_error("It could not be written to the knowledge of this workspace");
            creation.made = creation.fact.id;
            set_status("Kept in Knowledge · " + cut(creation.title, 70));
        } else if (creation.kind == CaptainCreation::Kind::Mission) {
            if (endurance_yaml_pending_ && !validate_endurance_yaml(true)) throw std::runtime_error("The mission open in Missions has an error in its YAML. Fix it first.");
            const auto path = captain_save_mission(endurance_store_, creation.mission);
            creation.mission.path = path;
            creation.made = path.string();
            auto saved = endurance_store_.load_workflows();
            const auto at = std::find_if(saved.begin(), saved.end(), [&](const auto& one) { return one.path == path; });
            refresh_endurance_workflows(at == saved.end() ? -1 : static_cast<int>(at - saved.begin()));
            endurance_.update_schedule(creation.mission);
            set_status(creation.mission.recurrence.enabled ? "Mission scheduled · " + captain_schedule_words(creation.mission.recurrence) : "Mission saved · start it from Missions");
        } else {
            const auto brief = creation.brief;
            creation.state = "made";
            if (!start_captain_design(brief)) {
                creation.state = "proposed";
                captain_dirty_ = true;
            }
            return;
        }
        creation.state = "made";
        captain_editing_.clear();
        read_captain_library();   // what was just made can be found at once
    } catch (const std::exception& error) {
        creation.error = one_line(error.what());
    }
    render_captain();
}

// A design is a Tesseract run in a chat of its own; the chat on screen keeps its place.
bool App::start_captain_design(const std::string& brief) {
    if (!active_mission_id_.empty()) {
        set_status("Go back to the workspace first · designs belong to the workspace");
        return false;
    }
    const auto composer = id("tesseract.composer");
    const std::string draft = Rtext_editor_get_text(composer);
    close_captain();
    if (encore_.on) leave_encore();
    const auto before = current_thread_id_;
    new_thread();
    if (!before.empty() && current_thread_id_ == before) return false;
    change_run_mode(static_cast<int>(RunMode::Build));   // Tesseract draws in Build
    start_tesseract_with_prompt(brief);
    const bool started = lead_process_->running();
    if (started && !draft.empty()) Rtext_editor_set_text(composer, draft.c_str());
    return started;
}

void App::open_captain_creation(const CaptainCreation& creation) {
    if (creation.kind == CaptainCreation::Kind::Knowledge) {
        CaptainRecord record;
        record.kind = CaptainKind::Knowledge;
        record.workspace = workspace_.root();
        record.target = creation.fact.id;
        return open_captain_record(record);
    }
    close_captain();
    if (creation.kind == CaptainCreation::Kind::Design) return open_tesseract();
    open_endurance();
    const auto at = std::find_if(endurance_workflows_.begin(), endurance_workflows_.end(), [&](const auto& one) { return one.path == creation.mission.path; });
    if (at != endurance_workflows_.end()) select_endurance_workflow(static_cast<int>(at - endurance_workflows_.begin()));
    else set_status("That mission is no longer there");
}

// The orders: proposed, each can be read, changed or dropped; launched, each says how it stands.
void App::render_captain_orders(Rid body, CaptainPlan& plan, bool launched) {
    const auto list = box(body, true, 8.0f);
    if (launched) label(list, "Your orders", "section", 12.0f);
    for (size_t i = 0; i < plan.orders.size(); ++i) {
        auto& order = plan.orders[i];
        const auto frame = Rwidget_add_child(list, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_class(frame, "section-header");
        Rborder_set_padding(frame, 14, 12, 12, 12);
        Rborder_set_corner_radius(frame, 12.0f, 12.0f, 12.0f, 12.0f);
        raise_card(frame);
        const auto stack = box(frame, true, 10.0f);
        const auto row = box(stack, false, 14.0f);
        if (launched) Rwidget_add_child(row, controls::status_dot(window_, order.state == "held" ? "stopped" : order.state == "waiting" ? "ready" : order.state));
        else {
            const auto number = label(row, std::to_string(i + 1), nullptr, 14.0f);
            Rslot_set_valign(number, R_VALIGN_TOP);
            Rwidget_set_color_role(number, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
        }
        const auto words = box(row, true, 3.0f);
        Rslot_set_fill(words, 1.0f);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        label(words, order.title, nullptr, 0.0f, true);
        if (!order.note.empty() && !launched) label(words, order.note, "muted", 13.0f, true);
        if (!order.files.empty() && !launched) {
            std::string files;
            for (const auto& file : order.files) files += (files.empty() ? "" : ", ") + file;
            const auto touched = label(words, files, "muted", 12.0f);
            Rlabel_set_font(touched, Rfont_get_monospace());
            Rlabel_set_ellipsis(touched, R_TRUE);
        }
        const auto side = box(row, true, 2.0f);
        Rwidget_set_size(side, 230.0f, -1.0f);
        Rslot_set_valign(side, R_VALIGN_CENTER);
        const auto* existing = order.thread.empty() ? nullptr : thread_store_.find(order.thread);
        const auto agent = existing && !existing->agent.empty() ? existing->agent : order.agent.empty() ? lead_agent_ : order.agent;
        const auto who = Rwidget_add_child(side, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(who, 6.0f);
        const auto brand = Rwidget_add_child(who, Rwidget_create(R_WIDGET_IMAGE));
        const auto harness = existing ? existing->harness : order.harness;
        Rimage_set_texture(brand, harness_mark(harness));
        Rimage_set_tint_text(brand, harness_mark_tinted(harness) ? R_TRUE : R_FALSE);
        Rwidget_set_size(brand, 14.0f, 14.0f);
        Rslot_set_valign(brand, R_VALIGN_CENTER);
        label(who, agent + " · " + harness_label(harness), nullptr, 13.0f);
        if (!launched) label(side, existing ? "Goes on in “" + cut(existing->title, 26) + "”" : order.read_only ? "Reads only, changes nothing" : "In a chat of its own", "muted", 12.0f);
        std::string state;
        if (launched) state = state_words(order.state);
        else if (order.needs.empty()) state = "Starts now";
        else {
            for (size_t n = 0; n < order.needs.size(); ++n) state += (n == 0 ? "" : n + 1 == order.needs.size() ? " and " : ", ") + std::to_string(order.needs[n] + 1);
            state = "Starts after " + state;
        }
        label(side, state, "muted", 12.0f);
        const auto tools = box(row, false, 2.0f);
        Rslot_set_valign(tools, R_VALIGN_CENTER);
        if (launched) Rwidget_set_size(tools, 96.0f, -1.0f);
        if (launched) {
            if (!order.thread.empty() && order.state != "waiting") Rwidget_add_child(tools, captain_button("Open chat", controls::Button::Flat, [this, thread = order.thread] { open_captain_chat(workspace_.root(), thread); }));
            if (order.state == "waiting") Rwidget_add_child(tools, captain_button("Cancel", controls::Button::Flat, [this, i] {
                if (i < captain_store_.plan.orders.size()) captain_store_.plan.orders[i].state = "stopped";
                captain_dirty_ = true;
            }, "This order does not start"));
            continue;
        }
        const bool open = std::find(captain_editing_.begin(), captain_editing_.end(), order.title) != captain_editing_.end();
        Rwidget_add_child(tools, captain_button(open ? "Done" : "Edit", controls::Button::Flat, [this, title = order.title, open] {
            if (open) captain_editing_.erase(std::remove(captain_editing_.begin(), captain_editing_.end(), title), captain_editing_.end());
            else captain_editing_.push_back(title);
            render_captain();
        }, "Read or change what the agent is told"));
        Rwidget_add_child(tools, captain_button("Drop", controls::Button::Flat, [this, i] {
            if (captain_turn_ >= captain_turns_.size()) return;
            auto& orders = captain_turns_[captain_turn_].reply.plan.orders;
            if (i >= orders.size()) return;
            orders.erase(orders.begin() + static_cast<std::ptrdiff_t>(i));
            // The others close ranks: what waited for it waits for nothing.
            for (auto& other : orders) {
                std::vector<int> needs;
                for (const int need : other.needs) if (need != static_cast<int>(i)) needs.push_back(need > static_cast<int>(i) ? need - 1 : need);
                other.needs = needs;
            }
            render_captain();
        }, "Leave this order out"));
        if (!open) continue;
        const auto editor = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_TEXT_EDITOR));
        Rtext_editor_set_line_numbers(editor, R_FALSE);
        Rtext_editor_set_word_wrap(editor, R_TRUE);
        Rwidget_set_size(editor, -1.0f, 124.0f);
        Rwidget_set_accessible_name(editor, ("Instructions for " + order.title).c_str());
        Rtext_editor_set_text(editor, order.task.c_str());
        Rwidget_set_user_handle(editor, reinterpret_cast<void*>(static_cast<std::uintptr_t>(i)));
        Rtext_editor_set_changed_callback(editor, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (app.captain_turn_ >= app.captain_turns_.size()) return;
            auto& orders = app.captain_turns_[app.captain_turn_].reply.plan.orders;
            if (at < orders.size()) orders[at].task = Rtext_editor_get_text(sender);
        }, this);
    }
    if (launched) return;
    if (!plan.done.empty()) label(list, "Done means: " + plan.done, "muted", 13.0f, true);
    const auto row = box(list, false, 8.0f);
    Rslot_set_padding(row, 0, 4, 0, 0);
    const auto count = plan.orders.size();
    const bool busy = captain_store_.plan.live();
    const auto launch = Rwidget_add_child(row, captain_button(count == 1 ? "Launch it" : ("Launch " + std::to_string(count) + " orders").c_str(), controls::Button::Primary, [this, count] { launch_captain_plan(count); }));
    Rwidget_set_enabled(launch, !busy);
    const auto ready = static_cast<size_t>(std::count_if(plan.orders.begin(), plan.orders.end(), [](const auto& order) { return order.needs.empty(); }));
    if (count > 1 && ready == 1) Rwidget_set_enabled(Rwidget_add_child(row, captain_button("Only the first", controls::Button::Secondary, [this] { launch_captain_plan(1); })), !busy);
    label(row, busy ? "Your last orders still work; these can start when they are done." : "Each runs in its chat, where you can follow, stop or steer it.", "muted", 12.0f);
}

void App::render_captain_log(Rid body) {
    const auto now = wall_now();
    std::vector<std::string> running;
    if (lead_process_->running()) running.push_back(current_thread_id_);
    for (const auto& run : encore_runs_) if (!run->finished) running.push_back(run->thread_id);
    const auto log = captain_log(captain_library_, captain_log_end_ ? captain_log_end_ : now, 7, running);
    const auto top = box(body, false, 16.0f);
    const auto words = box(top, true, 4.0f);
    Rslot_set_fill(words, 1.0f);
    const auto headline = label(words, log.headline, "title display", 26.0f, true);
    Rlabel_set_font(headline, display_font());
    if (!log.detail.empty()) label(words, log.detail, "muted");
    const auto turn = [&](const char* text, int days, const char* tip) {
        Rwidget_add_child(top, captain_button(text, controls::Button::Flat, [this, days] {
            const auto end = (captain_log_end_ ? captain_log_end_ : wall_now()) + days * 86400;
            captain_log_end_ = end >= wall_now() ? 0 : end;
            render_captain();
        }, tip));
    };
    turn("Earlier", -7, "The seven days before");
    if (captain_log_end_) turn("Later", 7, "The seven days after");
    if (!log.lanes.empty()) Rwidget_add_child(top, captain_button("Copy as a stand-up note", controls::Button::Secondary, [this, text = captain_standup(captain_library_, log)] {
        Rclipboard_set_text(text.c_str());
        set_status("The stand-up note is on the clipboard");
        close_captain();
    }));
    if (log.lanes.empty()) return;

    constexpr float kNames = 190.0f;
    const auto days = [&](Rid row) {
        const auto names = Rwidget_add_child(row, Rwidget_create(R_WIDGET_SPACER));
        Rwidget_set_size(names, kNames, 1.0f);
        const auto line = box(row, false, 0.0f);
        Rslot_set_fill(line, 1.0f);
        return line;
    };
    const auto table = box(body, true, 10.0f);
    const auto header = days(box(table, false, 0.0f));
    for (int day = 0; day < log.days; ++day) {
        const auto at = log.first_day + day * 86400 + 43200;
        const std::time_t time = at;
        std::tm local{};
        localtime_r(&time, &local);
        char text[16];
        std::strftime(text, sizeof text, "%a %d", &local);
        const bool today = captain_when(at, now) == "today";
        const auto name = label(header, today ? "Today" : text, today ? nullptr : "muted", 12.0f);
        Rslot_set_fill(name, 1.0f);
        Rslot_set_padding(name, 4, 0, 0, 0);
    }
    size_t shown = 0;
    for (const auto& lane : log.lanes) {
        if (shown++ >= 6) { label(table, "and " + std::to_string(log.lanes.size() - 6) + " more parts of the project", "muted", 12.0f); break; }
        Rwidget_set_accessible_hidden(Rwidget_add_child(table, Rwidget_create(R_WIDGET_SEPARATOR)), R_TRUE);
        const auto row = box(table, false, 0.0f);
        const auto name = box(row, true, 1.0f);
        Rwidget_set_size(name, kNames, -1.0f);
        Rslot_set_valign(name, R_VALIGN_CENTER);
        Rlabel_set_ellipsis(label(name, lane.name), R_TRUE);
        label(name, lane.detail + (lane.more ? ", " + std::to_string(lane.more) + " not shown" : ""), "muted", 12.0f);
        const auto bars = box(row, true, 4.0f);
        Rslot_set_fill(bars, 1.0f);
        Rslot_set_valign(bars, R_VALIGN_CENTER);
        for (const auto& line : lane.rows) {
            const auto strip = box(bars, false, 0.0f);
            Rwidget_set_size(strip, -1.0f, 32.0f);
            int at = 0;
            const auto gap = [&](int count) {
                if (count <= 0) return;
                const auto space = Rwidget_add_child(strip, Rwidget_create(R_WIDGET_SPACER));
                Rslot_set_fill(space, static_cast<float>(count));
            };
            for (const auto& bar : line) {
                gap(bar.from - at);
                at = bar.to + 1;
                const auto chat = captain_library_.chats[bar.chat];
                // A cell as wide as its days, its bar inset so neighbours never touch.
                const auto cell = Rwidget_add_child(strip, Rwidget_create(R_WIDGET_OVERLAY));
                Rslot_set_fill(cell, static_cast<float>(bar.to - bar.from + 1));
                const auto content = captain_row(cell, [this, chat] { open_captain_chat(chat.workspace, chat.id); }, chat.title);
                const auto button = captain_rows_.back().row;
                Rslot_set_padding(button, 2, 0, 2, 0);
                Rslot_set_valign(button, R_VALIGN_FILL);
                Rpanel_set_spacing(content, 7.0f);
                const bool waits = bar.state == CaptainBar::State::Waiting, works = bar.state == CaptainBar::State::Running;
                const auto tip = chat.title + "\n" + (works ? "Working now" : chat.failed ? "Its last run failed" : !chat.question.empty() ? "It asks: " + chat.question : chat.proof.empty() ? "Landed" : chat.proof);
                Rwidget_set_tooltip(button, tip.c_str());
                const auto sign = label(content, waits || works ? "●" : "✓", nullptr, waits || works ? 9.0f : 11.0f);
                Rwidget_set_color_role(sign, R_COLOR_TEXT, waits ? R_COLOR_WARNING : works ? R_COLOR_ACCENT : R_COLOR_SUCCESS, 1.0f);
                const auto title = label(content, chat.title, nullptr, 13.0f);
                Rlabel_set_ellipsis(title, R_TRUE);
                Rslot_set_fill(title, 1.0f);
                // A hairline in the colour of how it stands; the bar's fill is the theme's control.
                Rwidget_set_metric(button, R_METRIC_BORDER_WIDTH, 1.0f);
                Rwidget_set_color_role(button, R_COLOR_CONTROL_BORDER, waits ? R_COLOR_WARNING : works ? R_COLOR_ACCENT : R_COLOR_SUCCESS, waits || works ? 0.75f : 0.28f);
            }
            gap(log.days - at);
        }
    }
}

// ---- Asking -------------------------------------------------------------------------------------

Harness App::captain_harness() const {
    const int chosen = profile_store_.data.captain_harness;
    return chosen < 0 ? harness_ : static_cast<Harness>(chosen);
}

CaptainCrew App::captain_crew() const {
    CaptainCrew crew;
    for (const auto& agent : agents_) if (agent.name != "wiki-curator") crew.agents.emplace_back(agent.name, agent.description);
    for (const auto harness : kHarnesses) if (installed(harness)) crew.harnesses.push_back(harness);
    crew.harness = harness_;
    for (const auto& mission : endurance_workflows_) crew.missions.push_back(mission.name + (mission.recurrence.enabled ? ": " + captain_schedule_words(mission.recurrence) : ": started by hand"));
    for (const auto& entity : workspace_.knowledge().entities()) crew.facts.push_back(entity.id);
    crew.knowledge = knowledge_digest(workspace_.knowledge().entities(), 6000);
    return crew;
}

void App::ask_captain(const std::string& asked) {
    const auto first = asked.find_first_not_of(" \t\n");
    if (first == std::string::npos) return;
    const auto question = asked.substr(first, asked.find_last_not_of(" \t\n") - first + 1);
    stop_captain();
    // The last exchanges go along, so "and the other one?" means something.
    std::string earlier;
    for (size_t i = captain_turns_.size() > 3 ? captain_turns_.size() - 3 : 0; i < captain_turns_.size(); ++i)
        if (!captain_turns_[i].text.empty()) earlier += "PERSON: " + captain_turns_[i].question + "\nCAPTAIN: " + cut(captain_turns_[i].text, 1500) + "\n";
    CaptainTurn turn;
    turn.question = question;
    turn.crew = captain_crew();
    turn.harness = captain_harness();
    auto prepared = captain_ask(captain_library_, question, earlier, turn.crew, wall_now());
    turn.sources = std::move(prepared.sources);
    turn.doing = "Reading " + std::to_string(turn.sources.size()) + (turn.sources.size() == 1 ? " record…" : " records…");
    auto& past = captain_store_.asked;
    past.erase(std::remove(past.begin(), past.end(), question), past.end());
    past.insert(past.begin(), question);
    if (past.size() > 12) past.resize(12);
    try { captain_store_.save(); } catch (const std::exception&) {}

    RunOptions options;
    options.working_directory = workspace_.root();
    options.prompt = std::move(prepared.prompt);
    if (live_on_) options.prompt += live_guide();   // heard and not read
    options.read_only = true;
    options.harness = turn.harness;
    const auto& profile = profile_store_.data;
    const auto models = harness_models(options.harness), efforts = harness_efforts(options.harness);
    if (std::find(models.begin(), models.end(), profile.captain_model) != models.end()) options.model = profile.captain_model;
    if (std::find(efforts.begin(), efforts.end(), profile.captain_effort) != efforts.end()) options.effort = profile.captain_effort;
    std::string error;
    if (!captain_process_->start(options, error)) {
        turn.finished = true;
        turn.error = "The Captain could not be reached: " + error;
    }
    captain_editing_.clear();
    captain_turns_.push_back(std::move(turn));
    captain_turn_ = captain_turns_.size() - 1;
    captain_selected_ = -1;
    captain_go(CaptainView::Answer);
}

void App::stop_captain() {
    if (!captain_process_ || !captain_process_->running()) return;
    captain_process_->stop();
    captain_process_->drain();
    if (captain_turns_.empty() || captain_turns_.back().finished) return;
    auto& turn = captain_turns_.back();
    turn.finished = true;
    turn.reply = captain_reply(turn.text, turn.sources, turn.crew);
    if (turn.text.empty()) turn.error = "Stopped before it answered.";
}

void App::handle_captain_event(const ClaudeEvent& event, CaptainTurn& turn, const std::filesystem::path& root) {
    switch (event.kind) {
    case EventKind::AssistantDelta:
        if (event.parent_tool_id.empty()) turn.text += event.text;
        break;
    case EventKind::AssistantMessage:
        // The whole message replaces what streamed; words said before looking something up do not count.
        if (event.parent_tool_id.empty()) turn.text = event.text;
        break;
    case EventKind::ToolStarted: {
        turn.text.clear();
        auto file = event.detail;
        const auto prefix = root.string() + "/";
        if (file.rfind(prefix, 0) == 0) file.erase(0, prefix.size());
        turn.doing = file.empty() ? "Looking in the files…" : "Looking at " + cut(one_line(file), 70) + "…";
        break;
    }
    case EventKind::Error:
        turn.error = event.text;
        break;
    case EventKind::RunFinished:
        turn.finished = true;
        turn.cost = event.cost_usd;
        if (event.is_error) turn.error = event.text.empty() ? "The answer did not arrive." : cut(one_line(event.text), 300);
        else {
            if (turn.text.empty()) turn.text = event.text;
            turn.error.clear();   // a warning on the way is not a failure: it answered
        }
        break;
    default: break;
    }
}

bool App::drain_captain(HostedRun& process, std::vector<CaptainTurn>& turns, const std::filesystem::path& root) {
    const bool exited = !process.running();
    const auto events = process.drain();
    if (turns.empty() || turns.back().finished) return false;
    auto& turn = turns.back();
    for (const auto& event : events) if (!turn.finished) handle_captain_event(event, turn, root);
    if (exited && !turn.finished) {
        turn.finished = true;
        if (turn.text.empty() && turn.error.empty()) turn.error = "It ended without an answer.";
    } else if (events.empty()) {
        return false;
    }
    settle_captain_turn(turn);
    return true;
}

// What was written so far, as the panel shows it.
void App::settle_captain_turn(CaptainTurn& turn) {
    turn.reply = captain_reply(turn.text, turn.sources, turn.crew);
    if (turn.finished && turn.error.empty() && turn.reply.headline.empty() && turn.reply.plan.orders.empty() && turn.reply.creations.empty()) turn.error = "It ended without an answer.";
}

void App::update_captain_stream() {
    if (captain_turns_.empty()) return;
    auto& turn = captain_turns_.back();
    if (turn.finished && !captain_open() && !captain_unread_) {
        captain_unread_ = true;
        if (profile_store_.data.captain_sound && !Rwindow_is_active(window_) && landing_cue_.load(ui_dir() / "audio" / "landing.wav")) landing_cue_.play();
    }
    if (!captain_open() || captain_view_ != CaptainView::Answer || captain_turn_ + 1 != captain_turns_.size()) return;
    if (turn.finished) { captain_dirty_ = true; return; }
    if (!Rwidget_is_valid(captain_head_)) return;
    Rlabel_set_text(captain_head_, turn.reply.headline.c_str());
    Rlabel_set_text(captain_text_, turn.reply.body.c_str());
    Rwidget_set_visibility(captain_head_, turn.reply.headline.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(captain_text_, turn.reply.body.empty() ? R_COLLAPSED : R_VISIBLE);
    if (Rwidget_is_valid(captain_doing_)) Rlabel_set_text(captain_doing_, turn.text.empty() ? turn.doing.c_str() : turn.text.find("```orders") != std::string::npos ? "Writing the orders…" : turn.text.find("```create") != std::string::npos ? "Writing the proposal…" : "Answering…");
}

// ---- Going where a source is --------------------------------------------------------------------

void App::open_captain_chat(const std::filesystem::path& workspace, const std::string& thread) {
    close_captain();
    if (workspace != workspace_.root()) {
        open_workspace_tab(workspace);
        if (workspace != workspace_.root()) return;
    }
    if (const auto* saved = thread_store_.find(thread); saved && saved->archived) {
        set_status("That chat is archived · bring it back from Archived to open it");
        return;
    }
    if (encore_.on && encore_.active_group() && encore_slot_of(*encore_.active_group(), thread) >= 0) {
        // In Endurance it is shown where it already is.
        const int slot = encore_slot_of(*encore_.active_group(), thread);
        const auto& threads = encore_.active_group()->slots[static_cast<size_t>(slot)].threads;
        const auto at = std::find(threads.begin(), threads.end(), thread) - threads.begin();
        set_active_view(id("center.tabs"), 0);
        encore_focus(slot, static_cast<int>(at));
        return;
    }
    if (encore_.on) leave_encore();
    if (switch_chat(thread)) {
        set_active_view(id("center.tabs"), 0);
        Rwidget_focus(id("composer"));
    }
}

void App::open_captain_record(const CaptainRecord& source) {
    const auto record = source;   // closing or switching may replace the library it lives in
    if (record.kind == CaptainKind::Chat) return open_captain_chat(record.workspace, record.thread);
    close_captain();
    if (record.workspace != workspace_.root()) {
        open_workspace_tab(record.workspace);
        if (record.workspace != workspace_.root()) return;
    }
    switch (record.kind) {
    case CaptainKind::Change:
    case CaptainKind::Check: {
        const auto* task = checkpoint_store_.find(record.checkpoint);
        if (!task) { set_status("That task is no longer stored"); return; }
        run_close_checkpoint_id_ = record.checkpoint;
        Raction_fire("checkpoint.review", id("review.diff"));
        if (record.kind == CaptainKind::Check) {
            const auto failing = prove(task->checks).failing;
            open_verification(failing >= 0 ? failing : static_cast<int>(task->checks.size()) - 1);
        } else {
            show_review_part(0);
            show_review_file(record.path);
        }
        break;
    }
    case CaptainKind::Mission: {
        open_endurance();
        const auto& runs = endurance_.runs();
        const auto run = std::find_if(runs.begin(), runs.end(), [&](const auto& item) { return item.id == record.target; });
        const auto workflow = std::find_if(endurance_workflows_.begin(), endurance_workflows_.end(), [&](const auto& item) { return item.name == record.title; });
        if (run != runs.end() && workflow != endurance_workflows_.end()) {
            select_endurance_workflow(static_cast<int>(workflow - endurance_workflows_.begin()));
            const auto row = std::find(endurance_run_rows_.begin(), endurance_run_rows_.end(), record.target);
            if (row != endurance_run_rows_.end()) open_endurance_run(static_cast<int>(row - endurance_run_rows_.begin()));
        }
        break;
    }
    case CaptainKind::Decision:
    case CaptainKind::Knowledge: {
        if (!record.path.empty()) {
            const auto note = std::find_if(notes_.begin(), notes_.end(), [&](const auto& item) { return item.path.string() == record.path; });
            open_knowledge_view(1);
            if (note != notes_.end()) open_note(static_cast<int>(note - notes_.begin()));
            break;
        }
        open_memory_record(record.target);
        break;
    }
    default: break;
    }
}

// ---- Orders -------------------------------------------------------------------------------------

void App::launch_captain_plan(size_t count) {
    if (captain_turn_ >= captain_turns_.size() || captain_store_.plan.live()) return;
    if (!active_mission_id_.empty()) {
        set_status("Go back to the workspace first · orders run in the workspace");
        return;
    }
    auto plan = captain_turns_[captain_turn_].reply.plan;
    if (plan.orders.empty()) return;
    if (count < plan.orders.size()) plan.orders.resize(count);
    for (auto& order : plan.orders) order.state = "waiting";
    captain_store_.plan = std::move(plan);
    captain_turns_[captain_turn_].reply.plan = {};   // launched once
    captain_editing_.clear();
    advance_captain_plan();
    captain_go(CaptainView::Brief);
    const auto working = std::count_if(captain_store_.plan.orders.begin(), captain_store_.plan.orders.end(), [](const auto& order) { return order.state == "running"; });
    set_status(working > 0 ? std::to_string(working) + (working == 1 ? " order is" : " orders are") + " under way" : "The orders could not start");
}

// An order is an ordinary run of an ordinary chat: it is started the way the person would, in its
// own chat, and then left to work in the background while the chat on screen comes back.
bool App::start_captain_order(size_t index) {
    auto& order = captain_store_.plan.orders[index];
    const auto harness = harness_;
    const auto agent = lead_agent_;
    const auto mode = run_mode_;
    const auto view = active_view(id("center.tabs"));
    const auto back = ensure_current_thread();
    const auto focus = Rwindow_get_focused_widget(window_);
    // Someone may be writing or reading in that chat: their words, their place in them, what they
    // quoted or pasted, and where they had scrolled to are all there again afterwards.
    const auto composer = id("composer");
    const std::string draft = Rtext_editor_get_text(composer);
    int line = 0, column = 0;
    Rtext_editor_get_cursor(composer, &line, &column);
    const float offset = encore_scroll_state(id("transcript.scroll"));
    const auto images = std::exchange(composer_images_, {});
    const auto quoted = quoted_text_, quoted_who = quoted_who_;
    if (!quoted.empty()) clear_quote();
    Rtext_editor_set_text(composer, "");
    const auto task = order.task;
    const auto title = order.title;
    const bool continues = !order.thread.empty() && thread_store_.find(order.thread);
    bool there = true;
    if (continues) {
        there = order.thread == back || switch_chat(order.thread);
    } else {
        new_thread();
        there = current_thread_id_ != back;
        if (there) {
            harness_ = order.harness;
            if (!order.agent.empty()) lead_agent_ = order.agent;
        }
    }
    run_mode_ = order.read_only ? RunMode::Ask : RunMode::Build;
    const bool sent = there && send_words(task) && lead_process_->running();
    if (sent && !continues) {
        run_title_ = title;
        Rlabel_set_text(id("run.title"), cut(title, 36).c_str());
        save_thread();
    }
    // The run leaves with the agent, harness and mode it has now; the chat on screen then gets its own back.
    const auto thread = current_thread_id_;
    if (thread != back) switch_chat(back);
    harness_ = harness;
    lead_agent_ = agent;
    run_mode_ = mode;
    Rcombo_box_set_selected(id("harness"), static_cast<int>(harness_));
    Rcombo_box_set_selected(id("settings.harness"), static_cast<int>(harness_));
    Rcombo_box_set_selected(id("run.mode"), static_cast<int>(run_mode_));
    refresh_model_controls();
    refresh_lead_agent();
    set_active_view(id("center.tabs"), view);
    composer_images_ = images;
    Rtext_editor_set_text(composer, draft.c_str());
    Rtext_editor_set_cursor(composer, line, column);
    if (!quoted.empty()) {
        quote_text(quoted, quoted_who, "");
        set_active_view(id("center.tabs"), view);
    }
    encore_live_offset_ = offset;
    encore_live_frames_ = 4;
    if (Rwidget_is_valid(focus)) Rwidget_focus(focus);
    if (encore_.on) encore_layout();
    if (sent) captain_store_.plan.orders[index].thread = thread;
    return sent;
}

std::string App::captain_order_state(const std::string& thread) const {
    for (const auto& run : encore_runs_) {
        if (run->root != workspace_.root() || run->thread_id != thread) continue;
        if (!run->finished || run->curating) return run->finished ? "landed" : "running";
        return run->failed || !checks_hold(run->events) ? "failed" : "landed";
    }
    if (thread == current_thread_id_) {
        if (lead_process_->running()) return "running";
        if (last_run_failed_) return "failed";
        if (stored_run_close_ && stored_run_close_->stopped) return "stopped";
        if (const auto* task = stored_run_close_ ? checkpoint_store_.find(stored_run_close_->checkpoint_id) : nullptr; task && !prove(task->checks).ok()) return "failed";
        return "landed";
    }
    const auto* saved = thread_store_.find(thread);
    if (!saved) return "stopped";
    if (saved->failed) return "failed";
    if (saved->has_last_run_close && saved->last_run_close.stopped) return "stopped";
    if (const auto* task = saved->has_last_run_close ? checkpoint_store_.find(saved->last_run_close.checkpoint_id) : nullptr; task && !prove(task->checks).ok()) return "failed";
    return "landed";
}

void App::advance_captain_plan() {
    auto& plan = captain_store_.plan;
    if (!plan.live()) return;
    bool changed = false;
    for (auto& order : plan.orders) {
        if (order.state != "running") continue;
        const auto state = captain_order_state(order.thread);
        if (state == order.state) continue;
        order.state = state;
        changed = true;
    }
    const auto before = plan.orders;
    for (const auto index : captain_ready(plan)) {
        const bool started = start_captain_order(index);
        plan.orders[index].state = started ? "running" : "failed";
        changed = true;
    }
    for (size_t i = 0; i < plan.orders.size(); ++i) changed = changed || plan.orders[i].state != before[i].state;
    if (!changed) return;
    try { captain_store_.save(); } catch (const std::exception&) {}
    captain_dirty_ = true;
    if (plan.live()) return;
    const auto landed = std::count_if(plan.orders.begin(), plan.orders.end(), [](const auto& order) { return order.state == "landed"; });
    const auto trouble = std::find_if(plan.orders.begin(), plan.orders.end(), [](const auto& order) { return order.state == "failed"; });
    CaptainHail hail;
    hail.key = "plan" + std::to_string(wall_now());
    hail.yes = "Brief me";
    hail.no = "Later";
    hail.accept = [this] { open_captain(); };
    if (trouble != plan.orders.end()) {
        hail.failed = true;
        hail.title = "An order failed: " + cut(trouble->title, 60);
        const auto held = std::count_if(plan.orders.begin(), plan.orders.end(), [](const auto& order) { return order.state == "held"; });
        const auto* run = encore_run(trouble->thread);
        const std::string why = run && run->failed ? "Its run did not finish. " : "One of its checks does not pass. ";
        hail.detail = why + std::to_string(landed) + " of " + std::to_string(plan.orders.size()) + " landed." + (held ? " What depended on it did not start." : "");
        hail.yes = "Open its chat";
        hail.accept = [this, thread = trouble->thread] { open_captain_chat(workspace_.root(), thread); };
    } else if (landed == static_cast<std::ptrdiff_t>(plan.orders.size())) {
        hail.title = landed == 1 ? "Your order landed." : "All " + std::to_string(landed) + " orders landed.";
        hail.detail = plan.done.empty() ? "They wait for your review." : "You asked for: " + plan.done;
    } else return;
    captain_hail(std::move(hail));
}

// ---- Speaking first -----------------------------------------------------------------------------

void App::captain_hail(CaptainHail hail) {
    // The panel does not show two chats meeting in a file: that waits for it to close.
    if (captain_open() && hail.key.rfind("file:", 0) == 0) return;
    if (!captain_hailed_.insert(hail.key).second) return;
    if (captain_open()) { captain_dirty_ = true; return; }
    if (profile_store_.data.captain_sound && !Rwindow_is_active(window_)) {
        auto& cue = hail.failed ? failure_cue_ : landing_cue_;
        if (cue.load(ui_dir() / "audio" / (hail.failed ? "failure.wav" : "landing.wav"))) cue.play();
    }
    captain_hails_.push_back(std::move(hail));
    if (captain_hails_.size() == 1) show_captain_hail();
}

void App::show_captain_hail() {
    const bool shown = !captain_hails_.empty();
    Rwidget_set_visibility(id("captain.hail"), shown ? R_VISIBLE : R_COLLAPSED);
    Rwidget_invalidate(id("captain.mark"));
    refresh_captain_status();
    if (!shown) return;
    const auto& hail = captain_hails_.front();
    Rlabel_set_text(id("captain.hail.title"), hail.title.c_str());
    Rlabel_set_text(id("captain.hail.detail"), hail.detail.c_str());
    Rbutton_set_text(id("captain.hail.yes"), hail.yes.c_str());
    Rbutton_set_text(id("captain.hail.no"), hail.no.c_str());
}

void App::end_captain_hail(int choice) {
    if (captain_hails_.empty()) return;
    const auto hail = captain_hails_.front();
    captain_hails_.erase(captain_hails_.begin());
    show_captain_hail();
    if (choice == 1 && hail.accept) encore_pending_.push_back(hail.accept);
    if (choice == 0 && hail.refuse) encore_pending_.push_back(hail.refuse);
}

// Once a second: what the chats out of sight came to, and whether two of them meet in one file.
void App::watch_for_hails() {
    const auto& profile = profile_store_.data;
    const auto ordered = [&](const std::string& thread) {
        // Its own orders are told together, when the last one ends.
        return std::any_of(captain_store_.plan.orders.begin(), captain_store_.plan.orders.end(), [&](const auto& order) { return order.thread == thread; });
    };
    for (const auto& run : encore_runs_) {
        if (!run->finished || run->curating || run->root != workspace_.root()) continue;
        const auto key = run->thread_id + "#" + std::to_string(run->finished_at.time_since_epoch().count());
        if (captain_hailed_.count(key)) continue;
        const auto title = cut(run->title.empty() ? "A chat" : run->title, 50);
        // In Endurance the chat is already in sight.
        const auto* group = encore_.on ? encore_.active_group() : nullptr;
        const bool seen = group && encore_slot_of(*group, run->thread_id) >= 0;
        const auto digest = digest_run(run->events);
        const auto question = digest.messages.empty() ? std::string() : captain_question(digest.messages.back().text);
        const bool failed = run->failed || !checks_hold(run->events);
        CaptainHail hail;
        hail.key = key;
        hail.no = "Later";
        hail.accept = [this, thread = run->thread_id] { open_captain_chat(workspace_.root(), thread); };
        if (seen || (ordered(run->thread_id) && (failed || question.empty()))) { captain_hailed_.insert(key); continue; }
        if (failed && profile.captain_on_failure) {
            hail.failed = true;
            hail.title = title + (run->failed ? " did not finish." : " landed with a check that fails.");
            hail.detail = run->failed ? (digest.error.empty() ? "Its chat says how far it got." : cut(one_line(digest.error), 180)) : "Its chat shows what the check printed, and Fix it sends it back.";
            hail.yes = "Open its chat";
            captain_hail(std::move(hail));
        } else if (!question.empty() && profile.captain_on_question) {
            hail.title = title + " needs a decision.";
            hail.detail = question;
            hail.yes = "Answer";
            captain_hail(std::move(hail));
        } else {
            captain_hailed_.insert(key);
        }
    }
    if (!profile.captain_on_collision) return;
    struct Writer { std::string thread, title; std::set<std::string> files; std::chrono::steady_clock::time_point started; };
    std::vector<Writer> writers;
    const auto add = [&](const std::string& thread, const std::string& title, const std::vector<ClaudeEvent>& events, std::chrono::steady_clock::time_point started) {
        Writer writer{thread, title.empty() ? "A chat" : title, {}, started};
        for (const auto& event : events) if (auto file = written_file(event, workspace_.root()); !file.empty()) writer.files.insert(std::move(file));
        if (!writer.files.empty()) writers.push_back(std::move(writer));
    };
    if (lead_process_->running() && active_mission_id_.empty()) add(current_thread_id_, run_title_, run_events_, run_started_);
    for (const auto& run : encore_runs_) if (!run->finished && !run->curating && run->root == workspace_.root()) add(run->thread_id, run->title, run->events, run->started);
    for (size_t a = 0; a < writers.size(); ++a) for (size_t b = a + 1; b < writers.size(); ++b) {
        for (const auto& file : writers[a].files) {
            if (!writers[b].files.count(file)) continue;
            // The one that began later gives way.
            const auto& first = writers[a].started <= writers[b].started ? writers[a] : writers[b];
            const auto& second = &first == &writers[a] ? writers[b] : writers[a];
            CaptainHail hail;
            hail.key = "file:" + std::min(first.thread, second.thread) + std::max(first.thread, second.thread);
            hail.title = "Two chats are changing the same file.";
            hail.detail = "“" + cut(first.title, 40) + "” and “" + cut(second.title, 40) + "” both write " + file + ". I can pause the second and let it go on when the first lands.";
            hail.yes = "Pause the second";
            hail.no = "Let them run";
            hail.accept = [this, thread = second.thread, until = first.thread, file] { pause_for(thread, until, file); };
            captain_hail(std::move(hail));
            break;
        }
    }
}

// Stops a chat's run and leaves an order to go on with it once another chat has landed.
void App::pause_for(const std::string& thread, const std::string& until, const std::string& file) {
    if (captain_order_state(thread) != "running") return;
    if (thread == current_thread_id_) stop_run();
    else if (auto* run = encore_run(thread)) {
        for (auto& event : run->lead->drain()) run->events.push_back(std::move(event));
        run->lead->stop();
        run->finished = true;
        run->failed = false;
        run->finished_at = std::chrono::steady_clock::now();
        captain_hailed_.insert(run->thread_id + "#" + std::to_string(run->finished_at.time_since_epoch().count()));
        threads_dirty_ = true;
    }
    auto& plan = captain_store_.plan;
    if (!plan.live()) plan = {};
    const auto paused = encore_title(thread);
    auto first = std::find_if(plan.orders.begin(), plan.orders.end(), [&](const auto& order) { return order.thread == until; });
    if (first == plan.orders.end()) {
        CaptainOrder order;
        order.title = encore_title(until);
        order.thread = until;
        order.state = "running";
        plan.orders.push_back(std::move(order));
        first = plan.orders.end() - 1;
    }
    const int until_index = static_cast<int>(first - plan.orders.begin());
    const std::string again = "Continue where you left off. You were paused because another chat was changing " + file + ": read it again first, and keep what that chat did.";
    const auto own = std::find_if(plan.orders.begin(), plan.orders.end(), [&](const auto& order) { return order.thread == thread && order.state == "running"; });
    if (own != plan.orders.end()) {
        // It is one of the orders: it has not landed, and what waits for it goes on waiting.
        own->task = again;
        own->needs = {until_index};
        own->state = "waiting";
    } else {
        CaptainOrder order;
        order.title = "Go on with " + cut(paused, 60);
        order.task = again;
        order.thread = thread;
        order.needs = {until_index};
        order.state = "waiting";
        plan.orders.push_back(std::move(order));
    }
    try { captain_store_.save(); } catch (const std::exception&) {}
    set_status(cut(paused, 40) + " is paused · it goes on when " + cut(encore_title(until), 40) + " lands");
}

std::string App::captain_doing(const std::vector<ClaudeEvent>& events) const {
    for (auto event = events.rbegin(); event != events.rend(); ++event) {
        if (event->kind == EventKind::AssistantDelta && event->parent_tool_id.empty()) return "Writing its answer";
        if (event->kind != EventKind::ToolStarted || !event->parent_tool_id.empty()) continue;
        auto what = one_line(event->detail);
        const auto prefix = workspace_.root().string() + "/";
        if (what.rfind(prefix, 0) == 0) what.erase(0, prefix.size());
        if (!written_file(*event, workspace_.root()).empty()) return "Editing " + cut(what, 60);
        std::string name = event->name;
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const char* verb = name.find("read") != std::string::npos ? "Reading " : name.find("grep") != std::string::npos || name.find("glob") != std::string::npos || name.find("search") != std::string::npos ? "Searching " : "Running ";
        return verb + (what.empty() ? event->name : cut(what, 60));
    }
    return "Starting";
}

// ---- Every frame --------------------------------------------------------------------------------

void App::pump_captain() {
    if (!captain_process_) return;
    if (captain_reading_.valid() && captain_reading_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        CaptainLibrary read;
        bool good = true;
        try { read = captain_reading_.get(); } catch (const std::exception&) { good = false; }
        // Read for a workspace that was left meanwhile: this one is read in its turn.
        if (captain_reading_root_ != workspace_.root()) {
            read_captain_library();
            return;
        }
        if (good) captain_library_ = std::move(read);
        captain_read_once_ = true;
        apply_captain_live();
        captain_dirty_ = captain_dirty_ || (captain_open() && captain_view_ != CaptainView::Answer);
        if (const auto left = std::exchange(captain_left_, 0); left > 0 && !captain_open()) {
            const auto brief = captain_brief(captain_library_, left, wall_now(), captain_store_.set_aside);
            if (brief.since_last) {
                captain_store_.last_seen = std::min(captain_store_.last_seen, left);
                CaptainHail hail;
                hail.key = "back" + std::to_string(left);
                hail.title = captain_headline(brief.landed.size(), true, brief.needs.size(), 0);
                hail.detail = "First: " + cut(captain_library_.chats[brief.landed.front()].title, 80) + ".";
                hail.yes = "Brief me";
                hail.no = "Later";
                hail.accept = [this] { open_captain(); };
                captain_hail(std::move(hail));
            }
        }
    }
    if (drain_captain(*captain_process_, captain_turns_, captain_root_)) {
        update_captain_stream();
        // In a talk the Captain's answer is read too, once it is whole (its words can change until then).
        if (live_on_ && !captain_turns_.empty() && captain_turns_.back().finished && captain_turns_.back().error.empty()) {
            const auto& reply = captain_turns_.back().reply;
            LiveCutter cutter;
            auto sentences = cutter.feed(reply.headline + (reply.headline.empty() || std::string(".!?:").find(reply.headline.back()) != std::string::npos ? "\n" : ".\n") + reply.body);
            for (auto& last : cutter.finish()) sentences.push_back(std::move(last));
            live_quiet_ = false;
            live_say(std::move(sentences));
        }
    }
    pump_captain_seats();
    const auto now = std::chrono::steady_clock::now();
    if (now - captain_tick_ >= std::chrono::seconds(1)) {
        captain_tick_ = now;
        // Someone came back: the pointer moves again in this window after a long while.
        static const double away = [] { const char* value = std::getenv("STELLAR_IDE_CAPTAIN_AWAY"); return value ? std::atof(value) : 7200.0; }();
        if (Rwindow_is_active(window_) && scene_awake_ > captain_active_) {
            const auto gap = std::chrono::duration<double>(scene_awake_ - captain_active_).count();
            if (gap > away && profile_store_.data.captain_on_return) {
                captain_left_ = wall_now() - static_cast<std::int64_t>(std::chrono::duration<double>(now - captain_active_).count());
                save_thread();
                read_captain_library();
            }
            captain_active_ = scene_awake_;
        }
        advance_captain_plan();
        watch_for_hails();
        if (captain_open() && captain_view_ == CaptainView::Brief) {
            // The clocks of what is in flight, and whatever changed since the last second.
            std::string signature = std::to_string(lead_process_->running() ? static_cast<int>(std::chrono::duration<double>(now - run_started_).count()) : -1);
            size_t finished = 0;
            for (const auto& run : encore_runs_) {
                if (run->finished) ++finished;
                else signature += "," + std::to_string(static_cast<int>(std::chrono::duration<double>(now - run->started).count()));
            }
            signature += "/" + std::to_string(finished);
            if (signature != captain_live_signature_) {
                captain_live_signature_ = signature;
                apply_captain_live();
                captain_dirty_ = true;
            }
        }
    }
    refresh_captain_status();
    if (captain_away() && Rwindow_is_active(window_) && !Raccessibility_get_reduce_motion()) {
        Rwidget_invalidate(id("captain.mark"));
        Rwindow_request_redraw(window_);
    }
    if (!captain_open()) return;
    if (captain_dirty_) render_captain();
    // The panel is as tall as what it says, up to the window, and grows into it smoothly.
    float x, y, width, height, window_height = 0.0f;
    Rwidget_get_rect(Rwindow_get_content(window_), &x, &y, &width, &window_height);
    Rwidget_get_rect(id("captain.body"), &x, &y, &width, &height);
    if (height > 1.0f) {
        const float target = std::clamp(height + 44.0f, 90.0f, std::max(160.0f, window_height - 84.0f - kHead - (captain_view_ == CaptainView::Plan ? 48.0f : 36.0f)));
        const float next = Raccessibility_get_reduce_motion() || std::abs(target - captain_height_) < 1.0f ? target : captain_height_ + (target - captain_height_) * 0.34f;
        if (std::abs(next - captain_height_) > 0.01f) {
            captain_height_ = next;
            Rwidget_set_size(id("captain.scroll"), -1.0f, next);
            Rwindow_request_redraw(window_);
        }
    }
    if (captain_mood() != CaptainMood::Rest && !Raccessibility_get_reduce_motion()) {
        Rwidget_invalidate(id("captain.emblem"));
        Rwindow_request_redraw(window_);
    }
}

// ---- Settings -----------------------------------------------------------------------------------

void App::refresh_captain_settings() {
    if (!Rwindow_is_valid(window_)) return;
    const auto& profile = profile_store_.data;
    Rcombo_box_set_selected(id("captain.set.harness"), profile.captain_harness + 1);
    const auto harness = captain_harness();
    if (harness == Harness::Antigravity) ask_antigravity_models();
    const auto fill = [&](const char* name, const std::vector<std::string>& labels, const std::vector<std::string>& values, const std::string& chosen) {
        Rcombo_box_clear_items(id(name));
        for (const auto& text : labels) Rcombo_box_add_item(id(name), text.c_str());
        const auto found = std::find(values.begin(), values.end(), chosen);
        Rcombo_box_set_selected(id(name), found == values.end() ? 0 : static_cast<int>(found - values.begin()));
    };
    fill("captain.set.model", harness_model_labels(harness), harness_models(harness), profile.captain_model);
    fill("captain.set.effort", harness_effort_labels(harness), harness_efforts(harness), profile.captain_effort);
    Rlabel_set_text(id("captain.set.harness.note"), installed(harness) ? "Who answers when you ask. Changing it changes nothing in your chats."
        : (std::string(harness_label(harness)) + " is not installed here. Briefing and search still work; questions need a harness.").c_str());
    const std::pair<const char*, bool> switches[] = {
        {"chats", profile.captain_chats}, {"changes", profile.captain_changes}, {"knowledge", profile.captain_knowledge}, {"archived", profile.captain_archived},
        {"workspaces", profile.captain_workspaces}, {"on_question", profile.captain_on_question}, {"on_failure", profile.captain_on_failure},
        {"on_collision", profile.captain_on_collision}, {"on_return", profile.captain_on_return}, {"sound", profile.captain_sound}};
    for (const auto& [name, on] : switches) Rcheckbox_set_checked(id((std::string("captain.set.") + name).c_str()), on);
    const auto keys = id("settings.captain.keys");
    Rwidget_clear_children(keys);
    Rwidget_add_child(keys, controls::keycaps(window_, shortcut_label("captain.open")));
}

void App::change_captain_settings(Rid sender) {
    auto& profile = profile_store_.data;
    const auto pick = [](const std::vector<std::string>& values, int index) { return index >= 0 && index < static_cast<int>(values.size()) ? values[static_cast<size_t>(index)] : std::string(); };
    if (sender == id("captain.set.harness")) {
        const int chosen = Rcombo_box_get_selected(sender) - 1;
        if (chosen != profile.captain_harness) {
            profile.captain_harness = chosen;
            // Models belong to their harness.
            profile.captain_model = captain_harness() == Harness::ClaudeCode ? "haiku" : "";
            profile.captain_effort.clear();
            refresh_captain_settings();
        }
    } else if (sender == id("captain.set.model")) {
        profile.captain_model = pick(harness_models(captain_harness()), Rcombo_box_get_selected(sender));
    } else if (sender == id("captain.set.effort")) {
        profile.captain_effort = pick(harness_efforts(captain_harness()), Rcombo_box_get_selected(sender));
    } else {
        const std::pair<const char*, bool*> switches[] = {
            {"chats", &profile.captain_chats}, {"changes", &profile.captain_changes}, {"knowledge", &profile.captain_knowledge}, {"archived", &profile.captain_archived},
            {"workspaces", &profile.captain_workspaces}, {"on_question", &profile.captain_on_question}, {"on_failure", &profile.captain_on_failure},
            {"on_collision", &profile.captain_on_collision}, {"on_return", &profile.captain_on_return}, {"sound", &profile.captain_sound}};
        for (const auto& [name, value] : switches) if (sender == id((std::string("captain.set.") + name).c_str())) *value = Rcheckbox_is_checked(sender) != 0;
    }
    save_profile();
}

} // namespace stellar

namespace stellar {
// The veil is there exactly while one of its cards is: they are opened and closed in many places, so it is
// kept in step here, once a frame, and never set beside each of them.
void App::tick_card_veil() {
    bool any = confirming_;
    for (const char* card : {"command.palette", "recall.palette", "solo.new"}) any = any || Rwidget_get_visibility(id(card)) == R_VISIBLE;
    const auto veil = id("card.scrim");
    if ((Rwidget_get_visibility(veil) == R_VISIBLE) != any) Rwidget_set_visibility(veil, any ? R_VISIBLE : R_COLLAPSED);
}
} // namespace stellar
