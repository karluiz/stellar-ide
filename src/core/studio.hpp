#pragma once

// Nebula, Stellar Creative's game studio: a space made to build a game. The Captain drafts it as
// it drafts any project, with a game's own questions (the verb, the feeling, the loss, the reward,
// the length of a session), a crew of niche agents who each carry their craft, and a Studio Bible
// every run reads first. The game stays playable beside the chat from the first task on.
#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace stellar {

// What a game is, in five answers and a look: the heart of the Studio Bible.
struct StudioBible {
    std::string verb;      // what the player does most ("jump between drifting platforms")
    std::string feeling;   // what it should feel like ("calm, then a held breath")
    std::string loss;      // how a try ends ("falling into the dark")
    std::string reward;    // why one more try ("a new light on the map")
    std::string session;   // how long one sitting is ("five minutes")
    std::string look;      // the style, in a few words ("soft pixel art, 3 colours and a glow")
    bool empty() const { return verb.empty() && feeling.empty() && loss.empty() && reward.empty() && session.empty() && look.empty(); }
};

// One niche agent of the studio crew, with the craft its advice is named after.
struct StudioRole {
    const char* name;      // the agent's file name: "game-designer"
    const char* title;     // "Game designer"
    const char* does;      // a line: what it is for
    const char* craft;     // the theory it carries: "MDA · core loops · flow"
    const char* body;      // its instructions
};
const std::vector<StudioRole>& studio_crew();
const StudioRole* studio_role(const std::string& name);
// The roles every game begins with, whatever the draft names.
const std::vector<std::string>& studio_core_crew();
// The agent file of a role, for the game `name`.
std::string studio_agent_text(const StudioRole& role, const std::string& game, const std::string& stack);

// What the Captain is told when the space is a game (added to the draft's prompt).
std::string studio_draft_rules();
// notes/studio-bible.md: the game in its answers, what was decided, and how the crew works.
std::string studio_bible_text(const std::string& idea, const std::string& headline, const std::string& stack, const StudioBible& bible);
// What every run in a game's space is told: the lead is the studio's creative director.
std::string studio_guide();

// The studio's own commands (/pitch, /prototype, /juice, /playtest, /level, /balance, /asset):
// shown in the / menu of a game's space only. Each starts a run with its craft's instructions.
struct StudioCommand {
    const char* name;
    const char* argument;   // "" when it takes none
    const char* summary;
    const char* role;       // the crew member it is for
};
const std::vector<StudioCommand>& studio_commands();
const StudioCommand* find_studio_command(const std::string& name);
std::string studio_command_prompt(const StudioCommand& command, const std::string& argument);

// ---- The feel dial ----------------------------------------------------------------------------
// The numbers that shape the feel live in tuning.json (at the top of the game's folder, or in src/
// or public/): {"jump_velocity": {"value": 520, "min": 200, "max": 900, "step": 10, "note": "How high a jump goes"}}.
// A plain number is a value too, its range from 0 to twice it. Stellar shows each as a slider and
// writes the value back; the game reads the file again when it changes.
struct TuningValue {
    std::string name;
    double value = 0, min = 0, max = 1, step = 0;
    std::string note;
};
std::optional<std::filesystem::path> find_tuning(const std::filesystem::path& root);
std::vector<TuningValue> read_tuning(const std::filesystem::path& file);
// Writes one value, leaving everything else in the file as it was. Throws when it cannot.
void write_tuning(const std::filesystem::path& file, const std::string& name, double value);
// "520", "0.35", "1.2e-3": as short as the step allows.
std::string tuning_words(const TuningValue& value, double number);

// ---- Ghost runs ---------------------------------------------------------------------------------
// The playtester's tries, in notes/playtests/: runs.jsonl holds one try a line,
// {"run": 1, "strategy": "always right", "seconds": 12.4, "end": "fell", "points": [[0, 40, 300], [0.1, 44, 298], …]}
// (points are [seconds, x, y] in the level's own units; end is "won", "fell", "hit", "quit" or "time"),
// and level.json says the level's size and its picture: {"width": 1600, "height": 600, "picture": "level.png"}.
struct GhostRun {
    int run = 0;
    std::string strategy, end;
    double seconds = 0;
    std::vector<std::array<float, 3>> points;
    bool won() const { return end == "won"; }
};
struct DropSpot { float x = 0, y = 0; int count = 0; std::string why; };
struct GhostRuns {
    float width = 0, height = 0;               // of the level; from the points when level.json says none
    std::filesystem::path picture;             // "" when there is none
    std::vector<GhostRun> runs;
    std::vector<DropSpot> spots;               // where tries that did not win ended, two or more together, most first
    double median_seconds = 0;
    int won = 0;
};
std::filesystem::path ghost_runs_file(const std::filesystem::path& root);
GhostRuns read_ghost_runs(const std::filesystem::path& root);

} // namespace stellar
