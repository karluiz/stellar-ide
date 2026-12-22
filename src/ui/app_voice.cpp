// Voice, through Voxtype. Ctrl+Space held in a text box writes what is said where the cursor is; with
// no text box in use it takes an order, matched to the commands of the palette; Ctrl+Shift+Space asks
// the Captain. Voxtype listens and writes on this computer: Stellar only tells it when to start and
// stop, and takes the words from a file (src/core/voice.cpp). Nothing is sent by itself.
#include "app.hpp"

#include <algorithm>
#include <chrono>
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
};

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

void App::setup_voice() {
    voice_installed_ = voice_status().installed;
    // Without Voxtype the composers keep their one button; Settings says how to get it.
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
    voice_until_ = seconds > 0 ? std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000)) : std::chrono::steady_clock::time_point{};
    voice_paint();
}

// The pill's dot and the microphone of the composer being dictated into, in the colour of the moment.
void App::voice_paint() {
    const bool listening = voice_.phase() == Voice::Phase::Listening;
    const std::string key = std::to_string(voice_tone_) + "|" + (listening ? voice_place_ : "") + "|" + std::to_string(theme_index_);
    if (key == voice_painted_) return;
    voice_painted_ = key;
    static constexpr RColorRole roles[] = {R_COLOR_ACCENT, R_COLOR_WARNING, R_COLOR_SUCCESS, R_COLOR_DANGER};
    Rwidget_set_color_role(id("voice.dot"), R_COLOR_PANEL, roles[std::clamp(voice_tone_, 0, 3)], 1.0f);
    for (const auto& mic : kMics) {
        const bool on = listening && voice_place_ == mic.place;
        Rwidget_set_color_role(id((std::string(mic.place) + ".mic.icon").c_str()), R_COLOR_TEXT, on ? R_COLOR_DANGER : R_COLOR_TEXT, 1.0f);
    }
}

void App::voice_begin(VoiceFor what, Rid field, const std::string& place) {
    voice_pending_.clear();
    std::string error;
    if (!voice_.start(error)) return voice_say(3, error, "", 6.0);
    voice_for_ = what;
    voice_field_ = field;
    voice_place_ = place;
    voice_pressed_ = std::chrono::steady_clock::now();
    static const char* titles[] = {"Listening", "Listening for an order", "Listening for the Captain"};
    voice_say(3, titles[static_cast<int>(what)], voice_held_ ? "let go to finish · Esc to drop it" : "Ctrl+Space to finish · Esc to drop it", 0);
}

void App::voice_end() {
    if (voice_.phase() != Voice::Phase::Listening) return;
    voice_.stop();
    voice_say(1, "Writing what you said", "", 0);
}

void App::voice_drop() {
    voice_held_ = false;
    voice_pending_.clear();
    if (voice_.phase() != Voice::Phase::Idle) {
        voice_.cancel();
        return voice_say(0, "Dropped", "", 1.2);
    }
    Rwidget_set_visibility(id("voice.pill"), R_COLLAPSED);
}

// Every key of the window passes here first. True: the key was voice's.
bool App::voice_key(const REvent* event) {
    if (splash_.active()) return false;
    const bool space = event->key == R_KEY_SPACE;
    if (event->type == R_EVENT_KEY_UP) {
        if (!space || !voice_held_) return false;
        voice_held_ = false;
        // A hold ends on letting go; a tap leaves it listening until the next one.
        const bool held = std::chrono::steady_clock::now() - voice_pressed_ > std::chrono::milliseconds(350);
        if (voice_.phase() == Voice::Phase::Listening) {
            if (held) voice_end();
            else voice_say(3, Rlabel_get_text(id("voice.text")), "Ctrl+Space to finish · Esc to drop it", 0);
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
    if (!space || !(event->modifiers & R_MOD_CTRL) || (event->modifiers & (R_MOD_ALT | R_MOD_SUPER))) return false;
    if (event->repeat || voice_held_) return true;
    if (voice_.phase() == Voice::Phase::Listening) {
        voice_end();
        return true;
    }
    if (voice_.phase() == Voice::Phase::Writing) return true;
    voice_held_ = true;
    const auto focused = Rwindow_get_focused_widget(window_);
    if (event->modifiers & R_MOD_SHIFT) voice_begin(VoiceFor::Captain, R_INVALID_ID, "");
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
    if (name == "voice.check") {
        setup_voice();
        refresh_voice_settings();
    } else if (name == "voice.fix") {
        if (!voice_status().installed) Ropen_url("https://voxtype.io");
        else {
            run_detached("systemctl --user start voxtype");
            set_text(id("settings.voice.detail"), "Starting Voxtype. Check again in a moment.");
        }
    } else if (voice_.phase() == Voice::Phase::Listening) {
        voice_end();   // the microphone, clicked again, and any of the commands while it listens
    } else if (voice_.phase() == Voice::Phase::Writing) {
    } else if (name == "voice.order") {
        voice_begin(VoiceFor::Order, R_INVALID_ID, "");
    } else if (name == "voice.captain") {
        voice_begin(VoiceFor::Captain, R_INVALID_ID, "");
    } else if (name == "voice.toggle") {
        voice_held_ = false;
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
    if (voice_.phase() != Voice::Phase::Idle) {
        std::string text;
        const auto heard = voice_.poll(text);
        if (voice_.phase() == Voice::Phase::Listening) {
            const int seconds = static_cast<int>(voice_.seconds());
            static const char* titles[] = {"Listening", "Listening for an order", "Listening for the Captain"};
            set_text(id("voice.text"), std::string(titles[static_cast<int>(voice_for_)]) + " · " + std::to_string(seconds / 60) + ":" + (seconds % 60 < 10 ? "0" : "") + std::to_string(seconds % 60));
        } else if (voice_.phase() == Voice::Phase::Writing && voice_tone_ != 1) {
            voice_say(1, "Writing what you said", "", 0);   // Voxtype stopped by itself
        }
        if (heard == Voice::Heard::Text) voice_heard(text);
        else if (heard == Voice::Heard::Silence) voice_say(0, "Nothing was heard", "", 2.0);
        else if (heard == Voice::Heard::Failed) voice_say(3, "Voxtype gave nothing back", "see Settings, Voice", 5.0);
        if (heard != Voice::Heard::Nothing) voice_held_ = false;
        voice_paint();
        return;
    }
    voice_paint();
    if (voice_until_ != std::chrono::steady_clock::time_point{} && std::chrono::steady_clock::now() > voice_until_ && voice_pending_.empty()) {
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
    if (what == VoiceFor::Captain && !(captain_open() && project_view())) {
        if (!captain_open()) open_captain();
        encore_pending_.push_back([this, words] { ask_captain(words); });
        return voice_say(2, "Asked the Captain", cut_to(words, 60), 2.5);
    }
    const auto field = what == VoiceFor::Captain ? id("captain.ask") : voice_field_;
    if (!writes(field)) return voice_say(0, "Heard, with nowhere to write it", cut_to(words, 60), 4.0);
    write_into(field, voice_composer_text(words));
    Rwidget_set_visibility(id("voice.pill"), R_COLLAPSED);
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
    }
    set_text(id("settings.voice.state"), state);
    set_text(id("settings.voice.detail"), detail);
    Rwidget_set_visibility(fix, status.installed && status.running ? R_COLLAPSED : R_VISIBLE);
}

}
