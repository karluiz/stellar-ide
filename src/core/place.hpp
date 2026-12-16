#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace stellar {

// Where the person was in a workspace when they left it: what was on screen, and how far down.
// Kept in .stellar/place.json, so it is there after a restart too.
struct WorkspacePlace {
    // The pages, as indices of the app's views; -1: unknown.
    int center = -1, more = -1, agents = -1, endurance = -1, knowledge = -1, review = -1;
    std::string thread;             // the chat, and how far it was scrolled (-1: at its end)
    float thread_offset = -1.0f;
    std::string file;               // the open file, from the workspace's root
    bool preview = false;           // shown as a page
    float page_offset = 0.0f;
    int line = 0, column = 0, top_line = 0;
    std::vector<std::string> folders;   // open in the file tree, from the root
    std::string agent, note;        // their files, from the root
    std::string checkpoint, review_file;
    int review_change = 0, review_part = 0;
    bool operator==(const WorkspacePlace&) const = default;
};

// None when there is no file, or it cannot be read.
std::optional<WorkspacePlace> load_place(const std::filesystem::path& root);
void save_place(const std::filesystem::path& root, const WorkspacePlace& place);

} // namespace stellar
