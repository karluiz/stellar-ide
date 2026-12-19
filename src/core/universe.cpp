#include "universe.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <set>

namespace stellar {
namespace {

constexpr float kTau = 6.28318531f;
constexpr size_t kMaxSystems = 8;

std::string lowered(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c == 0xC3 && i + 1 < text.size()) {
            // Latin letters without their accents, so "sesion" finds "sesión".
            static const std::map<unsigned char, char> plain = {{0xA1, 'a'}, {0x81, 'a'}, {0xA9, 'e'}, {0x89, 'e'}, {0xAD, 'i'}, {0x8D, 'i'}, {0xB3, 'o'}, {0x93, 'o'},
                {0xBA, 'u'}, {0x9A, 'u'}, {0xBC, 'u'}, {0x9C, 'u'}, {0xB1, 'n'}, {0x91, 'n'}, {0xA7, 'c'}, {0x87, 'c'}, {0xA8, 'e'}, {0xA0, 'a'}, {0xAA, 'e'}, {0xB4, 'o'}};
            if (const auto found = plain.find(static_cast<unsigned char>(text[i + 1])); found != plain.end()) { out += found->second; ++i; continue; }
        }
        out += static_cast<char>(std::tolower(c));
    }
    return out;
}

unsigned hash(const std::string& value) {
    unsigned result = 2166136261u;
    for (const unsigned char c : value) { result ^= c; result *= 16777619u; }
    return result;
}

std::string property(const GraphOperation& record, const char* name) {
    const auto found = record.properties.find(name);
    return found == record.properties.end() ? std::string() : found->second;
}

// The first thing in a text that reads as a path: "src/lib/admin-auth.ts".
std::string path_in(const std::string& text) {
    std::string word;
    const auto good = [](const std::string& item) {
        const auto slash = item.find('/');
        if (slash == std::string::npos || slash == 0 || slash + 1 >= item.size() || item.find("//") != std::string::npos) return false;
        // "AI/booking" is prose; a path has a file's ending or more than one folder.
        const auto dot = item.rfind('.');
        return (dot != std::string::npos && dot > item.rfind('/') && dot + 1 < item.size() && item.size() - dot <= 6) || std::count(item.begin(), item.end(), '/') > 1;
    };
    for (const char c : text + " ") {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '/' || c == '.' || c == '_' || c == '-') { word += c; continue; }
        while (!word.empty() && word.back() == '.') word.pop_back();
        if (good(word)) return word;
        word.clear();
    }
    return {};
}

std::string folder_of(const std::string& path) {
    const auto last = path.rfind('/');
    auto folder = path.substr(0, last);
    const auto second = folder.find('/');
    if (second == std::string::npos) return folder;
    const auto third = folder.find('/', second + 1);
    return third == std::string::npos ? folder : folder.substr(0, third);
}

// The word a name opens with, when it looks like the name of something: "kAPI", "Checkout".
std::string opening_word(const std::string& name) {
    static const std::set<std::string> plain = {"the", "a", "an", "all", "every", "each", "no", "never", "always", "use", "keep", "only", "public", "external", "internal", "new", "old", "do", "when",
        "el", "la", "los", "las", "un", "una", "todo", "todos", "nunca", "siempre", "usar", "no", "cada", "solo"};
    std::string word;
    for (const char c : name) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalnum(u) || u >= 0x80 || c == '-' || c == '_') word += c;
        else break;
    }
    return word.size() < 3 || plain.count(lowered(word)) ? std::string() : word;
}

