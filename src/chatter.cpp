#include "chatter.hpp"

#include <cstdio>
#include <vector>

namespace stellar {

namespace {

// The crew's words, by the kind of work. Written for Stellar: no line is taken from a film.
const std::vector<std::string>& verbs(ChatterKind kind) {
    static const std::vector<std::string> think = {"Plotting a course", "Weighing trajectories", "Doing orbital mechanics", "Bending light"};
    static const std::vector<std::string> read = {"Surveying the terrain", "Reading the star charts", "Combing the archives", "Studying the landing site"};
    static const std::vector<std::string> search = {"Sweeping the sector", "Scanning the sky", "Listening for signals", "Triangulating"};
    static const std::vector<std::string> edit = {"Fitting a module", "Docking the changes", "Welding the hull", "Trimming the sails"};
    static const std::vector<std::string> run = {"Firing thrusters", "Testing the seals", "Counting down", "Spinning up the drive"};
    static const std::vector<std::string> delegate = {"Launching a probe", "Sending the lander down", "Splitting the crew"};
    static const std::vector<std::string> write = {"Transmitting", "Beaming it home", "Composing the log"};
    switch (kind) {
    case ChatterKind::Read: return read;
    case ChatterKind::Search: return search;
    case ChatterKind::Edit: return edit;
    case ChatterKind::Run: return run;
    case ChatterKind::Delegate: return delegate;
    case ChatterKind::Write: return write;
    case ChatterKind::Think: break;
    }
    return think;
}

const std::vector<std::string>& long_haul() {
    static const std::vector<std::string> words = {"Riding out the time dilation", "Taking the long way around", "Still burning, captain"};
    return words;
}

// A world's own words, while its theme is on. Only for thinking, the state with no literal action
// to contradict.
const std::vector<std::string>* world_words(const std::string& world) {
    static const std::vector<std::string> earth = {"Checking the weather", "Waiting for clear skies"};
    static const std::vector<std::string> miller = {"Riding the swell", "Timing the waves"};
    static const std::vector<std::string> mann = {"Thawing the instruments", "Crossing the ice"};
    static const std::vector<std::string> edmunds = {"Breaking new ground", "Setting up camp"};
    static const std::vector<std::string> gargantua = {"Falling, gracefully", "Skimming the horizon"};
    if (world == "earth") return &earth;
    if (world == "miller") return &miller;
    if (world == "mann") return &mann;
    if (world == "edmunds") return &edmunds;
    if (world == "gargantua") return &gargantua;
    return nullptr;
}

constexpr double hold_seconds = 8.0;
constexpr double long_haul_after = 120.0;

} // namespace

ChatterKind chatter_kind(const std::string& noun) {
    if (noun == "read" || noun == "fetch") return ChatterKind::Read;
    if (noun == "search" || noun == "web search") return ChatterKind::Search;
    if (noun == "edit" || noun == "write") return ChatterKind::Edit;
    if (noun == "command") return ChatterKind::Run;
    if (noun == "delegation") return ChatterKind::Delegate;
    return ChatterKind::Think;
}

std::string chatter_world(int theme_index) {
    switch (theme_index) {
    case 12: case 13: case 14: return "earth";
    case 3: case 8: case 15: return "miller";
    case 4: case 9: case 16: return "mann";
    case 5: case 10: case 17: return "edmunds";
    case 6: case 11: case 18: return "gargantua";
    case 19: case 20: case 21: return "wormhole";
    default: return {};
    }
}

void Chatter::start(std::uint32_t seed) {
    state_ = seed ? seed : 1;
    kind_ = ChatterKind::Think;
    verb_.clear();
    picked_at_ = 0.0;
    kind_changed_ = true;
}

void Chatter::set_kind(ChatterKind kind) {
    if (kind == kind_ && !verb_.empty()) return;
    kind_ = kind;
    kind_changed_ = true;
}

bool Chatter::advance(double elapsed, const std::string& world) {
    if (!kind_changed_ && !verb_.empty() && elapsed - picked_at_ < hold_seconds) return false;
    const auto before = verb_;
    pick(elapsed, world);
    return verb_ != before;
}

void Chatter::pick(double elapsed, const std::string& world) {
    const std::vector<std::string>* pool = &verbs(kind_);
    // A kind that just changed always shows its own word first; the extras only fill long stretches.
    if (!kind_changed_) {
        if (elapsed >= long_haul_after && next() % 3 == 0) pool = &long_haul();
        else if (kind_ == ChatterKind::Think && world_words(world) && next() % 4 == 0) pool = world_words(world);
    }
    auto choice = (*pool)[next() % pool->size()];
    // Never the same word twice in a row: the next word of the same pool instead.
    if (choice == verb_ && pool->size() > 1) {
        for (std::size_t index = 0; index < pool->size(); ++index) {
            if ((*pool)[index] == choice) { choice = (*pool)[(index + 1) % pool->size()]; break; }
        }
    }
    verb_ = choice;
    picked_at_ = elapsed;
    kind_changed_ = false;
}

std::uint32_t Chatter::next() {
    // xorshift32: the same seed gives the same chatter, which keeps tests and screenshots stable.
    state_ ^= state_ << 13;
    state_ ^= state_ >> 17;
    state_ ^= state_ << 5;
    return state_;
}

std::string chatter_clock(int seconds) {
    if (seconds < 0) seconds = 0;
    char text[32];
    if (seconds >= 3600) std::snprintf(text, sizeof text, "T+%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else std::snprintf(text, sizeof text, "T+%02d:%02d", seconds / 60, seconds % 60);
    return text;
}

std::string chatter_detail(int seconds, std::size_t estimated_tokens, const std::string& action) {
    auto detail = chatter_clock(seconds);
    if (estimated_tokens > 0) {
        char tokens[32];
        if (estimated_tokens >= 1000) std::snprintf(tokens, sizeof tokens, "%.1fk", static_cast<double>(estimated_tokens) / 1000.0);
        else std::snprintf(tokens, sizeof tokens, "%zu", estimated_tokens);
        detail += std::string(" · ↓ ≈") + tokens + " tokens";
    }
    if (!action.empty()) detail += " · " + action;
    return detail;
}

} // namespace stellar
