#include "remote.hpp"

#include "endurance_controller.hpp"
#include "scheduler_lock.hpp"
#include "search_path.hpp"
#include "service.hpp"
#include "tailscale.hpp"
#include "wake.hpp"
#include "websocket.hpp"
#include "workspace.hpp"

#include <arpa/inet.h>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <poll.h>
#include <random>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace stellar {
namespace {

using json = nlohmann::json;

std::string percent_encode(const std::string& value) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out.push_back(static_cast<char>(c));
        else { out.push_back('%'); out.push_back(hex[c >> 4]); out.push_back(hex[c & 15]); }
    }
    return out;
}

std::string percent_decode(const std::string& value) {
    std::string out;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && i + 2 < value.size() && std::isxdigit(static_cast<unsigned char>(value[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(value[i + 2]))) {
            out.push_back(static_cast<char>(std::stoi(value.substr(i + 1, 2), nullptr, 16)));
            i += 2;
        } else {
            out.push_back(value[i] == '+' ? ' ' : value[i]);
        }
    }
    return out;
}

// The value of `key` in a "a=1&b=2" query.
std::string query_value(const std::string& query, const std::string& key) {
    std::size_t at = 0;
    while (at <= query.size()) {
        const auto end = query.find('&', at);
        const auto part = query.substr(at, end == std::string::npos ? std::string::npos : end - at);
        const auto equals = part.find('=');
        if (part.substr(0, equals) == key) return equals == std::string::npos ? "" : percent_decode(part.substr(equals + 1));
        if (end == std::string::npos) break;
        at = end + 1;
    }
    return {};
}

bool same_secret(const std::string& a, const std::string& b) {
    if (a.size() != b.size() || a.empty()) return false;
    unsigned char difference = 0;
    for (std::size_t i = 0; i < a.size(); ++i) difference |= static_cast<unsigned char>(a[i] ^ b[i]);
    return difference == 0;
}

std::string random_token() {
    std::random_device random;
    static const char* hex = "0123456789abcdef";
    std::string token;
    for (int i = 0; i < 32; ++i) {
        const auto byte = random() & 0xFF;
        token.push_back(hex[byte >> 4]);
        token.push_back(hex[byte & 15]);
    }
    return token;
}

std::string host_name() {
    char name[256] = {};
    if (::gethostname(name, sizeof(name) - 1) != 0) return "Stellar server";
    std::string value = name;
    if (const auto dot = value.find('.'); dot != std::string::npos) value.resize(dot);
    return value.empty() ? "Stellar server" : value;
}

const char* mode_key(RunMode mode) { return mode == RunMode::Ask ? "ask" : mode == RunMode::Review ? "review" : "build"; }
RunMode mode_from_key(const std::string& key) { return key == "ask" ? RunMode::Ask : key == "review" ? RunMode::Review : RunMode::Build; }

const char* event_kind_key(EventKind kind) {
    switch (kind) {
    case EventKind::SessionStarted: return "session";
    case EventKind::ThoughtDelta: return "thinking";
    case EventKind::AssistantDelta: return "delta";
    case EventKind::AssistantMessage: return "message";
    case EventKind::ToolStarted: return "tool";
    case EventKind::ToolFinished: return "tool_done";
    case EventKind::SubagentStarted: return "subagent";
    case EventKind::SubagentFinished: return "subagent_done";
    case EventKind::RunFinished: return "finished";
    case EventKind::Error: return "error";
    }
    return "error";
}

json thread_summary(const ConversationThread& thread, bool running) {
    return {{"id", thread.id}, {"title", thread.title}, {"updated_at", thread.updated_at}, {"harness", harness_key(thread.harness)},
            {"agent", thread.agent}, {"failed", thread.failed}, {"running", running}, {"messages", thread.messages.size()}};
}

json thread_detail(const ConversationThread& thread, bool running) {
    auto value = thread_summary(thread, running);
    json messages = json::array();
    for (const auto& message : thread.messages) {
        messages.push_back({{"role", message.role}, {"text", message.text}, {"user", message.user}, {"at", message.at}});
    }
    value["messages"] = messages;
    value["last_run_error"] = thread.last_run_error;
    return value;
}

