#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

// What a sealed automaton can reach. Its container is put on a Docker network that has no way out, and
// beside it runs a small proxy, made from the same image, that passes on only the hosts the person allows
// (the model's API, the forge, the package registries). The harness and the tools inside are told to use
// it. Nothing else of the internet is there: a turn cannot send the workspace somewhere, nor fetch a
// package from a host that was not named.
struct Egress {
    std::string network;   // the Docker network a sealed turn joins; empty: no filter, as before
    std::string proxy;     // "http://stellar-egress:8877"; empty with a network: the filter is not up, and nothing is reached
    std::string note;      // why it is not up, in a sentence
};

// The hosts usually needed: the harness's own, GitHub, and the registries of npm, PyPI, crates and Go.
// A name is that host; ".name" is every host under it.
std::vector<std::string> egress_usual(const std::string& harness);
// Whether `host` is allowed by `allowed`.
bool egress_allows(const std::vector<std::string>& allowed, const std::string& host);
// The network and the proxy are made, or found as they were left when the list has not changed. `folder`:
// where the proxy's files are written (the workspace's .stellar/automata). Docker is asked each time.
Egress egress_ensure(const std::string& image, const std::vector<std::string>& allowed, const std::filesystem::path& folder);
// What egress_ensure last found, as it was written in `folder`; empty when there is none.
Egress egress_read(const std::filesystem::path& folder);
void egress_write(const std::filesystem::path& folder, const Egress& egress);
// The proxy is stopped and the network removed, when nothing uses it.
void egress_stop();

}  // namespace stellar
