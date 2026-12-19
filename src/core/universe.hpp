#pragma once

#include "knowledge.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Memory Universe, without its drawing: which part of the project each accepted record is about, and
// where that puts it. Every part is a system with a sun of its own; what holds for the whole project,
// and the runs remembered, go round the workspace in the middle.
namespace stellar {

// What a record is, told by its shape: ringed for what was decided, solid for what is known, hollow
// for a file, a comet for a remembered run.
enum class UniverseKind { Rule, Fact, File, Run };
// What kind of body a record is: a rule (decision, convention, constraint…), a fact, a file (module, component…) or a run memory.
UniverseKind universe_kind_of(const GraphOperation& record);

struct UniverseBody {
    GraphOperation record;
    UniverseKind kind = UniverseKind::Fact;
    int system = -1;             // index in systems, -1: round the workspace itself
    int orbit = 0;
    float angle = 0.0f;          // on its orbit, in radians
    std::int64_t at = 0;         // when it was kept, 0: unknown
    int order = 0;               // the how-manieth it was kept, from 0; those without a date come first
    std::string thread;          // the chat it comes from, when that chat is still here
    bool superseded = false;
};

struct UniverseSystem {
    std::string name;
    std::vector<int> bodies;
    std::vector<float> orbits;   // radii, the innermost first
    float x = 0.0f, y = 0.0f;    // its sun, the workspace being at 0, 0
    float tilt = 0.0f;           // how its orbits lean, in radians
    float reach() const { return orbits.empty() ? 40.0f : orbits.back(); }
};

struct UniverseLink {
    int from = 0, to = 0;        // bodies
    std::string relation;        // its id
    std::string type;
    std::string reason;
    bool conflict = false;
};

// A chat a run memory can be matched to, by the session its run had.
struct UniverseChat {
    std::string session, thread;
    std::int64_t at = 0;
};

struct Universe {
    std::vector<UniverseBody> bodies;
    std::vector<UniverseSystem> systems;
    std::vector<UniverseLink> links;
    std::vector<float> core_orbits;                  // those round the workspace
    int find(const std::string& record) const;       // -1 when it is not there
    // The records that say every word, in their order; accents and case do not matter.
    std::vector<int> search(const std::string& words) const;
    std::vector<int> conflicts() const;              // links nobody has settled
    std::vector<std::int64_t> moments() const;       // when records were kept, oldest first
    // How it grew can be told by the calendar: most records have a date, and they are not all of one hour.
    // Otherwise it is told by the order they were kept in, which every record has.
    bool dated(std::int64_t now) const;
};

Universe build_universe(const std::vector<GraphOperation>& entities, const std::vector<GraphOperation>& relations,
                        const std::vector<UniverseChat>& chats = {});

// Orbits are circles seen from above their plane: this is how flat they look.
constexpr float kUniverseFlat = 0.42f;

// What a record says of itself, in one line each: "Decision", "Run memory"…
std::string universe_kind_words(const UniverseBody& body);

} // namespace stellar
