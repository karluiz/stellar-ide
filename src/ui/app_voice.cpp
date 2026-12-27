// Voice, through Voxtype, or through Stellar's own speech model where there is no Voxtype (macOS,
// Windows, a Linux without it: src/ui/voice_local.cpp). Three keys, each the person's own choice: Dictate (Ctrl+Space), held in a text
// box, writes what is said where the cursor is, and with no text box in use takes an order; Voice
// command (Ctrl+Alt+Space) always takes an order, matched to the commands of the palette; Talk to the
// Captain (Ctrl+Shift+Space) asks the Captain. Voxtype listens and writes on this computer: Stellar only tells it when to start and
// stop, and takes the words from a file (src/core/voice.cpp). Nothing is sent by itself. Stellar's own
// model also says what it understands while one still speaks: a dictation is written as it is said.
//
// The listening is shown where the words will land: the composer's own row grows a live wave of the
// microphone and a clock, and its microphone takes the accent; only an order or a question for the
// Captain, which have no text box, use the pill under the header. Voxtype's own display is kept away
// for these. A recording started with Voxtype's own key while a text box of Stellar is in use is
// shown the same way, though Voxtype then types the words itself.
#include "app.hpp"
#include "controls.hpp"
#include "shortcut_text.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <string>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace stellar {
namespace {

// Each SendButton's place (ui/widgets.xml) and the editor its microphone writes into.
struct MicPlace {
    const char* place;
    const char* editor;
};
constexpr MicPlace kMics[] = {
    {"run", "composer"}, {"mission", "mission.title"}, {"remote", "remote.prompt"}, {"tesseract", "tesseract.composer"},
    {"compare", "compare.prompt"}, {"stage", "stage.prompt"}, {"sprite", "sprite.prompt"}, {"score", "score.prompt"}, {"place", "place.prompt"},
    {"agentbuild", "agent.build.prompt"}, {"agentask", "agent.captain.prompt"},   // what the Captain should write, said aloud
    {"captain", "captain.ask"},   // the Captain's own bar: what is said there is asked of it
};

constexpr const char* kTitles[] = {"Listening", "Listening for an order", "Listening for the Captain"};

void show(Rid widget, bool on) {
    if ((Rwidget_get_visibility(widget) == R_VISIBLE) != on) Rwidget_set_visibility(widget, on ? R_VISIBLE : R_COLLAPSED);
}

bool writes(Rid widget) {
    if (!Rwidget_is_valid(widget)) return false;
    const auto type = Rwidget_get_type(widget);
    return type == R_WIDGET_TEXT_EDITOR || type == R_WIDGET_TEXT_INPUT || type == R_WIDGET_RICH_TEXT_EDITOR;
}

void set_text(Rid label, const std::string& text) {
    const char* shown = Rlabel_get_text(label);
    if (!shown || text != shown) Rlabel_set_text(label, text.c_str());
}

std::string cut_to(std::string text, size_t limit) {
    std::replace(text.begin(), text.end(), '\n', ' ');
    if (text.size() <= limit) return text;
    size_t end = limit;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;   // never inside a letter
    return text.substr(0, end) + "…";
}

// Writes the words where the cursor of `field` is, a space before them when they follow other words.
void write_into(Rid field, const std::string& words) {
    const auto type = Rwidget_get_type(field);
    if (type == R_WIDGET_TEXT_INPUT) {
        const char* had = Rtext_input_get_text(field);
        std::string text = had ? had : "";
        if (!text.empty() && text.back() != ' ') text += ' ';
        Rtext_input_set_text(field, (text + words).c_str());
        return;
    }
    if (type == R_WIDGET_RICH_TEXT_EDITOR) return Rrich_text_editor_insert_text(field, (words + " ").c_str());
    int line = 0, column = 0;
    Rtext_editor_get_cursor(field, &line, &column);
    const char* before = Rtext_editor_get_line(field, line);
    const std::string text = before ? before : "";
    const bool joined = column > 0 && static_cast<size_t>(column) <= text.size() && text[static_cast<size_t>(column) - 1] != ' ' && text[static_cast<size_t>(column) - 1] != '\t';
    Rtext_editor_insert_text(field, ((joined ? " " : "") + words).c_str());
}

void run_detached(const char* command) {
#ifndef _WIN32
    if (fork() == 0) {
        setsid();
        execl("/bin/sh", "sh", "-c", command, static_cast<char*>(nullptr));
        _exit(127);
    }
#else
    (void)command;
#endif
}

} // namespace

