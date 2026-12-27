#include "tailscale.hpp"

#include <nlohmann/json.hpp>

#include <arpa/inet.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <sstream>
#include <vector>

namespace stellar {
namespace {

// The tailscale command: on PATH, or the CLI inside the macOS app bundle.
std::string tailscale_command() {
    if (const char* path = std::getenv("PATH")) {
        std::stringstream entries(path);
        for (std::string entry; std::getline(entries, entry, ':');) {
            std::error_code error;
            const auto candidate = std::filesystem::path(entry) / "tailscale";
            if (!entry.empty() && std::filesystem::is_regular_file(candidate, error)) return candidate.string();
        }
    }
    for (const char* bundled : {"/Applications/Tailscale.app/Contents/MacOS/Tailscale", "/usr/local/bin/tailscale", "/opt/homebrew/bin/tailscale"}) {
        std::error_code error;
        if (std::filesystem::is_regular_file(bundled, error)) return bundled;
    }
    return {};
}

std::string run(const std::string& command) {
    std::string output;
    if (FILE* pipe = ::popen(command.c_str(), "r")) {
        char chunk[4096];
        while (const auto got = std::fread(chunk, 1, sizeof(chunk), pipe)) output.append(chunk, got);
        ::pclose(pipe);
    }
    return output;
}

// An IPv4 address in 100.64.0.0/10 on any interface.
std::string interface_address() {
    ifaddrs* list = nullptr;
    if (::getifaddrs(&list) != 0) return {};
    std::string found;
    for (auto* item = list; item && found.empty(); item = item->ifa_next) {
        if (!item->ifa_addr || item->ifa_addr->sa_family != AF_INET) continue;
        const auto address = ntohl(reinterpret_cast<sockaddr_in*>(item->ifa_addr)->sin_addr.s_addr);
        if ((address & 0xFFC00000u) != 0x64400000u) continue;
        char text[INET_ADDRSTRLEN] = {};
        ::inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(item->ifa_addr)->sin_addr, text, sizeof(text));
        found = text;
    }
    ::freeifaddrs(list);
    return found;
}

} // namespace

TailscaleStatus tailscale_status_from(const std::string& output) {
    TailscaleStatus status;
    status.installed = true;
    {
        try {
            const auto data = nlohmann::json::parse(output);
            const auto state = data.value("BackendState", "");
            status.running = state == "Running";
            if (data.contains("Self") && data["Self"].is_object()) {
                const auto& self = data["Self"];
                status.host_name = self.value("HostName", "");
                status.dns_name = self.value("DNSName", "");
                while (!status.dns_name.empty() && status.dns_name.back() == '.') status.dns_name.pop_back();
                if (self.contains("TailscaleIPs") && self["TailscaleIPs"].is_array()) {
                    for (const auto& ip : self["TailscaleIPs"]) {
                        if (ip.is_string() && ip.get<std::string>().find('.') != std::string::npos) {
                            status.ipv4 = ip.get<std::string>();
                            break;
                        }
                    }
                }
            }
            if (data.contains("CurrentTailnet") && data["CurrentTailnet"].is_object()) status.tailnet = data["CurrentTailnet"].value("Name", "");
            // Whose devices are in the network: this account's, or someone else's (a tagged device has no person).
            const auto user_of = [](const nlohmann::json& node) {
                return node.contains("UserID") && node["UserID"].is_number_integer() ? node["UserID"].get<long long>() : 0LL;
            };
            const auto self_user = data.contains("Self") && data["Self"].is_object() ? user_of(data["Self"]) : 0LL;
            if (self_user && data.contains("User") && data["User"].is_object()) {
                const auto found = data["User"].find(std::to_string(self_user));
                if (found != data["User"].end() && found->is_object()) status.login = found->value("LoginName", "");
            }
            if (data.contains("Peer") && data["Peer"].is_object()) {
                for (const auto& peer : data["Peer"]) {
                    if (!peer.is_object()) continue;
                    if (self_user && user_of(peer) == self_user) ++status.own_devices;
                    else ++status.other_devices;
                }
            }
            if (!status.running) {
                status.message = state == "NeedsLogin" ? "Tailscale is installed but signed out · sign in to join your tailnet"
                    : state == "Stopped" ? "Tailscale is stopped · turn it on to share over your tailnet"
                    : "Tailscale is not connected" + (state.empty() ? std::string() : " (" + state + ")");
            }
        } catch (const std::exception&) {
            status.message = "Tailscale did not answer · is its service running?";
        }
    }
    return status;
}

TailscaleStatus tailscale_status() {
    TailscaleStatus status;
    const auto command = tailscale_command();
    if (!command.empty()) status = tailscale_status_from(run("'" + command + "' status --json 2>/dev/null"));
    if (status.ipv4.empty() || !status.running) {
        if (const auto address = interface_address(); !address.empty()) {
            status.running = true;
            status.ipv4 = address;
            status.message.clear();
        }
    }
    if (!status.installed && !status.running) status.message = "Tailscale is not installed · get it at tailscale.com to share over your tailnet";
    return status;
}

std::string tailscale_network_line(const TailscaleStatus& status) {
    if (!status.running || status.tailnet.empty()) return {};
    auto line = "This computer is in the Tailscale network " + status.tailnet;
    if (!status.login.empty() && status.login != status.tailnet) line += ", signed in as " + status.login;
    line += status.own_devices == 0 ? ". None of your other devices is in it."
        : status.own_devices == 1 ? ". One of your other devices is in it."
        : ". " + std::to_string(status.own_devices) + " of your other devices are in it.";
    return line;
}

std::string tailscale_network_warning(const TailscaleStatus& status) {
    if (!status.running || status.other_devices == 0) return {};
    return (status.other_devices == 1 ? std::string("One device in this network belongs to someone else, and it")
                                      : std::to_string(status.other_devices) + " devices in this network belong to other people, and they") +
        " can reach this computer's address; without a pairing link nothing answers. For a network of your own, in a terminal: "
        "sudo tailscale login, then tailscale switch --list.";
}

std::string tailscale_address(const TailscaleStatus& status) {
    return status.dns_name.empty() ? status.ipv4 : status.dns_name;
}

} // namespace stellar
