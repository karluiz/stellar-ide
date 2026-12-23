#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <sys/types.h>

// Google's Antigravity CLI (agy), where it is not like the other harnesses driven over ACP (claude.cpp).
namespace stellar {

using AntigravityModels = std::vector<std::pair<std::string, std::string>>;   // what a model is called there, and its name

// The models in what `agy models` prints ("ID<tab>Name" a line). It lists one for each effort
// ("gemini-4-neon-high", "Gemini Neon (High)"): those are one model here, and the effort is chosen apart.
AntigravityModels antigravity_model_list(const std::string& said);
// The models the account had when they were last asked for; none before that.
AntigravityModels antigravity_models();
// Asks agy for them (some seconds: not on the interface's thread) and keeps them. True when they changed.
bool list_antigravity_models();
// The effort to ask of a model that offers these: the one wanted, else the nearest below it, else the
// lowest. Empty for a model that offers none.
std::string antigravity_effort(const std::string& wanted, const std::vector<std::string>& offered);

// An agy left open at the end of a run, for the next one. Opening it takes near two seconds, most of them
// signing in with Google; one that is open begins or takes up a session at once.
struct OpenAntigravity {
    pid_t pid = -1;
    int input = -1, output = -1;       // this side of its pipes
    std::string unread;                // read from it, not yet taken apart
    std::filesystem::path folder;      // the workspace it was started in
    std::string settings;              // the person's settings when it started, which are the ones it goes by
    std::vector<std::string> sessions; // the ones it has served
    int requests = 0;                  // the ids used so far
    bool model = false, effort = false; // a run chose one: "the default" is no longer what it has
};
// One is kept, for some minutes (it holds near 250 MB): another takes its place, and that one leaves.
void keep_antigravity_open(OpenAntigravity agent);
// The one kept, when it fits a run in this folder, under these settings, that chooses a model or an effort
// or leaves them to Antigravity. One that does not fit leaves.
std::optional<OpenAntigravity> take_open_antigravity(const std::filesystem::path& folder, const std::string& settings, bool model, bool effort);
// The text of the person's settings.json; empty without one.
std::string antigravity_settings();

// What a person's Antigravity settings (the text of its settings.json) let it change without asking, in
// their own words ("toolPermission: always-proceed", "write_file(*)"); empty when it asks first. A
// read-only run holds by the answer to what it asks, so it cannot hold over these.
std::string antigravity_unasked(const std::string& settings);
// Whether a shell command only looks (ls, rg, git log…): every program of it is a known one, none with an
// option that writes or runs something, and nothing in it is left for the shell to work out. What is not
// understood is not one.
bool command_only_reads(const std::string& command);

} // namespace stellar
