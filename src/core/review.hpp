#pragma once

#include "checkpoints.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

// What a reviewer reads first: the code, then its tests, the settings and the rest, the documents
// and pictures, and last what was deleted.
enum class ReviewGroup { Code, Tests, Settings, Documents, Deleted };
ReviewGroup review_group(const CheckpointChange& change);
const char* review_group_name(ReviewGroup group);
// The files of a task in that order; by path inside each group.
std::vector<CheckpointChange> review_order(std::vector<CheckpointChange> changes);

// Whether a build or a test could say anything of these changes: false when every one of them is a
// document or a picture (a log, a note, a README), which nothing compiles and no test reads.
bool review_needs_proof(const std::vector<CheckpointChange>& changes);
// The same for one path: false for a document or a picture, which nothing builds.
bool path_needs_proof(const std::string& path);
// A picture or another file with no lines to read (a sound, a film, a font, an archive): Review has no diff of it to show.
bool path_is_picture(const std::string& path);

// What the agent itself said of a file in its answer: the first line or sentence that names it,
// without its Markdown. "" when it says nothing but the name.
std::string review_reason(const std::string& answer, const std::string& path);

// Which of a task's files Git still has to commit, as paths of the repository that holds `root`.
// Empty when there is nothing to commit or no repository.
std::vector<std::string> uncommitted(const std::filesystem::path& root, const std::vector<std::string>& paths);
// Commits these files as they are now, and nothing else: what is staged of others stays staged.
// Returns the short id of the commit; throws with Git's words.
std::string commit_paths(const std::filesystem::path& root, const std::vector<std::string>& paths, const std::string& message);

// "just now", "5 min ago", "3 h ago", "2 days ago".
std::string time_ago(std::int64_t when);

} // namespace stellar
