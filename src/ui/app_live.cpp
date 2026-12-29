// Live: a talk with the chat in view, in the chat itself. The wave button in the composer turns
// while the voice and the ear get ready; a rising sound says they are, and the composer becomes the
// conversation: its line says whose turn it is and writes what is heard, its buttons give way to a
// microphone (mute) and End, and a light rises behind it, green while you speak, in the accent
// while the voice does, amber while the agent works. The answer is read aloud a sentence at a time
// while it is still being written, by Stellar's voice (a program beside Stellar, src/core/live.hpp).
// Speaking again, sending, or Esc stops the voice; the answer stays whole in the chat.
#include "app.hpp"
#include "../core/automata.hpp"

#include <algorithm>
#include <cmath>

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
    if (name == "live.hold" && live_on_ && live_ears_ && live_shut_) {
        // The system's own switch had it off: the button opens it, and the talk hears again.
        live_speaker_.unmute();
        live_hold_ = false;
        live_listen();
        set_status("Opening your microphone");
        return true;
    }
    if (name == "live.hold" && live_on_ && live_ears_) {
        live_hold_ = !live_hold_;
        live_voice_ = false;
        live_hearing_.clear();
        live_listen();
        set_status(live_hold_ ? "Your microphone is muted · the talk is kept" : "");
        refresh_live();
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
    // The voice's program is a copy made when it was set up: a newer one shipped with this Stellar
    // takes its place, so a fix to it needs no second setup.
    if (const char* own = std::getenv("STELLAR_LIVE_VOICE"); !own || !*own) {
        std::error_code failed;
        const auto kept = Speaker::program().parent_path() / "voice.py";
        for (const auto& shipped : {ui_dir().parent_path() / "live" / "voice.py", ui_dir().parent_path() / "tools" / "live" / "voice.py"}) {
            if (!std::filesystem::exists(shipped, failed) || !std::filesystem::exists(kept, failed)) continue;
            if (read_file(shipped) != read_file(kept)) std::filesystem::copy_file(shipped, kept, std::filesystem::copy_options::overwrite_existing, failed);
            break;
        }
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
    live_ears_ = live_hold_ = live_voice_ = live_shut_ = false;
    live_glow_ = 0.0f;
    live_line_.clear();
    live_hearing_.clear();
    live_ear_note_.clear();
    live_painted_.clear();
    if (live_to_.empty()) {   // (a talk with an automaton stays where it was begun)
        set_active_view(id("center.tabs"), 0);
        Rwidget_focus(id("composer"));
    }
    live_connected_ = false;
    set_status("");
    refresh_live();
}

void App::live_end(const std::string& why) {
    if (!live_on_) return;
    live_on_ = false;
    live_to_.clear();
    live_to_name_.clear();
    automata_shown_.clear();
    automaton_talk_shown_.clear();
    live_speaker_.part();   // (with the sound that ends a talk)
    live_lines_.clear();
    live_speaking_ = live_waiting_ = 0;
    set_status(why);
    refresh_live();
    question_mark_.clear();   // the question card, kept out of the talk, may be due again
    // The composer's line is its own again (refresh_send_button writes it only when the run's state changes).
    Rtext_editor_set_placeholder(id("composer"), !harness_plain(harness_) ? "Describe a task · @ files · / skills · paste an image" : "Describe a task · @ files · paste an image");
    refresh_send_button(false);
}

// A talk with one of the automatons: begun from its line, ended there or as any talk is. What the
// person says is said to it; its answer, when it comes, is spoken.
void App::live_with_automaton(const std::string& slug, const std::string& name) {
    const bool same = live_on_ && live_to_ == slug;
    if (live_on_) live_end();
    if (same) return;
    live_to_ = slug;
    live_to_name_ = name;
    live_to_seen_ = static_cast<std::int64_t>(std::time(nullptr));
    live_begin();
    if (!live_on_) {
        live_to_.clear();
        live_to_name_.clear();
        return;
    }
    set_status("Talking with " + name + " · speak, and it answers aloud");
    automata_shown_.clear();
    automaton_talk_shown_.clear();
}

// Its newest answer, not yet spoken, is said. (Looked for once a second: it is a small file.)
void App::pump_live_automaton() {
    if (!live_on_ || live_to_.empty()) return;
    const auto now = std::chrono::steady_clock::now();
    if (now - live_to_looked_ < std::chrono::seconds(1)) return;
    live_to_looked_ = now;
    std::error_code error;
    if (!std::filesystem::exists(workspace_.root() / ".stellar" / "automata" / live_to_ / "self.md", error)) return live_end("Live ended · " + live_to_name_ + " no longer lives here");
    const auto lines = Automata(workspace_.root()).talk_lines(live_to_, 1);
    if (lines.empty() || lines.back().you || lines.back().at <= live_to_seen_) return;
    live_to_seen_ = lines.back().at;
    live_quiet_ = false;
    live_cutter_.reset();
    auto sentences = live_cutter_.feed(lines.back().text);
    for (auto& last : live_cutter_.finish()) sentences.push_back(std::move(last));
    live_cutter_.reset();
    if (!sentences.empty()) live_say(std::move(sentences));
}

void App::live_listen() {
    if (!live_on_ || !live_ears_) return;
    live_speaker_.listen(!live_hold_, -1, 0.6);   // (headphones or speakers: it finds out by itself)
}

// What the ear heard, a turn of the talk: written into the composer and sent, as a dictated one is.
void App::live_heard(const std::string& words) {
    live_voice_ = false;
    live_hearing_.clear();
    if (words.find_first_not_of(" \t\n") == std::string::npos) return;
    // "Stellar, ..." is an order and not a message, as it is from the dictation key.
    std::string rest;
    const auto to = voice_addressed(words, rest);
    if (to == VoiceTo::Stellar) return voice_order(rest);
    // In a talk with an automaton, what is said is said to it.
    if (!live_to_.empty() && to != VoiceTo::Captain && !captain_open()) {
        live_quiet_ = false;
        return say_to_automaton(live_to_, live_to_name_, words);
    }
    // "Captain, ..." asks the Captain, and so does anything said while its panel is open.
    if (to == VoiceTo::Captain || captain_open()) {
        live_hush();
        live_quiet_ = false;
        if (!captain_open()) open_captain();
        encore_pending_.push_back([this, asked = to == VoiceTo::Captain ? rest : words] { ask_captain(asked); });
        return;
    }
    const auto composer = id("composer");
    const char* typed = Rtext_editor_get_text(composer);
    const std::string before = typed ? typed : "";
    Rtext_editor_set_text(composer, (before.empty() ? words : before + " " + words).c_str());
    composer_changed();
    encore_pending_.push_back([this] { submit_composer(); });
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
    if (whole) live_words();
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
        case LiveEvent::Kind::Ears:
            live_ears_ = event.id != 0;
            live_ear_note_ = event.id != 0 ? "" : event.text;
            live_connect();
            break;
        case LiveEvent::Kind::Mic:
            live_shut_ = event.id != 0;
            live_voice_ = live_voice_ && !live_shut_;
            set_status(live_shut_ ? "Your microphone is muted in the system · click the microphone here to open it" : "Your microphone is open");
            break;
        case LiveEvent::Kind::Voice:
            live_voice_ = event.id != 0 && !live_hold_;
            if (live_voice_) {
                live_hearing_.clear();
                live_hush();   // the person speaks: the voice gives way
            }
            break;
        case LiveEvent::Kind::Hearing:
            if (live_voice_) live_hearing_ = event.text;
            break;
        case LiveEvent::Kind::Heard:
            if (!live_hold_) live_heard(event.text);
            break;
        case LiveEvent::Kind::Error:
            if (event.id != 0) live_lines_.erase(event.id);
            else return live_end("Live ended · the voice could not start: " + event.text);
            break;
        case LiveEvent::Kind::Gone:
            return live_end("Live ended · the voice stopped");
        }
    }
    pump_live_automaton();
    if (!live_on_) return;
    // A voice whose ear never answers (an older one, or one that cannot load it) still talks: by the key.
    if (!live_connected_ && live_ready_ && std::chrono::steady_clock::now() - live_started_ > std::chrono::seconds(40)) live_connect();
    // The talk follows the chat in view: another chat's answer is not read over this one.
    // (A new chat has no name until its first message: getting one is not a change of chat.)
    if (current_thread_id_ != live_thread_) {
        const bool moved = !live_thread_.empty() && live_to_.empty();
        live_thread_ = current_thread_id_;
        if (moved) live_hush();
    }
    refresh_live();
}

