#include "cue_player.hpp"

#include <algorithm>
#include <cstring>

namespace stellar {

namespace {
constexpr int kRate = 48000;
constexpr int kChannels = 2;
} // namespace

CuePlayer::~CuePlayer() {
    if (device_ != 0) SDL_CloseAudioDevice(device_);
    if (initialized_) SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

bool CuePlayer::open() {
    if (device_ != 0) return true;
    if (!initialized_) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { problem_ = "No sound device on this computer"; return false; }
        initialized_ = true;
    }
    SDL_AudioSpec want{};
    want.freq = kRate;
    want.format = AUDIO_F32SYS;
    want.channels = kChannels;
    want.samples = 1024;
    want.callback = &CuePlayer::fill;
    want.userdata = this;
    device_ = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
    if (device_ == 0) { problem_ = "No sound device on this computer"; return false; }
    return true;
}

bool CuePlayer::read(const std::filesystem::path& file, Voice& voice) {
    SDL_AudioSpec spec{};
    Uint8* data = nullptr;
    Uint32 length = 0;
    if (!SDL_LoadWAV(file.string().c_str(), &spec, &data, &length)) {
        problem_ = file.extension() == ".wav" ? "This WAV could not be read" : "Stellar plays WAV files here: Open hands this one to your own player";
        return false;
    }
    SDL_AudioCVT convert;
    if (SDL_BuildAudioCVT(&convert, spec.format, spec.channels, spec.freq, AUDIO_F32SYS, kChannels, kRate) < 0) {
        SDL_FreeWAV(data);
        problem_ = "This WAV could not be brought to the sound device's form";
        return false;
    }
    std::vector<Uint8> buffer(static_cast<size_t>(length) * static_cast<size_t>(std::max(1, convert.len_mult)));
    std::memcpy(buffer.data(), data, length);
    SDL_FreeWAV(data);
    size_t bytes = length;
    if (convert.needed) {
        convert.buf = buffer.data();
        convert.len = static_cast<int>(length);
        if (SDL_ConvertAudio(&convert) != 0) { problem_ = "This WAV could not be brought to the sound device's form"; return false; }
        bytes = static_cast<size_t>(convert.len_cvt);
    }
    voice.samples.resize(bytes / sizeof(float));
    std::memcpy(voice.samples.data(), buffer.data(), voice.samples.size() * sizeof(float));
    if (voice.samples.size() < kChannels) { problem_ = "This cue is empty"; return false; }
    return true;
}

bool CuePlayer::play(const std::filesystem::path& file, int times, float gain) {
    stop();
    if (!over(file, times, gain)) return false;
    file_ = file;
    return true;
}

bool CuePlayer::over(const std::filesystem::path& file, int times, float gain) {
    problem_.clear();
    Voice voice;
    if (!read(file, voice) || !open()) return false;
    voice.left = std::max(1, times);
    voice.gain = std::clamp(gain, 0.0f, 4.0f);
    SDL_LockAudioDevice(device_);
    if (voices_.empty()) length_ = voice.samples.size(), at_ = 0, pass_ = 0;
    voices_.push_back(std::move(voice));
    live_ = static_cast<int>(voices_.size());
    SDL_UnlockAudioDevice(device_);
    SDL_PauseAudioDevice(device_, 0);
    return true;
}

void CuePlayer::stop() {
    if (device_ == 0) return;
    SDL_LockAudioDevice(device_);
    voices_.clear();
    ends_with_first_ = false;
    live_ = 0;
    at_ = 0;
    SDL_UnlockAudioDevice(device_);
    SDL_PauseAudioDevice(device_, 1);
    file_.clear();
}

double CuePlayer::progress() const {
    const auto length = length_.load();
    return length ? static_cast<double>(at_.load()) / static_cast<double>(length) : 0.0;
}

// On SDL's audio thread, with the device locked.
void CuePlayer::fill(void* user, Uint8* stream, int bytes) {
    auto& player = *static_cast<CuePlayer*>(user);
    auto* out = reinterpret_cast<float*>(stream);
    const size_t count = static_cast<size_t>(bytes) / sizeof(float);
    std::fill(out, out + count, 0.0f);
    int passes = player.pass_.load();
    for (size_t v = 0; v < player.voices_.size(); ++v) {
        auto& voice = player.voices_[v];
        for (size_t i = 0; i < count && voice.left > 0; ++i) {
            out[i] += voice.samples[voice.at] * voice.gain;
            if (++voice.at >= voice.samples.size()) {
                voice.at = 0;
                --voice.left;
                if (v == 0) ++passes;
            }
        }
    }
    for (size_t i = 0; i < count; ++i) out[i] = std::clamp(out[i], -1.0f, 1.0f);
    if (!player.voices_.empty()) player.at_ = player.voices_.front().left > 0 ? player.voices_.front().at : 0;
    player.pass_ = passes;
    if (player.ends_with_first_ && !player.voices_.empty() && player.voices_.front().left <= 0)
        for (auto& voice : player.voices_) voice.left = 0;
    int live = 0;
    for (const auto& voice : player.voices_) live += voice.left > 0;
    player.live_ = live;
}

} // namespace stellar
