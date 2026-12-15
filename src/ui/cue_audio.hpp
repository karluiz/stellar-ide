#pragma once

#include <SDL.h>

#include <filesystem>

namespace stellar {

// A short interface cue (ui/audio/landing.wav, failure.wav), played whole from a queue on its own
// audio device, opened only the first time it plays.
class CueAudio {
public:
    CueAudio() = default;
    ~CueAudio();
    CueAudio(const CueAudio&) = delete;
    CueAudio& operator=(const CueAudio&) = delete;

    bool load(const std::filesystem::path& path);
    void play();

private:
    SDL_AudioDeviceID device_ = 0;
    SDL_AudioSpec spec_{};
    Uint8* data_ = nullptr;
    Uint32 length_ = 0;
    bool initialized_ = false;  // this cue started SDL's audio and ends it
};

} // namespace stellar
