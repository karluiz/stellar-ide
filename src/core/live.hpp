#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// Live: a talk with the agent of a chat. The person speaks (Stellar's dictation writes the words and
// sends them), and the answer is read aloud a sentence at a time while it is still being written. The
// voice is a program beside Stellar (tools/live/voice.py, set up once by tools/live/setup.sh) that
// makes the sound on this computer; only text goes to the agent.
namespace stellar {

// What a piece of an answer sounds like: Markdown marks taken off, a link by its words, a path by
// its file name. "" when nothing in it can be said.
std::string live_for_ear(std::string_view text);

// True when the words read as Spanish and not English (the two languages Live speaks).
bool live_spanish(std::string_view text);

// Cuts an answer into sentences as it streams. Code and tables are never read: each is left out,
// and one sentence says once that it is in the chat.
class LiveCutter {
public:
    std::vector<std::string> feed(std::string_view text);   // the sentences this text completes
    std::vector<std::string> finish();                      // what is left when the answer ends
    void reset();

private:
    std::vector<std::string> cut(bool end);
    void push(std::vector<std::string>& out, std::string_view piece);
    std::string pending_, said_;
    bool in_code_ = false, told_code_ = false, told_table_ = false;
    bool team_ = false;   // the note for the team has begun: nothing after it is for the ear
};

// What the agent is told while a talk is on: it is heard and not read, so it answers for the ear.
std::string live_guide();
// The words the ear should expect in this talk, "Raven, AccessRule, app_live.cpp": the names given (the
// project, its agents), then the names found in what was said last, newest first (identifiers, files,
// anything in `code` marks). At most `limit` of them: the recogniser takes a short list.
std::string live_vocabulary(const std::vector<std::string>& names, const std::vector<std::string>& texts, size_t limit = 40);

struct LiveEvent {
    // Ears: it can hear (id 1) or cannot (id 0, text says why). Voice: someone began to speak (id 1) or
    // stopped (id 0). Hearing: the words so far. Heard: what was said ("" when it was not speech).
    // Mic: the system has the microphone muted (id 1) or no longer has (id 0).
    enum class Kind { Ready, Speaking, Spoken, Stopped, Error, Gone, Ears, Voice, Hearing, Heard, Mic };
    Kind kind = Kind::Error;
    int id = 0;
    std::string text;   // Ready: "gpu" or "cpu"; Error: what went wrong; Hearing, Heard: the words
    std::string language;   // Heard: "es", "en", ...
};

// The voice program, started for the talk and told what to say.
class Speaker {
public:
    Speaker();
    ~Speaker();
    Speaker(const Speaker&) = delete;
    Speaker& operator=(const Speaker&) = delete;

    // The program Stellar starts: $STELLAR_LIVE_VOICE, or "voice" in Stellar's own live folder.
    static std::filesystem::path program();
    static bool installed();

    bool start(std::string& error);
    void say(int id, const std::string& text, const std::string& language = "");
    void hush();    // stop the voice now and forget what was waiting
    // Open or close the microphone. barge: hear while the voice speaks too (headphones), so that
    // speaking stops it. silence: the seconds of quiet that end a turn.
    // barge -1: decided from where the sound goes (headphones or a headset: yes).
    void listen(bool on, int barge = -1, double silence = 0.6);
    void words(const std::string& vocabulary);   // what the ear should expect (live_vocabulary)
    void unmute();   // take the system's own mute off the microphone
    void chime(const std::string& name);   // "ready": the talk can begin
    // quit, with the sound that ends a talk first; it does not wait for the program to leave.
    void part();
    void quit();
    bool running() const;
    std::vector<LiveEvent> poll();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    void send(const std::string& line);
};

} // namespace stellar
