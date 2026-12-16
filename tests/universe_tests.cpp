#include "universe.hpp"
#include "workspace.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <unistd.h>

using namespace stellar;

namespace {

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

GraphOperation record(const std::string& id, const std::string& type, const std::string& name, std::map<std::string, std::string> properties = {}, const std::string& source = "test") {
    return {GraphOpKind::UpsertEntity, id, type, name, "", "", source, 1.0, std::move(properties)};
}
GraphOperation relate(const std::string& from, const std::string& type, const std::string& to, const std::string& reason = {}) {
    GraphOperation relation{GraphOpKind::Relate, from + "|" + type + "|" + to, type, "", from, to, "test", 1.0, {}};
    if (!reason.empty()) relation.properties["reason"] = reason;
    return relation;
}

std::string system_of(const Universe& universe, const std::string& id) {
    const int body = universe.find(id);
    if (body < 0) return "?";
    const int system = universe.bodies[static_cast<size_t>(body)].system;
    return system < 0 ? "" : universe.systems[static_cast<size_t>(system)].name;
}

void grouping_tests() {
    // The shape of a real workspace: files, conventions that open with a component's name, runs.
    const auto universe = build_universe({
        record("module:admin", "module", "src/lib/admin-auth.ts"), record("module:fetch", "module", "src/lib/safe-fetch.ts"), record("module:rate", "module", "src/lib/rate-limit.ts"),
        record("c:1", "convention", "kAPI endpoint API keys are hashed"), record("c:2", "convention", "kAPI pipelines never store secrets"),
        record("c:3", "convention", "Public AI/booking endpoints are limited"), record("c:4", "convention", "Outgoing calls go through safe-fetch"),
        record("c:5", "decision", "Round once", {{"area", "Checkout"}}), record("c:6", "fact", "Everything is in Spanish", {{"area", "everywhere"}}),
        record("run:s1", "episode", "Start the app", {{"session_id", "s1"}}, "run:s1"),
    }, {relate("c:4", "applies_to", "module:fetch"), relate("c:1", "conflicts_with", "c:2", "Hashed or not stored"), relate("c:1", "applies_to", "gone")}, {{"s1", "thread-1", 500}});
    expect(system_of(universe, "module:admin") == "src/lib" && system_of(universe, "module:rate") == "src/lib", "files are not with their folder");
    expect(system_of(universe, "c:1") == "kAPI" && system_of(universe, "c:2") == "kAPI", "names that open alike are not together");
    expect(system_of(universe, "c:4") == "src/lib", "a record that speaks of a file is not beside it");
    expect(system_of(universe, "c:3").empty(), "a lone record was given a system, or prose was read as a path");
    expect(system_of(universe, "c:5") == "Checkout", "a record's own area was ignored");
    expect(system_of(universe, "c:6").empty() && system_of(universe, "run:s1").empty(), "what holds everywhere, and runs, go round the workspace");
    const auto& run = universe.bodies[static_cast<size_t>(universe.find("run:s1"))];
    // Told by the order they were kept in, unless most have a day.
    const auto keep = [](const char* id, const char* at) { GraphOperation record{GraphOpKind::UpsertEntity, id, "fact", id, "", "", "t", 1.0, {}}; if (*at) record.properties["kept_at"] = at; return record; };
    const auto old = build_universe({keep("z", ""), keep("b", ""), keep("m", "1000")}, {});
    expect(!old.dated(900000) && old.bodies[static_cast<size_t>(old.find("z"))].order == 0 && old.bodies[static_cast<size_t>(old.find("b"))].order == 1 && old.bodies[static_cast<size_t>(old.find("m"))].order == 2, "records without a day lost their order");
    expect(build_universe({keep("z", "2000"), keep("b", ""), keep("m", "1000")}, {}).dated(900000), "records with days are not told by them");
    expect(run.kind == UniverseKind::Run && run.thread == "thread-1" && run.at == 500, "a run memory did not find its chat");
    expect(universe.links.size() == 2 && universe.conflicts().size() == 1 && universe.links[static_cast<size_t>(universe.conflicts()[0])].reason == "Hashed or not stored", "links are wrong");
    expect(universe.search("safe").size() == 2 && universe.search("SAFE fetch calls").size() == 1 && universe.search("").empty() && universe.search("zebra").empty(), "search is wrong");
    expect(universe.search("espanol").empty() && universe.search("spanish").size() == 1, "search reads what is not there");
    const auto again = build_universe({record("c:2", "convention", "kAPI pipelines never store secrets"), record("c:1", "convention", "kAPI endpoint API keys are hashed")}, {});
    expect(again.systems.size() == 1 && again.systems[0].bodies.size() == 2, "the order of records matters");
}

void room_tests() {
    for (int parts = 1; parts <= 14; ++parts) {
        std::vector<GraphOperation> records;
        for (int part = 0; part < parts; ++part) for (int i = 0; i < 2 + (part * 5) % 11; ++i)
            records.push_back(record("r:" + std::to_string(part) + "-" + std::to_string(i), i % 3 == 0 ? "decision" : i % 3 == 1 ? "fact" : "module", "Record " + std::to_string(i), {{"area", "Part " + std::to_string(part)}}));
        const auto universe = build_universe(records, {});
        expect(universe.systems.size() == static_cast<size_t>(std::min(parts, 8)), "the number of systems is wrong");
        for (size_t a = 0; a < universe.systems.size(); ++a) {
            const auto& one = universe.systems[a];
            expect(std::abs(one.x) + std::abs(one.y) > 100.0f, "a system lies on the workspace");
            for (size_t b = a + 1; b < universe.systems.size(); ++b) {
                const auto& two = universe.systems[b];
                const bool apart = std::abs(one.x - two.x) > one.reach() + two.reach() || std::abs(one.y - two.y) > (one.reach() + two.reach()) * kUniverseFlat;
                expect(apart, "two systems lie on each other");
            }
        }
        for (const auto& body : universe.bodies) expect(body.system >= 0 && body.orbit < static_cast<int>(universe.systems[static_cast<size_t>(body.system)].orbits.size()), "a body has no orbit");
    }
}

void history_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-universe-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    Workspace workspace(root);
    workspace.initialize();
    auto& graph = workspace.knowledge();
    const auto before = std::time(nullptr);
    // A relation may be proposed before the record it names.
    graph.apply({relate("decision:a", "conflicts_with", "fact:b", "They cannot both hold"), record("fact:b", "fact", "Cookies last 30 days"), record("decision:a", "decision", "Keep old sessions")}, graph.revision());
    expect(graph.entities().size() == 2 && graph.relations().size() == 1 && knowledge_date(graph.entities()[0]) >= before, "records are not dated, or a relation came too early");
    auto changed = record("fact:b", "fact", "Cookies last 60 days", {{"kept_at", "7"}});
    graph.apply({changed}, graph.revision());
    expect(graph.entities()[0].name == "Cookies last 60 days" && knowledge_date(graph.entities()[0]) >= before, "changing a record lost the day it was kept");
    const auto text = graph.context("sessions cookies");
    expect(text.find("kept_at") == std::string::npos && text.find("conflicts_with") != std::string::npos, "agents read bookkeeping, or miss the disagreement");
    expect(build_universe(graph.entities(), graph.relations()).conflicts().size() == 1, "the disagreement is not seen");

