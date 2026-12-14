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

TailscaleStatus tailscale_status() {
    TailscaleStatus status;
    const auto command = tailscale_command();
    status.installed = !command.empty();
    if (status.installed) {
        const auto output = run("'" + command + "' status --json 2>/dev/null");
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
            if (!status.running) {
                status.message = state == "NeedsLogin" ? "Tailscale is installed but signed out · sign in to join your tailnet"
                    : state == "Stopped" ? "Tailscale is stopped · turn it on to share over your tailnet"
                    : "Tailscale is not connected" + (state.empty() ? std::string() : " (" + state + ")");
            }
        } catch (const std::exception&) {
            status.message = "Tailscale did not answer · is its service running?";
        }
    }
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

std::string tailscale_address(const TailscaleStatus& status) {
    return status.dns_name.empty() ? status.ipv4 : status.dns_name;
}

} // namespace stellar
