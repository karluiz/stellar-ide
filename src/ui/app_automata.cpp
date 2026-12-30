// Automata in the app: a chat with the forge, where the person says who they need and an automaton is
// born with that purpose, and a pane beside it with everyone who lives in this workspace: how each
// feels, the goals it set itself, its journal, and what waits for the person. Their hearts beat in the
// login service (stellar-ide serve, remote_server.cpp); this page gives its orders through the files of
// .stellar/automata/ (src/core/automata.hpp).

#include "app.hpp"

#include "automata.hpp"
#include "review.hpp"
#include <raven_web.h>
#include "egress.hpp"
#include "controls.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>

namespace stellar {
namespace {

constexpr double kLimits[] = {5.0, 10.0, 15.0, 20.0, 30.0, 40.0, 50.0, 65.0, 80.0, 100.0, 150.0, 200.0};   // the home's day, a cell each
constexpr const char* kHome = "\thome";   // the home's own cell among the stamina cells
// A day's stamina, a cell each (the twelve cells of the stamina control).
constexpr double kEnergies[] = {5.0, 10.0, 15.0, 20.0, 25.0, 30.0, 50.0, 60.0, 75.0, 100.0, 125.0, 150.0};
constexpr int kLastEnergy = 11;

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

// Stamina in words: what a day of that many cells is called, and what it means in steps.
const char* stamina_name(int cells) { return cells <= 2 ? "A stroll" : cells <= 6 ? "An errand" : cells <= 9 ? "A day\u2019s work" : "Tireless"; }
std::string stamina_means(double energy, double step_cost) {
    const bool guess = step_cost <= 0.0;
    const int steps = std::max(1, static_cast<int>(std::floor(energy / (guess ? 3.5 : step_cost))));
    return "about " + std::to_string(steps) + (steps == 1 ? " step" : " steps") + (guess ? " · a first guess" : " · from what its steps have cost");
}
// The cell itself: twelve cells in a case. Those of its day are lit, what it has spent of them is
// grey from the left, the rest turn to the warning colour when little is left; a setter shows where
// its edge is held, and a notch where the home's own limit for a day ends.
template <class Look>   // (App::Stamina, which is the app's own)
void paint_stamina(Rid widget, RPainter* painter, float width, float height, const Look& look) {
    float tr = 1, tg = 1, tb = 1, ta = 1, ar = 1, ag = 1, ab = 1, aa = 1, wr = 1, wg = 1, wb = 1, wa = 1;
    Rwidget_get_color(widget, R_COLOR_TEXT, &tr, &tg, &tb, &ta);
    Rwidget_get_color(widget, R_COLOR_ACCENT, &ar, &ag, &ab, &aa);
    Rwidget_get_color(widget, R_COLOR_WARNING, &wr, &wg, &wb, &wa);
    constexpr int kCells = 12;
    const float nub = std::max(4.0f, height * 0.16f), case_w = width - nub - 1.0f, top = look.setter ? 5.0f : 0.0f, case_h = height - 2.0f * top;
    const float pad = std::max(2.5f, case_h * 0.12f), gap = std::max(2.0f, case_h * 0.09f), radius = case_h * 0.30f;
    const float seg = (case_w - 2.0f * pad - gap * (kCells - 1)) / kCells, cell_h = case_h - 2.0f * pad;
    Rdraw_rect(painter, 0, top, case_w, case_h, radius, tr, tg, tb, 0.05f);
    Rdraw_rect_outline(painter, 0, top, case_w, case_h, radius, 1.0f, tr, tg, tb, 0.20f);
    Rdraw_rect(painter, case_w + 1.0f, top + case_h * 0.5f - case_h * 0.2f, nub, case_h * 0.4f, nub * 0.4f, tr, tg, tb, 0.20f);
    const bool low = !look.setter && look.spent >= 0.85f;
    const float spent_cells = look.spent * static_cast<float>(look.cells);
    for (int i = 0; i < kCells; ++i) {
        const float x = pad + static_cast<float>(i) * (seg + gap), y = top + pad, r = std::min(cell_h * 0.28f, seg * 0.4f);
        if (i >= look.cells) { Rdraw_rect(painter, x, y, seg, cell_h, r, tr, tg, tb, 0.07f); continue; }
        const float gone = std::clamp(spent_cells - static_cast<float>(i), 0.0f, 1.0f);
        if (gone < 1.0f) Rdraw_rect(painter, x, y, seg, cell_h, r, low ? wr : ar, low ? wg : ag, low ? wb : ab, 1.0f);
        if (gone >= 1.0f) Rdraw_rect(painter, x, y, seg, cell_h, r, tr, tg, tb, 0.22f);
        else if (gone > 0.0f) Rdraw_rect(painter, x, y, std::max(seg * gone, r * 2.0f), cell_h, r, tr * 0.45f, tg * 0.45f, tb * 0.45f, 1.0f);
    }
    if (!look.setter) return;
    // (the home gives no more than this to all of them together)
    if (look.home_cells < kCells) {
        const float x = pad + static_cast<float>(look.home_cells) * (seg + gap) - gap * 0.5f;
        Rdraw_line(painter, x, top - 4.0f, x, top + case_h + 4.0f, 1.0f, wr, wg, wb, 0.8f);
    }
    const float edge = pad + static_cast<float>(look.cells) * (seg + gap) - gap * 0.5f;
    Rdraw_rect(painter, edge - 2.5f, 0.0f, 5.0f, height, 2.5f, tr, tg, tb, 1.0f);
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
    if (turn_action(name)) return true;
    if (name == "nav.automata") open_automata_view();
    else if (name == "automata.toggle" || name == "automata.limits") {
        if (automata_loading_) return true;
        Automata automata(workspace_.root());
        automata.load();
        auto settings = automata.settings();
        if (name == "automata.toggle") settings.on = !settings.on;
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
    else if (name == "automata.fold" || name == "automata.unfold") {
        // Folded away: in the awakening the room is its alone again; beside a talk a rail stays at the edge.
        const bool fold = name == "automata.fold";
        automata_pane_back_ = 0;   // (the person placed it: it is not moved back when a page closes)
        if (fold && chat_empty_automata_ && Rwidget_is_valid(chat_empty_)) automata_pane_open_ = false;
        else automata_pane_folded_ = fold;
        // (it leaves as it came: towards the window's edge, fading)
        if (fold && Raccessibility_get_reduce_motion() == 0 && Rwidget_get_visibility(id("automata.pane")) == R_VISIBLE) automata_pane_leaving_ = std::chrono::steady_clock::now();
        pump_automata();
    }
    else if (name == "automata.gear") {
        automata_setup_ = !automata_setup_;
        show_automata_place();
    }
    else if (name == "automata.image") {
        if (automata_loading_) return true;
        Automata automata(workspace_.root());
        automata.load();
        auto settings = automata.settings();
        const char* text = Rtext_input_get_text(id("automata.image"));
        settings.image = text ? text : "";
        automata.set_settings(settings, now);
        set_status(settings.image.find_first_not_of(" \t") == std::string::npos ? "No image · a sealed one is fenced instead" : "A sealed one runs in a container made from " + settings.image);
        automata_shown_.clear();
    }
    else if (name == "automata.allowed") {
        if (automata_loading_) return true;
        Automata automata(workspace_.root());
        automata.load();
        auto settings = automata.settings();
        const char* text = Rtext_input_get_text(id("automata.allowed"));
        std::stringstream words(text ? text : "");
        settings.allowed.clear();
        for (std::string word; words >> word;) {
            while (!word.empty() && (word.back() == ',' || word.back() == ';')) word.pop_back();
            if (word == "usual") {
                for (const auto& host : egress_usual(settings.harness)) if (std::find(settings.allowed.begin(), settings.allowed.end(), host) == settings.allowed.end()) settings.allowed.push_back(host);
            }
            else if (!word.empty() && std::find(settings.allowed.begin(), settings.allowed.end(), word) == settings.allowed.end()) settings.allowed.push_back(word);
        }
        automata.set_settings(settings, now);
        set_status(settings.allowed.empty() ? "No list · a sealed one reaches everything, as before" : "A sealed one reaches " + std::to_string(settings.allowed.size()) + " hosts and nothing else");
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
    else if (name == "automaton.tab") {
        // 0 is the talk; 1 to 3 are its own files, which share one editor.
        const int tab = active_view(id("automaton.tabs")), now = automaton_chat_ ? 0 : automaton_file_ + 1;
        if (tab == now) return true;
        if (tab == 0) {
            automaton_chat_ = true;
            refresh_automaton_page();
            Rscroll_box_scroll_to_end(id("automaton.chat.scroll"));
        } else if (!automaton_chat_ && std::string(Rtext_editor_get_text(id("automaton.text"))) != automaton_text_base_) {
            set_status("The text is not saved · save it first, or undo your changes");
            set_active_view(id("automaton.tabs"), now);
        } else {
            automaton_file_ = tab - 1;
            automaton_chat_ = false;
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
                who.energy_usd = place_energy();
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
    {   // (the forge's definition may be new in the folder: the one open in Agents stays the one open)
        const std::string open = current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size()) ? agents_[static_cast<size_t>(current_agent_)].name : std::string();
        agents_ = workspace_.agents();
        if (!open.empty()) for (int i = 0; i < static_cast<int>(agents_.size()); ++i) if (agents_[static_cast<size_t>(i)].name == open) current_agent_ = i;
        refresh_lists();
    }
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
    Rwidget_set_size(being, 500.0f, 264.0f);
    Rwidget_set_hit_testable(being, R_FALSE);
    Rwidget_set_accessible_hidden(being, R_TRUE);
    Rslot_set_halign(being, R_HALIGN_FILL);
    Rslot_set_padding(being, 0, 0, 0, 0);
    Rcustom_set_paint_callback(being, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto view = app.scene_view(widget);
        const float t = view.still ? 0.0f : view.time;
        float r = 1, g = 1, b = 1, a = 1;
        Rwidget_get_color(widget, R_COLOR_ACCENT, &r, &g, &b, &a);
        const float cx = width * 0.5f, cy = height * 0.46f;
        const int state = static_cast<int>(reinterpret_cast<intptr_t>(Rwidget_get_user_handle(widget))) - 1;
        const bool awake = state >= 100;
        // Itself, as every empty page is: a scene in two inks (empty_signs.cpp). A heart of stars that
        // gathers out of the dark and beats; asleep, half as fast.
        (void)t; (void)r; (void)g; (void)b; (void)a; (void)cx; (void)cy;
        paint_empty_sign(awake ? "automata" : "automata.asleep", widget, painter, width, height, view);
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
    chat_empty_title_ = words(22.0f, "title display");   // (the sizes of every empty page: DESIGN.md, "Empty states: the map")
    Rlabel_set_font(chat_empty_title_, display_font());
    chat_empty_line_ = words(14.0f, "muted");
    chat_empty_after_ = Rwidget_add_child(id("transcript"), Rwidget_create(R_WIDGET_SPACER));
    Rslot_set_fill(chat_empty_after_, 1.0f);
    // What it already lives for, just above the composer: a light and a name each.
    chat_empty_examples_ = Rwidget_add_child(id("transcript"), Rwidget_create(R_WIDGET_VBOX));
    Rslot_set_halign(chat_empty_examples_, R_HALIGN_CENTER);
    Rslot_set_padding(chat_empty_examples_, 0, 0, 0, 6);
    automata_lights_.clear();
    refresh_automata_empty();
}

// The one in the room is the one not born yet; those who already live here are the lights below.
namespace {
// How a state looks wherever it is shown: its sign and its colour, the same in every theme.
struct StatusLook { const char* state; const char* sign; float r, g, b; };
const StatusLook& status_look(const std::string& doing) {
    static const StatusLook looks[] = {
        {"thinking", "spark", 0.72f, 0.60f, 1.00f}, {"working", "run", 0.36f, 0.66f, 1.00f}, {"listening", "mic", 0.35f, 0.82f, 0.95f},
        {"waits for you", "check", 0.36f, 0.84f, 0.52f}, {"needs you", "alert", 0.98f, 0.74f, 0.26f}, {"newborn", "mark-star", 1.00f, 0.58f, 0.78f},
        {"tired", "credits", 0.90f, 0.58f, 0.38f}, {"asleep", "moon", 0.62f, 0.66f, 0.74f}, {"", "pause", 0.54f, 0.76f, 0.96f}};
    for (const auto& one : looks) if (doing == one.state) return one;
    return looks[8];
}
}  // namespace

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
    // As many side by side as the room holds, in centred rows. (A centred wrap box takes the width of one and stacks them.)
    float room_x = 0, room_y = 0, room_w = 0, room_h = 0;
    Rwidget_get_rect(id("transcript"), &room_x, &room_y, &room_w, &room_h);
    const int per = std::clamp(static_cast<int>((room_w + 12.0f) / 216.0f), 1, 4);
    key += "per " + std::to_string(per);
    if (key == automata_lights_ || !Rwidget_is_valid(chat_empty_examples_)) return;
    // (they fly up when they first come or one changes, not when the room only got wider or narrower)
    const bool lights_arrive = automata_lights_.substr(0, automata_lights_.rfind("per ")) != key.substr(0, key.rfind("per "));
    automata_lights_ = key;
    Rwidget_clear_children(chat_empty_examples_);
    if (all.empty()) return;
    // Each one is a capsule: its portrait, its name, and what it is doing in its own colour. A press opens its place.
    Rpanel_set_spacing(chat_empty_examples_, 12);
    FaceList names;
    for (const auto& who : all) names.emplace_back(who.value("name", ""), who.value("face", ""));
    int nth = 0;
    Rid lights_row = R_INVALID_ID;
    for (const auto& who : all) {
        const std::string doing = who.value("doing", ""), feeling = who.value("feeling", ""), slug = who.value("slug", "");
        const bool needs = doing == "needs you" || doing == "waits for you", asleep = doing == "asleep" || doing == "tired";
        std::string name = who.value("name", "");
        if (name.size() > 24) name = name.substr(0, 23) + "…";
        const std::string does = needs ? doing : asleep ? std::string("asleep") : !doing.empty() ? doing : feeling.empty() ? std::string("resting") : feeling;
        if (nth % per == 0) {
            lights_row = Rwidget_add_child(chat_empty_examples_, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(lights_row, 12);
            Rslot_set_halign(lights_row, R_HALIGN_CENTER);
        }
        const auto stack = Rwidget_add_child(lights_row, Rwidget_create(R_WIDGET_OVERLAY));
        Rslot_set_valign(stack, R_VALIGN_CENTER);
        if (Raccessibility_get_reduce_motion() == 0 && lights_arrive) Rwidget_play_transition(stack, R_TRANSITION_FLY_UP, 0.06f * static_cast<float>(nth));
        ++nth;
        // Its card is drawn in its state's colour: a faint wash and a fine edge, both stronger under the pointer.
        const auto& look = status_look(doing);
        Rwidget_set_min_size(stack, 204.0f, 60.0f);
        const auto back = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_name(back, ("automata.lightback:" + slug).c_str());
        Rwidget_set_hit_testable(back, R_FALSE);
        Rwidget_set_accessible_hidden(back, R_TRUE);
        Rwidget_set_user_handle(back, const_cast<StatusLook*>(&look));
        Rcustom_set_paint_callback(back, [](Rid widget, RPainter* painter, float width, float height, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto* look = static_cast<const StatusLook*>(Rwidget_get_user_handle(widget));
            if (!look) return;
            const std::string name = Rwidget_get_name(widget);
            const auto press = app.id(("automata.light:" + name.substr(name.find(':') + 1)).c_str());
            const bool over = Rwidget_is_valid(press) && Rwidget_is_hovered(press);
            if (over) Rdraw_shadow(painter, 2, 4, width - 4, height - 4, 16, 18.0f, look->r, look->g, look->b, 0.28f);
            Rdraw_rect(painter, 0, 0, width, height, 16, 0.5f, 0.55f, 0.62f, 0.10f);
            Rdraw_rect(painter, 0, 0, width, height, 16, look->r, look->g, look->b, over ? 0.16f : 0.07f);
            Rdraw_rect_outline(painter, 0.5f, 0.5f, width - 1, height - 1, 16, 1.0f, look->r, look->g, look->b, over ? 0.70f : 0.30f);
        }, this);
        const auto light = Rwidget_add_child(stack, controls::button("", controls::Button::Flat));
        Rwidget_set_metric(light, R_METRIC_CORNER_RADIUS, 16.0f);
        for (const auto role : {R_COLOR_CONTROL, R_COLOR_CONTROL_HOVERED, R_COLOR_CONTROL_PRESSED, R_COLOR_CONTROL_BORDER}) Rwidget_set_color(light, role, 0, 0, 0, 0);
        Rwidget_set_name(light, ("automata.light:" + slug).c_str());
        Rwidget_set_accessible_name(light, (name + ", " + does).c_str());
        Rwidget_set_tooltip(light, ("Open " + name + ": your talk, its goals, its journal").c_str());
        Rbutton_set_clicked_callback(light, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const std::string tag = Rwidget_get_name(button);
            app.automata_pane_open_ = true;
            app.automata_pane_folded_ = false;
            app.automata_one_ = tag.substr(tag.find(':') + 1);
            // (one that needs its person, or holds something for them, opens on what they can do about it)
            app.automata_tab_ = "talk";
            {
                Automata automata(app.workspace_.root());
                automata.load();
                for (const auto& item : automata.items()) if (item.who == app.automata_one_) app.automata_tab_ = "review";
            }
            app.automata_shown_.clear();
            app.pump_automata();
        }, this);
        const auto row = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 10);
        Rwidget_set_hit_testable(row, R_FALSE);
        Rslot_set_padding(row, 10, 8, 18, 8);
        const auto mark = automata_mark(row, mark_seed(names, who.value("name", "")), asleep ? R_COLOR_TEXT_DISABLED : R_COLOR_ACCENT, mark_mood(doing, feeling));
        Rwidget_set_size(mark, 44.0f, 44.0f);
        Rslot_set_valign(mark, R_VALIGN_CENTER);
        const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(words, 0);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        Rpanel_set_spacing(words, 2);
        Rslot_set_fill(words, 1);
        Rlabel_set_ellipsis(label(words, name, 15, "title", false), R_TRUE);
        const auto state_row = Rwidget_add_child(words, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(state_row, 5);
        if (const auto sign = icon_texture(look.sign); sign != R_INVALID_ID) {
            const auto image = Rwidget_add_child(state_row, Rwidget_create(R_WIDGET_IMAGE));
            Rimage_set_texture(image, sign);
            Rimage_set_tint_color(image, look.r, look.g, look.b, 1.0f);
            Rwidget_set_size(image, 11.0f, 11.0f);
            Rslot_set_valign(image, R_VALIGN_CENTER);
        }
        const auto state = label(state_row, does, 12, nullptr, false);
        Rwidget_set_color(state, R_COLOR_TEXT, look.r, look.g, look.b, 1.0f);
        Rslot_set_valign(state, R_VALIGN_CENTER);
    }
}

void App::pump_automata() {
    pump_automata_folds();
    tend_share_service();
    // (STELLAR_AUTOMATON_SHOW=page|skills|sheet|read|talk:<slug>: the first one's own page, the skills picker on it, the sheet of the
    //  turn under way, or of its newest kept turn; for a screenshot taken where no press reaches them)
    if (const char* show = std::getenv("STELLAR_AUTOMATON_SHOW"); show && *show && !automata_shown_.empty()) {
        static int stage = 0;
        static auto since = std::chrono::steady_clock::now();
        const auto waited = std::chrono::steady_clock::now() - since;
        std::string what = show;
        if (stage == 0) since = std::chrono::steady_clock::now(), stage = 1;
        else if (stage == 1 && waited > std::chrono::milliseconds(700)) {
            stage = 2;
            since = std::chrono::steady_clock::now();
            const auto all = Automata(workspace_.root()).automatons();
            if (what.rfind("past:", 0) == 0) automata_past_open_ = true, what = "review:" + what.substr(5);   // (past:<slug>: Review with its past work unfolded)
            if (what.rfind("talk:", 0) == 0 || what.rfind("review:", 0) == 0) {   // (talk:<slug>, review:<slug>: its pane, on that tab)
                automata_pane_open_ = true;
                automata_pane_folded_ = false;
                automata_one_ = what.substr(what.find(':') + 1);
                automata_tab_ = what.substr(0, what.find(':'));
                automata_shown_.clear();
                stage = 3;
            } else if (!all.empty()) open_automaton_page(all.front().slug);
        } else if (stage == 2 && waited > std::chrono::milliseconds(900)) {
            stage = 3;
            if (what == "skills") open_automaton_skills();
            else if (what == "sheet" || what == "read") {
                Automata automata(workspace_.root());
                automata.load();
                const auto state = automata.to_json(static_cast<std::int64_t>(std::time(nullptr)));
                const auto& working = state["working"];
                std::string name;
                for (const auto& one : automata.automatons()) if (one.slug == automaton_slug_) name = one.name;
                if (what == "sheet" && working.is_object() && working["live"].is_object()) open_turn_sheet(automaton_slug_, name, working["live"].value("log", ""), working.value("thread", ""));
                else for (const auto& line : automata.log(400)) if (line.slug == automaton_slug_ && !line.thread.empty()) { open_turn_sheet(automaton_slug_, name, {}, line.thread); break; }
            }
        }
    }
    {
        // A turn's sheet follows its file: looked at twice a second while it is open.
        static auto next = std::chrono::steady_clock::time_point{};
        if (const auto at = std::chrono::steady_clock::now(); !turn_file_.empty() && at >= next) {
            next = at + std::chrono::milliseconds(500);
            refresh_turn_sheet();
        }
    }
    {
        // Whether the person is here: away is the window not being the active one for half an hour, or Stellar closed that long.
        // What happened meanwhile is told at the top of the pane when they come back. Alerts are raised every few seconds.
        static auto next = std::chrono::steady_clock::time_point{};
        if (const auto at = std::chrono::steady_clock::now(); at >= next) {
            next = at + std::chrono::seconds(4);
            const auto now = static_cast<std::int64_t>(std::time(nullptr));
            const auto seen = workspace_.root() / ".stellar" / "automata" / "seen";
            std::error_code error;
            const bool lives = std::filesystem::exists(seen.parent_path() / "state.json", error);
            const bool active = Rwindow_is_valid(window_) && Rwindow_is_active(window_);
            if (lives && !automata_seen_read_) {
                automata_seen_read_ = true;
                std::int64_t last = 0;
                try { last = std::stoll(read_file(seen)); } catch (const std::exception&) {}
                if (last > 0 && now - last > 30 * 60) automata_recap_since_ = last;
            }
            if (!active && automata_away_since_ == 0) automata_away_since_ = now;
            if (active && automata_away_since_ != 0) {
                if (now - automata_away_since_ > 30 * 60) {
                    automata_recap_since_ = automata_away_since_;
                    automata_shown_.clear();
                }
                automata_away_since_ = 0;
            }
            if (lives && active && now - automata_seen_written_ >= 60) {
                automata_seen_written_ = now;
                try { write_file(seen, std::to_string(now) + "\n"); } catch (const std::exception&) {}
            }
            if (lives) alert_automata();
        }
    }
    if (home_limit_pending_ && std::chrono::steady_clock::now() - stamina_changed_ > std::chrono::milliseconds(550)) {
        home_limit_pending_ = false;
        const double amount = kLimits[std::clamp(stamina_[kHome].cells, 1, 12) - 1];
        try {
            Automata automata(workspace_.root());
            automata.load();
            auto settings = automata.settings();
            settings.day_limit_usd = amount;
            automata.set_settings(settings, static_cast<std::int64_t>(std::time(nullptr)));
            set_status("All of them together: up to " + dollars(amount) + " a day");
        } catch (const std::exception& failed) {
            set_status(std::string("Could not write the limit: ") + failed.what());
        }
        automata_shown_.clear();
    }
    // A stamina that was being set is written once the hand has rested for half a second.
    if (!stamina_pending_.empty() && std::chrono::steady_clock::now() - stamina_changed_ > std::chrono::milliseconds(550)) {
        const std::string tag = std::exchange(stamina_pending_, {});
        const auto cut = tag.find('\n');
        const std::string slug = tag.substr(0, cut);
        const double amount = kEnergies[std::clamp(stamina_[slug].cells, 1, 12) - 1];
        try {
            Automata(workspace_.root()).set_energy(slug, amount);
            set_status(tag.substr(cut + 1) + ": " + stamina_name(stamina_[slug].cells) + " · up to " + dollars(amount) + " a day");
        } catch (const std::exception& failed) {
            set_status(std::string("Could not write its file: ") + failed.what());
        }
        automata_shown_.clear();
    }
    {
        // What GitHub answered to a merge or a close asked from a card.
        std::vector<PullRequestResult> results;
        {
            std::lock_guard<std::mutex> lock(automata_pr_mutex_);
            results.swap(automata_pr_results_);
        }
        for (auto& result : results) {
            automata_pr_busy_.erase(result.address);
            while (!result.said.empty() && (result.said.back() == '\n' || result.said.back() == ' ')) result.said.pop_back();
            // gh ends a refusal with a command to run by hand; what it means is said instead.
            if (result.said.find("not mergeable") != std::string::npos || result.said.find("merge conflict") != std::string::npos) {
                result.said = "the base branch changed the same lines since it was made; it has to be brought up to date first";
                Automata(workspace_.root()).ask_look();   // (its card says so within seconds, and offers to bring it up to date)
            }
            else if (const auto line = result.said.rfind('\n'); line != std::string::npos) result.said = result.said.substr(line + 1);
            if (result.worked) {
                automata_pr_done_[result.address] = result.merge ? "Merged" : "Closed";
                // (its author is told at once, and no longer waits for its person: not at the next five-minute look)
                Automata(workspace_.root()).ask_look();
            }
            set_status(result.worked ? (result.merge ? "Merged on GitHub · pull to have it here" : "Closed on GitHub without merging")
                                     : std::string(result.merge ? "It was not merged · " : "It was not closed · ") + (result.said.empty() ? "gh did not answer" : result.said));
            automata_shown_.clear();
        }
        // (a first press that was not followed lets go by itself)
        if (!automata_pr_armed_.empty() && std::chrono::steady_clock::now() - automata_pr_armed_.begin()->second >= std::chrono::seconds(6)) {
            automata_pr_armed_.clear();
            automata_shown_.clear();
        }
    }
    // The page a pull request was read in is closed: the chat has its room again.
    if (automata_review_wide_ && !browse_place().open) {
        automata_review_wide_ = false;
        set_browse_wide(false);
        refresh_browse();
    }
    // Beside a page that has the chat's room, the pane is wide enough to read and decide in.
    {
        static float pane_least = 0.0f;
        const float least = browse_place().open && !browse_place().behind && browse_wide_ ? 500.0f : 380.0f;
        if (least != pane_least) { pane_least = least; Rwidget_set_min_size(id("automata.pane"), least, -1.0f); Rslot_set_fill(id("automata.pane"), least > 400.0f ? 0.9f : 0.62f); Rwindow_request_redraw(window_); }
    }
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
        // Automata is one page with its pane: chats side by side are not for it.
        if (talk && encore_.on) leave_encore();
        Rwidget_set_enabled(id("encore.toggle"), talk ? R_FALSE : R_TRUE);
        if (talk) Rwidget_set_tooltip(id("encore.toggle"), "Side by side is for chats: Automata is one page with its pane");
        else set_keyed_tooltip(id("encore.toggle"), "Show up to four chats side by side (Ctrl+Alt+E)");
    }
    // In the awakening the room is its alone: the pane comes with the conversation, or when a light is pressed.
    const bool room = talk && chat_empty_automata_ && Rwidget_is_valid(chat_empty_) && !automata_pane_open_;
    const bool beside = talk && !room && !automata_pane_folded_;
    const auto pane = id("automata.pane");
    // Folded, it slides to the edge and fades before it is gone; the rail comes when it has left.
    bool leaving = false;
    if (automata_pane_leaving_ != std::chrono::steady_clock::time_point{}) {
        const float at = std::min(1.0f, std::chrono::duration<float>(std::chrono::steady_clock::now() - automata_pane_leaving_).count() / 0.18f);
        leaving = at < 1.0f && !beside && Rwidget_get_visibility(pane) == R_VISIBLE;
        const float eased = at * at;   // (it gathers speed as it goes)
        Rwidget_set_opacity(pane, leaving ? 1.0f - eased : 1.0f);
        Rslot_set_padding(pane, leaving ? 56.0f * eased : 0.0f, 12, 12, 12);
        if (leaving) Rwidget_invalidate(pane);
        else automata_pane_leaving_ = {};
    }
    // (folded beside a talk: a narrow rail at the window's edge brings it back)
    if (const auto rail = id("automata.rail"); (Rwidget_get_visibility(rail) == R_VISIBLE) != (talk && !room && automata_pane_folded_ && !leaving)) {
        Rwidget_set_visibility(rail, talk && !room && automata_pane_folded_ && !leaving ? R_VISIBLE : R_COLLAPSED);
        if (automata_pane_folded_ && Raccessibility_get_reduce_motion() == 0) Rwidget_play_transition(rail, R_TRANSITION_FADE, 0.0f);
    }
    if (!leaving && (Rwidget_get_visibility(pane) == R_VISIBLE) != beside) {
        Rwidget_set_visibility(pane, beside ? R_VISIBLE : R_COLLAPSED);
        // It comes in from the window's edge.
        if (beside && Raccessibility_get_reduce_motion() == 0) Rwidget_play_transition(pane, R_TRANSITION_FLY_LEFT, 0.0f);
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
    // (once a second; at once when a press asked for the pane to be drawn again: a tab, a fold, one of them opened)
    if (now < next && !automata_shown_.empty()) return;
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
    // (a switch with more choices than cells keeps the rest behind its last cell: what is lit is a cell)
    const size_t cells = std::max<size_t>(1, mind.buttons.size());
    const float part = width / static_cast<float>(cells);
    const int lit_cell = mind.more && mind.chosen >= static_cast<int>(cells) - 1 ? static_cast<int>(cells) - 1 : mind.chosen;
    if (mind.bars) {
        // The effort: four bars, each taller than the last, lit up to the one chosen. Each fills by itself, a little after the one before.
        for (size_t i = 0; i < mind.values.size() && i < mind.hover.size(); ++i) {
            const bool on = static_cast<int>(i) <= mind.chosen;
            const bool over = i < mind.buttons.size() && Rwidget_is_valid(mind.buttons[i]) && Rwidget_is_hovered(mind.buttons[i]);
            const float lit = Raccessibility_get_reduce_motion() != 0 ? (Rspring_set(&mind.hover[i], on ? 1.0f : 0.0f), on ? 1.0f : 0.0f)
                                                                   : Rdraw_spring(painter, &mind.hover[i], on ? 1.0f : 0.0f, R_MOTION_BOUNCY);
            // (as many bars as the harness has efforts: the first is short, the last as tall as the line)
            const float tall = (height - 10) * (cells > 1 ? 0.46f + 0.54f * static_cast<float>(i) / static_cast<float>(cells - 1) : 1.0f);
            const float x = part * static_cast<float>(i) + part / 2 - 4, y = height - 5 - tall;
            Rdraw_rect(painter, x, y, 8, tall, 3, text[0], text[1], text[2], over ? 0.30f : 0.16f);
            const float shown = std::clamp(lit, 0.0f, 1.15f);
            if (shown > 0.01f) Rdraw_rect(painter, x, y + tall * (1.0f - std::min(shown, 1.0f)) - (shown > 1.0f ? (shown - 1.0f) * 8 : 0), 8, tall * std::min(shown, 1.0f) + (shown > 1.0f ? (shown - 1.0f) * 8 : 0), 3, accent[0], accent[1], accent[2], accent[3]);
        }
        return;
    }
    Rdraw_rect(painter, 0, 0, width, height, height / 2, track[0], track[1], track[2], track[3]);
    Rdraw_rect_outline(painter, 0.5f, 0.5f, width - 1, height - 1, height / 2, 1.0f, text[0], text[1], text[2], 0.10f);
    // Where each cell is: the cells are not all as wide (the one that holds a folded name is wider).
    float own_x = 0, own_y = 0;
    Rwidget_get_rect(widget, &own_x, &own_y, nullptr, nullptr);
    const auto cell_at = [&](int cell, float* x, float* w) {
        *x = part * static_cast<float>(cell), *w = part;
        if (cell < 0 || cell >= static_cast<int>(mind.buttons.size()) || !Rwidget_is_valid(mind.buttons[static_cast<size_t>(cell)])) return;
        float bx = 0, bw = 0;
        Rwidget_get_rect(mind.buttons[static_cast<size_t>(cell)], &bx, nullptr, &bw, nullptr);
        if (bw > 1.0f) *x = bx - own_x, *w = bw;
    };
    for (size_t i = 0; i < mind.buttons.size() && i < mind.hover.size(); ++i) {
        const bool over = static_cast<int>(i) != lit_cell && Rwidget_is_valid(mind.buttons[i]) && Rwidget_is_hovered(mind.buttons[i]);
        const float lit = Rdraw_spring(painter, &mind.hover[i], over ? 1.0f : 0.0f, R_MOTION_SNAPPY);
        float cx = 0, cw = 0;
        cell_at(static_cast<int>(i), &cx, &cw);
        if (lit > 0.01f) Rdraw_rect(painter, cx + 3, 3, cw - 6, height - 6, (height - 6) / 2, text[0], text[1], text[2], 0.08f * lit);
    }
    float lit_x = 0, lit_w = 0;
    cell_at(lit_cell, &lit_x, &lit_w);
    const float to_left = lit_x + 3, to_right = lit_x + lit_w - 3;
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
    const int last = static_cast<int>(mind.buttons.size()) - 1;
    const auto cell_of = [&](int which) { return mind.more && which >= last ? last : which; };
    const int cell = cell_of(index), before = cell_of(mind.chosen);
    if (!mind.bars && mind.chosen >= 0 && cell != before) Rspring_kick(cell > before ? &mind.right : &mind.left, cell > before ? 260.0f : -260.0f);
    mind.chosen = index;
    for (size_t i = 0; i < mind.buttons.size(); ++i) {
        const bool chosen = static_cast<int>(i) == cell;
        if (!mind.bars) Rwidget_set_color_role(mind.buttons[i], R_COLOR_TEXT, chosen ? R_COLOR_ACCENT_TEXT : R_COLOR_TEXT, chosen ? 1.0f : 0.66f);
        Rwidget_set_accessible_checked(mind.buttons[i], chosen ? R_TRUE : R_FALSE);
    }
    // The last cell of a long list says the chosen one when it is one of the folded, and "More" when it is not.
    if (mind.more && last >= 0) {
        const bool folded = index >= last && index < static_cast<int>(mind.labels.size());
        // (the cell holds the name itself: what stands after " · " is a remark, and a very long name ends in an ellipsis; the whole is in the tooltip)
        std::string name = folded ? mind.labels[static_cast<size_t>(index)] : std::string("More");
        const std::string whole = name;
        if (const auto remark = name.find(" \xC2\xB7 "); remark != std::string::npos) name.erase(remark);
        if (name.size() > 19) {
            size_t cut = 18;
            while (cut > 0 && (static_cast<unsigned char>(name[cut]) & 0xC0) == 0x80) --cut;
            name = name.substr(0, cut) + "…";
        }
        const auto cell = mind.buttons[static_cast<size_t>(last)];
        Rbutton_set_text(cell, (name + "  ▾").c_str());
        Rwidget_set_tooltip(cell, folded ? (whole + " · press for the other choices").c_str() : "The other choices");
    }
    Rwidget_invalidate(mind.thumb);
}

// Whether a program is found by the PATH: which harnesses are on this computer.
bool program_on_path(const char* program) {
    const char* path = std::getenv("PATH");
    const std::string folders = path ? path : "";
    std::error_code error;
    for (size_t start = 0; start <= folders.size();) {
        const auto end = std::min(folders.find(':', start), folders.size());
        if (end > start && std::filesystem::exists(std::filesystem::path(folders.substr(start, end - start)) / program, error)) return true;
        start = end + 1;
    }
    return false;
}

// One row of choices as a switch, or an effort as bars (DESIGN.md "Who thinks: one component"). `options` are
// {value, word}; no more than four cells stand in a switch, and a longer list keeps the rest behind the last
// cell, which opens them as a menu. `pick` is told what was pressed (-1: an effort let go) and writes it.
Rid App::add_mind_switch(Rid row, const std::string& key, const std::string& title, const std::vector<std::pair<std::string, std::string>>& options,
                         bool bars, std::function<void(int)> pick, const std::string& what) {
    const bool made = automata_minds_.count(key) != 0;
    auto& mind = automata_minds_[key];
    mind.bars = bars;
    mind.values.clear();
    mind.labels.clear();
    mind.buttons.clear();
    mind.pick = std::move(pick);
    for (const auto& [value, word] : options) mind.values.push_back(value), mind.labels.push_back(word);
    // Four short names stand in a row; a longer list, or four with a long name among them, keeps two and folds the rest.
    size_t longest = 0;
    for (const auto& one : options) longest = std::max(longest, one.second.size());
    mind.more = !bars && (options.size() > 4 || (options.size() == 4 && longest > 10));
    const size_t cells = mind.more ? 3 : options.size();
    const auto stack = Rwidget_add_child(row, Rwidget_create(R_WIDGET_OVERLAY));
    Rwidget_set_size(stack, bars ? 16.0f * static_cast<float>(cells) : -1.0f, 30.0f);
    if (!bars) Rslot_set_fill(stack, 1);
    Rslot_set_valign(stack, R_VALIGN_CENTER);
    mind.thumb = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_name(mind.thumb, ("automata.mind.thumb:" + key).c_str());
    Rwidget_set_hit_testable(mind.thumb, R_FALSE);
    Rwidget_set_accessible_hidden(mind.thumb, R_TRUE);
    Rcustom_set_paint_callback(mind.thumb, &App::paint_mind_switch, this);
    const auto parts = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(parts, 0);
    for (size_t i = 0; i < cells; ++i) {
        const bool rest = mind.more && i + 1 == cells;
        const auto one = Rwidget_add_child(parts, controls::button(bars ? "" : rest ? "More  ▾" : options[i].second.c_str(), controls::Button::Flat));
        // (a folded list: "Auto" is short and the last cell may hold a long name, so the room is shared that way)
        Rslot_set_fill(one, !mind.more ? 1.0f : i == 0 ? 0.7f : rest ? 1.7f : 1.0f);
        Rwidget_set_size(one, -1.0f, 30.0f);
        Rwidget_set_metric(one, R_METRIC_FONT_SIZE, 12.5f);
        Rwidget_set_metric(one, R_METRIC_PADDING_X, 0.0f);
        // (the switch paints what is under the pointer and what is chosen: the button itself stays clear)
        for (const auto role : {R_COLOR_CONTROL, R_COLOR_CONTROL_HOVERED, R_COLOR_CONTROL_PRESSED, R_COLOR_CONTROL_BORDER}) Rwidget_set_color(one, role, 0, 0, 0, 0);
        Rwidget_set_name(one, ("automata.mind:" + key + "\n" + (rest ? std::string("more") : std::to_string(i))).c_str());
        Rwidget_set_accessible_name(one, rest ? (title + ": more choices").c_str() : (title + (bars ? ", effort: " : ": ") + options[i].second).c_str());
        Rwidget_set_tooltip(one, rest ? ("The other " + std::to_string(options.size() - cells + 1) + " choices").c_str()
                                 : bars ? (options[i].second + " effort · press it again to let the harness decide").c_str()
                                 : options[i].first.empty() && options[i].second == "Auto" ? "The harness's own model" : (what + options[i].second).c_str());
        Rbutton_set_clicked_callback(one, &App::mind_cell_pressed, this);
        mind.buttons.push_back(one);
    }
    if (!made || mind.hover.size() != cells) {
        mind.hover.assign(cells, RSpring{});
        mind.chosen = -2;
    }
    return stack;
}

// A cell of a switch was pressed: its own choice, or the list of the ones folded behind the last cell.
void App::mind_cell_pressed(Rid button, void* user) {
    auto& app = *static_cast<App*>(user);
    const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.mind:").size());
    const auto cut = tag.find('\n');
    const std::string key = tag.substr(0, cut), which = tag.substr(cut + 1);
    const auto found = app.automata_minds_.find(key);
    if (found == app.automata_minds_.end()) return;
    auto& mind = found->second;
    if (which == "more") {
        if (Rwidget_is_valid(app.mind_menu_)) Rwidget_destroy(app.mind_menu_);
        app.mind_menu_ = Rwidget_create(R_WIDGET_MENU);
        app.mind_menu_key_ = key;
        Rwidget_set_metric(app.mind_menu_, R_METRIC_ROW_HEIGHT, 28.0f);
        for (size_t i = mind.buttons.size() - 1; i < mind.labels.size(); ++i) {
            const auto entry = Rmenu_add_item(app.mind_menu_, mind.labels[i].c_str());
            Rmenu_item_set_checkable(entry, R_TRUE);
            Rmenu_item_set_checked(entry, static_cast<int>(i) == mind.chosen ? R_TRUE : R_FALSE);
            Rwidget_set_user_handle(entry, reinterpret_cast<void*>(i));
            Rmenu_item_set_clicked_callback(entry, [](Rid chosen, void* user) {
                auto& app = *static_cast<App*>(user);
                const int index = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(chosen)));
                // (not from inside the menu's own press: what is chosen may make the rows again)
                app.encore_pending_.push_back([&app, index] {
                    const auto found = app.automata_minds_.find(app.mind_menu_key_);
                    if (found != app.automata_minds_.end() && found->second.pick && index < static_cast<int>(found->second.values.size())) found->second.pick(index);
                });
                Rwindow_request_redraw(app.window_);
            }, &app);
        }
        float x = 0, y = 0, w = 0, h = 0;
        Rwidget_get_rect(button, &x, &y, &w, &h);
        Rmenu_open(app.mind_menu_, app.window_, x, y + h + 4.0f);
        return;
    }
    int index = std::atoi(which.c_str());
    if (index < 0 || index >= static_cast<int>(mind.values.size())) return;
    // (an effort pressed again is let go: the harness decides by itself)
    if (mind.bars && index == mind.chosen) index = -1;
    if (mind.pick) mind.pick(index);
}

// A chat's setup, as the same component: who thinks by its mark, its model as a switch, its effort as bars,
// and the mode. The rows are made again when the harness or what it offers changes; otherwise only what is
// chosen moves. What is pressed goes the way the old lists went (change_harness, change_model, ...).
void App::fill_run_mind() {
    const auto box = id("run.mind");
    if (!Rwidget_is_valid(box)) return;
    using Options = std::vector<std::pair<std::string, std::string>>;
    Options models, efforts;
    {
        const auto values = harness_models(harness_), words = harness_model_labels(harness_);
        for (size_t i = 0; i < values.size() && i < words.size(); ++i) models.emplace_back(values[i], i == 0 ? std::string("Auto") : words[i]);
        const auto levels = harness_efforts(harness_), names = harness_effort_labels(harness_);
        for (size_t i = 1; i < levels.size() && i < names.size(); ++i) efforts.emplace_back(levels[i], names[i]);
    }
    std::string made = harness_key(harness_);
    for (const auto& one : models) made += "|" + one.first;
    if (made != run_mind_made_ || Rwidget_get_child_count(box) == 0) {
        run_mind_made_ = made;
        Rwidget_clear_children(box);
        Rpanel_set_spacing(box, 10);
        // Who thinks: every harness by its mark; one that is not on this computer is faint.
        const auto marks = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(marks, 2);
        int index = 0;
        for (const Harness one : kHarnesses) {
            const bool chosen = one == harness_, here = program_on_path(harness_executable(one));
            const auto stack = Rwidget_add_child(marks, Rwidget_create(R_WIDGET_OVERLAY));
            Rwidget_set_size(stack, 34.0f, 34.0f);
            const auto press = Rwidget_add_child(stack, controls::button("", controls::Button::Flat));
            Rwidget_set_size(press, 34.0f, 34.0f);
            Rwidget_set_metric(press, R_METRIC_CORNER_RADIUS, 17.0f);
            if (chosen) Rbutton_set_style(press, R_BUTTON_DEFAULT);
            Rwidget_set_name(press, ("run.harness:" + std::to_string(index)).c_str());
            Rwidget_set_accessible_name(press, (std::string("Run with ") + harness_label(one)).c_str());
            Rwidget_set_accessible_checked(press, chosen ? R_TRUE : R_FALSE);
            Rwidget_set_tooltip(press, (std::string(harness_label(one)) + (chosen ? " runs your tasks" : here ? " · run the next task with it" : " · not found on this computer")).c_str());
            Rbutton_set_clicked_callback(press, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const int index = std::atoi(std::string(Rwidget_get_name(button)).substr(std::string("run.harness:").size()).c_str());
                // (the rows are made again for the new harness: not from inside this button's own press)
                app.encore_pending_.push_back([&app, index] {
                    app.change_harness(index);
                    app.refresh_run_setup_summary();
                    Rwidget_focus(app.id(("run.harness:" + std::to_string(static_cast<int>(app.harness_))).c_str()));
                });
                Rwindow_request_redraw(app.window_);
            }, this);
            if (const auto mark = harness_mark(one); Rtexture_is_valid(mark)) {
                const auto image = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_IMAGE));
                Rimage_set_texture(image, mark);
                Rimage_set_tint_text(image, harness_mark_tinted(one) ? R_TRUE : R_FALSE);
                Rwidget_set_size(image, 17.0f, 17.0f);
                Rwidget_set_opacity(image, chosen ? 1.0f : here ? 0.55f : 0.22f);
                Rwidget_set_hit_testable(image, R_FALSE);
                Rwidget_set_accessible_hidden(image, R_TRUE);
                Rslot_set_halign(image, R_HALIGN_CENTER);
                Rslot_set_valign(image, R_VALIGN_CENTER);
            }
            ++index;
        }
        const auto named = label(marks, harness_label(harness_), 13, nullptr, false);
        Rslot_set_padding(named, 8, 0, 0, 0);
        Rslot_set_valign(named, R_VALIGN_CENTER);
        const auto line = [&](const char* title) {
            const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 10);
            const auto name = label(row, title, 13, nullptr, false);
            Rwidget_set_size(name, 48.0f, -1.0f);
            Rslot_set_valign(name, R_VALIGN_CENTER);
            return row;
        };
        // What it thinks with, and how hard.
        const auto row = line("Model");
        if (models.size() > 1) {
            add_mind_switch(row, "run|model", "Model", models, false, [this](int index) {
                encore_pending_.push_back([this, index] { change_model(index); refresh_model_controls(); });
            }, "The next run thinks with ");
        } else {
            automata_minds_.erase("run|model");
            const auto words = label(row, std::string(harness_label(harness_)) + (efforts.empty() ? " chooses its model and its effort" : " chooses its model"), 12, "muted", false);
            Rslot_set_fill(words, 1);
            Rslot_set_valign(words, R_VALIGN_CENTER);
        }
        if (!efforts.empty()) {
            add_mind_switch(row, "run|effort", "Effort", efforts, true, [this](int index) {
                // (the old list's first line was the default: an effort let go is that line)
                encore_pending_.push_back([this, index] { change_effort(index + 1); refresh_model_controls(); });
            }, "");
        } else automata_minds_.erase("run|effort");
        add_mind_switch(line("Mode"), "run|mode", "Mode", {{"build", "Build"}, {"ask", "Ask"}, {"review", "Review"}}, false, [this](int index) {
            encore_pending_.push_back([this, index] { change_run_mode(index); refresh_run_setup_summary(); });
        }, "");
        for (const char* key : {"run|model", "run|effort", "run|mode"}) {
            const auto found = automata_minds_.find(key);
            if (found == automata_minds_.end()) continue;
            for (size_t i = 0; i < found->second.buttons.size(); ++i) {
                if (std::string(key) == "run|mode") Rwidget_set_tooltip(found->second.buttons[i], i == 0 ? "Build changes code" : i == 1 ? "Ask reads and answers; it changes nothing" : "Review reads and reports findings; it changes nothing");
            }
        }
    }
    // What is chosen now.
    const std::string model = current_model(), effort = current_effort();
    int at = 0;
    for (size_t i = 0; i < models.size(); ++i) if (models[i].first == model) at = static_cast<int>(i);
    choose_mind("run|model", at);
    at = -1;
    for (size_t i = 0; i < efforts.size(); ++i) if (!effort.empty() && efforts[i].first == effort) at = static_cast<int>(i);
    choose_mind("run|effort", at);
    choose_mind("run|mode", std::clamp(static_cast<int>(run_mode_), 0, 2));
}

