// Live: a talk with the chat in view. The person speaks with the dictation key (hold it, or tap to
// begin and tap to end): the words are written into the composer and sent at once. The answer is
// read aloud a sentence at a time while it is still being written, by Stellar's voice (a program
// beside Stellar, src/core/live.hpp). Speaking again, sending, or Esc stops the voice; the answer
// stays whole in the chat. What is not built yet: hearing without a key, and speaking over the voice.
#include "app.hpp"

#include <algorithm>

namespace stellar {

namespace {
std::string clock_text(std::chrono::steady_clock::duration time) {
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(time).count();
    char text[16];
    std::snprintf(text, sizeof(text), "%02d:%02d", static_cast<int>(seconds / 60), static_cast<int>(seconds % 60));
    return text;
}
} // namespace

bool App::live_action(Rid, const std::string& name) {
    if (name == "live.toggle") {
        if (live_on_) live_end();
        else live_begin();
        return true;
    }
    if (name == "live.hush") {
        live_hush();
        return true;
    }
    return false;
}

void App::live_begin() {
    if (live_on_) return;
    if (!Speaker::installed()) {
        // The voice is set up once, outside Stellar: the script that does it is shipped with it.
        // (shipped beside the interface's own files; in a source tree it is under tools/)
        std::filesystem::path setup;
        for (const auto& place : {ui_dir().parent_path() / "live" / "setup.sh", ui_dir().parent_path() / "tools" / "live" / "setup.sh"})
            if (setup.empty() && std::filesystem::exists(place)) setup = place;
        const auto command = "sh " + (setup.empty() ? std::string("tools/live/setup.sh") : setup.string());
        set_status("Live needs Stellar's voice · set it up once in a terminal: " + command);
        return voice_say(3, "Live needs Stellar's voice", "Set it up once in a terminal: " + command, 12.0);
    }
    std::string error;
    if (!live_speaker_.start(error)) {
        set_status("Live could not start · " + error);
        return;
    }
    live_on_ = true;
    live_ready_ = false;
    live_started_ = std::chrono::steady_clock::now();
    live_thread_ = current_thread_id_;
    live_cutter_.reset();
    live_lines_.clear();
    live_fed_ = 0;
    live_speaking_ = live_waiting_ = 0;
    live_quiet_ = false;
    live_painted_.clear();
    set_active_view(id("center.tabs"), 0);
    Rwidget_focus(id("composer"));
    set_status("Live · " + voice_key_text("voice.dictate") + " to talk · the answers are read aloud");
    refresh_live();
}

void App::live_end(const std::string& why) {
    if (!live_on_) return;
    live_on_ = false;
    live_speaker_.quit();
    live_lines_.clear();
    live_speaking_ = live_waiting_ = 0;
    set_status(why.empty() ? "The talk ended · the chat stays as it is" : why);
    refresh_live();
}

// The voice stops now, and what it had not said yet is dropped: it stays in the chat to be read.
void App::live_hush() {
    if (!live_on_) return;
    if (live_speaking_ != 0 || !live_lines_.empty()) live_speaker_.hush();
    live_lines_.clear();
    live_speaking_ = live_waiting_ = 0;
    live_cutter_.reset();
    live_quiet_ = true;   // (the rest of the answer in hand is not read: the next message is)
    refresh_live();
}

void App::live_say(std::vector<std::string> sentences) {
    for (auto& sentence : sentences) {
        // The language of the talk is the language of its last full sentence: a short one keeps it.
        if (sentence.size() > 24 || live_tongue_.empty()) live_tongue_ = live_spanish(sentence) ? "es" : "en";
        const int number = ++live_next_;
        live_speaker_.say(number, sentence, live_tongue_);
        live_lines_[number] = std::move(sentence);
    }
    live_waiting_ = static_cast<int>(live_lines_.size());
}

// The answer as the chat shows it. Only what is new since the last call is cut into sentences.
void App::live_answer(const std::string& shown, bool whole) {
    if (!live_on_) return;
    if (live_quiet_) {
        live_fed_ = whole ? 0 : shown.size();
        return;
    }
    if (shown.size() < live_fed_) live_fed_ = shown.size();
    auto sentences = live_cutter_.feed(std::string_view(shown).substr(live_fed_));
    live_fed_ = shown.size();
    if (whole) {
        for (auto& last : live_cutter_.finish()) sentences.push_back(std::move(last));
        live_cutter_.reset();
        live_fed_ = 0;
    }
    if (!sentences.empty()) live_say(std::move(sentences));
    refresh_live();
}

bool App::live_key(const REvent* event) {
    // Esc quiets the voice, and only when it is speaking: otherwise the key is someone else's.
    if (!live_on_ || event->key != R_KEY_ESCAPE || (live_speaking_ == 0 && live_lines_.empty())) return false;
    live_hush();
    return true;
}

void App::pump_live() {
    if (!live_on_) return;
    for (const auto& event : live_speaker_.poll()) {
        switch (event.kind) {
        case LiveEvent::Kind::Ready:
            live_ready_ = true;
            live_device_ = event.text;
            break;
        case LiveEvent::Kind::Speaking:
            if (live_lines_.count(event.id)) live_speaking_ = event.id;
            break;
        case LiveEvent::Kind::Spoken:
            live_lines_.erase(event.id);
            if (live_speaking_ == event.id) live_speaking_ = 0;
            break;
        case LiveEvent::Kind::Stopped:
            break;
        case LiveEvent::Kind::Error:
            if (event.id != 0) live_lines_.erase(event.id);
            else return live_end("Live ended · the voice could not start: " + event.text);
            break;
        case LiveEvent::Kind::Gone:
            return live_end("Live ended · the voice stopped");
        }
    }
    // The talk follows the chat in view: another chat's answer is not read over this one.
    // (A new chat has no name until its first message: getting one is not a change of chat.)
    if (current_thread_id_ != live_thread_) {
        const bool moved = !live_thread_.empty();
        live_thread_ = current_thread_id_;
        if (moved) live_hush();
    }
    refresh_live();
}

void App::refresh_live() {
    const auto bar = id("live.bar");
    if ((Rwidget_get_visibility(bar) == R_VISIBLE) != live_on_) Rwidget_set_visibility(bar, live_on_ ? R_VISIBLE : R_COLLAPSED);
    Rimage_set_tint_role(id("live.toggle.icon"), live_on_ ? R_COLOR_ACCENT : R_COLOR_TEXT, 1.0f);
    if (!live_on_) {
        live_painted_.clear();
        return;
    }
    // One of: speaking (the sentence shown), listening, thinking (a run works and nothing is said yet), ready.
    const bool listening = voice_.phase() == Voice::Phase::Listening;
    const bool speaking = live_speaking_ != 0 || !live_lines_.empty();
    const bool working = lead_process_ && lead_process_->running();
    std::string state, words;
    int tone = 0;   // 0 quiet, 1 the person, 2 the voice, 3 waiting
    if (!live_ready_) state = "Getting the voice ready", tone = 3;
    else if (listening) state = "Listening", tone = 1, words = "let go, or press the key again, and it is sent";
    else if (speaking) {
        state = "Speaking", tone = 2;
        const auto line = live_lines_.find(live_speaking_ != 0 ? live_speaking_ : live_lines_.begin()->first);
        if (line != live_lines_.end()) words = line->second;
    } else if (working) state = "Working", tone = 3, words = "it speaks when it has something to say";
    else state = "Live", words = voice_key_text("voice.dictate") + " to talk · what you type is answered aloud too";
    const auto painted = state + "\n" + words + "\n" + clock_text(std::chrono::steady_clock::now() - live_started_);
    if (painted == live_painted_) return;
    live_painted_ = painted;
    Rlabel_set_text(id("live.state"), (state + " · " + clock_text(std::chrono::steady_clock::now() - live_started_)).c_str());
    Rlabel_set_text(id("live.words"), words.c_str());
    Rwidget_set_color_role(id("live.dot"), R_COLOR_PANEL, tone == 1 ? R_COLOR_SUCCESS : tone == 2 ? R_COLOR_ACCENT : tone == 3 ? R_COLOR_WARNING : R_COLOR_TEXT, tone == 0 ? 0.4f : 1.0f);
    Rwidget_set_visibility(id("live.hush"), speaking ? R_VISIBLE : R_COLLAPSED);
}

} // namespace stellar
