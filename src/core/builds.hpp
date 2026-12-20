#pragma once

// Builds, and the day's work (Nebula, the Stage): Stellar keeps a photograph and a line for every build
// of a game in notes/builds/, so "it was more fun in build 9" is something a person can check and go back
// to. The same place tells the person how to play (controls.json), keeps their own plays among the
// playtester's (notes/playtests/yours.jsonl), the notes they drop while playing (moments.json), and what
// the game says while it runs: its errors, its frame rate, how heavy it is to load.
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

// ---- The build strip ---------------------------------------------------------------------------------
// notes/builds/builds.json, oldest first:
// [{"number": 14, "checkpoint": "c41", "when": 1797700000, "title": "Coyote time", "files": 3,
//   "photo": "build-0014.png", "flat": 0.42, "note": "more fun"}]
struct BuildEntry {
    int number = 0;            // given by Stellar, in order, never used twice
    std::string checkpoint;    // the caller's id of the checkpoint this build is
    std::int64_t when = 0;     // unix seconds
    std::string title;         // its one line
    int files = 0;             // files it changed
    std::string photo;         // "build-0014.png" in notes/builds/, "" when none was taken
    double flat = -1;          // 0..1: how much of the photo is one colour (a blank screen is near 1); -1 unknown
    std::string note;          // the person's words: "more fun"
};
std::filesystem::path builds_folder(const std::filesystem::path& root);
std::filesystem::path builds_file(const std::filesystem::path& root);
// Oldest first, at most 400.
std::vector<BuildEntry> read_builds(const std::filesystem::path& root);
// Adds the build, or brings the one with the same checkpoint up to date (its number, photograph and note
// stay unless the entry gives its own). The number it has, 0 when it could not be written.
int record_build(const std::filesystem::path& root, BuildEntry entry);
// Writes the photograph (RGBA, 8 bits each) as the build's PNG and measures how flat it is. "" on success.
std::string set_build_photo(const std::filesystem::path& root, const std::string& checkpoint, const std::uint8_t* rgba, int width, int height);
std::string set_build_note(const std::filesystem::path& root, int number, const std::string& words);
// The photograph's file; empty when the build has none.
std::filesystem::path build_photo_path(const std::filesystem::path& root, const BuildEntry& entry);
// The share of a picture that is its most common colour, 0..1 (colours within a few shades count as one).
double flat_share(const std::uint8_t* rgba, int width, int height);

// The game as it was at a build, laid out in `into` (emptied first) so it can be played again: a copy of the
// workspace (its notes of builds, its checkpoints and its git folder left out; node_modules joined by a
// link, not copied) with every task after that build undone, newest first. "" on success, else why not.
class CheckpointStore;
std::string lay_out_build(const std::filesystem::path& root, const CheckpointStore& store, const std::string& checkpoint, const std::filesystem::path& into);

// The game's command, asked to answer at another address, so an earlier build can play beside the game as
// it is: a port the command names itself is replaced ("http.server 8731", "--port 5173"), and PORT is set
// for the servers that read it. `named` says whether the command named one (the address is then known).
std::string command_at_port(const std::string& command, int port, bool& named);

// ---- The controls --------------------------------------------------------------------------------------
// controls.json at the game's root (or data/controls.json), kept by the engine engineer:
// {"controls": [{"action": "Jump", "keys": ["Space", "W"], "pad": ["A"]}]}
struct GameControl {
    std::string action;
    std::vector<std::string> keys, pad;
    bool guessed = false;      // read out of the code, not said by the game
};
struct GameControls {
    std::vector<GameControl> controls;
    bool found = false;        // the game keeps a controls.json
};
GameControls read_controls(const std::filesystem::path& root);
// When the game keeps none: the keys its code names ("Space", "Left", "W", "Arrows"), each with the action
// the lines around it name (jump, move, shoot, dash, interact, pause) or "". One line for each action.
std::vector<GameControl> guess_controls(const std::filesystem::path& root);
// "Arrows move · Space jump · Esc pause": at most 6 actions.
std::string controls_line(const std::vector<GameControl>& controls);
// The request asking the engine engineer to write controls.json.
std::string controls_prompt();

// ---- The person's own plays ----------------------------------------------------------------------------
// notes/playtests/yours.jsonl: one play a line, in the playtester's own form (see GhostRun), marked as theirs:
// {"run": 3, "strategy": "you", "by": "you", "seconds": 41.2, "end": "fell", "points": [[0, 40, 300], …]}
struct OwnRun {
    double seconds = 0;
    std::string end;                                  // "won", "fell" or "quit"
    std::vector<std::array<float, 3>> points;         // [seconds, x, y] in the level's own units
    int run = 0;                                      // given by Stellar when it is kept
    std::int64_t when = 0;                            // unix seconds; 0 when not said
    int build = 0;                                    // the build that was played; 0 when not said
};
std::filesystem::path own_runs_file(const std::filesystem::path& root);
// "" on success, else why not.
std::string append_own_run(const std::filesystem::path& root, const OwnRun& run);
// At most 200, the newest last.
std::vector<OwnRun> read_own_runs(const std::filesystem::path& root);

// A note dropped while playing. notes/playtests/moments.json, newest first, 200 kept:
// [{"when": 1797700000, "build": 14, "seconds": 12, "x": 0.2, "y": 0.5, "words": "…", "photo": "moment-….png"}]
struct MomentNote {
    std::int64_t when = 0;     // unix seconds
    int build = 0;             // the build's number; 0 when not known
    double seconds = 0;        // into the play
    double x = -1, y = -1;     // 0..1 of the screen; -1 unknown
    std::string words;
    std::string photo;         // a file in notes/playtests/, "" when none
};
std::filesystem::path moment_notes_file(const std::filesystem::path& root);
std::string add_moment_note(const std::filesystem::path& root, const MomentNote& note);
std::vector<MomentNote> read_moment_notes(const std::filesystem::path& root);
// What the crew is told: "While playing build 14, 12 s in, at the left of the screen: <words>. The picture
// of that moment is notes/playtests/<photo>."
std::string moment_note_prompt(const MomentNote& note);

// ---- What the game says while it runs --------------------------------------------------------------------
struct RuntimeError {
    std::string message, source;
    int line = 0;
    int count = 0;             // how many times it was said
};
struct GameRuntime {
    std::vector<RuntimeError> errors;   // in the order first said, 50 at most
    double fps_low = 0, fps_average = 0;   // 0 until measured
    int frames = 0;                     // the frames the measure counted
    std::int64_t load_bytes = 0;        // what the page brought over the wire
    double load_ms = 0;
};
// One line of the game's console. Level "error" or "severe", or a message that begins "Uncaught", is an
// error (the same message from the same place counts up). "stellar:fps <average> <low> [<frames>]" and
// "stellar:load <bytes> <ms>" are the probe's figures and are no errors.
void add_console_line(GameRuntime& runtime, const std::string& level, const std::string& message, const std::string& source, int line);
// "58 fps (low 41) · 1.2 MB · no errors"; a figure not measured is left out.
std::string runtime_line(const GameRuntime& runtime);
// JavaScript for the game's page: two seconds of frames, the page's bytes, then the two stellar: lines.
std::string runtime_probe_js();
// What the crew is told about the first error; "" when there is none.
std::string crash_prompt(const GameRuntime& runtime);

} // namespace stellar