// The composer's own wave for this text box ("" when it has none, and the pill shows it).
std::string App::voice_wave_of(Rid field) const {
    for (const auto& mic : kMics) if (field == id(mic.editor)) return mic.place;
    return field == id("settings.voice.try") ? "settings.voice" : "";
}

// What is heard, drawn: while listening, the microphone's level of the last second and a half, the
// newest at the right; while Voxtype writes, a slow swell that says it is still at work.
void App::paint_voice_wave(Rid widget, RPainter* painter, float width, float height) {
    if (widget != voice_wave_ || voice_view_ == 0) return;
    float r = 0, g = 0, b = 0, a = 1;
    Rtheme_get_color(R_COLOR_ACCENT, &r, &g, &b, &a);
    constexpr float step = 5.0f, thick = 3.0f;
    const int count = std::max(1, static_cast<int>((width + step - thick) / step));
    const float left = width - (static_cast<float>(count) * step - (step - thick));
    if (voice_view_ == 1) {
        // Set against the room: the quietest bar in sight is the floor, and the loudest the full height,
        // never less than 18 dB apart, so a noisy room does not fill the wave and a quiet one still moves.
        const auto bars = voice_levels_.bars(static_cast<size_t>(count), 6);
        float low = 1.0f, high = 0.0f;
        for (const float bar : bars) if (bar > 0.0f) low = std::min(low, bar), high = std::max(high, bar);
        const float range = std::max(high - low, 0.3f);
        for (int i = 0; i < count; ++i) {
            const float level = bars[static_cast<size_t>(i)] > 0.0f ? std::clamp((bars[static_cast<size_t>(i)] - (high - range)) / range, 0.0f, 1.0f) : 0.0f;
            const float tall = std::max(thick, level * level * height);
            const float alpha = 0.30f + 0.70f * static_cast<float>(i + 1) / static_cast<float>(count);
            Rdraw_rect(painter, left + static_cast<float>(i) * step, (height - tall) / 2.0f, thick, tall, thick / 2.0f, r, g, b, alpha);
        }
        return;
    }
    const float t = std::chrono::duration<float>(std::chrono::steady_clock::now() - voice_pressed_).count();
    for (int i = 0; i < count; ++i) {
        const float swell = reduce_motion_ ? 0.0f : 0.5f + 0.5f * std::sin(t * 6.0f - static_cast<float>(i) * 0.5f);
        const float tall = thick + swell * swell * height * 0.4f;
        Rdraw_rect(painter, left + static_cast<float>(i) * step, (height - tall) / 2.0f, thick, tall, thick / 2.0f, r, g, b, 0.30f + 0.45f * swell);
    }
}

// Shows the listening (1), the writing (2) or neither (0): in the composer of voice_inline_, or in the pill.
void App::voice_show(int view, const std::string& title, const std::string& hint) {
    const int before = std::exchange(voice_view_, view);
    if (view == 1 && before != 1) voice_levels_.start();
    else if (view != 1 && before == 1) voice_levels_.stop();
    // The Captain's bar says what it is doing in its own large words, and gets them back after.
    if (voice_inline_ == "captain") {
        const auto words = id("captain.placeholder");
        if (before == 0 && view != 0) voice_captain_words_ = Rlabel_get_text(words) ? Rlabel_get_text(words) : "";
        if (view == 0) set_text(words, voice_captain_words_);
        else set_text(words, view == 1 ? "Listening…" : "Writing what you said…");
    }
    if (view == 0) {
        if (!voice_inline_.empty()) show(id((voice_inline_ + ".wave.box").c_str()), false);
        else if (before != 0) show(id("voice.pill"), false);
        show(id("voice.wave"), false);
        show(id("voice.dot"), true);
        voice_inline_.clear();
        voice_wave_ = R_INVALID_ID;
        return voice_paint();
    }
    if (!voice_inline_.empty()) {
        show(id("voice.pill"), false);
        show(id((voice_inline_ + ".wave.box").c_str()), true);
        voice_wave_ = id((voice_inline_ + ".wave").c_str());
        if (view == 1 && before != 1) set_text(id((voice_inline_ + ".wave.time").c_str()), "0:00");
    } else {
        voice_say(0, title, hint, 0);
        show(id("voice.dot"), false);
        show(id("voice.wave"), true);
        voice_wave_ = id("voice.wave");
    }
    voice_paint();
}