// The section is made once; after that only what is chosen moves. Two lines and no more: for work and for
// a glance, the harness's mark, the model as a switch, and the effort as four bars that fill.
namespace {
// The mind a scope has now: the workspace's default ("" ), or one automaton's own (its slug), which is the default until its person chooses.
MindValues mind_read(const Automata& automata, const std::string& scope, bool* own = nullptr) {
    const auto& settings = automata.settings();
    if (own) *own = false;
    if (!scope.empty()) {
        for (const auto& who : automata.automatons()) {
            if (who.slug != scope || who.harness.empty()) continue;
            if (own) *own = true;
            return {who.harness, who.model, who.effort, who.beat_model, who.beat_effort};
        }
    }
    return {settings.harness, settings.model, settings.effort, settings.beat_model, settings.beat_effort};
}
void mind_write(Automata& automata, const std::string& scope, const MindValues& mind) {
    if (!scope.empty()) {
        automata.set_mind(scope, mind.harness, mind.model, mind.effort, mind.beat_model, mind.beat_effort);
        return;
    }
    auto settings = automata.settings();
    settings.harness = mind.harness, settings.model = mind.model, settings.effort = mind.effort, settings.beat_model = mind.beat_model, settings.beat_effort = mind.beat_effort;
    automata.set_settings(settings, static_cast<std::int64_t>(std::time(nullptr)));
}
std::string& mind_field(MindValues& mind, const std::string& kind) {
    return kind == "model" ? mind.model : kind == "effort" ? mind.effort : kind == "beat_model" ? mind.beat_model : mind.beat_effort;
}
}  // namespace