json run_summary(const EnduranceRun& run) {
    json steps = json::array();
    json approval = nullptr;
    for (const auto& step : run.snapshot.steps) {
        const auto& result = endurance_result(run, step.id);
        auto output = result.output;
        if (output.size() > 600) output = "…" + output.substr(output.size() - 600);
        steps.push_back({{"id", step.id}, {"type", step.type}, {"agent", step.agent}, {"status", result.status},
                         {"error", result.error}, {"output", output}});
        if (step.type == "approval" && result.status == "waiting") approval = {{"step", step.id}, {"prompt", step.prompt}};
    }
    return {{"id", run.id}, {"workflow", run.workflow_name}, {"workflow_path", run.workflow_path}, {"status", run.status},
            {"error", run.error}, {"scheduled", run.scheduled}, {"created_at", run.created_at}, {"finished_at", run.finished_at},
            {"steps", steps}, {"approval", approval}};
}

std::atomic<bool>* interrupt_flag = nullptr;
void on_interrupt(int) {
    if (interrupt_flag) interrupt_flag->store(true);
}

} // namespace

std::string pairing_link(const RemoteServer& server) {
    const bool ipv6 = server.host.find(':') != std::string::npos;
    return "stellar://" + (ipv6 ? "[" + server.host + "]" : server.host) + ":" + std::to_string(server.port) +
        "/?token=" + percent_encode(server.token) + "&name=" + percent_encode(server.name);
}

std::optional<RemoteServer> parse_pairing_link(const std::string& raw) {
    auto link = raw;
    while (!link.empty() && std::isspace(static_cast<unsigned char>(link.back()))) link.pop_back();
    while (!link.empty() && std::isspace(static_cast<unsigned char>(link.front()))) link.erase(link.begin());
    const std::string scheme = "stellar://";
    if (link.rfind(scheme, 0) != 0) return std::nullopt;
    auto rest = link.substr(scheme.size());
    const auto query_at = rest.find('?');
    const auto query = query_at == std::string::npos ? std::string() : rest.substr(query_at + 1);
    auto authority = rest.substr(0, std::min(query_at, rest.find('/')));
    RemoteServer server;
    std::string port;
    if (!authority.empty() && authority.front() == '[') {
        const auto close = authority.find(']');
        if (close == std::string::npos) return std::nullopt;
        server.host = authority.substr(1, close - 1);
        if (close + 1 < authority.size() && authority[close + 1] == ':') port = authority.substr(close + 2);
    } else {
        const auto colon = authority.rfind(':');
        server.host = authority.substr(0, colon);
        if (colon != std::string::npos) port = authority.substr(colon + 1);
    }
    try {
        server.port = port.empty() ? default_server_port : std::stoi(port);
    } catch (const std::exception&) {
        return std::nullopt;
    }
    server.token = query_value(query, "token");
    server.name = query_value(query, "name");
    if (server.name.empty()) server.name = server.host;
    if (server.host.empty() || server.token.empty() || server.port <= 0 || server.port > 65535) return std::nullopt;
    return server;
}

std::filesystem::path stellar_config_folder() {
    if (const char* config = std::getenv("XDG_CONFIG_HOME"); config && *config) return std::filesystem::path(config) / "stellar";
    if (const char* home = std::getenv("HOME"); home && *home) return std::filesystem::path(home) / ".config" / "stellar";
    return std::filesystem::temp_directory_path() / "stellar";
}

RemoteStore::RemoteStore(std::filesystem::path file) : file_(std::move(file)) {}

void RemoteStore::load() {
    servers_.clear();
    std::error_code error;
    if (!std::filesystem::is_regular_file(file_, error)) return;
    try {
        const auto data = json::parse(read_file(file_));
        for (const auto& item : data.value("servers", json::array())) {
            RemoteServer server{item.value("name", ""), item.value("host", ""), item.value("port", default_server_port), item.value("token", "")};
            if (!server.host.empty() && !server.token.empty()) servers_.push_back(server);
        }
    } catch (const std::exception&) {
    }
}

void RemoteStore::save() const {
    json servers = json::array();
    for (const auto& server : servers_) {
        servers.push_back({{"name", server.name}, {"host", server.host}, {"port", server.port}, {"token", server.token}});
    }
    write_file(file_, json{{"servers", servers}}.dump(2) + "\n");
    ::chmod(file_.c_str(), 0600);
}

void RemoteStore::add(const RemoteServer& server) {
    remove(server.host, server.port);
    servers_.push_back(server);
}

