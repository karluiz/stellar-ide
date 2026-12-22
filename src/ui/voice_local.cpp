#include "voice_local.hpp"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

#ifdef STELLAR_VOICE
#include <whisper.h>
#if __has_include(<ggml-backend.h>)
#include <ggml-backend.h>
#define STELLAR_VOICE_BACKENDS 1
#endif
#endif

namespace stellar {

namespace fs = std::filesystem;

namespace {

constexpr int kRate = 16000;
constexpr const char* kModelName = "ggml-small.bin";
constexpr const char* kModelUrl = "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small.bin";
constexpr double kModelBytes = 487601967.0;

// What the model writes when nobody spoke: a note in brackets or parentheses, or stars around one.
std::string spoken(std::string text) {
    std::string out;
    int depth = 0;
    for (const char c : text) {
        if (c == '[' || c == '(') { ++depth; continue; }
        if (c == ']' || c == ')') { depth = std::max(0, depth - 1); continue; }
        if (depth > 0 || c == '*') continue;
        if (c == '\n' || c == '\r' || c == '\t') { out += ' '; continue; }
        out += c;
    }
    std::string tidy;
    for (const char c : out) {
        if (c == ' ' && (tidy.empty() || tidy.back() == ' ')) continue;
        tidy += c;
    }
    while (!tidy.empty() && tidy.back() == ' ') tidy.pop_back();
    return tidy;
}

std::string quoted(const std::string& text) {
#ifdef _WIN32
    return "\"" + text + "\"";
#else
    std::string out = "'";
    for (const char c : text) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return out + "'";
#endif
}

enum class State { Idle, Loading, Listening, Finishing, Failed };

}  // namespace

struct LocalVoice::Impl {
    VoiceLevels* levels = nullptr;
    std::mutex mutex;
    std::condition_variable wake;
    std::thread worker, fetcher, feeder;
    bool quit = false;

    State state = State::Idle;
    std::string problem;
    std::vector<float> samples;       // everything said since start, 16 kHz mono
    float level_low = 0.0f, level_high = 0.0f, loudest = 0.0f;
    int level_filled = 0;
    std::uint32_t level_number = 0;
    bool downloading = false;
    std::string text;                 // the latest pass
    size_t heard_until = 0;           // samples the latest pass covered
    bool stop_asked = false;
    bool final_ready = false;
    std::string final_text;
    std::atomic<bool> abort{false};
    std::atomic<float> progress{0.0f};
    int session = 0;

    SDL_AudioDeviceID device = 0;
#ifdef STELLAR_VOICE
    whisper_context* model = nullptr;
#endif

    // The recording device calls this from its own thread.
    void take(const float* data, int count) {
        std::lock_guard lock(mutex);
        if (state != State::Listening && state != State::Loading) return;
        samples.insert(samples.end(), data, data + count);
        // The wave: the lowest and highest sample of every hundredth of a second, as Voxtype sends them.
        for (int i = 0; i < count; ++i) {
            level_low = std::min(level_low, data[i]);
            level_high = std::max(level_high, data[i]);
            loudest = std::max(loudest, std::fabs(data[i]));
            if (++level_filled < kRate / 100) continue;
            char record[16] = {};
            std::memcpy(record, &level_number, 4);
            std::memcpy(record + 4, &level_low, 4);
            std::memcpy(record + 8, &level_high, 4);
            if (levels) levels->feed(record, sizeof record);
            ++level_number;
            level_low = level_high = 0.0f;
            level_filled = 0;
        }
        wake.notify_all();
    }

    static void recorded(void* user, Uint8* stream, int bytes) {
        static_cast<Impl*>(user)->take(reinterpret_cast<const float*>(stream), bytes / static_cast<int>(sizeof(float)));
    }

    void close_device() {
        if (device != 0) { SDL_CloseAudioDevice(device); device = 0; }
        if (feeder.joinable()) feeder.join();
    }