std::string stem_of(const std::string& path) {
    auto name = path.substr(path.rfind('/') == std::string::npos ? 0 : path.rfind('/') + 1);
    const auto dot = name.find('.');
    return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

UniverseKind kind_of(const GraphOperation& record) {
    const auto type = lowered(record.entity_type);
    if (type == "episode") return UniverseKind::Run;
    for (const char* rule : {"decision", "convention", "preference", "rule", "policy", "constraint", "principle"}) if (type == rule) return UniverseKind::Rule;
    for (const char* file : {"module", "file", "component", "package", "repository", "service", "document"}) if (type == file) return UniverseKind::File;
    return UniverseKind::Fact;
}

// The part of the project each record is about, "" for the whole of it.
std::vector<std::string> areas_of(const std::vector<UniverseBody>& bodies) {
    std::vector<std::string> areas(bodies.size());
    std::vector<bool> settled(bodies.size(), false);
    std::map<std::string, int> stems;   // file names, to find the records that speak of them
    for (size_t i = 0; i < bodies.size(); ++i) {
        const auto& record = bodies[i].record;
        if (bodies[i].kind == UniverseKind::Run) { settled[i] = true; continue; }
        // What the record itself says comes first.
        if (auto area = property(record, "area"); !area.empty()) {
            settled[i] = true;
            const auto low = lowered(area);
            if (low != "everywhere" && low != "project" && low != "workspace" && low != "general") areas[i] = area;
            continue;
        }
        auto path = path_in(record.name);
        if (path.empty()) path = path_in(property(record, "path"));
        if (path.empty() && bodies[i].kind == UniverseKind::File) path = path_in(record.id);
        if (path.empty()) continue;
        areas[i] = folder_of(path);
        settled[i] = true;
        if (const auto stem = lowered(stem_of(path)); stem.size() >= 5) stems[stem] = static_cast<int>(i);
    }
    for (size_t i = 0; i < bodies.size(); ++i) {
        if (settled[i]) continue;
        auto text = bodies[i].record.name;
        for (const auto& [key, value] : bodies[i].record.properties) if (!knowledge_bookkeeping(key)) text += "\n" + value;
        // It names a file in its reason, or one that has a record.
        if (const auto path = path_in(text); !path.empty()) { areas[i] = folder_of(path); settled[i] = true; continue; }
        const auto low = lowered(text);
        for (const auto& [stem, body] : stems) if (low.find(stem) != std::string::npos) { areas[i] = areas[static_cast<size_t>(body)]; settled[i] = true; break; }
    }
    // Names that open with the same word speak of the same thing.
    std::map<std::string, std::vector<size_t>> openings;
    for (size_t i = 0; i < bodies.size(); ++i) if (!settled[i]) if (const auto word = opening_word(bodies[i].record.name); !word.empty() && lowered(word) != lowered(bodies[i].record.entity_type)) openings[word].push_back(i);
    for (const auto& [word, members] : openings) if (members.size() > 1) for (const auto i : members) { areas[i] = word; settled[i] = true; }
    return areas;
}

// Suns on an ellipse round the workspace, pushed apart until their orbits and names have room.
void place(Universe& universe) {
    const auto count = universe.systems.size();
    if (count == 0) return;
    const float middle = universe.core_orbits.empty() ? 90.0f : universe.core_orbits.back() + 40.0f;
    float total = 0.0f;
    for (const auto& system : universe.systems) total += system.reach() * 2.0f + 170.0f;
    const float ring = std::max(middle + 250.0f, total / kTau * 0.9f);
    float along = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        auto& system = universe.systems[i];
        const float share = (system.reach() * 2.0f + 170.0f) / total;
        // One or two systems stand beside the workspace, not above it.
        const float angle = count == 1 ? 0.0f : count == 2 ? (i == 0 ? kTau * 0.5f : 0.0f) : -kTau * 0.5f + kTau * (along + share * 0.5f);
        along += share;
        system.x = std::cos(angle) * ring;
        system.y = std::sin(angle) * ring * 0.62f;
        system.tilt = (static_cast<float>(hash(system.name) % 1000) / 1000.0f - 0.5f) * 0.5f;
    }
    const auto room = [](const UniverseSystem& system) { return std::pair<float, float>{system.reach() + 125.0f, system.reach() * kUniverseFlat + 62.0f}; };
    for (int pass = 0; pass < 160; ++pass) {
        bool moved = false;
        const auto part = [&](float& ax, float& ay, std::pair<float, float> a, float& bx, float& by, std::pair<float, float> b, bool fixed) {
            const float need_x = a.first + b.first, need_y = a.second + b.second;
            float dx = bx - ax, dy = by - ay;
            const float over_x = need_x - std::abs(dx), over_y = need_y - std::abs(dy);
            if (over_x <= 0.5f || over_y <= 0.5f) return;
            moved = true;
            const float push = fixed ? 1.0f : 0.5f;
            if (over_x < over_y) { const float step = (dx < 0 ? -over_x : over_x) * 0.6f; bx += step * push; if (!fixed) ax -= step * push; }
            else { const float step = (dy < 0 ? -over_y : over_y) * 0.6f; by += step * push; if (!fixed) ay -= step * push; }
        };
        for (size_t i = 0; i < count; ++i) {
            float zero_x = 0.0f, zero_y = 0.0f;
            part(zero_x, zero_y, {middle + 40.0f, middle * kUniverseFlat + 46.0f}, universe.systems[i].x, universe.systems[i].y, room(universe.systems[i]), true);
            for (size_t other = i + 1; other < count; ++other)
                part(universe.systems[i].x, universe.systems[i].y, room(universe.systems[i]), universe.systems[other].x, universe.systems[other].y, room(universe.systems[other]), false);
        }
        if (!moved) break;
    }
}

