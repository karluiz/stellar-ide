// Automata in the app: a chat with the forge, where the person says who they need and an automaton is
// born with that purpose, and a pane beside it with everyone who lives in this workspace: how each
// feels, the goals it set itself, its journal, and what waits for the person. Their hearts beat in the
// login service (stellar-ide serve, remote_server.cpp); this page gives its orders through the files of
// .stellar/automata/ (src/core/automata.hpp).

#include "app.hpp"

#include "automata.hpp"
#include "controls.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <functional>
#include <set>

namespace stellar {
namespace {

constexpr double kLimits[] = {5.0, 10.0, 20.0, 40.0, 65.0};
constexpr double kEnergies[] = {1.0, 2.0, 3.0, 5.0, 8.0, 10.0, 15.0, 20.0, 30.0, 50.0};
constexpr int kLastEnergy = 9;

template <typename T, size_t N>
int nearest(const T (&choices)[N], double value) {
    int best = 0;
    for (size_t i = 1; i < N; ++i) if (std::abs(choices[i] - value) < std::abs(choices[best] - value)) best = static_cast<int>(i);
    return best;
}

std::string ago(std::int64_t at, std::int64_t now) {
    const auto seconds = std::max<std::int64_t>(0, now - at);
    return seconds < 60 ? "now" : seconds < 3600 ? std::to_string(seconds / 60) + "m"
         : seconds < 86400 ? std::to_string(seconds / 3600) + "h" : std::to_string(seconds / 86400) + "d";
}

std::string dollars(double amount) {
    char text[32];
    std::snprintf(text, sizeof(text), "$%.2f", amount);
    return text;
}

Rid label(Rid parent, const std::string& text, float size, const char* cls = nullptr, bool wrap = true) {
    const auto made = Rwidget_add_child(parent, Rlabel_create(text.c_str()));
    Rlabel_set_text_size(made, size);
    if (cls) Rwidget_set_class(made, cls);
    if (wrap) Rlabel_set_wrap(made, R_TRUE);
    return made;
}

} // namespace

namespace {
const char* const kAutomatonFiles[] = {"self.md", "goals.md", "journal.md"};

// How an automaton looks: one of the portraits (ui/portraits), androids drawn for Stellar. From its name;
// among those who live here no two share one while there are enough: each takes the one its name gives,
// or the next one free, in the order they are listed. What the person chose for it (self.md,
// "Face: ribbon") comes over that.
constexpr int kPortraits = 20;
const char* const kPortraitNames[kPortraits] = {"steel", "ribbon", "clockwork", "sentinel", "lacquer", "antenna", "flowers", "iron",
                                                "porcelain", "helmet", "brassmind", "nightglass", "slate", "onyx", "ember", "signal",
                                                "enamel", "crimson", "aqua", "frost"};
// The frames of its loop at rest and of its talk, and the frame of the talk from which it holds your eyes: the
// first eight turn their head to face you and hold from there; the others speak without turning (their ear
// module would leave the picture), so the whole clip is the hold. (tools/portraits/pack.py)
const int kCalmFrames[kPortraits] = {73, 51, 73, 73, 73, 41, 38, 42, 73, 73, 73, 73, 73, 22, 73, 73, 73, 73, 73, 29};
const int kTalkFrames[kPortraits] = {73, 73, 73, 73, 73, 73, 73, 73, 73, 73, 73, 73, 73, 36, 73, 73, 73, 73, 66, 73};
const int kTalkHold[kPortraits] = {40, 40, 40, 40, 40, 40, 40, 40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
constexpr int kSheetGrid = 9, kSheetCell = 128;
// Everyone's name and chosen face, in the order they are listed.
using FaceList = std::vector<std::pair<std::string, std::string>>;
std::intptr_t mark_seed(const FaceList& all, const std::string& name) {
    bool taken[kPortraits] = {};
    int index = static_cast<int>(std::hash<std::string>{}(name) % kPortraits);
    std::string chosen;
    for (const auto& [one, picked] : all) {
        int own = static_cast<int>(std::hash<std::string>{}(one) % kPortraits);
        for (int i = 0; i < kPortraits && taken[own]; ++i) own = (own + 1) % kPortraits;
        taken[own] = true;
        if (one == name) {
            index = own, chosen = picked;
            break;
        }
    }
    std::istringstream words(chosen);
    for (std::string word; words >> word;) {
        std::transform(word.begin(), word.end(), word.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        for (int i = 0; i < kPortraits; ++i) if (word == kPortraitNames[i]) index = i;
    }
    return 1 + index;
}

// The pictures of a portrait: its still, and the frames of its two clips (0 calm, 1 talk), each read
// from its sheet the first time it is shown and kept.
struct PortraitArt {
    Rid still = R_INVALID_ID;
    std::vector<Rid> clip[2];
    bool still_read = false, clip_read[2] = {false, false};
};
PortraitArt& portrait_art(int index) {
    static PortraitArt art[kPortraits];
    return art[std::clamp(index, 0, kPortraits - 1)];
}
Rid portrait_still(const std::filesystem::path& folder, int index) {
    auto& art = portrait_art(index);
    if (art.still_read) return art.still;
    art.still_read = true;
    try {
        const auto bytes = read_file(folder / (std::string(kPortraitNames[index]) + ".jpg"));
        int width = 0, height = 0;
        if (auto* pixels = Rimage_decode(bytes.data(), bytes.size(), &width, &height)) {
            art.still = Rtexture_create_from_pixels(pixels, width, height);
            Rpixels_free(pixels);
        }
    } catch (const std::exception&) {
    }
    return art.still;
}
const std::vector<Rid>& portrait_clip(const std::filesystem::path& folder, int index, int clip) {
    auto& art = portrait_art(index);
    if (art.clip_read[clip]) return art.clip[clip];
    art.clip_read[clip] = true;
    try {
        const auto bytes = read_file(folder / (std::string(kPortraitNames[index]) + (clip ? "-talk.jpg" : "-calm.jpg")));
        int width = 0, height = 0;
        if (auto* pixels = Rimage_decode(bytes.data(), bytes.size(), &width, &height)) {
            const int count = clip ? kTalkFrames[index] : kCalmFrames[index];
            if (width >= kSheetGrid * kSheetCell && height >= kSheetGrid * kSheetCell) {
                std::vector<uint8_t> cell(static_cast<size_t>(kSheetCell) * kSheetCell * 4);
                for (int i = 0; i < count; ++i) {
                    const int left = (i % kSheetGrid) * kSheetCell, top = (i / kSheetGrid) * kSheetCell;
                    for (int row = 0; row < kSheetCell; ++row)
                        std::copy_n(pixels + (static_cast<size_t>(top + row) * width + left) * 4, static_cast<size_t>(kSheetCell) * 4,
                                    cell.data() + static_cast<size_t>(row) * kSheetCell * 4);
                    art.clip[clip].push_back(Rtexture_create_from_pixels(cell.data(), kSheetCell, kSheetCell));
                }
            }
            Rpixels_free(pixels);
        }
    } catch (const std::exception&) {
    }
    return art.clip[clip];
}

// What its face shows. What it is doing comes first; at rest, the word it gave for how it feels.
enum Mood { kAsleep, kIdle, kThinking, kUneasy, kGlad, kWorking, kAngry, kCalling, kWaiting, kTired, kNewborn, kListening, kMoods };
int mark_mood(const std::string& doing, std::string feeling) {
    if (doing == "asleep") return kAsleep;
    if (doing == "tired") return kTired;
    if (doing == "thinking") return kThinking;
    if (doing == "listening") return kListening;
    if (doing == "working") return kWorking;
    if (doing == "needs you") return kCalling;
    if (doing == "waits for you") return kWaiting;
    if (doing == "newborn") return kNewborn;
    std::transform(feeling.begin(), feeling.end(), feeling.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const char* word : {"angry", "frustrated", "annoyed", "irritated", "furious", "mad", "exasperated", "fed up", "resentful"})
        if (feeling == word) return kAngry;
    for (const char* word : {"proud", "hopeful", "glad", "happy", "content", "satisfied", "confident", "eager", "excited", "pleased", "relieved",
                             "optimistic", "encouraged", "grateful", "joyful", "delighted", "energized", "motivated", "fulfilled"})
        if (feeling == word) return kGlad;
    for (const char* word : {"uneasy", "worried", "anxious", "stuck", "concerned", "troubled", "uncertain", "restless", "blocked",
                             "sad", "lost", "unsure", "nervous", "discouraged", "impatient", "wary", "conflicted", "overwhelmed", "useless"})
        if (feeling == word) return kUneasy;
    return kIdle;
}

std::string flat(std::string text) {
    std::replace(text.begin(), text.end(), '\n', ' ');
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

std::string form_of(const Automaton& who, const std::set<std::string>& skills) {
    std::string text = flat(who.purpose) + "\x1f" + flat(who.why) + "\x1f" + flat(who.never) + "\x1f" + who.notes + "\x1f" +
                       std::to_string(nearest(kEnergies, who.energy_usd)) + "\x1f";
    for (const auto& skill : skills) text += skill + ",";
    return text;
}

// The skills a workspace holds, by name: Stellar's own, and those other tools keep there.
std::vector<std::string> skills_here(const std::filesystem::path& root) {
    std::set<std::string> names;
    std::error_code error;
    for (const auto& skill : workspace_skills(root)) names.insert(skill.name);
    for (const char* place : {".claude/skills"}) {
        for (std::filesystem::directory_iterator entry(root / place, error), end; !error && entry != end; entry.increment(error)) {
            if (std::filesystem::exists(entry->path() / "SKILL.md", error)) names.insert(entry->path().filename().string());
        }
    }
    return {names.begin(), names.end()};
}
} // namespace


namespace {
// The forge's brief, where the agents are: written when it is not there, or is an older one.
void write_automata_brief(const std::filesystem::path& root) {
    std::error_code error;
    const auto brief = root / ".stellar" / "agents" / "automata.md";
    std::filesystem::create_directories(brief.parent_path(), error);
    if (!std::filesystem::exists(brief, error) || read_file(brief).find("stellar:automata 5") == std::string::npos) write_file(brief, automata_agent_definition());
}
} // namespace

bool App::automata_action(const std::string& name) {
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    if (name == "nav.automata") open_automata_view();
    else if (name == "automata.toggle" || name == "automata.limits") {
        if (automata_loading_) return true;
        Automata automata(workspace_.root());
        automata.load();
        auto settings = automata.settings();
        if (name == "automata.toggle") settings.on = !settings.on;
        settings.day_limit_usd = kLimits[std::clamp(Rcombo_box_get_selected(id("automata.limit")), 0, 4)];
        automata.set_settings(settings, now);
        if (name == "automata.toggle") {
            set_status(settings.on ? "They are awake · each heart beats at its own time" : "They are asleep · no heart beats until you wake them");
        }
        automata_shown_.clear();
        refresh_automata();
    }
    else if (name == "automata.check") {
        if (automata_loading_) return true;
        Automata automata(workspace_.root());
        automata.load();
        auto settings = automata.settings();
        const char* text = Rtext_input_get_text(id("automata.check"));
        settings.check = text ? text : "";
        automata.set_settings(settings, now);
        set_status(settings.check.find_first_not_of(" \t") == std::string::npos ? "No check is set · a change is only read before it opens"
                                                                                : "Stellar runs it on every change before its pull request opens");
        automata_shown_.clear();
    }
    else if (name == "automata.wake") {
        Automata(workspace_.root()).ask_wake();
        set_status("Their hearts beat now, one after the other");
    }
    else if (name == "automata.stop") {
        Automata(workspace_.root()).ask_stop();
        set_status("Stopping what is under way · a change half made is discarded");
    }
    else if (name == "automata.new") {
        if (lead_process_->running() || wiki_process_->running()) {
            set_status("This talk is working · make another when it ends");
        } else {
            new_thread();
            change_lead_agent("automata");
            if (run_mode_ != RunMode::Build) select_run_mode(0);
            automata_pane_open_ = false;
            refresh_chat_empty();
            pump_automata();
            set_status("");
            Rwidget_focus(id("composer"));
        }
    }
    else if (name == "automaton.file.self" || name == "automaton.file.goals" || name == "automaton.file.journal") {
        const int file = name == "automaton.file.self" ? 0 : name == "automaton.file.goals" ? 1 : 2;
        if (file != automaton_file_ && std::string(Rtext_editor_get_text(id("automaton.text"))) != automaton_text_base_) {
            set_status("The text is not saved · save it first, or undo your changes");
        } else {
            automaton_file_ = file;
            refresh_automaton_page();
        }
    }
    else if (name == "automaton.file.save") {
        if (automaton_slug_.empty()) return true;
        Automata automata(workspace_.root());
        const std::string text = Rtext_editor_get_text(id("automaton.text"));
        try {
            const auto folder = automata.folder() / automaton_slug_;
            write_file(folder / kAutomatonFiles[automaton_file_], text);
            automaton_text_base_ = text;
            // (its goals and its journal are its own: it is told at its next heartbeat that its person changed them)
            if (automaton_file_ != 0) {
                std::ofstream order(automata.folder() / ("edited." + automaton_slug_), std::ios::app);
                order << (automaton_file_ == 1 ? "goals" : "journal") << "\n";
            }
            set_status(std::string("Saved ") + kAutomatonFiles[automaton_file_] + " · it reads it at its next heartbeat");
        } catch (const std::exception& failed) {
            set_status(std::string("Could not save: ") + failed.what());
        }
        refresh_automaton_page();
    }
    else if (name == "automaton.face.open") open_automaton_faces();
    else if (name == "automaton.form.save") {
        if (automaton_slug_.empty()) return true;
        Automata automata(workspace_.root());
        try {
            bool lives = false;
            for (auto who : automata.automatons()) {
                if (who.slug != automaton_slug_) continue;
                lives = true;
                who.purpose = Rtext_editor_get_text(id("automaton.purpose"));
                who.why = Rtext_editor_get_text(id("automaton.why"));
                who.never = Rtext_editor_get_text(id("automaton.never"));
                who.notes = Rtext_editor_get_text(id("automaton.notes"));
                who.energy_usd = kEnergies[std::clamp(Rcombo_box_get_selected(id("automaton.energy")), 0, kLastEnergy)];
                who.skills.assign(automaton_skills_.begin(), automaton_skills_.end());
                if (flat(who.purpose).empty()) {
                    set_status("It needs a purpose: one sentence of what it is for");
                    Rwidget_focus(id("automaton.purpose"));
                    return true;
                }
                automata.save_self(who);
                set_status(who.name + " is saved · it reads this at its next heartbeat");
                Rwidget_play_transition(id("automaton.mark"), R_TRANSITION_POP, 0.0f);
            }
            if (lives) automaton_form_base_ = "\x01";
        } catch (const std::exception& failed) {
            set_status(std::string("Could not save: ") + failed.what());
        }
        refresh_automaton_page();
    }
    else if (name == "automata.service") {
        work_on("automata.service", "Working…", [this] {
            toggle_share_service();
            automata_shown_.clear();
            refresh_automata();
        });
    }
    else return false;
    return true;
}

// Automata opens as a conversation: the chat with the automata agent (the newest one, or a new one),
// in Chat itself, so the composer, dictation and Live are the ones the person knows. Its pane is beside it.
void App::open_automata_view() {
    if (lead_process_->running() || wiki_process_->running()) {
        // The chat on screen is working: Automata is shown beside it when it is the talk, and not opened over it.
        set_active_view(id("center.tabs"), 0);
        if (lead_agent_ != "automata") set_status("A chat is working · open Automata when it ends, or stop it");
        return;
    }
    const auto folder = workspace_.root() / ".stellar";
    std::error_code error;
    try {
        std::filesystem::create_directories(folder / "agents", error);
        std::filesystem::create_directories(folder / "automata", error);
        write_automata_brief(workspace_.root());
    } catch (const std::exception& failed) {
        set_status(std::string("Could not prepare Automata: ") + failed.what());
        return;
    }
    agents_ = workspace_.agents();
    set_sidebar_visibility(false, false);
    set_active_view(id("center.tabs"), 0);
    // The talk it had last, if there is one.
    const ConversationThread* last = nullptr;
    for (const auto& thread : thread_store_.threads()) {
        if (thread.agent == "automata" && !thread.archived && (!last || thread.updated_at > last->updated_at)) last = &thread;
    }
    if (last && last->id != current_thread_id_) open_thread(last->id);
    else if (!last && (lead_agent_ != "automata" || !current_thread_id_.empty())) {
        new_thread();
        change_lead_agent("automata");
        set_status("");
    }
    if (run_mode_ != RunMode::Build) select_run_mode(0);   // the forge writes who is born
    refresh_chat_empty();
    automata_shown_.clear();
    pump_automata();
    Rwidget_focus(id("composer"));
}

// How a talk with Automata opens: the awakening. A dark room, one presence in it, and it speaks
// first. Nothing else is on the page but what it already lives for, as small lights above the
// composer; the pane beside the chat stays away until the person talks or asks for it.
void App::show_automata_empty() {
    chat_empty_spacer_ = Rwidget_add_child(id("transcript"), Rwidget_create(R_WIDGET_SPACER));
    Rslot_set_fill(chat_empty_spacer_, 0.55f);
    chat_empty_ = Rwidget_add_child(id("transcript"), Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(chat_empty_, 6);
    const auto being = Rwidget_add_child(chat_empty_, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(being, 520.0f, 300.0f);
    Rwidget_set_hit_testable(being, R_FALSE);
    Rwidget_set_accessible_hidden(being, R_TRUE);
    Rslot_set_halign(being, R_HALIGN_FILL);
    Rslot_set_padding(being, 0, 0, 0, -34);   // its glow reaches under the words
    Rcustom_set_paint_callback(being, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto view = app.scene_view(widget);
        const float t = view.still ? 0.0f : view.time;
        float r = 1, g = 1, b = 1, a = 1;
        Rwidget_get_color(widget, R_COLOR_ACCENT, &r, &g, &b, &a);
        const float cx = width * 0.5f, cy = height * 0.46f;
        const int state = static_cast<int>(reinterpret_cast<intptr_t>(Rwidget_get_user_handle(widget))) - 1;
        const bool awake = state >= 100;
        const auto ring = [&](float radius, float alpha, float thickness) {
            constexpr int kParts = 96;
            for (int i = 0; i < kParts; ++i) {
                const float u = 6.2831853f * static_cast<float>(i) / kParts, v = 6.2831853f * static_cast<float>(i + 1) / kParts;
                Rdraw_line(painter, cx + radius * std::cos(u), cy + radius * std::sin(u), cx + radius * std::cos(v), cy + radius * std::sin(v), thickness, r, g, b, alpha);
            }
        };
        // It arrives: over the first second and a half it comes out of the dark.
        const float arrive = view.still ? 1.0f : std::clamp(t / 1.5f, 0.0f, 1.0f);
        const float here = arrive * arrive * (3.0f - 2.0f * arrive);
        // Its breath: slow while it sleeps, a living pace while it is awake.
        const float breath = 0.5f + 0.5f * std::sin(t * (awake ? 1.5f : 0.75f));
        // The room's only light is its own: a glow that fades into the dark around it.
        for (int i = 14; i >= 1; --i) {
            const float radius = 18.0f + 13.0f * static_cast<float>(i) + 6.0f * breath;
            Rdraw_circle(painter, cx, cy, radius, r, g, b, here * (awake ? 0.013f : 0.008f));
        }
        // What it says into the quiet: rings that leave it and fade.
        for (int i = 0; i < 4; ++i) {
            const float phase = std::fmod(t * (awake ? 0.20f : 0.10f) + static_cast<float>(i) / 4.0f, 1.0f);
            ring(26.0f + 96.0f * phase, here * (1.0f - phase) * (1.0f - phase) * (awake ? 0.42f : 0.20f), 1.2f);
        }
        // Itself.
        Rdraw_circle(painter, cx, cy, 34.0f + 6.0f * breath, r, g, b, here * (0.07f + 0.05f * breath));
        Rdraw_circle(painter, cx, cy, 21.0f + 3.0f * breath, r, g, b, here * 0.20f);
        Rdraw_circle(painter, cx, cy, 11.0f + 1.0f * breath, r, g, b, here);
    }, this);
    const auto words = [&](float size, const char* cls) {
        const auto made = Rwidget_add_child(chat_empty_, Rlabel_create(""));
        Rlabel_set_text_size(made, size);
        Rwidget_set_class(made, cls);
        Rlabel_set_wrap(made, R_TRUE);
        Rlabel_set_text_align(made, R_TEXT_ALIGN_CENTER);
        Rslot_set_halign(made, R_HALIGN_FILL);   // the whole column, its words in the middle
        return made;
    };
    chat_empty_title_ = words(30.0f, "title display");
    Rlabel_set_font(chat_empty_title_, display_font());
    chat_empty_line_ = words(15.0f, "muted");
    chat_empty_after_ = Rwidget_add_child(id("transcript"), Rwidget_create(R_WIDGET_SPACER));
    Rslot_set_fill(chat_empty_after_, 1.0f);
    // What it already lives for, just above the composer: a light and a name each.
    chat_empty_examples_ = Rwidget_add_child(id("transcript"), Rwidget_create(R_WIDGET_WRAP_BOX));
    Rslot_set_halign(chat_empty_examples_, R_HALIGN_CENTER);
    Rslot_set_padding(chat_empty_examples_, 0, 0, 0, 6);
    automata_lights_.clear();
    refresh_automata_empty();
}

// The one in the room is the one not born yet; those who already live here are the lights below.
void App::refresh_automata_empty() {
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    Automata automata(workspace_.root());
    automata.load();
    const auto all = automata.to_json(now)["automatons"];
    const bool on = automata.settings().on;
    const std::string title = "I'm here. I don't have a purpose yet.";
    const std::string line = all.empty() ? "Tell me what I should live for. What I do about it will be mine to decide."
                                         : "Tell me what I should live for. The others go on with their own lives.";
    if (const char* shown = Rlabel_get_text(chat_empty_title_); !shown || title != shown) Rlabel_set_text(chat_empty_title_, title.c_str());
    if (const char* shown = Rlabel_get_text(chat_empty_line_); !shown || line != shown) Rlabel_set_text(chat_empty_line_, line.c_str());
    const auto being = Rwidget_get_child(chat_empty_, 0);
    const auto handle = reinterpret_cast<void*>(static_cast<intptr_t>((on ? 100 : 0) + 1));
    if (Rwidget_get_user_handle(being) != handle) {
        Rwidget_set_user_handle(being, handle);
        Rwidget_invalidate(being);
    }

    // The lights: drawn again only when who lives here, or how they are, changed.
    std::string key;
    for (const auto& who : all) key += who.value("name", "") + "\n" + who.value("doing", "") + "\n" + who.value("feeling", "") + ";";
    if (key == automata_lights_ || !Rwidget_is_valid(chat_empty_examples_)) return;
    automata_lights_ = key;
    Rwidget_clear_children(chat_empty_examples_);
    if (all.empty()) return;
    const auto head = label(chat_empty_examples_, "THEY LIVE HERE", 11, "section", false);
    Rslot_set_valign(head, R_VALIGN_CENTER);
    Rslot_set_padding(head, 0, 0, 10, 0);
    for (const auto& who : all) {
        const std::string doing = who.value("doing", ""), feeling = who.value("feeling", "");
        const bool needs = doing == "needs you" || doing == "waits for you", asleep = doing == "asleep" || doing == "tired";
        std::string name = who.value("name", "");
        if (name.size() > 30) name = name.substr(0, 29) + "…";
        const auto light = Rwidget_add_child(chat_empty_examples_, controls::button(((needs ? "■  " : asleep ? "○  " : "●  ") + name).c_str(), controls::Button::Inline));
        Rbutton_set_style(light, R_BUTTON_FLAT);
        Rwidget_set_color_role(light, R_COLOR_TEXT, needs ? R_COLOR_WARNING : asleep ? R_COLOR_TEXT_DISABLED : R_COLOR_TEXT, 1.0f);
        Rwidget_set_tooltip(light, ((needs ? "It " + doing : asleep ? std::string("Asleep") : feeling.empty() ? std::string("Awake") : "Feels " + feeling) + " · show who lives here").c_str());
        Rbutton_set_clicked_callback(light, [](Rid, void* user) {
            auto& app = *static_cast<App*>(user);
            app.automata_pane_open_ = true;
            app.pump_automata();
        }, this);
    }
}

void App::pump_automata() {
    pump_automata_folds();
    const int center = active_view(id("center.tabs"));
    // The pane is beside every chat that is with the automata agent.
    const bool talk = center == 0 && lead_agent_ == "automata";
    if (!talk) automata_pane_open_ = false;
    static bool was_talk = false;
    if (talk != was_talk) {
        was_talk = talk;
        Rwidget_set_visibility(id("automata.header"), talk ? R_VISIBLE : R_COLLAPSED);
        // (a talk the app opened by itself, as when it starts where it was left, never went through open_automata_view)
        if (talk) { try { write_automata_brief(workspace_.root()); } catch (const std::exception&) {} }
        refresh_navigation();   // the sidebar says Automata while the chat is its talk
    }
    // In the awakening the room is its alone: the pane comes with the conversation, or when a light is pressed.
    const bool room = talk && chat_empty_automata_ && Rwidget_is_valid(chat_empty_) && !automata_pane_open_;
    const bool beside = talk && !room;
    const auto pane = id("automata.pane");
    if ((Rwidget_get_visibility(pane) == R_VISIBLE) != beside) {
        Rwidget_set_visibility(pane, beside ? R_VISIBLE : R_COLLAPSED);
        automata_shown_.clear();
        automata_cards_arrive_ = beside;
        refresh_navigation();
        if (beside) refresh_automata();
    }
    if (!talk) {
        if (center == 3 && active_view(id("more.tabs")) == kAutomatonView) {
            static auto next_page = std::chrono::steady_clock::time_point{};
            const auto at = std::chrono::steady_clock::now();
            if (at >= next_page) {
                next_page = at + std::chrono::milliseconds(1500);
                refresh_automaton_page();
            }
        }
        return;
    }
    static auto next = std::chrono::steady_clock::time_point{};
    const auto now = std::chrono::steady_clock::now();
    if (now < next) return;
    next = now + std::chrono::seconds(1);
    automata_birth_from_talk();
    refresh_automata();
    if (talk && chat_empty_automata_ && Rwidget_is_valid(chat_empty_)) refresh_automata_empty();
}

// A birth does not depend on the agent remembering to write the file. When a turn of the talk has ended,
// nobody was born since the talk began, and the agent is not waiting for an answer, the person's own
// words are handed to whoever runs the loop, and someone is born from them (Automata::ask_birth).
void App::automata_birth_from_talk() {
    if (lead_process_->running() || wiki_process_->running() || current_thread_id_.empty()) return;
    if (automata_asked_.count(current_thread_id_)) return;
    const auto* thread = thread_store_.find(current_thread_id_);
    if (!thread || thread->agent != "automata" || thread->failed || thread->messages.empty()) return;
    std::string words, answer;
    std::int64_t began = 0;
    for (const auto& message : thread->messages) {
        if (message.has_close) continue;
        if (message.user) {
            if (began == 0) began = message.at;
            words += (words.empty() ? "" : "\n") + message.text;
            answer.clear();
        } else if (!message.text.empty()) {
            answer = message.text;
        }
    }
    if (words.empty() || answer.empty() || began == 0) return;   // no turn has ended yet
    while (!answer.empty() && std::isspace(static_cast<unsigned char>(answer.back()))) answer.pop_back();
    if (!answer.empty() && answer.back() == '?') return;         // it asked something: the talk goes on
    automata_asked_.insert(current_thread_id_);
    // Was someone born since the talk began? Then the agent did it.
    Automata automata(workspace_.root());
    std::error_code error;
    for (std::filesystem::directory_iterator entry(automata.folder(), error), end; !error && entry != end; entry.increment(error)) {
        const auto self = entry->path() / "self.md";
        if (!std::filesystem::exists(self, error)) continue;
        const auto written = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::file_clock::to_sys(std::filesystem::last_write_time(self, error)).time_since_epoch()).count();
        if (written >= began - 5) return;
    }
    try {
        automata.ask_birth(words);
        const bool runs = !SchedulerLock(workspace_.root(), "", "automata.lock").holder().empty();
        set_status(runs ? "Someone is being born from your words · they appear beside the talk in a moment"
                        : "Your words are kept · someone is born from them once the background service runs");
        automata_shown_.clear();
    } catch (const std::exception& failed) {
        set_status(std::string("Could not ask for the birth: ") + failed.what());
    }
}

// An automaton's portrait: an android drawn for Stellar, moving. It has two clips: calm, the loop it keeps
// while nothing asks for you, and talk, where it turns its head to face you, holds your eyes and speaks.
// It faces you while it needs you, holds something for you, is glad or newborn, and while the pointer is
// over it; it goes back the way it came. What it is doing is drawn over the picture (see mark_mood):
//   asleep    still and dark, and z's rise from it
//   thinking  three dots run in a small badge
//   working   a spinner turns in the badge
//   calling   an amber ring goes out, and a sign bobs
//   waiting   a green tick
//   angry     a red wash that beats, and it shakes in bursts
//   uneasy    its edge flickers
//   glad      sparkles twinkle beside it
//   tired     dim, and slow
//   newborn   a line of light sweeps down it
// One clip gives way to the other through a short fade. The widget's handle holds
// ((seed * 16 + mood) * 1024 + colour role); no seed is the dashed place of one not born; mood 14 and 15 are
// the still choices of the picker (14 the one it has). The time is the app's, not the widget's, so a card
// made again goes on where it was.
void App::paint_automaton_mark(Rid widget, RPainter* painter, float width, float height, void* user) {
    auto& app = *static_cast<App*>(user);
    const auto packed = reinterpret_cast<intptr_t>(Rwidget_get_user_handle(widget));
    const auto seed = packed / 16384;
    int mood = static_cast<int>((packed / 1024) % 16);
    const auto look = seed ? seed - 1 : 0;
    float r = 1, g = 1, b = 1, a = 1;
    const auto role = static_cast<RColorRole>(packed % 1024);
    Rwidget_get_color(widget, role, &r, &g, &b, &a);
    const float unit = std::min(width, height) / 100.0f, left = (width - 100.0f * unit) * 0.5f, top = (height - 100.0f * unit) * 0.5f;
    if (!seed) {
        constexpr int kParts = 48;
        for (int i = 0; i < kParts; i += 2) {
            const float p = 6.2831853f * static_cast<float>(i) / kParts, q = 6.2831853f * static_cast<float>(i + 1) / kParts;
            Rdraw_line(painter, left + (50 + 46 * std::cos(p)) * unit, top + (50 + 46 * std::sin(p)) * unit, left + (50 + 46 * std::cos(q)) * unit,
                       top + (50 + 46 * std::sin(q)) * unit, 1.0f, r, g, b, 0.4f);
        }
        Rdraw_circle(painter, left + 50 * unit, top + 50 * unit, 3.0f, r, g, b, 0.5f);
        return;
    }
    const bool portrait = mood >= 14, chosen = mood == 14;
    if (portrait) mood = kIdle;
    const int index = static_cast<int>(look % kPortraits);
    const bool off = role != R_COLOR_ACCENT;   // Automata is off, or it sleeps
    const bool moves = !portrait && mood != kAsleep && !(off && mood != kTired) && !Raccessibility_get_reduce_motion();
    const double clock = app.scene_clock_;
    const auto folder = app.catalog_.directory().parent_path() / "portraits";
    const float side = std::min(width, height), ox = (width - side) * 0.5f, oy = (height - side) * 0.5f, round = side * 0.26f;
    Rid frame = portrait_still(folder, index), under = R_INVALID_ID;
    float blend = 1.0f;
    if (moves) {
        app.scene_painted_ = true;   // asks for the next frame
        struct Play { int clip = 0, way = 1; float at = 0.0f; double seen = -1.0, turned = -10.0; Rid before = R_INVALID_ID, shown = R_INVALID_ID; };
        static std::map<std::intptr_t, Play> plays;
        auto& play = plays[seed];
        float pace = mood == kTired ? 0.5f : mood == kAngry ? 1.4f : mood == kUneasy || mood == kWorking ? 1.2f : 1.0f;
        const float step = play.seen < 0.0 ? 0.0f : static_cast<float>(std::clamp(clock - play.seen, 0.0, 0.1)) * 24.0f * pace;
        play.seen = clock;
        float x = 0, y = 0, w = 0, h = 0;
        Rwidget_get_rect(widget, &x, &y, &w, &h);
        const bool over = Rwindow_is_active(app.window_) && app.scene_mouse_x_ >= x - 16.0f && app.scene_mouse_x_ <= x + w + 16.0f
                          && app.scene_mouse_y_ >= y - 16.0f && app.scene_mouse_y_ <= y + h + 16.0f;
        const bool faces = over || mood == kCalling || mood == kWaiting || mood == kGlad || mood == kNewborn || mood == kListening;
        const auto& calm = portrait_clip(folder, index, 0);
        if (play.clip == 0) {
            const auto& talk = faces ? portrait_clip(folder, index, 1) : calm;
            if (faces && !talk.empty()) {
                play.clip = 1, play.at = 0.0f, play.way = 1, play.turned = clock, play.before = play.shown;
            } else if (!calm.empty()) {
                const float last = static_cast<float>(calm.size() - 1);
                play.at += step * static_cast<float>(play.way);
                if (play.at >= last) play.at = last, play.way = -1;
                else if (play.at <= 0.0f) play.at = 0.0f, play.way = 1;
            }
        } else {
            const auto& talk = portrait_clip(folder, index, 1);
            const float last = static_cast<float>(talk.empty() ? 0 : talk.size() - 1), hold = std::min(last, static_cast<float>(kTalkHold[index]));
            if (faces) {
                play.at += step * static_cast<float>(play.way);
                if (play.at >= last) play.at = last, play.way = -1;
                else if (play.way < 0 && play.at <= hold && (hold > 0.0f || play.at <= 0.0f)) play.at = hold, play.way = 1;
            } else {
                play.at -= step * 1.5f;
                if (play.at <= 0.0f) play.clip = 0, play.at = 0.0f, play.way = 1, play.turned = clock, play.before = play.shown;
            }
        }
        const auto& frames = portrait_clip(folder, index, play.clip);
        if (!frames.empty()) frame = frames[std::min(frames.size() - 1, static_cast<size_t>(std::lround(std::max(0.0f, play.at))))];
        play.shown = frame;
        blend = static_cast<float>(std::clamp((clock - play.turned) / 0.3, 0.0, 1.0));
        if (blend < 1.0f) under = play.before;
    }
    const float beat = static_cast<float>(clock);
    float tint_r = 1.0f, tint_g = 1.0f, tint_b = 1.0f, shake = 0.0f;
    if (mood == kAsleep) tint_r = 0.40f, tint_g = 0.42f, tint_b = 0.50f;
    else if (off) tint_r = tint_g = tint_b = 0.55f;
    else if (mood == kTired) tint_r = tint_g = tint_b = 0.78f;
    else if (mood == kAngry) {
        const float hot = 0.5f + 0.5f * std::sin(beat * 9.0f);
        tint_g = 0.82f - 0.14f * hot, tint_b = 0.80f - 0.14f * hot;
        const float burst = std::fmod(beat, 2.2f);
        if (moves && burst > 1.6f) shake = std::sin(burst * 46.0f) * side * 0.02f;
    }
    if (frame == R_INVALID_ID) {
        Rdraw_rect(painter, ox, oy, side, side, round, r, g, b, 0.25f);
    } else {
        if (under != R_INVALID_ID) Rdraw_image_rounded(painter, under, ox + shake, oy, side, side, round, tint_r, tint_g, tint_b, 1.0f);
        Rdraw_image_rounded(painter, frame, ox + shake, oy, side, side, round, tint_r, tint_g, tint_b, under != R_INVALID_ID ? blend : 1.0f);
    }
    if (portrait) {
        if (chosen) Rdraw_rect_outline(painter, ox, oy, side, side, round, std::max(2.0f, side * 0.05f), r, g, b, 1.0f);
        return;
    }
    // What it is doing, over the picture.
    float wr = 0, wg = 0, wb = 0, wa = 1, ink_r = 1, ink_g = 1, ink_b = 1, ink_a = 1;
    Rtheme_get_color(R_COLOR_PANEL, &wr, &wg, &wb, &wa);
    Rwidget_get_color(widget, R_COLOR_TEXT, &ink_r, &ink_g, &ink_b, &ink_a);
    const float bx = ox + 84.0f * unit, by = oy + 84.0f * unit, br = 15.0f * unit;   // the badge, at its lower right
    const auto badge = [&](float cr, float cg, float cb) {
        Rdraw_circle(painter, bx, by, br + 3.0f * unit, wr, wg, wb, 1.0f);
        Rdraw_circle(painter, bx, by, br, cr, cg, cb, 1.0f);
    };
    const float line = std::max(1.4f, 3.2f * unit);
    switch (mood) {
    case kAsleep:
        for (int i = 0; i < 2; ++i) {
            const float t = moves || off ? std::fmod(beat * 0.35f + static_cast<float>(i) * 0.5f, 1.0f) : 0.3f + 0.4f * static_cast<float>(i);
            const float zx = ox + (70.0f + 14.0f * t) * unit, zy = oy + (30.0f - 22.0f * t) * unit, zs = (5.0f + 4.0f * t) * unit, za = std::sin(t * 3.14159f);
            Rdraw_line(painter, zx, zy, zx + zs, zy, line * 0.8f, ink_r, ink_g, ink_b, za);
            Rdraw_line(painter, zx + zs, zy, zx, zy + zs, line * 0.8f, ink_r, ink_g, ink_b, za);
            Rdraw_line(painter, zx, zy + zs, zx + zs, zy + zs, line * 0.8f, ink_r, ink_g, ink_b, za);
        }
        if (Raccessibility_get_reduce_motion() == 0) app.scene_painted_ = true;
        break;
    case kThinking:
    case kListening:
        badge(wr, wg, wb);
        Rdraw_rect_outline(painter, bx - br, by - br, br * 2.0f, br * 2.0f, br, std::max(1.0f, 1.6f * unit), r, g, b, 0.9f);
        for (int i = 0; i < 3; ++i) {
            const float up = std::max(0.0f, std::sin(beat * 5.0f - static_cast<float>(i) * 0.9f));
            Rdraw_circle(painter, bx + (static_cast<float>(i) - 1.0f) * 7.0f * unit, by - up * 3.0f * unit, 2.4f * unit, r, g, b, 0.45f + 0.55f * up);
        }
        break;
    case kWorking: {
        badge(wr, wg, wb);
        constexpr int kParts = 10;
        for (int i = 0; i < kParts; ++i) {
            const float p = beat * 6.0f + 6.2831853f * static_cast<float>(i) / kParts, q = p + 6.2831853f / kParts * 0.8f;
            Rdraw_line(painter, bx + std::cos(p) * br * 0.72f, by + std::sin(p) * br * 0.72f, bx + std::cos(q) * br * 0.72f, by + std::sin(q) * br * 0.72f,
                       line, r, g, b, static_cast<float>(i + 1) / kParts);
        }
        break;
    }
    case kCalling: {
        const float out = std::fmod(beat * 0.7f, 1.0f);
        Rdraw_rect_outline(painter, ox - out * 8.0f * unit, oy - out * 8.0f * unit, side + out * 16.0f * unit, side + out * 16.0f * unit,
                           round + out * 8.0f * unit, std::max(1.5f, 3.0f * unit), 0.96f, 0.72f, 0.30f, 1.0f - out);
        Rdraw_rect_outline(painter, ox, oy, side, side, round, std::max(1.5f, 3.0f * unit), 0.96f, 0.72f, 0.30f, 1.0f);
        const float bob = std::sin(beat * 6.0f) * 2.5f * unit;
        Rdraw_circle(painter, bx, by + bob, br + 3.0f * unit, wr, wg, wb, 1.0f);
        Rdraw_circle(painter, bx, by + bob, br, 0.96f, 0.72f, 0.30f, 1.0f);
        Rdraw_line(painter, bx, by + bob - 7.5f * unit, bx, by + bob + 1.5f * unit, line, 0.09f, 0.07f, 0.04f, 1.0f);
        Rdraw_circle(painter, bx, by + bob + 7.0f * unit, line * 0.62f, 0.09f, 0.07f, 0.04f, 1.0f);
        break;
    }
    case kWaiting:
        Rdraw_rect_outline(painter, ox, oy, side, side, round, std::max(1.5f, 3.0f * unit), 0.37f, 0.82f, 0.54f, 0.95f);
        badge(0.37f, 0.82f, 0.54f);
        Rdraw_line(painter, bx - 6.5f * unit, by + 0.5f * unit, bx - 2.0f * unit, by + 5.0f * unit, line, 0.05f, 0.14f, 0.09f, 1.0f);
        Rdraw_line(painter, bx - 2.0f * unit, by + 5.0f * unit, bx + 6.5f * unit, by - 4.5f * unit, line, 0.05f, 0.14f, 0.09f, 1.0f);
        break;
    case kAngry:
        Rdraw_rect_outline(painter, ox + shake, oy, side, side, round, std::max(1.5f, 3.0f * unit), 1.0f, 0.35f, 0.30f, 0.55f + 0.45f * std::sin(beat * 9.0f));
        break;
    case kUneasy: {
        const float falter = std::fmod(beat, 1.7f) < 0.25f || (std::fmod(beat, 1.7f) > 0.9f && std::fmod(beat, 1.7f) < 1.05f) ? 0.15f : 0.8f;
        Rdraw_rect_outline(painter, ox, oy, side, side, round, std::max(1.2f, 2.4f * unit), 0.96f, 0.72f, 0.30f, falter);
        break;
    }
    case kGlad:
        for (int i = 0; i < 3; ++i) {
            static const float kAt[3][2] = {{88.0f, 16.0f}, {12.0f, 30.0f}, {90.0f, 62.0f}};
            const float t = 0.5f + 0.5f * std::sin(beat * 4.0f + static_cast<float>(i) * 2.1f), arm = (2.0f + 5.0f * t) * unit;
            const float sx = ox + kAt[i][0] * unit, sy = oy + kAt[i][1] * unit;
            Rdraw_line(painter, sx - arm, sy, sx + arm, sy, line * 0.8f, 1.0f, 0.93f, 0.62f, t);
            Rdraw_line(painter, sx, sy - arm, sx, sy + arm, line * 0.8f, 1.0f, 0.93f, 0.62f, t);
        }
        break;
    case kNewborn: {
        const float down = std::fmod(beat * 0.45f, 1.0f);
        Rdraw_rect(painter, ox + 6.0f * unit, oy + (6.0f + 88.0f * down) * unit, side - 12.0f * unit, std::max(1.5f, 2.5f * unit), 1.0f, r, g, b, std::sin(down * 3.14159f));
        Rdraw_rect_outline(painter, ox, oy, side, side, round, std::max(1.2f, 2.4f * unit), r, g, b, 0.8f);
        break;
    }
    default:
        break;
    }
}

Rid App::automata_mark(Rid parent, std::intptr_t seed, RColorRole role, int mood) {
    const auto mark = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(mark, 64.0f, 64.0f);
    Rwidget_set_hit_testable(mark, R_FALSE);
    Rwidget_set_accessible_hidden(mark, R_TRUE);
    Rslot_set_valign(mark, R_VALIGN_TOP);
    Rwidget_set_user_handle(mark, reinterpret_cast<void*>((seed * 16 + mood) * 1024 + static_cast<intptr_t>(role)));
    Rcustom_set_paint_callback(mark, &App::paint_automaton_mark, this);
    return mark;
}

Rid App::automaton_chat_sign(Rid parent, const ConversationThread& thread) {
    if (thread.agent != "automata") return R_INVALID_ID;
    // (who lives here is read from their folders: once for a list drawn in one go)
    static std::vector<Automaton> living;
    static std::filesystem::path home;
    static std::chrono::steady_clock::time_point read{};
    const auto now = std::chrono::steady_clock::now();
    if (home != workspace_.root() || now - read > std::chrono::seconds(2)) {
        home = workspace_.root();
        read = now;
        try { living = Automata(home).automatons(); } catch (const std::exception&) { living.clear(); }
    }
    const auto plain = [](std::string text) {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    };
    FaceList names;
    for (const auto& one : living) names.emplace_back(one.name, one.face);
    // Whose talk it is: the one its title names, or the one whose folder it wrote.
    const Automaton* whose = nullptr;
    const auto title = plain(thread.title);
    for (const auto& one : living) if (!whose && !one.name.empty() && title.find(plain(one.name)) != std::string::npos) whose = &one;
    for (const auto& one : living) if (!whose && thread.transcript.find("automata/" + one.slug + "/") != std::string::npos) whose = &one;
    const auto sign = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(sign, 20.0f, 20.0f);
    Rwidget_set_hit_testable(sign, R_FALSE);
    Rwidget_set_accessible_hidden(sign, R_TRUE);
    Rslot_set_valign(sign, R_VALIGN_CENTER);
    // (mood 15: its portrait as a still, as the picker shows it)
    const std::intptr_t seed = whose ? mark_seed(names, whose->name) : 0;
    Rwidget_set_user_handle(sign, reinterpret_cast<void*>((seed * 16 + (whose ? 15 : 1)) * 1024 + static_cast<intptr_t>(whose ? R_COLOR_ACCENT : R_COLOR_TEXT_DISABLED)));
    Rcustom_set_paint_callback(sign, &App::paint_automaton_mark, this);
    return sign;
}

// A switch of their minds: the track, a light under the one the pointer is over, and the thumb, which
// stretches towards the chosen one (its leading edge runs ahead and bounces, its trailing edge follows).
void App::paint_mind_switch(Rid widget, RPainter* painter, float width, float height, void* user) {
    auto& app = *static_cast<App*>(user);
    const char* name = Rwidget_get_name(widget);
    const auto found = app.automata_minds_.find(name ? std::string(name).substr(std::string("automata.mind.thumb:").size()) : std::string());
    if (found == app.automata_minds_.end() || found->second.values.empty()) return;
    auto& mind = found->second;
    const auto colour = [](RColorRole role, float c[4]) { Rtheme_get_color(role, &c[0], &c[1], &c[2], &c[3]); };
    float track[4], accent[4], text[4];
    colour(R_COLOR_INPUT, track), colour(R_COLOR_ACCENT, accent), colour(R_COLOR_TEXT, text);
    const float part = width / static_cast<float>(mind.values.size());
    if (mind.bars) {
        // The effort: four bars, each taller than the last, lit up to the one chosen. Each fills by itself, a little after the one before.
        for (size_t i = 0; i < mind.values.size() && i < mind.hover.size(); ++i) {
            const bool on = static_cast<int>(i) <= mind.chosen;
            const bool over = i < mind.buttons.size() && Rwidget_is_valid(mind.buttons[i]) && Rwidget_is_hovered(mind.buttons[i]);
            const float lit = Raccessibility_get_reduce_motion() != 0 ? (Rspring_set(&mind.hover[i], on ? 1.0f : 0.0f), on ? 1.0f : 0.0f)
                                                                   : Rdraw_spring(painter, &mind.hover[i], on ? 1.0f : 0.0f, R_MOTION_BOUNCY);
            const float tall = (height - 10) * (0.46f + 0.18f * static_cast<float>(i));
            const float x = part * static_cast<float>(i) + part / 2 - 4, y = height - 5 - tall;
            Rdraw_rect(painter, x, y, 8, tall, 3, text[0], text[1], text[2], over ? 0.30f : 0.16f);
            const float shown = std::clamp(lit, 0.0f, 1.15f);
            if (shown > 0.01f) Rdraw_rect(painter, x, y + tall * (1.0f - std::min(shown, 1.0f)) - (shown > 1.0f ? (shown - 1.0f) * 8 : 0), 8, tall * std::min(shown, 1.0f) + (shown > 1.0f ? (shown - 1.0f) * 8 : 0), 3, accent[0], accent[1], accent[2], accent[3]);
        }
        return;
    }
    Rdraw_rect(painter, 0, 0, width, height, height / 2, track[0], track[1], track[2], track[3]);
    Rdraw_rect_outline(painter, 0.5f, 0.5f, width - 1, height - 1, height / 2, 1.0f, text[0], text[1], text[2], 0.10f);
    for (size_t i = 0; i < mind.values.size() && i < mind.buttons.size() && i < mind.hover.size(); ++i) {
        const bool over = static_cast<int>(i) != mind.chosen && Rwidget_is_valid(mind.buttons[i]) && Rwidget_is_hovered(mind.buttons[i]);
        const float lit = Rdraw_spring(painter, &mind.hover[i], over ? 1.0f : 0.0f, R_MOTION_SNAPPY);
        if (lit > 0.01f) Rdraw_rect(painter, part * static_cast<float>(i) + 3, 3, part - 6, height - 6, (height - 6) / 2, text[0], text[1], text[2], 0.08f * lit);
    }
    const float to_left = part * static_cast<float>(mind.chosen) + 3, to_right = part * static_cast<float>(mind.chosen + 1) - 3;
    const bool rightward = to_left > mind.left.value;
    const bool still = Raccessibility_get_reduce_motion() != 0;
    if (still) Rspring_set(&mind.left, to_left), Rspring_set(&mind.right, to_right);
    const float left = Rdraw_spring(painter, &mind.left, to_left, rightward ? R_MOTION_SMOOTH : R_MOTION_BOUNCY);
    const float right = Rdraw_spring(painter, &mind.right, to_right, rightward ? R_MOTION_BOUNCY : R_MOTION_SMOOTH);
    const float x = std::clamp(std::min(left, right), 1.0f, width - 1), across = std::clamp(std::max(left, right), 1.0f, width - 1) - x;
    Rdraw_shadow(painter, x, 4, across, height - 6, (height - 6) / 2, 10.0f, accent[0], accent[1], accent[2], 0.35f);
    Rdraw_rect(painter, x, 3, across, height - 6, (height - 6) / 2, accent[0], accent[1], accent[2], accent[3]);
}

void App::choose_mind(const std::string& key, int index) {
    const auto found = automata_minds_.find(key);
    if (found == automata_minds_.end()) return;
    auto& mind = found->second;
    index = std::clamp(index, mind.bars ? -1 : 0, static_cast<int>(mind.values.size()) - 1);
    if (!mind.bars && mind.chosen >= 0 && index != mind.chosen) Rspring_kick(index > mind.chosen ? &mind.right : &mind.left, index > mind.chosen ? 260.0f : -260.0f);
    mind.chosen = index;
    for (size_t i = 0; i < mind.buttons.size(); ++i) {
        const bool chosen = static_cast<int>(i) == index;
        if (!mind.bars) Rwidget_set_color_role(mind.buttons[i], R_COLOR_TEXT, chosen ? R_COLOR_ACCENT_TEXT : R_COLOR_TEXT, chosen ? 1.0f : 0.66f);
        Rwidget_set_accessible_checked(mind.buttons[i], chosen ? R_TRUE : R_FALSE);
    }
    Rwidget_invalidate(mind.thumb);
}

// The section is made once; after that only what is chosen moves. Two lines and no more: for work and for
// a glance, the harness's mark, the model as a switch, and the effort as four bars that fill.
void App::fill_automata_minds(const AutomataSettings& settings) {
    const auto box = id("automata.minds");
    struct Kind { const char* key; std::vector<std::pair<const char*, const char*>> options; std::string now; };
    const std::vector<std::pair<const char*, const char*>> efforts = {{"low", "Low"}, {"medium", "Medium"}, {"high", "High"}, {"xhigh", "Highest"}};
    const std::vector<Kind> kinds = {
        {"model", {{"", "Auto"}, {"sonnet", "Sonnet"}, {"opus", "Opus"}, {"fable", "Fable"}}, settings.model},
        {"effort", efforts, settings.effort},
        {"beat_model", {{"haiku", "Haiku"}, {"sonnet", "Sonnet"}, {"opus", "Opus"}, {"fable", "Fable"}}, settings.beat_model},
        {"beat_effort", efforts, settings.beat_effort},
    };
    if (Rwidget_get_child_count(box) == 0) {
        automata_minds_.clear();
        label(box, "THEIR MINDS", 12, "section", false);
        const auto pressed = [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.mind:").size());
            const auto cut = tag.find('\n');
            const std::string key = tag.substr(0, cut);
            int index = std::atoi(tag.substr(cut + 1).c_str());
            const auto found = app.automata_minds_.find(key);
            if (found == app.automata_minds_.end() || index < 0 || index >= static_cast<int>(found->second.values.size())) return;
            // (an effort pressed again is let go: the harness decides by itself)
            const bool effort = key.find("effort") != std::string::npos;
            if (effort && index == found->second.chosen) index = -1;
            Automata automata(app.workspace_.root());
            automata.load();
            auto settings = automata.settings();
            const std::string value = index < 0 ? std::string() : found->second.values[static_cast<size_t>(index)];
            (key == "model" ? settings.model : key == "effort" ? settings.effort : key == "beat_model" ? settings.beat_model : settings.beat_effort) = value;
            automata.set_settings(settings, static_cast<std::int64_t>(std::time(nullptr)));
            app.fill_automata_minds(settings);
            const auto say = [](const std::string& model, const std::string& effort) {
                return (model.empty() ? std::string("its own model") : std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(model[0])))) + model.substr(1)) +
                       (effort.empty() ? "" : effort == "xhigh" ? ", highest effort" : ", " + effort + " effort");
            };
            app.set_status(key.rfind("beat", 0) == 0 ? "Glances think with " + say(settings.beat_model, settings.beat_effort) : "Steps think with " + say(settings.model, settings.effort));
        };
        const auto line = [&](const char* title, const char* what, size_t first) {
            const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 10);
            // Whose mind it is: the mark of the harness that runs them.
            if (const auto mark = icon_texture(settings.harness == "claude" ? "br-claude" : "agents"); Rtexture_is_valid(mark)) {
                const auto image = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
                Rimage_set_texture(image, mark);
                Rwidget_set_size(image, 18.0f, 18.0f);
                Rwidget_set_hit_testable(image, R_FALSE);
                Rwidget_set_accessible_hidden(image, R_TRUE);
                Rslot_set_valign(image, R_VALIGN_CENTER);
            }
            const auto name = label(row, title, 13, nullptr, false);
            Rwidget_set_size(name, 62.0f, -1.0f);
            Rwidget_set_tooltip(name, what);
            Rslot_set_valign(name, R_VALIGN_CENTER);
            for (size_t k = first; k < first + 2; ++k) {
                const auto& kind = kinds[k];
                const bool effort = k != first;
                auto& mind = automata_minds_[kind.key];
                mind.bars = effort;
                const auto stack = Rwidget_add_child(row, Rwidget_create(R_WIDGET_OVERLAY));
                Rwidget_set_size(stack, effort ? 64.0f : -1.0f, 30.0f);
                if (!effort) Rslot_set_fill(stack, 1);
                Rslot_set_valign(stack, R_VALIGN_CENTER);
                mind.thumb = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_CUSTOM));
                Rwidget_set_name(mind.thumb, (std::string("automata.mind.thumb:") + kind.key).c_str());
                Rwidget_set_hit_testable(mind.thumb, R_FALSE);
                Rwidget_set_accessible_hidden(mind.thumb, R_TRUE);
                Rcustom_set_paint_callback(mind.thumb, &App::paint_mind_switch, this);
                const auto parts = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_HBOX));
                Rpanel_set_spacing(parts, 0);
                for (size_t i = 0; i < kind.options.size(); ++i) {
                    mind.values.emplace_back(kind.options[i].first);
                    const auto one = Rwidget_add_child(parts, controls::button(effort ? "" : kind.options[i].second, controls::Button::Flat));
                    Rslot_set_fill(one, 1);
                    Rwidget_set_size(one, -1.0f, 30.0f);
                    Rwidget_set_metric(one, R_METRIC_FONT_SIZE, 12.5f);
                    Rwidget_set_metric(one, R_METRIC_PADDING_X, 0.0f);
                    // (the switch paints what is under the pointer and what is chosen: the button itself stays clear)
                    for (const auto role : {R_COLOR_CONTROL, R_COLOR_CONTROL_HOVERED, R_COLOR_CONTROL_PRESSED, R_COLOR_CONTROL_BORDER}) Rwidget_set_color(one, role, 0, 0, 0, 0);
                    Rwidget_set_name(one, (std::string("automata.mind:") + kind.key + "\n" + std::to_string(i)).c_str());
                    Rwidget_set_accessible_name(one, (std::string(title) + (effort ? ", effort: " : ", model: ") + kind.options[i].second).c_str());
                    Rwidget_set_tooltip(one, effort ? (std::string(kind.options[i].second) + " effort · press it again to let the harness decide").c_str()
                                             : *kind.options[i].first == 0 ? "The harness's own model" : (std::string(what) + " thinks with " + kind.options[i].second).c_str());
                    Rbutton_set_clicked_callback(one, pressed, this);
                    mind.buttons.push_back(one);
                }
                mind.hover.assign(mind.values.size(), RSpring{});
                mind.chosen = -2;
            }
        };
        line("Work", "A step: the change itself", 0);
        line("Glance", "A heartbeat, a talk, the second reader and the Captain", 2);
    }
    for (const auto& kind : kinds) {
        auto& mind = automata_minds_[kind.key];
        int index = mind.bars ? -1 : 0;
        for (size_t i = 0; i < mind.values.size(); ++i) if (mind.values[i] == kind.now && !(mind.bars && kind.now.empty())) index = static_cast<int>(i);
        if (index != mind.chosen) choose_mind(kind.key, index);
    }
}