    bool open_device(std::string& why) {
        // A recording on disk stands in for the microphone (raw 32-bit float, 16 kHz, mono): how the
        // tests and the captures speak. It is fed at once: their clock is not the wall's.
        if (const char* file = std::getenv("STELLAR_VOICE_FILE"); file && *file) {
            std::ifstream in(file, std::ios::binary);
            std::vector<float> said;
            float chunk[512];
            while (in.read(reinterpret_cast<char*>(chunk), sizeof(chunk)) || in.gcount() > 0) {
                said.insert(said.end(), chunk, chunk + in.gcount() / static_cast<std::streamsize>(sizeof(float)));
                if (!in) break;
            }
            if (said.empty()) { why = "The recording to listen to is empty"; return false; }
            const int mine = session;
            feeder = std::thread([this, said = std::move(said), mine] {
                for (size_t at = 0; at < said.size(); at += 512) {
                    {
                        std::lock_guard lock(mutex);
                        if (quit || session != mine || (state != State::Listening && state != State::Loading)) return;
                    }
                    take(said.data() + at, static_cast<int>(std::min<size_t>(512, said.size() - at)));
                    std::this_thread::sleep_for(std::chrono::microseconds(200));
                }
            });
            return true;
        }
        if (SDL_WasInit(SDL_INIT_AUDIO) == 0 && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            why = "No sound on this computer";
            return false;
        }
        SDL_AudioSpec want{}, have{};
        want.freq = kRate;
        want.format = AUDIO_F32SYS;
        want.channels = 1;
        want.samples = 512;
        want.callback = &Impl::recorded;
        want.userdata = this;
        device = SDL_OpenAudioDevice(nullptr, 1, &want, &have, 0);
        if (device == 0) {
            why = "No microphone answered. Allow the microphone for Stellar in the system's privacy settings.";
            return false;
        }
        SDL_PauseAudioDevice(device, 0);
        return true;
    }

#ifdef STELLAR_VOICE
    // One pass over what was said. Run without the lock held.
    std::string understand(const std::vector<float>& said) {
        float peak = 0.0f;
        for (const float s : said) peak = std::max(peak, std::fabs(s));
        if (peak < 0.006f) return {};   // silence: the model would invent a sentence for it
        auto params = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
        params.print_progress = false;
        params.print_realtime = false;
        params.print_special = false;
        params.print_timestamps = false;
        params.no_timestamps = true;
        params.no_context = true;
        params.suppress_blank = true;
        params.suppress_nst = true;
        params.translate = false;
        params.language = "auto";
        params.n_threads = static_cast<int>(std::clamp(std::thread::hardware_concurrency() / 2u, 2u, 8u));
        params.abort_callback = [](void* user) { return static_cast<Impl*>(user)->abort.load(); };
        params.abort_callback_user_data = this;
        // Under a second the model hears nothing: it wants a little quiet around the words.
        std::vector<float> padded = said;
        if (padded.size() < static_cast<size_t>(kRate) * 5 / 4) padded.resize(static_cast<size_t>(kRate) * 5 / 4, 0.0f);
        if (whisper_full(model, params, padded.data(), static_cast<int>(padded.size())) != 0) return {};
        std::string all;
        for (int i = 0, n = whisper_full_n_segments(model); i < n; ++i) all += whisper_full_get_segment_text(model, i);
        return spoken(all);
    }
#endif

