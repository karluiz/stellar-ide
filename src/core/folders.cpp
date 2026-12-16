#include "folders.hpp"

#include "catalog.hpp"
#include "workspace.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace stellar {
namespace {

namespace fs = std::filesystem;

fs::path new_wiki(const fs::path& root) { return root / ".stellar" / "wiki"; }
fs::path new_agents(const fs::path& root) { return root / ".stellar" / "agents"; }
fs::path new_skills(const fs::path& root) { return root / ".stellar" / "skills"; }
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
    return fs::is_directory(root / "wiki", error) &&
        (fs::exists(root / ".agents" / "agents" / "wiki-curator.md", error) || fs::exists(new_agents(root) / "wiki-curator.md", error));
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

// Every Stellar writes these agents in a project it opens: the folder that has one is its own.
bool old_agents(const fs::path& root) {
    std::error_code error;
    const auto folder = root / ".agents" / "agents";
    return !fs::exists(new_agents(root), error) && (fs::exists(folder / "orchestrator.md", error) || fs::exists(folder / "wiki-curator.md", error));
}

bool agents_tracked(const fs::path& root) { return tracked_by_git(root, ".agents/agents .agents/skills"); }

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

// The agents, and the skills Stellar gave them: one attached to an agent, a lone SKILL.md that no
// other tool has in its lock file. Every other skill in .agents/skills belongs to someone else.
void move_agents(const fs::path& root) {
    std::error_code error;
    const auto lock_file = root / ".agents" / ".skill-lock.json";
    const auto lock = fs::exists(lock_file, error) ? read_file(lock_file) : std::string();
    move_into(root / ".agents" / "agents", new_agents(root));
    for (const auto& entry : fs::directory_iterator(new_agents(root), error)) {
        if (!entry.is_regular_file(error) || entry.path().extension() != ".md") continue;
        auto text = read_file(entry.path());
        bool changed = false;
        for (const auto& name : attached_skills(text)) {
            const auto from = root / ".agents" / "skills" / name, to = new_skills(root) / name;
            if (fs::exists(from / "SKILL.md", error) && !fs::exists(to, error)) {
                const auto files = std::distance(fs::directory_iterator(from, error), fs::directory_iterator());
                if (files != 1 || lock.find("\"" + name + "\"") != std::string::npos) continue;
                move_into(from, to);
            }
            if (!fs::exists(to / "SKILL.md", error)) continue;
            const auto before = "`.agents/skills/" + name + "/SKILL.md`";
            for (size_t at = text.find(before); at != std::string::npos; at = text.find(before, at + 1)) {
                text.replace(at, before.size(), "`.stellar/skills/" + name + "/SKILL.md`");
                changed = true;
            }
        }
        if (changed) write_file(entry.path(), text);
    }
    // Only empty folders go.
    fs::remove(root / ".agents" / "skills", error);
    fs::remove(root / ".agents", error);
}

} // namespace

fs::path agents_folder(const fs::path& root) { return old_agents(root) ? root / ".agents" / "agents" : new_agents(root); }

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
    if (old_agents(root) && agents_tracked(root)) folders.push_back(".agents");
    if (old_wiki(root) && tracked_by_git(root, "wiki")) folders.push_back("wiki");
    if (old_missions(root) && tracked_by_git(root, "endurance")) folders.push_back("endurance");
    return folders;
}

std::vector<std::string> gather_stellar_folders(const fs::path& root, bool tracked) {
    std::vector<std::string> moved;
    if (old_agents(root) && (tracked || !agents_tracked(root))) {
        move_agents(root);
        moved.push_back(".agents");
    }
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
    const std::string shared =
        "*\n"
        "!.gitignore\n"
        "!/wiki/\n"
        "!/wiki/**\n"
        "/wiki/graph-proposals.jsonl\n"
        "!/endurance/\n"
        "!/endurance/missions/\n"
        "!/endurance/missions/**\n";
    const std::string opening = "# Written by Stellar. Chats, checkpoints and settings belong to this computer;\n";
    // The one written before agents and skills lived here, untouched since, learns about them.
    const auto earlier = opening + "# the missions and the accepted knowledge can be shared with the project.\n" + shared;
    std::error_code error;
    if (fs::exists(path, error) && read_file(path) != earlier) return;
    write_file(path, opening + "# the agents, their skills, the missions and the accepted knowledge can be shared with the project.\n" + shared +
        "!/agents/\n"
        "!/agents/**\n"
        "!/skills/\n"
        "!/skills/**\n");
}

} // namespace stellar
