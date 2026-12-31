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

#if defined(STELLAR_VOICE_TINY)
#include <nlohmann/json.hpp>
#include <tinyasr.h>
#include <tinylid.h>
#include <zlib.h>
#elif defined(STELLAR_VOICE)
#define STELLAR_VOICE_WHISPER 1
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
// What the ear is made of: each file, where it comes from and its size as it travels. The first is the
// model itself (LocalVoice::model_file); the others are kept beside it.
struct Piece {
    const char* name;
    const char* url;
    double bytes;
    bool packed;   // it travels as .gz and is opened here
};
#ifdef STELLAR_VOICE_TINY
// tinyasr's files are read by the library of the same commit (third_party/tinyasr), so they come from it.
#define STELLAR_TINYASR_FILES "https://raw.githubusercontent.com/dkaraush/tinyasr/c2e03f26442ab2e4b9e14c3919a85eede2f86d84/models/"
constexpr Piece kPieces[] = {
    {"tinyasr-en-es-it-pt.tzf", STELLAR_TINYASR_FILES "en-es-it-pt.tzf.gz", 32201841.0, true},   // the words
    {"tinyasr-silero-vad.onnx", STELLAR_TINYASR_FILES "silero_vad.onnx.gz", 1936861.0, true},    // where there is speech
    {"tinyasr-tinylid.bin", STELLAR_TINYASR_FILES "tinylid.bin.gz", 3878012.0, true},            // which language it is in
};
// The languages a dictation may be in, of those the model writes: the two Stellar is spoken to in.
constexpr const char* kTongues = "es,en";
#else
constexpr Piece kPieces[] = {
    {"ggml-small.bin", "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small.bin", 487601967.0, false},
};
#endif
constexpr const char* kModelName = kPieces[0].name;

// Where a piece is kept: the model where model_file says, the others beside it.
fs::path piece_file(const Piece& piece) {
    const auto model = LocalVoice::model_file();
    return &piece == &kPieces[0] ? model : model.parent_path() / piece.name;
}

#ifdef STELLAR_VOICE_TINY
// Opens a .gz into the file it holds. False when it is cut short or not a .gz at all.
bool unpack(const fs::path& packed, const fs::path& out) {
    gzFile in = gzopen(packed.string().c_str(), "rb");
    if (!in) return false;
    std::ofstream to(out, std::ios::binary | std::ios::trunc);
    std::vector<char> block(1 << 16);
    int count = 0;
    while ((count = gzread(in, block.data(), static_cast<unsigned>(block.size()))) > 0) to.write(block.data(), count);
    const bool whole = count == 0 && gzeof(in);
    const bool closed = gzclose(in) == Z_OK;
    to.close();
    return whole && closed && static_cast<bool>(to);
}

std::vector<unsigned char> bytes_of(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return std::vector<unsigned char>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// The words of an event, "Abre los ajustes": each after a space, but for the ones that join the last.
void add_words(std::string& to, const nlohmann::json& words) {
    if (!words.is_array()) return;
    for (const auto& word : words) {
        if (!word.is_object()) continue;
        const auto text = word.value("text", std::string());
        if (text.empty()) continue;
        if (!to.empty() && !word.value("join", false)) to += ' ';
        to += text;
    }
}

// What a push or the finish of a session says: the words that are final, and the ones still open.
void take_events(const char* said, std::string& final_words, std::string& open_words) {
    if (!said) return;
    const auto events = nlohmann::json::parse(said, nullptr, false);
    if (!events.is_array()) return;
    for (const auto& event : events) {
        if (!event.is_object()) continue;
        const auto type = event.value("type", std::string());
        if (type == "commit") {
            if (event.contains("words")) add_words(final_words, event["words"]);
            open_words.clear();
        } else if (type == "replace") {
            final_words.clear();
            if (event.contains("words")) add_words(final_words, event["words"]);
        } else if (type == "partial") {
            open_words.clear();
            if (event.contains("open")) add_words(open_words, event["open"]);
            if (event.contains("tail")) add_words(open_words, event["tail"]);
        }
    }
}

// A sentence the model takes for cut short ends in "...": a dictation is not left hanging.
std::string whole_sentence(std::string text) {
    while (text.size() >= 3 && text.compare(text.size() - 3, 3, "...") == 0) text.erase(text.size() - 3);
    while (!text.empty() && text.back() == ' ') text.pop_back();
    return text;
}

std::string both(const std::string& final_words, const std::string& open_words) {
    if (final_words.empty() || open_words.empty()) return final_words + open_words;
    return final_words + ' ' + open_words;
}

// The language the first dictation is heard in, before anything was said: the system's, of the two.
std::string first_tongue() {
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* value = std::getenv(name);
        if (!value || !*value) continue;
        return std::strncmp(value, "es", 2) == 0 ? "es" : "en";
    }
    return "en";
}
#endif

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
#ifdef STELLAR_VOICE_WHISPER
    whisper_context* model = nullptr;
