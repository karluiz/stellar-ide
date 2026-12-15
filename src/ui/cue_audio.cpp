#include "cue_audio.hpp"

namespace stellar {

CueAudio::~CueAudio() {
    if (device_ != 0) SDL_CloseAudioDevice(device_);
    if (data_) SDL_FreeWAV(data_);
    if (initialized_) SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

bool CueAudio::load(const std::filesystem::path& path) {
    if (data_) return true;
    if (!initialized_) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return false;
        initialized_ = true;
    }
    return SDL_LoadWAV(path.string().c_str(), &spec_, &data_, &length_) != nullptr;
}

void CueAudio::play() {
    if (!data_) return;
    if (device_ == 0) {
        SDL_AudioSpec spec = spec_;
        spec.callback = nullptr;
        device_ = SDL_OpenAudioDevice(nullptr, 0, &spec, nullptr, 0);
        if (device_ == 0) return;
    }
    SDL_ClearQueuedAudio(device_);
    SDL_QueueAudio(device_, data_, length_);
    SDL_PauseAudioDevice(device_, 0);
}

} // namespace stellar
