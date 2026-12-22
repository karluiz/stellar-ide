#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// Voice, through Voxtype (a push-to-talk dictation daemon for Linux): Stellar tells it when to listen
// and when to stop, and takes what it heard from a file instead of letting it type, so the words can
// go to a composer, be read as an order, or be asked of the Captain.
namespace stellar {

struct VoiceStatus {
    bool installed = false;   // the voxtype program is on PATH
    bool running = false;     // its daemon answers
    std::string state;        // "idle", "recording", "transcribing" as Voxtype says it, or ""
    std::string version, model, device, backend;   // (model, device, backend: only from voice_details)
};

// What is known without starting a program: whether Voxtype is there, running, and its state.
VoiceStatus voice_status();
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

class Voice {
public:
    enum class Phase { Idle, Listening, Writing };
    enum class Heard { Nothing, Text, Silence, Failed };

    // `scratch`: the file Voxtype writes each dictation to (by default one of this process, beside Voxtype's own).
    explicit Voice(std::filesystem::path scratch = {});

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
    Phase phase_ = Phase::Idle;
    std::int64_t started_ms_ = 0;
    std::chrono::steady_clock::time_point began_{}, stopped_{};
};

}