// The voice and the ear are ready: the sound of a call connecting, and the chat becomes a conversation.
// The ear recognises better what it expects: the project's name, its agents, and the names in the last
// turns of the chat. Sent when a talk begins and after each answer, when it changed.
void App::live_words() {
    if (!live_on_ || !live_ears_) return;
    std::vector<std::string> names{"Stellar", "Captain", workspace_.name()};
    for (const auto& agent : agents_) names.push_back(agent.name);
    std::vector<std::string> texts;
    for (size_t i = thread_messages_.size(); i > 0 && texts.size() < 8; --i) texts.push_back(thread_messages_[i - 1].text);
    const auto words = live_vocabulary(names, texts);
    if (words == live_words_sent_) return;
    live_words_sent_ = words;
    live_speaker_.words(words);
}

void App::live_connect() {
    if (!live_on_ || live_connected_) return;
    live_connected_ = true;
    live_since_ = std::chrono::steady_clock::now();
    live_speaker_.chime("ready");
    live_words_sent_.clear();
    live_words();
    live_listen();
    if (!live_ears_) set_status("No hands-free here" + (live_ear_note_.empty() ? std::string() : ": " + live_ear_note_) + " · " + voice_key_text("voice.dictate") + " to talk");
    refresh_live();
}

// In a talk the line under each answer (its figures, Copy, Fork, the crew) is out of the way: the chat
// reads as what was said. Each is a "Run summary" box in the transcript (App::render_run_close).
void App::live_dress_chat() {
    const bool talk = live_on_ && live_connected_;
    const auto transcript = id("transcript");
    const int count = Rwidget_get_child_count(transcript);
    // (looked at on every pass of a talk: a turn's box is made again when its run ends)
    if (!talk && live_dressed_ < 0) return;
    live_dressed_ = talk ? count : -1;
    bool changed = false;
    for (int i = 0; i < count; ++i) {
        const auto child = Rwidget_get_child(transcript, i);
        if (Rwidget_get_user_handle(child) != reinterpret_cast<void*>(2)) continue;
        if ((Rwidget_get_visibility(child) == R_VISIBLE) == talk) Rwidget_set_visibility(child, talk ? R_COLLAPSED : R_VISIBLE), changed = true;
    }
    if (talk && changed) follow_transcript(false);
}

