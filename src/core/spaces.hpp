#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

// What a space that is not a program ends in (new_project.hpp says which): a list of moves in a folder
// the person already had, or a record of what changed each time something was looked at.

// ---- Moves: the agent proposes, the person accepts, Stellar moves, and all of it can go back.

struct SpaceMove {
    std::string from, to;      // relative to the folder, with forward slashes
    std::string why;
    bool sure = true;          // an unsure one is never chosen for the person
    bool chosen = true;
};
// The list in an answer (a fenced block named "moves"), which is taken out of the text. False when there
// is none. What leaves the folder, is not there, would cover something or touches .git and .stellar is
// left out, and counted in `refused`.
bool take_space_moves(std::string& answer, const std::filesystem::path& root, std::vector<SpaceMove>& moves, int& refused);

// .stellar/moves.json: what is proposed, and what was done.
class SpaceMoves {
public:
    SpaceMoves() = default;
    explicit SpaceMoves(std::filesystem::path root);
    void load();
    void save() const;
    std::vector<SpaceMove> proposed;
    struct Done { std::string from, to; };
    std::vector<Done> done;

    // Moves what is chosen and says how many went; each is written down before the next. `problem` is the
    // first that could not, which stays proposed.
    int apply(std::string& problem);
    // Everything back where it was, the last one first, and the folders that were made for it gone when
    // empty. What is no longer where it was put stays, and is said.
    int undo(std::string& problem);

private:
    std::filesystem::path root_;
    std::vector<std::string> made_;   // folders it made
};
// Moves that go to one place together, as one line of the list.
struct SpaceMoveGroup {
    std::string title;                // "IMG_2231.png and 46 more"
    std::string place;                // "Pictures / Screenshots"
    std::string why;
    bool sure = true;
    std::vector<size_t> moves;
};
std::vector<SpaceMoveGroup> group_space_moves(const std::vector<SpaceMove>& moves);

// Every file of a folder with its size and date, for an agent that can only read. Hidden ones and what is
// inside a repository or node_modules are left out. Returns how many there are (all of them, even those
// past `limit`).
size_t write_space_listing(const std::filesystem::path& root, const std::filesystem::path& to, size_t limit = 6000);

// ---- Looks: one line of .stellar/looks.jsonl for each time something was looked at.

struct SpaceLook {
    std::int64_t at = 0;
    bool changed = false;
    std::string title, detail;
};
std::filesystem::path space_looks_file(const std::filesystem::path& root);
std::vector<SpaceLook> read_space_looks(const std::filesystem::path& root);   // the oldest first
// What every look is told: what to compare, and the line it leaves.
std::string space_look_prompt(const std::string& look);

// The kind of space a sentence speaks of, by its words (English and Spanish); "" when they do not say.
std::string space_kind_of(const std::string& words);

// Whether the runs of this workspace may read the web: its plan said so when it was made.
bool space_reads_web(const std::filesystem::path& root);

} // namespace stellar