// One of voice's keys as this computer writes keys ("Ctrl+Space", "⌃Space").
std::string App::voice_key_text(const std::string& action) const {
    return native_shortcut_text(shortcut_combination(action));
}

// Voice's three keys, in Settings and wherever they are named: the rows of Settings, Voice, and the
// microphones' own words.
void App::refresh_voice_keys() {
    for (const char* which : {"dictate", "order", "captain"}) {
        const std::string action = std::string("voice.") + which, row = std::string("settings.voice.key.") + which;
        const auto keys = id((row + ".keys").c_str()), note = id((row + ".note").c_str());
        const bool recording = capturing_shortcut_ && voice_rebinding_ == action;
        show(keys, !recording);
        show(note, recording);
        if (recording) set_text(note, voice_key_note_);
        else {
            Rwidget_clear_children(keys);
            Rwidget_add_child(keys, controls::keycaps(window_, voice_key_text(action)));
            Rwidget_set_accessible_name(keys, voice_key_text(action).c_str());
        }
        Rbutton_set_text(id(row.c_str()), recording ? "Press keys…" : "Change");
    }
    const auto dictate = voice_key_text("voice.dictate");
    for (const auto& mic : kMics) {
        const bool captain = std::string_view(mic.place) == "captain";
        Rwidget_set_tooltip(id((std::string(mic.place) + ".mic").c_str()), ((captain ? "Ask aloud: hold " : "Dictate: hold ") + dictate + ", or click and click again").c_str());
    }
}

void App::setup_voice() {
    // With Voxtype it is Voxtype that hears; without it, Stellar's own speech model where this build has one.
    voice_own_ = !voice_status().installed && LocalVoice::built_in();
    voice_.use(voice_own_ ? &voice_local_ : nullptr);
    voice_installed_ = voice_own_ || voice_status().installed;
    const auto paint = [](Rid widget, RPainter* painter, float width, float height, void* user) { static_cast<App*>(user)->paint_voice_wave(widget, painter, width, height); };
    for (const auto& mic : kMics) Rcustom_set_paint_callback(id((std::string(mic.place) + ".wave").c_str()), paint, this);
    Rcustom_set_paint_callback(id("settings.voice.wave"), paint, this);
    Rcustom_set_paint_callback(id("voice.wave"), paint, this);
    refresh_voice_keys();
    // Where nothing can hear, the composers keep their one button; Settings says how to get Voxtype.
    for (const auto& mic : kMics) Rwidget_set_visibility(id((std::string(mic.place) + ".mic.box").c_str()), voice_installed_ ? R_VISIBLE : R_COLLAPSED);
}

std::vector<VoiceCommand> App::voice_commands() const {
    auto commands = palette_voice_commands();
    // The pages by their names, which the palette reaches by the sidebar's own keys.
    static const VoiceCommand pages[] = {
        {"Chat", "The conversation with the lead", "nav.chat"}, {"Files", "The workspace's files and code", "nav.files"},
        {"Review", "The changes and their checks", "nav.review"}, {"Agents", "The crew's definitions", "nav.agents"},
        {"Canvas", "The design canvas", "nav.canvas"},
    };
    static const VoiceCommand studio[] = {
        {"Stage", "The game, playing", "nav.stage"}, {"Sprites", "The sprite workshop", "nav.sprites"}, {"Levels", "The game's levels", "nav.levels"},
        {"Sound", "The sound studio and its music", "nav.music"}, {"Story", "The game's story", "nav.story"}, {"Ship", "Builds and release", "nav.ship"},
    };
    commands.insert(commands.end(), std::begin(pages), std::end(pages));
    if (project_store_.game) commands.insert(commands.end(), std::begin(studio), std::end(studio));
    return commands;
}