// Which cards are folded to their head and their talk: kept beside the automata, so it holds when the app is opened again.
std::set<std::string>& App::automata_folded() {
    const auto file = workspace_.root() / ".stellar" / "automata" / "folded";
    if (automata_folded_of_ != file) {
        automata_folded_of_ = file;
        automata_folded_.clear();
        std::ifstream in(file);
        for (std::string slug; std::getline(in, slug);) if (!slug.empty()) automata_folded_.insert(slug);
    }
    return automata_folded_;
}

void App::fold_automaton(const std::string& slug) {
    auto& folded = automata_folded();
    const bool fold = folded.insert(slug).second;
    if (!fold) folded.erase(slug);
    std::error_code ignored;
    if (folded.empty()) std::filesystem::remove(automata_folded_of_, ignored);
    else {
        std::ofstream out(automata_folded_of_, std::ios::trunc);
        for (const auto& one : folded) out << one << "\n";
    }
    // At once and in place: the arrow turns now, and the body closes or opens over a fifth of a second.
    const auto arrow = id(("automata.card:" + slug).c_str());
    const auto frame = id(("automata.body:" + slug).c_str());
    if (!Rwidget_is_valid(arrow) || !Rwidget_is_valid(frame)) { automata_shown_.clear(); return; }
    if (const auto sign = icon_texture(fold ? "chevron-right" : "chevron"); sign != R_INVALID_ID) Rbutton_set_icon(arrow, sign, 11.0f);
    Rwidget_set_tooltip(arrow, fold ? "Show its purpose, its goals and its journal" : "Fold to its name and the talk with it");
    float width = 0, height = 0;
    Rwidget_get_rect(frame, nullptr, nullptr, &width, &height);
    const bool shown = Rwidget_get_visibility(frame) == R_VISIBLE;
    auto& move = automata_folds_[slug];
    move.fold = fold;
    move.from = shown ? height : 0.0f;
    move.began = std::chrono::steady_clock::now();
    if (!shown) {
        Rwidget_set_max_size(frame, -1.0f, 0.0f);
        Rwidget_set_opacity(frame, 0.0f);
        Rwidget_set_visibility(frame, R_VISIBLE);
    }
}

