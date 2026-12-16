#pragma once

#include <filesystem>
#include <string>
#include <vector>

// Everything Stellar makes in a project lives in its .stellar folder: the agents and their skills, the
// wiki with what was accepted, and the missions. A skill another tool put in .agents/skills stays there.
namespace stellar {

// .stellar/wiki and .stellar/endurance/missions. In a project from before, where they were folders of
// the project itself (wiki/, endurance/), those are still used until they are moved.
std::filesystem::path wiki_folder(const std::filesystem::path& root);
std::filesystem::path missions_folder(const std::filesystem::path& root);
// .stellar/agents, or .agents/agents while an earlier Stellar's agents are still there.
std::filesystem::path agents_folder(const std::filesystem::path& root);

// The old folders still in use that git keeps track of: moving them shows as a change to commit, so
// that is the person's to decide.
std::vector<std::string> tracked_stellar_folders(const std::filesystem::path& root);
// Moves the old folders into .stellar: those git does not track, or all of them with `tracked`.
// Nothing is overwritten, and files that are not Stellar's stay. Returns what was moved.
std::vector<std::string> gather_stellar_folders(const std::filesystem::path& root, bool tracked = false);
// .stellar/.gitignore: what is private to a computer stays out of git; agents, skills, missions and
// knowledge may be shared. Written once; one the person changed is left as it is.
void write_stellar_gitignore(const std::filesystem::path& root);

} // namespace stellar
