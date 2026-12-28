#pragma once

#include "diff.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

struct GitMission {
    std::string id;
    std::string title;
    std::filesystem::path repository;
    std::filesystem::path worktree;
    std::string branch;
    std::string base_head;
    std::string status;
    std::vector<std::string> applied_hunks;
    std::int64_t created_at = 0;
    std::int64_t applied_at = 0;
    // Stellar Worktree Protocol. A worktree is cut from a named branch and lands on it.
    std::string base_branch;    // empty when HEAD was detached, and for tasks from before the protocol
    std::string origin;         // who asked for it: "chat", "page", "compare", "mission"
    std::string landed_as;      // "apply", "commit" or "pr", once it has landed
    std::string landed_commit;  // the commit a "commit" landing made on the base
    std::string pull_request;   // where its pull request is, once one was opened
    bool legacy = false;        // kept in .stellar/missions/<id>/, where tasks lived before
};

// The repository's defaults for its worktrees, from .stellar/wt.yaml (all three optional):
//   base: develop     the branch a worktree starts from when the message names none
//   land: commit      how /wt land brings it back when no way is named: apply | commit | pr
//   setup: npm ci     run once in a new checkout, before the agent starts
struct WorktreeDefaults {
    std::string base;
    std::string land;
    std::string setup;
};
// Throws when the file is there and cannot be read as these three.
WorktreeDefaults worktree_defaults(const std::filesystem::path& workspace);

// A worktree's name, from what it is for: "Fix the login redirect" is fix-login-redirect. The same
// name is its folder, its record and, after "stellar/", its branch.
std::string worktree_name(const std::string& title);

struct WorktreeRequest {
    std::string base;     // a branch; empty for the one the repository has checked out
    std::string origin;
};

struct LandResult {
    std::string mode;     // "apply", "commit" or "pr"
    std::string base;
    std::string before;   // the base's tip before a commit landing
    std::string after;    // the commit made (commit: on the base; pr: the one pushed)
    std::string url;      // pr: the pull request, when one could be opened
    std::string note;     // pr: why there is no url
};

// The words of a landing made in someone's name: an automaton's pull request is its own.
struct LandWords {
    std::string title;          // empty: the worktree's title
    std::string body;           // the commit's body and the pull request's description
    std::string author_name;    // empty: whoever git is configured for
    std::string author_email;
};

struct WorktreeStats {
    int files = 0;
    int added = 0;
    int removed = 0;
};

// Makes `folder` a Git repository whose first commit holds its current files, which is what a
// worktree needs to start from. Throws with a message for the user; a folder it could not finish
// is left as it was found.
void initialize_repository(const std::filesystem::path& folder);

class GitMissionStore {
public:
    explicit GitMissionStore(std::filesystem::path workspace);

    const std::filesystem::path& workspace() const;
    void load();
    // The checkout is .stellar/wt/<name>/ and its record .stellar/wt/<name>.json.
    GitMission create(const std::filesystem::path& repository, const std::string& title, const WorktreeRequest& request = {});
    GitMission* find(const std::string& id);
    const GitMission* find(const std::string& id) const;
    const std::vector<GitMission>& missions() const;
    std::string diff(const std::string& id);
    std::vector<DiffFile> hunks(const std::string& id);
    void apply(const std::string& id);
    void apply_hunks(const std::string& id, const std::vector<std::string>& hunk_ids);
    void discard(const std::string& id);

    // The branch a repository has checked out; empty when HEAD is detached.
    std::string current_branch(const std::filesystem::path& repository) const;
    // A local branch, or one of origin's (which create() then brings local).
    bool has_branch(const std::filesystem::path& repository, const std::string& branch) const;
    // How many commits the base has gained since the worktree was cut or last synced.
    int behind(const std::string& id) const;
    // Whether Apply can be the landing: the base is what the repository has checked out (or the
    // worktree has no named base, as tasks from before).
    bool base_checked_out(const std::string& id) const;
    // What is still to land, counted.
    WorktreeStats stats(const std::string& id);
    // Replays the worktree on the tip of its base. Returns a note when the replay left conflicts
    // to resolve in the checkout; throws, with the checkout as it was, when it could not be done.
    std::string sync(const std::string& id);
    // Brings the worktree up to date with `onto` (a commit of its base, as the remote has it) by a
    // merge, so that its pull request can be merged again. What it holds is committed on its own
    // branch first. With no conflict the merge is made and the worktree's base is `onto`; with
    // conflicts the merge is left under way, the files that need a hand are returned, and
    // merge_finish() or merge_abort() ends it. Throws, with the worktree as it was, when it cannot start.
    std::vector<std::string> merge_onto(const std::string& id, const std::string& onto);
    // The conflicts were resolved in the files: the merge is committed. Throws when a file is still unmerged
    // or still holds a conflict's marks, naming it.
    void merge_finish(const std::string& id);
    // The merge under way is given up: the worktree is as it was before it.
    void merge_abort(const std::string& id);
    // One commit on the base branch holding what is left to land. The repository's files change
    // only when it has the base checked out, and then only the files of the commit.
    LandResult land_commit(const std::string& id);
    // Pushes what is left to land as one commit on the worktree's branch at origin and opens a
    // pull request against the base with gh. The worktree stays, to take the review's changes.
    LandResult land_pull_request(const std::string& id, const LandWords& words = {});
    // What does not add up: a record without its checkout, a checkout in .stellar/wt without a
    // record. One line each, for a person.
    std::vector<std::string> strays() const;
    // Removes them; returns how many.
    int remove_strays();

private:
    std::filesystem::path root_;
    std::filesystem::path storage_;
    std::filesystem::path legacy_;
    std::vector<GitMission> missions_;

    std::filesystem::path directory(const std::string& id) const;
    std::filesystem::path validate_repository(const std::filesystem::path& repository) const;
    std::filesystem::path record(const GitMission& mission) const;
    std::filesystem::path scratch(const GitMission& mission, const std::string& name) const;
    std::string patch(const std::string& id) const;
    std::string remaining_patch(const std::string& id);
    std::string commit_of(const GitMission& mission, const std::filesystem::path& repo, const std::string& parent,
                          const std::string& patch_file, const std::string& conflict, const LandWords& words = {}) const;
    void save(const GitMission& mission) const;
};

} // namespace stellar