// The folds in motion, a step each frame.
void App::pump_automata_folds() {
    if (automata_folds_.empty()) return;
    const auto now = std::chrono::steady_clock::now();
    for (auto it = automata_folds_.begin(); it != automata_folds_.end();) {
        const auto frame = id(("automata.body:" + it->first).c_str());
        const auto inner = Rwidget_is_valid(frame) ? Rwidget_get_child(frame, 0) : R_INVALID_ID;
        if (!Rwidget_is_valid(inner)) { it = automata_folds_.erase(it); continue; }   // (the pane was drawn again meanwhile, as it now is)
        auto& move = it->second;
        float width = 0, whole = 0;
        Rwidget_get_desired_size(inner, &width, &whole);
        const float to = move.fold ? 0.0f : whole;
        const float span = (Raccessibility_get_reduce_motion() != 0) ? 0.0f : 0.22f;
        float at = span <= 0.0f ? 1.0f : std::min(1.0f, std::chrono::duration<float>(now - move.began).count() / span);
        if (!move.fold && whole < 1.0f && at < 1.0f) at = 0.0f;   // (not measured yet)
        const float eased = 1.0f - (1.0f - at) * (1.0f - at) * (1.0f - at);
        const float height = move.from + (to - move.from) * eased;
        if (at >= 1.0f) {
            Rwidget_set_max_size(frame, -1.0f, -1.0f);
            Rwidget_set_opacity(frame, 1.0f);
            if (move.fold) Rwidget_set_visibility(frame, R_COLLAPSED);
            it = automata_folds_.erase(it);
            continue;
        }
        Rwidget_set_max_size(frame, -1.0f, std::max(0.0f, height));
        Rwidget_set_opacity(frame, whole > 1.0f ? std::clamp(height / whole, 0.0f, 1.0f) : 0.0f);
        Rwidget_invalidate(frame);
        ++it;
    }
}

