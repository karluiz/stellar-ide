#pragma once

// The music studio (Nebula): a game's cues are the sound files under assets/audio/ (music, stingers,
// ambience, effects). Stellar measures each one (a WAV to the sample; other formats by what the file
// says), holds it to the audio lock (audio-lock.json: key, tempo, instruments, level), and checks what
// the game will meet: a recorded source, the format, clipping, the level, a loop's length in bars, its
// tail and its seam, and a file for every cue the code plays. Stellar makes no audio itself.
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace stellar {

struct AudioLock {
    std::string key;                        // "D minor"
    double tempo = 0;                       // beats a minute; 0 when none is said
    std::vector<std::string> instruments;
    double level = 0;                       // the average level of a cue, in dB (negative); 0 when none is said
    bool known = false;
};
std::filesystem::path audio_lock_file(const std::filesystem::path& root);
AudioLock read_audio_lock(const std::filesystem::path& root);

enum class CueKind { Loop, Stinger, Ambience, Effect };
const char* cue_kind_word(CueKind kind);    // "Loop", "Stinger", "Ambience", "Effect"

struct Cue {
    std::string name;                       // the file's stem
    std::string title;                      // "Marsh theme"
    std::filesystem::path file;
    std::string place;                      // the file, from the workspace's root
    CueKind kind = CueKind::Effect;
    std::uintmax_t bytes = 0;
    bool measured = false;                  // a WAV Stellar read to the sample
    std::string problem;                    // why a WAV could not be read
    int rate = 0, channels = 0, bits = 0;
    std::uint64_t frames = 0;
    double seconds = 0;
    double peak = 0;                        // 0..1
    double level = 0;                       // the average (RMS), in dB; -120 for silence
    std::uint64_t clipped = 0;              // samples at full scale
    double tail_ms = 0;                     // silence at the end
    double lead_ms = 0;                     // and at the start
    double seam = 0;                        // the jump from the last sample to the first, 0..2
    std::vector<std::pair<float, float>> peaks;   // lowest and highest of each slice, for the picture
};

// The sound files under assets/audio, music, sfx, sounds and stingers (and public/assets/…), at most 300.
std::vector<std::filesystem::path> cue_files(const std::filesystem::path& root);
CueKind cue_kind(const std::filesystem::path& place);
// Measures a WAV's bytes into the cue (PCM 8 to 32 bits, or 32-bit float). False, with cue.problem, when they are not one.
bool measure_wav(const std::string& bytes, Cue& cue, int slices = 600);
Cue read_cue(const std::filesystem::path& root, const std::filesystem::path& file);

// What the game's code says about sound: the cue files it names, and those it names that are not there.
struct CuesAsked { std::set<std::string> used; std::vector<std::string> missing; };
CuesAsked cues_asked(const std::filesystem::path& root, const std::vector<Cue>& cues);
// assets/CREDITS.md (or CREDITS.md), lowered; "" when there is none.
std::string read_credits(const std::filesystem::path& root);
// The line of the credits that names a cue; "" when none does.
std::string credit_of(const std::string& credits, const Cue& cue);

struct CueCheck {
    std::string id;            // "source", "format", "clipping", "level", "bars", "tail", "seam", "used"
    bool passes = true;
    std::string title, words;
};
std::vector<CueCheck> check_cue(const Cue& cue, const AudioLock& lock, const std::string& credits, const CuesAsked& asked);
int cue_checks_failing(const std::vector<CueCheck>& checks);
// "12.5 s", "1:04"
std::string cue_length_words(double seconds);

// ---- The skill ------------------------------------------------------------------------------------
const char* score_skill_text();
struct ScoreCommand { const char* name; const char* takes; const char* summary; };
// What /score takes: compose, loop, layer, stinger, sfx, mix, master, critique.
const std::vector<ScoreCommand>& score_commands();
struct ScoreContext {
    std::string cue;           // the open cue's place, "" when none
    std::string measured;      // what Stellar measured of it, in a line
    std::string failing;       // the checks that fail, one a line
    std::string missing;       // files the code plays that are not there, one a line
    std::string skill_file;    // where the workspace keeps the skill, "" for the built-in text
    bool lock = false;         // the game has an audio lock
};
std::string score_command_prompt(const std::string& words, const ScoreContext& context);

} // namespace stellar
