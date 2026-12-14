#include "remote_internal.hpp"

namespace stellar {

using namespace remote_detail;
using json = nlohmann::json;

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

} // namespace stellar
