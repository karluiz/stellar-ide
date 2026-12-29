// Remote: chats that run on a paired Stellar server, and this computer's own share over Tailscale.
// The server side is core/remote.cpp; this file only connects, draws and sends.
#include <unistd.h>
#include "app.hpp"

#include "controls.hpp"
#include "tailscale.hpp"
#include "update.hpp"
#include "wake.hpp"

#include <atomic>
#include <ctime>
#include <thread>

namespace stellar {
namespace {

using json = nlohmann::json;

std::string harness_key_at(int index) { return harness_key(harness_at(index)); }
std::string mode_key_at(int index) { return index == 1 ? "ask" : index == 2 ? "review" : "build"; }

// Compact age for list rows: "now", "5m", "3h", "2d".
std::string age_of(std::int64_t timestamp) {
    if (timestamp <= 0) return "";
    const auto seconds = std::max<std::int64_t>(0, static_cast<std::int64_t>(std::time(nullptr)) - timestamp);
    return seconds < 60 ? "now" : seconds < 3600 ? std::to_string(seconds / 60) + "m"
         : seconds < 86400 ? std::to_string(seconds / 3600) + "h" : std::to_string(seconds / 86400) + "d";
}

std::string written(const char* text) {
    std::string value = text ? text : "";
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
}

} // namespace

bool App::remote_action(const std::string& name) {
    // While a connection is being made on another thread, the client is not to be touched.
    static const char* needs_connection[] = {"remote.new", "remote.send", "remote.stop", "remote.archive", "remote.files",
                                             "remote.files.up", "remote.mission.run", "remote.mission.stop",
                                             "remote.mission.approve", "remote.mission.reject"};
    if (remote_connecting_.valid() && std::find(std::begin(needs_connection), std::end(needs_connection), name) != std::end(needs_connection)) {
        set_status("Connecting to " + remote_target_.name + "…");
        return true;
    }
    if (name == "nav.remote") open_remote_view();
    else if (name == "remote.server") {
        if (remote_connecting_.valid()) remote_connecting_.wait();
        remote_retrying_ = false;
        remote_client_.disconnect();
        remote_server_name_.clear();
        refresh_remote();
    }
    else if (name == "remote.connect") {
        if (remote_client_.connected() || remote_retrying_) {
            if (remote_connecting_.valid()) remote_connecting_.wait();
            remote_retrying_ = false;
            remote_client_.disconnect();
            remote_server_name_.clear();
            remote_threads_.clear();
            remote_running_ = false;
            refresh_remote();
        } else {
            remote_connect();
        }
    }
    else if (name == "remote.forget") {
        const int index = Rcombo_box_get_selected(id("remote.server"));
        if (index >= 0 && index < static_cast<int>(remote_store_.servers().size())) {
            const auto server = remote_store_.servers()[static_cast<std::size_t>(index)];
            if (confirm(("Forget " + server.name + "?").c_str(), "Its chats stay on that computer. Pair again with a fresh link to come back.", "Forget", true)) {
                if (remote_connecting_.valid()) remote_connecting_.wait();
                remote_retrying_ = false;
                remote_client_.disconnect();
                remote_server_name_.clear();
                remote_store_.remove(server.host, server.port);
                remote_store_.save();
                refresh_remote_servers();
            }
        }
    }
    else if (name == "remote.pair") remote_pair("remote.pair.link");
    else if (name == "settings.pair") remote_pair("settings.pair.link");
    else if (name == "remote.new") {
        remote_thread_id_.clear();
        remote_streamed_.clear();
        remote_stream_label_ = R_INVALID_ID;
        Rwidget_clear_children(id("remote.transcript"));
        Rlabel_set_text(id("remote.thread.title"), "New chat");
        Rwidget_set_visibility(id("remote.archive"), R_COLLAPSED);
        set_active_view(id("remote.pages"), 0);
        remote_running_ = false;
        refresh_remote();
        Rwidget_focus(id("remote.prompt"));
    }
    else if (name == "remote.send") remote_send();
    else if (name == "remote.stop") {
        if (!remote_thread_id_.empty()) remote_calls_[remote_client_.call("turn.stop", {{"thread_id", remote_thread_id_}})] = "stop";
    }
    else if (name == "remote.mission.run") {
        json params{{"path", remote_mission_path_}};
        if (const auto input = written(Rtext_input_get_text(id("remote.mission.input"))); !input.empty()) params["input"] = input;
        remote_calls_[remote_client_.call("mission.start", params)] = "mission";
        Rlabel_set_text(id("remote.mission.state"), "Launching on the server…");
        controls::busy(id("remote.mission.run"), "Launching…", true);
    }
    else if (name == "remote.mission.stop") remote_calls_[remote_client_.call("mission.stop")] = "mission";
    else if (name == "remote.mission.approve" || name == "remote.mission.reject") {
        remote_calls_[remote_client_.call("mission.approve", {{"approved", name == "remote.mission.approve"}})] = "mission";
    }
    else if (name == "remote.files") {
        set_active_view(id("remote.pages"), 2);
        remote_list_files(remote_files_path_);
    }
    else if (name == "remote.files.up") {
        const auto slash = remote_files_path_.rfind('/');
        remote_list_files(slash == std::string::npos ? std::string() : remote_files_path_.substr(0, slash));
    }
    else if (name == "remote.chip") {
        // A connection opens Remote; a share alone opens its Settings section.
        if (remote_connecting_.valid() || remote_retrying_ || remote_client_.connected() || !share_) open_remote_view();
        else open_settings();
    }
    else if (name == "remote.archive") {
        if (!remote_thread_id_.empty()) {
            remote_calls_[remote_client_.call("threads.archive", {{"id", remote_thread_id_}, {"archived", true}})] = "archive";
        }
    }
    else if (name == "share.toggle") {
        if (share_) toggle_share();
        else work_on("share.toggle", "Starting…", [this] { toggle_share(); });   // it asks Tailscale
    }
    else if (name == "share.copy" || name == "share.copy.web") {
        if (!pair_link_.token.empty()) {
            const bool web = name == "share.copy.web";
            Rclipboard_set_text((web ? web_link(pair_link_) : pairing_link(pair_link_)).c_str());
            set_status(web ? "Web link copied · open it in a browser on the device, over your tailnet"
                           : "App link copied · paste it in Stellar on the other computer, under Remote");
        }
    }
    else if (name == "share.pair") share_pair_device();
    else if (name == "share.service") work_on("share.service", "Working…", [this] { toggle_share_service(); });
    else return false;
    return true;
}

void App::open_remote_view() {
    set_sidebar_visibility(false, false);
    set_active_view(id("more.tabs"), kRemoteView);
    set_active_view(id("center.tabs"), 3);
    refresh_remote_servers();
    // The composer's pickers read as the desktop composer's chips: text and a chevron on the
    // composer itself, no box. The send arrow takes the ink that sits on the accent.
    float ink[4];
    remote_send_ready_ = true;  // re-evaluated by pump_remote on the next frame
    (void)ink;
}

void App::refresh_remote_servers() {
    remote_store_.load();
    const auto combo = id("remote.server");
    const int previous = Rcombo_box_get_selected(combo);
    Rcombo_box_clear_items(combo);
    for (const auto& server : remote_store_.servers()) Rcombo_box_add_item(combo, (server.name + " · " + server.host).c_str());
    const int count = static_cast<int>(remote_store_.servers().size());
    if (count > 0) Rcombo_box_set_selected(combo, std::clamp(previous, 0, count - 1));
    refresh_remote();
}

void App::refresh_remote() {
    const bool paired = !remote_store_.servers().empty();
    const bool connected = remote_client_.connected();
    Rwidget_set_visibility(id("remote.empty"), paired ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("remote.body"), paired ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("remote.server"), paired ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("remote.connect"), paired ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("remote.forget"), paired ? R_VISIBLE : R_COLLAPSED);
    Rbutton_set_text(id("remote.connect"), connected ? "Disconnect" : "Connect");
    Rwidget_set_enabled(id("remote.new"), connected);
    // (remote.send is painted by pump_remote, as every composer's round button)
    Rwidget_set_visibility(id("remote.stop"), connected && remote_running_ ? R_VISIBLE : R_COLLAPSED);
    Rlabel_set_text(id("remote.summary"), connected
        ? ("Connected to " + remote_server_name_ + " · chats keep running while this computer sleeps").c_str()
        : "Chats that run on a paired Stellar server. Its agents keep working while this computer sleeps.");
    Rwidget_set_tooltip(id("remote.summary"), Rlabel_get_text(id("remote.summary")));  // in full, when it is cut
    if (!connected) {
        Rwidget_clear_children(id("remote.threads"));
        Rwidget_clear_children(id("remote.missions"));
        Rlabel_set_text(id("remote.missions.empty"), paired ? "Connect to see the server's missions" : "");
        Rwidget_set_visibility(id("remote.missions.empty"), R_VISIBLE);
        Rlabel_set_text(id("remote.scheduler"), "");
        Rlabel_set_text(id("remote.threads.empty"), paired ? "Connect to see the server's chats" : "");
        Rwidget_set_visibility(id("remote.threads.empty"), R_VISIBLE);
    }
}

void App::remote_pair(const char* input) {
    const auto link = written(Rtext_input_get_text(id(input)));
    const auto server = parse_pairing_link(link);
    if (!server) {
        set_status("That is not a pairing link · it starts with stellar:// and carries a token");
        Rwidget_focus(id(input));
        return;
    }
    remote_store_.load();
    remote_store_.add(*server);
    try {
        remote_store_.save();
    } catch (const std::exception& error) {
        set_status(std::string("Could not save the paired server · ") + error.what());
        return;
    }
    Rtext_input_set_text(id(input), "");
    open_remote_view();
    Rcombo_box_set_selected(id("remote.server"), static_cast<int>(remote_store_.servers().size()) - 1);
    remote_connect();
}

void App::remote_connect() {
    const int index = Rcombo_box_get_selected(id("remote.server"));
    if (index < 0 || index >= static_cast<int>(remote_store_.servers().size())) return;
    if (remote_connecting_.valid()) return;
    const auto& target = remote_store_.servers()[static_cast<std::size_t>(index)];
    if (target.host != remote_target_.host || target.port != remote_target_.port) {
        // Another server: nothing open here (a chat, a mission, a folder) exists there.
        remote_thread_id_.clear();
        remote_mission_path_.clear();
        remote_files_path_.clear();
        remote_streamed_.clear();
        remote_stream_label_ = R_INVALID_ID;
        remote_running_ = false;
        Rwidget_clear_children(id("remote.transcript"));
        Rlabel_set_text(id("remote.thread.title"), "New chat");
        set_active_view(id("remote.pages"), 0);
    }
    remote_target_ = target;
    remote_retrying_ = false;
    // Close any earlier connection here, on the UI thread, so the connecting thread never
    // replaces a connection this thread may still be reading.
    remote_client_.disconnect();
    remote_retry_delay_ = 2;
    set_status("Connecting to " + remote_target_.name + "…");
    Rbutton_set_text(id("remote.connect"), "Connecting…");
    Rwidget_set_enabled(id("remote.connect"), R_FALSE);
    remote_connecting_ = std::async(std::launch::async, [this, server = remote_target_] {
        std::string error;
        const bool ok = remote_client_.connect(server, error, 3000);
        wake();
        return ok ? std::string() : (error.empty() ? std::string("cannot connect") : error);
    });
}

// The connection is up: ask for what the view shows.
void App::remote_connected() {
    remote_server_name_ = remote_target_.name;
    remote_calls_.clear();
    remote_calls_[remote_client_.call("hello")] = "hello";
    remote_calls_[remote_client_.call("threads.list")] = "threads.first";
    remote_calls_[remote_client_.call("missions.list")] = "missions.first";
    // A reconnect: the open chat may have finished (or moved on) while the link was down.
    if (!remote_thread_id_.empty()) remote_calls_[remote_client_.call("threads.get", {{"id", remote_thread_id_}})] = "thread";
    refresh_remote();
}

Rid App::remote_add_message(const std::string& role, const std::string& text, bool user) {
    auto card = Rwidget_create(R_WIDGET_BORDER);
    Rborder_set_padding(card, user ? 12 : 4, user ? 12 : 0, user ? 12 : 4, user ? 12 : 0);
    auto box = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(box, 8);
    if (!user) {
        auto heading = Rwidget_add_child(box, Rlabel_create(role == "RUN ERROR" ? "Run error" : "Agent"));
        Rlabel_set_text_size(heading, 12);
        Rwidget_set_class(heading, "section");
    }
    auto body = Rwidget_add_child(box, Rlabel_create(text.c_str()));
    Rlabel_set_text_size(body, 14);
    Rlabel_set_wrap(body, R_TRUE);
    Rlabel_set_markdown(body, R_TRUE);
    Rlabel_set_hug(body, user ? R_TRUE : R_FALSE);
    apply_message_style(card, user);
    Rwidget_add_child(id("remote.transcript"), card);
    Rscroll_box_scroll_to_end(id("remote.transcript.scroll"));
    return body;
}

// A tool or a hand-off of the running turn: a row with a status dot, its name and what it works on;
// its finish turns the dot to success or danger.
void App::remote_add_activity(const ClaudeEvent& event) {
    if (event.kind == EventKind::ToolFinished || event.kind == EventKind::SubagentFinished) {
        const auto found = remote_activity_dots_.find(event.tool_id);
        if (found == remote_activity_dots_.end() || !Rwidget_is_valid(found->second)) return;
        const auto slot = found->second;
        Rwidget_clear_children(slot);
        Rwidget_add_child(slot, controls::status_dot(window_, event.is_error ? "failed" : "succeeded"));
        return;
    }
    if (!event.tool_id.empty() && remote_activity_dots_.count(event.tool_id)) return;  // the same call filling in
    if (!Rwidget_is_valid(remote_activity_)) {
        remote_activity_ = Rwidget_add_child(id("remote.transcript"), Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(remote_activity_, 2);
        Rslot_set_padding(remote_activity_, 4, 0, 4, 0);
        auto title = Rwidget_add_child(remote_activity_, Rlabel_create("Work activity"));
        Rlabel_set_text_size(title, 12);
        Rwidget_set_class(title, "section");
    }
    auto row = Rwidget_add_child(remote_activity_, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(row, 8);
    auto slot = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
    Rslot_set_valign(slot, R_VALIGN_CENTER);
    Rwidget_add_child(slot, controls::status_dot(window_, "running"));
    auto name = Rwidget_add_child(row, Rlabel_create((event.kind == EventKind::SubagentStarted ? "Handed to " + event.name : event.name).c_str()));
    Rlabel_set_text_size(name, 12);
    Rslot_set_valign(name, R_VALIGN_CENTER);
    auto detail = Rwidget_add_child(row, Rlabel_create(event.detail.substr(0, 120).c_str()));
    Rlabel_set_text_size(detail, 12);
    Rlabel_set_ellipsis(detail, R_TRUE);
    Rwidget_set_class(detail, "muted");
    Rslot_set_fill(detail, 1);
    Rslot_set_valign(detail, R_VALIGN_CENTER);
    if (!event.tool_id.empty()) remote_activity_dots_[event.tool_id] = slot;
    Rscroll_box_scroll_to_end(id("remote.transcript.scroll"));
}

void App::remote_render_thread(const json& thread) {
    remote_activity_ = R_INVALID_ID;
    remote_activity_dots_.clear();
    Rwidget_clear_children(id("remote.transcript"));
    remote_stream_label_ = R_INVALID_ID;
    remote_streamed_.clear();
    Rlabel_set_text(id("remote.thread.title"), thread.value("title", "Chat").c_str());
    for (const auto& message : thread.value("messages", json::array())) {
        if (message.contains("close")) {
            // The run's close, as Chat draws it: the agent's note for the team, then its figures.
            const auto& close = message["close"];
            auto box = Rwidget_add_child(id("remote.transcript"), Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(box, 4);
            Rslot_set_padding(box, 4, 0, 4, 0);
            // The figures, then the agent's note for the team folded under "Crew log", as Chat folds it.
            auto figures = Rwidget_add_child(box, Rlabel_create(close.value("summary", "").c_str()));
            Rlabel_set_text_size(figures, 12);
            Rwidget_set_class(figures, "muted");
            if (const auto note = close.value("team_note", ""); !note.empty()) {
                auto toggle = Rwidget_add_child(box, controls::button("Crew log", controls::Button::Inline));
                Rbutton_set_style(toggle, R_BUTTON_FLAT);
                Rslot_set_halign(toggle, R_HALIGN_LEFT);
                Rslot_set_padding(toggle, -8, 0, 0, 0);  // the text lines up with the figures
                Rwidget_set_tooltip(toggle, "What was asked, where, and what was done, for teammates who were not watching");
                auto label = Rwidget_add_child(box, Rlabel_create(note.c_str()));
                Rlabel_set_text_size(label, 14);
                Rlabel_set_wrap(label, R_TRUE);
                Rwidget_set_class(label, "muted");
                Rwidget_set_visibility(label, R_COLLAPSED);
                Rwidget_set_user_handle(toggle, reinterpret_cast<void*>(static_cast<std::uintptr_t>(label)));
                Rbutton_set_clicked_callback(toggle, [](Rid button, void*) {
                    const auto note_label = static_cast<Rid>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
                    Rwidget_set_visibility(note_label, Rwidget_get_visibility(note_label) == R_VISIBLE ? R_COLLAPSED : R_VISIBLE);
                }, nullptr);
            }
            continue;
        }
        remote_add_message(message.value("role", ""), message.value("text", ""), message.value("user", false));
    }
    remote_running_ = thread.value("running", false);
    Rwidget_set_visibility(id("remote.archive"), R_VISIBLE);
    if (const auto error = thread.value("last_run_error", ""); !error.empty() && thread.value("failed", false)) {
        Rlabel_set_text(id("remote.state"), ("The last run failed · " + error).c_str());
    } else {
        Rlabel_set_text(id("remote.state"), remote_running_ ? "The agent is working on the server…" : "");
    }
    refresh_remote();
}

void App::remote_render_threads() {
    const auto rows = id("remote.threads");
    Rwidget_clear_children(rows);
    Rwidget_set_visibility(id("remote.threads.empty"), remote_threads_.empty() ? R_VISIBLE : R_COLLAPSED);
    Rlabel_set_text(id("remote.threads.empty"), "No chats on this server yet · write one below");
    // The search filters by title, as the chat list's does.
    std::string query = written(Rtext_input_get_text(id("remote.search")));
    std::transform(query.begin(), query.end(), query.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (std::size_t i = 0; i < remote_threads_.size(); ++i) {
        const auto& thread = remote_threads_[i];
        if (!query.empty()) {
            auto title = thread.value("title", "");
            std::transform(title.begin(), title.end(), title.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (title.find(query) == std::string::npos) continue;
        }
        const auto id_text = thread.value("id", "");
        const auto detail = thread.value("running", false) ? std::string("running")
                          : thread.value("failed", false) ? std::string("failed") : age_of(thread.value("updated_at", std::int64_t{0}));
        const bool selected = active_view(id("remote.pages")) == 0 && id_text == remote_thread_id_;
        auto row = Rwidget_add_child(rows, controls::list_row(window_, thread.value("title", "Chat"), detail, selected));
        Rwidget_set_user_handle(row, reinterpret_cast<void*>(i));
        Rbutton_set_clicked_callback(row, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto index = reinterpret_cast<std::size_t>(Rwidget_get_user_handle(button));
            if (index < app.remote_threads_.size()) app.remote_open_thread(app.remote_threads_[index].value("id", ""));
        }, this);
    }
}

void App::remote_open_thread(const std::string& thread_id) {
    if (remote_connecting_.valid() || !remote_client_.connected()) return;
    set_active_view(id("remote.pages"), 0);
    remote_thread_id_ = thread_id;
    remote_render_threads();
    if (!remote_missions_.is_null()) remote_render_missions();  // only to move the selection
    remote_calls_[remote_client_.call("threads.get", {{"id", thread_id}})] = "thread";
}

void App::remote_send() {
    const auto prompt = written(Rtext_editor_get_text(id("remote.prompt")));
    if (prompt.empty() || !remote_client_.connected()) return;
    json params{{"prompt", prompt}, {"harness", harness_key_at(Rcombo_box_get_selected(id("remote.harness")))},
                {"mode", mode_key_at(Rcombo_box_get_selected(id("remote.mode")))}};
    if (!remote_thread_id_.empty()) params["thread_id"] = remote_thread_id_;
    remote_calls_[remote_client_.call("turn.start", params)] = "start";
    remote_activity_ = R_INVALID_ID;
    remote_activity_dots_.clear();
    remote_add_message("YOU", prompt, true);
    Rtext_editor_set_text(id("remote.prompt"), "");
    remote_running_ = true;
    Rlabel_set_text(id("remote.state"), "Starting the agent on the server…");
    refresh_remote();
}

// The status bar's Remote chip: a connected or reconnecting server, else this computer's share.
void App::refresh_remote_chip() {
    std::string state, text, tooltip;
    if (!remote_connecting_.valid() && remote_client_.connected() && !remote_server_name_.empty()) {
        state = "running";
        text = remote_server_name_;
        tooltip = "Connected to " + remote_server_name_ + " · open Remote";
    } else if (remote_retrying_ || remote_connecting_.valid()) {
        state = "waiting";
        text = (remote_retrying_ ? "Reconnecting to " : "Connecting to ") + remote_target_.name + "…";
        tooltip = "Remote · open it to disconnect";
    } else if (share_) {
        const auto clients = share_->server.clients();
        state = clients > 0 ? "running" : "ready";
        text = "Sharing · " + std::to_string(clients) + (clients == 1 ? " device" : " devices");
        tooltip = "This computer is shared over Tailscale · open Settings";
    }
    const auto key = state + "|" + text;
    if (key == remote_chip_shown_) return;
    remote_chip_shown_ = key;
    const auto chip = id("remote.chip");
    Rwidget_set_visibility(chip, text.empty() ? R_COLLAPSED : R_VISIBLE);
    if (text.empty()) return;
    Rlabel_set_text(id("remote.chip.label"), text.c_str());
    Rwidget_set_tooltip(chip, tooltip.c_str());
    Rwidget_set_accessible_name(chip, text.c_str());
    const auto dot = id("remote.chip.dot");
    Rwidget_clear_children(dot);
    Rwidget_add_child(dot, controls::status_dot(window_, state));
}

void App::pump_remote() {
    refresh_remote_chip();
    // Send is the accent only with something to send, as on every composer; empty, it is neutral.
    {
        const char* draft = Rtext_editor_get_text(id("remote.prompt"));
        const bool ready = remote_client_.connected() && !remote_running_ && draft && draft[0] != '\0';
        remote_send_ready_ = ready;
        paint_send("remote", ready ? 1 : 0, "Run this on the server (Enter)", "Stop");
    }
    // This window's runtime: hosted runs' events go to the share's devices; a chat a device started
    // here shows up in the chat list.
    bool others_changed = false;
    bool open_chat_changed = false;
    auto events = core_->poll();
    for (const auto& event : events) {
        if (event.kind != ServiceEvent::Kind::ThreadChanged) continue;
        if (event.thread_id != current_thread_id_) others_changed = true;
        // A device ran a turn in the chat open here: read it again, or the next save here would
        // write the older conversation over the device's turn.
        else if (event.by_service && !lead_process_->running()) open_chat_changed = true;
    }
    if (share_) share_->server.publish(events);
    if (others_changed || open_chat_changed) {
        try {
            thread_store_.load();
        } catch (const std::exception&) {
        }
        refresh_threads();
        if (open_chat_changed && thread_store_.find(current_thread_id_)) open_thread(current_thread_id_);
    }
    if (share_) refresh_share();
    if (remote_connecting_.valid()) {
        if (remote_connecting_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        const auto error = remote_connecting_.get();
        Rwidget_set_enabled(id("remote.connect"), R_TRUE);
        if (error.empty()) {
            remote_retrying_ = false;
            remote_connected();
        } else if (remote_retrying_) {
            remote_retry_delay_ = std::min(remote_retry_delay_ * 2, 30);
            remote_retry_at_ = std::chrono::steady_clock::now() + std::chrono::seconds(remote_retry_delay_);
            Rlabel_set_text(id("remote.summary"), ("Reconnecting to " + remote_target_.name + " · next try in " +
                                                   std::to_string(remote_retry_delay_) + "s · " + error).c_str());
            Rbutton_set_text(id("remote.connect"), "Disconnect");
        } else {
            set_status("Cannot connect to " + remote_target_.name + " · " + error +
                       (tailscale_status().running ? "" : " · is Tailscale on here?"));
            refresh_remote();
        }
    }
    if (remote_retrying_ && !remote_connecting_.valid() && std::chrono::steady_clock::now() >= remote_retry_at_) {
        remote_connecting_ = std::async(std::launch::async, [this, server = remote_target_] {
            std::string error;
            const bool ok = remote_client_.connect(server, error, 3000);
            wake();
            return ok ? std::string() : (error.empty() ? std::string("cannot connect") : error);
        });
        return;
    }
    if (!remote_client_.connected()) return;
    for (auto& message : remote_client_.drain()) {
        if (message.method == "connection.closed") {
            // Not asked for (the network dropped, the server restarted): try again, with backoff.
            remote_client_.disconnect();
            remote_running_ = false;
            remote_retrying_ = true;
            remote_retry_delay_ = 2;
            remote_retry_at_ = std::chrono::steady_clock::now() + std::chrono::seconds(remote_retry_delay_);
            set_status("Lost " + remote_server_name_ + " · reconnecting…");
            Rlabel_set_text(id("remote.summary"), ("Reconnecting to " + remote_server_name_ + "…").c_str());
            return;
        }
        if (message.response) {
            const auto purpose = remote_calls_.count(message.id) ? remote_calls_[message.id] : std::string();
            remote_calls_.erase(message.id);
            if (!message.error.empty()) {
                set_status(remote_server_name_ + " · " + message.error);
                if (purpose == "start") {
                    remote_running_ = false;
                    Rlabel_set_text(id("remote.state"), message.error.c_str());
                    refresh_remote();
                }
                continue;
            }
            if (purpose == "hello") {
                set_status("Connected to " + remote_server_name_ + " · workspace " + message.result.value("workspace_name", ""));
            } else if (purpose == "threads" || purpose == "threads.first") {
                remote_threads_.clear();
                for (const auto& thread : message.result) remote_threads_.push_back(thread);
                remote_render_threads();
                // Right after connecting, the most recent chat opens, as Chat opens where you left off.
                if (purpose == "threads.first" && remote_thread_id_.empty() && remote_mission_path_.empty() && !remote_threads_.empty()) {
                    remote_open_thread(remote_threads_.front().value("id", ""));
                }
            } else if (purpose == "thread" && message.result.value("id", "") == remote_thread_id_) {
                remote_render_thread(message.result);
            } else if (purpose.rfind("files:", 0) == 0) {
                remote_files_path_ = purpose.substr(6);
                remote_render_files(message.result);
            } else if (purpose == "file") {
                auto text = message.result.value("text", "");
                if (message.result.value("truncated", false)) text += "\n\n… the first 256 KB of a larger file";
                Rtext_editor_set_text(id("remote.file.text"), text.c_str());
            } else if (purpose == "archive") {
                set_status("Archived on " + remote_server_name_);
                remote_action("remote.new");
                remote_calls_[remote_client_.call("threads.list")] = "threads";
            } else if (purpose == "missions" || purpose == "missions.first") {
                remote_missions_ = message.result;
                // Right after connecting, a run waiting at its gate is what needs you: it opens first.
                const auto active = remote_missions_.value("active", json());
                if (purpose == "missions.first" && active.is_object() && !active["approval"].is_null()) {
                    remote_open_mission(active.value("workflow_path", ""));
                    remote_render_threads();
                }
                remote_render_missions();
            } else if (purpose == "start") {
                remote_thread_id_ = message.result.value("thread_id", remote_thread_id_);
            }
            continue;
        }
        const auto thread_id = message.params.value("thread_id", "");
        if (message.method == "missions.changed") {
            remote_missions_ = message.params;
            remote_render_missions();
            continue;
        }
        if (message.method == "mission.notify") {
            // Approval needed, a failure, a landing: in Alerts and as a system notification.
            notify_event(remote_server_name_ + " · " + message.params.value("title", ""), message.params.value("text", ""),
                         message.params.value("error", false), "mission", "nav.remote", message.params.value("key", ""));
            continue;
        }
        if (message.method == "thread.changed") {
            remote_calls_[remote_client_.call("threads.list")] = "threads";
        } else if (message.method == "turn.ended" && thread_id == remote_thread_id_) {
            remote_running_ = false;
            remote_open_thread(thread_id);
        } else if (message.method == "turn.ended") {
            // A chat finished somewhere you are not looking.
            std::string title = "a chat";
            for (const auto& thread : remote_threads_) if (thread.value("id", "") == thread_id) title = thread.value("title", title);
            notify_event(remote_server_name_ + " · Chat finished", title, false, "chat", "nav.remote", thread_id);
        } else if (message.method == "turn.event" && thread_id == remote_thread_id_ && message.params.value("parent_tool_id", "").empty()) {
            const auto kind = message.params.value("kind", "");
            if (kind == "delta") {
                remote_streamed_ += message.params.value("text", "");
                if (!Rwidget_is_valid(remote_stream_label_)) remote_stream_label_ = remote_add_message("ORCHESTRATOR", remote_streamed_, false);
                else Rlabel_set_text(remote_stream_label_, remote_streamed_.c_str());
                Rscroll_box_scroll_to_end(id("remote.transcript.scroll"));
                Rlabel_set_text(id("remote.state"), "The agent is writing…");
            } else if (kind == "message") {
                remote_streamed_.clear();
                remote_stream_label_ = R_INVALID_ID;
            } else if (kind == "tool" || kind == "subagent" || kind == "tool_done" || kind == "subagent_done") {
                const auto event = event_from_json(message.params);
                remote_add_activity(event);
                if (kind == "tool" || kind == "subagent") {
                    Rlabel_set_text(id("remote.state"), (event.name.empty() ? std::string("Working") : event.name).c_str());
                }
            } else if (kind == "thinking") {
                Rlabel_set_text(id("remote.state"), "The agent is thinking…");
            }
        }
    }
}

void App::remote_render_missions() {
    const auto rows = id("remote.missions");
    Rwidget_clear_children(rows);
    const auto workflows = remote_missions_.value("workflows", json::array());
    Rwidget_set_visibility(id("remote.missions.empty"), workflows.empty() ? R_VISIBLE : R_COLLAPSED);
    Rlabel_set_text(id("remote.missions.empty"), "No missions on this server yet");
    const auto active = remote_missions_.value("active", json());
    for (const auto& workflow : workflows) {
        const auto path = workflow.value("path", "");
        const auto detail = workflow.value("busy", false) ? std::string("flying")
                          : !workflow.value("recurrence", "").empty() ? std::string("scheduled") : std::string();
        const bool selected = active_view(id("remote.pages")) == 1 && path == remote_mission_path_;
        auto row = Rwidget_add_child(rows, controls::list_row(window_, workflow.value("name", "Mission"), detail, selected));
        Rwidget_set_tooltip(row, workflow.value("description", "").c_str());
        Rwidget_set_name(row, ("remote.mission:" + path).c_str());
        Rbutton_set_clicked_callback(row, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const std::string name = Rwidget_get_name(button);
            app.remote_open_mission(name.substr(name.find(':') + 1));
            app.remote_render_missions();
            app.remote_render_threads();
        }, this);
    }
    const auto scheduler = remote_missions_.value("scheduler", json::object());
    Rlabel_set_text(id("remote.scheduler"), scheduler.value("here", false)
        ? "This server fires the scheduled missions, even while no device is connected."
        : ("Scheduled missions are fired by " + scheduler.value("holder", std::string("another Stellar")) + ".").c_str());
    // A run waiting at its gate is what needs you: it opens, unless you are reading a chat.
    if (active.is_object() && !active["approval"].is_null() && remote_mission_path_.empty() && remote_thread_id_.empty()) {
        remote_open_mission(active.value("workflow_path", ""));
        remote_render_missions();  // again, to mark its row
        return;
    }
    // The mission on screen follows the server; a chat on screen stays.
    if (active_view(id("remote.pages")) == 1 && !remote_mission_path_.empty()) remote_open_mission(remote_mission_path_);
}

void App::remote_open_mission(const std::string& requested) {
    // A notification names a run (an approval) or a mission's path (a schedule); either opens it.
    std::string path = requested;
    const auto active_run = remote_missions_.value("active", json());
    if (active_run.is_object() && active_run.value("id", "") == requested) path = active_run.value("workflow_path", path);
    for (const auto& item : remote_missions_.value("runs", json::array())) if (item.value("id", "") == requested) path = item.value("workflow_path", path);
    json workflow;
    for (const auto& item : remote_missions_.value("workflows", json::array())) if (item.value("path", "") == path) workflow = item;
    if (workflow.is_null()) return;  // not on this server (deleted, or a run too old to list)
    const bool changed = path != remote_mission_path_;
    remote_mission_path_ = path;
    set_active_view(id("remote.pages"), 1);
    Rlabel_set_text(id("remote.mission.title"), workflow.value("name", "Mission").c_str());
    auto detail = workflow.value("description", "");
    detail += (detail.empty() ? "" : " · ") + std::to_string(workflow.value("steps", 0)) + " steps";
    if (const auto recurrence = workflow.value("recurrence", ""); !recurrence.empty()) detail += " · scheduled " + recurrence;
    Rlabel_set_text(id("remote.mission.detail"), detail.c_str());
    if (changed) Rtext_input_set_text(id("remote.mission.input"), workflow.value("input_default", "").c_str());

    // This mission's run: the active one, or its latest.
    json run;
    const auto active = remote_missions_.value("active", json());
    if (active.is_object() && active.value("workflow_path", "") == path) run = active;
    else for (const auto& item : remote_missions_.value("runs", json::array())) if (item.value("workflow_path", "") == path) { run = item; break; }
    const bool running = run.is_object() && (run.value("status", "") == "running" || run.value("status", "") == "waiting");
    const bool other_active = active.is_object() && !running && (active.value("status", "") == "running" || active.value("status", "") == "waiting");
    Rwidget_set_visibility(id("remote.mission.stop"), running ? R_VISIBLE : R_COLLAPSED);
    controls::rested(id("remote.mission.run"));
    const bool can_launch = !running && !other_active && remote_client_.connected();
    controls::primary_live(id("remote.mission.run"), can_launch);
    Rbutton_set_style(id("remote.mission.run"), can_launch ? R_BUTTON_PRIMARY : R_BUTTON_FLAT);
    const auto approval = run.is_object() ? run.value("approval", json()) : json();
    Rwidget_set_visibility(id("remote.approval"), approval.is_object() ? R_VISIBLE : R_COLLAPSED);
    if (approval.is_object()) Rlabel_set_text(id("remote.approval.prompt"), approval.value("prompt", "").c_str());
    std::string state = "Not run yet on this server";
    if (run.is_object()) {
        state = std::string(run.value("scheduled", false) ? "Scheduled run · " : "Run · ") + run.value("status", "");
        if (const auto error = run.value("error", ""); !error.empty()) state += " · " + error;
    }
    if (other_active) state += " · another mission is flying on the server";
    Rlabel_set_text(id("remote.mission.state"), state.c_str());

    const auto steps = id("remote.mission.steps");
    Rwidget_clear_children(steps);
    if (!run.is_object()) return;
    for (const auto& step : run.value("steps", json::array())) {
        const auto status = step.value("status", "");
        // One card per step: a status dot, the step and who runs it, the status, then what it said.
        auto card = Rwidget_add_child(steps, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_class(card, "section-header");
        Rborder_set_padding(card, 12, 10, 12, 10);
        Rwidget_set_metric(card, R_METRIC_CORNER_RADIUS, 10.0f);
        auto box = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(box, 4);
        auto line = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(line, 8);
        Rwidget_add_child(line, controls::status_dot(window_, status));
        auto name = Rwidget_add_child(line, Rlabel_create(step.value("id", "").c_str()));
        Rlabel_set_text_size(name, 14);
        Rslot_set_valign(name, R_VALIGN_CENTER);
        const auto who = step.value("type", "") == "approval" ? std::string("human gate") : step.value("agent", "");
        auto agent = Rwidget_add_child(line, Rlabel_create(who.c_str()));
        Rlabel_set_text_size(agent, 12);
        Rwidget_set_class(agent, "muted");
        Rslot_set_fill(agent, 1);
        Rslot_set_valign(agent, R_VALIGN_CENTER);
        auto state = Rwidget_add_child(line, Rlabel_create(status.c_str()));
        Rlabel_set_text_size(state, 12);
        Rwidget_set_class(state, "muted");
        if (status == "failed") set_label_danger(state, true);
        Rslot_set_valign(state, R_VALIGN_CENTER);
        auto text = step.value("error", "").empty() ? step.value("output", "") : step.value("error", "");
        split_team_note(text);  // the team note is for the chat, not the flight
        while (!text.empty() && (text.back() == '\n' || text.back() == ' ')) text.pop_back();
        if (text.empty()) continue;
        if (text.size() > 320) text = text.substr(0, 320) + "…";
        auto body = Rwidget_add_child(box, Rlabel_create(text.c_str()));
        Rlabel_set_text_size(body, 14);
        Rlabel_set_wrap(body, R_TRUE);
        Rlabel_set_markdown(body, R_TRUE);
        Rslot_set_padding(body, 18, 0, 0, 0);  // under the step name, past the dot
    }
    // Earlier flights of this mission (the server keeps the latest few): state, when, and how.
    std::vector<json> earlier;
    for (const auto& item : remote_missions_.value("runs", json::array())) {
        if (item.value("workflow_path", "") == path && item.value("id", "") != run.value("id", "")) earlier.push_back(item);
    }
    if (earlier.empty()) return;
    auto heading = Rwidget_add_child(steps, Rlabel_create("Earlier flights"));
    Rlabel_set_text_size(heading, 12);
    Rwidget_set_class(heading, "section");
    Rslot_set_padding(heading, 0, 12, 0, 0);
    for (const auto& item : earlier) {
        auto line = Rwidget_add_child(steps, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(line, 8);
        Rwidget_add_child(line, controls::status_dot(window_, item.value("status", "")));
        char when[64] = "";
        const std::time_t created = static_cast<std::time_t>(item.value("created_at", std::int64_t{0}));
        if (created > 0) std::strftime(when, sizeof(when), "%b %d, %H:%M", std::localtime(&created));
        auto date = Rwidget_add_child(line, Rlabel_create(when));
        Rlabel_set_text_size(date, 12);
        Rslot_set_valign(date, R_VALIGN_CENTER);
        auto how = item.value("scheduled", false) ? std::string("scheduled") : std::string("by hand");
        if (const auto error = item.value("error", ""); !error.empty()) how += " · " + error.substr(0, 120);
        auto detail = Rwidget_add_child(line, Rlabel_create(how.c_str()));
        Rlabel_set_text_size(detail, 12);
        Rlabel_set_ellipsis(detail, R_TRUE);
        Rwidget_set_class(detail, "muted");
        Rslot_set_fill(detail, 1);
        Rslot_set_valign(detail, R_VALIGN_CENTER);
        auto state = Rwidget_add_child(line, Rlabel_create(item.value("status", "").c_str()));
        Rlabel_set_text_size(state, 12);
        Rwidget_set_class(state, "muted");
        Rslot_set_valign(state, R_VALIGN_CENTER);
    }
}

void App::remote_list_files(const std::string& path) {
    if (remote_connecting_.valid() || !remote_client_.connected()) return;
    remote_calls_[remote_client_.call("files.list", {{"path", path}})] = "files:" + path;
}

// The folder's entries as list rows, folders first; a folder opens, a file shows beside them.
void App::remote_render_files(const json& entries) {
    Rlabel_set_text(id("remote.files.path"), remote_files_path_.empty() ? "Workspace" : remote_files_path_.c_str());
    Rwidget_set_enabled(id("remote.files.up"), !remote_files_path_.empty());
    const auto rows = id("remote.files.rows");
    Rwidget_clear_children(rows);
    for (const auto& entry : entries) {
        const bool dir = entry.value("dir", false);
        const auto name = entry.value("name", "");
        const auto size = entry.value("size", std::int64_t{0});
        const auto detail = dir ? std::string() : size < 1024 ? std::to_string(size) + " B" : std::to_string(size / 1024) + " KB";
        auto row = Rwidget_add_child(rows, controls::list_row(window_, (dir ? "▸ " : "") + name, detail, false));
        const auto path = remote_files_path_.empty() ? name : remote_files_path_ + "/" + name;
        Rwidget_set_name(row, ((dir ? "d:" : "f:") + path).c_str());
        Rbutton_set_clicked_callback(row, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const std::string tag = Rwidget_get_name(button);
            const auto path = tag.substr(2);
            if (tag[0] == 'd') app.remote_list_files(path);
            else if (!app.remote_connecting_.valid() && app.remote_client_.connected()) app.remote_calls_[app.remote_client_.call("files.read", {{"path", path}})] = "file";
        }, this);
    }
}

void App::toggle_share() {
    if (share_) {
        if (share_->timer != R_INVALID_ID) Rtimer_destroy(share_->timer);
        share_.reset();
        pair_link_ = {};
        set_status("Stopped sharing this computer");
        refresh_share();
        return;
    }
    if (share_service_installed()) {
        set_status("This computer is already shared, with Stellar open or closed · turn that off to share from the app alone");
        return;
    }
    const auto status = tailscale_status();
    if (!status.running || status.ipv4.empty()) {
        Rlabel_set_text(id("share.status"), (status.message.empty() ? std::string("No Tailscale address on this computer") : status.message).c_str());
        set_status(status.message.empty() ? "Tailscale is not connected" : status.message);
        return;
    }
    auto share = std::make_unique<Share>();
    ServerOptions options;
    options.workspace = workspace_.root();
    options.knowledge_binary = knowledge_binary();
    // All interfaces, tailnet peers only: see serve_main in core/remote.cpp.
    options.bind = "0.0.0.0";
    options.tailnet_only = true;
    options.missions = false;  // the app runs this workspace's missions itself
    options.handshake_timeout_ms = 300;  // served on the interface thread: a slow peer waits elsewhere
    DeviceRegistry registry;
    registry.load();
    options.port = registry.port();
    std::string error;
    if (!share->server.start(options, error, core_.get())) {
        set_status("Cannot share this computer · " + error);
        Rlabel_set_text(id("share.status"), error.c_str());
        return;
    }
    share->link = {share->server.options().name, tailscale_address(status), share->server.port(), ""};
    share_ = std::move(share);
    // The share serves this window's own runtime, on this thread: a paired device sees the chats
    // running here and can stop them. Twenty times a second it accepts, answers and broadcasts.
    share_->timer = Rtimer_create(0.05, R_TRUE, [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        if (app.share_) app.share_->server.serve_once(0);
    }, this);
    set_status("Sharing " + workspace_.name() + " on your tailnet · name a device to pair it");
    if (registry.devices().empty()) Rwidget_focus(id("share.device.name"));
    refresh_share();
}

void App::share_pair_device() {
    if (!share_ && !share_service_installed()) return;
    const auto name = written(Rtext_input_get_text(id("share.device.name")));
    DeviceRegistry registry;
    const auto device = registry.pair(name.empty() ? "Device" : name);
    if (share_) {
        pair_link_ = share_->link;
        pair_link_.name = share_->server.options().name;
    } else {
        // The login service is the one sharing: it listens on the registry's port, at this computer's tailnet name.
        const auto status = tailscale_status();
        pair_link_ = {status.host_name, tailscale_address(status), registry.port(), ""};
    }
    pair_link_.token = device.token;
    Rtext_input_set_text(id("share.device.name"), "");
    Rlabel_set_text(id("share.link.title"), ("Links for " + device.name + " · each works for this device only").c_str());
    Rtext_input_set_text(id("share.link"), pairing_link(pair_link_).c_str());
    share_devices_shown_.clear();
    set_status("Paired " + device.name + " · copy its link to the device");
    refresh_share();
}

// Whether a login service shares this workspace: its definition is on disk (serve --install-service).
bool App::share_service_installed() const {
#ifdef __APPLE__
    constexpr bool macos = true;
#else
    constexpr bool macos = false;
#endif
    std::error_code error;
    return std::filesystem::exists(service_definition({}, workspace_.root(), macos).file, error);
}

// The login service runs this workspace's automata and schedules. One started from an older build than the one on
// disk follows yesterday's rules, and what the app asks of it in a new way is never read. A service takes up its
// newer program by itself when nothing is under way (serve_main); this is the net under that, for one that is too
// old to know how: seen stale twice, a while apart, with no automaton's turn under way, it is started again here.
// Nobody is asked and nothing is pressed.
void App::tend_share_service() {
#ifdef __linux__
    const auto now = std::chrono::steady_clock::now();
    static std::chrono::steady_clock::time_point next{};
    static std::string stale_seen, restarted;
    if (now < next) return;
    next = now + std::chrono::seconds(45);
    const auto holder = SchedulerLock(workspace_.root(), "", "automata.lock").holder();
    const auto mark = holder.rfind("(pid ");
    if (mark == std::string::npos || holder.find("background service") == std::string::npos) return;
    const auto pid = holder.substr(mark + 5, holder.find(')', mark) - mark - 5);
    if (pid.empty() || pid.find_first_not_of("0123456789") != std::string::npos || pid == std::to_string(::getpid())) return;
    std::error_code error;
    auto program = std::filesystem::read_symlink("/proc/" + pid + "/exe", error).string();
    if (error) return;
    constexpr std::string_view gone = " (deleted)";
    bool stale = program.size() > gone.size() && program.compare(program.size() - gone.size(), gone.size(), gone) == 0;
    if (stale) program.erase(program.size() - gone.size());
    const auto began = std::filesystem::last_write_time("/proc/" + pid, error);
    const auto built = error ? std::filesystem::file_time_type{} : std::filesystem::last_write_time(program, error);
    if (error) return;   // (no program there now: a build is under way)
    stale = stale || built > began + std::chrono::seconds(20);
    if (std::filesystem::file_time_type::clock::now() - built < std::chrono::seconds(30)) return;
    const auto key = workspace_.root().string() + "\n" + pid;
    if (!stale || restarted == key) { if (!stale) stale_seen.clear(); return; }
    if (stale_seen != key) { stale_seen = key; return; }   // (its own chance to renew itself first)
    if (!share_service_installed()) return;
    try {
        Automata automata(workspace_.root());
        automata.load();
        if (automata.working()) return;
    } catch (const std::exception&) {
        return;
    }
    restarted = key;
    const auto label = service_definition({}, workspace_.root(), false).label;
    [[maybe_unused]] const int asked = std::system(("(systemctl --user restart '" + label + ".service' >/dev/null 2>&1 &)").c_str());
    set_status("Stellar's background service was on an older version · it starts again as this one");
#endif
}

// Installs or removes the login service through Stellar's own command line, which knows how on each system.
void App::toggle_share_service() {
    const bool installed = share_service_installed();
    if (!installed) {
        const auto status = tailscale_status();
        if (!status.running || status.ipv4.empty()) {
            set_status(status.message.empty() ? "Tailscale is not connected" : status.message);
            return;
        }
        if (share_) toggle_share();   // the service listens on the same port
    }
    const auto quoted = [](const std::string& text) {
        std::string out = "'";
        for (const char c : text) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
        return out + "'";
    };
    const auto command = quoted(launch_path(default_update_options(), current_executable()).string()) + " serve --workspace " +
        quoted(workspace_.root().string()) + (installed ? " --uninstall-service" : " --tailscale --install-service") + " >/dev/null 2>&1";
    const bool worked = std::system(command.c_str()) == 0;
    if (installed) pair_link_ = {};
    set_status(!worked ? "Could not " + std::string(installed ? "remove" : "start") + " the login service"
               : installed ? "This computer is shared only while Stellar shares it"
                           : workspace_.name() + " stays shared with Stellar closed · it starts again at login");
    share_devices_shown_.clear();
    refresh_share();
    refresh_share_service();
}

void App::refresh_share_service() {
    const bool installed = share_service_installed();
    Rbutton_set_text(id("share.service"), installed ? "Turn off" : "Keep it on");
    Rlabel_set_text(id("share.service.status"), installed
        ? "On. A service of your login shares this project with the screen off and Stellar closed, and runs its schedules and Automata. It starts again at login."
        : "Off. Your devices reach this project only while Stellar is open and sharing.");
}

void App::refresh_share_network() {
    const auto status = tailscale_status();
    const auto line = tailscale_network_line(status);
    const auto warning = tailscale_network_warning(status);
    Rlabel_set_text(id("share.network"), line.c_str());
    Rwidget_set_visibility(id("share.network"), line.empty() ? R_COLLAPSED : R_VISIBLE);
    Rlabel_set_text(id("share.network.warning"), warning.c_str());
    Rwidget_set_color_role(id("share.network.warning"), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
    Rwidget_set_visibility(id("share.network.warning"), warning.empty() ? R_COLLAPSED : R_VISIBLE);
}

void App::refresh_share() {
    const bool sharing = share_ != nullptr;
    const bool service = !sharing && share_service_installed();
    Rbutton_set_text(id("share.toggle"), sharing ? "Stop sharing" : "Share over Tailscale");
    Rwidget_set_enabled(id("share.toggle"), service ? R_FALSE : R_TRUE);
    Rwidget_set_visibility(id("share.link.row"), (sharing || service) && !pair_link_.token.empty() ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("share.pair.row"), sharing || service ? R_VISIBLE : R_COLLAPSED);
    if (!sharing && !service) {
        Rwidget_clear_children(id("share.devices"));
        share_devices_shown_.clear();
        Rlabel_set_text(id("share.status"), "Let your other devices run chats and missions in this workspace, over your Tailscale tailnet.");
        return;
    }
    const auto clients = sharing ? share_->server.clients() : 0;
    const auto text = service ? "Shared with Stellar open or closed (below). Pair your devices here."
        : "Sharing " + workspace_.name() + " as " + share_->link.host + " · " +
        (clients == 0 ? std::string("no device connected") : std::to_string(clients) + (clients == 1 ? " device connected" : " devices connected"));
    if (const char* current = Rlabel_get_text(id("share.status")); !current || text != current) Rlabel_set_text(id("share.status"), text.c_str());
    // The paired devices, read again at most once a second: pairing from the command line shows up too.
    static auto next_read = std::chrono::steady_clock::time_point{};
    if (std::chrono::steady_clock::now() < next_read && !share_devices_shown_.empty()) return;
    next_read = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    DeviceRegistry registry;
    registry.load();
    std::string key;
    for (const auto& device : registry.devices()) key += device.name + "#" + std::to_string(device.last_seen) + ";";
    if (key == share_devices_shown_ && !key.empty()) return;
    share_devices_shown_ = key.empty() ? " " : key;
    const auto rows = id("share.devices");
    Rwidget_clear_children(rows);
    for (const auto& device : registry.devices()) {
        auto row = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 8);
        auto name = Rwidget_add_child(row, Rlabel_create(device.name.c_str()));
        Rslot_set_valign(name, R_VALIGN_CENTER);
        auto seen = Rwidget_add_child(row, Rlabel_create(device.last_seen ? ("last seen " + age_of(device.last_seen) + " ago").c_str() : "not connected yet"));
        Rlabel_set_text_size(seen, 12);
        Rwidget_set_class(seen, "muted");
        Rslot_set_fill(seen, 1);
        Rslot_set_valign(seen, R_VALIGN_CENTER);
        auto unpair = Rwidget_add_child(row, controls::button("Unpair", controls::Button::Inline));
        Rwidget_set_class(unpair, "danger");
        Rbutton_set_style(unpair, R_BUTTON_FLAT);  // destructive, so a text action, not a raised one
        Rwidget_set_name(unpair, ("share.unpair:" + device.name).c_str());
        Rwidget_set_tooltip(unpair, ("Unpair " + device.name + ": its links stop working, the other devices stay paired").c_str());
        Rbutton_set_clicked_callback(unpair, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const std::string tag = Rwidget_get_name(button);
            const auto device = tag.substr(tag.find(':') + 1);
            DeviceRegistry registry;
            if (registry.unpair(device)) app.set_status("Unpaired " + device + " · its connection closes within seconds");
            app.share_devices_shown_.clear();
            app.refresh_share();
        }, this);
    }
}

} // namespace stellar
