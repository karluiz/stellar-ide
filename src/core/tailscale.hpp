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
    std::string tailnet;     // the network's name: its owner's login for a personal one, else its domain
    std::string login;       // the account this machine is signed in with
    int own_devices = 0;     // other devices of that account in the network
    int other_devices = 0;   // devices of other people, and tagged ones
    std::string message;     // why it is not usable, in words for the interface
};

// Asks `tailscale status --json` (on PATH, or inside Tailscale.app on macOS). When the command is
// missing but a network interface holds a Tailscale address, that address is used.
TailscaleStatus tailscale_status();

// The same, read from the text `tailscale status --json` printed (no command is run).
TailscaleStatus tailscale_status_from(const std::string& json);

// Which network this machine is in and as whom, in one sentence; empty when it is in none.
std::string tailscale_network_line(const TailscaleStatus& status);

// What to know before sharing in a network that holds other people's devices; empty when it holds none.
std::string tailscale_network_warning(const TailscaleStatus& status);

// The address a client should use: the MagicDNS name when there is one, else the IP.
std::string tailscale_address(const TailscaleStatus& status);

} // namespace stellar