void RemoteStore::remove(const std::string& host, int port) {
    std::erase_if(servers_, [&](const auto& server) { return server.host == host && server.port == port; });
}

ShareSettings load_share_settings(bool new_token) {
    const auto file = stellar_config_folder() / "server.json";
    ShareSettings settings;
    std::error_code error;
    if (std::filesystem::is_regular_file(file, error)) {
        try {
            const auto data = json::parse(read_file(file));
            settings.token = data.value("token", "");
            settings.port = data.value("port", default_server_port);
        } catch (const std::exception&) {
        }
    }
    if (settings.token.empty() || new_token) {
        settings.token = random_token();
        write_file(file, json{{"token", settings.token}, {"port", settings.port}}.dump(2) + "\n");
        ::chmod(file.c_str(), 0600);
    }
    return settings;
}

bool tailnet_or_loopback(const std::string& address) {
    if (address == "::1" || address.rfind("127.", 0) == 0) return true;
    in_addr v4{};
    if (::inet_pton(AF_INET, address.c_str(), &v4) == 1) return (ntohl(v4.s_addr) & 0xFFC00000u) == 0x64400000u;
    in6_addr v6{};
    if (::inet_pton(AF_INET6, address.c_str(), &v6) == 1) {
        const auto* bytes = reinterpret_cast<const unsigned char*>(&v6);
        return bytes[0] == 0xfd && bytes[1] == 0x7a && bytes[2] == 0x11 && bytes[3] == 0x5c && bytes[4] == 0xa1 && bytes[5] == 0xe0;
    }
    return false;
}

// ------------------------------------------------------------------------------------------------
// Server

struct Server::Impl {
    ServerOptions options;
    int listen_fd = -1;
    int port = 0;
    std::unique_ptr<CoreService> service;
    // Missions and their schedules, run here without any interface.
    std::unique_ptr<Workspace> mission_workspace;
    std::unique_ptr<CheckpointStore> checkpoints;
    std::unique_ptr<GitMissionStore> worktrees;
    std::unique_ptr<EnduranceController> missions;
    std::unique_ptr<EnduranceStore> mission_store;
    std::unique_ptr<SchedulerLock> scheduler_lock;
    std::vector<EnduranceWorkflow> workflows;
    std::chrono::steady_clock::time_point next_mission_check{};
    std::chrono::steady_clock::time_point next_mission_broadcast{};
    bool missions_dirty = false;
    std::vector<std::unique_ptr<ws::Connection>> clients;
    std::atomic<std::size_t> client_count{0};  // read from other threads (the desktop share)

    ~Impl() {
        clients.clear();
        if (listen_fd >= 0) ::close(listen_fd);
    }

    static bool accept_target(const std::string& target, void* user) {
        const auto* self = static_cast<Impl*>(user);
        const auto query_at = target.find('?');
        const auto path = target.substr(0, query_at);
        if (path != "/rpc" && path != "/") return false;
        return same_secret(query_value(query_at == std::string::npos ? "" : target.substr(query_at + 1), "token"), self->options.token);
    }

    void accept_client() {
        const int fd = ::accept(listen_fd, nullptr, nullptr);
        if (fd < 0) return;
        const auto address = ws::peer_address(fd);
        if (options.tailnet_only && !tailnet_or_loopback(address)) {
            std::cerr << "Refused " << address << ": not on the tailnet\n";
            ::close(fd);
            return;
        }
        std::string target, error;
        if (!ws::server_handshake(fd, target, error, &Impl::accept_target, this)) {
            std::cerr << "Refused " << address << ": " << error << "\n";
            ::close(fd);
            return;
        }
        std::cerr << "Paired client connected from " << address << "\n";
        clients.push_back(std::make_unique<ws::Connection>(fd, false));
    }