#endif
#ifdef STELLAR_VOICE_TINY
    tinyasr_models* ears = nullptr;
    TinylidModel* lid = nullptr;
    std::string tongue;   // the language of the last dictation: the next one starts in it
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

#ifdef STELLAR_VOICE_WHISPER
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

#ifdef STELLAR_VOICE_TINY
    // The language of what was said, of the two: "" when there is no speech in it or it cannot be told.
    std::string which_tongue(const std::vector<float>& said) const {
        if (!lid) return {};
        char code[32] = "";
        float sure = 0.0f;
        if (tinylid_detect(lid, said.data(), said.size(), kTongues, code, sizeof code, &sure) != 1) return {};
        return code;
    }

    // Reads the models. Run without the lock held; false with nothing loaded when the words' model is not read.
    bool load() {
        char why[512] = "";
        const auto words = piece_file(kPieces[0]).string(), speech = piece_file(kPieces[1]).string();
        ears = tinyasr_load_file(words.c_str(), speech.c_str(), why, sizeof why);
        if (!ears) return false;
        tinyasr_set_threads(ears, std::clamp(std::thread::hardware_concurrency() / 2u, 1u, 4u));
        // Without the model that tells the language every dictation is in the first one's: still a dictation.
        const auto model = bytes_of(piece_file(kPieces[2])), detector = bytes_of(piece_file(kPieces[1]));
        lid = tinylid_load(model.data(), model.size());
        if (lid && tinylid_set_vad(lid, detector.data(), detector.size()) != 0) {
            tinylid_free(lid);
            lid = nullptr;
        }
        if (lid) tinylid_set_threads(lid, 2);
        return true;
    }

    // The ear writes as one speaks: each pass hears only what is new, and the words that are final stay.
    // The language is the last dictation's until enough was said to tell: four seconds in, and again at
    // the end, what was said is heard whole, and when it is in the other language it is written again in it.
    void work() {
        std::unique_lock lock(mutex);
        tinyasr_session* live = nullptr;
        int live_of = -1;          // the dictation `live` hears
        size_t fed = 0;            // samples it was given
        bool told = false;         // the language was told once while listening
        std::string lang, final_words, open_words;
        const auto leave = [&] {
            if (live) tinyasr_session_free(live);
            live = nullptr;
            live_of = -1;
        };
        for (;;) {
            wake.wait(lock, [&] {
                if (quit) return true;
                if (state == State::Loading) return true;
                if (state == State::Finishing) return true;
                // Listening: a new pass with every tenth of a second more to hear.
                return state == State::Listening && samples.size() >= (live_of == session ? fed : 0) + kRate / 10;
            });
            if (quit) { leave(); return; }
            const int mine = session;
            if (state == State::Loading) {
                if (!ears) {
                    lock.unlock();
                    const bool read = load();
                    lock.lock();
                    if (session != mine) continue;
                    if (!read) {
                        state = State::Failed;
                        problem = "The speech model could not be read. Download it again.";
                        continue;
                    }
                }
                if (session == mine && state == State::Loading) state = stop_asked ? State::Finishing : State::Listening;
                continue;
            }
            const bool last = state == State::Finishing;
            if (live_of != mine) {
                leave();
                live_of = mine;
                fed = 0;
                told = false;
                final_words.clear();
                open_words.clear();
                lang = tongue.empty() ? first_tongue() : tongue;
            }
            // A turn of a few words keeps the language of the talk: there is too little in it to tell.
            const bool tell = lid && ((last && samples.size() >= static_cast<size_t>(kRate) * 2) ||
                                      (!told && samples.size() >= static_cast<size_t>(kRate) * 4));
            const std::vector<float> fresh(samples.begin() + static_cast<std::ptrdiff_t>(std::min(fed, samples.size())), samples.end());
            const std::vector<float> said = tell || last ? samples : std::vector<float>();
            lock.unlock();
            bool heard = true;
            const auto open_in = [&](const std::string& code) {
                if (live) tinyasr_session_free(live);
                live = tinyasr_session_new(ears, code.c_str(), nullptr, 0, 0, nullptr, 0);
                return live != nullptr;
            };
            if (!live) heard = open_in(lang);
            if (heard && !fresh.empty()) take_events(tinyasr_session_push(live, fresh.data(), fresh.size()), final_words, open_words);
            if (heard && tell) {
                told = true;
                const auto other = which_tongue(said);
                if (!other.empty() && other != lang && open_in(other)) {
                    // In the other language after all: what was said is heard again from its first word.
                    lang = other;
                    final_words.clear();
                    open_words.clear();
                    for (size_t at = 0; at < said.size() && !abort.load(); at += kRate) {
                        take_events(tinyasr_session_push(live, said.data() + at, std::min<size_t>(kRate, said.size() - at)), final_words, open_words);
                    }
                }
            }
            if (heard && last) {
                take_events(tinyasr_session_finish(live), final_words, open_words);
                float peak = 0.0f;
                for (const float s : said) peak = std::max(peak, std::fabs(s));
                if (peak < 0.006f) {   // silence: no words in it
                    final_words.clear();
                    open_words.clear();
                }
            }
            auto words = whole_sentence(both(final_words, open_words));
            lock.lock();
            if (session != mine || abort.load()) continue;
            if (!heard) {
                state = State::Failed;
                problem = "The speech model could not be read. Download it again.";
                leave();
                continue;
            }
            fed += fresh.size();
            text = words;
            heard_until = fed;
            if (last && state == State::Finishing) {
                final_text = std::move(words);
                final_ready = true;
                state = State::Idle;
                samples.clear();
                tongue = lang;
                leave();
            }
        }
    }
