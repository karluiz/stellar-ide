// Remote: chats that run on a paired Stellar server, and this computer's own share over Tailscale.
// The server side is core/remote.cpp; this file only connects, draws and sends.
#include "app.hpp"

#include "controls.hpp"
#include "tailscale.hpp"
#include "wake.hpp"

#include <atomic>
#include <thread>

namespace stellar {
namespace {

using json = nlohmann::json;

std::string harness_key_at(int index) { return index == 1 ? "kimi" : index == 2 ? "copilot" : "claude"; }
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
    if (name == "nav.remote") open_remote_view();
    else if (name == "remote.server") {
        remote_client_.disconnect();
        remote_server_name_.clear();
        refresh_remote();
    }
    else if (name == "remote.connect") {
        if (remote_client_.connected()) {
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
    }
    else if (name == "remote.mission.stop") remote_calls_[remote_client_.call("mission.stop")] = "mission";
    else if (name == "remote.mission.approve" || name == "remote.mission.reject") {
        remote_calls_[remote_client_.call("mission.approve", {{"approved", name == "remote.mission.approve"}})] = "mission";
    }
    else if (name == "share.toggle") toggle_share();
    else if (name == "share.copy") {
        if (share_) {
            Rclipboard_set_text(pairing_link(share_->link).c_str());
            set_status("Pairing link copied · paste it on the other device under Remote");
        }
    }
    else return false;
    return true;
}

void App::open_remote_view() {
    set_sidebar_visibility(false, false);
    set_active_view(id("more.tabs"), kRemoteView);
    set_active_view(id("center.tabs"), 3);
    refresh_remote_servers();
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
    Rwidget_set_enabled(id("remote.send"), connected && !remote_running_);
    Rwidget_set_visibility(id("remote.stop"), connected && remote_running_ ? R_VISIBLE : R_COLLAPSED);
    Rlabel_set_text(id("remote.summary"), connected
        ? ("Connected to " + remote_server_name_ + " · chats run in its workspace and keep going while this computer sleeps.").c_str()
        : "Chats that run on a paired Stellar server. Its agents keep working while this computer sleeps.");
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
    const auto server = remote_store_.servers()[static_cast<std::size_t>(index)];
    set_status("Connecting to " + server.name + "…");
    Rwindow_request_redraw(window_);
    std::string error;
    if (!remote_client_.connect(server, error, 3000)) {
        set_status("Cannot connect to " + server.name + " · " + error +
                   (tailscale_status().running ? "" : " · is Tailscale on here?"));
        refresh_remote();
        return;
    }
    remote_server_name_ = server.name;
    remote_calls_.clear();
    remote_calls_[remote_client_.call("hello")] = "hello";
    remote_calls_[remote_client_.call("threads.list")] = "threads.first";
    remote_calls_[remote_client_.call("missions.list")] = "missions.first";
    refresh_remote();
}

Rid App::remote_add_message(const std::string& role, const std::string& text, bool user) {
    auto card = Rwidget_create(R_WIDGET_BORDER);
    Rborder_set_padding(card, user ? 12 : 4, user ? 12 : 0, user ? 12 : 4, user ? 12 : 0);
    auto box = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(box, 6);
    if (!user) {
        auto heading = Rwidget_add_child(box, Rlabel_create(role == "RUN ERROR" ? "RUN ERROR" : "AGENT"));
        Rlabel_set_text_size(heading, 10);
        Rwidget_set_class(heading, "section");
    }
    auto body = Rwidget_add_child(box, Rlabel_create(text.c_str()));
    Rlabel_set_text_size(body, 14);
    Rlabel_set_wrap(body, R_TRUE);
    Rlabel_set_markdown(body, R_TRUE);
    apply_message_style(card, user);
    Rwidget_add_child(id("remote.transcript"), card);
    Rscroll_box_scroll_to_end(id("remote.transcript.scroll"));
    return body;
}

void App::remote_render_thread(const json& thread) {
    Rwidget_clear_children(id("remote.transcript"));
    remote_stream_label_ = R_INVALID_ID;
    remote_streamed_.clear();
    Rlabel_set_text(id("remote.thread.title"), thread.value("title", "Chat").c_str());
    for (const auto& message : thread.value("messages", json::array())) {
        remote_add_message(message.value("role", ""), message.value("text", ""), message.value("user", false));
    }
    remote_running_ = thread.value("running", false);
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
    for (std::size_t i = 0; i < remote_threads_.size(); ++i) {
        const auto& thread = remote_threads_[i];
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
    remote_add_message("YOU", prompt, true);
    Rtext_editor_set_text(id("remote.prompt"), "");
    remote_running_ = true;
    Rlabel_set_text(id("remote.state"), "Starting the agent on the server…");
    refresh_remote();
}

void App::pump_remote() {
    if (share_) refresh_share();
    if (!remote_client_.connected() && remote_server_name_.empty()) return;
    for (auto& message : remote_client_.drain()) {
        if (message.method == "connection.closed") {
            set_status("The connection to " + remote_server_name_ + " closed");
            remote_client_.disconnect();
            remote_server_name_.clear();
            remote_running_ = false;
            refresh_remote();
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
            set_status(remote_server_name_ + " · " + message.params.value("title", "") + " · " + message.params.value("text", ""));
            continue;
        }
        if (message.method == "thread.changed") {
            remote_calls_[remote_client_.call("threads.list")] = "threads";
        } else if (message.method == "turn.ended" && thread_id == remote_thread_id_) {
            remote_running_ = false;
            remote_open_thread(thread_id);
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
            } else if (kind == "tool" || kind == "subagent") {
                const auto detail = message.params.value("detail", "");
                Rlabel_set_text(id("remote.state"), (message.params.value("name", "Working") + (detail.empty() ? "" : " · " + detail)).c_str());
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

void App::remote_open_mission(const std::string& path) {
    const bool changed = path != remote_mission_path_;
    remote_mission_path_ = path;
    set_active_view(id("remote.pages"), 1);
    json workflow;
    for (const auto& item : remote_missions_.value("workflows", json::array())) if (item.value("path", "") == path) workflow = item;
    if (workflow.is_null()) return;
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
    Rwidget_set_enabled(id("remote.mission.run"), !running && !other_active && remote_client_.connected());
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
    const auto content = Rwindow_get_content(window_);
    const auto tone = [&](Rid label, RColorRole role) {
        float c[4];
        Rwidget_get_color(content, role, &c[0], &c[1], &c[2], &c[3]);
        Rlabel_set_color(label, c[0], c[1], c[2], c[3]);
    };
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
        auto dot = Rwidget_add_child(line, Rlabel_create("\xE2\x97\x8F"));
        Rlabel_set_text_size(dot, 10);
        Rslot_set_valign(dot, R_VALIGN_CENTER);
        if (status == "failed" || status == "stopped") tone(dot, R_COLOR_DANGER);
        else if (status == "running" || status == "waiting") tone(dot, R_COLOR_ACCENT);
        else if (status == "succeeded") tone(dot, R_COLOR_SUCCESS);
        else Rwidget_set_class(dot, "muted");
        auto name = Rwidget_add_child(line, Rlabel_create(step.value("id", "").c_str()));
        Rlabel_set_text_size(name, 13);
        Rslot_set_valign(name, R_VALIGN_CENTER);
        const auto who = step.value("type", "") == "approval" ? std::string("human gate") : step.value("agent", "");
        auto agent = Rwidget_add_child(line, Rlabel_create(who.c_str()));
        Rlabel_set_text_size(agent, 11);
        Rwidget_set_class(agent, "muted");
        Rslot_set_fill(agent, 1);
        Rslot_set_valign(agent, R_VALIGN_CENTER);
        auto state = Rwidget_add_child(line, Rlabel_create(status.c_str()));
        Rlabel_set_text_size(state, 11);
        Rwidget_set_class(state, "muted");
        if (status == "failed") set_label_danger(state, true);
        Rslot_set_valign(state, R_VALIGN_CENTER);
        auto text = step.value("error", "").empty() ? step.value("output", "") : step.value("error", "");
        split_team_note(text);  // the team note is for the chat, not the flight
        while (!text.empty() && (text.back() == '\n' || text.back() == ' ')) text.pop_back();
        if (text.empty()) continue;
        if (text.size() > 320) text = text.substr(0, 320) + "…";
        auto body = Rwidget_add_child(box, Rlabel_create(text.c_str()));
        Rlabel_set_text_size(body, 13);
        Rlabel_set_wrap(body, R_TRUE);
        Rlabel_set_markdown(body, R_TRUE);
        Rslot_set_padding(body, 18, 0, 0, 0);  // under the step name, past the dot
    }
}

void App::toggle_share() {
    if (share_) {
        share_.reset();
        set_status("Stopped sharing this computer");
        refresh_share();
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
    const std::string installed = STELLAR_IDE_INSTALLED_KNOWLEDGE_BIN;
    std::error_code exists;
    options.knowledge_binary = std::filesystem::exists(installed, exists) ? installed : STELLAR_IDE_KNOWLEDGE_BIN;
    // All interfaces, tailnet peers only: see serve_main in core/remote.cpp.
    options.bind = "0.0.0.0";
    options.tailnet_only = true;
    options.missions = false;  // the app runs this workspace's missions itself
    const auto settings = load_share_settings();
    options.token = settings.token;
    options.port = settings.port;
    std::string error;
    if (!share->server.start(options, error)) {
        set_status("Cannot share this computer · " + error);
        Rlabel_set_text(id("share.status"), error.c_str());
        return;
    }
    share->link = {share->server.options().name, tailscale_address(status), share->server.port(), options.token};
    auto* raw = share.get();
    share->thread = std::thread([raw] { raw->server.run(raw->stop); });
    share_ = std::move(share);
    Rtext_input_set_text(id("share.link"), pairing_link(share_->link).c_str());
    set_status("Sharing " + workspace_.name() + " on your tailnet · copy the link to pair a device");
    refresh_share();
}

void App::refresh_share() {
    const bool sharing = share_ != nullptr;
    Rbutton_set_text(id("share.toggle"), sharing ? "Stop sharing" : "Share over Tailscale");
    Rwidget_set_visibility(id("share.link.row"), sharing ? R_VISIBLE : R_COLLAPSED);
    if (!sharing) {
        Rlabel_set_text(id("share.status"), "Let your other devices run chats in this workspace, over your Tailscale tailnet.");
        return;
    }
    const auto clients = share_->server.clients();
    const auto text = "Sharing " + workspace_.name() + " as " + share_->link.host + " · " +
        (clients == 0 ? std::string("no device connected") : std::to_string(clients) + (clients == 1 ? " device connected" : " devices connected"));
    if (const char* current = Rlabel_get_text(id("share.status")); !current || text != current) Rlabel_set_text(id("share.status"), text.c_str());
}

} // namespace stellar
