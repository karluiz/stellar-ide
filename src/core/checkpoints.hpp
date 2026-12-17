#pragma once

#include "diff.hpp"
#include "verification.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace stellar {

// Directories every workspace scan skips: VCS metadata, Stellar state, build output, dependencies.
bool ignored_directory(const std::filesystem::path& path);
// Executables, object files and libraries produced by builds.
bool compiled_artifact(const std::filesystem::path& path);

enum class CheckpointChangeKind {
    Added,
    Modified,
    Deleted,
};

struct CheckpointChange {
    std::string path;
    CheckpointChangeKind kind = CheckpointChangeKind::Modified;
};

// A run of lines that differs between the file before and after a task, as the diff view counts
// them: lines from 1; a count of 0 means nothing on that side, the line then being the one after
// which the other side's lines go.
struct ChangeSpan {
    int left_line = 0, left_count = 0;
    int right_line = 0, right_count = 0;
};

// A note left on a line while reviewing, kept until it is sent to the agent.
struct ReviewComment {
    std::string path;
    bool before = false;   // on the old side (a removed line)
    int line = 0;
    std::string code;      // the line itself
    std::string text;
};

// What one tool of a run changed. A step's files are kept as it left them, so the workspace can be
// shown, or put back, as it was after any step.
struct CheckpointStep {
    std::string tool;      // "Edit", "Bash"…; empty for what was found changed when the run ended
    std::string detail;    // the command or the file it named
    std::int64_t at = 0;   // milliseconds since the run began
    std::vector<CheckpointChange> changes;
};

struct TaskCheckpoint {
    std::string id;
    std::string title;
    std::string status;
    std::int64_t created_at = 0;
    std::int64_t finished_at = 0;
    bool partial = false;
    std::vector<std::string> applied_hunks;
    std::vector<CheckpointChange> changes;
    std::vector<VerificationCheck> checks;
    std::vector<std::string> kept;          // change_key of each change marked as kept
    std::vector<ReviewComment> comments;
};

class CheckpointStore {
public:
    explicit CheckpointStore(std::filesystem::path workspace);

    void load();
    std::string begin(const std::string& title);
    TaskCheckpoint finish(const std::string& id, const std::string& status,
                          const std::vector<VerificationCheck>& checks = {});
    const TaskCheckpoint* find(const std::string& id) const;
    const std::vector<TaskCheckpoint>& checkpoints() const;
    std::string diff(const std::string& id, const std::string& relative) const;
    std::vector<DiffFile> hunks(const std::string& id) const;
    void update_check(const std::string& id, const VerificationCheck& check);
    void restore(const std::string& id);

    struct Texts {
        std::string before;
        std::string after;
        bool binary = false;
    };
    // The file as it was before the task and as the task left it (less what has been undone).
    Texts texts(const std::string& id, const std::string& relative) const;
    // Names a change by what it says, so it keeps its name when other changes of the file go.
    static std::string change_key(const std::string& relative, const Texts& texts, const ChangeSpan& span);
    // Puts the old lines of one change back in the workspace's file. The checkpoint's own copy
    // follows, so the change leaves the diff and the next one can be undone too. A file edited
    // since the task is changed only where the lines are still found, with their surroundings, once.
    void undo_change(const std::string& id, const std::string& relative, const ChangeSpan& span);
    // The task's record of a file after part of it was undone, or made again, elsewhere.
    void set_after(const std::string& id, const std::string& relative, const std::string& text);
    // Takes the last undo_change back. False when there is none, or the file changed since.
    bool redo_change();
    bool can_redo_change(const std::string& id) const { return !undone_.empty() && undone_.back().id == id; }
    // Records what changed since the last step of a run being recorded (or finished a moment ago).
    // False when nothing did. `path` is the file the tool named, if any.
    bool record_step(const std::string& id, const std::string& tool, const std::string& detail, const std::string& path = {});
    const std::vector<CheckpointStep>& steps(const std::string& id) const;
    // Every file the steps touched, in the order they first did.
    std::vector<std::string> step_files(const std::string& id) const;
    // A file after `step` (0: before the run); none when it did not exist then.
    std::optional<std::string> text_at(const std::string& id, size_t step, const std::string& relative) const;
    // Puts the files of the run back as they were after `step`. It is a task of its own: the
    // returned checkpoint undoes it. Refused when a file changed after the run.
    std::string rewind(const std::string& id, size_t step);

    void set_kept(const std::string& id, std::vector<std::string> keys);
    void set_comments(const std::string& id, std::vector<ReviewComment> comments);
    void restore_hunks(const std::string& id, const std::vector<std::string>& hunk_ids);

private:
    std::filesystem::path root_;
    std::filesystem::path storage_;
    std::vector<TaskCheckpoint> checkpoints_;

    struct Undone {
        std::string id;
        std::string path;
        std::optional<std::string> file, after;   // as they were before the undo; none: no such file
        std::optional<std::string> left;          // the file as the undo left it
        std::string status;
        std::vector<CheckpointChange> changes;
        std::vector<ReviewComment> comments;
    };
    std::vector<Undone> undone_;

    // The steps of runs, read from steps.json the first time they are asked for, and what the
    // recorder knows between two steps.
    struct Recording {
        std::vector<CheckpointStep> steps;
        std::set<std::string> known;                     // files there after the last step
        std::filesystem::file_time_type seen{};          // when it was recorded
        bool ready = false;                              // known and seen are filled
        bool slow = false;                               // a large workspace: only named and touched files are read
    };
    mutable std::map<std::string, Recording> recordings_;
    Recording& recording(const std::string& id) const;

    TaskCheckpoint& editable(const std::string& id);
    std::filesystem::path directory(const std::string& id) const;
    void save(const TaskCheckpoint& checkpoint) const;
};

} // namespace stellar