    json handle(const std::string& method, const json& params) {
        if (method == "hello") {
            return {{"name", options.name}, {"workspace", service->workspace().root().string()},
                    {"workspace_name", service->workspace().name()}, {"version", 1},
                    {"harnesses", json::array({"claude", "kimi", "copilot"})}};
        }
        if (method == "threads.list") {
            json list = json::array();
            for (const auto& thread : service->threads()) list.push_back(thread_summary(thread, service->running(thread.id)));
            return list;
        }
        if (method == "threads.get") {
            const auto id = params.value("id", "");
            const auto thread = service->thread(id);
            if (!thread) throw std::runtime_error("No chat " + id);
            return thread_detail(*thread, service->running(id));
        }
        if (method == "turn.start") {
            TurnRequest request;
            request.thread_id = params.value("thread_id", "");
            request.prompt = params.value("prompt", "");
            request.mode = mode_from_key(params.value("mode", "build"));
            request.harness = harness_from_key(params.value("harness", "claude"), Harness::ClaudeCode);
            request.model = params.value("model", "");
            request.effort = params.value("effort", "");
            request.agent = params.value("agent", "");
            std::string thread_id, error;
            const bool started = service->start_turn(request, thread_id, error);
            if (!thread_id.empty()) broadcast("thread.changed", {{"thread_id", thread_id}});
            if (!started) throw std::runtime_error(error);
            return {{"thread_id", thread_id}};
        }
        if (method == "turn.stop") return {{"stopped", service->stop_turn(params.value("thread_id", ""))}};
        if (method.rfind("mission", 0) == 0 && !missions) throw std::runtime_error("This server does not run missions");
        if (method == "missions.list") return missions_state();
        if (method == "mission.start") {
            const auto path = params.value("path", "");
            const auto found = std::find_if(workflows.begin(), workflows.end(), [&](const auto& workflow) { return workflow.path.string() == path; });
            if (found == workflows.end()) throw std::runtime_error("No mission " + path + " in this workspace");
            const auto input = params.value("input", found->input_default);
            std::string error;
            if (!missions->start(*found, input, false, error)) throw std::runtime_error(error);
            missions_dirty = true;
            return {{"run_id", missions->active_run() ? missions->active_run()->id : ""}};
        }
        if (method == "mission.stop") {
            missions->stop();
            missions_dirty = true;
            return {{"stopped", true}};
        }
        if (method == "mission.approve") {
            std::string error;
            if (!missions->approve(params.value("approved", false), error)) throw std::runtime_error(error);
            missions_dirty = true;
            return {{"ok", true}};
        }
        if (method == "mission.resume") {
            std::string error;
            if (!missions->resume(params.value("run_id", ""), error)) throw std::runtime_error(error);
            missions_dirty = true;
            return {{"ok", true}};
        }
        throw std::invalid_argument("Unknown method " + method);
    }

    void start_missions(const std::filesystem::path& root) {
        mission_workspace = std::make_unique<Workspace>(root);
        checkpoints = std::make_unique<CheckpointStore>(root);
        worktrees = std::make_unique<GitMissionStore>(root);
        try {
            checkpoints->load();
            worktrees->load();
        } catch (const std::exception& error) {
            std::cerr << "Missions: " << error.what() << "\n";
        }
        missions = std::make_unique<EnduranceController>(*mission_workspace, *checkpoints, *worktrees, options.knowledge_binary, EndurancePreferences{});
        missions->set_callbacks(
            [this] { missions_dirty = true; },
            [this](const std::string& title, const std::string& text, bool error, const std::string& key) {
                std::cerr << title << " · " << text << "\n";
                broadcast("mission.notify", {{"title", title}, {"text", text}, {"error", error}, {"key", key}});
            },
            [](const EnduranceRun&) {});
        missions->load();
        mission_store = std::make_unique<EnduranceStore>(root);
        scheduler_lock = std::make_unique<SchedulerLock>(root, "stellar-ide serve on " + options.name);
        missions->set_scheduler(false);
    }

    json missions_state() {
        json list = json::array();
        for (const auto& workflow : workflows) {
            const auto* schedule = missions->schedule(workflow.path);
            list.push_back({{"path", workflow.path.string()}, {"name", workflow.name}, {"description", workflow.description},
                            {"steps", workflow.steps.size()}, {"input_default", workflow.input_default},
                            {"input_required", workflow.input_required},
                            {"recurrence", workflow.recurrence.enabled ? workflow.recurrence.expression : ""},
                            {"next_at", schedule && workflow.recurrence.enabled ? schedule->next_at : 0},
                            {"busy", missions->busy_workflow(workflow.path)}});
        }
        json runs = json::array();
        const auto& history = missions->runs();
        for (std::size_t i = 0; i < history.size() && i < 8; ++i) runs.push_back(run_summary(history[i]));
        return {{"workflows", list}, {"active", missions->active_run() ? run_summary(*missions->active_run()) : json(nullptr)},
                {"runs", runs}, {"scheduler", {{"here", scheduler_lock->held()}, {"holder", scheduler_lock->held() ? "" : scheduler_lock->holder()}}}};
    }