    graph.settle("decision:a|conflicts_with|fact:b", "decision:a");
    expect(graph.context("cookies last days").find("Cookies last") == std::string::npos, "a superseded record is still told");
    const auto settled = build_universe(graph.entities(), graph.relations());
    expect(settled.conflicts().empty() && settled.bodies[static_cast<size_t>(settled.find("fact:b"))].superseded, "the disagreement was not settled");
    graph.restore("fact:b");
    expect(build_universe(graph.entities(), graph.relations()).conflicts().size() == 1 && graph.context("cookies last days").find("Cookies last") != std::string::npos, "a record did not come back");
    graph.settle("decision:a|conflicts_with|fact:b", "", "The cookie is renewed at each visit");
    const auto both = KnowledgeGraph(workspace.wiki_root());
    expect(build_universe(both.entities(), both.relations()).conflicts().empty() && both.context("sessions").find("renewed at each visit") != std::string::npos, "both records do not hold together");
    bool refused = false;
    try { graph.settle("nothing", ""); } catch (const std::exception&) { refused = true; }
    expect(refused, "a disagreement that is not there was settled");

    const auto misplaced = KnowledgeGraph::from_json(R"({"op":"upsert_entity","id":"decision:z","type":"decision","source":"run","properties":{"name":"Round once","area":"src"}})");
    expect(misplaced.name == "Round once" && misplaced.properties.size() == 1, "a record named among its properties was lost");

    (void)workspace.knowledge_for_run("old sessions", "thread-9");
    (void)workspace.knowledge_for_run("old sessions", "thread-8");
    KnowledgeReads reads(root);
    reads.load();
    const auto* entry = reads.find("decision:a");
    expect(entry && entry->runs == 2 && entry->threads == std::vector<std::string>({"thread-8", "thread-9"}) && entry->last_at >= before && !reads.find("nobody"), "runs that were given a record are not counted");
    write_file(root / ".stellar" / "knowledge-reads.json", "{broken");
    (void)workspace.knowledge_for_run("old sessions", "thread-7");
    reads.load();
    expect(reads.find("decision:a") && reads.find("decision:a")->runs == 1, "a damaged file stopped the count");
    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        grouping_tests();
        room_tests();
        history_tests();
        std::cout << "All universe tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