    void work() {
#ifdef STELLAR_VOICE
        std::unique_lock lock(mutex);
        for (;;) {
            wake.wait(lock, [this] {
                if (quit) return true;
                if (state == State::Loading) return true;
                if (state == State::Finishing) return true;
                // Listening: a new pass once there is over half a second more to hear.
                return state == State::Listening && samples.size() >= heard_until + kRate * 6 / 10 && samples.size() >= static_cast<size_t>(kRate) * 7 / 10;
            });
            if (quit) return;
            const int mine = session;
            if (state == State::Loading) {
                if (!model) {
                    const auto file = LocalVoice::model_file().string();
                    lock.unlock();
#ifdef STELLAR_VOICE_BACKENDS
                    // Where the model's backends are libraries of their own (Metal, Vulkan, CUDA, the
                    // processor's), they are found once before the first model is read.
                    static std::once_flag backends;
                    std::call_once(backends, [] { ggml_backend_load_all(); });
#endif
                    auto options = whisper_context_default_params();
                    options.use_gpu = true;
                    auto* loaded = whisper_init_from_file_with_params(file.c_str(), options);
                    lock.lock();
                    model = loaded;
                    if (session != mine) continue;
                    if (!model) {
                        state = State::Failed;
                        problem = "The speech model could not be read. Download it again.";
                        continue;
                    }
                }
                if (session == mine && state == State::Loading) state = stop_asked ? State::Finishing : State::Listening;
                continue;
            }
            const bool last = state == State::Finishing;
            auto said = samples;
            lock.unlock();
            auto words = understand(said);
            lock.lock();
            if (session != mine || abort.load()) continue;
            text = words;
            heard_until = said.size();
            if (last && state == State::Finishing) {
                final_text = std::move(words);
                final_ready = true;
                state = State::Idle;
                samples.clear();
            }
        }
#endif
    }
};

LocalVoice::LocalVoice(VoiceLevels* levels) : impl_(std::make_unique<Impl>()) {
    impl_->levels = levels;
#ifdef STELLAR_VOICE
    whisper_log_set([](ggml_log_level, const char*, void*) {}, nullptr);
#endif
    impl_->worker = std::thread([impl = impl_.get()] { impl->work(); });
}

LocalVoice::~LocalVoice() {
    impl_->abort = true;
    {
        std::lock_guard lock(impl_->mutex);
        impl_->quit = true;
        impl_->state = State::Idle;
    }
    impl_->wake.notify_all();
    impl_->close_device();
    if (impl_->worker.joinable()) impl_->worker.join();
    if (impl_->fetcher.joinable()) impl_->fetcher.join();
#ifdef STELLAR_VOICE
    if (impl_->model) whisper_free(impl_->model);
#endif
}

bool LocalVoice::built_in() {
#ifdef STELLAR_VOICE
    return true;
#else
    return false;
#endif
}

fs::path LocalVoice::model_file() {
    if (const char* file = std::getenv("STELLAR_VOICE_MODEL"); file && *file) return file;
    fs::path root;
    if (const char* config = std::getenv("XDG_CONFIG_HOME"); config && *config) root = fs::path(config) / "stellar";
    else if (const char* data = std::getenv("APPDATA"); data && *data) root = fs::path(data) / "stellar";
    else if (const char* home = std::getenv("HOME"); home && *home) root = fs::path(home) / ".config" / "stellar";
    return root / "models" / kModelName;
}

const char* LocalVoice::model_name() { return "Whisper small"; }
const char* LocalVoice::model_size() { return "488 MB"; }

bool LocalVoice::has_model() const {
    std::error_code error;
    return fs::file_size(model_file(), error) > 1000000 && !error;
}

bool LocalVoice::downloading() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->downloading;
}

float LocalVoice::progress() const { return impl_->progress.load(); }

std::string LocalVoice::problem() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->problem;
}

std::string LocalVoice::so_far() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->state == State::Listening || impl_->state == State::Loading || impl_->state == State::Finishing ? impl_->text : std::string();
}

bool LocalVoice::start(std::string& error) {
    impl_->close_device();
    std::unique_lock lock(impl_->mutex);
    ++impl_->session;
    impl_->abort = false;
    impl_->samples.clear();
    impl_->text.clear();
    impl_->final_text.clear();
    impl_->final_ready = false;
    impl_->heard_until = 0;
    impl_->stop_asked = false;
    impl_->problem.clear();
    impl_->level_low = impl_->level_high = impl_->loudest = 0.0f;
    impl_->level_filled = 0;
    impl_->level_number = 0;
    impl_->state = State::Idle;
    if (!built_in()) {
        error = "This build of Stellar cannot hear by itself, and Voxtype was not found.";
        return false;
    }
    if (!has_model()) {
        error = "Voice needs its speech model first: see Settings, Voice.";
        return false;
    }
    // The microphone opens at once, while the model is read: the first words are not lost.
    impl_->state = State::Loading;
    lock.unlock();
    const bool open = impl_->open_device(error);
    lock.lock();
    if (!open) {
        impl_->state = State::Idle;
        return false;
    }
    impl_->wake.notify_all();
    return true;
}

