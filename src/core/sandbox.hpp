#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

// Where an automaton's turn runs, and what it can reach from there.
//   Open:   as the person, on their machine (as every other run of Stellar's).
//   Fenced: in a bubblewrap sandbox on this machine. Everything is read-only but its worktree and the
//           harness's own folder; the person's keys, tokens and browsers are not there at all.
//   Sealed: in a Docker container made from the workspace's image. It sees the workspace (read-only),
//           its worktree and the harness's own folder, and nothing else of the machine.
enum class Sandbox { Open, Fenced, Sealed };

std::string sandbox_key(Sandbox level);                      // "open", "fenced", "sealed"
Sandbox sandbox_from_key(const std::string& key, Sandbox otherwise);

struct SandboxAsk {
    Sandbox level = Sandbox::Fenced;
    std::filesystem::path root;        // the workspace
    std::filesystem::path directory;   // where the turn runs: the workspace or a worktree of it
    std::filesystem::path writable;    // the worktree it may change; empty: it may change nothing
    std::vector<std::filesystem::path> also_writable;   // what else the person lets it write (a build cache); "~/" is their home
    std::string image;                 // Sealed: the Docker image, which must have the harness in it
    std::filesystem::path home;        // empty: $HOME
    std::string harness = "claude";    // whose folder it signs in from and keeps its sessions in
    std::string network;               // Sealed: the Docker network it joins (one with no way out); empty: Docker's own
    std::string proxy;                 // Sealed: what its harness and tools reach the outside through; empty with a network: nothing
};

struct SandboxPlan {
    Sandbox level = Sandbox::Open;     // what it really gets
    std::vector<std::string> wrap;     // what goes before the command; empty for Open
    std::string note;                  // why it is less than was asked, in a sentence; empty when it is what was asked
};

// What to run a command inside. Never more open than asked without saying so in `note`.
SandboxPlan sandbox_plan(const SandboxAsk& ask);
// Whether this machine can fence (bubblewrap) and seal (Docker).
bool sandbox_can_fence();
bool sandbox_can_seal();
// `wrap` as one shell word list, each part quoted, with a trailing space; empty for an empty wrap.
std::string sandbox_shell(const std::vector<std::string>& wrap);

}  // namespace stellar
