#include "remote_internal.hpp"

namespace stellar {

using namespace remote_detail;
using json = nlohmann::json;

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
        const auto command = service_command(launch_path(default_update_options(), current_executable()), workspace_path, options, tailscale, pairing_address);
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
    // The program as it is on disk when this starts: a newer one put in its place is taken up below.
    std::error_code stat_error;
    const auto self = current_executable();
    const auto self_time = std::filesystem::last_write_time(self, stat_error);
#ifdef __linux__
    const bool self_known = !stat_error;
#else
    const bool self_known = false;   // (starting again in place is written for Linux alone so far)
#endif
    auto server_owner = std::make_unique<Server>();
    Server& server = *server_owner;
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
    // A server that outlives the build it was started from runs yesterday's rules: what the app asks of it in a new
    // way is never read. So it renews itself. Every few seconds it looks at its own program on disk; when that is
    // newer, has been whole for a while (a build writes it in pieces) and nothing is under way here, it starts again
    // as the new one, with the same command line and in the same process. Nobody restarts anything.
    bool renew = false;
    auto next_look = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!stop.load()) {
        server.serve_once(250);
        if (!self_known || std::chrono::steady_clock::now() < next_look) continue;
        next_look = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        std::error_code failed;
        const auto now_time = std::filesystem::last_write_time(self, failed);
        if (failed || now_time == self_time) continue;
        if (std::filesystem::file_time_type::clock::now() - now_time < std::chrono::seconds(20)) continue;
        if (!server.idle()) continue;
        renew = true;
        break;
    }
    interrupt_flag = nullptr;
#ifdef __linux__
    if (renew) {
        // Its own command line, as the kernel keeps it.
        std::vector<std::string> words;
        {
            std::ifstream in("/proc/self/cmdline", std::ios::binary);
            std::string all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()), word;
            for (const char c : all) { if (c == '\0') { words.push_back(word); word.clear(); } else word += c; }
            if (!word.empty()) words.push_back(word);
        }
        if (!words.empty()) {
            std::cout << "A newer Stellar is in place: starting again as it.\n" << std::flush;
            server_owner.reset();   // (its port, its clients and its locks are let go before the new one asks for them)
            std::vector<char*> args;
            for (auto& word : words) args.push_back(word.data());
            args.push_back(nullptr);
            ::execv(self.c_str(), args.data());
            std::cerr << "Could not start the newer Stellar: " << std::strerror(errno) << "\n";
            return 1;   // (a login service starts it again)
        }
    }
#else
    (void)renew;
#endif
    std::cout << "Stopped.\n";
    return 0;
}

} // namespace stellar
