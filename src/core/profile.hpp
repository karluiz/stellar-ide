#pragma once

#include <filesystem>
#include <map>
#include <string>

namespace stellar {

struct WorkspaceProfile {
    float interface_zoom = 1.15f;
    float editor_zoom = 1.0f;
    int theme = 12;
    int harness = 0;
    int run_mode = 0;
    std::string lead_agent;
    std::string claude_model;
    std::string claude_effort;
    std::string kimi_model;
    std::string kimi_effort;
    std::string copilot_model;
    std::string codex_model, codex_effort;
    std::string antigravity_model, antigravity_effort;
    bool left_sidebar = true;
    bool live_headphones = false;   // Live: headphones are worn, so speaking over the voice stops it
    float files_column = 250.0f, agents_column = 250.0f;   // the lists beside their editors, as dragged
    bool right_sidebar = false;
    bool vector_recall = true;
    bool watch_checks = false;
    bool studio_guide = true;   // the studio pane's guide card, until it is folded
    bool opening_sound = true;
    bool mission_chatter = true;
    bool reduce_motion = false;  // on top of the system's setting
    bool watch_code = false;     // the Watch pane opens by itself when a run writes code
    bool preview_wide = false;   // Markdown previews use the whole page, not a column in the middle
    std::string review_view;     // "split" or "unified" once the person chose; until then Review picks by the room there is
    bool landing_sound = false;  // a bell when a run lands or fails, while the window is in the background
    // The Captain (src/ui/app_captain.cpp): who answers for it, what it reads, when it may speak first.
    int captain_harness = -1;        // -1: the harness new chats use
    std::string captain_model = "haiku";   // Claude's light model: it answers in seconds, for a fraction of the cost
    std::string captain_effort;
    bool captain_chats = true;
    bool captain_changes = true;
    bool captain_knowledge = true;
    bool captain_archived = false;
    bool captain_workspaces = false;
    bool captain_on_question = true;
    bool captain_on_failure = true;
    bool captain_on_collision = true;
    bool captain_on_return = true;
    bool captain_sound = false;
    std::string interface_font = "Figtree";
    std::string code_font = "Roboto Mono";
    std::map<std::string, std::string> shortcuts;
};

// The folder whose profile a workspace root uses. An isolated task's worktree
// (<workspace>/.stellar/wt/<name>, or .stellar/missions/<id>/worktree from before) is the same person working on the same project, so
// it shares the profile of the workspace it was created from: entering a task keeps the theme,
// models and shortcuts, and a setting changed inside the task is still there after returning.
// Every other folder owns its profile.
std::filesystem::path profile_workspace(const std::filesystem::path& workspace_root);

class WorkspaceProfileStore {
public:
    WorkspaceProfileStore() = default;
    // Reads the profile of profile_workspace(workspace_root).
    explicit WorkspaceProfileStore(std::filesystem::path workspace_root);

    void load();
    void save() const;
    WorkspaceProfile data;

private:
    std::filesystem::path path_;
};

} // namespace stellar
