#pragma once

// Milestones (Nebula): six every game passes, in order, each with a gate Stellar checks from facts it
// already holds. The caller fills GameFacts (the run command, the playtests, the look, the sound map,
// the Ready to show list); this says which milestone the game is at, what its gate still asks, and the
// move that closes it. And the decisions log: every Your call answered, with what was chosen and why.
#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

struct GameFacts {
    bool has_run_command = false;   // one command starts the game
    int builds = 0;                 // builds kept in the strip
    int playtests = 0;              // playtests run
    int plays = 0;                  // plays of the last playtest
    int plays_reached_end = 0;      // and those that reached the end
    bool feel_touched = false;      // tuning.json was changed after it was first written (feel_dial_touched)
    bool look_chosen = false;
    int look_verdict = 0;           // 0 none, 1 prototype, 2 close, 3 there
    int sound_moments = 0;          // moments in the sound map
    int sound_silent = 0;           // and those with no cue
    bool has_start_screen = false;
    bool has_end = false;
    bool has_pause = false;
    bool has_how_to_play = false;
    int ready_failing = 0;          // Ready to show checks that do not pass
    int ready_total = 0;            // 0 when the list was never checked
};

struct GateItem {
    std::string words;              // "One command starts the game"
    bool done = false;
};

struct Milestone {
    std::string id;                 // "plays", "feels", "looks", "sounds", "whole", "show"
    std::string name;               // "It plays"
    bool reached = false;           // its gate is closed, and so is every gate before it
    std::vector<GateItem> items;
    std::string move;               // the command or sentence that closes the first open item; "" when none is open
    std::string why;                // one sentence: why this milestone is here
};

// The six, in order. A milestone is reached only when all before it are.
std::vector<Milestone> game_milestones(const GameFacts& facts);
// The first not reached; null when all are.
const Milestone* current_milestone(const std::vector<Milestone>& milestones);
int milestones_reached(const std::vector<Milestone>& milestones);

// The feel dial: .stellar/feel-touched is there once tuning.json was changed after it was first written.
bool feel_dial_touched(const std::filesystem::path& root);
// Leaves the marker. "" on success, else why not.
std::string mark_feel_touched(const std::filesystem::path& root);

// ---- The decisions log ----------------------------------------------------------------------------
struct DecisionEntry {
    long long when = 0;             // unix seconds; 0 is set to now when appended
    std::string question;           // what was asked
    std::string chose;              // what was chosen
    std::string why;
    std::string by;                 // who answered: "you", or a crew member's name
};
// notes/decisions-log.json
std::filesystem::path decisions_log_file(const std::filesystem::path& root);
// Oldest first, newest last; empty when there is none or it cannot be read.
std::vector<DecisionEntry> read_decisions_log(const std::filesystem::path& root);
// Adds one at the end and keeps the newest 500. "" on success, else why not.
std::string append_decision(const std::filesystem::path& root, const DecisionEntry& entry);

} // namespace stellar
