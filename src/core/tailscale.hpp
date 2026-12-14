#pragma once

#include <string>

namespace stellar {

// This machine on its tailnet, as the Tailscale client reports it.
struct TailscaleStatus {
    bool installed = false;  // a tailscale command was found
    bool running = false;    // connected to a tailnet
    std::string ipv4;        // e.g. 100.101.102.103
    std::string dns_name;    // the MagicDNS name, e.g. laptop.tail1234.ts.net
    std::string host_name;
    std::string message;     // why it is not usable, in words for the interface
};

// Asks `tailscale status --json` (on PATH, or inside Tailscale.app on macOS). When the command is
// missing but a network interface holds a Tailscale address, that address is used.
TailscaleStatus tailscale_status();

// The address a client should use: the MagicDNS name when there is one, else the IP.
std::string tailscale_address(const TailscaleStatus& status);

} // namespace stellar
