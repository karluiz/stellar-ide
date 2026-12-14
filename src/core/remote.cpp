#include "remote.hpp"

#include "endurance_controller.hpp"
#include "scheduler_lock.hpp"
#include "search_path.hpp"
#include "service.hpp"
#include "tailscale.hpp"
#include "turns.hpp"
#include "wake.hpp"
#include "web_client.hpp"
#include "websocket.hpp"
#include "workspace.hpp"

#include <arpa/inet.h>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <ctime>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <mutex>
#include <poll.h>
#include <sys/file.h>
#include <fcntl.h>
#include <random>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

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
        json entry{{"role", message.role}, {"text", message.text}, {"user", message.user}, {"at", message.at}};
        if (message.has_close) {
            const auto& close = message.close;
            entry["close"] = {{"stopped", close.stopped}, {"elapsed_seconds", close.elapsed_seconds}, {"steps", close.steps},
                              {"changed_files", close.changed_files}, {"cost_usd", close.cost_usd}, {"input_tokens", close.input_tokens},
                              {"output_tokens", close.output_tokens}, {"team_note", close.team_note},
                              {"summary", turns::summary(close)}};
        }
        messages.push_back(entry);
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

std::filesystem::path current_executable() {
#ifdef __APPLE__
    char buffer[4096];
    std::uint32_t size = sizeof(buffer);
    if (_NSGetExecutablePath(buffer, &size) == 0) return std::filesystem::weakly_canonical(buffer);
#else
    std::error_code error;
    if (auto path = std::filesystem::read_symlink("/proc/self/exe", error); !error) return path;
#endif
    return "stellar-ide-server";
}

// Server log lines: "2026-12-14T16:27:03-0500 INFO text", on standard error and, with --log, in a
// file (appended under a mutex: the app's share and its own lines may write at once).
std::mutex log_mutex;
std::ofstream log_file;

template <typename... Parts>
void log_line(const char* level, const Parts&... parts) {
    std::ostringstream text;
    (text << ... << parts);
    char stamp[40] = "";
    const std::time_t now = std::time(nullptr);
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%S%z", std::localtime(&now));
    const auto line = std::string(stamp) + " " + level + " " + text.str() + "\n";
    std::lock_guard lock(log_mutex);
    std::cerr << line << std::flush;
    if (log_file.is_open()) log_file << line << std::flush;
}

std::atomic<bool>* interrupt_flag = nullptr;
void on_interrupt(int) {
    if (interrupt_flag) interrupt_flag->store(true);
}

} // namespace

json event_to_json(const ClaudeEvent& event) {
    return {{"kind", event_kind_key(event.kind)}, {"session_id", event.session_id}, {"message_id", event.message_id},
            {"parent_tool_id", event.parent_tool_id}, {"tool_id", event.tool_id}, {"name", event.name}, {"text", event.text},
            {"detail", event.detail}, {"is_error", event.is_error}, {"cost_usd", event.cost_usd},
            {"input_tokens", event.input_tokens}, {"output_tokens", event.output_tokens}, {"cache_tokens", event.cache_tokens},
            {"has_usage", event.has_usage}};
}

ClaudeEvent event_from_json(const json& value) {
    static const std::pair<const char*, EventKind> kinds[] = {
        {"session", EventKind::SessionStarted}, {"thinking", EventKind::ThoughtDelta}, {"delta", EventKind::AssistantDelta},
        {"message", EventKind::AssistantMessage}, {"tool", EventKind::ToolStarted}, {"tool_done", EventKind::ToolFinished},
        {"subagent", EventKind::SubagentStarted}, {"subagent_done", EventKind::SubagentFinished},
        {"finished", EventKind::RunFinished}, {"error", EventKind::Error}};
    ClaudeEvent event;
    const auto kind = value.value("kind", "error");
    for (const auto& [key, mapped] : kinds) if (kind == key) event.kind = mapped;
    event.session_id = value.value("session_id", "");
    event.message_id = value.value("message_id", "");
    event.parent_tool_id = value.value("parent_tool_id", "");
    event.tool_id = value.value("tool_id", "");
    event.name = value.value("name", "");
    event.text = value.value("text", "");
    event.detail = value.value("detail", "");
    event.is_error = value.value("is_error", false);
    event.cost_usd = value.value("cost_usd", -1.0);
    event.input_tokens = value.value("input_tokens", std::uint64_t{0});
    event.output_tokens = value.value("output_tokens", std::uint64_t{0});
    event.cache_tokens = value.value("cache_tokens", std::uint64_t{0});
    event.has_usage = value.value("has_usage", false);
    return event;
}