void App::voice_say(int tone, const std::string& text, const std::string& hint, double seconds) {
    voice_tone_ = tone;
    set_text(id("voice.text"), text);
    set_text(id("voice.hint"), hint);
    Rwidget_set_visibility(id("voice.hint"), hint.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("voice.pill"), R_VISIBLE);
    show(id("voice.wave"), false);
    show(id("voice.dot"), true);
    voice_until_ = seconds > 0 ? std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000)) : std::chrono::steady_clock::time_point{};
    voice_paint();
}

// The pill's dot and the microphone of the composer being dictated into, in the colour of the moment.
void App::voice_paint() {
    const bool listening = voice_view_ == 1;
    const std::string key = std::to_string(voice_tone_) + "|" + (listening ? voice_place_ : "") + "|" + std::to_string(theme_index_);
    if (key == voice_painted_) return;
    voice_painted_ = key;
    static constexpr RColorRole roles[] = {R_COLOR_ACCENT, R_COLOR_WARNING, R_COLOR_SUCCESS, R_COLOR_DANGER};
    Rwidget_set_color_role(id("voice.dot"), R_COLOR_PANEL, roles[std::clamp(voice_tone_, 0, 3)], 1.0f);
    for (const auto& mic : kMics) {
        const bool on = listening && voice_place_ == mic.place;
        Rwidget_set_color_role(id((std::string(mic.place) + ".mic.icon").c_str()), R_COLOR_TEXT, on ? R_COLOR_ACCENT : R_COLOR_TEXT, 1.0f);
    }
}

void App::voice_begin(VoiceFor what, Rid field, std::string place) {
    voice_pending_.clear();
    automata_voice_slug_.clear();   // (set again by an automaton's own microphone, once this has begun)
    // The Captain listens in its own panel: it opens for the question, and its bar shows the wave.
    // (Beginning a space there, the field holds the sentence of the space, so the words are written.)
    if (voice_own_ && !voice_local_.has_model()) return voice_offer_model();
    if (what == VoiceFor::Captain && (voice_own_ || voice_status().running) && !captain_open()) open_captain();
    if (captain_open() && (what == VoiceFor::Captain || field == id("captain.ask"))) {
        what = project_view() ? VoiceFor::Text : VoiceFor::Captain;
        field = id("captain.ask");
        place = "captain";
    }
    std::string error;
    if (!voice_.start(error)) return voice_say(3, error, "", 6.0);
    if (live_on_) live_hush();   // the person speaks: the voice gives way
    voice_for_ = what;
    voice_field_ = field;
    voice_place_ = place;
    voice_pressed_ = std::chrono::steady_clock::now();
    voice_adopted_ = false;
    if (voice_view_ != 0) voice_show(0, "", "");
    voice_inline_ = what != VoiceFor::Order ? voice_wave_of(field) : "";
    voice_show(1, kTitles[static_cast<int>(what)], voice_held_ ? "let go to finish · Esc to drop it" : voice_key_text(voice_started_by_) + " to finish · Esc to drop it");
    if (voice_own_) voice_local_.rehearse(false);
}

// Stellar's own hearing needs its speech model once: the pill offers it, and Enter fetches it.
void App::voice_offer_model() {
    voice_held_ = false;
    if (voice_local_.downloading()) return;   // (the pill already says how far it is)
    voice_pending_ = "voice.fix";
    voice_say(1, "Voice needs its speech model", std::string(LocalVoice::model_size()) + ", once, kept on this computer · Enter downloads it · Esc leaves it", 0);
}

// What is understood so far, in the text box the words are for: it takes the place of what was written
// a moment ago, from where the cursor was. Once the person writes there themselves it is left alone.
void App::voice_live(const std::string& words) {
    const auto field = voice_field_;
    if (!Rwidget_is_valid(field) || Rwidget_get_type(field) != R_WIDGET_TEXT_EDITOR) return;
    const auto text = voice_composer_text(words);
    if (text.empty() || text == voice_live_shown_) return;
    int line = 0, column = 0;
    Rtext_editor_get_cursor(field, &line, &column);
    if (!voice_live_on_) {
        if (!voice_live_shown_.empty()) return;   // (given up: the person wrote in it)
        voice_live_on_ = true;
        voice_live_from_ = voice_live_to_ = {line, column};
    } else if (std::pair{line, column} != voice_live_to_) {
        voice_live_on_ = false;
        return;
    }
    if (voice_live_to_ != voice_live_from_) Rtext_editor_select(field, voice_live_from_.first, voice_live_from_.second, voice_live_to_.first, voice_live_to_.second);
    const char* before = Rtext_editor_get_line(field, voice_live_from_.first);
    const std::string had = before ? before : "";
    const auto at = static_cast<size_t>(std::max(0, voice_live_from_.second));
    const bool joined = at > 0 && at <= had.size() && had[at - 1] != ' ' && had[at - 1] != '\t';
    Rtext_editor_insert_text(field, ((joined ? " " : "") + text).c_str());
    Rtext_editor_get_cursor(field, &line, &column);
    voice_live_to_ = {line, column};
    voice_live_shown_ = text;
}

