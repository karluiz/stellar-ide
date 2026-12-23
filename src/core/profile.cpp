#include "profile.hpp"
#include "claude.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace stellar {
namespace {

using json = nlohmann::json;

std::string read_text(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read " + path.string());
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void write_text(const std::filesystem::path& path, const std::string& content) {
    std::filesystem::create_directories(path.parent_path());
    const auto temporary = path.parent_path() / ("." + path.filename().string() + ".tmp");
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("Cannot write " + path.string());
        output << content;
        output.close();
        if (!output) throw std::runtime_error("Cannot write " + path.string());
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::filesystem::remove(temporary);
        throw std::runtime_error("Cannot replace " + path.string() + ": " + error.message());
    }
}

} // namespace

std::filesystem::path profile_workspace(const std::filesystem::path& workspace_root) {
    auto root = workspace_root.lexically_normal();
    // "a/b/" normalizes to a path whose last component is empty.
    if (!root.has_filename() && root.has_parent_path()) root = root.parent_path();
    for (;;) {
        // A worktree's checkout: <workspace>/.stellar/wt/<name>, or, for a task from before the
        // protocol, <workspace>/.stellar/missions/<id>/worktree.
        const auto folder = root.parent_path();
        std::filesystem::path state;
        if (folder.filename() == "wt" && !root.filename().empty()) state = folder.parent_path();
        else if (root.filename() == "worktree" && !folder.filename().empty() && folder.parent_path().filename() == "missions") {
            state = folder.parent_path().parent_path();
        }
        if (state.empty() || state.filename() != ".stellar" || !state.has_parent_path() || state.parent_path() == state) return root;
        root = state.parent_path();
    }
}

WorkspaceProfileStore::WorkspaceProfileStore(std::filesystem::path workspace_root)
    : path_(profile_workspace(workspace_root) / ".stellar" / "profile.json") {
    load();
}

void WorkspaceProfileStore::load() {
    data = WorkspaceProfile{};
    if (!std::filesystem::exists(path_)) return;
    const auto root = json::parse(read_text(path_));
    if (!root.is_object()) throw std::runtime_error("Invalid workspace profile");
    const int version = root.value("version", 1);
    data.interface_zoom = std::clamp(root.value("interface_zoom", data.interface_zoom), 0.5f, 2.0f);
    data.editor_zoom = std::clamp(root.value("editor_zoom", data.editor_zoom), 0.5f, 2.5f);
    data.theme = root.value("theme", data.theme);
    const int themes[] = {3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21};
    if (std::find(std::begin(themes), std::end(themes), data.theme) == std::end(themes)) data.theme = 12;
    data.harness = std::clamp(root.value("harness", data.harness), 0, static_cast<int>(std::size(kHarnesses)) - 1);
    data.run_mode = std::clamp(root.value("run_mode", data.run_mode), 0, 2);
    data.lead_agent = root.value("lead_agent", data.lead_agent);
    data.claude_model = root.value("claude_model", data.claude_model);
    data.claude_effort = root.value("claude_effort", data.claude_effort);
    data.kimi_model = root.value("kimi_model", data.kimi_model);
    data.kimi_effort = root.value("kimi_effort", data.kimi_effort);
    data.copilot_model = root.value("copilot_model", data.copilot_model);
    data.codex_model = root.value("codex_model", data.codex_model);
    data.codex_effort = root.value("codex_effort", data.codex_effort);
    data.antigravity_model = root.value("antigravity_model", data.antigravity_model);
    data.antigravity_effort = root.value("antigravity_effort", data.antigravity_effort);
    data.left_sidebar = root.value("left_sidebar", data.left_sidebar);
    data.live_headphones = root.value("live_headphones", data.live_headphones);
    data.files_column = std::clamp(root.value("files_column", data.files_column), 180.0f, 520.0f);
    data.agents_column = std::clamp(root.value("agents_column", data.agents_column), 180.0f, 520.0f);
    if (version >= 2) data.right_sidebar = root.value("right_sidebar", data.right_sidebar);
    data.vector_recall = root.value("vector_recall", data.vector_recall);
    data.watch_checks = root.value("watch_checks", data.watch_checks);
    data.studio_guide = root.value("studio_guide", data.studio_guide);
    data.opening_sound = root.value("opening_sound", data.opening_sound);
    data.mission_chatter = root.value("mission_chatter", data.mission_chatter);
    data.reduce_motion = root.value("reduce_motion", data.reduce_motion);
    data.watch_code = root.value("watch_code", data.watch_code);
    data.preview_wide = root.value("preview_wide", data.preview_wide);
    data.review_view = root.value("review_view", root.value("review_split", true) ? std::string() : std::string("unified"));
    data.landing_sound = root.value("landing_sound", data.landing_sound);
    data.captain_harness = std::clamp(root.value("captain_harness", data.captain_harness), -1, static_cast<int>(std::size(kHarnesses)) - 1);
    data.captain_model = root.value("captain_model", data.captain_model);
    data.captain_effort = root.value("captain_effort", data.captain_effort);
    data.captain_chats = root.value("captain_chats", data.captain_chats);
    data.captain_changes = root.value("captain_changes", data.captain_changes);
    data.captain_knowledge = root.value("captain_knowledge", data.captain_knowledge);
    data.captain_archived = root.value("captain_archived", data.captain_archived);
    data.captain_workspaces = root.value("captain_workspaces", data.captain_workspaces);
    data.captain_on_question = root.value("captain_on_question", data.captain_on_question);
    data.captain_on_failure = root.value("captain_on_failure", data.captain_on_failure);
    data.captain_on_collision = root.value("captain_on_collision", data.captain_on_collision);
    data.captain_on_return = root.value("captain_on_return", data.captain_on_return);
    data.captain_sound = root.value("captain_sound", data.captain_sound);
    data.interface_font = root.value("interface_font", data.interface_font);
    data.code_font = root.value("code_font", data.code_font);
    if (root.contains("shortcuts")) {
        if (!root["shortcuts"].is_object()) throw std::runtime_error("Invalid custom shortcuts");
        for (const auto& [action, combination] : root["shortcuts"].items()) {
            if (combination.is_string() && combination.get<std::string>().size() <= 64) {
                data.shortcuts[action] = combination.get<std::string>();
            }
        }
    }
}