std::string pairing_link(const RemoteServer& server) {
    const bool ipv6 = server.host.find(':') != std::string::npos;
    return "stellar://" + (ipv6 ? "[" + server.host + "]" : server.host) + ":" + std::to_string(server.port) +
        "/?token=" + percent_encode(server.token) + "&name=" + percent_encode(server.name);
}

std::string web_link(const RemoteServer& server) {
    const bool ipv6 = server.host.find(':') != std::string::npos;
    return "http://" + (ipv6 ? "[" + server.host + "]" : server.host) + ":" + std::to_string(server.port) +
        "/#token=" + percent_encode(server.token) + "&name=" + percent_encode(server.name);
}

namespace {
std::string xml_escape(const std::string& value) {
    std::string out;
    for (const char c : value) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else out.push_back(c);
    }
    return out;
}
std::string systemd_quote(const std::string& value) {
    std::string out = "\"";
    for (const char c : value) {
        if (c == '"' || c == '\\') out.push_back('\\');
        if (c == '%') out.push_back('%');
        out.push_back(c);
    }
    return out + "\"";
}
} // namespace

std::vector<std::string> service_command(const std::filesystem::path& executable, const std::filesystem::path& workspace,
                                         const ServerOptions& options, bool tailscale, const std::string& pairing_address) {
    std::vector<std::string> command{executable.string()};
    if (executable.filename() != "stellar-ide-server") command.push_back("serve");
    command.insert(command.end(), {"--workspace", workspace.string(), "--port", std::to_string(options.port)});
    if (tailscale) command.push_back("--tailscale");
    else command.insert(command.end(), {"--bind", options.bind});
    if (!pairing_address.empty() && !tailscale) command.insert(command.end(), {"--pairing-address", pairing_address});
    if (!options.name.empty()) command.insert(command.end(), {"--name", options.name});
    return command;
}