// Takes back what was written while listening: the last words come the usual way, or none do.
void App::voice_live_end() {
    const bool on = std::exchange(voice_live_on_, false);
    voice_live_shown_.clear();
    const auto field = voice_field_;
    if (!on || !Rwidget_is_valid(field) || voice_live_to_ == voice_live_from_) return;
    int line = 0, column = 0;
    Rtext_editor_get_cursor(field, &line, &column);
    if (std::pair{line, column} != voice_live_to_) return;
    Rtext_editor_select(field, voice_live_from_.first, voice_live_from_.second, voice_live_to_.first, voice_live_to_.second);
    Rtext_editor_insert_text(field, "");
}

void App::voice_end() {
    if (voice_.phase() != Voice::Phase::Listening) return;
    voice_.stop();
    voice_show(2, "Writing what you said", "");
    if (voice_own_) voice_local_.rehearse(true);
}

void App::voice_drop() {
    voice_held_ = false;
    voice_pending_.clear();
    voice_quiet_until_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
    if (voice_.phase() != Voice::Phase::Idle) {
        voice_.cancel();
        voice_live_end();
        voice_show(0, "", "");
        return voice_say(0, "Dropped", "", 1.2);
    }
    Rwidget_set_visibility(id("voice.pill"), R_COLLAPSED);
}

// Every key of the window passes here first. True: the key was voice's. Voice has three keys, each
// the person's own choice (Settings, Voice): one dictates into the text box in use, or takes an order
// when none is; one always takes an order, from a text box too; one asks the Captain.
bool App::voice_key(const REvent* event) {
    if (splash_.active() || capturing_shortcut_) return false;
    if (event->type == R_EVENT_KEY_UP) {
        if (!voice_held_ || static_cast<int>(event->key) != voice_held_key_) return false;
        voice_held_ = false;
        // A hold ends on letting go; a tap leaves it listening until the next one.
        const bool held = std::chrono::steady_clock::now() - voice_pressed_ > std::chrono::milliseconds(350);
        if (voice_.phase() == Voice::Phase::Listening) {
            if (held) voice_end();
            else set_text(id("voice.hint"), voice_key_text(voice_started_by_) + " to finish · Esc to drop it");
        }
        return true;
    }
    if (event->type != R_EVENT_KEY_DOWN) return false;
    if (!voice_pending_.empty()) {
        // An order that waits: Enter does it, anything else leaves it.
        const auto order = std::exchange(voice_pending_, {});
        Rwidget_set_visibility(id("voice.pill"), R_COLLAPSED);
        if (event->key == R_KEY_ENTER || event->key == R_KEY_KP_ENTER) {
            encore_pending_.push_back([this, order] { action(id("palette.search"), order.c_str(), this); });
            return true;
        }
        if (event->key == R_KEY_ESCAPE) return true;
    }
    if (event->key == R_KEY_ESCAPE && voice_.phase() != Voice::Phase::Idle) {
        voice_drop();
        return true;
    }
    const auto which = voice_shortcut_action(event);
    if (which.empty()) return false;
    if (event->repeat || voice_held_) return true;
    if (voice_.phase() == Voice::Phase::Listening) {
        voice_end();   // any of the three ends what one of them began
        return true;
    }
    if (voice_.phase() == Voice::Phase::Writing) return true;
    voice_held_ = true;
    voice_held_key_ = static_cast<int>(event->key);
    voice_started_by_ = which;
    const auto focused = Rwindow_get_focused_widget(window_);
    if (which == "voice.captain") voice_begin(VoiceFor::Captain, R_INVALID_ID, "");
    else if (which == "voice.order") voice_begin(VoiceFor::Order, R_INVALID_ID, "");
    else if (live_on_ && !(writes(focused) && focused != id("composer"))) voice_begin(VoiceFor::Text, id("composer"), "run");   // a talk goes to its chat
    else if (writes(focused)) {
        std::string place;
        for (const auto& mic : kMics) if (focused == id(mic.editor)) place = mic.place;
        voice_begin(VoiceFor::Text, focused, place);
    } else voice_begin(VoiceFor::Order, R_INVALID_ID, "");
    if (voice_.phase() != Voice::Phase::Listening) voice_held_ = false;
    return true;
}

