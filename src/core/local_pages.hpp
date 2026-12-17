#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

// The pages the browser beside the chat shows: what an address is, which ones an answer speaks of, what
// listens on this computer and whether it still answers, and the command that brings a server back.

// The addresses of this computer an answer names, one per port, as "http://localhost:8000/".
std::vector<std::string> local_addresses(const std::string& text);
// The port of an address of this computer; 0 for any other.
int local_port(const std::string& address);
// What was typed as an address: "8000", "localhost:3000/cart", "nodejs.org", "docs/plan.html" (a page
// of `root`). "" when it is none, or a file outside `root`.
std::string browse_address(const std::string& typed, const std::filesystem::path& root);
// An address as it is read: "localhost:8000/cart", "nodejs.org/docs", "docs/plan.html".
std::string address_words(const std::string& address, const std::filesystem::path& root);

struct Listener {
    int port = 0, pid = 0;
    std::filesystem::path folder;   // where it was started
    std::string command;            // "python3 -m http.server 8000"
};
// The person's own programs that listen on this computer.
std::vector<Listener> local_listeners();
bool port_answers(int port);
struct PortLook { bool page = false; std::string title; };
// Asks it for its first page: whether it speaks HTTP, and the page's title.
PortLook look_at_port(int port);

// The part of a shell line that keeps `port` up, without what only put it in the background, and the
// folder it ran in ("cd web && nohup npx serve -l 8000 > /tmp/log 2>&1 &" gives "npx serve -l 8000"
// in web). Its command is "" when the line starts no server there.
struct ServeCommand { std::string command; std::filesystem::path folder; };
ServeCommand serve_command(const std::string& line, int port, const std::filesystem::path& folder);

// What a page said went wrong, in words: "cuenco.png was not found", "cart.js:42 · total is not defined".
std::string page_problem(const std::string& kind, const std::string& what, const std::string& where);

} // namespace stellar