#else
    void work() {
#ifdef STELLAR_VOICE_WHISPER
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
#endif
};

LocalVoice::LocalVoice(VoiceLevels* levels) : impl_(std::make_unique<Impl>()) {
    impl_->levels = levels;
#ifdef STELLAR_VOICE_WHISPER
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
#ifdef STELLAR_VOICE_WHISPER
    if (impl_->model) whisper_free(impl_->model);
#endif
#ifdef STELLAR_VOICE_TINY
    if (impl_->lid) tinylid_free(impl_->lid);
    if (impl_->ears) tinyasr_free(impl_->ears);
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

#ifdef STELLAR_VOICE_TINY
const char* LocalVoice::model_name() { return "TinyASR"; }
const char* LocalVoice::model_size() { return "38 MB"; }
#else
const char* LocalVoice::model_name() { return "Whisper small"; }
const char* LocalVoice::model_size() { return "488 MB"; }
#endif

bool LocalVoice::has_model() const {
    for (const auto& piece : kPieces) {
        std::error_code error;
        if (fs::file_size(piece_file(piece), error) < 100000 || error) return false;
    }
    return true;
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
        std::error_code error;
        fs::create_directories(model_file().parent_path(), error);
        double all = 0.0, before = 0.0;
        for (const auto& piece : kPieces) all += piece.bytes;
        bool fetched = true;
        for (const auto& piece : kPieces) {
            const auto file = piece_file(piece);
            if (fs::file_size(file, error) >= 100000 && !error) { before += piece.bytes; continue; }   // (kept from a fetch that stopped later)
            const auto part = fs::path(file.string() + (piece.packed ? ".gz.part" : ".part"));
            std::atomic<bool> done{false};
            std::thread watch([&] {
                while (!done.load()) {
                    std::error_code quiet;
                    const auto size = fs::file_size(part, quiet);
                    if (!quiet) impl->progress = static_cast<float>(std::min(0.99, (before + static_cast<double>(size)) / all));
                    std::this_thread::sleep_for(std::chrono::milliseconds(200));
                }
            });
            // curl is on Linux, macOS and Windows 10 and later. https only, no curlrc, resumes a broken fetch.
            const std::string command = "curl -q --fail --silent --location --proto =https --continue-at - --output " +
                                        quoted(part.string()) + " " + quoted(piece.url);
            fetched = std::system(command.c_str()) == 0;
            done = true;
            watch.join();
            if (fetched && piece.packed) {
#ifdef STELLAR_VOICE_TINY
                const auto opened = fs::path(file.string() + ".part");
                fetched = unpack(part, opened);
                fs::remove(part, error);   // (a .gz that does not open is fetched whole again)
                error.clear();
                if (fetched) fs::rename(opened, file, error);
                else fs::remove(opened, error);
#endif
            } else if (fetched) {
                fs::rename(part, file, error);
            }
            if (!fetched || error) { fetched = false; break; }
            before += piece.bytes;
        }
        std::lock_guard lock(impl->mutex);
        impl->downloading = false;
        if (fetched) impl->progress = 1.0f;
        else impl->problem = "The speech model could not be downloaded. Check the connection and try again.";
    });
}

}  // namespace stellar