bool App::voice_action(Rid sender, const std::string& name) {
    if (name.rfind("voice.", 0) != 0) return false;
    if (name.rfind("voice.key.", 0) == 0) {
        rebind_voice_key("voice." + name.substr(10));
    } else if (name == "voice.check") {
        setup_voice();
        refresh_voice_settings();
    } else if (name == "voice.fix") {
        if (voice_own_) {
            if (!voice_local_.has_model() && !voice_local_.downloading()) {
                voice_local_.download();
                voice_fetching_ = true;
                voice_fetched_ = -1;
            }
            refresh_voice_settings();
        } else if (!voice_status().installed) Ropen_url("https://voxtype.io");
        else {
            run_detached("systemctl --user start voxtype");
            set_text(id("settings.voice.detail"), "Starting Voxtype. Check again in a moment.");
        }
    } else if (voice_.phase() == Voice::Phase::Listening) {
        voice_end();   // the microphone, clicked again, and any of the commands while it listens
    } else if (voice_.phase() == Voice::Phase::Writing) {
    } else if (name == "voice.order") {
        voice_held_ = false;
        voice_started_by_ = name;
        voice_begin(VoiceFor::Order, R_INVALID_ID, "");
    } else if (name == "voice.captain") {
        voice_held_ = false;
        voice_started_by_ = name;
        voice_begin(VoiceFor::Captain, R_INVALID_ID, "");
    } else if (name == "voice.toggle" || name == "voice.dictate") {
        voice_held_ = false;
        voice_started_by_ = "voice.dictate";
        for (const auto& mic : kMics) {
            if (sender != id((std::string(mic.place) + ".mic").c_str())) continue;
            Rwidget_focus(id(mic.editor));
            voice_begin(VoiceFor::Text, id(mic.editor), mic.place);
            return true;
        }
        const auto focused = Rwindow_get_focused_widget(window_);
        if (writes(focused)) voice_begin(VoiceFor::Text, focused, "");
        else voice_begin(VoiceFor::Order, R_INVALID_ID, "");
    }
    return true;
}

