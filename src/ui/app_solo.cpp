// Solo: a wall of chats with no project in front of them. It is one folder of Stellar's own (the
// desk, whose loose files are the Scratch) shown side by side, the same every day; each chat is
// given the folder it works in when it is made, every run is told what has been settled, and the
// Session panel shows what lies loose in the Scratch and what the chats have noted. Nothing here
// is emptied by itself. The files are src/core/solo.cpp's.
#include "app.hpp"
#include "controls.hpp"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <fstream>

namespace stellar {
namespace {

std::string home_path(const std::filesystem::path& path) {
    auto text = path.string();
    if (const char* home = std::getenv("HOME"); home && *home && text.rfind(home, 0) == 0) text = "~" + text.substr(std::string(home).size());
    return text;
}

std::string size_text(std::uintmax_t bytes) {
    if (bytes < 1024) return std::to_string(bytes) + " B";
    if (bytes < 1024 * 1024) return std::to_string((bytes + 512) / 1024) + " KB";
    return std::to_string((bytes + 512 * 1024) / (1024 * 1024)) + " MB";
}

std::string ago(const std::filesystem::path& path) {
    std::error_code error;
    const auto time = std::filesystem::last_write_time(path, error);
    if (error) return {};
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(std::filesystem::file_time_type::clock::now() - time).count();
    if (seconds < 90) return "a minute ago";
    if (seconds < 3600) return std::to_string(seconds / 60) + " min ago";
    if (seconds < 86400) return std::to_string(seconds / 3600) + " h ago";
    return std::to_string(seconds / 86400) + " d ago";
}

Rid label(Rid parent, const std::string& text, float size, bool muted) {
    const auto made = Rwidget_add_child(parent, Rlabel_create(text.c_str()));
    Rlabel_set_text_size(made, size);
    if (muted) Rwidget_set_class(made, "muted");
    return made;
}

} // namespace

void App::setup_solo() {
    Rtext_input_set_committed_callback(id("solo.note"), [](Rid input, const char* text, void* user) {
        auto& app = *static_cast<App*>(user);
        std::string words = text ? text : "";
        if (words.find_first_not_of(" \t\n") == std::string::npos || !app.solo_.solo) return;
        const auto place = app.solo_memory_place();
        auto notes = app.solo_.notes(place);
        notes.push_back({words, "you", false});
        app.solo_.write_notes(notes, place);
        Rtext_input_set_text(input, "");
        app.encore_pending_.push_back([&app] { app.render_solo_panel(); });
        app.set_status("Noted · every chat that works there knows it from its next message");
    }, this);
    // (the list of sessions about to be emptied, from the time Solo emptied them: nothing is emptied now)
    std::error_code error;
    std::filesystem::remove(solo_home() / ".announced", error);
}

void App::load_solo() {
    solo_ = SoloStore(workspace_.root());
    solo_.load();
    Rwidget_set_visibility(id("solo.button"), solo_.solo ? R_VISIBLE : R_COLLAPSED);
    if (!solo_.solo) {
        Rwidget_set_visibility(id("solo.panel"), R_COLLAPSED);
        close_solo_picker();
    }
    solo_panel_shown_.clear();
    // The empty chat names its place: the Scratch in solo, the project's folder elsewhere.
    refresh_chat_empty();
}

// Opens the desk (or the earlier day's session given) as a tab, with its chats side by side.
void App::open_solo(const std::filesystem::path& session) {
    std::filesystem::path folder;
    try {
        folder = session.empty() ? solo_desk(solo_home()) : session;
    } catch (const std::exception& error) {
        set_status(std::string("Solo could not make its folder: ") + error.what());
        return;
    }
    open_workspace_tab(folder);
    if (SessionStore::normalize(workspace_.root()) != SessionStore::normalize(folder) || !solo_.solo) return;
    if (!encore_.on) enter_encore();
    set_status("Solo · each chat works where you put it · Alt+N for another chat");
}

bool App::solo_action(Rid, const std::string& name) {
    if (name == "solo.open") open_solo();
    else if (name == "solo.tab") solo_jump();
    else if (name == "solo.panel") toggle_solo_panel();
    else if (name == "solo.next") solo_next_waiting();
    else if (name == "solo.harness") encore_pending_.push_back([this] { solo_open_harness(ensure_current_thread()); });
    else if (name == "solo.new") {
        if (!encore_.on) set_status("Side by side is off · Ctrl+Alt+E turns it on");
        else solo_new_chat(false);
    } else if (name == "solo.new.stack") {
        if (!encore_.on) set_status("Side by side is off · Ctrl+Alt+E turns it on");
        else solo_new_chat(true);
    } else return false;
    return true;
}

// The desk is the tab before the tabs; a session of an earlier day is a tab like any other.
bool App::solo_pinned(const std::filesystem::path& root) const {
    return SessionStore::normalize(root) == SessionStore::normalize(solo_place(solo_home()));
}

// To solo from a project, and from solo back to the project one came from.
void App::solo_jump() {
    if (solo_.solo && solo_pinned(workspace_.root())) {
        const int back = solo_back_.empty() ? -1 : session_.find(SessionStore::normalize(solo_back_));
        if (back >= 0) activate_workspace_tab(back);
        return;
    }
    solo_back_ = workspace_.root();
    open_solo();
}

// The solo tab, first among the tabs: the open one while one is in solo, with the number of chats;
// from a project a tab like the others, with a dot when a chat there works or waits. It is drawn
// the same before the desk has been opened.
void App::refresh_solo_tab() {
    const auto today = SessionStore::normalize(solo_place(solo_home()));
    const bool open = session_.find(today) >= 0;
    const bool here = solo_.solo && solo_pinned(workspace_.root());   // (the very test the strip uses for the open tab's shape)
    int chats = 0;
    if (here) if (const auto* group = encore_.active_group()) for (const auto& slot : group->slots) chats += static_cast<int>(slot.threads.size());
    // While one is in solo the dot says a chat other than the one in focus waits (looked at twice a second).
    if (!here) solo_waiting_ = 0;
    else if (const auto now = std::chrono::steady_clock::now(); now - solo_waiting_looked_ > std::chrono::milliseconds(500)) {
        solo_waiting_looked_ = now;
        solo_waiting_ = 0;
        if (const auto* group = encore_.active_group())
            for (size_t s = 0; s < group->slots.size(); ++s)
                for (size_t t = 0; t < group->slots[s].threads.size(); ++t) {
                    if (static_cast<int>(s) == group->focus && static_cast<int>(t) == group->slots[s].top) continue;
                    if (const auto state = encore_state(group->slots[s].threads[t]); !state.running && state.role == R_COLOR_WARNING && state.text.find("Needs you") != std::string::npos) ++solo_waiting_;
                }
    }
    auto* background = here || !open ? nullptr : detached_run(today);
    const int state = solo_waiting_ > 0 ? 2 : !background ? 0 : run_asks(*background) || background->finished ? 2 : 1;
    const auto shown = std::to_string(open) + std::to_string(here) + ":" + std::to_string(chats) + ":" + std::to_string(state);
    // The folder shape under the open tab is set when the strip is built (refresh_workspace_tabs). If solo
    // became the open one after that (at startup the strip is built before the session is known to be solo),
    // the strip is built again, so the open tab is never left without its shape.
    if (const auto solo_cell = id("solo.tab.cell"); here != (workspace_glue_.cell == solo_cell)) workspace_tabs_dirty_ = true;
    if (shown == solo_tab_shown_) return;
    solo_tab_shown_ = shown;
    // Styled as refresh_workspace_tabs styles a tab: the open one whole, the others a step back,
    // and no fill of its own under the pointer (the folder tab that rises is its hover).
    const auto tab = id("solo.tab"), cell = id("solo.tab.cell");
    Rborder_set_background(cell, 0.0f, 0.0f, 0.0f, 0.0f);
    Rborder_set_outline(cell, 0, 0.0f, 0.0f, 0.0f, 0.0f);
    Rwidget_set_class(tab, here ? "workspace-tab" : "header-action");
    Rwidget_set_color(tab, R_COLOR_CONTROL_HOVERED, 0.0f, 0.0f, 0.0f, 0.0f);
    Rwidget_set_color(tab, R_COLOR_CONTROL_PRESSED, 0.0f, 0.0f, 0.0f, 0.0f);
    Rwidget_set_metric(tab, R_METRIC_PADDING_X, 8.0f);
    Rwidget_set_opacity(tab, here ? 1.0f : 0.72f);
    // (the Scratch's sign, drawn: it moves under the pointer and is in the accent while solo is open)
    if (!moving_icons_.count("solo.tab.mark")) bind_moving_icon(id("solo.tab.mark"), tab, "solo.tab.mark", "scratch");
    moving_icons_["solo.tab.mark"].accent = here;
    Rlabel_set_text(id("solo.tab.count"), std::to_string(chats).c_str());
    Rwidget_set_visibility(id("solo.tab.count"), here && chats > 0 ? R_VISIBLE : R_COLLAPSED);
    const auto dot = id("solo.tab.dot");
    Rwidget_set_color_role(dot, R_COLOR_PANEL, state == 2 ? R_COLOR_WARNING : R_COLOR_ACCENT, 1.0f);
    Rwidget_set_visibility(dot, state > 0 ? R_VISIBLE : R_COLLAPSED);
    const std::string said = here ? "solo, " + std::to_string(chats) + (chats == 1 ? " chat" : " chats") + (solo_waiting_ > 0 ? ", " + std::to_string(solo_waiting_) + (solo_waiting_ == 1 ? " waits for you" : " wait for you") : std::string()) + ", you are here" :
        state == 2 ? "solo, a chat waits for you" : state == 1 ? "solo, a chat is working" : open ? "solo" : "solo, not open";
    Rwidget_set_accessible_name(id("solo.tab"), said.c_str());
    Rwidget_set_tooltip(id("solo.tab"), here && solo_waiting_ > 0 ? "solo · a chat waits for you: Alt+J goes to it" : here ? "solo · Alt+` goes back to the project you came from" :
        "solo: your chats, each in its folder, where you left them (Alt+`)");
}

// Where a chat works, as its tile says it: "Scratch", or the folder by its name and the branch it
// is on ("raven · main"). The whole path is in the tooltip.
std::string App::solo_where(const std::string& thread) const {
    const auto folder = solo_.folder(thread);
    if (folder == solo_.root()) return "Scratch";
    // (a chat from the time Solo opened a folder a day still works in that day's: "Scratch · Dec 21")
    if (const auto day = solo_label(folder); day.rfind("solo · ", 0) == 0) return "Scratch" + day.substr(4);
    // (the branch is read from the repository's HEAD, at most once every two seconds a folder)
    static std::map<std::string, std::pair<std::chrono::steady_clock::time_point, std::string>> branches;
    auto& known = branches[folder.string()];
    if (const auto now = std::chrono::steady_clock::now(); known.first == std::chrono::steady_clock::time_point{} || now - known.first > std::chrono::seconds(2))
        known = {now, solo_branch(folder)};
    const auto name = folder.filename().empty() ? home_path(folder) : folder.filename().string();
    return known.second.empty() ? name : name + " · " + known.second;
}

// What the chat's folder has changed since its last commit, in the reader: the files and the diff,
// as git says them. It is the folder's state, whoever changed it, not this chat's own work alone.
void App::solo_show_changes(const std::string& thread) {
    const auto folder = solo_.folder(thread);
    const auto where = solo_where(thread);
    const auto changes = solo_changes(folder);
    if (!changes.repository) {
        set_status(where + " is not a repository · there is no last commit to compare it with");
        return;
    }
    if (changes.files == 0) {
        set_status("Nothing has changed in " + where + " since its last commit");
        return;
    }
    open_text_reader("Changes in " + where, std::to_string(changes.files) + (changes.files == 1 ? " file since the last commit" : " files since the last commit"), changes.text);
}

// Alt+T: the chat's own harness, whole, in the place of the talk: its program started in the chat's
// folder and, when the chat has a session there, on that session, so the talk goes on with every
// command and screen the chat's composer cannot show (/resume, plan mode, its own questions).
// Alt+T again goes back to the talk, and the harness keeps running behind. What is said there is
// the harness's own record: the talk here does not show it, but its next message continues the
// same session. Not while the chat works, so two do not write one session.
void App::solo_open_harness(const std::string& thread) {
    if (thread.empty()) return;
    const auto where = solo_.solo ? solo_where(thread) : workspace_.name();
    if (!harness_open(thread) && encore_state(thread).running) {
        set_status("This chat is working · open its harness once it has finished, so two do not write the same session");
        return;
    }
    const auto* saved = thread_store_.find(thread);
    const bool here = thread == current_thread_id_;
    const auto harness = here ? harness_ : saved ? saved->harness : harness_;
    auto session = here ? session_id_ : saved ? saved->session_id : std::string();
    // (a session's name goes into a shell's line: only what a name is made of)
    if (session.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != std::string::npos) session.clear();
    // Every harness opens as its own program; the ones that take a session by name go on from the chat's.
    const std::string program = harness_label(harness);
    std::string command = harness_executable(harness);
    if (session.empty()) {}
    else if (harness == Harness::ClaudeCode) command += " --resume " + session;
    else if (harness == Harness::KimiCode) command += " --session " + session;
    else if (harness == Harness::Codex) command += " resume " + session;
    else if (harness == Harness::Copilot || harness == Harness::Grok || harness == Harness::Cursor) command += " --resume " + session;
    else if (harness == Harness::Antigravity) command += " --conversation " + session;
    else session.clear();
    // Claude Code says how it stands as it goes (running, waiting for the person, done): the chat's header follows it.
    std::filesystem::path state_file, settings_file;
    if (harness == Harness::ClaudeCode && !harness_open(thread)) {
        std::error_code failed;
        const char* runtime = std::getenv("XDG_RUNTIME_DIR");
        const auto home = (runtime && *runtime ? std::filesystem::path(runtime) : std::filesystem::temp_directory_path(failed)) / "stellar-harness";
        std::filesystem::create_directories(home, failed);
        char name[24];
        std::snprintf(name, sizeof name, "%016zx", std::hash<std::string>{}(harness_place(thread)));
        const auto settings = solo_harness_settings(home / (std::string(name) + ".state"));
        if (!failed && !settings.empty() && home.string().find('\'') == std::string::npos) {
            state_file = home / (std::string(name) + ".state");
            settings_file = home / (std::string(name) + ".json");
            std::filesystem::remove(state_file, failed);
            std::ofstream(settings_file) << settings;
            command = std::string(harness_executable(harness)) + " --settings '" + settings_file.string() + "'" + command.substr(std::string(harness_executable(harness)).size());
        }
    }
    const auto folder = solo_.solo ? solo_.folder(thread) : workspace_.root();
    const int shown = toggle_harness(thread, folder.string(), command, state_file, settings_file);
    if (shown < 0) set_status("No shell could be started in " + folder.string());
    else if (shown == 0) set_status("Back in the talk · the harness keeps running behind (Alt+T)");
    else if (harness_shells_[harness_place(thread)].arriving) set_status("Opening " + program + " in " + where + "…");
    else set_status(program + " itself, in " + where + (session.empty() ? "" : " · on this chat's session") + " · Alt+T goes back to the talk, /exit leaves it");
    Rwindow_request_redraw(window_);
}

// The folder whose memory the Session panel shows and adds to: the one the chat in focus works in.
std::filesystem::path App::solo_memory_place() const {
    return current_thread_id_.empty() ? solo_.root() : solo_.folder(current_thread_id_);
}

// `stellar solo` in a terminal: solo comes to the front with a new chat that works in that folder.
void App::solo_from_shell(const std::filesystem::path& folder) {
    std::error_code error;
    if (!std::filesystem::is_directory(folder, error)) return;
    if (!(solo_.solo && solo_pinned(workspace_.root()))) {
        solo_back_ = workspace_.root();
        open_solo();
    } else if (!encore_.on) enter_encore();
    const auto where = folder.string();
    encore_pending_.push_back([this, where] {
        if (!solo_.solo || !encore_.on) return;
        solo_pick_thread_.clear();
        solo_pick_stack_ = false;
        solo_give(where);
    });
}

// The folders a chat can be sent to by name: the ones chats were given lately, the open
// workspaces and the recent spaces, each name once (the first that has it), and only what is there.
std::vector<std::string> App::solo_folders() const {
    std::vector<std::string> folders, names;
    const auto start = SessionStore::normalize(SessionStore::start_place());
    const auto offer = [&](const std::filesystem::path& folder) {
        std::error_code error;
        const auto name = folder.filename().string();
        if (name.empty() || solo_is(folder) || SessionStore::normalize(folder) == start || !std::filesystem::is_directory(folder, error)) return;
        if (std::find(names.begin(), names.end(), name) != names.end()) return;
        names.push_back(name);
        folders.push_back(folder.string());
    };
    for (const auto& folder : solo_.recent) offer(folder);
    for (const auto& tab : session_.tabs()) offer(tab);
    for (const auto& space : session_.recent()) offer(space);
    return folders;
}

// Whether @ at the very start of this composer offers folders: Chat's own, in solo, before the chat's first message.
bool App::solo_offers_folders(Rid editor) const {
    return solo_.solo && editor == id("composer") && thread_messages_.empty() && !current_thread_id_.empty();
}

// "@raven fix the tests" as the first message of a chat in solo: the chat works in raven, among
// the folders used lately and the open workspaces, and the word is not sent.
void App::solo_name_folder(std::string& prompt) {
    if (!solo_.solo || current_thread_id_.empty() || !thread_messages_.empty() || prompt.empty() || prompt[0] != '@') return;
    const auto folder = solo_named_folder(prompt, solo_folders());
    if (folder.empty()) return;
    solo_.set_folder(current_thread_id_, folder);
    try {
        solo_.save();
    } catch (const std::exception&) {
    }
    encore_pending_.push_back([this] { if (encore_.on && encore_switch_.stage == 0) encore_layout(true); });
}

// Alt+J: to the chat on the wall that needs the person. One that asks comes before one that lost
// its signal, and that before one that landed unread; among equals, the next after the one in focus.
void App::solo_next_waiting() {
    if (!encore_.on && !solo_.solo) {
        // From a project with no wall: solo is where the chats are.
        solo_jump();
        encore_pending_.push_back([this] { if (solo_.solo && encore_.on) solo_next_waiting(); });
        return;
    }
    if (!encore_.on) enter_encore();
    const auto* group = encore_.active_group();
    if (!group || group->slots.empty() || encore_switch_.stage != 0) return;
    const int count = static_cast<int>(group->slots.size()), focus = std::clamp(group->focus, 0, count - 1);
    int best = 0, slot_found = -1, index_found = -1;
    for (int step = 1; step <= count; ++step) {
        const int slot = (focus + step) % count;
        const auto& place = group->slots[static_cast<size_t>(slot)];
        for (int index = 0; index < static_cast<int>(place.threads.size()); ++index) {
            if (slot == focus && index == place.top) continue;   // (the one being looked at)
            const auto state = encore_state(place.threads[static_cast<size_t>(index)]);
            const int weight = state.running ? 0 : state.role == R_COLOR_WARNING && state.text.find("Needs you") != std::string::npos ? 3 :
                state.role == R_COLOR_DANGER ? 2 : state.text.find("unread") != std::string::npos ? 1 : 0;
            if (weight > best) best = weight, slot_found = slot, index_found = index;
        }
    }
    if (slot_found < 0) {
        set_status("No other chat waits for you");
        return;
    }
    const auto title = encore_title(group->slots[static_cast<size_t>(slot_found)].threads[static_cast<size_t>(index_found)]);
    encore_focus(slot_found, index_found);
    set_status(title + (best == 3 ? " waits for you" : best == 2 ? " lost its signal" : " landed") + " · Alt+J for the next");
}

void App::solo_new_chat(bool stack) {
    if (!solo_.solo) {
        encore_add_chat(stack);
        return;
    }
    // No card before the first word: the chat starts in the folder used last (the Scratch when
    // there is none), and its chip changes that until its first message.
    std::string folder;
    std::error_code error;
    for (const auto& recent : solo_.recent)
        if (std::filesystem::is_directory(recent, error)) { folder = recent; break; }
    solo_pick_thread_.clear();
    solo_pick_stack_ = stack;
    solo_give(folder);
}

void App::open_solo_picker(const std::string& thread, bool stack) {
    if (!solo_.solo) return;
    if (!thread.empty()) {
        // A chat keeps its folder once it has its first message: its history lives there.
        const auto* saved = thread_store_.find(thread);
        const bool spoken = thread == current_thread_id_ ? !thread_messages_.empty() || lead_process_->running() : saved && !saved->messages.empty();
        if (spoken) {
            set_status("This chat works in " + solo_where(thread) + " · a chat keeps its folder; open another to work elsewhere (Alt+N)");
            return;
        }
    }
    solo_pick_thread_ = thread;
    solo_pick_stack_ = stack;
    solo_pick_index_ = 0;
    solo_pick_folders_.assign(1, std::string());
    const auto offer = [&](const std::filesystem::path& folder) {
        const auto text = folder.lexically_normal().string();
        std::error_code error;
        if (solo_pick_folders_.size() >= 6 || !std::filesystem::is_directory(folder, error) || solo_is(folder)) return;
        if (std::find(solo_pick_folders_.begin(), solo_pick_folders_.end(), text) == solo_pick_folders_.end()) solo_pick_folders_.push_back(text);
    };
    for (const auto& folder : solo_.recent) offer(folder);
    const auto start = SessionStore::normalize(SessionStore::start_place());
    for (const auto& tab : session_.tabs()) if (SessionStore::normalize(tab) != start) offer(tab);
    if (!solo_pick_open_) remember_overlay_focus();
    solo_pick_open_ = true;
    Rlabel_set_text(id("solo.new.title"), thread.empty() ? "New chat" : "Where this chat works");
    Rwidget_set_visibility(id("solo.new"), R_VISIBLE);
    render_solo_picker();
}

void App::close_solo_picker() {
    if (!solo_pick_open_) return;
    solo_pick_open_ = false;
    Rwidget_set_visibility(id("solo.new"), R_COLLAPSED);
    restore_overlay_focus();
}

void App::render_solo_picker() {
    const auto body = id("solo.new.body");
    Rwidget_clear_children(body);
    label(body, "Where it works", 12, true);
    const int rows = static_cast<int>(solo_pick_folders_.size()) + 1;
    solo_pick_index_ = std::clamp(solo_pick_index_, 0, rows - 1);
    for (int index = 0; index < rows; ++index) {
        const bool scratch = index == 0, other = index == rows - 1;
        const auto folder = other ? std::filesystem::path() : std::filesystem::path(solo_pick_folders_[static_cast<size_t>(index)]);
        const std::string title = scratch ? "Scratch" : other ? "Another folder…" : home_path(folder);
        const std::string detail = scratch ? "No project. A temporary folder, ready at once." : other ? "Pick any folder on this computer" :
            std::filesystem::exists(folder / ".git") ? "A repository" : "A folder";
        const auto row = Rwidget_add_child(body, controls::button("", index == solo_pick_index_ ? controls::Button::Quiet : controls::Button::Flat));
        Rwidget_set_size(row, -1.0f, 46.0f);
        Rslot_set_halign(row, R_HALIGN_FILL);
        Rwidget_set_accessible_name(row, (title + ". " + detail).c_str());
        Rwidget_set_user_handle(row, reinterpret_cast<void*>(static_cast<std::uintptr_t>(index)));
        Rbutton_set_clicked_callback(row, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const int index = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            app.encore_pending_.push_back([&app, index] { app.solo_choose(index); });
        }, this);
        const auto face = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
        Rwidget_set_hit_testable(face, R_FALSE);
        Rpanel_set_spacing(face, 10.0f);
        Rslot_set_valign(face, R_VALIGN_CENTER);
        Rslot_set_padding(face, 10, 0, 10, 0);
        // Its sign on a tile, drawn and moving under the pointer: the Scratch's own in the accent, a folder's quiet.
        const auto tile = Rwidget_add_child(face, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(tile, 34.0f, 34.0f);
        Rborder_set_corner_radius(tile, 10, 10, 10, 10);
        Rwidget_set_color_role(tile, R_COLOR_PANEL, scratch ? R_COLOR_ACCENT : R_COLOR_TEXT, scratch ? 0.16f : 0.06f);
        Rslot_set_valign(tile, R_VALIGN_CENTER);
        const auto icon = Rwidget_add_child(tile, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(icon, 20.0f, 20.0f);
        Rslot_set_halign(icon, R_HALIGN_CENTER);
        Rslot_set_valign(icon, R_VALIGN_CENTER);
        const auto key = "solo.pick." + std::to_string(index);
        bind_moving_icon(icon, row, key, scratch ? "scratch" : "files");
        moving_icons_[key].accent = scratch;
        const auto words = Rwidget_add_child(face, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(words, 1.0f);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        label(words, title, 13, false);
        label(words, detail, 12, true);
    }
    if (!solo_pick_thread_.empty()) return;
    const auto* group = encore_.active_group();
    const bool full = group && static_cast<int>(group->slots.size()) >= kEncoreMaxSlots;
    label(body, "Where it sits", 12, true);
    const auto sits = Rwidget_add_child(body, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(sits, 6.0f);
    const auto choice = [&](const char* text, bool stack) {
        const bool chosen = (solo_pick_stack_ || full) == stack;
        const auto button = Rwidget_add_child(sits, controls::button(text, chosen ? controls::Button::Quiet : controls::Button::Flat));
        Rslot_set_fill(button, 1.0f);
        Rwidget_set_enabled(button, stack || !full ? R_TRUE : R_FALSE);
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(static_cast<std::uintptr_t>(stack ? 1 : 0)));
        Rbutton_set_clicked_callback(button, [](Rid pressed, void* user) {
            auto& app = *static_cast<App*>(user);
            const bool stack = Rwidget_get_user_handle(pressed) != nullptr;
            app.encore_pending_.push_back([&app, stack] {
                app.solo_pick_stack_ = stack;
                app.render_solo_picker();
            });
        }, this);
    };
    choice(full ? "A place of its own (the four are taken)" : "A place of its own", false);
    choice("Stacked on this chat", true);
    label(body, "Tab changes where it sits.", 12, true);
}

void App::solo_choose(int index) {
    const int rows = static_cast<int>(solo_pick_folders_.size()) + 1;
    if (!solo_pick_open_ || index < 0 || index >= rows) return;
    if (index < rows - 1) return solo_give(solo_pick_folders_[static_cast<size_t>(index)]);
    RFileDialogDesc desc{};
    desc.parent = window_;
    desc.title = "Where this chat works";
    const auto start = !solo_.recent.empty() ? std::filesystem::path(solo_.recent.front()).parent_path().string() :
        std::string(std::getenv("HOME") ? std::getenv("HOME") : "/");
    desc.directory = start.c_str();
    desc.flags = 0;
    const char* selected = Rfile_dialog_select_folder(&desc);
    if (!selected) return;
    solo_give(selected);
}

// Gives the chosen folder ("" is the Scratch) to the chat being asked about, making it when it is new.
void App::solo_give(const std::string& folder) {
    auto thread = solo_pick_thread_;
    const bool stack = solo_pick_stack_;
    close_solo_picker();
    const auto where = folder.empty() ? solo_.root() : std::filesystem::path(folder);
    if (thread.empty()) {
        // The new chat has its folder before it is drawn: encore_add_chat takes it from here.
        solo_next_folder_ = where.string();
        thread = encore_add_chat(stack);
        solo_next_folder_.clear();
        if (thread.empty()) return;
    } else {
        solo_.set_folder(thread, where);
        try {
            solo_.save();
        } catch (const std::exception& error) {
            set_status(std::string("The chat's folder could not be saved: ") + error.what());
        }
        if (encore_switch_.stage == 0) encore_layout(true);
    }
    solo_focus_wait_ = 12;   // the caret goes to its composer once the wall has settled
    set_status("This chat works in " + solo_where(thread) + (folder.empty() ? " · what it makes stays out of your projects" : " · its chip changes that before the first message"));
}

// The keys of a wall of chats. Alt and an arrow go to the chat beside (with Shift, they move this
// one there); Alt+N a new chat, Alt+Z this chat alone and back, Alt+W off the wall, Alt+S the Session
// panel, Alt+J the chat that waits for the person, Alt+T the chat's harness itself in the place of its talk, and back.
bool App::solo_key(const REvent* event) {
    const auto modifiers = event->modifiers & (R_MOD_ALT | R_MOD_CTRL | R_MOD_SHIFT | R_MOD_SUPER);
    if (solo_pick_open_ && modifiers == 0) {
        const int rows = static_cast<int>(solo_pick_folders_.size()) + 1;
        if (event->key == R_KEY_ESCAPE) close_solo_picker();
        else if (event->key == R_KEY_UP) solo_pick_index_ = (solo_pick_index_ + rows - 1) % rows, render_solo_picker();
        else if (event->key == R_KEY_DOWN) solo_pick_index_ = (solo_pick_index_ + 1) % rows, render_solo_picker();
        else if (event->key == R_KEY_TAB) solo_pick_stack_ = !solo_pick_stack_, render_solo_picker();
        else if (event->key == R_KEY_ENTER) {
            const int index = solo_pick_index_;
            encore_pending_.push_back([this, index] { solo_choose(index); });
        } else return false;
        return true;
    }
    if (modifiers != R_MOD_ALT && modifiers != (R_MOD_ALT | R_MOD_SHIFT)) return false;
    if (event->key == R_KEY_GRAVE && modifiers == R_MOD_ALT) {
        encore_pending_.push_back([this] { solo_jump(); });
        return true;
    }
    const bool shift = modifiers != R_MOD_ALT;
    auto* group = encore_.active_group();
    if (event->key == R_KEY_J && !shift && (encore_.on || solo_.solo || session_.find(SessionStore::normalize(solo_place(solo_home()))) >= 0)) {
        encore_pending_.push_back([this] { solo_next_waiting(); });
        return true;
    }
    if (event->key == R_KEY_T && !shift && solo_.solo) {
        encore_pending_.push_back([this] { solo_open_harness(ensure_current_thread()); });
        return true;
    }
    if (event->key == R_KEY_S && !shift && solo_.solo) {
        toggle_solo_panel();
        return true;
    }
    if (event->key == R_KEY_Z && !shift && (encore_.on || solo_.solo) && group && !group->slots.empty()) {
        // This chat alone, and back to the wall.
        if (encore_.on) encore_maximize(group->focus);
        else enter_encore();
        return true;
    }
    if (!encore_.on || !group || group->slots.empty()) return false;
    const int count = static_cast<int>(group->slots.size()), focus = std::clamp(group->focus, 0, count - 1);
    if (event->key == R_KEY_N) {
        if (solo_.solo) solo_new_chat(shift);
        else encore_add_chat(shift);
        return true;
    }
    if (event->key == R_KEY_W && !shift) {
        encore_close(focus);
        return true;
    }
    const bool left = event->key == R_KEY_LEFT, right = event->key == R_KEY_RIGHT, up = event->key == R_KEY_UP, down = event->key == R_KEY_DOWN;
    if (!left && !right && !up && !down) return false;
    // The places as encore_layout sets them: two side by side (one above the other in a tall
    // window), three as two above and one across, four as the quarters.
    int target = -1;
    if (count == 2) {
        const bool stacked = encore_portrait_;
        if ((stacked ? down : right) && focus == 0) target = 1;
        if ((stacked ? up : left) && focus == 1) target = 0;
    } else if (count == 3) {
        if (focus == 2) target = up ? 0 : -1;
        else target = down ? 2 : right && focus == 0 ? 1 : left && focus == 1 ? 0 : -1;
    } else if (count == 4) {
        const int column = focus % 2, row = focus / 2;
        if (left && column == 1) target = focus - 1;
        if (right && column == 0) target = focus + 1;
        if (up && row == 1) target = focus - 2;
        if (down && row == 0) target = focus + 2;
    }
    if (target < 0) return true;   // nothing on that side: the key is still the wall's
    if (!shift) {
        encore_focus(target, -1);
        return true;
    }
    if (encore_switch_.stage != 0) return true;
    std::swap(group->slots[static_cast<size_t>(focus)], group->slots[static_cast<size_t>(target)]);
    group->focus = target;
    save_encore();
    encore_layout(true);
    refresh_encore_sidebar();
    return true;
}

void App::toggle_solo_panel() {
    if (!solo_.solo) return;
    const auto panel = id("solo.panel");
    const bool open = Rwidget_get_visibility(panel) != R_VISIBLE;
    Rwidget_set_visibility(panel, open ? R_VISIBLE : R_COLLAPSED);
    if (open) {
        solo_panel_shown_.clear();
        render_solo_panel();
    }
}

void App::pump_solo() {
    refresh_solo_tab();
    // Solo is a wall even with one chat on it: when its last chat left (archived, closed) the chat
    // that takes its place goes on the wall, so it has its header (folder, harness, changes). A wall
    // the person turned off themselves still has its chats, and stays off.
    if (encore_.on) solo_wall_tried_ = false;
    else if (solo_.solo && !solo_wall_tried_ && encore_switch_.stage == 0 && active_view(id("center.tabs")) == 0) {
        const auto* group = encore_.active_group();
        if (!group || group->slots.empty()) {
            solo_wall_tried_ = true;   // (once for each time the wall went, so one that cannot open is not asked every frame)
            encore_pending_.push_back([this] { if (solo_.solo && !encore_.on) enter_encore(); });
        }
    }
    if (solo_focus_wait_ > 0 && encore_switch_.stage == 0 && --solo_focus_wait_ == 0 && !solo_pick_open_) {
        Rwidget_focus(id("composer"));
        refresh_chat_empty();   // (the new chat is the one on screen now: its question names its own folder)
    }
    if (!solo_.solo || Rwidget_get_visibility(id("solo.panel")) != R_VISIBLE) return;
    const auto now = std::chrono::steady_clock::now();
    if (now - solo_panel_looked_ < std::chrono::milliseconds(1200)) return;
    solo_panel_looked_ = now;
    render_solo_panel();
}

void App::render_solo_panel() {
    const auto files = solo_.files();
    // The memory of the folder the chat in focus works in.
    const auto place = solo_memory_place();
    const auto notes = solo_.notes(place);
    // Drawn again only when what it shows has changed, so a pointer over it is never disturbed.
    std::string shown;
    for (const auto& file : files) shown += file.path.string() + ":" + std::to_string(file.size) + "\n";
    shown += "--" + place.string() + "\n" + solo_notes_text(notes);
    if (shown == solo_panel_shown_) return;
    solo_panel_shown_ = shown;
    solo_calls_.clear();
    const auto bind = [&](Rid button, std::function<void()> work) {
        solo_calls_.push_back(std::make_unique<std::function<void()>>([this, work = std::move(work)] { encore_pending_.push_back(work); }));
        Rbutton_set_clicked_callback(button, [](Rid, void* user) { (*static_cast<std::function<void()>*>(user))(); }, solo_calls_.back().get());
    };
    const auto* group = encore_.active_group();
    int chats = 0;
    if (group) for (const auto& slot : group->slots) chats += static_cast<int>(slot.threads.size());
    Rlabel_set_text(id("solo.panel.detail"), (std::to_string(chats) + (chats == 1 ? " chat" : " chats")).c_str());
    const auto body = id("solo.panel.body");
    Rwidget_clear_children(body);
    const auto card = [&](bool strong) {
        const auto frame = Rwidget_add_child(body, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_corner_radius(frame, 10, 10, 10, 10);
        Rborder_set_outline_role(frame, 1, strong ? R_COLOR_ACCENT : R_COLOR_TEXT, strong ? 0.55f : 0.14f);
        Rborder_set_padding(frame, 10, 8, 6, 8);
        Rslot_set_halign(frame, R_HALIGN_FILL);
        const auto row = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 6.0f);
        return row;
    };

    label(body, "Scratch · " + std::to_string(files.size()) + (files.size() == 1 ? " file" : " files"), 13, false);
    const auto where = label(body, home_path(solo_.root()), 12.0f, true);
    Rlabel_set_wrap(where, R_TRUE);
    if (files.empty()) {
        const auto none = label(body, "Nothing loose yet. What a chat makes that belongs to no project lands here.", 12.5f, true);
        Rlabel_set_wrap(none, R_TRUE);
    }
    for (const auto& file : files) {
        const auto row = card(false);
        const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
        Rslot_set_fill(words, 1.0f);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        Rpanel_set_spacing(words, 1.0f);
        const auto name = label(words, file.path.filename().string() + (file.folder ? "/" : ""), 12.5f, false);
        Rlabel_set_ellipsis(name, R_TRUE);
        label(words, (file.folder ? std::string("A folder") : size_text(file.size)) + " · " + ago(file.path), 12.0f, true);
        const auto keep = Rwidget_add_child(row, controls::button("Keep in…", controls::Button::Inline));
        Rslot_set_valign(keep, R_VALIGN_CENTER);
        Rwidget_set_tooltip(keep, "Move it out of the Scratch into a folder of yours");
        Rwidget_set_accessible_name(keep, ("Keep " + file.path.filename().string() + " in a folder").c_str());
        bind(keep, [this, path = file.path] { solo_keep_file(path); });
    }
    const auto open = Rwidget_add_child(body, controls::button("Open the Scratch folder", controls::Button::Inline));
    Rslot_set_halign(open, R_HALIGN_LEFT);
    bind(open, [this] { Ropen_url(solo_.root().string().c_str()); });

    const auto of = place == solo_.root() ? std::string("the Scratch") : place.filename().empty() ? home_path(place) : place.filename().string();
    const auto memory = label(body, "Memory of " + of + " · " + std::to_string(notes.size()) + (notes.size() == 1 ? " note" : " notes"), 13, false);
    Rslot_set_padding(memory, 0, 10, 0, 0);
    if (notes.empty()) {
        const auto none = label(body, "Nothing settled here yet. A chat adds a line when it decides or finds something the others that work in " + of + " should know, and so can you, below.", 12.5f, true);
        Rlabel_set_wrap(none, R_TRUE);
    }
    // Pinned notes first, as the chats are told them.
    std::vector<size_t> order;
    for (size_t index = 0; index < notes.size(); ++index) if (notes[index].pinned) order.push_back(index);
    for (size_t index = 0; index < notes.size(); ++index) if (!notes[index].pinned) order.push_back(index);
    for (const auto index : order) {
        const auto& note = notes[index];
        const auto row = card(note.pinned);
        const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
        Rslot_set_fill(words, 1.0f);
        Rpanel_set_spacing(words, 2.0f);
        const auto text = label(words, note.text, 12.5f, false);
        Rlabel_set_wrap(text, R_TRUE);
        label(words, (note.by.empty() ? std::string("a chat") : note.by) + (note.pinned ? " · pinned" : ""), 12.0f, true);
        const auto pin = Rwidget_add_child(row, controls::button(note.pinned ? "Unpin" : "Pin", controls::Button::Inline));
        Rwidget_set_tooltip(pin, note.pinned ? "Back among the others" : "First for every chat that works there");
        bind(pin, [this, index, place] {
            auto all = solo_.notes(place);
            if (index >= all.size()) return;
            all[index].pinned = !all[index].pinned;
            solo_.write_notes(all, place);
            render_solo_panel();
        });
        const auto remove = Rwidget_add_child(row, controls::button("Remove", controls::Button::Inline));
        Rwidget_set_tooltip(remove, "Take this note from every chat that works there");
        Rwidget_set_accessible_name(remove, ("Remove the note: " + note.text).c_str());
        bind(remove, [this, index, place, said = note.text] {
            auto all = solo_.notes(place);
            if (index >= all.size() || all[index].text != said) return;   // the file changed meanwhile
            all.erase(all.begin() + static_cast<std::ptrdiff_t>(index));
            solo_.write_notes(all, place);
            render_solo_panel();
            set_status("Note removed · no chat is told it again");
        });
    }
}

void App::solo_keep_file(const std::filesystem::path& file) {
    RFileDialogDesc desc{};
    desc.parent = window_;
    const auto title = "Keep " + file.filename().string() + " in";
    desc.title = title.c_str();
    const auto start = !solo_.recent.empty() ? solo_.recent.front() : std::string(std::getenv("HOME") ? std::getenv("HOME") : "/");
    desc.directory = start.c_str();
    desc.flags = 0;
    const char* selected = Rfile_dialog_select_folder(&desc);
    if (!selected) return;
    try {
        const auto kept = solo_keep(file, selected);
        set_status("Kept as " + home_path(kept));
    } catch (const std::exception& error) {
        set_status(error.what());
    }
    render_solo_panel();
}

} // namespace stellar