ServiceDefinition service_definition(const std::vector<std::string>& arguments, const std::filesystem::path& workspace, bool macos) {
    auto slug = Workspace::slugify(workspace.filename().string());
    if (slug.empty()) slug = "workspace";
    std::uint32_t hash = 2166136261u;
    for (const unsigned char c : workspace.string()) { hash ^= c; hash *= 16777619u; }
    char suffix[9];
    std::snprintf(suffix, sizeof(suffix), "%08x", hash);
    ServiceDefinition service;
    service.label = "dev.stellar.serve." + slug + "-" + std::string(suffix).substr(0, 6);
    const char* home = std::getenv("HOME");
    const std::filesystem::path root = home ? home : "/tmp";
    const auto log = stellar_config_folder() / "logs" / (service.label + ".log");
    if (macos) {
        service.file = root / "Library" / "LaunchAgents" / (service.label + ".plist");
        std::string args;
        for (const auto& argument : arguments) args += "        <string>" + xml_escape(argument) + "</string>\n";
        service.content =
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
            "<plist version=\"1.0\">\n<dict>\n"
            "    <key>Label</key>\n    <string>" + service.label + "</string>\n"
            "    <key>ProgramArguments</key>\n    <array>\n" + args + "    </array>\n"
            "    <key>WorkingDirectory</key>\n    <string>" + xml_escape(workspace.string()) + "</string>\n"
            "    <key>RunAtLoad</key>\n    <true/>\n"
            "    <key>KeepAlive</key>\n    <true/>\n"
            "    <key>StandardOutPath</key>\n    <string>" + xml_escape(log.string()) + "</string>\n"
            "    <key>StandardErrorPath</key>\n    <string>" + xml_escape(log.string()) + "</string>\n"
            "</dict>\n</plist>\n";
    } else {
        service.file = root / ".config" / "systemd" / "user" / (service.label + ".service");
        std::string command;
        for (const auto& argument : arguments) command += (command.empty() ? "" : " ") + systemd_quote(argument);
        service.content =
            "[Unit]\nDescription=Stellar serving " + workspace.filename().string() + "\nAfter=network-online.target\n\n"
            "[Service]\nExecStart=" + command + "\nWorkingDirectory=" + workspace.string() + "\n"
            "Restart=on-failure\nRestartSec=5\n\n[Install]\nWantedBy=default.target\n";
    }
    return service;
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

DeviceRegistry::DeviceRegistry(std::filesystem::path file) : file_(std::move(file)) {}

void DeviceRegistry::load() {
    devices_.clear();
    port_ = default_server_port;
    std::error_code error;
    if (!std::filesystem::is_regular_file(file_, error)) return;
    try {
        const auto data = json::parse(read_file(file_));
        port_ = data.value("port", default_server_port);
        for (const auto& item : data.value("devices", json::array())) {
            PairedDevice device{item.value("name", ""), item.value("token", ""), item.value("created_at", std::int64_t{0}),
                                item.value("last_seen", std::int64_t{0})};
            if (!device.name.empty() && device.token.size() >= 16) devices_.push_back(device);
        }
        // server.json from before devices: one shared token.
        if (const auto legacy = data.value("token", ""); legacy.size() >= 16 && devices_.empty()) {
            devices_.push_back({"First device", legacy, 0, 0});
        }
    } catch (const std::exception&) {
    }
}

void DeviceRegistry::save() const {
    json devices = json::array();
    for (const auto& device : devices_) {
        devices.push_back({{"name", device.name}, {"token", device.token}, {"created_at", device.created_at}, {"last_seen", device.last_seen}});
    }
    write_file(file_, json{{"port", port_}, {"devices", devices}}.dump(2) + "\n");
    ::chmod(file_.c_str(), 0600);
}

template <typename Change>
void DeviceRegistry::change(Change change) {
    std::filesystem::create_directories(file_.parent_path());
    const auto lock_path = file_.string() + ".lock";
    const int lock = ::open(lock_path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock >= 0) ::flock(lock, LOCK_EX);
    try {
        load();
        change();
        save();
    } catch (...) {
        if (lock >= 0) ::close(lock);
        throw;
    }
    if (lock >= 0) ::close(lock);  // closing releases the flock
}

PairedDevice DeviceRegistry::pair(const std::string& requested) {
    PairedDevice device;
    change([&] {
    auto name = requested.empty() ? std::string("Device") : requested;
    const auto taken = [&](const std::string& candidate) {
        return std::any_of(devices_.begin(), devices_.end(), [&](const auto& device) { return device.name == candidate; });
    };
    for (int n = 2; taken(name); ++n) name = (requested.empty() ? std::string("Device") : requested) + " " + std::to_string(n);
    device = {name, random_token(), static_cast<std::int64_t>(std::time(nullptr)), 0};
    devices_.push_back(device);
    });
    return device;
}

bool DeviceRegistry::unpair(const std::string& name) {
    bool removed = false;
    change([&] {
        const auto before = devices_.size();
        std::erase_if(devices_, [&](const auto& device) { return device.name == name; });
        removed = devices_.size() != before;
    });
    return removed;
}

const PairedDevice* DeviceRegistry::match(const std::string& token) const {
    const PairedDevice* found = nullptr;
    for (const auto& device : devices_) if (same_secret(token, device.token)) found = &device;  // no early exit
    return found;
}

void DeviceRegistry::touch(const std::string& name) {
    change([&] {
        for (auto& device : devices_) if (device.name == name) device.last_seen = static_cast<std::int64_t>(std::time(nullptr));
    });
}

std::optional<std::filesystem::path> path_inside(const std::filesystem::path& root, const std::string& relative) {
    const std::filesystem::path asked(relative);
    if (asked.is_absolute()) return std::nullopt;
    for (const auto& part : asked) if (part == ".." || part == ".git") return std::nullopt;
    std::error_code error;
    const auto base = std::filesystem::weakly_canonical(root, error);
    if (error) return std::nullopt;
    // weakly_canonical follows symlinks: a link pointing out of the workspace lands outside it.
    const auto target = std::filesystem::weakly_canonical(base / asked, error);
    if (error) return std::nullopt;
    const auto base_text = base.string(), target_text = target.string();
    if (target_text != base_text && target_text.rfind(base_text + "/", 0) != 0) return std::nullopt;
    return target;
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
    std::unique_ptr<CoreService> owned_service;
    CoreService* service = nullptr;       // owned_service, or the desktop app's own
    std::vector<ServiceEvent> published;  // events the app collected from its own service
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
    std::map<const ws::Connection*, std::string> device_of;  // which paired device each client is
    std::unique_ptr<DeviceRegistry> registry;
    std::string accepted_device;  // set by accept_target for the connection being accepted
    struct Failures {
        int count = 0;
        std::chrono::steady_clock::time_point window{};   // when the counting minute started
        std::chrono::steady_clock::time_point blocked{};  // refused until then
    };
    std::map<std::string, Failures> failures;
    std::chrono::steady_clock::time_point next_device_check{};
    std::chrono::steady_clock::time_point next_ping{};
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();

    std::string health() const {
        return json{{"name", options.name}, {"version", 1}, {"workspace_name", service ? service->workspace().name() : ""},
                    {"clients", clients.size()}, {"devices", registry ? registry->devices().size() : 0},
                    {"tailnet_only", options.tailnet_only},
                    {"uptime_seconds", std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started).count()}}.dump();
    }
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
        const auto token = query_value(query_at == std::string::npos ? "" : target.substr(query_at + 1), "token");
        auto* mutable_self = static_cast<Impl*>(user);
        mutable_self->accepted_device.clear();
        if (!self->options.token.empty() && same_secret(token, self->options.token)) return true;
        // Pairings made or removed since the server started count at once.
        mutable_self->registry->load();
        if (const auto* device = mutable_self->registry->match(token)) {
            mutable_self->accepted_device = device->name;
            return true;
        }
        return false;
    }

    void accept_client() {
        const int fd = ::accept(listen_fd, nullptr, nullptr);
        if (fd < 0) return;  // EAGAIN or ECONNABORTED: the connection went away
        // Accepted sockets inherit O_NONBLOCK on BSD; the handshake waits with poll() either way.
        const auto address = ws::peer_address(fd);
        if (options.tailnet_only && !tailnet_or_loopback(address)) {
            log_line("WARN", "Refused ", address, ": not on the tailnet");
            ::close(fd);
            return;
        }
        // An address that keeps failing the handshake (a guessed token) waits out a minute unheard.
        const auto now = std::chrono::steady_clock::now();
        if (auto found = failures.find(address); found != failures.end() && now < found->second.blocked) {
            ::close(fd);
            return;
        }
        if (clients.size() >= options.max_clients) {
            static const char busy[] = "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            [[maybe_unused]] const auto sent = ::send(fd, busy, sizeof(busy) - 1, 0);
            log_line("WARN", "Refused ", address, ": ", clients.size(), " clients already connected");
            ::close(fd);
            return;
        }
        std::string target, error;
        bool served = false;
        if (!ws::server_handshake(fd, target, error, &Impl::accept_target, this, web_client_page(), &served, options.handshake_timeout_ms, health())) {
            if (served) {
                if (error != "served health") log_line("INFO", "Served the web client to ", address);
            } else {
                log_line("WARN", "Refused ", address, ": ", error);
                // Only a wrong token counts: browsers open speculative connections that close
                // before any handshake, and those must not block their own address.
                if (error.find("pairing token") == std::string::npos) {
                    ::close(fd);
                    return;
                }
                auto& record = failures[address];
                if (now - record.window > std::chrono::minutes(1)) record = {0, now, {}};
                if (++record.count >= options.max_failures_per_minute) {
                    record.blocked = now + std::chrono::minutes(1);
                    log_line("WARN", "Blocking ", address, " for a minute after ", record.count, " failed handshakes");
                }
                if (failures.size() > 4096) failures.clear();  // a flood of addresses cannot grow it without end
            }
            ::close(fd);
            return;
        }
        log_line("INFO", "Paired client connected from ", address, accepted_device.empty() ? "" : " · " + accepted_device);
        clients.push_back(std::make_unique<ws::Connection>(fd, false, std::string(), 250));
        device_of[clients.back().get()] = accepted_device;
        if (!accepted_device.empty()) {
            registry->touch(accepted_device);
        }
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
        if (method == "files.list" || method == "files.read") {
            const auto relative = params.value("path", "");
            const auto target = path_inside(service->workspace().root(), relative);
            if (!target) throw std::runtime_error("That path is outside the workspace");
            std::error_code error;
            if (method == "files.list") {
                if (!std::filesystem::is_directory(*target, error)) throw std::runtime_error("Not a folder: " + relative);
                std::vector<json> entries;
                for (const auto& entry : std::filesystem::directory_iterator(*target, error)) {
                    const auto name = entry.path().filename().string();
                    if (name == ".git") continue;
                    const bool dir = entry.is_directory(error);
                    entries.push_back({{"name", name}, {"dir", dir}, {"size", dir ? 0 : static_cast<std::int64_t>(entry.file_size(error))}});
                    if (entries.size() >= 2000) break;
                }
                std::sort(entries.begin(), entries.end(), [](const json& a, const json& b) {
                    if (a["dir"] != b["dir"]) return a["dir"].get<bool>();
                    return a["name"].get<std::string>() < b["name"].get<std::string>();
                });
                return entries;
            }
            if (!std::filesystem::is_regular_file(*target, error)) throw std::runtime_error("Not a file: " + relative);
            constexpr std::size_t limit = 256 * 1024;
            const auto size = std::filesystem::file_size(*target, error);
            std::ifstream input(*target, std::ios::binary);
            std::string text(std::min<std::size_t>(size, limit), '\0');
            input.read(text.data(), static_cast<std::streamsize>(text.size()));
            text.resize(static_cast<std::size_t>(input.gcount()));
            if (text.substr(0, 8192).find('\0') != std::string::npos) throw std::runtime_error("Binary file: " + relative);
            return {{"path", relative}, {"text", text}, {"size", static_cast<std::int64_t>(size)}, {"truncated", size > limit}};
        }
        if (method == "threads.archive") {
            const auto id = params.value("id", "");
            if (service->running(id)) throw std::runtime_error("Stop the chat's run before archiving it");
            if (!service->archive(id, params.value("archived", true))) throw std::runtime_error("No chat " + id);
            return {{"archived", params.value("archived", true)}};
        }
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
            log_line("ERROR", "Missions: ", error.what());
        }
        missions = std::make_unique<EnduranceController>(*mission_workspace, *checkpoints, *worktrees, options.knowledge_binary, EndurancePreferences{});
        missions->set_callbacks(
            [this] { missions_dirty = true; },
            [this](const std::string& title, const std::string& text, bool error, const std::string& key) {
                log_line("INFO", title, " · ", text);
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
                log_line("ERROR", "Missions: ", error.what());
            }
            const bool was = scheduler_lock->held();
            const bool owner = scheduler_lock->try_acquire();
            missions->set_scheduler(owner);
            if (owner != was) {
                log_line("INFO", (owner ? "Firing this workspace's scheduled missions" : "Another Stellar fires the scheduled missions"));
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
        // Liveness: ping everyone now and then; a client silent past the idle limit is gone.
        if (const auto now = std::chrono::steady_clock::now(); now >= next_ping) {
            next_ping = now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(options.ping_interval_seconds));
            for (auto& client : clients) {
                if (now - client->last_received() > std::chrono::duration<double>(options.idle_timeout_seconds)) {
                    log_line("WARN", "Closing a client silent for ", static_cast<int>(options.idle_timeout_seconds), "s");
                    client->close();
                } else {
                    client->ping();
                }
            }
        }
        // An unpaired device loses its connection within a few seconds.
        if (const auto now = std::chrono::steady_clock::now(); now >= next_device_check) {
            next_device_check = now + std::chrono::seconds(3);
            registry->load();
            for (auto& client : clients) {
                const auto& device = device_of[client.get()];
                if (device.empty()) continue;
                const bool paired = std::any_of(registry->devices().begin(), registry->devices().end(),
                                                [&](const auto& item) { return item.name == device; });
                if (!paired) {
                    log_line("WARN", "Unpaired ", device, ": closing its connection");
                    client->close();
                }
            }
        }
        std::erase_if(clients, [this](const auto& client) {
            if (client->open()) return false;
            device_of.erase(client.get());
            return true;
        });
        client_count = clients.size();
        if (missions) tick_missions();
        for (const auto& event : owned_service ? service->poll() : std::exchange(published, {})) {
            if (event.kind == ServiceEvent::Kind::ThreadChanged) {
                broadcast("thread.changed", {{"thread_id", event.thread_id}});
            } else if (event.kind == ServiceEvent::Kind::TurnEnded) {
                broadcast("turn.ended", {{"thread_id", event.thread_id}});
            } else {
                const auto& agent = event.event;
                auto params = event_to_json(agent);
                params["thread_id"] = event.thread_id;
                broadcast("turn.event", params);
            }
        }
    }
};