void App::refresh_automata() {
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    Automata automata(workspace_.root());
    automata.load();
    const auto state = automata.to_json(now);
    const auto& settings = automata.settings();
    const std::string runner = SchedulerLock(workspace_.root(), "", "automata.lock").holder();
    const bool service = share_service_installed();

    const std::string key = state.dump() + "|" + runner + (service ? "|s" : "|") + std::to_string(now / 60);
    if (key == automata_shown_) return;
    // (while its person types to one of them, the pane is not drawn again under their hands)
    if (!automata_shown_.empty() && now - automata_say_at_ < 8) return;
    automata_shown_ = key;

    const auto& all = state["automatons"];
    const bool working = !state["working"].is_null();
    const std::string stopped = state.value("stopped", "");
    // What each one is doing, in a word.
    const auto doing = [](const std::string& word) -> std::pair<const char*, RColorRole> {
        if (word == "thinking") return {"THINKING", R_COLOR_ACCENT};
        if (word == "working") return {"WORKING", R_COLOR_ACCENT};
        if (word == "needs you") return {"NEEDS YOU", R_COLOR_WARNING};
        if (word == "listening") return {"LISTENING", R_COLOR_ACCENT};
        if (word == "waits for you") return {"WAITS FOR YOU", R_COLOR_SUCCESS};
        if (word == "newborn") return {"NEWBORN", R_COLOR_ACCENT};
        if (word == "tired") return {"OUT OF ENERGY", R_COLOR_TEXT_DISABLED};
        if (word == "asleep") return {"ASLEEP", R_COLOR_TEXT_DISABLED};
        return {"RESTING", R_COLOR_TEXT};
    };
    // "in 40m", for a time still to come.
    const auto until = [&](std::int64_t at) {
        return at <= now ? std::string("any moment") : "in " + ago(now - (at - now), now);
    };
    int awake = 0, need = 0, beats = 0, skipped = 0;
    std::string soonest;
    std::int64_t soonest_at = 0;
    for (const auto& who : all) {
        const std::string word = who.value("doing", "");
        awake += word != "asleep" ? 1 : 0;
        need += word == "needs you" || word == "waits for you" ? 1 : 0;
        beats += who.value("beats_today", 0);
        skipped += who.value("skipped_today", 0);
        const auto next = who.value("next_beat", std::int64_t{0});
        if ((word == "resting" || word == "newborn") && (soonest.empty() || next < soonest_at)) soonest = who.value("name", ""), soonest_at = next;
    }
    const bool many = all.size() != 1;
    std::string count = all.empty() ? "No one lives here yet" : std::to_string(all.size()) + (many ? " live here" : " lives here");
    if (!all.empty()) count += awake == 0 ? " · asleep" : " · " + std::to_string(awake) + " awake";
    if (need) count += " · " + std::to_string(need) + (need == 1 ? " waits for you" : " wait for you");
    Rlabel_set_text(id("automata.count"), count.c_str());

    const std::string them = many ? "them" : "it";
    const std::string kind = working ? state["working"].value("kind", "") : "";
    const std::string name = working ? state["working"].value("name", "") : "";
    const std::string title = working && kind == "birth" ? "Someone is being born"
        : all.empty() ? "No one to wake yet"
        : !settings.on ? "Asleep"
        : runner.empty() ? "Awake, but nothing runs " + them
        : working ? (kind == "check" ? "Stellar is checking " + name + "'s change" : kind == "read" ? name + "'s change is being read" : name + (kind == "beat" ? " is thinking" : " is working"))
        : !stopped.empty() ? "Resting"
        : "All is quiet";
    const std::string summary = working && kind == "birth" ? "The forge is giving a name and a purpose to who you asked for."
        : all.empty() ? "Say who you need in the talk. They are born here, and this workspace is their home."
        : !settings.on ? (many ? "Their hearts do not beat until you wake them." : "Its heart does not beat until you wake it.")
        : runner.empty() ? "Start the background service, below, so " + std::string(many ? "their hearts beat" : "its heart beats") + " with Stellar closed."
        : working ? (kind == "beat" ? "Its heart is beating: it looks at its home and decides what to do."
                     : kind == "check" ? "It said done. Stellar runs `" + state.value("check", "") + "` on it: " + state["working"].value("step", "")
                     : kind == "read" ? "A second reader, who sees the change and not its author's words: " + state["working"].value("step", "")
                     : state["working"].value("step", ""))
        : !stopped.empty() ? stopped
        : "Each one wakes at its own heartbeat, or when its home changes." + (soonest.empty() ? std::string() : " Next: " + soonest + ", " + until(soonest_at) + ".");
    Rlabel_set_text(id("automata.state"), title.c_str());
    Rlabel_set_text(id("automata.summary"), summary.c_str());
    Rwidget_set_color_role(id("automata.state"), R_COLOR_TEXT, working || (settings.on && !all.empty()) ? R_COLOR_TEXT : R_COLOR_TEXT_PLACEHOLDER, 1.0f);
    // The switch for all of them is in the head; each one's own actions are in its card.
    const bool can_look = settings.on && !working && !runner.empty();
    Rbutton_set_text(id("automata.toggle"), settings.on ? "Sleep all" : "Wake all");
    Rwidget_set_tooltip(id("automata.toggle"), settings.on ? "No heart beats until you wake them; each keeps its goals and its journal" : "Awake, each one's heart beats at its own time: it looks at its home and decides for itself what to do");
    Rbutton_set_style(id("automata.toggle"), settings.on ? R_BUTTON_DEFAULT : R_BUTTON_PRIMARY);
    Rwidget_set_visibility(id("automata.toggle"), settings.on || !all.empty() ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("automata.stop"), working ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("automata.hero"), all.empty() && !working ? R_COLLAPSED : R_VISIBLE);
    // The light: it breathes while they are awake.
    const auto light = id("automata.light");
    if (!automata_light_ready_) {
        automata_light_ready_ = true;
        Rcustom_set_paint_callback(light, [](Rid widget, RPainter* painter, float width, float height, void* user) {
            auto& app = *static_cast<App*>(user);
            const bool on = Rwidget_get_user_handle(widget) != nullptr;
            const auto view = app.scene_view(widget);
            const float breath = on && !view.still ? 0.5f + 0.5f * std::sin(view.time * 1.5f) : 0.3f;
            float r = 1, g = 1, b = 1, a = 1;
            Rwidget_get_color(widget, on ? R_COLOR_ACCENT : R_COLOR_TEXT_DISABLED, &r, &g, &b, &a);
            const float cx = width * 0.5f, cy = height * 0.5f;
            if (on && !view.still) {
                // a ring leaves it and fades, once every few seconds: a pulse someone can see across the room
                const float gone = std::fmod(view.time, 4.2f) / 2.4f;
                if (gone < 1.0f) {
                    const float radius = 8.0f + 13.0f * (1.0f - (1.0f - gone) * (1.0f - gone));
                    constexpr int kRing = 40;
                    for (int i = 0; i < kRing; ++i) {
                        const float u = 6.2831853f * static_cast<float>(i) / kRing, v = 6.2831853f * static_cast<float>(i + 1) / kRing;
                        Rdraw_line(painter, cx + radius * std::cos(u), cy + radius * std::sin(u), cx + radius * std::cos(v), cy + radius * std::sin(v), 1.2f, r, g, b, 0.55f * (1.0f - gone));
                    }
                }
            }
            Rdraw_circle(painter, cx, cy, 17.0f + 4.0f * breath, r, g, b, 0.07f + 0.05f * breath);
            Rdraw_circle(painter, cx, cy, 11.0f + 2.0f * breath, r, g, b, 0.20f);
            Rdraw_circle(painter, cx, cy, 5.5f + 0.8f * breath, r, g, b, on ? 1.0f : 0.7f);
        }, this);
    }
    Rwidget_set_user_handle(light, settings.on && awake > 0 ? this : nullptr);
    Rwidget_invalidate(light);

    // A thin line of how much of something is used.
    const auto meter_in = [](Rid meter, float used) {
        Rwidget_clear_children(meter);
        const auto part = [&](float share, RColorRole role, float alpha) {
            if (share <= 0.001f) return;
            const auto bar = Rwidget_add_child(meter, Rwidget_create(R_WIDGET_BORDER));
            Rborder_set_outline(bar, 0, 0, 0, 0, 0);
            Rborder_set_corner_radius(bar, 2, 2, 2, 2);
            Rwidget_set_size(bar, 1.0f, 4.0f);
            Rwidget_set_color_role(bar, R_COLOR_PANEL, role, alpha);
            Rslot_set_fill(bar, share);
        };
        part(used, used >= 1.0f ? R_COLOR_WARNING : R_COLOR_ACCENT, 1.0f);
        part(1.0f - used, R_COLOR_TEXT, 0.14f);
    };
    fill_automata_minds(settings);
    automata_loading_ = true;
    Rcombo_box_set_selected(id("automata.limit"), nearest(kLimits, settings.day_limit_usd));
    // (the command is the person's to type: it is not written over while they do)
    if (!Rwidget_is_focused(id("automata.check"))) {
        const char* shown = Rtext_input_get_text(id("automata.check"));
        if (!shown || settings.check != shown) Rtext_input_set_text(id("automata.check"), settings.check.c_str());
    }
    automata_loading_ = false;
    {
        const int judged = state["captain"].value("judged", 0), agreed = state["captain"].value("agreed", 0);
        Rlabel_set_text(id("automata.captain"), judged == 0
            ? "The Captain, in shadow: at each change it says whether it would merge it in your name. Its word counts for nothing yet; it is only compared with what you do."
            : ("The Captain, in shadow, decided as you did " + std::to_string(agreed) + " of " + std::to_string(judged) + (judged == 1 ? " time." : " times.") + " Its word counts for nothing yet.").c_str());
    }
    const double spent = state.value("spent_today", 0.0);
    Rlabel_set_text(id("automata.today"), ((beats == 0 ? std::string("No heartbeat yet today") : std::to_string(beats) + (beats == 1 ? " heartbeat today" : " heartbeats today")) +
        (skipped == 0 ? std::string() : " · " + std::to_string(skipped) + (skipped == 1 ? " wake cost nothing" : " wakes cost nothing"))).c_str());
    Rlabel_set_text(id("automata.spent"), (dollars(spent) + " of " + dollars(settings.day_limit_usd)).c_str());
    meter_in(id("automata.meter"), std::clamp(static_cast<float>(spent / std::max(0.01, settings.day_limit_usd)), 0.0f, 1.0f));
    Rlabel_set_text(id("automata.runner"), service
        ? (runner.empty() ? "The background service is installed but does not answer yet." : "Their hearts beat in the background service, with Stellar closed. Your phone shows the same page.")
        : runner.empty() ? "Nothing runs them yet. Their hearts beat from a background service, so they go on with Stellar closed."
                         : ("Run by " + runner + ".").c_str());
    Rwidget_set_visibility(id("automata.service"), service ? R_COLLAPSED : R_VISIBLE);

    const auto list = id("automata.goals");
    Rwidget_clear_children(list);
    if (all.empty()) {
        // No one yet: where the first one will stand, and how it gets here.
        const auto card = Rwidget_add_child(list, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_class(card, "section-header");
        Rborder_set_corner_radius(card, 14, 14, 14, 14);
        Rborder_set_outline(card, 0, 0, 0, 0, 0);
        Rborder_set_padding(card, 16, 16, 16, 16);
        const auto row = Rwidget_add_child(card, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 14);
        automata_mark(row, 0, R_COLOR_TEXT_DISABLED);
        const auto box = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(box, 4);
        Rslot_set_fill(box, 1);
        label(box, "The first one stands here", 15, "title");
        label(box, "Say who you need in the talk: someone to keep a thing moving, to watch something, to find something out. "
                   "You give it a name and a purpose. Its goals, and when to act on them, are its own.", 13, "muted");
    }
    // What waits for the person comes first: it is why they opened the pane.
    const auto section = [&](const char* title, bool ready_ones, const char* hint) {
        bool any = false;
        for (const auto& item : automata.items()) {
            const bool ready = item.state == "ready";
            if (ready != ready_ones) continue;
            if (!any) {
                const auto head = label(list, title, 12, "section", false);
                Rwidget_set_color_role(head, R_COLOR_TEXT, ready ? R_COLOR_SUCCESS : R_COLOR_WARNING, 1.0f);
                label(list, hint, 12, "muted");
                any = true;
            }
            const bool tell = item.state == "tell";
            const auto card = Rwidget_add_child(list, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_class(card, "section-header");
            Rborder_set_corner_radius(card, 12, 12, 12, 12);
            Rborder_set_outline(card, 0, 0, 0, 0, 0);
            Rborder_set_padding(card, 14, 12, 14, 12);
            const auto box = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(box, 4);
            const bool pulled = ready && !item.pull_request.empty();
            label(box, tell ? item.name + " tells you" : pulled ? item.name + " opened a pull request: " + (item.title.empty() ? item.step : item.title)
                     : ready ? item.name + " made: " + item.step : item.name + " could not finish: " + item.step, 14);
            if (ready && !pulled && !item.note.empty()) label(box, "No pull request: " + item.note, 12, "muted");
            label(box, ready ? item.proof : item.reason, 13, tell ? nullptr : "muted");
            if (ready) {
                // The proof that is not its own word: what Stellar ran, what the second reader said, the Captain's shadow.
                const auto proved = [&](const std::string& who_says, const std::string& what, RColorRole role) {
                    const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
                    Rpanel_set_spacing(row, 8);
                    const auto by = label(row, who_says, 11, "section", false);
                    Rwidget_set_color_role(by, R_COLOR_TEXT, role, 1.0f);
                    Rwidget_set_size(by, 96.0f, -1.0f);
                    Rslot_set_fill(label(row, what, 12, "muted"), 1);
                };
                if (!item.check.empty()) proved("STELLAR RAN", "`" + item.check + "` · it passed", R_COLOR_SUCCESS);
                else proved("STELLAR RAN", "nothing: no check is set for this workspace", R_COLOR_WARNING);
                if (!item.reader.empty()) {
                    auto said = item.reader;
                    if (const auto cut = said.find("my words: "); cut != std::string::npos) said = said.substr(cut + 10);
                    proved("SECOND READER", said, said.rfind("sound", 0) == 0 ? R_COLOR_SUCCESS : R_COLOR_WARNING);
                }
                if (!item.captain.empty()) proved("CAPTAIN", std::string("in shadow, would ") + (item.captain == "merge" ? "merge it" : "close it") + (item.captain_line.empty() ? "" : " · " + item.captain_line), R_COLOR_TEXT_DISABLED);
            }
            label(box, (ready ? std::to_string(item.files) + (item.files == 1 ? " file, +" : " files, +") + std::to_string(item.added) + " −" + std::to_string(item.removed) + " · " : std::string()) +
                       ago(item.at, now) + " ago · " + dollars(item.cost_usd), 12, "muted");
            if (tell && !item.captain_line.empty()) {
                // What the Captain would answer in the person's name. It is only shown: the person sends it, or does not.
                const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
                Rpanel_set_spacing(row, 8);
                Rslot_set_padding(row, 0, 4, 0, 0);
                const auto by = label(row, "CAPTAIN", 11, "section", false);
                Rwidget_set_color_role(by, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
                Rwidget_set_size(by, 96.0f, -1.0f);
                Rslot_set_fill(label(row, (item.captain == "answer" ? "in shadow, would answer: " : "in shadow: only you can answer this · ") + item.captain_line, 13, "muted"), 1);
            }
            const auto actions = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(actions, 8);
            Rslot_set_padding(actions, 0, 6, 0, 0);
            if (tell && item.captain == "answer" && !item.captain_line.empty()) {
                const auto send = Rwidget_add_child(actions, controls::button("Send its answer", controls::Button::Primary));
                Rwidget_set_name(send, ("automata.captain:" + item.who + "\n" + item.name + "\n" + item.captain_line).c_str());
                Rwidget_set_tooltip(send, ("Say the Captain's answer to " + item.name + " as your own word: it goes on at once").c_str());
                Rbutton_set_clicked_callback(send, [](Rid button, void* user) {
                    auto& app = *static_cast<App*>(user);
                    const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.captain:").size());
                    const auto first = tag.find('\n'), second = tag.find('\n', first + 1);
                    // (the pane is drawn again by this: not from inside its own button)
                    app.encore_pending_.push_back([&app, slug = tag.substr(0, first), name = tag.substr(first + 1, second - first - 1), words = tag.substr(second + 1)] {
                        app.say_to_automaton(slug, name, words);
                        app.automata_shown_.clear();
                    });
                }, this);
            }
            if (pulled) {
                const auto pull = Rwidget_add_child(actions, controls::button("Open pull request", controls::Button::Primary));
                if (const auto sign = icon_texture("open-out"); sign != R_INVALID_ID) Rbutton_set_icon(pull, sign, 14.0f);
                Rwidget_set_name(pull, ("automata.pull:" + item.pull_request).c_str());
                Rwidget_set_tooltip(pull, "Open it in the browser, to merge it or close it. It learns which within minutes");
                Rbutton_set_clicked_callback(pull, [](Rid button, void* user) {
                    auto& app = *static_cast<App*>(user);
                    const std::string address = std::string(Rwidget_get_name(button)).substr(std::string("automata.pull:").size());
                    if (!Ropen_url(address.c_str())) app.set_status("No browser answered · " + address);
                }, this);
            }
            const auto act = Rwidget_add_child(actions, controls::button(ready ? "Review" : "Read what it thought", controls::Button::Secondary));
            Rwidget_set_name(act, ((ready ? "automata.review:" : "automata.thread:") + (ready ? item.worktree : item.thread)).c_str());
            Rwidget_set_tooltip(act, ready ? "Open its diff in Worktrees, to land or drop it" : "Open the turn where it decided this. It lets go of it at its next heartbeat, and says it again if it still matters");
            Rbutton_set_clicked_callback(act, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string tag = Rwidget_get_name(button);
                const auto target = tag.substr(tag.find(':') + 1);
                if (tag.rfind("automata.review:", 0) == 0) {
                    app.refresh_missions();
                    app.review_mission(target);
                } else if (app.lead_process_->running() || app.wiki_process_->running()) {
                    app.set_status("This talk is working · open it when it ends");
                } else {
                    app.open_thread(target);
                }
            }, this);
        }
    };
    section("THEY NEED YOU", false, "What only you can decide or do. What they could not do themselves, they work out at their next heartbeat.");
    section("READY TO REVIEW", true, "Each is a pull request in its own name: merge it or close it there. Nothing lands by itself.");

    int arriving = 0, arriving_at = 0;
    FaceList names;
    for (const auto& who : all) names.emplace_back(who.value("name", ""), who.value("face", ""));
    for (const auto& who : all) {
        const std::string slug = who.value("slug", ""), called = who.value("name", "");
        const auto [word, role] = doing(who.value("doing", ""));
        const bool asleep = who.value("asleep", false);
        const bool dim = role == R_COLOR_TEXT_DISABLED;
        const auto card = Rwidget_add_child(list, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_class(card, "section-header");
        Rborder_set_corner_radius(card, 14, 14, 14, 14);
        Rborder_set_outline(card, 0, 0, 0, 0, 0);
        Rborder_set_padding(card, 16, 14, 16, 14);
        if (automata_cards_arrive_) Rwidget_play_transition(card, R_TRANSITION_FLY_UP, 0.06f * static_cast<float>(arriving++));
        const auto whole_card = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(whole_card, 10);
        const bool folded = automata_folded().count(slug) != 0;
        // Its mark, its name, what it is doing.
        const auto head = Rwidget_add_child(whole_card, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(head, 14);
        automata_mark(head, mark_seed(names, called), dim ? R_COLOR_TEXT_DISABLED : R_COLOR_ACCENT,
                      [&] {
                          int mood = mark_mood(who.value("doing", ""), who.value("feeling", ""));
                          // (to see every mood in a test: the first card takes this one, the next the one after)
                          if (const char* forced = std::getenv("STELLAR_AUTOMATA_MOODS")) mood = (std::atoi(forced) + arriving_at++) % kMoods;
                          return mood;
                      }());
        const auto self = Rwidget_add_child(head, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(self, 3);
        Rslot_set_fill(self, 1);
        Rslot_set_valign(self, R_VALIGN_CENTER);
        const auto top = Rwidget_add_child(self, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(top, 10);
        Rslot_set_fill(label(top, called, 16, "title"), 1);
        const auto chip = label(top, word, 11, "section", false);
        Rwidget_set_color_role(chip, R_COLOR_TEXT, role, 1.0f);
        Rslot_set_valign(chip, R_VALIGN_CENTER);
        // The card folds to this head and the talk with it: who it is, what it is doing, and what you two say.
        {
            const auto fold = Rwidget_add_child(top, controls::button("", controls::Button::Inline));
            Rbutton_set_style(fold, R_BUTTON_FLAT);
            Rwidget_set_size(fold, 26.0f, 26.0f);
            Rwidget_set_metric(fold, R_METRIC_PADDING_X, 0.0f);
            if (const auto sign = icon_texture(folded ? "chevron-right" : "chevron"); sign != R_INVALID_ID) Rbutton_set_icon(fold, sign, 11.0f);
            Rwidget_set_name(fold, ("automata.card:" + slug).c_str());
            Rwidget_set_tooltip(fold, folded ? "Show its purpose, its goals and its journal" : "Fold to its name and the talk with it");
            Rwidget_set_accessible_name(fold, (folded ? "Unfold " + called : "Fold " + called).c_str());
            Rslot_set_valign(fold, R_VALIGN_CENTER);
            Rbutton_set_clicked_callback(fold, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string tag = Rwidget_get_name(button);
                app.fold_automaton(tag.substr(tag.find(':') + 1));
            }, this);
        }
        // (what folds is clipped by a frame whose height is what moves; the rows inside keep their own)
        const auto frame = Rwidget_add_child(whole_card, Rwidget_create(R_WIDGET_VBOX));
        Rwidget_set_name(frame, ("automata.body:" + slug).c_str());
        Rwidget_set_clipping(frame, R_TRUE);
        if (folded) Rwidget_set_visibility(frame, R_COLLAPSED);
        const auto box = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(box, 10);
        // What it is for, in its own voice.
        const std::string purpose = who.value("purpose", "");
        if (!purpose.empty()) label(box, "“" + purpose + "”", 15);
        // How it feels about it, as it said at its last heartbeat.
        const std::string feeling = who.value("feeling", ""), feeling_line = who.value("feeling_line", "");
        if (!feeling.empty()) {
            const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 10);
            const auto felt = label(row, "Feels " + feeling, 13, nullptr, false);
            Rwidget_set_color_role(felt, R_COLOR_TEXT, dim ? R_COLOR_TEXT_DISABLED : R_COLOR_ACCENT, 1.0f);
            if (!feeling_line.empty()) Rslot_set_fill(label(row, feeling_line, 13, "muted"), 1);
        }
        // What it says it feels is its word. Beside it, what Stellar itself sees of how it is doing.
        if (const std::string strain = who.value("strain", ""); !strain.empty()) {
            const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 10);
            const auto sees = label(row, "Stellar sees", 13, nullptr, false);
            Rwidget_set_color_role(sees, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
            Rslot_set_fill(label(row, strain, 13, "muted"), 1);
        }
        // The goals it set itself, each with its reason.
        const auto part = [&](const char* title) {
            const auto made = label(box, title, 11, "section", false);
            Rslot_set_padding(made, 0, 4, 0, 0);
        };
        if (!who["goals"].empty()) {
            part("ITS OWN GOALS");
            for (const auto& goal : who["goals"]) {
                const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
                Rpanel_set_spacing(row, 10);
                const auto sign = label(row, "○", 13, nullptr, false);
                Rwidget_set_min_size(sign, 14, 0);
                Rwidget_set_color_role(sign, R_COLOR_TEXT, dim ? R_COLOR_TEXT_DISABLED : R_COLOR_ACCENT, 1.0f);
                const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
                Rpanel_set_spacing(words, 1);
                Rslot_set_fill(words, 1);
                label(words, goal.value("text", ""), 14);
                if (!goal.value("because", "").empty()) label(words, "because " + goal.value("because", ""), 12, "muted");
            }
        } else if (!asleep) {
            label(box, who.value("last_beat", std::int64_t{0}) == 0 ? "It sets its own goals at its first heartbeat." : "It has set itself no goal yet.", 12, "muted");
        }
        // What it wrote last in its journal.
        // Folded: the start of the last entry in one or two lines; unfolded, the last two whole.
        if (!who["journal"].empty()) {
            const auto& journal = who["journal"];
            const bool whole = automata_unfolded_.count(slug) > 0;
            const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 8);
            Rslot_set_padding(row, 0, 4, 0, 0);
            const auto entry = [&](size_t i, bool cut) {
                const std::string when = journal[i].value("when", "");
                std::string text = journal[i].value("text", "");
                if (cut) {
                    text = flat(text);
                    for (size_t at; (at = text.find("**")) != std::string::npos;) text.erase(at, 2);
                    for (size_t at; (at = text.find('`')) != std::string::npos;) text.erase(at, 1);
                    if (text.size() > 150) {
                        size_t end = text.rfind(' ', 150);
                        if (end == std::string::npos || end < 90) end = 150;
                        while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
                        text = text.substr(0, end) + "…";
                    }
                }
                return (when.size() > 5 ? when.substr(5) : when) + "  " + text;
            };
            const std::string last = entry(journal.size() - 1, true);
            const bool more = journal.size() > 1 || last != entry(journal.size() - 1, false);
            if (!more) Rslot_set_valign(label(row, "ITS JOURNAL", 11, "section", false), R_VALIGN_CENTER);
            if (more) {
                // The head is the fold, as the builds' line is: an arrow that points right when folded
                // and down when open, and the section's own words. No box of its own.
                const auto fold = Rwidget_add_child(row, controls::button("ITS JOURNAL", controls::Button::Inline));
                Rbutton_set_style(fold, R_BUTTON_FLAT);
                Rwidget_set_metric(fold, R_METRIC_FONT_SIZE, 11.0f);
                Rwidget_set_metric(fold, R_METRIC_PADDING_X, 0.0f);
                Rwidget_set_metric(fold, R_METRIC_CONTROL_HEIGHT, 20.0f);
                Rwidget_set_color_role(fold, R_COLOR_TEXT, R_COLOR_TEXT, 0.62f);
                Rwidget_set_accessible_name(fold, whole ? "Fold its journal" : "Unfold its journal");
                if (const auto sign = icon_texture(whole ? "chevron" : "chevron-right"); sign != R_INVALID_ID) Rbutton_set_icon(fold, sign, 10.0f);
                Rwidget_set_name(fold, ("automata.fold:" + slug).c_str());
                Rwidget_set_tooltip(fold, whole ? "Show only the start of its last entry" : "Show its last two entries whole");
                Rslot_set_valign(fold, R_VALIGN_CENTER);
                Rbutton_set_clicked_callback(fold, [](Rid button, void* user) {
                    auto& app = *static_cast<App*>(user);
                    const std::string tag = Rwidget_get_name(button);
                    const auto of = tag.substr(tag.find(':') + 1);
                    if (!app.automata_unfolded_.erase(of)) app.automata_unfolded_.insert(of);
                    app.automata_shown_.clear();   // drawn again at the next pump, not from inside its own button
                }, this);
            }
            if (whole && more) for (size_t i = journal.size() > 2 ? journal.size() - 2 : 0; i < journal.size(); ++i) label(box, entry(i, false), 13, "muted");
            else label(box, last, 13, "muted");
        }
        if (!who.value("never", "").empty()) {
            const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 10);
            const auto key = label(row, "NEVER", 11, "section", false);
            Rslot_set_padding(key, 0, 2, 0, 0);
            Rslot_set_fill(label(row, who.value("never", ""), 13), 1);
        }
        // Its energy for today, as a line.
        const double energy = std::max(0.01, who.value("energy_usd", 5.0)), used = who.value("spent_today", 0.0);
        const auto meter = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
        Rwidget_set_size(meter, 1.0f, 4.0f);
        Rwidget_set_accessible_hidden(meter, R_TRUE);
        meter_in(meter, std::clamp(static_cast<float>(used / energy), 0.0f, 1.0f));
        // Its heart, in a line; then what is its own to change: its energy for a day, a heartbeat now, its sleep.
        const auto last = who.value("last_beat", std::int64_t{0}), next = who.value("next_beat", std::int64_t{0});
        std::string heart = dollars(used) + " of " + dollars(energy) + " today";
        if (last > 0) heart += " · heart beat " + (now - last < 60 ? std::string("just now") : ago(last, now) + " ago");
        if (!asleep && settings.on && last > 0 && next > 0) heart += " · next " + until(next);
        if (last == 0 && !who.value("born", "").empty()) heart += " · born " + who.value("born", "");
        if (const int free_wakes = who.value("skipped_today", 0); free_wakes > 0) heart += " · " + std::to_string(free_wakes) + (free_wakes == 1 ? " wake cost nothing" : " wakes cost nothing");
        label(box, heart, 12, "muted");
        const auto foot = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(foot, 8);
        const auto tag = [&](const char* what) { return std::string("automata.") + what + ":" + slug + "\n" + called; };
        if (const auto sign = icon_texture("credits"); sign != R_INVALID_ID) {
            const auto coin = Rwidget_add_child(foot, Rwidget_create(R_WIDGET_IMAGE));
            Rimage_set_texture(coin, sign);
            Rimage_set_tint_text(coin, R_TRUE);
            Rwidget_set_size(coin, 15.0f, 15.0f);
            Rwidget_set_opacity(coin, 0.75f);
            Rwidget_set_hit_testable(coin, R_FALSE);
            Rwidget_set_accessible_hidden(coin, R_TRUE);
            Rslot_set_valign(coin, R_VALIGN_CENTER);
        }
        const auto power = Rwidget_add_child(foot, Rwidget_create(R_WIDGET_COMBO_BOX));
        for (const double choice : kEnergies) Rcombo_box_add_item(power, (dollars(choice).substr(0, dollars(choice).size() - 3) + " a day").c_str());
        Rcombo_box_set_selected(power, nearest(kEnergies, energy));
        Rwidget_set_size(power, 112.0f, 30.0f);
        Rwidget_set_name(power, tag("energy").c_str());
        Rwidget_set_tooltip(power, "Its energy: what it may spend in a day");
        Rwidget_set_accessible_name(power, (called + "'s energy for a day").c_str());
        Rslot_set_valign(power, R_VALIGN_CENTER);
        Rcombo_box_set_changed_callback(power, [](Rid box, int index, void* user) {
            auto& app = *static_cast<App*>(user);
            const std::string tag = std::string(Rwidget_get_name(box)).substr(std::string("automata.energy:").size());
            const auto cut = tag.find('\n');
            try {
                Automata(app.workspace_.root()).set_energy(tag.substr(0, cut), kEnergies[std::clamp(index, 0, kLastEnergy)]);
                app.set_status(tag.substr(cut + 1) + " may spend " + dollars(kEnergies[std::clamp(index, 0, kLastEnergy)]) + " a day");
            } catch (const std::exception& failed) {
                app.set_status(std::string("Could not write its file: ") + failed.what());
            }
            app.automata_shown_.clear();   // (drawn again at the next tick, not from inside its own callback)
        }, this);
        Rslot_set_fill(Rwidget_add_child(foot, Rwidget_create(R_WIDGET_SPACER)), 1);
        if (can_look && !asleep) {
            const auto beat = Rwidget_add_child(foot, controls::button("Beat now", controls::Button::Secondary));
            if (const auto sign = icon_texture("live"); sign != R_INVALID_ID) Rbutton_set_icon(beat, sign, 14.0f);
            Rwidget_set_name(beat, tag("beat").c_str());
            Rwidget_set_tooltip(beat, "Heartbeat now: it looks at its home and decides, without waiting");
            Rwidget_set_accessible_name(beat, "Heartbeat now");
            Rslot_set_valign(beat, R_VALIGN_CENTER);
            Rbutton_set_clicked_callback(beat, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.beat:").size());
                const auto cut = tag.find('\n');
                Automata(app.workspace_.root()).ask_wake(tag.substr(0, cut));
                app.set_status(tag.substr(cut + 1) + "'s heart beats now");
            }, this);
        }
        const auto open = Rwidget_add_child(foot, controls::button("Open", controls::Button::Secondary));
        if (const auto sign = icon_texture("open-out"); sign != R_INVALID_ID) Rbutton_set_icon(open, sign, 14.0f);
        Rwidget_set_name(open, tag("open").c_str());
        Rwidget_set_tooltip(open, "Its own page: who it is, its skills, its files");
        Rslot_set_valign(open, R_VALIGN_CENTER);
        Rbutton_set_clicked_callback(open, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.open:").size());
            app.open_automaton_page(tag.substr(0, tag.find('\n')));
        }, this);
        const auto rest = Rwidget_add_child(foot, controls::button(asleep ? "Wake" : "Sleep", controls::Button::Inline));
        if (const auto sign = icon_texture(asleep ? "sun" : "moon"); sign != R_INVALID_ID) Rbutton_set_icon(rest, sign, 14.0f);
        Rwidget_set_name(rest, tag(asleep ? "wake" : "rest").c_str());
        Rwidget_set_tooltip(rest, asleep ? "Wake it: its heart beats again" : "Put it to sleep: it keeps everything, and its heart waits for you");
        Rwidget_set_accessible_name(rest, asleep ? "Wake it" : "Put it to sleep");
        Rslot_set_valign(rest, R_VALIGN_CENTER);
        Rbutton_set_clicked_callback(rest, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const std::string name = Rwidget_get_name(button);
            const bool sleep = name.rfind("automata.rest:", 0) == 0;
            const std::string tag = name.substr(std::string("automata.rest:").size());
            const auto cut = tag.find('\n');
            try {
                Automata(app.workspace_.root()).set_asleep(tag.substr(0, cut), sleep);
                app.set_status(sleep ? tag.substr(cut + 1) + " is asleep · the others go on" : tag.substr(cut + 1) + " is awake again");
            } catch (const std::exception& failed) {
                app.set_status(std::string("Could not write its file: ") + failed.what());
            }
            app.automata_shown_.clear();
        }, this);
        // What you two said last, and the line where you speak to it.
        fill_automaton_talk(whole_card, who.contains("talk") ? who["talk"] : nlohmann::json::array(), called, who.value("hearing", false), 2);
        automaton_say_input(whole_card, slug, called);
    }

    const auto rows = id("automata.rows");
    Rwidget_clear_children(rows);
    automata_cards_arrive_ = false;
    const auto lines = automata.log(14);
    if (!lines.empty()) {
        // Folded until asked for: its head is the fold, as the journal's is, and says when the last thing happened.
        const auto head = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(head, 10);
        const auto fold = Rwidget_add_child(head, controls::button("WHAT HAPPENED", controls::Button::Inline));
        Rbutton_set_style(fold, R_BUTTON_FLAT);
        Rwidget_set_metric(fold, R_METRIC_FONT_SIZE, 11.0f);
        Rwidget_set_metric(fold, R_METRIC_PADDING_X, 0.0f);
        Rwidget_set_metric(fold, R_METRIC_CONTROL_HEIGHT, 20.0f);
        Rwidget_set_color_role(fold, R_COLOR_TEXT, R_COLOR_TEXT, 0.62f);
        Rwidget_set_accessible_name(fold, automata_log_open_ ? "Fold what happened" : "Unfold what happened");
        Rwidget_set_tooltip(fold, automata_log_open_ ? "Fold" : "Every heartbeat, birth and step, the newest first");
        if (const auto sign = icon_texture(automata_log_open_ ? "chevron" : "chevron-right"); sign != R_INVALID_ID) Rbutton_set_icon(fold, sign, 10.0f);
        Rslot_set_valign(fold, R_VALIGN_CENTER);
        Rbutton_set_clicked_callback(fold, [](Rid, void* user) {
            auto& app = *static_cast<App*>(user);
            app.automata_log_open_ = !app.automata_log_open_;
            app.automata_shown_.clear();   // drawn again at the next pump, not from inside its own button
        }, this);
        if (!automata_log_open_) Rslot_set_valign(label(head, "last " + ago(lines.front().at, now) + (ago(lines.front().at, now) == "now" ? "" : " ago"), 12, "muted", false), R_VALIGN_CENTER);
        if (automata_log_open_) for (const auto& line : lines) {
            const auto row = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 12);
            const auto when = label(row, ago(line.at, now), 12, "muted", false);
            Rwidget_set_min_size(when, 30, 0);
            const auto text = label(row, line.text, 13, "muted");
            Rslot_set_fill(text, 1);
        }
    }
}