// A click on the light, the band just over the composer, stops the voice. The click goes on to
// whatever is under it: the light only listens.
bool App::live_click(const REvent* event) {
    if (!live_on_ || !live_connected_ || (live_speaking_ == 0 && live_lines_.empty())) return false;
    float left = 0, top = 0, width = 0, height = 0;
    Rwidget_get_rect(id("composer.shell"), &left, &top, &width, &height);
    if (width <= 0 || event->x < left || event->x > left + width || event->y > top || event->y < top - 130.0f) return false;
    live_hush();
    return true;
}

// 0 nobody, 1 the person speaks, 2 the voice speaks, 3 the agent works, 4 muted.
int App::live_turn() const {
    if (!live_on_ || !live_connected_) return 0;
    if (voice_.phase() == Voice::Phase::Listening || live_voice_) return 1;
    if (live_speaking_ != 0 || !live_lines_.empty()) return 2;
    if (lead_process_ && lead_process_->running()) return 3;
    if (!captain_turns_.empty() && !captain_turns_.back().finished) return 3;
    return live_hold_ || live_shut_ ? 4 : 0;
}

void App::refresh_live() {
    const bool talk = live_on_ && live_connected_, preparing = live_on_ && !live_connected_;
    const auto show = [this](const char* name, bool on) {
        const auto widget = id(name);
        if ((Rwidget_get_visibility(widget) == R_VISIBLE) != on) Rwidget_set_visibility(widget, on ? R_VISIBLE : R_COLLAPSED);
    };
    show("live.controls", talk);
    show("composer.usual", !talk);
    show("live.glow", talk);
    show("live.spin", preparing);
    show("live.toggle.icon", !preparing);
    show("live.chip", talk);
    live_dress_chat();
    if (preparing) Rwidget_invalidate(id("live.spin"));
    if (!talk) {
        if (!live_painted_.empty()) {
            live_painted_.clear();
            live_line_.clear();
        }
        return;
    }
    // The composer's own line says whose turn it is, and writes what is heard as it is said.
    const int turn = live_turn();
    const bool keyed = voice_.phase() == Voice::Phase::Listening;
    std::string line;
    if (turn == 1) line = keyed || live_hearing_.empty() ? "Listening…" : live_hearing_;
    else if (turn == 2) {
        // The sentence being said, to read while it is heard; the name only until the first one starts.
        const auto said = live_lines_.find(live_speaking_);
        if (said != live_lines_.end()) line = said->second;
        else {
            line = (!live_to_.empty() ? live_to_name_ : lead_agent_.empty() ? std::string("Stellar") : lead_agent_) + " is speaking…";
            line[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(line[0])));
        }
    }
    else if (turn == 3) line = "Working… you can keep talking";
    else if (live_shut_ && live_ears_) line = "Your microphone is muted in the system · click the microphone to open it";
    else if (live_hold_) line = "Muted · the talk is kept";
    else line = live_ears_ ? "Listening…" : voice_key_text("voice.dictate") + " to talk";
    if (!live_to_.empty() && (turn == 0 || turn == 3) && !(live_shut_ && live_ears_)) line = live_ears_ ? "Talking with " + live_to_name_ + " · just speak" : "Talking with " + live_to_name_ + " · " + voice_key_text("voice.dictate") + " to talk";
    const auto clock = clock_text(std::chrono::steady_clock::now() - live_started_);
    const auto painted = line + "\n" + std::to_string(turn) + (live_hold_ ? "h" : "") + (live_shut_ ? "s" : "") + clock;
    if (painted == live_painted_) return;
    live_painted_ = painted;
    if (line != live_line_) {
        live_line_ = line;
        Rtext_editor_set_placeholder(id("composer"), line.c_str());
    }
    Rimage_set_tint_role(id("live.mute.icon"), live_hold_ || live_shut_ ? R_COLOR_WARNING : R_COLOR_TEXT, live_ears_ ? 1.0f : 0.35f);
    Rwidget_set_tooltip(id("live.mute"), live_shut_ ? "Your microphone is muted in the system · click to open it" : live_hold_ ? "Unmute your microphone" : "Mute your microphone · the talk is kept");
    // The header says it in every view: the time of the talk, and whether the microphone is open.
    const auto chip = id("live.chip");
    Rbutton_set_text(chip, ("Live " + clock + (live_hold_ || live_shut_ ? " · muted" : "")).c_str());
    Rwidget_set_color_role(chip, R_COLOR_TEXT, live_hold_ || live_shut_ ? R_COLOR_WARNING : live_ears_ ? R_COLOR_SUCCESS : R_COLOR_TEXT, 1.0f);
}