// A mind: the harness that thinks, by its mark, and the model and the effort for work and for a glance.
// `scope` is whose it is: one automaton's slug, or empty for the workspace's default.
void App::fill_minds(Rid box, const std::string& scope, const MindValues& now, bool own) {
    const Harness harness = harness_from_key(now.harness, Harness::ClaudeCode);
    const bool claude = harness == Harness::ClaudeCode;
    static const char* const kKinds[] = {"model", "effort", "beat_model", "beat_effort"};
    const auto key_of = [&](const char* kind) { return scope + "|" + kind; };
    // (another harness has other models, and one's own mind another head: the lines are made again)
    const std::string made_for = now.harness + (own ? "+" : "");
    if (auto& was = automata_minds_harness_[scope]; was != made_for) {
        was = made_for;
        Rwidget_clear_children(box);
    }
    if (Rwidget_get_child_count(box) == 0) {
        {
            const auto head = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(head, 8);
            Rslot_set_fill(label(head, scope.empty() ? "THE DEFAULT MIND" : "ITS MIND", scope.empty() ? 12 : 11, "section", false), 1);
            if (!scope.empty() && own) {
                const auto back = Rwidget_add_child(head, controls::button("Use the default", controls::Button::Inline));
                Rwidget_set_metric(back, R_METRIC_FONT_SIZE, 12.0f);
                Rwidget_set_name(back, ("automata.mind.default:" + scope).c_str());
                Rwidget_set_tooltip(back, "Let go of its own mind: it thinks as the default says, in How they run");
                Rbutton_set_clicked_callback(back, [](Rid button, void* user) {
                    auto& app = *static_cast<App*>(user);
                    const std::string scope = std::string(Rwidget_get_name(button)).substr(std::string("automata.mind.default:").size());
                    try {
                        Automata automata(app.workspace_.root());
                        automata.load();
                        automata.set_mind(scope, "", "", "", "", "");
                        app.set_status("It thinks as the default says from its next turn");
                    } catch (const std::exception& failed) {
                        app.set_status(std::string("Could not write its file: ") + failed.what());
                    }
                    app.encore_pending_.push_back([&app] { app.automata_shown_.clear(); });
                    Rwindow_request_redraw(app.window_);
                }, this);
            } else if (!scope.empty()) {
                Rslot_set_valign(label(head, "the default, until you choose", 12, "muted", false), R_VALIGN_CENTER);
            }
        }
        if (scope.empty()) label(box, "For one that has no mind of its own yet, and for the second reader and the Captain. Each one's own mind is on its card, under Its own.", 12, "muted");
        {
            // Whose mind it is: the harnesses on this machine, each by its mark.
            const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 4);
            for (const Harness one : kHarnesses) {
                // (Antigravity keeps one process open for every turn, which no fence is put around: not offered here)
                if (one == Harness::Antigravity) continue;
                const bool chosen = one == harness;
                if (!chosen && !program_on_path(harness_executable(one))) continue;
                const auto stack = Rwidget_add_child(row, Rwidget_create(R_WIDGET_OVERLAY));
                Rwidget_set_size(stack, 36.0f, 36.0f);
                const auto press = Rwidget_add_child(stack, controls::button("", controls::Button::Flat));
                Rwidget_set_size(press, 36.0f, 36.0f);
                Rwidget_set_metric(press, R_METRIC_CORNER_RADIUS, 18.0f);
                if (chosen) Rbutton_set_style(press, R_BUTTON_DEFAULT);
                Rwidget_set_name(press, ("automata.harness:" + scope + "\n" + harness_key(one)).c_str());
                Rwidget_set_accessible_name(press, (std::string("Think with ") + harness_label(one)).c_str());
                Rwidget_set_accessible_checked(press, chosen ? R_TRUE : R_FALSE);
                Rwidget_set_tooltip(press, chosen ? (std::string("Thinks with ") + harness_label(one)).c_str() : (std::string("Think with ") + harness_label(one) + " from the next turn").c_str());
                Rbutton_set_clicked_callback(press, [](Rid button, void* user) {
                    auto& app = *static_cast<App*>(user);
                    const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.harness:").size());
                    const auto cut = tag.find('\n');
                    const std::string scope = tag.substr(0, cut), key = tag.substr(cut + 1);
                    try {
                        Automata automata(app.workspace_.root());
                        automata.load();
                        bool own = false;
                        auto mind = mind_read(automata, scope, &own);
                        if (mind.harness == key && (own || scope.empty())) return;
                        const Harness to = harness_from_key(key, Harness::ClaudeCode);
                        if (mind.harness != key) {
                            // (a model is one harness's own: the new one starts on its default, a glance on Claude Code with Sonnet)
                            mind.harness = key;
                            mind.model.clear();
                            mind.beat_model = to == Harness::ClaudeCode ? "sonnet" : "";
                            const auto efforts = harness_efforts(to);
                            for (auto* effort : {&mind.effort, &mind.beat_effort}) if (std::find(efforts.begin(), efforts.end(), *effort) == efforts.end()) effort->clear();
                        }
                        mind_write(automata, scope, mind);
                        app.set_status(std::string(scope.empty() ? "The default mind is " : "It thinks with ") + harness_label(to) + " from the next turn");
                    } catch (const std::exception& failed) {
                        app.set_status(std::string("Could not write it: ") + failed.what());
                    }
                    // (the lines are made again: not from inside this button's own press)
                    app.encore_pending_.push_back([&app] { app.automata_shown_.clear(); });
                    Rwindow_request_redraw(app.window_);
                }, this);
                if (const auto mark = harness_mark(one); Rtexture_is_valid(mark)) {
                    const auto image = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_IMAGE));
                    Rimage_set_texture(image, mark);
                    Rimage_set_tint_text(image, harness_mark_tinted(one) ? R_TRUE : R_FALSE);
                    Rwidget_set_size(image, 18.0f, 18.0f);
                    Rwidget_set_opacity(image, chosen ? 1.0f : 0.5f);
                    Rwidget_set_hit_testable(image, R_FALSE);
                    Rwidget_set_accessible_hidden(image, R_TRUE);
                    Rslot_set_halign(image, R_HALIGN_CENTER);
                    Rslot_set_valign(image, R_VALIGN_CENTER);
                }
            }
            const auto named = label(row, harness_label(harness), 13, nullptr, false);
            Rslot_set_padding(named, 8, 0, 0, 0);
            Rslot_set_valign(named, R_VALIGN_CENTER);
        }
        {
            // The same rows whatever the harness: what it can choose is a switch, how hard it thinks is bars, and
            // a harness that keeps both to its own program says so in words.
            using Options = std::vector<std::pair<std::string, std::string>>;
            Options models, glances, efforts;
            if (claude) {
                models = {{"", "Auto"}, {"sonnet", "Sonnet"}, {"opus", "Opus"}, {"fable", "Fable"}};
                glances = {{"haiku", "Haiku"}, {"sonnet", "Sonnet"}, {"opus", "Opus"}, {"fable", "Fable"}};
                efforts = {{"low", "Low"}, {"medium", "Medium"}, {"high", "High"}, {"xhigh", "Highest"}};
            } else {
                const auto values = harness_models(harness), words = harness_model_labels(harness);
                for (size_t i = 0; i < values.size() && i < words.size(); ++i) {
                    models.emplace_back(values[i], i == 0 ? std::string("Auto") : words[i]);
                    glances.emplace_back(values[i], i == 0 ? std::string("As work") : words[i]);
                }
                const auto levels = harness_efforts(harness), names = harness_effort_labels(harness);
                for (size_t i = 1; i < levels.size() && i < names.size(); ++i) efforts.emplace_back(levels[i], names[i]);
            }
            if (models.size() <= 1 && efforts.empty()) {
                label(box, std::string(harness_label(harness)) + " keeps its model and its effort to its own program: what you chose there is what it thinks with.", 12, "muted");
            } else {
                const auto line = [&](const char* title, const char* what, int first, const Options& choices) {
                    const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
                    Rpanel_set_spacing(row, 10);
                    const auto name = label(row, title, 13, nullptr, false);
                    Rwidget_set_size(name, 62.0f, -1.0f);
                    Rwidget_set_tooltip(name, what);
                    Rslot_set_valign(name, R_VALIGN_CENTER);
                    for (int k = first; k < first + 2; ++k) {
                        const bool effort = k != first;
                        const auto& options = effort ? efforts : choices;
                        const std::string key = key_of(kKinds[k]), kind = kKinds[k];
                        if (options.size() <= (effort ? 0u : 1u)) {
                            automata_minds_.erase(key);
                            if (!effort) Rslot_set_fill(label(row, std::string(harness_label(harness)) + " chooses its model", 12, "muted", false), 1);
                            continue;
                        }
                        add_mind_switch(row, key, title, options, effort, [this, key, scope, kind](int index) {
                            const auto found = automata_minds_.find(key);
                            if (found == automata_minds_.end() || index >= static_cast<int>(found->second.values.size())) return;
                            const std::string value = index < 0 ? std::string() : found->second.values[static_cast<size_t>(index)];
                            const std::string word = index < 0 ? std::string() : found->second.labels[static_cast<size_t>(index)];
                            const bool beat = kind.rfind("beat", 0) == 0, effort = kind.find("effort") != std::string::npos;
                            try {
                                Automata automata(workspace_.root());
                                automata.load();
                                bool own = false;
                                auto mind = mind_read(automata, scope, &own);
                                mind_field(mind, kind) = value;
                                mind_write(automata, scope, mind);
                                choose_mind(key, index);
                                set_status(std::string(beat ? "Glances think " : "Steps think ") + (effort ? (index < 0 ? std::string("as hard as the harness decides") : "with " + word + " effort")
                                           : value.empty() ? std::string(beat && word != "Auto" ? "with the model for work" : "with the harness's own model") : "with " + word));
                                // (its first choice makes the mind its own: the head says so when the card is drawn again)
                                if (!scope.empty() && !own) encore_pending_.push_back([this] { automata_shown_.clear(); });
                            } catch (const std::exception& failed) {
                                set_status(std::string("Could not write it: ") + failed.what());
                            }
                        }, effort ? std::string() : std::string(what) + " thinks with ");
                    }
                };
                line("Work", "A step: the change itself", 0, models);
                line("Glance", "A heartbeat and a talk", 2, glances);
            }
        }
    }
    const std::string values[] = {now.model, now.effort, now.beat_model, now.beat_effort};
    for (int k = 0; k < 4; ++k) {
        const auto found = automata_minds_.find(key_of(kKinds[k]));
        if (found == automata_minds_.end()) continue;
        auto& mind = found->second;
        int index = mind.bars ? -1 : 0;
        for (size_t i = 0; i < mind.values.size(); ++i) if (mind.values[i] == values[k] && !(mind.bars && values[k].empty())) index = static_cast<int>(i);
        choose_mind(found->first, index);
    }
}