    void tick_missions() {
        const auto now = std::chrono::steady_clock::now();
        if (now >= next_mission_check) {
            next_mission_check = now + std::chrono::seconds(5);
            // The desktop app may edit missions; read them again, and claim the schedule when free.
            try {
                workflows = mission_store->load_workflows();
            } catch (const std::exception& error) {
                std::cerr << "Missions: " << error.what() << "\n";
            }
            const bool was = scheduler_lock->held();
            const bool owner = scheduler_lock->try_acquire();
            missions->set_scheduler(owner);
            if (owner != was) {
                std::cerr << (owner ? "Firing this workspace's scheduled missions\n" : "Another Stellar fires the scheduled missions\n");
                missions_dirty = true;
            }
        }
        missions->tick(workflows);
        if (missions_dirty && now >= next_mission_broadcast) {
            missions_dirty = false;
            next_mission_broadcast = now + std::chrono::milliseconds(400);
            broadcast("missions.changed", missions_state());
        }
    }

    void respond(ws::Connection& client, const std::string& text) {
        json reply{{"jsonrpc", "2.0"}};
        try {
            const auto request = json::parse(text);
            reply["id"] = request.value("id", json());
            try {
                reply["result"] = handle(request.value("method", ""), request.value("params", json::object()));
            } catch (const std::invalid_argument& error) {
                reply["error"] = {{"code", -32601}, {"message", error.what()}};
            } catch (const std::exception& error) {
                reply["error"] = {{"code", -32000}, {"message", error.what()}};
            }
            if (!request.contains("id")) return;  // a notification wants no answer
        } catch (const std::exception&) {
            reply["id"] = nullptr;
            reply["error"] = {{"code", -32700}, {"message", "Not JSON"}};
        }
        client.send_text(reply.dump());
    }

    void broadcast(const std::string& method, const json& params) {
        const auto text = json{{"jsonrpc", "2.0"}, {"method", method}, {"params", params}}.dump();
        for (auto& client : clients) client->send_text(text);
    }