void App::setup_live() {
    Rcustom_set_paint_callback(id("live.glow"), [](Rid, RPainter* painter, float width, float height, void* user) { static_cast<App*>(user)->paint_live_glow(painter, width, height); }, this);
    Rcustom_set_paint_callback(id("live.spin"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        // Eight dots in a ring, the bright one going round.
        float r = 0, g = 0, b = 0, a = 1;
        Rtheme_get_color(R_COLOR_ACCENT, &r, &g, &b, &a);
        const float t = std::chrono::duration<float>(std::chrono::steady_clock::now().time_since_epoch()).count();
        const int lead = static_cast<int>(t * 10.0f) % 8;
        for (int i = 0; i < 8; ++i) {
            const float angle = static_cast<float>(i) * 0.7853982f;
            const int behind = (lead - i + 8) % 8;
            Rdraw_circle(painter, width / 2 + std::cos(angle) * width * 0.38f, height / 2 + std::sin(angle) * height * 0.38f, 1.6f, r, g, b, std::max(0.12f, 1.0f - 0.14f * static_cast<float>(behind)));
        }
        (void)user;
        Rwindow_request_redraw(Rwidget_get_window(widget));
    }, this);
    Rcustom_set_paint_callback(id("live.dots"), [](Rid widget, RPainter* painter, float, float height, void* user) {
        // Three dots that breathe one after the other while a talk is on, in the colour of the turn.
        auto& app = *static_cast<App*>(user);
        const int turn = app.live_turn();
        float r = 0, g = 0, b = 0, a = 1;
        Rtheme_get_color(turn == 1 ? R_COLOR_SUCCESS : turn == 3 || turn == 4 ? R_COLOR_WARNING : turn == 2 ? R_COLOR_ACCENT : R_COLOR_TEXT, &r, &g, &b, &a);
        const float t = std::chrono::duration<float>(std::chrono::steady_clock::now() - app.live_started_).count();
        for (int i = 0; i < 3; ++i) {
            const float wave = turn == 4 ? 0.0f : 0.5f + 0.5f * std::sin(t * (turn == 0 ? 2.2f : 5.0f) - static_cast<float>(i) * 0.9f);
            Rdraw_circle(painter, 3.0f + static_cast<float>(i) * 7.5f, height / 2, 2.4f, r, g, b, 0.30f + 0.70f * wave);
        }
        if (app.live_on_) Rwindow_request_redraw(Rwidget_get_window(widget));
    }, this);
}