void LocalVoice::stop() {
    {
        std::lock_guard lock(impl_->mutex);
        if (impl_->state == State::Loading) impl_->stop_asked = true;
        else if (impl_->state == State::Listening) impl_->state = State::Finishing;
        else return;
    }
    impl_->close_device();
    impl_->wake.notify_all();
}

void LocalVoice::cancel() {
    impl_->abort = true;
    {
        std::lock_guard lock(impl_->mutex);
        ++impl_->session;
        impl_->state = State::Idle;
        impl_->samples.clear();
        impl_->text.clear();
        impl_->final_ready = false;
    }
    impl_->close_device();
    impl_->wake.notify_all();
}

Voice::Heard LocalVoice::poll(std::string& text) {
    std::lock_guard lock(impl_->mutex);
    if (impl_->state == State::Failed) {
        impl_->state = State::Idle;
        return Voice::Heard::Failed;
    }
    if (!impl_->final_ready) return Voice::Heard::Nothing;
    impl_->final_ready = false;
    text = std::move(impl_->final_text);
    impl_->text.clear();
    if (!text.empty()) return Voice::Heard::Text;
    // Not one sample above nothing in over half a second is no quiet room: the system keeps the
    // microphone from Stellar, and gives silence in its place.
    if (impl_->loudest <= 0.0f && impl_->level_number > 60) {
#ifdef __APPLE__
        impl_->problem = "The microphone gave nothing. Allow it in System Settings, Privacy & Security, Microphone (for Stellar, or the terminal it was started from).";
#else
        impl_->problem = "The microphone gave nothing. Allow it for Stellar in the system's privacy settings.";
#endif
        return Voice::Heard::Failed;
    }
    return Voice::Heard::Silence;
}

void LocalVoice::rehearse(bool until_written) {
    const char* file = std::getenv("STELLAR_VOICE_FILE");
    if (!file || !*file) return;
    for (int i = 0; i < 600; ++i) {
        {
            std::lock_guard lock(impl_->mutex);
            const bool working = impl_->state == State::Loading || impl_->state == State::Listening || impl_->state == State::Finishing;
            if (!working) return;
            if (!until_written && !impl_->text.empty() && impl_->heard_until == impl_->samples.size()) return;   // (the whole recording, understood)
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

void LocalVoice::download() {
    {
        std::lock_guard lock(impl_->mutex);
        if (impl_->downloading) return;
        impl_->downloading = true;
        impl_->progress = 0.0f;
        impl_->problem.clear();
    }
    if (impl_->fetcher.joinable()) impl_->fetcher.join();
    impl_->fetcher = std::thread([impl = impl_.get()] {
        const auto file = model_file();
        const auto part = fs::path(file.string() + ".part");
        std::error_code error;
        fs::create_directories(file.parent_path(), error);
        std::atomic<bool> done{false};
        std::thread watch([&] {
            while (!done.load()) {
                std::error_code quiet;
                const auto size = fs::file_size(part, quiet);
                if (!quiet) impl->progress = static_cast<float>(std::min(0.99, static_cast<double>(size) / kModelBytes));
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }
        });
        // curl is on Linux, macOS and Windows 10 and later. https only, no curlrc, resumes a broken fetch.
        const std::string command = "curl -q --fail --silent --location --proto =https --continue-at - --output " +
                                    quoted(part.string()) + " " + quoted(kModelUrl);
        const int result = std::system(command.c_str());
        done = true;
        watch.join();
        if (result == 0) fs::rename(part, file, error);
        std::lock_guard lock(impl->mutex);
        impl->downloading = false;
        if (result == 0 && !error) impl->progress = 1.0f;
        else impl->problem = "The speech model could not be downloaded. Check the connection and try again.";
    });
}

}  // namespace stellar