void App::pump_voice() {
    const auto now = std::chrono::steady_clock::now();
    const auto clock = [&] {
        const int seconds = static_cast<int>(std::chrono::duration<double>(now - voice_pressed_).count());
        return std::to_string(seconds / 60) + ":" + (seconds % 60 < 10 ? "0" : "") + std::to_string(seconds % 60);
    };
    const auto tick = [&] {
        if (voice_view_ == 1) {
            if (!voice_inline_.empty()) set_text(id((voice_inline_ + ".wave.time").c_str()), clock());
            else set_text(id("voice.text"), std::string(kTitles[static_cast<int>(voice_for_)]) + " · " + clock());
        }
        if (voice_view_ != 0 && Rwidget_is_valid(voice_wave_)) Rwidget_invalidate(voice_wave_);
    };
    if (voice_fetching_) {
        // The speech model on its way: the pill and Settings say how far, then that voice is ready.
        const bool still = voice_local_.downloading();
        const int percent = static_cast<int>(voice_local_.progress() * 100.0f);
        if (still && percent != voice_fetched_) {
            voice_fetched_ = percent;
            voice_say(0, "Downloading the speech model · " + std::to_string(percent) + "%", "", 0);
            set_text(id("settings.voice.state"), "Built-in dictation · downloading its speech model, " + std::to_string(percent) + "%");
        } else if (!still) {
            voice_fetching_ = false;
            if (voice_local_.has_model()) voice_say(2, "Voice is ready", voice_key_text("voice.dictate") + " to dictate", 5.0);
            else voice_say(3, voice_local_.problem(), "", 8.0);
            refresh_voice_settings();
        }
    }
    if (voice_.phase() != Voice::Phase::Idle) {
        std::string text;
        const auto heard = voice_.poll(text);
        if (voice_own_ && heard == Voice::Heard::Nothing) {
            // Stellar's own model says what it has so far: a dictation is written as it is said, and
            // an order or a question shows in the pill.
            const auto so_far = voice_local_.so_far();
            if (voice_for_ == VoiceFor::Text) voice_live(so_far);
            else if (!so_far.empty() && voice_inline_.empty()) set_text(id("voice.hint"), cut_to(so_far, 70));
        }
        if (voice_.phase() == Voice::Phase::Writing && voice_view_ == 1) voice_show(2, "Writing what you said", "");   // Voxtype stopped by itself
        if (heard != Voice::Heard::Nothing) {
            voice_held_ = false;
            voice_quiet_until_ = now + std::chrono::milliseconds(1500);
            voice_live_end();
            voice_show(0, "", "");
            if (heard == Voice::Heard::Text) voice_heard(text);
            else if (heard == Voice::Heard::Silence) voice_say(0, "Nothing was heard", "", 2.0);
            else if (voice_own_) voice_say(3, voice_local_.problem(), "", 9.0);
            else voice_say(3, "Voxtype gave nothing back", "see Settings, Voice", 5.0);
        }
        return tick();
    }
    // Voxtype's own key, pressed while a text box of Stellar is in use: the same wave, though Voxtype
    // writes the words itself. Its state is one small file, read a few times a second.
    if (voice_installed_ && !voice_own_ && now - voice_state_read_ > std::chrono::milliseconds(120)) {
        voice_state_read_ = now;
        const auto state = voice_state();
        const auto focused = Rwindow_get_focused_widget(window_);
        if (!voice_adopted_) {
            if (state == "recording" && now > voice_quiet_until_ && !splash_.active() && Rwindow_is_active(window_) && writes(focused)) {
                voice_adopted_ = true;
                voice_for_ = VoiceFor::Text;
                voice_field_ = focused;
                voice_pressed_ = now;
                voice_place_.clear();
                for (const auto& mic : kMics) if (focused == id(mic.editor)) voice_place_ = mic.place;
                voice_inline_ = voice_wave_of(focused);
                voice_show(1, kTitles[0], "let go of Voxtype's key to finish");
            }
        } else if (state != "recording") {
            const bool over = state == "idle" || state.empty() || now - voice_pressed_ > std::chrono::minutes(5);
            if (over) {
                voice_adopted_ = false;
                voice_show(0, "", "");
            } else if (voice_view_ == 1) voice_show(2, "Writing what you said", "");
        }
    }
    tick();
    voice_paint();
    if (voice_view_ == 0 && voice_until_ != std::chrono::steady_clock::time_point{} && now > voice_until_ && voice_pending_.empty()) {
        voice_until_ = {};
        Rwidget_set_visibility(id("voice.pill"), R_COLLAPSED);
    }
}

void App::voice_heard(const std::string& text) {
    std::string words;
    auto what = voice_for_;
    // From a text box, the first word can send it elsewhere: "Stellar, ..." or "Captain, ...".
    const auto to = voice_addressed(text, words);
    if (to == VoiceTo::Stellar) what = VoiceFor::Order;
    else if (to == VoiceTo::Captain) what = VoiceFor::Captain;
    if (what == VoiceFor::Order) return voice_order(words);
    // Said into an automaton's microphone: it is said to it, with nothing to press.
    if (what == VoiceFor::Text && !automata_voice_slug_.empty()) {
        Rwidget_set_visibility(id("voice.pill"), R_COLLAPSED);
        const auto slug = std::exchange(automata_voice_slug_, std::string());
        return say_to_automaton(slug, automata_voice_name_, words);
    }
    if (what == VoiceFor::Captain && !(captain_open() && project_view())) {
        if (!captain_open()) open_captain();
        encore_pending_.push_back([this, words] { ask_captain(words); });
        return;
    }
    const auto field = what == VoiceFor::Captain ? id("captain.ask") : voice_field_;
    if (!writes(field)) return voice_say(0, "Heard, with nowhere to write it", cut_to(words, 60), 4.0);
    write_into(field, voice_composer_text(words));
    Rwidget_set_visibility(id("voice.pill"), R_COLLAPSED);
    // In a talk, what is said to the chat is sent as it is heard: nothing to press.
    if (live_on_ && field == id("composer") && words.find_first_not_of(" \t\n") != std::string::npos) encore_pending_.push_back([this] { submit_composer(); });
}