// Orbits by kind, rules nearest their sun, no more than five bodies on each, evenly apart.
std::vector<float> set_orbits(std::vector<UniverseBody>& bodies, std::vector<int> members, float first, float step, const std::string& name) {
    std::stable_sort(members.begin(), members.end(), [&](int a, int b) { return bodies[static_cast<size_t>(a)].kind < bodies[static_cast<size_t>(b)].kind; });
    std::vector<std::vector<int>> rings;
    for (const int member : members) {
        const size_t room = rings.empty() ? 3 : 5;
        const bool same = !rings.empty() && bodies[static_cast<size_t>(rings.back().front())].kind == bodies[static_cast<size_t>(member)].kind;
        if (rings.empty() || rings.back().size() >= room || (!same && rings.back().size() >= 2)) rings.push_back({});
        rings.back().push_back(member);
    }
    std::vector<float> radii;
    for (size_t ring = 0; ring < rings.size(); ++ring) {
        radii.push_back(first + step * static_cast<float>(ring));
        // Each ring starts where the one before leaves room, so names do not line up.
        const float start = static_cast<float>(hash(name) % 628) / 100.0f + static_cast<float>(ring) * 2.1f;
        for (size_t i = 0; i < rings[ring].size(); ++i) {
            auto& body = bodies[static_cast<size_t>(rings[ring][i])];
            body.orbit = static_cast<int>(ring);
            body.angle = std::fmod(start + kTau * static_cast<float>(i) / static_cast<float>(rings[ring].size()), kTau);
        }
    }
    return radii;
}

} // namespace

int Universe::find(const std::string& record) const {
    for (size_t i = 0; i < bodies.size(); ++i) if (bodies[i].record.id == record) return static_cast<int>(i);
    return -1;
}

std::vector<int> Universe::search(const std::string& words) const {
    std::vector<std::string> needles;
    std::string word;
    for (const char c : lowered(words) + " ") {
        if (c != ' ') word += c;
        else if (!word.empty()) { needles.push_back(word); word.clear(); }
    }
    std::vector<int> found;
    if (needles.empty()) return found;
    std::vector<std::pair<int, int>> ranked;
    for (size_t i = 0; i < bodies.size(); ++i) {
        const auto& record = bodies[i].record;
        const auto name = lowered(record.name);
        auto text = name + " " + lowered(record.id + " " + record.entity_type) + " " + (bodies[i].system >= 0 ? lowered(systems[static_cast<size_t>(bodies[i].system)].name) : "");
        for (const auto& [key, value] : record.properties) if (!knowledge_bookkeeping(key) && key != "transcript" && key != "session_id") text += " " + lowered(value);
        int score = 0;
        bool all = true;
        for (const auto& needle : needles) {
            if (text.find(needle) == std::string::npos) { all = false; break; }
            score += name.find(needle) != std::string::npos ? 2 : 1;
        }
        if (all) ranked.emplace_back(static_cast<int>(i), score);
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    for (const auto& [body, score] : ranked) found.push_back(body);
    return found;
}

std::vector<int> Universe::conflicts() const {
    std::vector<int> open;
    for (size_t i = 0; i < links.size(); ++i) if (links[i].conflict) open.push_back(static_cast<int>(i));
    return open;
}

std::vector<std::int64_t> Universe::moments() const {
    std::vector<std::int64_t> all;
    for (const auto& body : bodies) if (body.at > 0) all.push_back(body.at);
    std::sort(all.begin(), all.end());
    return all;
}

bool Universe::dated(std::int64_t now) const {
    const auto all = moments();
    return !all.empty() && all.size() * 2 > bodies.size() && now - all.front() > 3600;
}

std::string universe_kind_words(const UniverseBody& body) {
    if (body.kind == UniverseKind::Run) return "Run memory";
    auto words = body.record.entity_type;
    std::replace(words.begin(), words.end(), '_', ' ');
    if (!words.empty()) words[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(words[0])));
    return words;
}