// ---- One automaton's own page: who it is and what it was given, as fields, and its files as Markdown text.

// The fields as they stand on the page.
// The picker of its face: a popup under the face beside its name. Every part it can have, each as a small
// portrait of itself with that part; a press saves the choice at once, and only what the portraits show
// changes. A click outside it, or Escape, closes it.
void App::open_automaton_faces() {
    if (automaton_slug_.empty()) return;
    if (automaton_face_popup_ == R_INVALID_ID) {
        automaton_face_popup_ = Rwidget_create(R_WIDGET_BORDER);
        Rborder_set_corner_radius(automaton_face_popup_, 16, 16, 16, 16);
        Rborder_set_padding(automaton_face_popup_, 16, 14, 16, 14);
        Rborder_set_shadow(automaton_face_popup_, 28.0f, 0.0f, 10.0f);
        Rwidget_set_color_role(automaton_face_popup_, R_COLOR_PANEL, R_COLOR_WINDOW, 1.0f);
        const auto column = Rwidget_add_child(automaton_face_popup_, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(column, 8);
        const auto head = Rwidget_add_child(column, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(head, 10);
        Rslot_set_valign(label(head, "ITS PORTRAIT", 11, "section", false), R_VALIGN_CENTER);
        Rslot_set_valign(label(head, "Saved as you press", 12, "muted", false), R_VALIGN_CENTER);
        automaton_face_box_ = Rwidget_add_child(column, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(automaton_face_box_, 2);
        Rwidget_set_accessible_name(automaton_face_box_, "Its portrait: one of twenty androids");
    }
    if (Rpopup_is_open(automaton_face_popup_)) return;
    {
    automaton_face_options_.clear();
    const auto box = automaton_face_box_;
    Rwidget_clear_children(box);
    for (int from = 0; from < kPortraits; from += 5) {
        const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 4);
        for (int index = from; index < std::min(kPortraits, from + 5); ++index) {
            const auto cell = Rwidget_add_child(row, Rwidget_create(R_WIDGET_OVERLAY));
            Rwidget_set_size(cell, 84.0f, 84.0f);
            const auto press = Rwidget_add_child(cell, controls::button("", controls::Button::Inline));
            Rbutton_set_style(press, R_BUTTON_FLAT);
            Rwidget_set_size(press, 84.0f, 84.0f);
            Rwidget_set_metric(press, R_METRIC_PADDING_X, 0.0f);
            Rwidget_set_metric(press, R_METRIC_CORNER_RADIUS, 22.0f);
            Rwidget_set_name(press, ("automaton.face:" + std::to_string(index)).c_str());
            Rwidget_set_accessible_name(press, (std::string("Portrait: ") + kPortraitNames[index]).c_str());
            Rwidget_set_tooltip(press, kPortraitNames[index]);
            Rbutton_set_clicked_callback(press, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string tag = Rwidget_get_name(button);
                const int index = std::clamp(std::atoi(tag.substr(tag.find(':') + 1).c_str()), 0, kPortraits - 1);
                Automata automata(app.workspace_.root());
                for (auto who : automata.automatons()) {
                    if (who.slug != app.automaton_slug_) continue;
                    who.face = kPortraitNames[index];
                    try {
                        automata.save_self(who);
                        app.set_status(who.name + "'s portrait: " + who.face);
                    } catch (const std::exception& failed) {
                        app.set_status(std::string("Could not save: ") + failed.what());
                    }
                }
                app.refresh_automaton_faces();
                Rwidget_play_transition(app.id("automaton.mark"), R_TRANSITION_POP, 0.0f);
                app.automata_shown_.clear();
            }, this);
            const auto portrait = Rwidget_add_child(cell, Rwidget_create(R_WIDGET_CUSTOM));
            Rwidget_set_size(portrait, 72.0f, 72.0f);
            Rwidget_set_hit_testable(portrait, R_FALSE);
            Rwidget_set_accessible_hidden(portrait, R_TRUE);
            Rslot_set_halign(portrait, R_HALIGN_CENTER);
            Rslot_set_valign(portrait, R_VALIGN_CENTER);
            Rcustom_set_paint_callback(portrait, &App::paint_automaton_mark, this);
            automaton_face_options_.emplace_back(portrait, 0, index);
        }
    }
    }
    refresh_automaton_faces();
    float x = 0, y = 0, w = 0, h = 0;
    Rwidget_get_rect(id("automaton.mark"), &x, &y, &w, &h);
    Rpopup_open(window_, automaton_face_popup_, x - 8.0f, y + h + 10.0f, nullptr, nullptr);
    Rwidget_play_transition(automaton_face_popup_, R_TRANSITION_POP, 0.0f);
}

// Each choice in the picker shows this automaton with that part, and the ones it has are marked.
void App::refresh_automaton_faces() {
    Automata automata(workspace_.root());
    FaceList all;
    std::string name;
    for (const auto& one : automata.automatons()) {
        all.emplace_back(one.name, one.face);
        if (one.slug == automaton_slug_) name = one.name;
    }
    if (name.empty()) return;
    const auto has = mark_seed(all, name);
    for (const auto& [portrait, part, index] : automaton_face_options_) {
        const auto handle = reinterpret_cast<void*>(((1 + index) * 16 + (has == 1 + index ? 14 : 15)) * 1024 + static_cast<intptr_t>(R_COLOR_ACCENT));
        if (Rwidget_get_user_handle(portrait) == handle) continue;
        Rwidget_set_user_handle(portrait, handle);
        Rwidget_invalidate(portrait);
    }
    // the face beside its name follows at once
    if (const auto mark = id("automaton.mark"); Rwidget_get_user_handle(mark)) {
        const auto packed = reinterpret_cast<intptr_t>(Rwidget_get_user_handle(mark));
        const auto handle = reinterpret_cast<void*>((has * 16 + (packed / 1024) % 16) * 1024 + packed % 1024);
        if (handle != Rwidget_get_user_handle(mark)) {
            Rwidget_set_user_handle(mark, handle);
            Rwidget_invalidate(mark);
        }
    }
}

std::string App::automaton_form() const {
    Automaton who;
    who.purpose = Rtext_editor_get_text(id("automaton.purpose"));
    who.why = Rtext_editor_get_text(id("automaton.why"));
    who.never = Rtext_editor_get_text(id("automaton.never"));
    who.notes = Rtext_editor_get_text(id("automaton.notes"));
    while (!who.notes.empty() && std::isspace(static_cast<unsigned char>(who.notes.back()))) who.notes.pop_back();
    who.energy_usd = kEnergies[std::clamp(Rcombo_box_get_selected(id("automaton.energy")), 0, kLastEnergy)];
    return form_of(who, automaton_skills_);
}

// The newest of what the person and one of them said, the person's words dimmer, and a line while it
// has not answered yet.
void App::fill_automaton_talk(Rid box, const nlohmann::json& said, const std::string& name, bool hearing, size_t newest) {
    const size_t from = said.size() > newest ? said.size() - newest : 0;
    for (size_t i = from; i < said.size(); ++i) {
        const bool you = said[i].value("you", false);
        auto text = said[i].value("text", "");
        if (newest <= 2 && text.size() > 420) text = text.substr(0, text.rfind(' ', 420)) + "…";
        const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 10);
        const auto key = label(row, you ? "YOU" : "IT", 11, "section", false);
        Rwidget_set_min_size(key, 26, 0);
        Rslot_set_padding(key, 0, 2, 0, 0);
        Rwidget_set_accessible_name(key, you ? "You said" : (name + " answered").c_str());
        Rslot_set_fill(label(row, text, 13, you ? "muted" : nullptr), 1);
    }
    if (hearing) {
        const auto wait = label(box, name + " is listening…", 12, "muted");
        Rwidget_set_color_role(wait, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    }
}

// The line where the person speaks to one of them. Enter sends it: it answers at once, awake or not.
Rid App::automaton_say_input(Rid parent, const std::string& slug, const std::string& name) {
    const bool talking = live_on_ && live_to_ == slug;
    // One capsule, as a composer: the words, the talk aloud, and the microphone as its round end.
    const auto capsule = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_BORDER));
    // (the field's own ground and edge, in every theme: read again each time the pane is drawn)
    {
        float r = 0, g = 0, b = 0, alpha = 1;
        Rtheme_get_color(R_COLOR_INPUT, &r, &g, &b, &alpha);
        Rborder_set_background(capsule, r, g, b, alpha);
    }
    Rborder_set_outline_role(capsule, 1, talking ? R_COLOR_ACCENT : R_COLOR_CONTROL_BORDER, talking ? 0.7f : 1.0f);
    Rborder_set_corner_radius(capsule, 23, 23, 23, 23);
    Rborder_set_padding(capsule, 16, 5, 5, 5);
    const auto row = Rwidget_add_child(capsule, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(row, 4);
    const auto say = Rwidget_add_child(row, Rwidget_create(R_WIDGET_TEXT_INPUT));
    Rwidget_set_class(say, "captain-ask");
    Rwidget_set_size(say, -1.0f, 34.0f);
    Rslot_set_fill(say, 1);
    Rslot_set_valign(say, R_VALIGN_CENTER);
    Rwidget_set_name(say, ("automata.say:" + slug + "\n" + name).c_str());
    Rtext_input_set_placeholder(say, (talking ? "Talking with " + name + " · just speak" : "Say something to " + name + "…").c_str());
    Rwidget_set_accessible_name(say, ("Say something to " + name).c_str());
    Rwidget_set_tooltip(say, "Speak to it: Enter sends. It answers now, and decides what your words change. It spends a little of its energy");
    if (const auto draft = automata_say_draft_.find(slug); draft != automata_say_draft_.end()) Rtext_input_set_text(say, draft->second.c_str());
    Rtext_input_set_changed_callback(say, [](Rid input, const char* text, void* user) {
        auto& app = *static_cast<App*>(user);
        const std::string tag = std::string(Rwidget_get_name(input)).substr(std::string("automata.say:").size());
        app.automata_say_draft_[tag.substr(0, tag.find('\n'))] = text ? text : "";
        app.automata_say_at_ = static_cast<std::int64_t>(std::time(nullptr));
    }, this);
    Rtext_input_set_committed_callback(say, [](Rid input, const char* text, void* user) {
        auto& app = *static_cast<App*>(user);
        const std::string tag = std::string(Rwidget_get_name(input)).substr(std::string("automata.say:").size());
        const auto cut = tag.find('\n');
        const std::string words = text ? text : "";
        Rtext_input_set_text(input, "");
        app.say_to_automaton(tag.substr(0, cut), tag.substr(cut + 1), words);
    }, this);
    const auto live = Rwidget_add_child(row, controls::button(talking ? "End" : "Live", controls::Button::Flat));
    if (const auto sign = icon_texture("live"); sign != R_INVALID_ID) Rbutton_set_icon(live, sign, 14.0f);
    Rwidget_set_size(live, -1.0f, 34.0f);
    Rslot_set_valign(live, R_VALIGN_CENTER);
    Rwidget_set_name(live, ("automata.live:" + slug + "\n" + name).c_str());
    Rwidget_set_tooltip(live, talking ? "End the talk" : ("Talk with " + name + ": hands-free. You speak, it answers aloud").c_str());
    Rwidget_set_accessible_name(live, talking ? "End the talk" : ("Talk with " + name + " aloud").c_str());
    Rbutton_set_clicked_callback(live, [](Rid button, void* user) {
        auto& app = *static_cast<App*>(user);
        const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.live:").size());
        const auto cut = tag.find('\n');
        // (the pane is drawn again by this: not from inside its own button)
        app.encore_pending_.push_back([&app, slug = tag.substr(0, cut), name = tag.substr(cut + 1)] { app.live_with_automaton(slug, name); });
    }, this);
    // Aloud: the microphone (say it, and it is sent), and a talk with it (speak, and it answers aloud).
    const auto mic = Rwidget_add_child(row, controls::button("", controls::Button::Primary));
    if (const auto sign = icon_texture("mic"); sign != R_INVALID_ID) Rbutton_set_icon(mic, sign, 16.0f);
    Rwidget_set_size(mic, 34.0f, 34.0f);
    Rwidget_set_metric(mic, R_METRIC_CORNER_RADIUS, 17.0f);
    Rwidget_set_metric(mic, R_METRIC_PADDING_X, 0.0f);
    Rslot_set_valign(mic, R_VALIGN_CENTER);
    Rwidget_set_name(mic, ("automata.mic:" + slug + "\n" + name).c_str());
    Rwidget_set_tooltip(mic, ("Say it aloud to " + name + ": press, speak, press again. What is heard is sent").c_str());
    Rwidget_set_accessible_name(mic, ("Say it aloud to " + name).c_str());
    Rbutton_set_clicked_callback(mic, [](Rid button, void* user) {
        auto& app = *static_cast<App*>(user);
        if (app.voice_.phase() == Voice::Phase::Listening) return app.voice_end();
        if (app.voice_.phase() != Voice::Phase::Idle) return;
        const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.mic:").size());
        const auto cut = tag.find('\n');
        app.voice_held_ = false;
        app.voice_started_by_ = "voice.dictate";
        app.voice_begin(VoiceFor::Text, R_INVALID_ID, "");
        if (app.voice_.phase() != Voice::Phase::Listening) return;   // (it could not begin, and said why)
        app.automata_voice_slug_ = tag.substr(0, cut);
        app.automata_voice_name_ = tag.substr(cut + 1);
    }, this);
    return say;
}