// The light of a talk. It rises from under the chat, behind the composer: wide and soft, in the
// colour of whose turn it is, breathing slowly when nobody speaks and moving with the voice when
// somebody does.
void App::paint_live_glow(RPainter* painter, float width, float height) {
    if (!live_on_ || !live_connected_) return;
    const int turn = live_turn();
    const auto now = std::chrono::steady_clock::now();
    const float t = std::chrono::duration<float>(now - live_started_).count();
    // How strong: it comes in over the first second, and each turn has its own weight and pace.
    const float arrive = std::min(1.0f, std::chrono::duration<float>(now - live_since_).count() / 0.9f);
    float want = 0.34f, pace = 1.1f, swing = 0.10f;
    if (turn == 1) want = 0.80f, pace = 7.0f, swing = 0.22f;
    else if (turn == 2) want = 0.72f, pace = 5.2f, swing = 0.20f;
    else if (turn == 3) want = 0.46f, pace = 1.8f, swing = 0.12f;
    else if (turn == 4) want = 0.14f, swing = 0.0f;
    // (two beats that never line up read as a voice, not as a metronome)
    const float beat = swing * (0.6f * std::sin(t * pace) + 0.4f * std::sin(t * pace * 1.63f + 1.3f));
    live_glow_ += (want - live_glow_) * 0.08f;
    const float strength = std::clamp((live_glow_ + beat) * arrive, 0.0f, 1.0f);
    const auto role = turn == 1 ? R_COLOR_SUCCESS : turn == 3 || turn == 4 ? R_COLOR_WARNING : R_COLOR_ACCENT;
    float r = 0, g = 0, b = 0, a = 1;
    Rtheme_get_color(role, &r, &g, &b, &a);
    // The colour glides from one turn to the next.
    for (int i = 0; i < 3; ++i) live_tint_[i] += ((i == 0 ? r : i == 1 ? g : b) - live_tint_[i]) * 0.07f;
    r = live_tint_[0], g = live_tint_[1], b = live_tint_[2];
    // Three soft lights, one over the other, centred behind the composer: it reads as the composer's own light.
    const float wide = std::min(width * 0.86f, 1040.0f), middle = width / 2, base = height - 96.0f;
    Rdraw_push_clip_rect(painter, 0, 0, width, height);
    const float reach = std::min(height * 0.55f, 340.0f) * (0.84f + 0.16f * strength);
    Rdraw_shadow(painter, middle - wide / 2, base - 10.0f, wide, 90.0f, 45.0f, reach, r, g, b, 0.30f * strength);
    Rdraw_shadow(painter, middle - wide * 0.33f, base, wide * 0.66f, 70.0f, 35.0f, reach * 0.60f, r, g, b, 0.36f * strength);
    Rdraw_shadow(painter, middle - wide * 0.17f, base + 10.0f, wide * 0.34f, 50.0f, 25.0f, reach * 0.34f, r, g, b, 0.42f * strength);
    Rdraw_pop_clip_rect(painter);
    Rwindow_request_redraw(window_);
}

} // namespace stellar
