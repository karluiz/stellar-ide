// Remote: chats that run on a paired Stellar server, and this computer's own share over Tailscale.
// The server side is core/remote.cpp; this file only connects, draws and sends.
#include "app.hpp"

#include "tailscale.hpp"
#include "wake.hpp"

#include <atomic>
#include <thread>

namespace stellar {
namespace {

using json = nlohmann::json;

std::string harness_key_at(int index) { return index == 1 ? "kimi" : index == 2 ? "copilot" : "claude"; }
std::string mode_key_at(int index) { return index == 1 ? "ask" : index == 2 ? "review" : "build"; }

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
        remote_running_ = false;
        refresh_remote();
        Rwidget_focus(id("remote.prompt"));
    }
    else if (name == "remote.send") remote_send();
    else if (name == "remote.stop") {
        if (!remote_thread_id_.empty()) remote_calls_[remote_client_.call("turn.stop", {{"thread_id", remote_thread_id_}})] = "stop";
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
        auto title = thread.value("title", "Chat");
        if (thread.value("running", false)) title = "● " + title;
        auto row = Rwidget_add_child(rows, Rbutton_create(title.c_str()));
        Rbutton_set_style(row, R_BUTTON_FLAT);
        Rwidget_set_tooltip(row, (thread.value("harness", "") + " · " + std::to_string(thread.value("messages", 0)) + " messages").c_str());
        Rwidget_set_user_handle(row, reinterpret_cast<void*>(i));
        Rbutton_set_clicked_callback(row, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto index = reinterpret_cast<std::size_t>(Rwidget_get_user_handle(button));
            if (index < app.remote_threads_.size()) app.remote_open_thread(app.remote_threads_[index].value("id", ""));
        }, this);
    }
}

void App::remote_open_thread(const std::string& thread_id) {
    remote_thread_id_ = thread_id;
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
                if (purpose == "threads.first" && remote_thread_id_.empty() && !remote_threads_.empty()) {
                    remote_open_thread(remote_threads_.front().value("id", ""));
                }
            } else if (purpose == "thread" && message.result.value("id", "") == remote_thread_id_) {
                remote_render_thread(message.result);
            } else if (purpose == "start") {
                remote_thread_id_ = message.result.value("thread_id", remote_thread_id_);
            }
            continue;
        }
        const auto thread_id = message.params.value("thread_id", "");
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
