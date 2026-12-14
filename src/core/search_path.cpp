#include "search_path.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

namespace stellar {

void extend_search_path() {
    const char* current = std::getenv("PATH");
    std::string path = current ? current : "";
    std::vector<std::string> listed;
    std::stringstream entries(path);
    for (std::string entry; std::getline(entries, entry, ':');) listed.push_back(entry);
    std::vector<std::string> candidates = {"/opt/homebrew/bin", "/usr/local/bin", "/usr/bin", "/bin"};
    if (const char* home = std::getenv("HOME"); home && *home) {
        const std::string root = home;
        for (const char* suffix : {"/.local/bin", "/.claude/local", "/.kimi-code/bin", "/.npm-global/bin", "/.bun/bin", "/.cargo/bin"}) {
            candidates.push_back(root + suffix);
        }
    }
    bool changed = false;
    for (const auto& candidate : candidates) {
        std::error_code error;
        if (!std::filesystem::is_directory(candidate, error)) continue;
        if (std::find(listed.begin(), listed.end(), candidate) != listed.end()) continue;
        path += (path.empty() ? "" : ":") + candidate;
        listed.push_back(candidate);
        changed = true;
    }
    if (changed) setenv("PATH", path.c_str(), 1);
}

} // namespace stellar
