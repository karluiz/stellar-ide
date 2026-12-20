#pragma once

#include <SDL.h>

#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

// The Sound place's player (Nebula): a game's cue heard where it is judged. A WAV is read whole,
// brought to the device's form, and mixed with whatever else plays: a loop twice over so its seam is
// heard, a stinger over the loop it interrupts, the cues of one moment together at their levels.
// Stellar plays what the game has; it makes no audio.
class CuePlayer {
public:
    CuePlayer() = default;
    ~CuePlayer();
    CuePlayer(const CuePlayer&) = delete;
    CuePlayer& operator=(const CuePlayer&) = delete;

    // Stops what plays and plays this file `times` over at `gain` (1 is the file as it is).
    // False, with problem(), when it is not a WAV SDL reads or there is no sound device.
    bool play(const std::filesystem::path& file, int times = 1, float gain = 1.0f);
    // Adds a file over what plays.
    bool over(const std::filesystem::path& file, int times = 1, float gain = 1.0f);
    void stop();
    // Everything stops when the first file ends (a stinger heard over a loop does not leave the loop playing on).
    void end_with_first() { ends_with_first_ = true; }
    bool playing() const { return live_.load() > 0; }
    // Where the first file is in its own length, 0..1 (for the line over its picture), and which pass.
    double progress() const;
    int pass() const { return pass_.load(); }
    const std::filesystem::path& file() const { return file_; }
    const std::string& problem() const { return problem_; }

private:
    struct Voice {
        std::vector<float> samples;   // 48 kHz, two channels, interleaved
        size_t at = 0;
        int left = 0;                 // passes still to play, this one included
        float gain = 1.0f;
    };
    bool open();
    bool read(const std::filesystem::path& file, Voice& voice);
    static void fill(void* user, Uint8* stream, int bytes);

    SDL_AudioDeviceID device_ = 0;
    bool initialized_ = false;
    std::vector<Voice> voices_;       // changed only with the device locked
    std::atomic<int> live_{0};
    std::atomic<size_t> at_{0}, length_{0};
    std::atomic<int> pass_{0};
    std::atomic<bool> ends_with_first_{false};
    std::filesystem::path file_;
    std::string problem_;
};

} // namespace stellar
