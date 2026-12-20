#include "milestone.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <fstream>
#include <sstream>

namespace stellar {
namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

constexpr size_t decisions_kept = 500;

std::string slurp(const fs::path& file, std::uintmax_t most) {
    std::error_code error;
    if (!fs::is_regular_file(file, error) || fs::file_size(file, error) > most) return {};
    std::ifstream in(file, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

// Writes beside the file and moves it into place, so a half-written log is never read.
std::string put_file(const fs::path& file, const std::string& content) {
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    if (error) return "The folder " + file.parent_path().string() + " could not be made: " + error.message();
    auto part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out << content;
        out.flush();
        if (!out) return "The file " + file.string() + " could not be written";
    }
    fs::rename(part, file, error);
    if (error) {
        fs::remove(part, error);
        return "The file " + file.string() + " could not be written";
    }
    return {};
}

std::string text_of(const json& object, const char* key) {
    const auto at = object.find(key);
    return at != object.end() && at->is_string() ? at->get<std::string>() : std::string();
}

const char* verdict_word(int verdict) {
    return verdict >= 3 ? "there" : verdict == 2 ? "close" : verdict == 1 ? "prototype" : "";
}

struct Gate { std::string words; bool done; std::string move; };

Milestone milestone(const char* id, const char* name, const char* why, const std::vector<Gate>& gates) {
    Milestone out;
    out.id = id;
    out.name = name;
    out.why = why;
    for (const auto& gate : gates) {
        out.items.push_back({gate.words, gate.done});
        if (!gate.done && out.move.empty()) out.move = gate.move;
    }
    return out;
}

} // namespace

std::vector<Milestone> game_milestones(const GameFacts& facts) {
    std::vector<Milestone> out;

    out.push_back(milestone("plays", "It plays", "Until one command starts the game, nobody can play it and nothing else can be judged.", {
        {"One command starts the game", facts.has_run_command, "Ask the crew for one command that starts the game, and to write it in the README"},
    }));

    const bool half = facts.plays > 0 && facts.plays_reached_end * 2 > facts.plays;
    const auto plays_now = facts.plays > 0 ? std::to_string(facts.plays_reached_end) + " of " + std::to_string(facts.plays) + " now" : std::string("no play yet");
    out.push_back(milestone("feels", "It feels good", "A game is its verb: when moving feels right and most plays reach the end, the rest has something to stand on.", {
        {"A playtest has been run", facts.playtests > 0, "/playtest"},
        {"More than half of the plays reach the end (" + plays_now + ")", half,
         facts.plays > 0 ? "Ask the game designer to ease the place where most plays end, then /playtest" : "/playtest"},
        {"The feel dial has been turned", facts.feel_touched, "/juice the verb"},
    }));

    const auto verdict = std::string(verdict_word(facts.look_verdict));
    out.push_back(milestone("looks", "It looks like itself", "A look that was chosen and is held to makes every picture belong to the same game.", {
        {"A look is chosen", facts.look_chosen, "/look directions"},
        {"The look's review says there (" + (verdict.empty() ? std::string("no review yet") : "it says " + verdict + " now") + ")", facts.look_verdict >= 3,
         facts.look_verdict == 0 ? "/look build" : "/look improve"},
    }));

    out.push_back(milestone("sounds", "It sounds like itself", "A moment with no sound reads as a moment that did not happen.", {
        {"The sound map names the game's moments", facts.sound_moments > 0, "Open Sound and name the moments of the game that should be heard"},
        {facts.sound_moments > 0 ? "No moment is silent (" + std::to_string(facts.sound_silent) + " of " + std::to_string(facts.sound_moments) + " silent now)" : std::string("No moment is silent"),
         facts.sound_moments > 0 && facts.sound_silent <= 0, "/score sfx for every silent moment"},
    }));

    out.push_back(milestone("whole", "It is whole", "A stranger needs a way in, a way to stop, to be told how to play, and an end to reach.", {
        {"A start screen", facts.has_start_screen, "Ask the crew for a title screen that waits for the player before the game begins"},
        {"An end", facts.has_end, "Ask the crew for an end: a screen that says the game is over, won or lost, and offers another play"},
        {"A way to pause", facts.has_pause, "Ask the crew for a pause on Escape that stops the game and its sound"},
        {"How to play is told", facts.has_how_to_play, "Ask the crew for a how to play screen that names the keys and the goal"},
    }));

    const auto ready_now = facts.ready_total > 0 ? std::to_string(facts.ready_total - facts.ready_failing) + " of " + std::to_string(facts.ready_total) + " pass now" : std::string("not checked yet");
    out.push_back(milestone("show", "Ready to show", "The last list before someone else plays it: what a stranger meets in the first minute.", {
        {"Every Ready to show check passes (" + ready_now + ")", facts.ready_total > 0 && facts.ready_failing <= 0,
         facts.ready_total > 0 ? "Open Ship and close the first check that fails" : "Open Ship to have the Ready to show list checked"},
    }));

    bool before = true;
    for (auto& one : out) {
        bool closed = true;
        for (const auto& item : one.items) closed = closed && item.done;
        one.reached = before && closed;
        before = one.reached;
    }
    return out;
}

const Milestone* current_milestone(const std::vector<Milestone>& milestones) {
    for (const auto& one : milestones)
        if (!one.reached) return &one;
    return nullptr;
}

int milestones_reached(const std::vector<Milestone>& milestones) {
    int count = 0;
    for (const auto& one : milestones) count += one.reached ? 1 : 0;
    return count;
}

bool feel_dial_touched(const fs::path& root) {
    std::error_code error;
    return fs::exists(root / ".stellar" / "feel-touched", error);
}

std::string mark_feel_touched(const fs::path& root) {
    if (feel_dial_touched(root)) return {};
    return put_file(root / ".stellar" / "feel-touched", "The feel dial was turned.\n");
}

fs::path decisions_log_file(const fs::path& root) { return root / "notes" / "decisions-log.json"; }

std::vector<DecisionEntry> read_decisions_log(const fs::path& root) {
    std::vector<DecisionEntry> out;
    const auto text = slurp(decisions_log_file(root), 8u * 1024u * 1024u);
    if (text.empty()) return out;
    const auto all = json::parse(text, nullptr, false);
    if (!all.is_array()) return out;
    for (const auto& one : all) {
        if (!one.is_object()) continue;
        DecisionEntry entry;
        if (const auto when = one.find("when"); when != one.end() && when->is_number()) entry.when = when->get<long long>();
        entry.question = text_of(one, "question");
        entry.chose = text_of(one, "chose");
        entry.why = text_of(one, "why");
        entry.by = text_of(one, "by");
        out.push_back(std::move(entry));
    }
    if (out.size() > decisions_kept) out.erase(out.begin(), out.end() - static_cast<std::ptrdiff_t>(decisions_kept));
    return out;
}

std::string append_decision(const fs::path& root, const DecisionEntry& entry) {
    if (entry.question.empty() && entry.chose.empty()) return "A decision needs its question or what was chosen";
    // (a log that is there but cannot be read is not written over)
    std::error_code error;
    const auto file = decisions_log_file(root);
    if (fs::exists(file, error)) {
        const auto text = slurp(file, 8u * 1024u * 1024u);
        if (!json::parse(text, nullptr, false).is_array()) return "notes/decisions-log.json is not a list Stellar can read: it was left as it is";
    }
    auto all = read_decisions_log(root);
    all.push_back(entry);
    if (all.back().when <= 0)
        all.back().when = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    if (all.size() > decisions_kept) all.erase(all.begin(), all.end() - static_cast<std::ptrdiff_t>(decisions_kept));
    json out = json::array();
    for (const auto& one : all)
        out.push_back(json{{"when", one.when}, {"question", one.question}, {"chose", one.chose}, {"why", one.why}, {"by", one.by}});
    return put_file(file, out.dump(2, ' ', false, json::error_handler_t::replace) + "\n");
}

} // namespace stellar