Server::Server() : impl_(std::make_unique<Impl>()) {}
Server::~Server() = default;

void Server::publish(const std::vector<ServiceEvent>& events) {
    impl_->published.insert(impl_->published.end(), events.begin(), events.end());
}

bool Server::start(const ServerOptions& options, std::string& error, CoreService* external) {
    impl_->options = options;
    if (impl_->options.name.empty()) impl_->options.name = host_name();
    if (!impl_->options.token.empty() && impl_->options.token.size() < 16) {
        error = "The pairing token is too short";
        return false;
    }
    impl_->registry = std::make_unique<DeviceRegistry>(options.devices);
    impl_->registry->load();
    std::error_code exists;
    if (!std::filesystem::is_directory(options.workspace, exists)) {
        error = "No workspace folder at " + options.workspace.string();
        return false;
    }
    impl_->listen_fd = ws::listen_tcp(options.bind, options.port, impl_->port, error);
    if (impl_->listen_fd < 0) return false;
    if (external) {
        impl_->service = external;
    } else {
        impl_->owned_service = std::make_unique<CoreService>(std::filesystem::absolute(options.workspace), options.knowledge_binary);
        impl_->service = impl_->owned_service.get();
    }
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
    std::string pair_name;
    std::string unpair_name;
    bool list_devices = false;
    bool status = false;
    std::string log_path;
    bool install_service = false;
    bool uninstall_service = false;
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
            else if (argument == "--pair") pair_name = value();
            else if (argument == "--unpair") unpair_name = value();
            else if (argument == "--devices") list_devices = true;
            else if (argument == "--status") status = true;
            else if (argument == "--log") log_path = value();
            else if (argument == "--install-service") install_service = true;
            else if (argument == "--uninstall-service") uninstall_service = true;
            else if (argument == "--help" || argument == "-h") {
                std::cout <<
                    "Usage: stellar-ide serve [--workspace PATH] [--tailscale | --bind ADDRESS] [--port N]\n"
                    "                         [--pairing-address HOST] [--name NAME] [--pair DEVICE]\n"
                    "       stellar-ide serve --devices | --unpair DEVICE | --status [--port N]\n"
                    "       stellar-ide serve --install-service [same options] | --uninstall-service\n\n"
                    "Runs Stellar's core for a workspace without a window. Paired clients (Settings, Remote\n"
                    "servers, Add server) start and follow chats on it.\n\n"
                    "  --tailscale         pair over Tailscale: accept only tailnet peers (and this machine)\n"
                    "  --bind ADDRESS      listen on ADDRESS (default 127.0.0.1)\n"
                    "  --pairing-address   the host name or IP clients should dial, if not the bound address\n"
                    "  --pair DEVICE       pair a new device and print its links (the first start pairs one)\n"
                    "  --devices           list the paired devices\n"
                    "  --status            ask the server running on this machine how it is (GET /health)\n"
                    "  --log FILE          also append the server's dated log lines to FILE\n"
                    "  --unpair DEVICE     unpair one device; the others stay paired\n"
                    "  --install-service   keep this server running after logout (launchd on macOS, systemd on Linux)\n";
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
    if (!log_path.empty()) {
        std::filesystem::create_directories(std::filesystem::absolute(log_path).parent_path());
        log_file.open(log_path, std::ios::app);
        if (!log_file) {
            std::cerr << "Cannot write the log to " << log_path << "\n";
            return 1;
        }
    }
    DeviceRegistry registry(options.devices);
    registry.load();
    if (list_devices) {
        if (registry.devices().empty()) std::cout << "No paired devices.\n";
        for (const auto& device : registry.devices()) {
            std::cout << device.name << (device.last_seen ? "  · last seen " + std::to_string((std::time(nullptr) - device.last_seen) / 60) + " min ago" : "  · never connected") << "\n";
        }
        return 0;
    }
    if (!unpair_name.empty()) {
        if (!registry.unpair(unpair_name)) {
            std::cerr << "No paired device named " << unpair_name << "\n";
            return 1;
        }
        std::cout << "Unpaired " << unpair_name << ". A running server closes its connection within seconds.\n";
        return 0;
    }
    if (!port_given) options.port = registry.port();
    if (status) {
        std::string error;
        const int fd = ws::connect_tcp("127.0.0.1", options.port, 2000, error);
        if (fd < 0) {
            std::cout << "No Stellar server answers on port " << options.port << " here.\n";
            return 1;
        }
        const std::string request = "GET /health HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
        [[maybe_unused]] const auto sent = ::send(fd, request.data(), request.size(), 0);
        std::string response;
        char chunk[4096];
        for (int i = 0; i < 100; ++i) {
            pollfd wait{fd, POLLIN, 0};
            if (::poll(&wait, 1, 100) <= 0) continue;
            const auto got = ::recv(fd, chunk, sizeof(chunk), 0);
            if (got <= 0) break;
            response.append(chunk, static_cast<std::size_t>(got));
        }
        ::close(fd);
        const auto body = response.find("\r\n\r\n");
        try {
            const auto value = json::parse(response.substr(body == std::string::npos ? 0 : body + 4));
            std::cout << value.value("name", "Stellar") << " is serving " << value.value("workspace_name", "") << " on port " << options.port
                      << (value.value("tailnet_only", false) ? " (tailnet only)" : "") << " · " << value.value("clients", 0) << " connected · "
                      << value.value("devices", 0) << " paired · up " << value.value("uptime_seconds", 0) / 60 << " min\n";
            return 0;
        } catch (const std::exception&) {
            std::cout << "Something answers on port " << options.port << ", but not a Stellar server.\n";
            return 1;
        }
    }
    // The first start pairs a device, so there is always a link to print.
    std::optional<PairedDevice> fresh;
    if (!pair_name.empty() || registry.devices().empty()) fresh = registry.pair(pair_name.empty() ? "First device" : pair_name);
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
#ifdef __APPLE__
    constexpr bool macos = true;
#else
    constexpr bool macos = false;
#endif
    const auto workspace_path = std::filesystem::absolute(options.workspace);
    if (install_service || uninstall_service) {
        // The service starts with the options parsed here, values included.
        const auto command = service_command(current_executable(), workspace_path, options, tailscale, pairing_address);
        const auto service = service_definition(command, workspace_path, macos);
        const auto uid = std::to_string(::getuid());
        if (uninstall_service) {
            const auto stop = macos ? "launchctl bootout gui/" + uid + "/" + service.label + " 2>/dev/null"
                                    : "systemctl --user disable --now " + service.label + ".service 2>/dev/null";
            [[maybe_unused]] const int stopped = std::system(stop.c_str());
            std::error_code removed;
            std::filesystem::remove(service.file, removed);
            std::cout << "Removed the login service " << service.label << ".\n";
            return 0;
        }
        write_file(service.file, service.content);
        std::filesystem::create_directories(stellar_config_folder() / "logs");
        const auto start = macos ? "launchctl bootout gui/" + uid + "/" + service.label + " 2>/dev/null; launchctl bootstrap gui/" + uid + " '" + service.file.string() + "'"
                                 : "systemctl --user daemon-reload && systemctl --user enable --now " + service.label + ".service";
        if (std::system(start.c_str()) != 0) {
            std::cerr << "Wrote " << service.file.string() << " but could not start it; start it by hand.\n";
            return 1;
        }
        RemoteServer share{options.name.empty() ? host_name() : options.name,
                           pairing_address.empty() ? (options.bind == "0.0.0.0" ? host_name() : options.bind) : pairing_address,
                           options.port, fresh ? fresh->token : ""};
        std::cout << "Stellar now serves " << workspace_path.string() << " as the login service " << service.label
                  << ": it starts at login and restarts if it stops.\nLog: " << (stellar_config_folder() / "logs" / (service.label + ".log")).string() << "\n";
        if (fresh) std::cout << "\nPair " << fresh->name << " with:\n  " << pairing_link(share) << "\nor in a browser:\n  " << web_link(share) << "\n";
        std::cout << "Remove it with: stellar-ide serve --workspace '" << workspace_path.string() << "' --uninstall-service\n";
        return 0;
    }
    Server server;
    std::string error;
    if (!server.start(options, error)) {
        std::cerr << error << "\n";
        return 1;
    }
    RemoteServer share{server.options().name, pairing_address.empty() ? options.bind : pairing_address, server.port(), fresh ? fresh->token : ""};
    if (share.host == "0.0.0.0" || share.host == "::") share.host = host_name();
    std::cout << "Stellar is serving " << std::filesystem::absolute(options.workspace).string() << "\n"
              << "Listening on " << (options.tailnet_only ? "port " + std::to_string(server.port()) + ", tailnet and this machine only"
                                                     : options.bind + ":" + std::to_string(server.port())) << "\n\n"
              << (fresh ? "Pair " + fresh->name + " with this link (Settings, Remote servers, Add server):\n  " + pairing_link(share) +
                              "\nor open it in a browser on the device:\n  " + web_link(share) + "\n\n"
                        : std::to_string(registry.devices().size()) + " paired device(s). Pair another with --pair NAME.\n\n")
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
        bool first = true;  // frames that came with the handshake's answer are read at once
        while (!stopping.load()) {
            pollfd wait{connection->fd(), POLLIN, 0};
            if (!std::exchange(first, false) && ::poll(&wait, 1, 200) <= 0) {
                // The server pings every 20 s: a minute without a byte means it is gone.
                if (std::chrono::steady_clock::now() - connection->last_received() > std::chrono::seconds(60)) {
                    connection->close();
                    Message closed;
                    closed.method = "connection.closed";
                    {
                        std::lock_guard lock(mutex);
                        inbox.push_back(closed);
                    }
                    arrived.notify_all();
                    wake();
                    break;
                }
                continue;
            }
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
    std::string leftover;
    if (!ws::client_handshake(fd, server.host, "/rpc?token=" + percent_encode(server.token), error, &leftover)) {
        ::close(fd);
        return false;
    }
    impl_->connection = std::make_unique<ws::Connection>(fd, true, std::move(leftover));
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