void WorkspaceProfileStore::save() const {
    json shortcuts = json::object();
    for (const auto& [action, combination] : data.shortcuts) shortcuts[action] = combination;
    const json root = {
        {"version", 2}, {"interface_zoom", data.interface_zoom}, {"editor_zoom", data.editor_zoom},
        {"theme", data.theme}, {"harness", data.harness}, {"run_mode", data.run_mode},
        {"lead_agent", data.lead_agent}, {"claude_model", data.claude_model}, {"claude_effort", data.claude_effort},
        {"kimi_model", data.kimi_model}, {"kimi_effort", data.kimi_effort}, {"copilot_model", data.copilot_model},
        {"codex_model", data.codex_model}, {"codex_effort", data.codex_effort},
        {"antigravity_model", data.antigravity_model}, {"antigravity_effort", data.antigravity_effort},
        {"files_column", data.files_column}, {"agents_column", data.agents_column},
        {"live_headphones", data.live_headphones},
        {"left_sidebar", data.left_sidebar}, {"right_sidebar", data.right_sidebar},
        {"vector_recall", data.vector_recall}, {"watch_checks", data.watch_checks}, {"studio_guide", data.studio_guide},
        {"opening_sound", data.opening_sound}, {"mission_chatter", data.mission_chatter}, {"reduce_motion", data.reduce_motion}, {"landing_sound", data.landing_sound}, {"preview_wide", data.preview_wide}, {"review_view", data.review_view}, {"watch_code", data.watch_code}, 
        {"captain_harness", data.captain_harness}, {"captain_model", data.captain_model}, {"captain_effort", data.captain_effort},
        {"captain_chats", data.captain_chats}, {"captain_changes", data.captain_changes}, {"captain_knowledge", data.captain_knowledge}, {"captain_archived", data.captain_archived}, {"captain_workspaces", data.captain_workspaces}, {"captain_on_question", data.captain_on_question}, {"captain_on_failure", data.captain_on_failure}, {"captain_on_collision", data.captain_on_collision}, {"captain_on_return", data.captain_on_return}, {"captain_sound", data.captain_sound},
        {"interface_font", data.interface_font}, {"code_font", data.code_font}, {"shortcuts", shortcuts}
    };
    write_text(path_, root.dump(2) + "\n");
}

} // namespace stellar