Universe build_universe(const std::vector<GraphOperation>& entities, const std::vector<GraphOperation>& relations, const std::vector<UniverseChat>& chats) {
    Universe universe;
    for (const auto& record : entities) {
        if (record.kind != GraphOpKind::UpsertEntity) continue;
        UniverseBody body;
        body.order = static_cast<int>(universe.bodies.size());   // the graph keeps them as they came
        body.record = record;
        body.kind = kind_of(record);
        body.at = knowledge_date(record);
        body.superseded = knowledge_superseded(record);
        // "run:<session>" or "chat:<id>": the chat it was learned in, and, for a record from before
        // dates were kept, when that chat was last used.
        const auto session = property(record, "session_id");
        for (const auto& chat : chats) {
            if (record.source != "chat:" + chat.thread && (chat.session.empty() || (record.source != "run:" + chat.session && session != chat.session))) continue;
            body.thread = chat.thread;
            if (body.at == 0) body.at = chat.at;
            break;
        }
        universe.bodies.push_back(std::move(body));
    }
    std::stable_sort(universe.bodies.begin(), universe.bodies.end(), [](const auto& a, const auto& b) { return a.at != b.at ? a.at < b.at : a.order < b.order; });
    for (size_t i = 0; i < universe.bodies.size(); ++i) universe.bodies[i].order = static_cast<int>(i);
    std::sort(universe.bodies.begin(), universe.bodies.end(), [](const auto& a, const auto& b) { return a.record.id < b.record.id; });

    auto areas = areas_of(universe.bodies);
    std::map<std::string, int> sizes;
    for (const auto& area : areas) if (!area.empty()) ++sizes[area];
    // One record alone is no system, unless the record itself named the part.
    for (size_t i = 0; i < areas.size(); ++i) if (!areas[i].empty() && sizes[areas[i]] < 2 && property(universe.bodies[i].record, "area").empty()) { sizes.erase(areas[i]); areas[i].clear(); }
    std::vector<std::pair<std::string, int>> ordered(sizes.begin(), sizes.end());
    std::stable_sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    if (ordered.size() > kMaxSystems) {
        // The smallest share a system: a sky of single stars says nothing.
        for (auto& area : areas) if (std::find_if(ordered.begin() + kMaxSystems - 1, ordered.end(), [&](const auto& item) { return item.first == area; }) != ordered.end()) area = "Other parts";
        ordered.resize(kMaxSystems - 1);
        ordered.emplace_back("Other parts", 0);
    }
    // Names in a steady order, so a new record does not send the suns elsewhere.
    std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return hash(a.first) < hash(b.first); });
    for (const auto& [name, size] : ordered) universe.systems.push_back({.name = name});
    std::vector<int> middle;
    for (size_t i = 0; i < areas.size(); ++i) {
        const auto found = std::find_if(universe.systems.begin(), universe.systems.end(), [&](const auto& system) { return system.name == areas[i]; });
        if (areas[i].empty() || found == universe.systems.end()) { middle.push_back(static_cast<int>(i)); continue; }
        universe.bodies[i].system = static_cast<int>(found - universe.systems.begin());
        found->bodies.push_back(static_cast<int>(i));
    }
    for (auto& system : universe.systems) system.orbits = set_orbits(universe.bodies, system.bodies, 58.0f, 44.0f, system.name);
    universe.core_orbits = set_orbits(universe.bodies, middle, 128.0f, 46.0f, "workspace");
    place(universe);

    for (const auto& relation : relations) {
        const int from = universe.find(relation.source_id), to = universe.find(relation.target_id);
        if (from < 0 || to < 0) continue;
        const bool settled = universe.bodies[static_cast<size_t>(from)].superseded || universe.bodies[static_cast<size_t>(to)].superseded;
        universe.links.push_back({from, to, relation.id, relation.entity_type, property(relation, "reason"), knowledge_conflict(relation) && !settled});
    }
    return universe;
}

UniverseKind universe_kind_of(const GraphOperation& record) { return kind_of(record); }

} // namespace stellar