// The pane is one of three places at a time: everyone (a line each, and what needs the person), one of them, or how they run.
void App::show_automata_place() {
    const auto setup = id("automata.setup");
    const bool was = Rwidget_get_visibility(setup) == R_VISIBLE;
    const auto show = [](Rid widget, bool visible) { Rwidget_set_visibility(widget, visible ? R_VISIBLE : R_COLLAPSED); };
    for (const char* name : {"automata.goals", "automata.rows", "automata.hero"}) show(id(name), !automata_setup_ && !(std::string(name) != "automata.goals" && !automata_one_.empty()));
    show(setup, automata_setup_);
    // (in one's own place the pane is its alone: who lives here, Sleep all and New belong to everyone)
    show(id("automata.head"), automata_setup_ || automata_one_.empty());
    if (const auto stack = id("automata.gear.box"); Rwidget_is_valid(stack) && Rwidget_get_child_count(stack) == 1) {
        const auto gear = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_hit_testable(gear, R_FALSE);
        Rwidget_set_accessible_hidden(gear, R_TRUE);
        Rcustom_set_paint_callback(gear, &App::paint_automata_gear, this);
    }
    Rwidget_set_accessible_checked(id("automata.gear"), automata_setup_ ? R_TRUE : R_FALSE);
    if (was != automata_setup_ && Raccessibility_get_reduce_motion() == 0) Rwidget_play_transition(automata_setup_ ? setup : id("automata.goals"), R_TRANSITION_FLY_UP, 0.0f);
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

// What one is doing, as a capsule in the state's own colour with its sign: seen before it is read.
void App::automaton_status_pill(Rid parent, const std::string& doing, const std::string& word) {
    // A capsule in the state's own colour, with its sign: seen before it is read.
    using Look = StatusLook;
    const Look* look = &status_look(doing);
    const auto pill = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_OVERLAY));
    Rslot_set_halign(pill, R_HALIGN_LEFT);
    const auto back = Rwidget_add_child(pill, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_hit_testable(back, R_FALSE);
    Rwidget_set_accessible_hidden(back, R_TRUE);
    Rcustom_set_paint_callback(back, [](Rid, RPainter* painter, float width, float height, void* user) {
        const auto* look = static_cast<const Look*>(user);
        Rdraw_rect(painter, 0, 0, width, height, height / 2, look->r, look->g, look->b, 0.16f);
    }, const_cast<Look*>(look));
    const auto in = Rwidget_add_child(pill, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(in, 5);
    Rslot_set_padding(in, 7, 3, 9, 3);
    if (const auto sign = icon_texture(look->sign); sign != R_INVALID_ID) {
        const auto image = Rwidget_add_child(in, Rwidget_create(R_WIDGET_IMAGE));
        Rimage_set_texture(image, sign);
        Rimage_set_tint_color(image, look->r, look->g, look->b, 1.0f);
        Rwidget_set_size(image, 11.0f, 11.0f);
        Rslot_set_valign(image, R_VALIGN_CENTER);
    }
    const auto chip = label(in, word, 10, "section", false);
    Rwidget_set_color(chip, R_COLOR_TEXT, look->r, look->g, look->b, 1.0f);
    Rslot_set_valign(chip, R_VALIGN_CENTER);
}

// A pull request of theirs, merged or closed from its card. The first press arms it and the second does it:
// `gh` runs beside the app, as the person, and what it said comes back in pump_automata.
bool App::close_with_reason(const std::string& subject, const std::string& name, std::string& why) {
    static std::string typed;
    typed.clear();
    const auto box = Rwidget_create(R_WIDGET_VBOX);
    Rpanel_set_spacing(box, 12);
    Rwidget_set_size(box, 460.0f, -1.0f);
    Rlabel_set_text_size(Rwidget_add_child(box, Rlabel_create("Close it without merging?")), 18);
    if (!subject.empty()) {
        const auto card = Rwidget_add_child(box, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_color_role(card, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
        Rborder_set_outline_role(card, 1, R_COLOR_CONTROL_BORDER, 0.6f);
        Rborder_set_corner_radius(card, 10, 10, 10, 10);
        Rborder_set_padding(card, 12, 10, 12, 10);
        Rslot_set_halign(card, R_HALIGN_FILL);
        std::string cut = subject;
        if (cut.size() > 132) {
            auto end = cut.find_last_of(" ;,", 132);
            if (end == std::string::npos || end < 80) end = 132;
            while (end > 0 && (static_cast<unsigned char>(cut[end]) & 0xC0) == 0x80) --end;
            cut = cut.substr(0, end) + "…";
        }
        Rlabel_set_wrap(Rwidget_add_child(card, Rlabel_create(cut.c_str())), R_TRUE);
    }
    const auto body = Rwidget_add_child(box, Rlabel_create(("Say why, in a line. " + (name.empty() ? std::string("Its author") : name) +
        " reads it at its next heartbeat and it is kept in what was decided here, so the same is not made again. It stays on this machine: nothing is written on GitHub. You may leave it empty.").c_str()));
    Rlabel_set_wrap(body, R_TRUE);
    Rwidget_set_opacity(body, 0.82f);
    const auto input = Rwidget_add_child(box, Rwidget_create(R_WIDGET_TEXT_INPUT));
    Rwidget_set_size(input, -1.0f, 36.0f);
    Rslot_set_halign(input, R_HALIGN_FILL);
    Rtext_input_set_placeholder(input, "Why? (not needed, too large, I am doing this myself…)");
    Rwidget_set_accessible_name(input, "Why you close it");
    Rtext_input_set_changed_callback(input, [](Rid, const char* text, void*) { typed = text ? text : ""; }, nullptr);
    Rtext_input_set_committed_callback(input, [](Rid input, const char* text, void*) {
        typed = text ? text : "";
        Rdialog_close(input, 1);
    }, nullptr);
    const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(row, 8);
    Rslot_set_halign(row, R_HALIGN_RIGHT);
    Rslot_set_padding(row, 0, 4, 0, 0);
    const auto cancel = Rwidget_add_child(row, controls::button("Cancel", controls::Button::Flat));
    const auto proceed = Rwidget_add_child(row, controls::button("Close it", controls::Button::Destroy));
    Rwidget_set_min_size(cancel, 84.0f, -1.0f);
    Rwidget_set_min_size(proceed, 84.0f, -1.0f);
    Rbutton_set_clicked_callback(cancel, [](Rid button, void*) { Rdialog_close(button, 0); }, nullptr);
    Rbutton_set_clicked_callback(proceed, [](Rid button, void*) { Rdialog_close(button, 1); }, nullptr);
    Rwidget_focus(input);
    // It stands on the veil, as every card over the page does (DESIGN.md).
    confirming_ = true;
    controls::scrim_without_tint(true);
    Rwidget_set_visibility(id("card.scrim"), R_VISIBLE);
    const bool said_yes = Rdialog_run(window_, box) == 1;
    confirming_ = false;
    controls::scrim_without_tint(false);
    tick_card_veil();
    why = typed;
    while (!why.empty() && std::isspace(static_cast<unsigned char>(why.back()))) why.pop_back();
    return said_yes;
}

// What they did while the person was not looking becomes an alert, of three kinds and no more: one needs them,
// one finished something (a pull request opened), one is stuck. Read from the log, whichever process wrote it.
void App::alert_automata() {
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    const auto folder = workspace_.root() / ".stellar" / "automata";
    std::error_code error;
    if (!std::filesystem::exists(folder / "log.jsonl", error)) return;
    std::int64_t mark = 0;
    try { mark = std::stoll(read_file(folder / "alerted")); } catch (const std::exception&) {}
    if (mark == 0) {   // (the first time: nothing that happened before is told)
        try { write_file(folder / "alerted", std::to_string(now) + "\n"); } catch (const std::exception&) {}
        return;
    }
    std::int64_t newest = mark;
    try {
        Automata automata(workspace_.root());
        for (const auto& line : automata.log(60)) {
            if (line.at <= mark) continue;
            newest = std::max(newest, line.at);
            if (line.kind == "tell") notify_event("Stellar · " + line.who + " needs you", line.text, false, "automata", "automata", line.slug);
            else if (line.kind == "stuck") notify_event("Stellar · " + line.who + " is stuck", line.text, true, "automata", "automata", line.slug);
            else if (line.kind == "ready" && line.text.find("opened a pull request") != std::string::npos)
                notify_event("Stellar · " + line.who + " finished a change", line.text, false, "automata", "automata", line.slug);
        }
    } catch (const std::exception&) {
        return;
    }
    if (newest != mark) {
        try { write_file(folder / "alerted", std::to_string(newest) + "\n"); } catch (const std::exception&) {}
    }
}

void App::decide_pull_request(const std::string& tag) {
    const auto cut = tag.find('\n');
    const bool merge = tag.substr(0, cut) == "merge";
    const std::string address = tag.substr(cut + 1);
    if (address.empty() || automata_pr_busy_.count(address)) return;
    const auto now = std::chrono::steady_clock::now();
    const auto armed = automata_pr_armed_.find(tag);
    if (!merge) {
        // A close teaches: the person is asked why, once, in place of a second press. Its author and everyone here learn from it.
        std::string worktree, title, name;
        try {
            Automata automata(workspace_.root());
            automata.load();
            for (const auto& item : automata.items()) {
                if (item.pull_request != address) continue;
                worktree = item.worktree;
                title = item.title.empty() ? item.step : item.title;
                name = item.name;
            }
        } catch (const std::exception&) {}
        std::string why;
        if (!close_with_reason(title, name, why)) return;
        if (!worktree.empty() && !why.empty()) {
            try { Automata(workspace_.root()).ask_why(worktree, why); } catch (const std::exception&) {}
        }
    } else
    if (armed == automata_pr_armed_.end() || now - armed->second >= std::chrono::seconds(6)) {
        automata_pr_armed_.clear();
        automata_pr_armed_[tag] = now;
        set_status(merge ? "Press again to squash and merge it on GitHub, in your name" : "Press again to close it on GitHub without merging");
        automata_shown_.clear();
        return;
    }
    automata_pr_armed_.clear();
    automata_pr_busy_.insert(address);
    set_status(merge ? "Merging it on GitHub…" : "Closing it on GitHub…");
    automata_shown_.clear();
    const auto root = workspace_.root();
    std::thread([this, root, address, merge] {
        std::string said;
        int status = -1;
        const auto quoted = [](const std::string& text) {
            std::string out = "'";
            for (const char c : text) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
            return out + "'";
        };
        const std::string command = "cd " + quoted(root.string()) + " && timeout 90 gh pr " + (merge ? "merge --squash " : "close ") + quoted(address) + " 2>&1";
        if (FILE* pipe = popen(command.c_str(), "r")) {
            char line[512];
            while (fgets(line, sizeof line, pipe)) said += line;
            status = pclose(pipe);
        }
        std::lock_guard<std::mutex> lock(automata_pr_mutex_);
        automata_pr_results_.push_back({address, merge, status == 0, said});
    }).detach();
}

// A change or a word of theirs folds to its head the same way: the arrow turns at once and the body closes or opens.
void App::fold_automata_item(const std::string& key) {
    const auto arrow = id(("automata.arrow:" + key).c_str());
    const auto frame = id(("automata.body:" + key).c_str());
    if (!Rwidget_is_valid(frame)) return;
    const bool shown = Rwidget_get_visibility(frame) == R_VISIBLE;
    const auto moving = automata_folds_.find(key);
    const bool fold = moving != automata_folds_.end() ? !moving->second.fold : shown;
    automata_item_open_[key] = !fold;
    if (Rwidget_is_valid(arrow)) if (const auto sign = icon_texture(fold ? "chevron-right" : "chevron"); sign != R_INVALID_ID) Rimage_set_texture(arrow, sign);
    if (const auto press = id(("automata.item:" + key).c_str()); Rwidget_is_valid(press)) Rwidget_set_tooltip(press, fold ? "Show what it says of it, and what you can do" : "Fold to its title and its proof");
    float width = 0, height = 0;
    Rwidget_get_rect(frame, nullptr, nullptr, &width, &height);
    auto& move = automata_folds_[key];
    move.fold = fold;
    move.from = shown ? height : 0.0f;
    move.began = std::chrono::steady_clock::now();
    if (!shown) {
        Rwidget_set_max_size(frame, -1.0f, 0.0f);
        Rwidget_set_opacity(frame, 0.0f);
        Rwidget_set_visibility(frame, R_VISIBLE);
    }
}

// How they run: a gear that turns a sixth of the way round when its place opens, and a little under the pointer.
void App::paint_automata_gear(Rid widget, RPainter* painter, float width, float height, void* user) {
    auto& app = *static_cast<App*>(user);
    const auto press = Rwidget_get_child(Rwidget_get_parent(widget), 0);   // (the button it is drawn over)
    const bool over = Rwidget_is_valid(press) && Rwidget_is_hovered(press);
    const float to = (app.automata_setup_ ? 1.0f : 0.0f) + (over ? 0.25f : 0.0f);
    float turn = to;
    if (Raccessibility_get_reduce_motion() != 0) Rspring_set(&app.automata_gear_turn_, to);
    else turn = Rdraw_spring(painter, &app.automata_gear_turn_, to, R_MOTION_BOUNCY);
    float c[4];
    Rtheme_get_color(app.automata_setup_ ? R_COLOR_ACCENT : R_COLOR_TEXT, &c[0], &c[1], &c[2], &c[3]);
    const float alpha = app.automata_setup_ || over ? 1.0f : 0.72f;
    const float x = width / 2, y = height / 2, angle = turn * 1.0471976f;
    for (int i = 0; i < 8; ++i) {
        const float a = angle + static_cast<float>(i) * 0.7853982f;
        Rdraw_line(painter, x + std::cos(a) * 6.2f, y + std::sin(a) * 6.2f, x + std::cos(a) * 8.0f, y + std::sin(a) * 8.0f, 3.0f, c[0], c[1], c[2], alpha);
    }
    Rdraw_rect_outline(painter, x - 6.4f, y - 6.4f, 12.8f, 12.8f, 6.4f, 2.0f, c[0], c[1], c[2], alpha);
    Rdraw_rect_outline(painter, x - 2.6f, y - 2.6f, 5.2f, 5.2f, 2.6f, 1.6f, c[0], c[1], c[2], alpha);
}

// The folds in motion, a step each frame.
void App::pump_automata_folds() {
    // One's own card reaches the foot of the pane, whatever stands over it.
    if (const auto card = id("automata.one.card"); Rwidget_is_valid(card) && Rwidget_get_visibility(id("automata.pane")) == R_VISIBLE) {
        const auto scroll = id("automata.scroll");
        float sx = 0, sy = 0, sw = 0, sh = 0, cx = 0, cy = 0, cw = 0, ch = 0, ox = 0, oy = 0;
        Rwidget_get_rect(scroll, &sx, &sy, &sw, &sh);
        Rwidget_get_rect(card, &cx, &cy, &cw, &ch);
        Rscroll_box_get_offset(scroll, &ox, &oy);
        const float fit = std::max(0.0f, sy + sh - (cy + oy) - 2.0f);
        if (sh > 1.0f && cw > 1.0f && std::abs(fit - automata_one_fit_) > 1.0f) {
            automata_one_fit_ = fit;
            Rwidget_set_min_size(card, 0.0f, fit);
            Rwidget_invalidate(card);
        }
    }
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
    auto state = automata.to_json(now);
    // The turn under way changes every second: it is drawn in its own strip, and the pane is not made again for it.
    struct Now {
        App& app;
        nlohmann::json working;
        std::int64_t at;
        ~Now() {
            const std::string slug = working.is_object() ? working.value("who", "") : "";
            app.show_automaton_now(app.id("automata.now"), working, slug, at);
            if (working.is_object() && working.contains("live") && working["live"].is_object() && working.value("kind", "") != "check" && working.value("kind", "") != "read") {
                if (const auto line = working["live"].value("line", ""); !line.empty()) Rlabel_set_text(app.id("automata.summary"), line.c_str());
            }
        }
    } live_now{*this, state["working"], now};
    if (state["working"].is_object()) state["working"].erase("live");
    const auto& settings = automata.settings();
    const std::string runner = SchedulerLock(workspace_.root(), "", "automata.lock").holder();
    const bool service = share_service_installed();

    // (STELLAR_AUTOMATA_TAB=everyone: the home's own view, for a screenshot taken where no press reaches the pane)
    if (const char* forced = std::getenv("STELLAR_AUTOMATA_TAB"); forced && std::string(forced) == "everyone" && !automata_one_.empty()) automata_one_.clear();
    const std::string key = state.dump() + "|" + runner + (service ? "|s" : "|") + std::to_string(now / 60) + "|" + automata_one_ + "|" + std::to_string(automata_recap_since_);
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
        : working ? (kind == "check" ? "Stellar is checking " + name + "'s change" : kind == "read" || kind == "judge" ? name + "'s change is being read" : kind == "learn" ? name + " goes over what it learned" : name + (kind == "beat" ? " is thinking" : " is working"))
        : !stopped.empty() ? "Resting"
        : "All is quiet";
    const std::string summary = working && kind == "birth" ? "The forge is giving a name and a purpose to who you asked for."
        : all.empty() ? "Say who you need in the talk. They are born here, and this workspace is their home."
        : !settings.on ? (many ? "Their hearts do not beat until you wake them." : "Its heart does not beat until you wake it.")
        : runner.empty() ? "Start the background service, below, so " + std::string(many ? "their hearts beat" : "its heart beats") + " with Stellar closed."
        : working ? (kind == "beat" ? "Its heart is beating: it looks at its home and decides what to do."
                     : kind == "check" ? "It said done. Stellar runs `" + state.value("check", "") + "` on it: " + state["working"].value("step", "")
                     : kind == "read" ? "A second reader, who sees the change and not its author's words: " + state["working"].value("step", "")
                     : kind == "judge" ? "The Captain, in shadow, says whether you would merge it: " + state["working"].value("step", "")
                     : kind == "learn" ? "Nothing needs it: it keeps what its work has taught it in fewer lines."
                     : state["working"].value("step", ""))
        : !stopped.empty() ? stopped
        : "Each one wakes at its own heartbeat, or when its home changes." + (soonest.empty() ? std::string() : " Next: " + soonest + ", " + until(soonest_at) + ".");
    Rlabel_set_text(id("automata.state"), title.c_str());
    Rlabel_set_text(id("automata.summary"), summary.c_str());
    Rwidget_set_color_role(id("automata.state"), R_COLOR_TEXT, working || (settings.on && !all.empty()) ? R_COLOR_TEXT : R_COLOR_TEXT_PLACEHOLDER, 1.0f);
    // The switch for all of them is in the head; each one's own actions are in its card.
    const bool can_look = settings.on && !working && !runner.empty();
    wear_icon("automata.toggle", settings.on ? "sleep" : "wake", !settings.on);
    Rwidget_set_accessible_name(id("automata.toggle"), settings.on ? "Sleep all" : "Wake all");
    Rwidget_set_tooltip(id("automata.toggle"), settings.on ? "Sleep all: no heart beats until you wake them; each keeps its goals and its journal" : "Wake all: awake, each one's heart beats at its own time: it looks at its home and decides for itself what to do");
    Rbutton_set_style(id("automata.toggle"), settings.on ? R_BUTTON_FLAT : R_BUTTON_PRIMARY);
    Rwidget_set_visibility(id("automata.toggle"), settings.on || !all.empty() ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("automata.stop"), working ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("automata.hero"), all.empty() && !working ? R_COLLAPSED : R_VISIBLE);
    // The light: it breathes while they are awake.
    const auto light = id("automata.light");
    if (!automata_light_ready_) {
        automata_light_ready_ = true;
        // The heart of Automata's empty page, small: it beats while they are awake and is slow and dim asleep.
        Rcustom_set_paint_callback(light, [](Rid widget, RPainter* painter, float width, float height, void* user) {
            auto& app = *static_cast<App*>(user);
            paint_heart_mark(widget, painter, width, height, app.scene_view(widget), Rwidget_get_user_handle(widget) != nullptr);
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
    fill_minds(id("automata.minds"), "", {settings.harness, settings.model, settings.effort, settings.beat_model, settings.beat_effort}, false);
    automata_loading_ = true;
    {
        // What all of them may spend in a day: the same cell as each one's stamina, set the same way.
        auto& look = stamina_[kHome];
        if (!home_limit_pending_) look.cells = nearest(kLimits, settings.day_limit_usd) + 1;
        look.spent = 0.0f;
        look.setter = true;
        look.home_cells = 12;
        const auto whole = dollars(kLimits[look.cells - 1]);
        const auto row = id("automata.limit.row");
        if (Rwidget_get_child_count(row) == 0) {
            const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(words, 1);
            Rwidget_set_size(words, 150.0f, -1.0f);
            Rslot_set_valign(words, R_VALIGN_CENTER);
            label(words, "All of them", 16);
            label(words, "together, in a day", 12, "muted");
            const auto over = Rwidget_add_child(row, Rwidget_create(R_WIDGET_OVERLAY));
            Rslot_set_fill(over, 1);
            Rslot_set_valign(over, R_VALIGN_CENTER);
            Rwidget_set_size(over, -1.0f, 42.0f);
            const auto cell = Rwidget_add_child(over, Rwidget_create(R_WIDGET_CUSTOM));
            Rwidget_set_hit_testable(cell, R_FALSE);
            Rwidget_set_accessible_hidden(cell, R_TRUE);
            Rwidget_set_name(cell, "automata.limit.cell");
            Rcustom_set_paint_callback(cell, [](Rid widget, RPainter* painter, float width, float height, void* user) {
                paint_stamina(widget, painter, width, height, *static_cast<const Stamina*>(user));
            }, &look);
            const auto slider = Rwidget_add_child(over, Rwidget_create(R_WIDGET_SLIDER));
            Rslider_set_range(slider, 1.0f, 12.0f);
            Rslider_set_step(slider, 1.0f);
            Rwidget_set_opacity(slider, 0.0f);
            Rwidget_set_name(slider, "automata.limit");
            Rwidget_set_tooltip(slider, "What all of them together may spend in a day. Drag, or use the arrow keys. When it is spent, every one rests until tomorrow");
            Rwidget_set_accessible_name(slider, "Spending a day, at most, for all of them");
            Rslider_set_changed_callback(slider, [](Rid, float value, void* user) {
                auto& app = *static_cast<App*>(user);
                if (app.automata_loading_) return;
                auto& look = app.stamina_[kHome];
                const int cells = std::clamp(static_cast<int>(std::lround(value)), 1, 12);
                if (cells == look.cells) return;
                look.cells = cells;
                const auto whole = dollars(kLimits[cells - 1]);
                Rlabel_set_text(app.id("automata.limit.usd"), whole.substr(0, whole.size() - 3).c_str());
                Rwidget_invalidate(app.id("automata.limit.cell"));
                // (written once the hand rests, as each one's stamina is)
                app.home_limit_pending_ = true;
                app.stamina_changed_ = std::chrono::steady_clock::now();
            }, this);
            const auto sum = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(sum, 1);
            Rslot_set_valign(sum, R_VALIGN_CENTER);
            // (one line whatever it grows to: a wrapped label keeps the width it first had)
            const auto usd = label(sum, whole.substr(0, whole.size() - 3), 15, nullptr, false);
            Rwidget_set_name(usd, "automata.limit.usd");
            Rlabel_set_font(usd, Rfont_get_monospace());
            Rslot_set_halign(usd, R_HALIGN_RIGHT);
            Rslot_set_halign(label(sum, "a day at most", 11.5f, "muted"), R_HALIGN_RIGHT);
        }
        if (!home_limit_pending_) {
            Rslider_set_value(id("automata.limit"), static_cast<float>(look.cells));
            Rlabel_set_text(id("automata.limit.usd"), whole.substr(0, whole.size() - 3).c_str());
            Rwidget_invalidate(id("automata.limit.cell"));
        }
    }
    // (the command is the person's to type: it is not written over while they do)
    if (!Rwidget_is_focused(id("automata.image"))) {
        const char* shown = Rtext_input_get_text(id("automata.image"));
        if (!shown || settings.image != shown) Rtext_input_set_text(id("automata.image"), settings.image.c_str());
    }
    if (!Rwidget_is_focused(id("automata.allowed"))) {
        std::string hosts;
        for (const auto& host : settings.allowed) hosts += (hosts.empty() ? "" : " ") + host;
        const char* shown = Rtext_input_get_text(id("automata.allowed"));
        if (!shown || hosts != shown) Rtext_input_set_text(id("automata.allowed"), hosts.c_str());
    }
    {
        const std::string egress = state.value("egress", "");
        const bool listed = !settings.allowed.empty();
        Rwidget_set_visibility(id("automata.egress"), listed ? R_VISIBLE : R_COLLAPSED);
        if (listed) Rlabel_set_text(id("automata.egress"), settings.image.find_first_not_of(" \t") == std::string::npos ? "The list is for sealed ones: set the image above first."
            : egress == "up" ? "Sealed ones reach these hosts and nothing else: their container has no other way out, and a filter runs beside it."
            : egress.empty() ? "The filter comes up when one of them is sealed and the background service runs. Until then a sealed one reaches nothing."
            : egress.c_str());
    }
    Rlabel_set_text(id("automata.fence"), !sandbox_can_fence() ? "bubblewrap (bwrap) is not on this machine: they work in the open, as you do. Install it and each one is fenced."
        : "Each one is fenced unless you open it on its card: it changes its own worktree and nothing else, and your keys and tokens are not there. A sealed one works in a container instead.");
    if (!Rwidget_is_focused(id("automata.check"))) {
        const char* shown = Rtext_input_get_text(id("automata.check"));
        if (!shown || settings.check != shown) Rtext_input_set_text(id("automata.check"), settings.check.c_str());
    }
    automata_loading_ = false;
    {
        const int judged = state["captain"].value("judged", 0), agreed = state["captain"].value("agreed", 0);
        Rlabel_set_text(id("automata.captain"), judged == 0
            ? "The Captain, in shadow: at each change it says, in a turn of its own, whether it would merge it in your name, knowing what you merged and closed before. Its word is not shown before you decide and counts for nothing; it is only compared with what you do."
            : ("The Captain, in shadow, decided as you did " + std::to_string(agreed) + " of " + std::to_string(judged) + (judged == 1 ? " time." : " times.") + [&] {
                   // By kind of change, and how often it would have merged what the person closed: the mistake that matters.
                   std::string by;
                   if (state["captain"].contains("kinds")) for (const auto& [kind, tally] : state["captain"]["kinds"].items()) {
                       const int wrong = tally.value("false_accepts", 0);
                       by += (by.empty() ? " " : ", ") + kind + " " + std::to_string(tally.value("agreed", 0)) + " of " + std::to_string(tally.value("judged", 0)) +
                             (wrong ? " (" + std::to_string(wrong) + " it would have merged and you closed)" : "");
                   }
                   return by.empty() ? by : by + ".";
               }() + " Its word is not shown before you decide, and counts for nothing: before a kind of change could be handed to it, it would need 30 decisions of that kind, 9 in 10 as yours, and none it would have merged that you closed.").c_str());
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
    {
        bool lives = false;
        for (const auto& who : all) lives = lives || who.value("slug", "") == automata_one_;
        if (!lives) automata_one_.clear();
    }
    show_automata_place();
    // What waits for the person comes first: it is why they opened the pane.
    const auto section = [&](Rid parent, const char* title, bool ready_ones, const char* hint) {
        bool any = false;
        const bool inside = parent != list;   // (in one's own card: under its Review tab)
        int ready_count = 0;
        for (const auto& item : automata.items()) ready_count += item.state == "ready" && (automata_one_.empty() || item.who == automata_one_);
        for (const auto& item : automata.items()) {
            const bool ready = item.state == "ready";
            if (ready != ready_ones) continue;
            if (!automata_one_.empty() && item.who != automata_one_) continue;   // (in one's own place: what is its own)
            if (!any) {
                const auto head = label(parent, title, 12, "section", false);
                Rwidget_set_color_role(head, R_COLOR_TEXT, ready ? R_COLOR_SUCCESS : R_COLOR_WARNING, 1.0f);
                Rwidget_set_tooltip(head, hint);
                any = true;
            }
            const bool tell = item.state == "tell";
            const bool pulled = ready && !item.pull_request.empty();
            // Each folds to what it is and whether it is sound. One change alone, and what needs the person, start open; several changes start folded.
            const std::string fold_key = "item:" + item.who + ":" + std::to_string(item.at);
            const auto chosen = automata_item_open_.find(fold_key);
            const bool open = chosen != automata_item_open_.end() ? chosen->second : (!ready || ready_count <= 1 || item.conflicts || !item.asks.empty());
            const auto card = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_class(card, "section-header");
            Rborder_set_corner_radius(card, 12, 12, 12, 12);
            Rborder_set_outline(card, 0, 0, 0, 0, 0);
            Rborder_set_padding(card, 6, 6, 6, 6);
            const auto whole_item = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(whole_item, 0);
            const auto head_stack = Rwidget_add_child(whole_item, Rwidget_create(R_WIDGET_OVERLAY));
            const auto press = Rwidget_add_child(head_stack, controls::button("", controls::Button::Flat));
            Rwidget_set_metric(press, R_METRIC_CORNER_RADIUS, 8.0f);
            // The button's own hover is a grey box inside the card's box, over the capsules. It is not drawn:
            // a faint wash of the text's colour says the head can be pressed.
            Rwidget_set_opacity(press, 0.0f);
            const auto wash = Rwidget_add_child(head_stack, Rwidget_create(R_WIDGET_CUSTOM));
            Rwidget_set_hit_testable(wash, R_FALSE);
            Rwidget_set_accessible_hidden(wash, R_TRUE);
            Rcustom_set_paint_callback(wash, [](Rid widget, RPainter* painter, float width, float height, void*) {
                const auto press = Rwidget_get_child(Rwidget_get_parent(widget), 0);
                if (!Rwidget_is_valid(press) || !Rwidget_is_hovered(press)) return;
                float c[4];
                Rtheme_get_color(R_COLOR_TEXT, &c[0], &c[1], &c[2], &c[3]);
                Rdraw_rect(painter, 0, 0, width, height, 8.0f, c[0], c[1], c[2], 0.045f);
            }, nullptr);
            Rwidget_set_name(press, ("automata.item:" + fold_key).c_str());
            Rwidget_set_accessible_name(press, ((open ? "Fold: " : "Unfold: ") + item.name + ", " + (item.title.empty() ? item.step : item.title)).c_str());
            Rwidget_set_tooltip(press, open ? "Fold to its title and its proof" : "Show what it says of it, and what you can do");
            Rbutton_set_clicked_callback(press, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string tag = Rwidget_get_name(button);
                app.fold_automata_item(tag.substr(std::string("automata.item:").size()));
            }, this);
            const auto head_row = Rwidget_add_child(head_stack, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(head_row, 8);
            Rwidget_set_hit_testable(head_row, R_FALSE);
            Rslot_set_padding(head_row, 8, 6, pulled ? 44 : 8, 6);
            if (const auto sign = icon_texture(open ? "chevron" : "chevron-right"); sign != R_INVALID_ID) {
                const auto arrow = Rwidget_add_child(head_row, Rwidget_create(R_WIDGET_IMAGE));
                Rwidget_set_name(arrow, ("automata.arrow:" + fold_key).c_str());
                Rimage_set_texture(arrow, sign);
                Rimage_set_tint_text(arrow, R_TRUE);
                Rwidget_set_size(arrow, 11.0f, 11.0f);
                Rwidget_set_opacity(arrow, 0.6f);
                Rslot_set_valign(arrow, R_VALIGN_TOP);
                Rslot_set_padding(arrow, 0, 5, 0, 0);
            }
            const auto head = Rwidget_add_child(head_row, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(head, 4);
            Rslot_set_fill(head, 1);
            if (pulled) {
                // Its pull request is one press away, folded or not.
                const auto out = Rwidget_add_child(head_stack, controls::button("", controls::Button::Flat));
                moving_face(out, "automata.out:" + item.pull_request, "pull-request", "", 17.0f);
                Rwidget_set_size(out, 32.0f, 32.0f);
                Rwidget_set_metric(out, R_METRIC_CORNER_RADIUS, 16.0f);
                Rwidget_set_metric(out, R_METRIC_PADDING_X, 0.0f);
                Rslot_set_halign(out, R_HALIGN_RIGHT);
                Rslot_set_valign(out, R_VALIGN_CENTER);
                Rslot_set_padding(out, 0, 0, 6, 0);
                Rwidget_set_name(out, ("automata.out:" + item.pull_request).c_str());
                Rwidget_set_accessible_name(out, ("Open the pull request of " + item.name).c_str());
                Rwidget_set_tooltip(out, "Open its pull request here, in the browser beside the chat");
                Rbutton_set_clicked_callback(out, [](Rid button, void* user) {
                    auto& app = *static_cast<App*>(user);
                    const std::string address = std::string(Rwidget_get_name(button)).substr(std::string("automata.out:").size());
                    app.encore_pending_.push_back([&app, address] {
                        // Reviewing: the page takes the chat's room and the pane stays whole beside it,
                        // until the page is closed. Three columns leave none of them enough.
                        app.browse(address);
                        if (app.browse_place().open && !app.browse_wide_) {
                            app.set_browse_wide(true);
                            app.automata_review_wide_ = true;
                            app.refresh_browse();
                        }
                    });
                    Rwindow_request_redraw(app.window_);
                }, this);
            }
            // (what folds is clipped by a frame whose height is what moves; the rows inside keep their own)
            const auto frame = Rwidget_add_child(whole_item, Rwidget_create(R_WIDGET_VBOX));
            Rwidget_set_name(frame, ("automata.body:" + fold_key).c_str());
            Rwidget_set_clipping(frame, R_TRUE);
            if (!open) Rwidget_set_visibility(frame, R_COLLAPSED);
            const auto box = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(box, 4);
            Rslot_set_padding(box, 27, 4, 8, 8);
            // (in its own card its name is not said again)
            const std::string head_words = inside ? (tell ? std::string("It tells you") : pulled ? (item.title.empty() ? item.step : item.title) : ready ? "Made: " + item.step : "Could not finish: " + item.step)
                     : tell ? item.name + " tells you" : pulled ? item.name + " opened a pull request: " + (item.title.empty() ? item.step : item.title)
                     : ready ? item.name + " made: " + item.step : item.name + " could not finish: " + item.step;
            // Every head is the same height: its title on one line, cut with an ellipsis, and one row of
            // capsules. What was cut is said whole in what unfolds.
            float list_x = 0, list_y = 0, list_w = 0, list_h = 0;
            Rwidget_get_rect(id("automata.scroll"), &list_x, &list_y, &list_w, &list_h);
            const float head_room = std::max(list_w - (inside ? 50.0f : 34.0f) - 12.0f - 27.0f - (pulled ? 44.0f : 8.0f), 140.0f);
            {
                const auto title_label = label(head, head_words, 14);
                Rlabel_set_wrap(title_label, R_FALSE);
                Rlabel_set_ellipsis(title_label, R_TRUE);
                Rwidget_set_max_size(title_label, head_room, -1.0f);
                float wide = 0, tall = 0;
                Rfont_measure_text(Rfont_get_default(), 14.0f, head_words.c_str(), &wide, &tall);
                if (wide > head_room) label(box, head_words, 13.5f);
            }
            if (ready) {
                // The proof that is not its own word, in a line: what Stellar ran, what the second reader said, where it was made.
                // Health is quiet (a tick); what is missing or wrong is said in words.
                // Each is a capsule in its own colour, so one thing missing does not paint the rest as wrong;
                // they wrap, and the Captain's word is the last of them, in its own colour.
                static const StatusLook good{"", "check", 0.36f, 0.84f, 0.52f}, lacking{"", "alert", 0.98f, 0.74f, 0.26f},
                                        plain{"", "", 0.62f, 0.66f, 0.74f}, captain{"", "compass", 0.54f, 0.76f, 0.96f};
                const auto wrap = Rwidget_add_child(head, Rwidget_create(R_WIDGET_HBOX));
                Rpanel_set_spacing(wrap, 6);
                Rslot_set_padding(wrap, 0, 3, 0, 1);
                std::vector<std::pair<std::string, const StatusLook*>> proofs;
                const auto add = [&](const std::string& word, const StatusLook& look) { proofs.emplace_back(word, &look); };
                const auto draw_chip = [&](const std::string& word, const StatusLook& look) {
                    const auto pill = Rwidget_add_child(wrap, Rwidget_create(R_WIDGET_OVERLAY));
                    const auto back = Rwidget_add_child(pill, Rwidget_create(R_WIDGET_CUSTOM));
                    Rwidget_set_hit_testable(back, R_FALSE);
                    Rwidget_set_accessible_hidden(back, R_TRUE);
                    Rcustom_set_paint_callback(back, [](Rid, RPainter* painter, float width, float height, void* user) {
                        const auto* look = static_cast<const StatusLook*>(user);
                        Rdraw_rect(painter, 0, 0, width, height, height / 2, look->r, look->g, look->b, 0.13f);
                    }, const_cast<StatusLook*>(&look));
                    const auto in = Rwidget_add_child(pill, Rwidget_create(R_WIDGET_HBOX));
                    Rpanel_set_spacing(in, 5);
                    Rslot_set_padding(in, 8, 3, 9, 3);
                    if (const auto sign = *look.sign ? icon_texture(look.sign) : R_INVALID_ID; sign != R_INVALID_ID) {
                        const auto image = Rwidget_add_child(in, Rwidget_create(R_WIDGET_IMAGE));
                        Rimage_set_texture(image, sign);
                        Rimage_set_tint_color(image, look.r, look.g, look.b, 1.0f);
                        Rwidget_set_size(image, 11.0f, 11.0f);
                        Rslot_set_valign(image, R_VALIGN_CENTER);
                    }
                    const auto text = label(in, word, 11.5f, nullptr, false);
                    Rwidget_set_color(text, R_COLOR_TEXT, look.r, look.g, look.b, 1.0f);
                    Rslot_set_valign(text, R_VALIGN_CENTER);
                };
                // What stops it from being merged is said first, so it is never among those counted and not shown.
                static const StatusLook stuck{"", "alert", 0.98f, 0.47f, 0.43f};
                if (item.conflicts) {
                    add("conflicts", stuck);
                    const auto why = label(box, item.mends >= 2 && !item.mend_note.empty()
                        ? "Its base changed the same lines since it was made, and twice " + item.name + " could not bring it up to date: " + item.mend_note
                        : !item.mend_note.empty() ? "Its base changed the same lines since it was made. " + item.name + " tried to bring it up to date and could not: " + item.mend_note
                        : "Its base changed the same lines since it was made, so GitHub cannot merge it. " + item.name + (settings.on ? " is bringing it up to date by itself: nothing is asked of you." : " brings it up to date by itself as soon as you wake them."), 13);
                    Rwidget_set_color_role(why, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
                }
                if (!item.asks.empty()) {
                    // Something was said on its pull request, or one of its checks failed: what, and who answers it.
                    static const StatusLook asked{"", "alert", 0.98f, 0.74f, 0.26f};
                    add(item.asks.find("checks of the pull request failed") != std::string::npos && item.asks.find("(") == std::string::npos ? "check failed" : "to answer", asked);
                    const auto why = label(box, item.answers >= 2 && !item.answer_note.empty()
                        ? "Twice " + item.name + " could not answer this: " + item.answer_note + " The change is as its pull request has it."
                        : !item.answer_note.empty() ? item.name + " tried to answer this and could not: " + item.answer_note
                        : item.name + (settings.on ? " is answering this by itself, in the same pull request: nothing is asked of you." : " answers this by itself, in the same pull request, as soon as you wake them."), 13);
                    Rwidget_set_color_role(why, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
                    auto said = item.asks;
                    while (!said.empty() && said.back() == '\n') said.pop_back();
                    if (said.size() > 900) said = said.substr(0, said.rfind(' ', 900)) + "…";
                    const auto words = label(box, said, 12, "muted");
                    Rwidget_set_tooltip(words, "What was said on its pull request by those who may write to this repository, and which of its checks failed");
                    if (pulled && item.answers >= 2) {
                    // Twice it could not: only then is there something to press, and it is a sign among the others.
                    const auto asked = automata_mend_asked_.find("answer:" + item.worktree);
                    const bool busy = asked != automata_mend_asked_.end() && (item.answer_note.empty() || std::chrono::steady_clock::now() - asked->second < std::chrono::seconds(15));
                    const auto answer = Rwidget_add_child(box, controls::button("", controls::Button::Flat));
                    moving_face(answer, "automata.answer:" + item.worktree, "retry", "", 17.0f);
                    Rwidget_set_size(answer, 32.0f, 32.0f);
                    Rwidget_set_metric(answer, R_METRIC_CORNER_RADIUS, 16.0f);
                    Rwidget_set_metric(answer, R_METRIC_PADDING_X, 0.0f);
                    Rslot_set_halign(answer, R_HALIGN_LEFT);
                    if (busy) Rwidget_set_enabled(answer, R_FALSE);
                    Rwidget_set_name(answer, ("automata.answer:" + item.worktree + "\n" + item.name).c_str());
                    Rwidget_set_accessible_name(answer, ("Ask " + item.name + " to try answering it again").c_str());
                    Rwidget_set_tooltip(answer, ("Try again: " + item.name + " changes what answers it in a turn of its own, awake or not, and it is pushed to this same pull request. It spends its energy").c_str());
                    Rbutton_set_clicked_callback(answer, [](Rid button, void* user) {
                        auto& app = *static_cast<App*>(user);
                        const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.answer:").size());
                        app.encore_pending_.push_back([&app, tag] {
                            const auto cut = tag.find('\n');
                            Automata(app.workspace_.root()).ask_answer(tag.substr(0, cut));
                            app.automata_mend_asked_["answer:" + tag.substr(0, cut)] = std::chrono::steady_clock::now();
                            app.set_status(tag.substr(cut + 1) + " is asked to answer it · it begins within seconds");
                            app.automata_shown_.clear();
                        });
                        Rwindow_request_redraw(app.window_);
                    }, this);
                    }
                }
                if (!item.check.empty()) add("checked", good);
                else add("no check set", lacking);
                if (!item.reader.empty()) {
                    auto said = item.reader;
                    if (const auto cut = said.find("my words: "); cut != std::string::npos) said = said.substr(cut + 10);
                    if (said.rfind("sound", 0) == 0) add("read", good);
                    else { add("the reader objects", lacking); label(box, "The second reader: " + said, 13); }
                }
                // (what the Captain would do is not shown before the person decides: it is compared with what they do, and told after)
                if (!item.captain.empty()) add("Captain has decided", captain);
                if (item.sandbox == "fenced" || item.sandbox == "sealed") add(item.sandbox, good);
                else if (item.sandbox == "open") add("made in the open", plain);
                // As many as the row holds; the rest are counted, and named in what unfolds.
                float used = 0.0f;
                std::size_t shown_chips = 0;
                for (; shown_chips < proofs.size(); ++shown_chips) {
                    float wide = 0, tall = 0;
                    Rfont_measure_text(Rfont_get_default(), 11.5f, proofs[shown_chips].first.c_str(), &wide, &tall);
                    const float chip = wide + 17.0f + (*proofs[shown_chips].second->sign ? 16.0f : 0.0f) + 6.0f;
                    const bool last = shown_chips + 1 == proofs.size();
                    if (shown_chips > 0 && used + chip + (last ? 0.0f : 30.0f) > head_room) break;
                    used += chip;
                }
                for (std::size_t i = 0; i < shown_chips; ++i) draw_chip(proofs[i].first, *proofs[i].second);
                if (shown_chips < proofs.size()) {
                    std::string rest;
                    for (std::size_t i = shown_chips; i < proofs.size(); ++i) rest += (rest.empty() ? "" : " · ") + proofs[i].first;
                    draw_chip("+" + std::to_string(proofs.size() - shown_chips), plain);
                    label(box, "Also: " + rest, 12, "muted");
                }
            }
            if (ready && !pulled && !item.note.empty()) label(box, "No pull request: " + item.note, 12, "muted");
            Rlabel_set_markdown(label(box, ready ? item.proof : item.reason, 13, tell ? nullptr : "muted"), tell ? R_TRUE : R_FALSE);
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
            if (tell) {
                // Seen to: the message goes and its author is told so. Said in words: a sign alone here read as "reply".
                const bool sent = automata_heard_.count(item.thread) > 0;
                const bool offered = item.captain == "answer" && !item.captain_line.empty();   // (the Captain's answer is the main press then)
                const auto heard = Rwidget_add_child(actions, controls::button("", sent || offered ? controls::Button::Flat : controls::Button::Primary));
                moving_face(heard, "automata.heard:" + item.thread, "keep", sent ? "Seen to · it is told within seconds" : "Done", 15.0f);
                if (const auto found = moving_icons_.find("automata.heard:" + item.thread); found != moving_icons_.end()) found->second.filled = !sent && !offered;
                Rwidget_set_enabled(heard, sent ? R_FALSE : R_TRUE);
                Rslot_set_valign(heard, R_VALIGN_CENTER);
                Rwidget_set_name(heard, ("automata.heard:" + item.thread + "\n" + item.name).c_str());
                Rwidget_set_tooltip(heard, ("You saw to it: this message goes, and " + item.name + " is told so at its next heartbeat. To answer in words, say it in Talk").c_str());
                Rbutton_set_clicked_callback(heard, [](Rid button, void* user) {
                    auto& app = *static_cast<App*>(user);
                    const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.heard:").size());
                    const auto cut = tag.find('\n');
                    app.encore_pending_.push_back([&app, thread = tag.substr(0, cut), name = tag.substr(cut + 1)] {
                        try {
                            Automata(app.workspace_.root()).ask_heard(thread);
                            app.automata_heard_.insert(thread);
                            app.set_status(name + " is told you saw to it · the message goes within seconds");
                        } catch (const std::exception& failed) {
                            app.set_status(std::string("Could not tell it: ") + failed.what());
                        }
                        app.automata_shown_.clear();
                    });
                    Rwindow_request_redraw(app.window_);
                }, this);
            }
            const auto act = Rwidget_add_child(actions, controls::button("", controls::Button::Flat));
            moving_face(act, (ready ? "automata.review:" : "automata.thread:") + (ready ? item.worktree : item.thread), ready ? "review" : "expand", ready ? "" : "Read its turn", ready ? 18.0f : 15.0f);
            if (ready) {
                Rwidget_set_size(act, 32.0f, 32.0f);
                Rwidget_set_metric(act, R_METRIC_CORNER_RADIUS, 16.0f);
                Rwidget_set_metric(act, R_METRIC_PADDING_X, 0.0f);
            }
            Rslot_set_valign(act, R_VALIGN_CENTER);
            Rwidget_set_name(act, ((ready ? "automata.review:" : "automata.thread:") + (ready ? item.worktree : item.thread + "\n" + item.who + "\n" + item.name)).c_str());
            Rwidget_set_accessible_name(act, ready ? "See the diff" : "Read its turn");
            Rwidget_set_tooltip(act, ready ? "See the diff: every file it changed, in Worktrees" : "Read the turn where it decided this: what it looked at and what it thought, step by step");
            Rbutton_set_clicked_callback(act, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string tag = Rwidget_get_name(button);
                auto target = tag.substr(tag.find(':') + 1);
                std::string slug, name;
                if (const auto first = target.find('\n'); first != std::string::npos) {
                    const auto second = target.find('\n', first + 1);
                    slug = target.substr(first + 1, second - first - 1);
                    name = second == std::string::npos ? std::string() : target.substr(second + 1);
                    target = target.substr(0, first);
                }
                std::error_code error;
                if (tag.rfind("automata.review:", 0) == 0) {
                    app.refresh_missions();
                    app.review_mission(target);
                } else if (!slug.empty() && std::filesystem::exists(automaton_turn_file(app.workspace_.root() / ".stellar" / "automata", target), error)) {
                    // The turn as it happened, in its sheet over this page; one from before turns were kept opens as its chat.
                    app.encore_pending_.push_back([&app, slug, name, target] { app.open_turn_sheet(slug, name, {}, target); });
                    Rwindow_request_redraw(app.window_);
                } else if (app.lead_process_->running() || app.wiki_process_->running()) {
                    app.set_status("This talk is working · open it when it ends");
                } else {
                    app.open_thread(target);
                }
            }, this);
            if (pulled) {
                // The person decides it from here: squash and merge, or close. Each is pressed twice, and GitHub does it in their name.
                const auto done = automata_pr_done_.find(item.pull_request);
                if (done != automata_pr_done_.end()) {
                    const auto said = label(actions, done->second + " · " + item.name + " is told within seconds", 12, nullptr, false);
                    Rwidget_set_color_role(said, R_COLOR_TEXT, R_COLOR_SUCCESS, 1.0f);
                    Rslot_set_valign(said, R_VALIGN_CENTER);
                } else for (const bool merge : {true, false}) {
                    if (merge && item.conflicts) {
                        // It cannot be merged as it is: what is offered is what makes it mergeable again.
                        const auto asked = automata_mend_asked_.find(item.worktree);
                        const bool busy = asked != automata_mend_asked_.end() && (item.mend_note.empty() || std::chrono::steady_clock::now() - asked->second < std::chrono::seconds(15));
                        if (item.mends < 2 || busy) {
                            const auto said = label(actions, !settings.on ? "Waits until they are awake" : item.name + " is bringing it up to date", 12, nullptr, false);
                            Rwidget_set_color_role(said, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
                            Rslot_set_valign(said, R_VALIGN_CENTER);
                            continue;
                        }
                        const auto mend = Rwidget_add_child(actions, controls::button("", controls::Button::Flat));
                        moving_face(mend, "automata.mend:" + item.worktree, "retry", "", 17.0f);
                        Rwidget_set_size(mend, 32.0f, 32.0f);
                        Rwidget_set_metric(mend, R_METRIC_CORNER_RADIUS, 16.0f);
                        Rwidget_set_metric(mend, R_METRIC_PADDING_X, 0.0f);
                        Rwidget_set_name(mend, ("automata.mend:" + item.worktree + "\n" + item.name).c_str());
                        Rwidget_set_accessible_name(mend, ("Ask " + item.name + " to try bringing it up to date again").c_str());
                        Rwidget_set_tooltip(mend, ("Try again: Stellar merges the base into its worktree. Where both changed the same lines, " + item.name +
                            " resolves them in a turn of its own, awake or not, and the result is pushed to this same pull request. It spends its energy").c_str());
                        Rbutton_set_clicked_callback(mend, [](Rid button, void* user) {
                            auto& app = *static_cast<App*>(user);
                            const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.mend:").size());
                            app.encore_pending_.push_back([&app, tag] {
                                const auto cut = tag.find('\n');
                                Automata(app.workspace_.root()).ask_mend(tag.substr(0, cut));
                                app.automata_mend_asked_[tag.substr(0, cut)] = std::chrono::steady_clock::now();
                                app.set_status(tag.substr(cut + 1) + " is asked to bring it up to date · it begins within seconds");
                                app.automata_shown_.clear();
                            });
                            Rwindow_request_redraw(app.window_);
                        }, this);
                        continue;
                    }
                    const std::string tag = std::string(merge ? "merge" : "close") + "\n" + item.pull_request;
                    const bool busy = automata_pr_busy_.count(item.pull_request) > 0;
                    const auto armed = automata_pr_armed_.find(tag);
                    const bool again = !busy && armed != automata_pr_armed_.end() && std::chrono::steady_clock::now() - armed->second < std::chrono::seconds(6);
                    const auto one = Rwidget_add_child(actions, controls::button(busy ? (merge ? "Working…" : "") : again ? (merge ? "Press again to merge" : "Press again to close") : merge ? "Squash and merge" : "Close",
                                                                                 merge ? controls::Button::Primary : controls::Button::Inline));
                    if (busy && !merge) Rwidget_set_visibility(one, R_COLLAPSED);
                    if (busy) Rwidget_set_enabled(one, R_FALSE);
                    if (!merge) Rwidget_set_color_role(one, R_COLOR_TEXT, again ? R_COLOR_WARNING : R_COLOR_TEXT, again ? 1.0f : 0.7f);
                    Rwidget_set_name(one, ("automata.pr:" + tag).c_str());
                    Rwidget_set_tooltip(one, merge ? "Its commits become one on the base branch, in your name on GitHub. Press twice" : "Close its pull request without merging. Press twice");
                    Rbutton_set_clicked_callback(one, [](Rid button, void* user) {
                        auto& app = *static_cast<App*>(user);
                        const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.pr:").size());
                        app.encore_pending_.push_back([&app, tag] { app.decide_pull_request(tag); });
                        Rwindow_request_redraw(app.window_);
                    }, this);
                }
            }
        }
        return any;
    };
    // (with everyone, over their lines; in one's own place, under its Review tab)
    if (automata_one_.empty() && automata_recap_since_ != 0) {
        // The person was away: what happened meanwhile, counted from the log, until they put it away.
        const auto recap = automata.recap(automata_recap_since_, now);
        if (!recap.value("any", false)) automata_recap_since_ = 0;
        else {
            const auto card = Rwidget_add_child(list, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_color_role(card, R_COLOR_PANEL, R_COLOR_ACCENT, 0.07f);
            Rborder_set_outline_role(card, 1, R_COLOR_ACCENT, 0.32f);
            Rborder_set_corner_radius(card, 12, 12, 12, 12);
            Rborder_set_padding(card, 14, 10, 8, 12);
            Rwidget_set_accessible_name(card, "While you were away");
            const auto column = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(column, 4);
            const auto head = Rwidget_add_child(column, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(head, 8);
            const auto word = label(head, "WHILE YOU WERE AWAY · " + ago(automata_recap_since_, now), 11, "section", false);
            Rwidget_set_color_role(word, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
            Rslot_set_valign(word, R_VALIGN_CENTER);
            Rslot_set_fill(Rwidget_add_child(head, Rwidget_create(R_WIDGET_SPACER)), 1);
            const auto away = Rwidget_add_child(head, controls::button("", controls::Button::Flat));
            moving_face(away, "automata.recap.close", "close", "", 13.0f);
            Rwidget_set_size(away, 26.0f, 26.0f);
            Rwidget_set_metric(away, R_METRIC_CORNER_RADIUS, 13.0f);
            Rwidget_set_metric(away, R_METRIC_PADDING_X, 0.0f);
            Rwidget_set_name(away, "automata.recap.close");
            Rwidget_set_accessible_name(away, "Put it away");
            Rwidget_set_tooltip(away, "Put it away: what happened stays in What happened, below");
            Rbutton_set_clicked_callback(away, [](Rid, void* user) {
                auto& app = *static_cast<App*>(user);
                app.automata_recap_since_ = 0;
                app.automata_shown_.clear();
                Rwindow_request_redraw(app.window_);
            }, this);
            std::string counts;
            const auto count = [&](const char* key, const char* one, const char* many) {
                const int n = recap.value(key, 0);
                if (n > 0) counts += (counts.empty() ? "" : " · ") + std::to_string(n) + " " + (n == 1 ? one : many);
            };
            count("made", "change made", "changes made");
            count("merged", "merged", "merged");
            count("closed", "closed", "closed");
            count("asked", "answer asked of them", "answers asked of them");
            count("failed", "try that did not work", "tries that did not work");
            count("told", "thing to tell you", "things to tell you");
            count("proposed", "proposal", "proposals");
            count("stuck", "stuck", "stuck");
            label(column, counts, 14);
            const int waiting = recap.value("waiting", 0), needs = recap.value("needs", 0);
            label(column, needs ? std::to_string(needs) + (needs == 1 ? " needs you now." : " need you now.") + (waiting ? " " + std::to_string(waiting) + " ready to review." : "")
                         : waiting ? std::to_string(waiting) + (waiting == 1 ? " change is ready to review. Nothing else is asked of you." : " changes are ready to review. Nothing else is asked of you.")
                         : "Nothing is asked of you.", 12, "muted");
        }
    }
    if (automata_one_.empty()) {
        section(list, "THEY NEED YOU", false, "What only you can decide or do. What they could not do themselves, they work out at their next heartbeat.");
        section(list, "READY TO REVIEW", true, "Each is a pull request in its own name: merge it or close it there. Nothing lands by itself.");
    }

    int arriving = 0, arriving_at = 0;
    FaceList names;
    for (const auto& who : all) names.emplace_back(who.value("name", ""), who.value("face", ""));
    if (automata_one_.empty() && !all.empty()) {
        const auto head = label(list, "EVERYONE", 12, "section", false);
        Rslot_set_padding(head, 0, 6, 0, 0);
    }
    for (const auto& who : all) {
        const std::string slug = who.value("slug", ""), called = who.value("name", "");
        const auto [word, role] = doing(who.value("doing", ""));
        const bool asleep = who.value("asleep", false);
        const bool dim = role == R_COLOR_TEXT_DISABLED;
        if (automata_one_.empty()) {
            // Everyone: a line each. Who it is and what it is doing, in a sentence; the rest is one press away.
            const auto stack = Rwidget_add_child(list, Rwidget_create(R_WIDGET_OVERLAY));
            if (automata_cards_arrive_) Rwidget_play_transition(stack, R_TRANSITION_FLY_UP, 0.05f * static_cast<float>(arriving++));
            const auto press = Rwidget_add_child(stack, controls::button("", controls::Button::Flat));
            Rwidget_set_metric(press, R_METRIC_CORNER_RADIUS, 12.0f);
            Rwidget_set_name(press, ("automata.pick:" + slug).c_str());
            Rwidget_set_accessible_name(press, ("Open " + called).c_str());
            Rwidget_set_tooltip(press, ("Open " + called + ": your talk, its goals, its journal").c_str());
            Rbutton_set_clicked_callback(press, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string tag = Rwidget_get_name(button);
                app.automata_one_ = tag.substr(tag.find(':') + 1);
                app.automata_tab_ = "talk";
                app.automata_cards_arrive_ = true;
                app.automata_shown_.clear();
                Rwindow_request_redraw(app.window_);
            }, this);
            const auto row = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 12);
            Rwidget_set_hit_testable(row, R_FALSE);
            Rslot_set_padding(row, 8, 6, 8, 6);
            const auto mark = automata_mark(row, mark_seed(names, called), dim ? R_COLOR_TEXT_DISABLED : R_COLOR_ACCENT, mark_mood(who.value("doing", ""), who.value("feeling", "")));
            Rwidget_set_size(mark, 44.0f, 44.0f);
            Rslot_set_valign(mark, R_VALIGN_CENTER);
            const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(words, 2);
            Rslot_set_fill(words, 1);
            Rslot_set_valign(words, R_VALIGN_CENTER);
            Rlabel_set_ellipsis(label(words, called, 15, "title", false), R_TRUE);
            std::string does = word;
            for (size_t i = 1; i < does.size(); ++i) does[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(does[i])));
            const auto next = who.value("next_beat", std::int64_t{0});
            const std::string feeling = who.value("feeling", "");
            if (!asleep && settings.on && next > now && who.value("doing", "").empty()) does += " · next " + until(next);
            else if (!feeling.empty() && !dim) does += " · feels " + feeling;
            const auto line = label(words, does, 13, nullptr, false);
            Rlabel_set_ellipsis(line, R_TRUE);
            Rwidget_set_color_role(line, R_COLOR_TEXT, role == R_COLOR_ACCENT ? R_COLOR_TEXT : role, role == R_COLOR_ACCENT || dim ? 0.62f : 1.0f);
            if (const auto sign = icon_texture("chevron-right"); sign != R_INVALID_ID) {
                const auto arrow = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
                Rimage_set_texture(arrow, sign);
                Rimage_set_tint_text(arrow, R_TRUE);
                Rwidget_set_size(arrow, 11.0f, 11.0f);
                Rwidget_set_opacity(arrow, 0.5f);
                Rslot_set_valign(arrow, R_VALIGN_CENTER);
            }
            continue;
        }
        if (slug != automata_one_) continue;
        // One of them: the way back, then who it is, and one thing at a time under it.
        {
            const auto way = Rwidget_add_child(list, Rwidget_create(R_WIDGET_HBOX));
            const auto back = Rwidget_add_child(way, controls::button("Everyone", controls::Button::Flat));
            if (const auto sign = icon_texture("chevron-left"); sign != R_INVALID_ID) Rbutton_set_icon(back, sign, 11.0f);
            Rwidget_set_size(back, -1.0f, 30.0f);
            Rslot_set_fill(Rwidget_add_child(way, Rwidget_create(R_WIDGET_SPACER)), 1);
            const auto fold = Rwidget_add_child(way, controls::button("", controls::Button::Flat));
            if (const auto sign = icon_texture("chevron-right"); sign != R_INVALID_ID) Rbutton_set_icon(fold, sign, 11.0f);
            Rwidget_set_size(fold, 30.0f, 30.0f);
            Rwidget_set_metric(fold, R_METRIC_CORNER_RADIUS, 15.0f);
            Rwidget_set_metric(fold, R_METRIC_PADDING_X, 0.0f);
            Rwidget_set_tooltip(fold, "Fold this away");
            Rwidget_set_accessible_name(fold, "Fold the pane away");
            Rbutton_set_clicked_callback(fold, [](Rid, void* user) {
                auto& app = *static_cast<App*>(user);
                app.encore_pending_.push_back([&app] { app.automata_action("automata.fold"); });
                Rwindow_request_redraw(app.window_);
            }, this);
            Rwidget_set_tooltip(back, "Back to everyone");
            Rbutton_set_clicked_callback(back, [](Rid, void* user) {
                auto& app = *static_cast<App*>(user);
                app.automata_one_.clear();
                app.automata_cards_arrive_ = true;
                app.automata_shown_.clear();
                Rwindow_request_redraw(app.window_);
            }, this);
        }
        // (STELLAR_AUTOMATA_TAB: a tab to show from the start, for a screenshot taken where no press reaches the pane)
        if (const char* forced = std::getenv("STELLAR_AUTOMATA_TAB"); forced && *forced && !automata_tab_forced_) automata_tab_ = forced, automata_tab_forced_ = true;
        const std::string tab = automata_tab_;
        const auto card = Rwidget_add_child(list, Rwidget_create(R_WIDGET_BORDER));
        // (no ground of its own: in its place it is the pane, and a box inside the pane's box said nothing)
        Rwidget_set_color(card, R_COLOR_PANEL, 0.0f, 0.0f, 0.0f, 0.0f);
        Rborder_set_outline(card, 0, 0, 0, 0, 0);
        Rborder_set_padding(card, 6, 8, 6, 4);
        Rwidget_set_name(card, "automata.one.card");   // (it takes the height the pane has left: pump_automata_folds)
        automata_one_fit_ = -1.0f;
        if (automata_cards_arrive_) Rwidget_play_transition(card, R_TRANSITION_FLY_UP, 0.06f * static_cast<float>(arriving++));
        const auto whole_card = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(whole_card, 10);
        const bool folded = false;   // (its own place: nothing of it is folded away, one thing at a time is shown)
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
        // What it is doing stands over its name, in its own colour.
        const auto gear_here = [&] {
            // How they run, from its own place: the gear, beside what is done with it.
            const auto stack = Rwidget_add_child(top, Rwidget_create(R_WIDGET_OVERLAY));
            Rwidget_set_size(stack, 32.0f, 32.0f);
            Rslot_set_valign(stack, R_VALIGN_CENTER);
            const auto press = Rwidget_add_child(stack, controls::button("", controls::Button::Flat));
            Rwidget_set_size(press, 32.0f, 32.0f);
            Rwidget_set_metric(press, R_METRIC_CORNER_RADIUS, 16.0f);
            Rwidget_set_name(press, "automata.gear.one");
            Rwidget_set_accessible_name(press, "How they run");
            Rwidget_set_tooltip(press, "How they run: the check, where they work, what they spend");
            Rbutton_set_clicked_callback(press, [](Rid, void* user) {
                auto& app = *static_cast<App*>(user);
                app.automata_setup_ = true;
                app.show_automata_place();
                Rwindow_request_redraw(app.window_);
            }, this);
            const auto gear = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_CUSTOM));
            Rwidget_set_hit_testable(gear, R_FALSE);
            Rwidget_set_accessible_hidden(gear, R_TRUE);
            Rcustom_set_paint_callback(gear, &App::paint_automata_gear, this);
        };
        const auto named = Rwidget_add_child(top, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(named, 4);
        Rslot_set_fill(named, 1);
        Rslot_set_valign(named, R_VALIGN_CENTER);
        automaton_status_pill(named, who.value("doing", ""), word);
        Rlabel_set_ellipsis(label(named, called, 16, "title", false), R_TRUE);
        const auto tag = [&](const char* what) { return std::string("automata.") + what + ":" + slug + "\n" + called; };
        // What is done with it most is beside its name: a heartbeat now, and its own page.
        if (can_look && !asleep) {
            // (an icon alone, as the gear beside it: its tooltip and its accessible name say what it does)
            const auto beat = Rwidget_add_child(top, controls::button("", controls::Button::Flat));
            Rwidget_set_name(beat, tag("beat").c_str());
            Rwidget_set_size(beat, 34.0f, 34.0f);
            Rwidget_set_metric(beat, R_METRIC_CORNER_RADIUS, 17.0f);
            Rwidget_set_metric(beat, R_METRIC_PADDING_X, 0.0f);
            moving_face(beat, "automata.beat:" + slug, "beat", "", 20.0f);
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
        const auto open = Rwidget_add_child(top, controls::button("", controls::Button::Flat));
        Rwidget_set_name(open, tag("open").c_str());
        Rwidget_set_accessible_name(open, "Open its page");
        Rwidget_set_size(open, 34.0f, 34.0f);
        Rwidget_set_metric(open, R_METRIC_CORNER_RADIUS, 17.0f);
        Rwidget_set_metric(open, R_METRIC_PADDING_X, 0.0f);
        moving_face(open, "automata.open:" + slug, "open-out", "", 19.0f);
        Rwidget_set_tooltip(open, "Its own page: who it is, its skills, its files");
        Rslot_set_valign(open, R_VALIGN_CENTER);
        Rbutton_set_clicked_callback(open, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.open:").size());
            app.open_automaton_page(tag.substr(0, tag.find('\n')));
        }, this);
        gear_here();
        if (false) {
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
        // Its stamina, read at a glance: the cell of its day, emptied from the left by what it has spent.
        {
            const double day = std::max(0.01, who.value("energy_usd", 5.0)), gone = who.value("spent_today", 0.0), step_cost = who.value("step_cost", 0.0);
            auto& look = stamina_[slug + "/read"];
            look = {nearest(kEnergies, day) + 1, std::clamp(static_cast<float>(gone / day), 0.0f, 1.0f), 12, false, step_cost};
            const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 10);
            const auto cell = Rwidget_add_child(row, Rwidget_create(R_WIDGET_CUSTOM));
            Rwidget_set_size(cell, 132.0f, 14.0f);
            Rwidget_set_hit_testable(cell, R_FALSE);
            Rwidget_set_accessible_hidden(cell, R_TRUE);
            Rslot_set_valign(cell, R_VALIGN_CENTER);
            Rcustom_set_paint_callback(cell, [](Rid widget, RPainter* painter, float width, float height, void* user) {
                paint_stamina(widget, painter, width, height, *static_cast<const Stamina*>(user));
            }, &look);
            const double left = std::max(0.0, day - gone);
            const int steps = static_cast<int>(std::floor(left / (step_cost > 0.0 ? step_cost : 3.5)));
            std::string words = gone >= day ? "Spent for today · it rests till tomorrow"
                : gone <= 0.0 ? std::string("Fresh · ") + stamina_name(look.cells)
                : (step_cost <= 0.0 ? std::string() : steps < 1 ? std::string("Not enough for another step · ") : std::to_string(steps) + (steps == 1 ? " step left" : " steps left") + " · ") + dollars(gone) + " of " + dollars(day) + " spent";
            const auto said = label(row, words, 12, "muted");
            Rslot_set_valign(said, R_VALIGN_CENTER);
            if (look.spent >= 0.85f) Rwidget_set_color_role(said, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        }
        // One thing at a time: your talk first, then what is its own.
        {
            // The bar every page has (DESIGN.md "Tabs have one way"): a tab bar with a sign on each, not buttons.
            int waiting = 0;
            for (const auto& item : automata.items()) if (item.who == slug) ++waiting;
            static const char* const keys[] = {"talk", "review", "goals", "journal", "own"};
            const auto place = Rwidget_add_child(box, Rwidget_create(R_WIDGET_OVERLAY));
            Rwidget_set_size(place, -1.0f, 40.0f);
            Rslot_set_padding(place, 0, 4, 0, 0);
            const auto tabs = Rwidget_add_child(place, Rwidget_create(R_WIDGET_TAB_VIEW));
            Rwidget_set_class(tabs, "tabs");
            Rwidget_set_name(tabs, "automata.pane.tabs");
            // (five tabs in a narrow pane: a little less room at each side of the words, so the last one is whole)
            Rwidget_set_metric(tabs, R_METRIC_PADDING_X, 9.0f);
            Rwidget_set_accessible_name(tabs, ("What " + called + "'s pane shows").c_str());
            for (const char* title : {"Talk", "Review", "Goals", "Journal", "Its own"}) Rtab_view_add_tab(tabs, title, Rwidget_create(R_WIDGET_VBOX));
            const auto signs = Rwidget_add_child(place, Rwidget_create(R_WIDGET_CUSTOM));
            Rwidget_set_name(signs, "automata.pane.tabs.icons");
            Rwidget_set_size(signs, -1.0f, 40.0f);
            Rwidget_set_hit_testable(signs, R_FALSE);
            Rslot_set_valign(signs, R_VALIGN_TOP);
            int open = 0;
            for (int i = 0; i < 5; ++i) if (tab == keys[i]) open = i;
            Rtab_view_set_active(tabs, open);
            dress_tabs("automata.pane.tabs", {{"Talk", "chat"}, {"Review", "pull-request"}, {"Goals", "compass"}, {"Journal", "space-report"}, {"Its own", "settings"}});
            // (what waits for the person is seen from any tab: its count stands after the word)
            if (waiting) set_tab_title("automata.pane.tabs", 1, "Review  " + std::to_string(waiting));
            Rtab_view_set_changed_callback(tabs, [](Rid, int index, void* user) {
                auto& app = *static_cast<App*>(user);
                if (index < 0 || index >= 5 || app.automata_tab_ == keys[index]) return;
                app.automata_tab_ = keys[index];
                app.automata_shown_.clear();
                Rwindow_request_redraw(app.window_);
            }, this);
        }
        if (tab == "review") {
            const bool asked = section(box, "IT NEEDS YOU", false, "What only you can decide or do.");
            const bool made = section(box, "READY TO REVIEW", true, "Each is a pull request in its own name: merge it or close it there. Nothing lands by itself.");
            if (!asked && !made) label(box, "Nothing of its waits for you.", 12, "muted");
            // What it made before and you decided on: its past work, each a way back to its pull request.
            if (const auto past = automata.past(slug, 200); !past.empty()) {
                int merged = 0;
                for (const auto& one : past) merged += one.merged;
                // Folded until asked for: what waits comes first, what is done is there to go back to.
                const auto head = Rwidget_add_child(box, controls::button(("PAST WORK  ·  " + std::to_string(merged) + " merged · " + std::to_string(static_cast<int>(past.size()) - merged) + " closed").c_str(), controls::Button::Flat));
                if (const auto sign = icon_texture(automata_past_open_ ? "chevron" : "chevron-right"); sign != R_INVALID_ID) Rbutton_set_icon(head, sign, 11.0f);
                Rwidget_set_metric(head, R_METRIC_FONT_SIZE, 12.0f);
                Rslot_set_halign(head, R_HALIGN_LEFT);
                Rslot_set_padding(head, 0, 10, 0, 0);
                Rwidget_set_tooltip(head, "What it made and you already merged or closed, newest first.");
                Rwidget_set_accessible_name(head, automata_past_open_ ? "Fold its past work" : "Unfold its past work");
                Rbutton_set_clicked_callback(head, [](Rid, void* user) {
                    auto& app = *static_cast<App*>(user);
                    app.automata_past_open_ = !app.automata_past_open_;
                    app.automata_shown_.clear();
                    Rwindow_request_redraw(app.window_);
                }, this);
                const size_t shown = !automata_past_open_ ? 0 : automata_past_all_ ? past.size() : std::min<size_t>(past.size(), 8);
                for (size_t i = 0; i < shown; ++i) {
                    const auto& one = past[i];
                    const auto number = one.url.find_last_of('/') == std::string::npos ? std::string() : one.url.substr(one.url.find_last_of('/') + 1);
                    // The whole row is the button; its title gives way (…) to how it ended, which is always whole.
                    const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_OVERLAY));
                    Rwidget_set_size(row, -1.0f, 34.0f);
                    const auto open = Rwidget_add_child(row, controls::button("", controls::Button::Flat));
                    Rwidget_set_name(open, ("automata.past:" + one.url).c_str());
                    Rwidget_set_enabled(open, one.url.empty() ? R_FALSE : R_TRUE);
                    Rwidget_set_tooltip(open, one.url.empty() ? (one.title + " · it had no pull request: it was landed or dropped here").c_str() : (one.title + " · open pull request #" + number + " here").c_str());
                    Rwidget_set_accessible_name(open, ((one.merged ? "Merged: " : "Closed: ") + one.title).c_str());
                    Rbutton_set_clicked_callback(open, [](Rid button, void* user) {
                        auto& app = *static_cast<App*>(user);
                        const std::string url = std::string(Rwidget_get_name(button)).substr(std::string("automata.past:").size());
                        // (the pane is drawn again when the page opens: not from inside its own button)
                        // The page takes the room: the pane gives way to it, and is back when the page closes.
                        if (!url.empty()) app.encore_pending_.push_back([&app, url] {
                            if (Rweb_is_available()) {
                                app.automata_pane_back_ = (app.automata_pane_open_ ? 1 : 0) | (app.automata_pane_folded_ ? 2 : 0) | 4;
                                if (app.chat_empty_automata_ && Rwidget_is_valid(app.chat_empty_)) app.automata_pane_open_ = false;
                                else app.automata_pane_folded_ = true;
                                app.automata_shown_.clear();
                            }
                            app.browse(url);
                        });
                    }, this);
                    const auto face = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
                    Rpanel_set_spacing(face, 8);
                    Rwidget_set_hit_testable(face, R_FALSE);
                    Rslot_set_padding(face, 10, 0, 10, 0);
                    Rslot_set_valign(face, R_VALIGN_CENTER);
                    const auto sign = Rwidget_add_child(face, Rwidget_create(R_WIDGET_CUSTOM));
                    Rwidget_set_size(sign, 15.0f, 15.0f);
                    Rslot_set_valign(sign, R_VALIGN_CENTER);
                    bind_moving_icon(sign, open, "automata.past:" + std::to_string(i), "pull-request");
                    const auto title = label(face, one.title, 13, nullptr, false);
                    Rlabel_set_ellipsis(title, R_TRUE);
                    Rslot_set_fill(title, 1);
                    Rslot_set_valign(title, R_VALIGN_CENTER);
                    const auto how = label(face, std::string(one.merged ? "Merged" : "Closed") + (number.empty() ? "" : " · #" + number) + " · " + time_ago(one.at), 12, "muted", false);
                    Rslot_set_valign(how, R_VALIGN_CENTER);
                    if (!one.merged) Rwidget_set_color_role(how, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
                }
                if (automata_past_open_ && past.size() > 8) {
                    const auto more = Rwidget_add_child(box, controls::button(automata_past_all_ ? "Show the newest only" : ("Show all " + std::to_string(past.size())).c_str(), controls::Button::Flat));
                    Rslot_set_halign(more, R_HALIGN_LEFT);
                    Rbutton_set_clicked_callback(more, [](Rid, void* user) {
                        auto& app = *static_cast<App*>(user);
                        app.automata_past_all_ = !app.automata_past_all_;
                        app.automata_shown_.clear();
                        Rwindow_request_redraw(app.window_);
                    }, this);
                }
            }
        }
        // The goals it set itself, each with its reason.
        const auto part = [&](const char* title) {
            const auto made = label(box, title, 11, "section", false);
            Rslot_set_padding(made, 0, 4, 0, 0);
        };
        if (tab != "goals") {
        } else if (!who["goals"].empty()) {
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
        if (tab == "goals") {
            // Its playbook: what your answers to its work have taught it. Stellar writes it; it reads it before it chooses.
            part("WHAT YOUR ANSWERS HAVE TAUGHT IT");
            const auto& learned = who["lessons"];
            if (!learned.is_array() || learned.empty()) {
                label(box, "Nothing yet. When you merge or close a change of its, and when you say why, Stellar writes it here, and it reads it before it chooses its next work.", 12, "muted");
            } else for (auto line = learned.rbegin(); line != learned.rend(); ++line) {
                const std::string text = line->get<std::string>();
                const auto cut = text.find(" · ");
                const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
                Rpanel_set_spacing(row, 10);
                const auto when = label(row, cut == std::string::npos || cut < 5 ? std::string() : text.substr(5, cut - 5), 11.5f, "muted", false);
                Rwidget_set_min_size(when, 40, 0);
                Rlabel_set_font(when, Rfont_get_monospace());
                Rslot_set_padding(when, 0, 2, 0, 0);
                const std::string words = cut == std::string::npos ? text : text.substr(cut + 4);
                const auto said = label(row, words, 13);
                Rslot_set_fill(said, 1);
                if (words.rfind("Closed", 0) == 0 || words.rfind("Dropped", 0) == 0 || words.rfind("Not read", 0) == 0) Rwidget_set_color_role(said, R_COLOR_TEXT, R_COLOR_WARNING, 0.9f);
                else if (words.rfind("Merged", 0) == 0 || words.rfind("Landed", 0) == 0) Rwidget_set_color_role(said, R_COLOR_TEXT, R_COLOR_SUCCESS, 0.9f);
            }
        }
        // What it wrote last in its journal.
        // Folded: the start of the last entry in one or two lines; unfolded, the last two whole.
        if (tab == "journal" && who["journal"].empty()) label(box, "It has written nothing yet.", 12, "muted");
        if (tab == "journal" && !who["journal"].empty()) {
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
        // Its heart, in a line; then what is its own to change: its energy for a day, a heartbeat now, its sleep.
        if (tab == "own") {
        // Its stamina, set: the cell is filled by dragging its edge or with the arrow keys (a slider lies
        // over it, unseen). What it is called and what it means change as it grows; the dollars stay in sight.
        {
            auto& look = stamina_[slug];
            if (stamina_pending_.rfind(slug + "\n", 0) != 0) look.cells = nearest(kEnergies, energy) + 1;
            look.spent = 0.0f;
            look.setter = true;
            look.step_cost = who.value("step_cost", 0.0);
            look.home_cells = 0;
            for (const double amount : kEnergies) if (amount <= settings.day_limit_usd) ++look.home_cells;
            const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 16);
            const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(words, 1);
            Rwidget_set_size(words, 150.0f, -1.0f);
            Rslot_set_valign(words, R_VALIGN_CENTER);
            Rwidget_set_name(label(words, stamina_name(look.cells), 16), tag("stamina.name").c_str());
            const auto means = label(words, stamina_means(kEnergies[look.cells - 1], look.step_cost), 12, "muted");
            Rwidget_set_name(means, tag("stamina.means").c_str());
            const auto over = Rwidget_add_child(row, Rwidget_create(R_WIDGET_OVERLAY));
            Rslot_set_fill(over, 1);
            Rslot_set_valign(over, R_VALIGN_CENTER);
            Rwidget_set_size(over, -1.0f, 42.0f);
            const auto cell = Rwidget_add_child(over, Rwidget_create(R_WIDGET_CUSTOM));
            Rwidget_set_hit_testable(cell, R_FALSE);
            Rwidget_set_accessible_hidden(cell, R_TRUE);
            Rwidget_set_name(cell, tag("stamina.cell").c_str());
            Rcustom_set_paint_callback(cell, [](Rid widget, RPainter* painter, float width, float height, void* user) {
                paint_stamina(widget, painter, width, height, *static_cast<const Stamina*>(user));
            }, &look);
            const auto slider = Rwidget_add_child(over, Rwidget_create(R_WIDGET_SLIDER));
            Rslider_set_range(slider, 1.0f, 12.0f);
            Rslider_set_step(slider, 1.0f);
            Rslider_set_value(slider, static_cast<float>(look.cells));
            Rwidget_set_opacity(slider, 0.0f);
            Rwidget_set_name(slider, tag("stamina").c_str());
            Rwidget_set_tooltip(slider, "Its stamina: how much of a day it has in it. Drag, or use the arrow keys");
            Rwidget_set_accessible_name(slider, (called + "'s stamina for a day").c_str());
            Rslider_set_changed_callback(slider, [](Rid slider, float value, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string tag = std::string(Rwidget_get_name(slider)).substr(std::string("automata.stamina:").size());
                const std::string slug = tag.substr(0, tag.find('\n'));
                auto& look = app.stamina_[slug];
                const int cells = std::clamp(static_cast<int>(std::lround(value)), 1, 12);
                if (cells == look.cells) return;
                look.cells = cells;
                const auto set = [&](const char* what, const std::string& text) {
                    if (const auto found = app.id((std::string("automata.") + what + ":" + tag).c_str()); Rwidget_is_valid(found)) Rlabel_set_text(found, text.c_str());
                };
                set("stamina.name", stamina_name(cells));
                set("stamina.means", stamina_means(kEnergies[cells - 1], look.step_cost));
                const auto whole = dollars(kEnergies[cells - 1]);
                set("stamina.usd", whole.substr(0, whole.size() - 3));
                if (const auto cell = app.id(("automata.stamina.cell:" + tag).c_str()); Rwidget_is_valid(cell)) Rwidget_invalidate(cell);
                // (written once the hand rests: writing redraws the pane, and that would take the edge from the hand)
                app.stamina_pending_ = tag;
                app.stamina_changed_ = std::chrono::steady_clock::now();
            }, this);
            const auto sum = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(sum, 1);
            Rslot_set_valign(sum, R_VALIGN_CENTER);
            const auto whole = dollars(kEnergies[look.cells - 1]);
            // (one line whatever it grows to: a wrapped label keeps the width it first had)
            const auto usd = label(sum, whole.substr(0, whole.size() - 3), 15, nullptr, false);
            Rwidget_set_name(usd, tag("stamina.usd").c_str());
            Rlabel_set_font(usd, Rfont_get_monospace());
            Rslot_set_halign(usd, R_HALIGN_RIGHT);
            Rslot_set_halign(label(sum, "a day at most", 11.5f, "muted"), R_HALIGN_RIGHT);
            if (kEnergies[look.cells - 1] > settings.day_limit_usd) label(box, "The home gives " + dollars(settings.day_limit_usd) + " a day to all of them together (the mark on the cell): it rests when that is spent, whatever its own stamina.", 12, "muted");
        }
        const auto last = who.value("last_beat", std::int64_t{0}), next = who.value("next_beat", std::int64_t{0});
        // (what it has spent is said by the cell under its name)
        std::string heart = last > 0 ? "Heart beat " + (now - last < 60 ? std::string("just now") : ago(last, now) + " ago") : std::string("Its heart has not beaten yet");
        if (!asleep && settings.on && last > 0 && next > 0) heart += " · next " + until(next);
        if (last == 0 && !who.value("born", "").empty()) heart += " · born " + who.value("born", "");
        if (const int free_wakes = who.value("skipped_today", 0); free_wakes > 0) heart += " · " + std::to_string(free_wakes) + (free_wakes == 1 ? " wake cost nothing" : " wakes cost nothing");
        label(box, heart, 12, "muted");
        const auto foot = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(foot, 8);
        Rslot_set_fill(Rwidget_add_child(foot, Rwidget_create(R_WIDGET_SPACER)), 1);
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
        // Its mind: its own harness, model and effort. Until its person chooses, the workspace's default.
        {
            const auto minds = Rwidget_add_child(box, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(minds, 10);
            Rslot_set_padding(minds, 0, 6, 0, 4);
            automata_minds_harness_[slug].clear();   // (the card is made again each time: so are its lines)
            fill_minds(minds, slug, {who.value("harness", "claude"), who.value("model", ""), who.value("effort", ""), who.value("beat_model", ""), who.value("beat_effort", "")}, who.value("own_mind", false));
        }
        // Where it works: the safeguard, which only its person moves.
        {
            const std::string key = "sandbox:" + slug;
            const bool made = automata_minds_.count(key) != 0;
            auto& mind = automata_minds_[key];
            mind.bars = false;
            mind.values = {"open", "fenced", "sealed"};
            mind.buttons.clear();
            if (!made) mind.hover.assign(3, RSpring{});
            const auto walls = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(walls, 8);
            if (const auto sign = icon_texture("lock"); sign != R_INVALID_ID) {
                const auto lock = Rwidget_add_child(walls, Rwidget_create(R_WIDGET_IMAGE));
                Rimage_set_texture(lock, sign);
                Rimage_set_tint_text(lock, R_TRUE);
                Rwidget_set_size(lock, 15.0f, 15.0f);
                Rwidget_set_opacity(lock, 0.75f);
                Rwidget_set_hit_testable(lock, R_FALSE);
                Rwidget_set_accessible_hidden(lock, R_TRUE);
                Rslot_set_valign(lock, R_VALIGN_CENTER);
            }
            const auto stack = Rwidget_add_child(walls, Rwidget_create(R_WIDGET_OVERLAY));
            Rwidget_set_size(stack, -1.0f, 30.0f);
            Rslot_set_fill(stack, 1);
            mind.thumb = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_CUSTOM));
            Rwidget_set_name(mind.thumb, ("automata.mind.thumb:" + key).c_str());
            Rwidget_set_hit_testable(mind.thumb, R_FALSE);
            Rwidget_set_accessible_hidden(mind.thumb, R_TRUE);
            Rcustom_set_paint_callback(mind.thumb, &App::paint_mind_switch, this);
            const auto parts = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(parts, 0);
            const char* const words[] = {"Open", "Fenced", "Sealed"};
            const char* const means[] = {"As you, on your machine: it can reach what you can", "On your machine, behind a fence: it changes its own worktree and nothing else, and your keys and tokens are not there",
                                         "In a container made from the workspace's image: it sees the workspace and its worktree, and nothing else of your machine"};
            for (int i = 0; i < 3; ++i) {
                const auto one = Rwidget_add_child(parts, controls::button(words[i], controls::Button::Flat));
                Rslot_set_fill(one, 1);
                Rwidget_set_size(one, -1.0f, 30.0f);
                Rwidget_set_metric(one, R_METRIC_FONT_SIZE, 12.5f);
                Rwidget_set_metric(one, R_METRIC_PADDING_X, 0.0f);
                for (const auto role : {R_COLOR_CONTROL, R_COLOR_CONTROL_HOVERED, R_COLOR_CONTROL_PRESSED, R_COLOR_CONTROL_BORDER}) Rwidget_set_color(one, role, 0, 0, 0, 0);
                Rwidget_set_name(one, ("automata.walls:" + slug + "\n" + called + "\n" + std::to_string(i)).c_str());
                Rwidget_set_accessible_name(one, (called + " works " + (i == 0 ? "in the open" : i == 1 ? "fenced" : "sealed")).c_str());
                Rwidget_set_tooltip(one, means[i]);
                Rbutton_set_clicked_callback(one, [](Rid button, void* user) {
                    auto& app = *static_cast<App*>(user);
                    const std::string tag = std::string(Rwidget_get_name(button)).substr(std::string("automata.walls:").size());
                    const auto first = tag.find('\n'), second = tag.rfind('\n');
                    if (first == std::string::npos || second == first) return;
                    const std::string slug = tag.substr(0, first), name = tag.substr(first + 1, second - first - 1);
                    const int index = std::clamp(std::atoi(tag.substr(second + 1).c_str()), 0, 2);
                    app.choose_mind("sandbox:" + slug, index);
                    try {
                        Automata(app.workspace_.root()).set_sandbox(slug, index == 0 ? "open" : index == 1 ? "fenced" : "sealed");
                        app.set_status(index == 0 ? name + " works in the open from its next turn: it can reach what you can"
                                     : index == 1 ? name + " is fenced from its next turn: its worktree and nothing else" : name + " is sealed in a container from its next turn");
                    } catch (const std::exception& failed) {
                        app.set_status(std::string("Could not write its file: ") + failed.what());
                    }
                }, this);
                mind.buttons.push_back(one);
            }
            const std::string asked = who.value("sandbox", "fenced");
            const int index = asked == "open" ? 0 : asked == "sealed" ? 2 : 1;
            if (!made) mind.chosen = -2;
            // (a card made again keeps its thumb where it was, still on its way)
            mind.chosen = made ? mind.chosen : index;
            choose_mind(key, index);
            if (const auto note = who.value("sandbox_note", ""); !note.empty()) Rwidget_set_color_role(label(box, note, 12, "muted"), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        }
        }
        // What you two said, and the line where you speak to it.
        if (tab == "talk") {
            const auto said = who.contains("talk") ? who["talk"] : nlohmann::json::array();
            // What it needs of its person is said here too, with what can be done about it: never only a badge.
            section(whole_card, "IT NEEDS YOU", false, "What only you can decide or do.");
            int waits = 0;
            for (const auto& item : automata.items()) waits += item.who == slug && item.state == "ready";
            if (waits > 0) {
                const auto go = Rwidget_add_child(whole_card, controls::button("", controls::Button::Flat));
                moving_face(go, "automata.talk.review", "pull-request", std::to_string(waits) + (waits == 1 ? " change of its waits for you: merge it or close it under Review" : " changes of its wait for you: merge or close them under Review"), 15.0f);
                Rwidget_set_name(go, "automata.talk.review");
                Rslot_set_halign(go, R_HALIGN_LEFT);
                Rwidget_set_tooltip(go, "Open Review: each of its pull requests, with Squash and merge and Close. While they wait it takes fewer new steps, or none");
                Rbutton_set_clicked_callback(go, [](Rid, void* user) {
                    auto& app = *static_cast<App*>(user);
                    app.automata_tab_ = "review";
                    app.automata_shown_.clear();
                    Rwindow_request_redraw(app.window_);
                }, this);
            }
            if (said.empty()) label(whole_card, "Nothing said yet. It hears you at once, and answers.", 12, "muted");
            fill_automaton_talk(whole_card, said, called, who.value("hearing", false), 8);
            Rslot_set_fill(Rwidget_add_child(whole_card, Rwidget_create(R_WIDGET_SPACER)), 1);   // (the line where the person speaks is at the foot of the pane)
            if (state["working"].is_object() && state["working"].value("who", "") == slug) {
                // What it is doing as it does it: filled when the pane is drawn, and every second after.
                const auto strip = Rwidget_add_child(whole_card, Rwidget_create(R_WIDGET_VBOX));
                Rwidget_set_name(strip, "automata.now");
                Rwidget_set_accessible_name(strip, "What it is doing now");
            }
            automaton_say_input(whole_card, slug, called);
        }
    }

    if (automata_one_.empty() && !all.empty()) {
        // Ideas: what the person would like done, left for whoever it fits. One line each; whoever takes one is named on it.
        const auto head = label(list, "IDEAS FOR WHOEVER FITS", 12, "section", false);
        Rslot_set_padding(head, 0, 10, 0, 0);
        Rwidget_set_tooltip(head, "Leave what you would like done here. At its heartbeat each one sees what is not taken, and takes one when it fits its purpose");
        for (const auto& idea : state["ideas"]) {
            const std::string text = idea.value("text", ""), taken = idea.value("taken", ""), proposed = idea.value("proposed", "");
            const auto row = Rwidget_add_child(list, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 8);
            const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(words, 1);
            Rslot_set_fill(words, 1);
            Rslot_set_valign(words, R_VALIGN_CENTER);
            label(words, text, 13);
            const auto state_line = label(words, !proposed.empty() ? proposed + " proposes it · it is made only with your yes" : taken.empty() ? "not taken yet" : "taken by " + taken, 11.5f, "muted");
            if (!proposed.empty()) Rwidget_set_color_role(state_line, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
            else if (!taken.empty()) Rwidget_set_color_role(state_line, R_COLOR_TEXT, R_COLOR_SUCCESS, 0.9f);
            if (!proposed.empty()) {
                const auto yes = Rwidget_add_child(row, controls::button("", controls::Button::Flat));
                moving_face(yes, "automata.idea.yes:" + text, "keep", "", 14.0f);
                Rwidget_set_size(yes, 26.0f, 26.0f);
                Rwidget_set_metric(yes, R_METRIC_CORNER_RADIUS, 13.0f);
                Rwidget_set_metric(yes, R_METRIC_PADDING_X, 0.0f);
                Rslot_set_valign(yes, R_VALIGN_CENTER);
                Rwidget_set_name(yes, ("automata.idea.yes:" + text).c_str());
                Rwidget_set_accessible_name(yes, ("Say yes: " + proposed + " makes it").c_str());
                Rwidget_set_tooltip(yes, ("Yes: " + proposed + " makes it, as a step that ends as a pull request").c_str());
                Rbutton_set_clicked_callback(yes, [](Rid button, void* user) {
                    auto& app = *static_cast<App*>(user);
                    const std::string text = std::string(Rwidget_get_name(button)).substr(std::string("automata.idea.yes:").size());
                    app.encore_pending_.push_back([&app, text] {
                        try { Automata(app.workspace_.root()).accept_idea(text); app.set_status("Yes · it is told within seconds"); } catch (const std::exception&) {}
                        app.automata_shown_.clear();
                    });
                    Rwindow_request_redraw(app.window_);
                }, this);
            }
            const auto drop = Rwidget_add_child(row, controls::button("", controls::Button::Flat));
            moving_face(drop, "automata.idea.drop:" + text, "close", "", 12.0f);
            Rwidget_set_size(drop, 26.0f, 26.0f);
            Rwidget_set_metric(drop, R_METRIC_CORNER_RADIUS, 13.0f);
            Rwidget_set_metric(drop, R_METRIC_PADDING_X, 0.0f);
            Rslot_set_valign(drop, R_VALIGN_CENTER);
            Rwidget_set_name(drop, ("automata.idea.drop:" + text).c_str());
            Rwidget_set_accessible_name(drop, !proposed.empty() ? "Say no" : "Take this idea away");
            Rwidget_set_tooltip(drop, !proposed.empty() ? "No: it is not made" : "Take this idea away");
            Rbutton_set_clicked_callback(drop, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string text = std::string(Rwidget_get_name(button)).substr(std::string("automata.idea.drop:").size());
                app.encore_pending_.push_back([&app, text] {
                    try { Automata(app.workspace_.root()).drop_idea(text); } catch (const std::exception&) {}
                    app.automata_shown_.clear();
                });
                Rwindow_request_redraw(app.window_);
            }, this);
        }
        const auto capsule = Rwidget_add_child(list, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_color_role(capsule, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
        Rborder_set_outline_role(capsule, 1, R_COLOR_CONTROL_BORDER, 0.6f);
        Rborder_set_corner_radius(capsule, 18, 18, 18, 18);
        Rborder_set_padding(capsule, 14, 2, 10, 2);
        const auto idea = Rwidget_add_child(capsule, Rwidget_create(R_WIDGET_TEXT_INPUT));
        Rwidget_set_class(idea, "captain-ask");
        Rwidget_set_size(idea, -1.0f, 32.0f);
        Rwidget_set_name(idea, "automata.idea");
        Rtext_input_set_placeholder(idea, "Leave an idea: one line, Enter keeps it…");
        Rwidget_set_accessible_name(idea, "Leave an idea for whoever it fits");
        Rwidget_set_tooltip(idea, "Something you would like done here. Whoever it fits takes it at its heartbeat, as a step that ends as a pull request");
        if (!automata_idea_draft_.empty()) Rtext_input_set_text(idea, automata_idea_draft_.c_str());
        Rtext_input_set_changed_callback(idea, [](Rid, const char* text, void* user) {
            auto& app = *static_cast<App*>(user);
            app.automata_idea_draft_ = text ? text : "";
            app.automata_say_at_ = static_cast<std::int64_t>(std::time(nullptr));   // (the pane is not drawn again under their hands)
        }, this);
        Rtext_input_set_committed_callback(idea, [](Rid input, const char* text, void* user) {
            auto& app = *static_cast<App*>(user);
            const std::string words = text ? text : "";
            Rtext_input_set_text(input, "");
            app.automata_idea_draft_.clear();
            app.automata_say_at_ = 0;
            app.encore_pending_.push_back([&app, words] {
                try {
                    Automata(app.workspace_.root()).add_idea(words);
                    app.set_status("Kept · whoever it fits takes it at its heartbeat");
                } catch (const std::exception& failed) {
                    app.set_status(failed.what());
                }
                app.automata_shown_.clear();
            });
            Rwindow_request_redraw(app.window_);
        }, this);
        // What was decided here: the last of what the person merged and closed, with their reasons. Everyone reads it.
        if (state["decisions"].is_array() && !state["decisions"].empty()) {
            const auto decided = label(list, "WHAT YOU DECIDED HERE", 12, "section", false);
            Rslot_set_padding(decided, 0, 10, 0, 0);
            Rwidget_set_tooltip(decided, "What you merged and closed, and why when you said. Every one reads it before it chooses its work, and the Captain before it says what you would do");
            int shown = 0;
            for (auto line = state["decisions"].rbegin(); line != state["decisions"].rend() && shown < 5; ++line, ++shown) {
                const std::string text = line->get<std::string>();
                const auto cut = text.find(" · ");
                const auto row = Rwidget_add_child(list, Rwidget_create(R_WIDGET_HBOX));
                Rpanel_set_spacing(row, 10);
                const auto when = label(row, cut == std::string::npos || cut < 5 ? std::string() : text.substr(5, cut - 5), 11.5f, "muted", false);
                Rwidget_set_min_size(when, 40, 0);
                Rlabel_set_font(when, Rfont_get_monospace());
                Rslot_set_padding(when, 0, 2, 0, 0);
                Rslot_set_fill(label(row, cut == std::string::npos ? text : text.substr(cut + 4), 12.5f, "muted"), 1);
            }
        }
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
    who.energy_usd = place_energy();
    return form_of(who, automaton_skills_);
}

// The newest of what the person and one of them said, the person's words dimmer, and a line while it
// has not answered yet.
void App::show_automaton_now(Rid box, const nlohmann::json& working, const std::string& slug, std::int64_t now) {
    if (!Rwidget_is_valid(box)) return;
    const bool has = working.is_object() && !slug.empty() && working.value("who", "") == slug && working.contains("live") && working["live"].is_object();
    if (!has) {
        if (Rwidget_get_child_count(box) > 0) Rwidget_clear_children(box);
        Rwidget_set_visibility(box, R_COLLAPSED);
        automata_now_shown_.erase(box);
        return;
    }
    const auto& live = working["live"];
    const auto since = live.value("since", now);
    const auto seconds = std::max<std::int64_t>(0, now - since);
    const std::string lasted = seconds < 60 ? std::to_string(seconds / 5 * 5) + "s" : std::to_string(seconds / 60) + "m " + std::to_string(seconds % 60 / 10 * 10) + "s";
    const std::string shown = live.dump() + "|" + lasted;
    if (auto it = automata_now_shown_.find(box); it != automata_now_shown_.end() && it->second == shown && Rwidget_get_child_count(box) > 0) return;
    automata_now_shown_[box] = shown;
    const bool first = Rwidget_get_child_count(box) == 0;
    Rwidget_clear_children(box);
    Rwidget_set_visibility(box, R_VISIBLE);

    const auto card = Rwidget_add_child(box, Rwidget_create(R_WIDGET_BORDER));
    Rwidget_set_color_role(card, R_COLOR_PANEL, R_COLOR_ACCENT, 0.07f);
    Rborder_set_outline_role(card, 1, R_COLOR_ACCENT, 0.32f);
    Rborder_set_corner_radius(card, 12, 12, 12, 12);
    Rborder_set_padding(card, 12, 10, 12, 8);
    Rslot_set_padding(card, 0, 0, 0, 10);
    const auto rows = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(rows, 6);

    // Its heart, beating, and how long and how much this turn has taken.
    const auto head = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(head, 8);
    const auto heart = Rwidget_add_child(head, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(heart, 18.0f, 18.0f);
    Rwidget_set_hit_testable(heart, R_FALSE);
    Rslot_set_valign(heart, R_VALIGN_CENTER);
    Rwidget_set_user_handle(heart, this);
    Rcustom_set_paint_callback(heart, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        paint_heart_mark(widget, painter, width, height, app.scene_view(widget), true);
    }, this);
    const std::string kind = working.value("kind", "");
    const auto word = label(head, kind == "beat" ? "NOW · HEARTBEAT" : kind == "talk" ? "NOW · ANSWERING YOU" : kind == "mend" ? "NOW · BRINGING IT UP TO DATE" : kind == "answer" ? "NOW · ANSWERING A REVIEW"
                                  : kind == "check" ? "NOW · STELLAR CHECKS IT" : kind == "read" ? "NOW · A SECOND READER" : kind == "judge" ? "NOW · THE CAPTAIN READS IT" : kind == "learn" ? "NOW · GOING OVER WHAT IT LEARNED" : "NOW · A STEP", 11, "section", false);
    Rwidget_set_color_role(word, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    Rslot_set_valign(word, R_VALIGN_CENTER);
    Rslot_set_fill(Rwidget_add_child(head, Rwidget_create(R_WIDGET_SPACER)), 1);
    const double cost = live.value("cost_usd", 0.0), cap = live.value("cap_usd", 0.0);
    std::string meta = lasted;
    if (cost > 0.0) meta += " · " + dollars(cost) + (cap > 0.0 ? " of " + dollars(cap) : "");
    const auto spent = label(head, meta, 12, "muted", false);
    Rslot_set_valign(spent, R_VALIGN_CENTER);
    Rwidget_set_tooltip(spent, cap > 0.0 ? "How long this turn has run, and what it has spent of the most one such turn may" : "How long this turn has run");
    // The whole turn, as it happens: the corners open its sheet, and so does a press anywhere on the strip.
    const std::string turn = slug + "\n" + working.value("name", "") + "\n" + live.value("log", "") + "\n" + working.value("thread", "");
    const auto open_turn = [](App& app, const std::string& tag) {
        const auto a = tag.find('\n'), b = tag.find('\n', a + 1), c = tag.find('\n', b + 1);
        app.encore_pending_.push_back([&app, slug = tag.substr(0, a), name = tag.substr(a + 1, b - a - 1), log = tag.substr(b + 1, c - b - 1), thread = tag.substr(c + 1)] {
            app.open_turn_sheet(slug, name, log, thread);
        });
    };
    const auto whole = Rwidget_add_child(head, controls::button("", controls::Button::Flat));
    Rwidget_set_size(whole, 28.0f, 28.0f);
    Rwidget_set_metric(whole, R_METRIC_CORNER_RADIUS, 9.0f);
    Rwidget_set_metric(whole, R_METRIC_PADDING_X, 0.0f);
    Rslot_set_valign(whole, R_VALIGN_CENTER);
    const std::string face = "automata.now.open:" + std::to_string(static_cast<unsigned long long>(box));
    Rwidget_set_name(whole, ("automata.now.open:" + turn).c_str());
    Rwidget_set_tooltip(whole, "The whole turn, as it happens: every step, what came of it, what it spent");
    Rwidget_set_accessible_name(whole, "Open the whole turn, live");
    moving_icons_.erase(face);
    moving_face(whole, face, "expand", "", 15.0f);
    static const auto pressed = open_turn;
    Rbutton_set_clicked_callback(whole, [](Rid button, void* user) {
        pressed(*static_cast<App*>(user), std::string(Rwidget_get_name(button)).substr(std::string("automata.now.open:").size()));
    }, this);
    Rwidget_set_name(card, ("automata.now.card:" + turn).c_str());
    Rwidget_set_event_callback(card, [](Rid widget, const REvent* event, void* user) -> int {
        if (event->type != R_EVENT_MOUSE_DOWN) return R_FALSE;
        pressed(*static_cast<App*>(user), std::string(Rwidget_get_name(widget)).substr(std::string("automata.now.card:").size()));
        return R_TRUE;
    }, this);

    const auto line = label(rows, live.value("line", ""), 13);
    Rwidget_set_accessible_name(line, ("Now: " + live.value("line", "")).c_str());
    // What it thinks, or what it is saying: the end of it, as it comes.
    const std::string thought = live.value("thought", ""), saying = live.value("saying", "");
    if (const std::string words = !thought.empty() ? thought : saying; !words.empty()) {
        const auto row = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 8);
        const auto bar = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_outline(bar, 0, 0, 0, 0, 0);
        Rborder_set_corner_radius(bar, 1, 1, 1, 1);
        Rwidget_set_size(bar, 2.0f, -1.0f);
        Rwidget_set_color_role(bar, R_COLOR_PANEL, R_COLOR_ACCENT, 0.5f);
        const auto said = label(row, (thought.empty() ? "It says: " : "It thinks: ") + (thought.empty() ? saying : thought), 12, "muted");
        Rslot_set_fill(said, 1);
    }
    if (first && Raccessibility_get_reduce_motion() == 0) Rwidget_play_transition(card, R_TRANSITION_FADE, 0.0f);
}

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
        // (read as Markdown, both sides: what is between backticks is code, and a list is a list)
        const auto words = label(row, text, 13, you ? "muted" : nullptr);
        Rlabel_set_markdown(words, R_TRUE);
        Rslot_set_fill(words, 1);
    }
    if (hearing) {
        const auto wait = label(box, name + " is reading what you said…", 12, "muted");
        Rwidget_set_color_role(wait, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    }
}

// The line where the person speaks to one of them. Enter sends it: it answers at once, awake or not.
Rid App::automaton_say_input(Rid parent, const std::string& slug, const std::string& name) {
    const bool talking = live_on_ && live_to_ == slug;
    // One capsule, as a composer: the words, the talk aloud, and the microphone as its round end.
    const auto capsule = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_BORDER));
    // The field's own ground by its role, never a colour read once: a colour read when the pane was drawn stays
    // as it was when the theme changes, and left this capsule white after going from light to dark.
    Rwidget_set_color_role(capsule, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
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
    automaton_chat_ = true;   // it opens on the talk with it: who it is and its files are a press away
    automaton_form_base_ = "\x01";   // nothing taken yet: the fields are filled at the first refresh
    automaton_text_base_.clear();
    automaton_text_of_.clear();
    automaton_skills_shown_.clear();
    automaton_beats_shown_.clear();
    automaton_status_shown_.clear();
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

// Its stamina in its place: the cell of the pane's "Its own" tab, here a field of the form (Save writes it).
double App::place_energy() const {
    const auto found = stamina_.find("/place");
    return kEnergies[std::clamp(found == stamina_.end() ? 1 : found->second.cells, 1, 12) - 1];
}

void App::place_stamina(double energy, bool set) {
    const auto row = id("automaton.stamina");
    if (!Rwidget_is_valid(row)) return;
    auto& look = stamina_["/place"];
    const auto words_of = [this, &look] {
        Rlabel_set_text(id("automaton.stamina.name"), stamina_name(look.cells));
        Rlabel_set_text(id("automaton.stamina.means"), stamina_means(kEnergies[look.cells - 1], look.step_cost).c_str());
        const auto whole = dollars(kEnergies[look.cells - 1]);
        Rlabel_set_text(id("automaton.stamina.usd"), whole.substr(0, whole.size() - 3).c_str());
        Rwidget_invalidate(id("automaton.stamina.cell"));
    };
    if (Rwidget_get_child_count(row) == 0) {
        look.cells = nearest(kEnergies, energy) + 1;
        look.setter = true;
        const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(words, 1);
        Rwidget_set_size(words, 215.0f, -1.0f);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        const auto name = Rwidget_add_child(words, Rlabel_create(""));
        Rlabel_set_text_size(name, 16);
        Rwidget_set_name(name, "automaton.stamina.name");
        const auto means = Rwidget_add_child(words, Rlabel_create(""));
        Rlabel_set_text_size(means, 12);
        Rwidget_set_class(means, "muted");
        Rlabel_set_ellipsis(means, R_TRUE);
        Rwidget_set_name(means, "automaton.stamina.means");
        const auto over = Rwidget_add_child(row, Rwidget_create(R_WIDGET_OVERLAY));
        Rslot_set_fill(over, 1);
        Rslot_set_valign(over, R_VALIGN_CENTER);
        Rwidget_set_size(over, -1.0f, 42.0f);
        const auto cell = Rwidget_add_child(over, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_hit_testable(cell, R_FALSE);
        Rwidget_set_accessible_hidden(cell, R_TRUE);
        Rwidget_set_name(cell, "automaton.stamina.cell");
        Rcustom_set_paint_callback(cell, [](Rid widget, RPainter* painter, float width, float height, void* user) {
            paint_stamina(widget, painter, width, height, *static_cast<const Stamina*>(user));
        }, &look);
        const auto slider = Rwidget_add_child(over, Rwidget_create(R_WIDGET_SLIDER));
        Rslider_set_range(slider, 1.0f, 12.0f);
        Rslider_set_step(slider, 1.0f);
        Rslider_set_value(slider, static_cast<float>(look.cells));
        Rwidget_set_opacity(slider, 0.0f);
        Rwidget_set_name(slider, "automaton.energy");
        Rwidget_set_tooltip(slider, "Its stamina: how much of a day it has in it. Drag, or use the arrow keys; Save keeps it");
        Rwidget_set_accessible_name(slider, "Its stamina for a day");
        Rslider_set_changed_callback(slider, [](Rid, float value, void* user) {
            auto& app = *static_cast<App*>(user);
            auto& look = app.stamina_["/place"];
            const int cells = std::clamp(static_cast<int>(std::lround(value)), 1, 12);
            if (cells == look.cells) return;
            look.cells = cells;
            app.place_stamina(0.0, false);
        }, this);
        const auto sum = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(sum, 1);
        Rslot_set_valign(sum, R_VALIGN_CENTER);
        const auto usd = Rwidget_add_child(sum, Rlabel_create(""));
        Rlabel_set_text_size(usd, 15);
        Rlabel_set_wrap(usd, R_FALSE);
        Rlabel_set_font(usd, Rfont_get_monospace());
        Rwidget_set_name(usd, "automaton.stamina.usd");
        Rslot_set_halign(usd, R_HALIGN_RIGHT);
        const auto most = Rwidget_add_child(sum, Rlabel_create("a day at most"));
        Rlabel_set_text_size(most, 11.5f);
        Rwidget_set_class(most, "muted");
        Rslot_set_halign(most, R_HALIGN_RIGHT);
        set = true;
    }
    if (set) {
        look.cells = nearest(kEnergies, energy) + 1;
        look.spent = 0.0f;
        Automata automata(workspace_.root());
        automata.load();
        const auto& settings = automata.settings();
        look.home_cells = 0;
        for (const double amount : kEnergies) if (amount <= settings.day_limit_usd) ++look.home_cells;
        Rslider_set_value(id("automaton.energy"), static_cast<float>(look.cells));
    }
    words_of();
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
            automaton_missed_.clear();
            if (one.contains("missed") && one["missed"].is_object())
                for (const auto& [skill, times] : one["missed"].items()) if (times.is_number_integer()) automaton_missed_[skill] = times.get<int>();
            show_automaton_now(id("automaton.now"), state["working"], who.slug, now);
            // What you two said, and the line where you speak to it.
            // (the whole of it, not the last few lines the pane shows)
            auto said = nlohmann::json::array();
            for (const auto& line : automata.talk_lines(who.slug, 200)) said.push_back({{"at", line.at}, {"you", line.you}, {"text", line.text}});
            const auto shown = who.slug + said.dump() + (one.value("hearing", false) ? "h" : "");
            if (shown == automaton_talk_shown_ || now - automata_say_at_ < 8) continue;
            const bool first = automaton_talk_shown_.empty();
            automaton_talk_shown_ = shown;
            const auto box = id("automaton.chat");
            Rwidget_clear_children(box);
            if (said.empty()) label(box, "Nothing said yet. Say something to " + who.name + ": it answers at once, awake or not.", 13, "muted");
            fill_automaton_talk(box, said, who.name, one.value("hearing", false), 200);
            const auto say = id("automaton.chat.say");
            if (first || Rwidget_get_child_count(say) == 0) {   // (the line where the person writes is not made again under their hands)
                Rwidget_clear_children(say);
                automaton_say_input(say, who.slug, who.name);
            }
            Rscroll_box_scroll_to_end(id("automaton.chat.scroll"));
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
    }
    if (const std::string shown = who.slug + "\n" + doing; shown != automaton_status_shown_) {
        automaton_status_shown_ = shown;
        std::string word = doing == "tired" ? "out of energy" : doing.empty() ? "resting" : doing;
        std::transform(word.begin(), word.end(), word.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        const auto box = id("automaton.status");
        Rwidget_clear_children(box);
        automaton_status_pill(box, doing, word);
    }

    // The fields follow the file while the person has not changed them.
    place_stamina(who.energy_usd, false);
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
        place_stamina(who.energy_usd, true);
    }
    refresh_automaton_faces();

    // Its skills: the ones it has, each with its sign; a plus that opens the picker; and, dashed, what it said
    // twice or more it would have used and was not given.
    std::string key;
    for (const auto& skill : automaton_skills_) key += skill + ",";
    key += "|";
    for (const auto& [skill, times] : automaton_missed_) if (times >= 2 && !automaton_skills_.count(skill)) key += skill + ":" + std::to_string(times) + ",";
    if (key != automaton_skills_shown_) {
        automaton_skills_shown_ = key;
        const auto box = id("automaton.skills");
        Rwidget_clear_children(box);
        const auto wrap = Rwidget_add_child(box, Rwidget_create(R_WIDGET_WRAP_BOX));
        Rpanel_set_spacing(wrap, 8);
        for (const auto& skill : automaton_skills_) automaton_skill_chip(wrap, skill, true);
        const auto plus = Rwidget_add_child(wrap, controls::button("", controls::Button::Flat));
        Rwidget_set_size(plus, automaton_skills_.empty() ? -1.0f : 30.0f, 30.0f);
        Rwidget_set_metric(plus, R_METRIC_CORNER_RADIUS, 15.0f);
        if (!automaton_skills_.empty()) Rwidget_set_metric(plus, R_METRIC_PADDING_X, 0.0f);
        Rwidget_set_name(plus, "automaton.skill.add");
        Rwidget_set_tooltip(plus, "Give it a skill: from this workspace, an insignia, or this machine");
        Rwidget_set_accessible_name(plus, "Give it a skill");
        moving_icons_.erase("automaton.skill.add");
        moving_face(plus, "automaton.skill.add", "plus", automaton_skills_.empty() ? "Give it a skill" : "", 15.0f);
        Rbutton_set_clicked_callback(plus, [](Rid, void* user) {
            auto& app = *static_cast<App*>(user);
            app.encore_pending_.push_back([&app] { app.open_automaton_skills(); });
        }, this);
        for (const auto& [skill, times] : automaton_missed_) if (times >= 2 && !automaton_skills_.count(skill)) automaton_skill_chip(wrap, skill, false);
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
            Rwidget_set_tooltip(open, "Read this turn: everything it did, in order, and what came of each step");
            Rslot_set_valign(open, R_VALIGN_TOP);
            Rbutton_set_clicked_callback(open, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string thread = std::string(Rwidget_get_name(button)).substr(std::string("automaton.turn:").size());
                if (app.lead_process_->running() || app.wiki_process_->running()) {
                    app.set_status("A chat is working · open the turn when it ends");
                    return;
                }
                // The turn as it happened, when it was kept so; an older one opens as its chat.
                std::error_code error;
                if (std::filesystem::exists(automaton_turn_file(app.workspace_.root() / ".stellar" / "automata", thread), error)) {
                    app.encore_pending_.push_back([&app, thread] {
                        std::string name;
                        for (const auto& one : Automata(app.workspace_.root()).automatons()) if (one.slug == app.automaton_slug_) name = one.name;
                        app.open_turn_sheet(app.automaton_slug_, name, {}, thread);
                    });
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
        controls::primary_live(id("automaton.form.save"), form_dirty);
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
    set("automaton.file.note", automaton_chat_ ? (text_dirty ? "A text is not saved" : "") : text_dirty ? "Not saved" : std::string(kAutomatonFiles[automaton_file_]));
    // (the bar is the tabs': the whole path and what a change does are said on Save text)
    Rwidget_set_tooltip(id("automaton.file.save"), ("Save text: write it to .stellar/automata/" + of + (automaton_file_ == 0 ? "" : " · it is its own file, and it is told when you change it")).c_str());
    static int tab_was = -2;
    const int tab = automaton_chat_ ? -1 : automaton_file_;
    if (tab_was != tab) {
        const bool moved = tab_was != -2 && (tab_was == -1) != (tab == -1);
        tab_was = tab;
        if (active_view(id("automaton.tabs")) != tab + 1) set_active_view(id("automaton.tabs"), tab + 1);
        Rwidget_set_visibility(id("automaton.chat.box"), automaton_chat_ ? R_VISIBLE : R_COLLAPSED);
        Rwidget_set_visibility(id("automaton.text.box"), automaton_chat_ ? R_COLLAPSED : R_VISIBLE);
        Rwidget_set_visibility(id("automaton.file.save"), automaton_chat_ ? R_COLLAPSED : R_VISIBLE);
        if (moved && Raccessibility_get_reduce_motion() == 0) Rwidget_play_transition(id(automaton_chat_ ? "automaton.chat.box" : "automaton.text.box"), R_TRANSITION_FADE, 0.0f);
    }
}

} // namespace stellar
