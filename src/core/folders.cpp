#include "folders.hpp"

#include "workspace.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>

namespace stellar {
namespace {

namespace fs = std::filesystem;

fs::path new_wiki(const fs::path& root) { return root / ".stellar" / "wiki"; }
fs::path new_missions(const fs::path& root) { return root / ".stellar" / "endurance" / "missions"; }

std::string opening(const fs::path& path, size_t bytes) {
    std::ifstream input(path, std::ios::binary);
    std::string text(bytes, '\0');
    input.read(text.data(), static_cast<std::streamsize>(bytes));
    text.resize(static_cast<size_t>(std::max<std::streamsize>(0, input.gcount())));
    return text;
}

// Made by Stellar: it holds accepted records, or opens with the home note Stellar writes.
bool stellar_wiki(const fs::path& folder) {
    std::error_code error;
    if (!fs::is_directory(folder, error)) return false;
    return fs::exists(folder / "graph.jsonl", error) || fs::exists(folder / "graph-proposals.jsonl", error) ||
        opening(folder / "Home.md", 200).rfind("# Workspace knowledge", 0) == 0;
}

// A project with a wiki/ of its own, whose notes Stellar has been reading beside its agents.
bool adopted_wiki(const fs::path& root) {
    std::error_code error;
    return fs::is_directory(root / "wiki", error) && fs::exists(root / ".agents" / "agents" / "wiki-curator.md", error);
}

std::vector<fs::path> mission_files(const fs::path& folder) {
    std::vector<fs::path> files;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(folder, error)) {
        const auto extension = entry.path().extension();
        if (!entry.is_regular_file(error) || (extension != ".yaml" && extension != ".yml")) continue;
        const auto text = opening(entry.path(), 65536);
        if (text.find("steps:") != std::string::npos && text.find("version:") != std::string::npos) files.push_back(entry.path());
    }
    return files;
}

bool tracked_by_git(const fs::path& root, const std::string& folder) {
    std::string quoted = "'";
    for (const char c : root.string()) quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
    const auto command = "git -C " + quoted + "' ls-files -- " + folder + " 2>/dev/null";
    FILE* pipe = popen(command.c_str(), "r");
    if (!pipe) return true;   // unknown: leave it to the person
    std::array<char, 64> buffer{};
    const bool any = std::fread(buffer.data(), 1, buffer.size(), pipe) > 0;
    while (std::fread(buffer.data(), 1, buffer.size(), pipe) > 0) {}
    pclose(pipe);
    return any;
}

bool old_wiki(const fs::path& root) {
    std::error_code error;
    return !fs::exists(new_wiki(root), error) && stellar_wiki(root / "wiki");
}

bool old_missions(const fs::path& root) { return !mission_files(root / "endurance").empty(); }

// Into a folder that may be there already; a file of the same name keeps its place and the other stays.
void move_into(const fs::path& from, const fs::path& to) {
    std::error_code error;
    fs::create_directories(to.parent_path());
    if (fs::exists(to, error)) return;
    fs::rename(from, to, error);
    if (!error) return;
    // Another disk: copied whole before the first goes.
    fs::copy(from, to, fs::copy_options::recursive);
    fs::remove_all(from, error);
}

} // namespace

fs::path wiki_folder(const fs::path& root) {
    std::error_code error;
    if (fs::exists(new_wiki(root), error)) return new_wiki(root);
    return stellar_wiki(root / "wiki") || adopted_wiki(root) ? root / "wiki" : new_wiki(root);
}

fs::path missions_folder(const fs::path& root) {
    std::error_code error;
    if (fs::exists(new_missions(root), error)) return new_missions(root);
    return old_missions(root) ? root / "endurance" : new_missions(root);
}

std::vector<std::string> tracked_stellar_folders(const fs::path& root) {
    std::vector<std::string> folders;
    if (old_wiki(root) && tracked_by_git(root, "wiki")) folders.push_back("wiki");
    if (old_missions(root) && tracked_by_git(root, "endurance")) folders.push_back("endurance");
    return folders;
}

std::vector<std::string> gather_stellar_folders(const fs::path& root, bool tracked) {
    std::vector<std::string> moved;
    if (old_wiki(root) && (tracked || !tracked_by_git(root, "wiki"))) {
        move_into(root / "wiki", new_wiki(root));
        moved.push_back("wiki");
    }
    if (old_missions(root) && (tracked || !tracked_by_git(root, "endurance"))) {
        for (const auto& file : mission_files(root / "endurance")) move_into(file, new_missions(root) / file.filename());
        // Only an empty folder goes: whatever else was in it is the project's.
        std::error_code error;
        fs::remove(root / "endurance", error);
        moved.push_back("endurance");
    }
    return moved;
}

void write_stellar_gitignore(const fs::path& root) {
    const auto path = root / ".stellar" / ".gitignore";
    std::error_code error;
    if (fs::exists(path, error)) return;
    write_file(path,
        "# Written by Stellar. Chats, checkpoints and settings belong to this computer;\n"
        "# the missions and the accepted knowledge can be shared with the project.\n"
        "*\n"
        "!.gitignore\n"
        "!/wiki/\n"
        "!/wiki/**\n"
        "/wiki/graph-proposals.jsonl\n"
        "!/endurance/\n"
        "!/endurance/missions/\n"
        "!/endurance/missions/**\n");
}

} // namespace stellar