void App::say_to_automaton(const std::string& slug, const std::string& name, const std::string& words) {
    automata_say_draft_.erase(slug);
    automata_say_at_ = 0;
    if (words.find_first_not_of(" \t\r\n") == std::string::npos) return;
    try {
        Automata(workspace_.root()).ask_say(slug, words);
        set_status(SchedulerLock(workspace_.root(), "", "automata.lock").holder().empty()
            ? name + " will answer when Stellar's loop runs · nothing is running it now" : name + " is listening");
    } catch (const std::exception& failed) {
        set_status(std::string("Could not speak to it: ") + failed.what());
    }
    automata_shown_.clear();
    automaton_talk_shown_.clear();
}

void App::open_automaton_page(const std::string& slug) {
    automaton_slug_ = slug;
    automaton_face_options_.clear();
    automaton_file_ = 0;
    automaton_form_base_ = "\x01";   // nothing taken yet: the fields are filled at the first refresh
    automaton_text_base_.clear();
    automaton_text_of_.clear();
    automaton_skills_shown_.clear();
    automaton_beats_shown_.clear();
    automaton_talk_shown_.clear();
    Rtext_editor_set_text(id("automaton.text"), "");
    set_sidebar_visibility(false, false);
    set_active_view(id("more.tabs"), kAutomatonView);
    set_active_view(id("center.tabs"), 3);
    // It comes in: who it is from the left, its files a moment after.
    automaton_arrives_ = true;
    Rwidget_play_transition(id("automaton.card"), R_TRANSITION_FLY_RIGHT, 0.0f);
    Rwidget_play_transition(id("automaton.files"), R_TRANSITION_FADE, 0.10f);
    refresh_automaton_page();
    refresh_navigation();
}

