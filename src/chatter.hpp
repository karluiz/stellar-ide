#pragma once

#include <cstdint>
#include <string>

namespace stellar {

// Mission chatter: the live line under a working run ("Fitting a module… T+00:22 · ↓ ≈1.1k
// tokens · Edit · notes.txt"). The verb is playful but always true to the kind of work under way;
// the detail after the clock is the literal action. DESIGN.md, "Mission chatter".
enum class ChatterKind { Think, Read, Search, Edit, Run, Delegate, Write };

// The kind of work an activity noun names ("read", "search", "command", "delegation"…, see
// activity_noun in app.cpp). Anything else is thinking.
ChatterKind chatter_kind(const std::string& activity_noun);

// The theme family a theme index belongs to ("earth", "miller", "mann", "edmunds", "gargantua",
// "wormhole"), or empty for an index Stellar no longer ships.
std::string chatter_world(int theme_index);

class Chatter {
public:
    // Starts a run: the clock and the verb begin again.
    void start(std::uint32_t seed);
    // What the run is doing now. A new kind picks a new verb at once.
    void set_kind(ChatterKind kind);
    // Advances to `elapsed` seconds into the run; returns true when the verb changed. A verb stays
    // 8 seconds on the same kind of work; past two minutes a long-haul verb slips in now and then,
    // and the theme's world lends a word of its own now and then.
    bool advance(double elapsed, const std::string& world);
    const std::string& verb() const { return verb_; }
    ChatterKind kind() const { return kind_; }

private:
    void pick(double elapsed, const std::string& world);
    std::uint32_t next();

    ChatterKind kind_ = ChatterKind::Think;
    std::string verb_;
    double picked_at_ = 0.0;
    bool kind_changed_ = true;
    std::uint32_t state_ = 1;
};

// "T+00:22", "T+1:04:09" past an hour.
std::string chatter_clock(int seconds);
// The figures after the verb: "T+00:22 · ↓ ≈1.1k tokens · Edit · notes.txt". Tokens are left out
// while none were counted, and the action while there is none.
std::string chatter_detail(int seconds, std::size_t estimated_tokens, const std::string& action);

} // namespace stellar
