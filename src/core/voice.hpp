#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <thread>
#include <filesystem>
#include <string>
#include <vector>

// Voice, through Voxtype (a push-to-talk dictation daemon for Linux): Stellar tells it when to listen
// and when to stop, and takes what it heard from a file instead of letting it type, so the words can
// go to a composer, be read as an order, or be asked of the Captain. Where there is no Voxtype (macOS,
// Windows, a Linux without it) a VoiceEngine hears in its place: Stellar's own speech model.
namespace stellar {

class VoiceEngine;

struct VoiceStatus {
    bool installed = false;   // the voxtype program is on PATH
    bool running = false;     // its daemon answers
    std::string state;        // "idle", "recording", "transcribing" as Voxtype says it, or ""
    std::string version, model, device, backend, key;   // (model, device, backend, key: only from voice_details)
};

// What is known without starting a program: whether Voxtype is there, running, and its state.
VoiceStatus voice_status();
// Voxtype's state alone ("idle", "recording", "transcribing"; "" when it cannot be read): one small file.
std::string voice_state();
// The same with its model, microphone and backend, asked of Voxtype itself (one short program run).
VoiceStatus voice_details();

// What was dictated, as a composer takes it: "barra playtest" and "slash playtest" become "/playtest",
// "arroba src" becomes "@src", and the full stop Voxtype adds to a short phrase stays.
std::string voice_composer_text(const std::string& heard);

struct VoiceCommand {
    std::string name, detail, action;
};
struct VoiceMatch {
    int index = -1;        // the command meant, or -1 when none stands out
    double score = 0.0;    // how well it fits, 0 to 1
    std::string query;     // the words that count, in the commands' language: what a search would take
};
// The command a spoken order means ("abre los ajustes", "next workspace tab"): small words are dropped,
// Spanish ones are read as the English the commands are written in, and a command is meant only when it
// fits well and clearly better than the next.
VoiceMatch voice_match(const std::string& heard, const std::vector<VoiceCommand>& commands);
// Who a dictation is for: it is written where the cursor is unless it opens with "Stellar," (an order)
// or "Capitán," / "Captain," (a question for the Captain). `rest`: the words after the name.
enum class VoiceTo { Text, Stellar, Captain };
VoiceTo voice_addressed(const std::string& heard, std::string& rest);
// An order that closes, removes, sends or stops something is shown first and never done on hearing alone.
bool voice_action_asks(const std::string& action);

// How loud the microphone is, live, while Voxtype records: it publishes about a hundred levels a second
// on a socket for its own display, and Stellar draws the same ones inside the composer.
class VoiceLevels {
public:
    VoiceLevels() = default;
    ~VoiceLevels();
    VoiceLevels(const VoiceLevels&) = delete;
    VoiceLevels& operator=(const VoiceLevels&) = delete;
    // Starts reading (and forgets what was heard before); stop() ends it. Both return at once.
    void start();
    void stop();
    // What the socket sends, in any pieces: records of a number, the lowest and highest sample and dBFS.
    void feed(const char* data, size_t size);
    // The last `count` bars, oldest first, each 0 to 1: the loudest of every `per` levels, cut at the
    // same places each time so a bar does not change once drawn. Silence where nothing was heard yet.
    std::vector<float> bars(size_t count, size_t per) const;

private:
    void read();
    mutable std::mutex mutex_;
    std::vector<float> levels_;      // (the last ones; total_ counts all)
    std::uint64_t total_ = 0;
    std::string partial_;
    std::thread thread_;
    std::atomic<bool> stopping_{false};
    std::atomic<int> socket_{-1};
};

class Voice {
public:
    enum class Phase { Idle, Listening, Writing };
    enum class Heard { Nothing, Text, Silence, Failed };

    // `scratch`: the file Voxtype writes each dictation to (by default one of this process, beside Voxtype's own).
    explicit Voice(std::filesystem::path scratch = {});

    // Hears through `engine` instead of Voxtype (nullptr: Voxtype again). Only while idle.
    void use(VoiceEngine* engine) { if (phase_ == Phase::Idle) engine_ = engine; }
    bool own() const { return engine_ != nullptr; }

    // Starts listening. False with the reason when Voxtype is missing or not running.
    bool start(std::string& error);
    // Stops listening; what was heard comes with a later poll().
    void stop();
    // Stops listening and throws away what was said.
    void cancel();
    Phase phase() const { return phase_; }
    // How long it has been listening, in seconds.
    double seconds() const;
    // To call often while not idle: Text with the words once they are written, Silence when nothing
    // was said, Failed when Voxtype gave nothing back in time.
    Heard poll(std::string& text);

private:
    std::filesystem::path scratch_;
    VoiceEngine* engine_ = nullptr;
    Phase phase_ = Phase::Idle;
    std::int64_t started_ms_ = 0;
    std::chrono::steady_clock::time_point began_{}, stopped_{};
};

// What hears in Voxtype's place. A Voice given one keeps its own phases and clock, and asks the engine
// for the rest: start() false with the reason when it cannot listen, and poll() as Voice::poll, Nothing
// until the words are written (Failed when it could not, with the reason its own to tell).
class VoiceEngine {
public:
    virtual ~VoiceEngine() = default;
    virtual bool start(std::string& error) = 0;
    virtual void stop() = 0;
    virtual void cancel() = 0;
    virtual Voice::Heard poll(std::string& text) = 0;
};

}
