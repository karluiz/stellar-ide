#pragma once

// The sound map (Nebula, Sound): the moments of a game on one side (jump, land, collect, fall, win) and
// the cue each plays on the other. A moment comes from the map the game keeps (data/sounds.json, or
// assets/audio/map.json) and from the game's code: every place a sound is played, and every moment the
// code has that plays nothing. A moment with no cue reads "silent". The mix sets the cues that play
// together side by side, so the music does not bury the jump. Stellar makes no audio itself.
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace stellar {

struct SoundMoment {
    std::string moment;        // a plain word: "jump", "collect", "music"
    std::string where;         // "src/player.js:42"; "" when only the map file names it
    std::string cue;           // the sound file, from the game's root; "" when no file is known
    std::string key;           // the name the code plays it by; "" when the code plays nothing
    bool exists = false;       // the cue's file is there
    double level_db = 0;       // the gain the map file gives it, in dB
    bool has_level = false;
    // Nothing is heard at this moment: no file and no name the code plays.
    bool silent() const { return cue.empty() && key.empty(); }
};

struct SoundMap {
    std::vector<SoundMoment> moments;   // the map file's first, then the code's, in the order they are met
    int silent = 0;                     // how many of them are silent
};

// The game's code: .js .ts .jsx .tsx .gd .cs .lua .py under the root (not node_modules, build, assets,
// notes and the like), 512 KiB each at most, at most 400, sorted by name.
std::vector<std::filesystem::path> game_code_files(const std::filesystem::path& root);

// The map the game keeps: data/sounds.json, else assets/audio/map.json; data/sounds.json when there is none.
std::filesystem::path sound_map_file(const std::filesystem::path& root);
// The map file and the code, merged: what the file says of a moment wins, the code says where it is.
SoundMap read_sound_map(const std::filesystem::path& root);
// Writes data/sounds.json ({"moments":[{"moment","cue","key","level"}]}), so a person can set a moment's
// cue or level. "" on success, else why not.
std::string write_sound_map(const std::filesystem::path& root, const SoundMap& map);

// ---- The mix ----------------------------------------------------------------------------------------
// A bed is what plays for a long time (music, ambience); an effect plays over it. Each bed makes a group
// with every effect; a game with no bed has one group of its effects. A cue's level is what the caller
// measured of its file (the average, in dB) plus the gain the map gives it.
struct MixLine {
    std::string moment, cue;
    double level_db = 0;       // as heard: measured plus the map's gain
    bool measured = false;     // the caller gave a level for this cue
    bool bed = false;
    bool buried = false;       // an effect less than 3 dB above the bed
    bool hot = false;          // louder than the lock's level
    std::string words;         // "The music buries the jump: 1.0 dB above it, 3 dB wanted"; "" when fine
};
struct MixGroup {
    std::string title;         // "Music against the effects", "Effects"
    std::vector<MixLine> lines;   // the bed first, when there is one
    bool has_bed = false;
    double bed_db = 0;
    int flagged = 0;           // lines that are buried or hot
};
// `levels` maps a cue's place (as SoundMoment::cue) to its measured level. `lock_level_db` is the audio
// lock's level; 0 when the lock says none, and then nothing is hot.
std::vector<MixGroup> sound_mix(const SoundMap& map, const std::map<std::string, double>& levels, double lock_level_db);

// The request for the sound designer, to be sent as "/score sfx …": each silent moment and where it is.
// "" when no moment is silent.
std::string silent_moments_prompt(const SoundMap& map);

} // namespace stellar