void App::refresh_automaton_page() {
    if (automaton_slug_.empty()) return;
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    Automata automata(workspace_.root());
    automata.load();
    Automaton who;
    bool lives = false;
    for (auto& one : automata.automatons()) {
        if (one.slug != automaton_slug_) continue;
        who = std::move(one);
        lives = true;
    }
    if (!lives) {   // it no longer lives here
        automaton_slug_.clear();
        open_automata_view();
        return;
    }
    const auto set = [&](const char* name, const std::string& text) {
        if (const char* shown = Rlabel_get_text(id(name)); !shown || text != shown) Rlabel_set_text(id(name), text.c_str());
    };
    set("automaton.name", who.name);
    std::string doing, feeling;
    {
        const auto state = automata.to_json(now);
        for (const auto& one : state["automatons"]) {
            if (one.value("slug", "") != who.slug) continue;
            doing = one.value("doing", ""), feeling = one.value("feeling", "");
            // What you two said, and the line where you speak to it.
            const auto said = one.contains("talk") ? one["talk"] : nlohmann::json::array();
            const auto shown = who.slug + said.dump() + (one.value("hearing", false) ? "h" : "");
            if (shown == automaton_talk_shown_ || now - automata_say_at_ < 8) continue;
            automaton_talk_shown_ = shown;
            const auto box = id("automaton.talk");
            Rwidget_clear_children(box);
            fill_automaton_talk(box, said, who.name, one.value("hearing", false), 6);
            automaton_say_input(box, who.slug, who.name);
        }
    }
    {
        const int pace = doing == "asleep" || doing == "tired" ? 0 : doing == "thinking" || doing == "working" || doing == "listening" ? 2 : 1;
        FaceList names;
        for (const auto& one : automata.automatons()) names.emplace_back(one.name, one.face);
        const auto handle = reinterpret_cast<void*>((mark_seed(names, who.name) * 16 + mark_mood(doing, feeling)) * 1024
                                                    + static_cast<intptr_t>(pace == 0 ? R_COLOR_TEXT_DISABLED : R_COLOR_ACCENT));
        if (Rwidget_get_user_handle(id("automaton.mark")) != handle) {
            Rcustom_set_paint_callback(id("automaton.mark"), &App::paint_automaton_mark, this);
            Rwidget_set_user_handle(id("automaton.mark"), handle);
            Rwidget_invalidate(id("automaton.mark"));
        }
        static std::string coloured;
        if (coloured != who.slug + doing) {
            coloured = who.slug + doing;
            Rwidget_set_color_role(id("automaton.doing"), R_COLOR_TEXT, doing == "needs you" ? R_COLOR_WARNING : doing == "waits for you" ? R_COLOR_SUCCESS
                                   : pace == 0 ? R_COLOR_TEXT_DISABLED : pace == 2 ? R_COLOR_ACCENT : R_COLOR_TEXT, 1.0f);
        }
    }
    std::transform(doing.begin(), doing.end(), doing.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    set("automaton.doing", doing);

    // The fields follow the file while the person has not changed them.
    const std::set<std::string> given(who.skills.begin(), who.skills.end());
    const auto on_file = form_of(who, given);
    const bool untouched = automaton_form_base_ == "\x01" || automaton_form() == automaton_form_base_;
    if (untouched && on_file != automaton_form_base_) {
        automaton_form_base_ = on_file;
        automaton_skills_ = given;
        automaton_skills_shown_.clear();
        Rtext_editor_set_text(id("automaton.purpose"), who.purpose.c_str());
        Rtext_editor_set_text(id("automaton.why"), who.why.c_str());
        Rtext_editor_set_text(id("automaton.never"), who.never.c_str());
        Rtext_editor_set_text(id("automaton.notes"), who.notes.c_str());
        Rcombo_box_set_selected(id("automaton.energy"), nearest(kEnergies, who.energy_usd));
    }
    refresh_automaton_faces();

    // Its skills: those of the workspace, and any it was given that are no longer there.
    auto skills = skills_here(workspace_.root());
    for (const auto& skill : automaton_skills_) if (std::find(skills.begin(), skills.end(), skill) == skills.end()) skills.push_back(skill);
    std::string key;
    for (const auto& skill : skills) key += skill + (automaton_skills_.count(skill) ? "+," : ",");
    if (key != automaton_skills_shown_) {
        automaton_skills_shown_ = key;
        const auto box = id("automaton.skills");
        Rwidget_clear_children(box);
        if (skills.empty()) label(box, "This workspace has no skills yet (.stellar/skills, .claude/skills)", 13, "muted", false);
        Rid row = 0;
        int in_row = 0;
        size_t width = 0;
        for (const auto& skill : skills) {
            const bool has = automaton_skills_.count(skill) > 0;
            // (rows of chips: a new one when this one would not fit)
            if (!row || in_row >= 4 || width + skill.size() > 46) {
                row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
                Rpanel_set_spacing(row, 6);
                in_row = 0;
                width = 0;
            }
            ++in_row;
            width += skill.size() + 5;
            const auto chip = Rwidget_add_child(row, controls::button(((has ? "✓  " : "+  ") + skill).c_str(), controls::Button::Inline));
            Rwidget_set_name(chip, ("automaton.skill:" + skill).c_str());
            Rwidget_set_color_role(chip, R_COLOR_TEXT, has ? R_COLOR_ACCENT : R_COLOR_TEXT_PLACEHOLDER, 1.0f);
            Rwidget_set_tooltip(chip, has ? "It has this skill · press to take it away" : "Press to give it this skill");
            if (skill == automaton_toggled_) Rwidget_play_transition(chip, R_TRANSITION_POP, 0.0f);
            Rbutton_set_clicked_callback(chip, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string skill = std::string(Rwidget_get_name(button)).substr(std::string("automaton.skill:").size());
                if (!app.automaton_skills_.erase(skill)) app.automaton_skills_.insert(skill);
                app.automaton_toggled_ = skill;
                // (the chips are drawn again at the next tick, not from inside this one's own callback)
            }, this);
        }
    }
    // Its heartbeats and its steps, newest first: each opens the turn it tells of.
    std::string beats;
    std::vector<AutomataLogLine> lines;
    for (auto& line : automata.log(400)) {
        if (line.slug != who.slug && !(line.slug.empty() && line.who == who.name)) continue;
        if (line.kind == "born" || line.kind == "landed" || line.kind == "dropped" || line.kind == "stop") continue;
        beats += std::to_string(line.at) + line.thread + ";";
        lines.push_back(std::move(line));
        if (lines.size() >= 30) break;
    }
    beats += std::to_string(now / 60);
    if (beats != automaton_beats_shown_) {
        automaton_beats_shown_ = beats;
        const auto box = id("automaton.beats");
        Rwidget_clear_children(box);
        if (lines.empty()) label(box, "Its heart has not beaten yet.", 13, "muted", false);
        for (const auto& line : lines) {
            // (its name is left out: every line here is its own)
            std::string text = line.text.rfind(who.name + " ", 0) == 0 ? line.text.substr(who.name.size() + 1) : line.text;
            if (!text.empty()) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
            const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 10);
            if (automaton_arrives_) Rwidget_play_transition(row, R_TRANSITION_FLY_UP, 0.18f + 0.04f * static_cast<float>(&line - lines.data()));
            const auto when = label(row, ago(line.at, now), 12, "muted", false);
            Rwidget_set_min_size(when, 34, 0);
            Rslot_set_padding(when, 0, 2, 0, 0);
            Rslot_set_fill(label(row, text, 13, line.kind == "beat" ? nullptr : "muted"), 1);
            if (line.thread.empty()) continue;
            const auto open = Rwidget_add_child(row, controls::button("Read", controls::Button::Inline));
            if (const auto sign = icon_texture("read"); sign != R_INVALID_ID) Rbutton_set_icon(open, sign, 13.0f);
            Rwidget_set_name(open, ("automaton.turn:" + line.thread).c_str());
            Rwidget_set_tooltip(open, "Open this turn: what it looked at and everything it said");
            Rslot_set_valign(open, R_VALIGN_TOP);
            Rbutton_set_clicked_callback(open, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string thread = std::string(Rwidget_get_name(button)).substr(std::string("automaton.turn:").size());
                if (app.lead_process_->running() || app.wiki_process_->running()) {
                    app.set_status("A chat is working · open the turn when it ends");
                    return;
                }
                app.thread_store_.load();
                if (!app.thread_store_.find(thread)) {
                    app.set_status("That turn's chat is no longer kept");
                    return;
                }
                app.set_active_view(app.id("center.tabs"), 0);
                app.open_thread(thread);
            }, this);
        }
    }
    automaton_toggled_.clear();
    automaton_arrives_ = false;
    const bool form_dirty = automaton_form() != automaton_form_base_;
    static int form_was = -1;
    if (form_was != static_cast<int>(form_dirty)) {
        form_was = form_dirty;
        Rwidget_set_enabled(id("automaton.form.save"), form_dirty ? R_TRUE : R_FALSE);
    }
    set("automaton.form.note", form_dirty ? "Not saved" : who.born.empty() ? "" : "Born " + who.born);

    // The text follows its file while the person has not typed in it.
    const auto file = automata.folder() / who.slug / kAutomatonFiles[automaton_file_];
    std::string text;
    try { text = read_file(file); } catch (const std::exception&) {}
    const std::string of = who.slug + "/" + kAutomatonFiles[automaton_file_];
    const std::string in_editor = Rtext_editor_get_text(id("automaton.text"));
    const bool text_dirty = of == automaton_text_of_ && in_editor != automaton_text_base_;
    if (of != automaton_text_of_ || (!text_dirty && text != automaton_text_base_)) {
        if (!automaton_text_of_.empty() && of != automaton_text_of_) Rwidget_play_transition(id("automaton.text.box"), R_TRANSITION_FADE, 0.0f);
        automaton_text_of_ = of;
        automaton_text_base_ = text;
        // (one short line each: a placeholder is not wrapped and keeps no line breaks)
        static const char* const empty[] = {
            "Who it is: # its name, then Purpose:, Why:, Never:, Energy:",
            "No goal yet. It writes its own here at a heartbeat.",
            "Empty. It writes here at every heartbeat."};
        Rtext_editor_set_placeholder(id("automaton.text"), empty[automaton_file_]);
        Rtext_editor_set_text(id("automaton.text"), text.c_str());
    }
    static int text_was = -1;
    if (text_was != static_cast<int>(text_dirty)) {
        text_was = text_dirty;
        Rwidget_set_enabled(id("automaton.file.save"), text_dirty ? R_TRUE : R_FALSE);
    }
    set("automaton.file.note", text_dirty ? "Not saved" : ".stellar/automata/" + of + (automaton_file_ == 0 ? "" : " · its own; it is told when you change it"));
    static const char* const tabs[] = {"automaton.file.self", "automaton.file.goals", "automaton.file.journal"};
    static int tab_was = -1;
    if (tab_was != automaton_file_) {
        tab_was = automaton_file_;
        for (int i = 0; i < 3; ++i) Rbutton_set_style(id(tabs[i]), i == automaton_file_ ? R_BUTTON_PRIMARY : R_BUTTON_DEFAULT);
    }
}

} // namespace stellar
