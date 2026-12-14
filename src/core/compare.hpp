#pragma once

#include "claude.hpp"
#include "missions.hpp"
#include "workspace.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace stellar {

// One side of a comparison: which harness, model and effort answer the prompt.
struct CompareConfig {
    Harness harness = Harness::ClaudeCode;
    std::string model;   // empty: the harness default
    std::string effort;  // empty: the harness default
    std::string label;   // shown to the user, e.g. "Claude · Opus"
};

struct CompareSide {
    CompareConfig config;
    std::string mission_id;
    std::string status = "ready";  // ready, running, completed, failed, stopped
    std::string session_id;
    std::string output;
    std::string error;
    double cost_usd = -1.0;
    std::uint64_t input_tokens = 0;
    std::uint64_t output_tokens = 0;
    int tool_calls = 0;
    std::int64_t started_at = 0;
    std::int64_t finished_at = 0;
    int files = 0;
    int additions = 0;
    int deletions = 0;
    std::string diff;  // the side's full patch against the shared base, read once it finishes
    // What the side is doing now, for its mission chatter line (not saved): the kind of its latest
    // step ("read", "search", "edit", "command", "delegation", "write"…) and the literal action.
    std::string activity_noun;
    std::string activity_action;
};

struct CompareRun {
    std::string id;
    std::string prompt;
    std::filesystem::path repository;
    std::string status = "running";  // running, ready (both finished), decided, discarded
    std::int64_t created_at = 0;
    std::int64_t decided_at = 0;
    int winner = -1;
    std::array<CompareSide, 2> sides;
};

struct DiffStats {
    int files = 0;
    int additions = 0;
    int deletions = 0;
};

// Counts changed files and added/removed lines in a unified diff.
DiffStats compare_diff_stats(const std::string& patch);
bool compare_side_finished(const std::string& status);

// Copy shown in Compare without the UI (footer, headings, history, side stats).
struct CompareSideView {
    std::string heading;
    bool heading_danger = false;
    std::string stats;
    std::string error;
};

CompareSideView compare_side_view(const CompareRun& run, int side_index, std::int64_t now_seconds);
std::string compare_footer_message(const CompareRun* run, bool busy);
std::string compare_history_state(const CompareRun& run);
std::string compare_side_output_text(const CompareSide& side);
bool compare_side_can_review(const CompareRun& run, int side_index);

// Comparisons persist as .stellar/compare/<id>.json; the newest 50 are kept.
class CompareStore {
public:
    explicit CompareStore(std::filesystem::path workspace_root);
    std::vector<CompareRun> load() const;
    void save(const CompareRun& run) const;

private:
    std::filesystem::path root_;
};

// Runs one prompt through two configurations at once, each in its own Git worktree created from
// the same HEAD, so neither sees the other's edits. The user then applies one side through the
// normal worktree flow and the other is discarded.
class CompareController {
public:
    CompareController(Workspace& workspace, GitMissionStore& missions);

    void load();
    bool start(const std::string& prompt, const std::filesystem::path& repository, const CompareConfig& a,
               const CompareConfig& b, const std::filesystem::path& knowledge_binary, bool vector_recall, std::string& error);
    // Reads agent events; true when anything shown changed.
    bool tick();
    void stop();
    bool choose(int side, std::string& error);
    bool discard(std::string& error);

    bool busy() const;
    const CompareRun* current() const { return current_ ? &*current_ : nullptr; }
    const std::vector<CompareRun>& history() const { return history_; }
    bool open(const std::string& id);

private:
    Workspace& workspace_;
    GitMissionStore& missions_;
    std::optional<CompareRun> current_;
    std::vector<CompareRun> history_;
    std::array<ClaudeProcess, 2> processes_;
    std::array<bool, 2> saw_delta_{false, false};
    std::int64_t last_save_ = 0;

    void finish_side(int index, bool failed, const std::string& detail);
    void persist();
};

} // namespace stellar