void App::voice_order(const std::string& text) {
    const auto commands = voice_commands();
    const auto match = voice_match(text, commands);
    if (match.index >= 0) {
        const auto& command = commands[static_cast<size_t>(match.index)];
        if (voice_action_asks(command.action)) {
            voice_pending_ = command.action;
            return voice_say(1, command.name, "Enter to do it · Esc to leave it", 0);
        }
        encore_pending_.push_back([this, order = command.action] { action(id("palette.search"), order.c_str(), this); });
        return voice_say(2, command.name, "", 1.8);
    }
    if (match.query.empty()) return voice_say(0, "No order in that", cut_to(text, 60), 3.0);
    // No one command stands out: the palette opens on the words, to choose from.
    Rwidget_set_visibility(id("voice.pill"), R_COLLAPSED);
    encore_pending_.push_back([this, query = match.query] { open_palette_on(query); });
}

void App::refresh_voice_settings() {
    const auto status = voice_details();
    std::string state = "Voxtype", detail;
    const auto fix = id("settings.voice.fix");
    if (voice_own_) {
        // No Voxtype here: Stellar hears with its own speech model.
        const bool ready = voice_local_.has_model(), fetching = voice_local_.downloading();
        const std::string model = std::string(LocalVoice::model_name()) + ", " + LocalVoice::model_size();
        if (ready) {
            state = "Built-in dictation · ready";
            detail = "Stellar listens and writes with a speech model of its own (" + model + "), on this computer: nothing that is said leaves it. It follows the language spoken, and writes while you speak.";
#ifdef __APPLE__
            detail += " The first time, macOS asks to allow the microphone.";
#endif
        } else {
            state = fetching ? "Built-in dictation · downloading its speech model" : "Built-in dictation · needs its speech model";
            detail = "Its speech model (" + model + ") is downloaded once and kept on this computer. After that nothing that is said leaves it.";
            const auto problem = voice_local_.problem();
            if (!fetching && !problem.empty()) detail = problem;
        }
        Rbutton_set_text(fix, "Download the model");
        set_text(id("settings.voice.state"), state);
        set_text(id("settings.voice.detail"), detail);
        Rwidget_set_visibility(fix, ready || fetching ? R_COLLAPSED : R_VISIBLE);
        Rwidget_set_tooltip(id("settings.voice.check"), "Look again for the speech model and for Voxtype");
        return;
    }
    if (!status.installed) {
        state = "Voxtype is not installed";
        detail = "Voxtype is a dictation program for Linux that listens and writes on this computer. Install it, then check again.";
        Rbutton_set_text(fix, "Get Voxtype");
    } else if (!status.running) {
        state = "Voxtype " + status.version + " · not running";
        detail = "Its service is stopped, so nothing listens. Start it here, or with systemctl --user start voxtype.";
        Rbutton_set_text(fix, "Start Voxtype");
    } else {
        state = "Voxtype " + status.version + " · ready";
        for (const auto& part : {status.model.empty() ? std::string() : "Model " + status.model, status.device.empty() ? std::string() : "microphone " + status.device, status.backend})
            if (!part.empty()) detail += (detail.empty() ? "" : " · ") + part;
        detail += (detail.empty() ? "" : ". ") + std::string("Its model, language and microphone are Voxtype's own settings (voxtype config).");
        if (!status.key.empty()) detail += " Voxtype's own key, " + status.key + ", shows the same wave inside Stellar; Voxtype then types the words itself.";
    }
    set_text(id("settings.voice.state"), state);
    set_text(id("settings.voice.detail"), detail);
    Rwidget_set_visibility(fix, status.installed && status.running ? R_COLLAPSED : R_VISIBLE);
}

}