    void serve_once(int timeout_ms) {
        std::vector<pollfd> fds{{listen_fd, POLLIN, 0}};
        for (const auto& client : clients) fds.push_back({client->fd(), POLLIN, 0});
        // While a turn runs its events arrive through the service, so wait briefly.
        const bool active = !service->running_threads().empty() || (missions && missions->busy());
        const int wait = active ? std::min(timeout_ms, 30) : timeout_ms;
        if (::poll(fds.data(), fds.size(), wait) > 0) {
            if (fds[0].revents & POLLIN) accept_client();
            for (std::size_t i = 1; i < fds.size(); ++i) {
                if (!(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
                auto& client = *clients[i - 1];
                std::vector<std::string> messages;
                client.read(messages);
                for (const auto& message : messages) respond(client, message);
            }
        }
        std::erase_if(clients, [](const auto& client) { return !client->open(); });
        client_count = clients.size();
        if (missions) tick_missions();
        for (const auto& event : service->poll()) {
            if (event.kind == ServiceEvent::Kind::ThreadChanged) {
                broadcast("thread.changed", {{"thread_id", event.thread_id}});
            } else if (event.kind == ServiceEvent::Kind::TurnEnded) {
                broadcast("turn.ended", {{"thread_id", event.thread_id}});
            } else {
                const auto& agent = event.event;
                broadcast("turn.event", {{"thread_id", event.thread_id}, {"kind", event_kind_key(agent.kind)}, {"text", agent.text},
                                         {"name", agent.name}, {"detail", agent.detail}, {"tool_id", agent.tool_id},
                                         {"parent_tool_id", agent.parent_tool_id}, {"is_error", agent.is_error},
                                         {"cost_usd", agent.cost_usd}});
            }
        }
    }
};

Server::Server() : impl_(std::make_unique<Impl>()) {}
Server::~Server() = default;

bool Server::start(const ServerOptions& options, std::string& error) {
    impl_->options = options;
    if (impl_->options.name.empty()) impl_->options.name = host_name();
    if (impl_->options.token.size() < 16) {
        error = "The pairing token is missing or too short";
        return false;
    }
    std::error_code exists;
    if (!std::filesystem::is_directory(options.workspace, exists)) {
        error = "No workspace folder at " + options.workspace.string();
        return false;
    }
    impl_->listen_fd = ws::listen_tcp(options.bind, options.port, impl_->port, error);
    if (impl_->listen_fd < 0) return false;
    impl_->service = std::make_unique<CoreService>(std::filesystem::absolute(options.workspace), options.knowledge_binary);
    if (options.missions) impl_->start_missions(std::filesystem::absolute(options.workspace));
    return true;
}

void Server::serve_once(int timeout_ms) { impl_->serve_once(timeout_ms); }

void Server::run(const std::atomic<bool>& stop) {
    while (!stop.load()) impl_->serve_once(250);
}

int Server::port() const { return impl_->port; }
const ServerOptions& Server::options() const { return impl_->options; }
std::size_t Server::clients() const { return impl_->client_count.load(); }

int serve_main(int argc, char** argv, const std::filesystem::path& knowledge_binary) {
    ServerOptions options;
    options.workspace = std::filesystem::current_path();
    options.knowledge_binary = knowledge_binary;
    std::string pairing_address;
    bool tailscale = false;
    bool new_token = false;
    bool port_given = false;
    for (int i = 0; i < argc; ++i) {
        const std::string argument = argv[i];
        const auto value = [&]() -> std::string {
            if (i + 1 >= argc) throw std::runtime_error(argument + " needs a value");
            return argv[++i];
        };
        try {
            if (argument == "--workspace") options.workspace = value();
            else if (argument == "--bind") options.bind = value();
            else if (argument == "--port") { options.port = std::stoi(value()); port_given = true; }
            else if (argument == "--pairing-address") pairing_address = value();
            else if (argument == "--name") options.name = value();
            else if (argument == "--tailscale") tailscale = true;
            else if (argument == "--new-token") new_token = true;
            else if (argument == "--help" || argument == "-h") {
                std::cout <<
                    "Usage: stellar-ide serve [--workspace PATH] [--tailscale | --bind ADDRESS] [--port N]\n"
                    "                         [--pairing-address HOST] [--name NAME] [--new-token]\n\n"
                    "Runs Stellar's core for a workspace without a window. Paired clients (Settings, Remote\n"
                    "servers, Add server) start and follow chats on it.\n\n"
                    "  --tailscale         pair over Tailscale: accept only tailnet peers (and this machine)\n"
                    "  --bind ADDRESS      listen on ADDRESS (default 127.0.0.1)\n"
                    "  --pairing-address   the host name or IP clients should dial, if not the bound address\n"
                    "  --new-token         replace the pairing token, unpairing every client\n";
                return 0;
            } else {
                std::cerr << "Unknown option " << argument << " · see stellar-ide serve --help\n";
                return 2;
            }
        } catch (const std::exception& error) {
            std::cerr << error.what() << "\n";
            return 2;
        }
    }
    extend_search_path();
    auto settings = load_share_settings(new_token);
    options.token = settings.token;
    if (!port_given) options.port = settings.port;
    if (tailscale) {
        const auto status = tailscale_status();
        if (!status.running || status.ipv4.empty()) {
            std::cerr << (status.message.empty() ? "No Tailscale address on this machine" : status.message) << "\n";
            return 1;
        }
        // Listen on every interface and refuse every peer outside the tailnet before the handshake:
        // on macOS a socket bound to the Tailscale app's utun address never receives connections.
        options.bind = "0.0.0.0";
        options.tailnet_only = true;
        if (pairing_address.empty()) pairing_address = tailscale_address(status);
    }
    Server server;
    std::string error;
    if (!server.start(options, error)) {
        std::cerr << error << "\n";
        return 1;
    }
    RemoteServer share{server.options().name, pairing_address.empty() ? options.bind : pairing_address, server.port(), options.token};
    if (share.host == "0.0.0.0" || share.host == "::") share.host = host_name();
    std::cout << "Stellar is serving " << std::filesystem::absolute(options.workspace).string() << "\n"
              << "Listening on " << (options.tailnet_only ? "port " + std::to_string(server.port()) + ", tailnet and this machine only"
                                                     : options.bind + ":" + std::to_string(server.port())) << "\n\n"
              << "Pair a client with this link (Settings, Remote servers, Add server):\n  " << pairing_link(share) << "\n\n"
              << "Press Ctrl+C to stop.\n" << std::flush;
    std::atomic<bool> stop{false};
    interrupt_flag = &stop;
    std::signal(SIGINT, on_interrupt);
    std::signal(SIGTERM, on_interrupt);
    std::signal(SIGPIPE, SIG_IGN);
    server.run(stop);
    interrupt_flag = nullptr;
    std::cout << "Stopped.\n";
    return 0;
}

// ------------------------------------------------------------------------------------------------
// Client

struct RemoteClient::Impl {
    std::unique_ptr<ws::Connection> connection;
    std::thread reader;
    std::atomic<bool> stopping{false};
    mutable std::mutex mutex;
    std::condition_variable arrived;
    std::deque<Message> inbox;
    int next_id = 0;

    void read_loop() {
        while (!stopping.load()) {
            pollfd wait{connection->fd(), POLLIN, 0};
            if (::poll(&wait, 1, 200) <= 0) continue;
            std::vector<std::string> texts;
            const bool open = connection->read(texts);
            std::vector<Message> parsed;
            for (const auto& text : texts) {
                try {
                    const auto value = json::parse(text);
                    Message message;
                    if (value.contains("id") && !value.contains("method")) {
                        message.response = true;
                        message.id = value["id"].is_number_integer() ? value["id"].get<int>() : 0;
                        if (value.contains("error")) message.error = value["error"].value("message", "The server reported an error");
                        else message.result = value.value("result", json());
                    } else {
                        message.method = value.value("method", "");
                        message.params = value.value("params", json::object());
                    }
                    parsed.push_back(std::move(message));
                } catch (const std::exception&) {
                }
            }
            if (!open) {
                Message closed;
                closed.method = "connection.closed";
                parsed.push_back(closed);
            }
            if (!parsed.empty()) {
                {
                    std::lock_guard lock(mutex);
                    for (auto& message : parsed) inbox.push_back(std::move(message));
                }
                arrived.notify_all();
                wake();
            }
            if (!open) break;
        }
    }
};

RemoteClient::RemoteClient() : impl_(std::make_unique<Impl>()) {}
RemoteClient::~RemoteClient() { disconnect(); }

bool RemoteClient::connect(const RemoteServer& server, std::string& error, int timeout_ms) {
    disconnect();
    const int fd = ws::connect_tcp(server.host, server.port, timeout_ms, error);
    if (fd < 0) return false;
    // The handshake reads with poll(), so the socket may stay non-blocking.
    if (!ws::client_handshake(fd, server.host, "/rpc?token=" + percent_encode(server.token), error)) {
        ::close(fd);
        return false;
    }
    impl_->connection = std::make_unique<ws::Connection>(fd, true);
    impl_->stopping = false;
    impl_->reader = std::thread([this] { impl_->read_loop(); });
    return true;
}

void RemoteClient::disconnect() {
    impl_->stopping = true;
    if (impl_->connection) impl_->connection->close();
    if (impl_->reader.joinable()) impl_->reader.join();
    impl_->connection.reset();
    std::lock_guard lock(impl_->mutex);
    impl_->inbox.clear();
}

bool RemoteClient::connected() const { return impl_->connection && impl_->connection->open(); }

int RemoteClient::call(const std::string& method, const json& params) {
    if (!connected()) return 0;
    int id;
    {
        std::lock_guard lock(impl_->mutex);
        id = ++impl_->next_id;
    }
    impl_->connection->send_text(json{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}}.dump());
    return id;
}

std::vector<RemoteClient::Message> RemoteClient::drain() {
    std::lock_guard lock(impl_->mutex);
    std::vector<Message> messages(std::make_move_iterator(impl_->inbox.begin()), std::make_move_iterator(impl_->inbox.end()));
    impl_->inbox.clear();
    return messages;
}

std::optional<RemoteClient::Message> RemoteClient::wait(int id, int timeout_ms) {
    std::unique_lock lock(impl_->mutex);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
        for (auto it = impl_->inbox.begin(); it != impl_->inbox.end(); ++it) {
            if (it->response && it->id == id) {
                auto message = std::move(*it);
                impl_->inbox.erase(it);
                return message;
            }
        }
        if (impl_->arrived.wait_until(lock, deadline) == std::cv_status::timeout) return std::nullopt;
    }
}

} // namespace stellar
