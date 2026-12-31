// The store: an encrypted database per workspace and its six verbs, for the person and for agents.
#include "notifications.hpp"
#include "recall.hpp"
#include "store.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename Call> bool throws(Call call) {
    try { call(); } catch (const std::exception&) { return true; }
    return false;
}

} // namespace

int main() {
    using namespace stellar;
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("stellar-store-tests-" + new_store_key().substr(0, 8));
    fs::create_directories(root);
    try {
        const auto key = new_store_key();
        expect(key.size() == 64 && key != new_store_key(), "a new key is 64 hex digits and not the last one");
        const auto file = root / "one" / "store.db";
        std::string research, journal, decision;
        {
            Store store(file, key);
            expect(store.count() == 0, "a new store is empty");
            StoreRecord record;
            record.kind = "research";
            record.title = "Long-lived agents: state of the art";
            record.body = "Reflection and a heartbeat keep an agent going. PLAINTEXT-MARKER-7731 must never be readable in the file.";
            record.fields = {{"sources", 41}};
            research = store.remember(record);
            expect(research.rfind("research-", 0) == 0, "an id says its kind");
            const auto back = store.recall(research);
            expect(back && back->title == record.title && back->author == "you" && back->scope == "workspace" && back->seen_by == "only me" && back->fields["sources"] == 41 && back->created_at > 0,
                   "what is remembered is recalled whole: the person's, for the workspace, seen by only me");
            expect(store.recall("Long-lived agents: state of the art")->id == research, "a record is recalled by its exact title too");
            expect(!store.recall("nothing-here"), "what is not there is not recalled");
            expect(throws([&] { store.remember(StoreRecord{}); }) && throws([&] { StoreRecord bad; bad.kind = "note"; bad.title = "x"; bad.seen_by = "everyone"; store.remember(bad); }),
                   "a record needs a kind and words, and seen by is one of four");

            // An automaton's inner life is its own; what it learned for the workspace is everyone's here.
            StoreRecord entry;
            entry.kind = "journal";
            entry.title = "Day 3";
            entry.body = "The check was red; I rested.";
            entry.author = "someone-else";   // (ignored: who writes is who asked)
            journal = store.remember(entry, "symbelmine");
            const auto mine = store.recall(journal, "symbelmine");
            expect(mine && mine->author == "symbelmine" && mine->scope == "own", "an agent's record is signed by the one who asked, and a journal is its own");
            expect(!store.recall(journal, "elena") && store.recall(journal), "another agent does not see it; the person does");
            expect(store.recall(research, "elena").has_value(), "an agent sees what is the workspace's");
            StoreRecord learned;
            learned.kind = "decision";
            learned.title = "Always pull requests";
            learned.body = "Automata never push to main; the person merges.";
            decision = store.remember(learned, "symbelmine");
            expect(store.recall(decision, "elena").has_value(), "what an agent learned for the workspace is seen by the others");

            // Only the person lets a record go beyond this machine.
            expect(throws([&] { StoreRecord open; open.kind = "note"; open.title = "t"; open.seen_by = "public"; store.remember(open, "symbelmine"); }), "an agent cannot write a public record");
            auto raised = *store.recall(decision, "symbelmine");
            raised.seen_by = "team";
            expect(throws([&] { store.remember(raised, "symbelmine"); }), "an agent cannot raise who sees a record");
            store.remember(raised);
            expect(store.recall(decision)->seen_by == "team", "the person can");
            auto theirs = *store.recall(decision);
            theirs.body = "changed";
            expect(throws([&] { store.remember(theirs, "elena"); }), "an agent cannot change another's record");

            // Search: all the words, as prefixes, in titles and bodies, only among what the viewer may see.
            expect(store.search("heartbeat reflect").size() == 1 && store.search("heartbeat reflect")[0].id == research, "search wants all the words and takes a beginning of one");
            expect(store.search("heartbeat missing").empty() && store.search("   ").empty(), "a word that is nowhere finds nothing, and no words find nothing");
            expect(store.search("check rested", "elena").empty() && store.search("check rested", "symbelmine").size() == 1, "search does not show an agent another's journal");
            expect(store.search("pull", kStorePerson, 20, "research").empty() && store.search("pull", kStorePerson, 20, "decision").size() == 1, "search can keep to one kind");
            expect(store.search("\"quoted\" OR NEAR(").empty(), "what a person types is words, not a query that can fail");

            // List: by kind and author, newest first.
            StoreQuery by_agent;
            by_agent.author = "symbelmine";
            expect(store.list().size() == 3 && store.list({}, "elena").size() == 2 && store.list(by_agent).size() == 2, "list shows what the viewer may see, and can keep to an author");
            StoreQuery journals;
            journals.kind = "journal";
            expect(store.list(journals).size() == 1 && store.list(journals, "elena").empty(), "list can keep to a kind");

            // Links join two records the one linking can see.
            store.link(research, decision, "led to");
            store.link(research, decision, "led to");
            expect(store.links(research).size() == 1 && store.links(decision)[0].from == research && store.links(decision)[0].why == "led to", "a link is kept once and read from both ends");
            expect(throws([&] { store.link(journal, research, "", "elena"); }) && throws([&] { store.link(research, research); }), "what cannot be seen cannot be linked, nor a record to itself");
            store.link(journal, research, "read", "symbelmine");
            expect(store.links(research, "elena").size() == 1 && store.links(research).size() == 2, "a link to what a viewer may not see is not shown to it");

            // Forget takes away; the person can bring it back; purge removes for good.
            expect(!store.forget(decision, "elena") && store.forget(decision, "symbelmine"), "only its author or the person forgets a record");
            expect(!store.recall(decision) && store.search("pull").empty() && store.links(research).size() == 1 && store.count() == 2, "what is forgotten is not recalled, found or linked");
            expect(store.restore(decision) && store.recall(decision) && store.links(research).size() == 2, "it can be brought back, with its links");
            expect(store.forget(journal) && store.purge() == 1 && !store.restore(journal) && store.links(research).size() == 1, "purged, it is gone with its links");

            // A change is found by its new words, not its old ones.
            auto changed = *store.recall(research);
            changed.body = "Now about sandboxes only.";
            store.remember(changed);
            expect(store.search("sandboxes").size() == 1 && (store.search("heartbeat").empty() || !store.full_text()), "the search index follows a change");
        }
        // The file is ciphertext: not a database to a reader without the key, and no word of it is there.
        {
            std::ifstream raw(file, std::ios::binary);
            const std::string bytes((std::istreambuf_iterator<char>(raw)), {});
            expect(bytes.size() > 1024 && bytes.rfind("SQLite format 3", 0) != 0, "the file does not start as a plain database");
            expect(bytes.find("PLAINTEXT-MARKER-7731") == std::string::npos && bytes.find("Long-lived agents") == std::string::npos && bytes.find("symbelmine") == std::string::npos,
                   "no word of a record is readable in the file");
        }
        expect(throws([&] { Store wrong(file, new_store_key()); }), "another key does not open it");
        expect(throws([&] { Store bad(file, "not-a-key"); }), "a key is 64 hex digits");
        {
            Store again(file, key);
            expect(again.count() == 2 && again.recall(research)->body == "Now about sandboxes only.", "the right key opens it again, as it was left");
        }
        // One store per workspace, outside the workspace, told apart by the whole path.
        const auto a = Store::folder_for(root / "x" / "raven"), b = Store::folder_for(root / "y" / "raven");
        expect(a != b && a.parent_path() == Store::home() && a.filename().string().rfind("raven-", 0) == 0, "two folders of one name are two stores, kept in the stores' home");
        expect(a.string().find((root / "x").string()) == std::string::npos, "a store is not inside its workspace");
        expect(default_store_scope("journal") == "own" && default_store_scope("goal") == "own" && default_store_scope("research") == "workspace", "an inner life is its own by default");
        // Alerts and saved prompts move from their files into the store, once, and the files are set aside.
        {
            setenv("XDG_DATA_HOME", (root / "data").c_str(), 1);
            setenv("STELLAR_STORE_KEY", key.c_str(), 1);
            const auto workspace = root / "ws";
            fs::create_directories(workspace / ".stellar");
            {
                NotificationStore old(workspace);
                old.add({"", "Stellar · Run complete", "Fix the bar", "run", "agent", "", 100, false});
                old.add({"", "Stellar · Verification failed", "2 checks failed", "verification", "verification", "run-9", 200, true});
                RecallStore prompts(workspace);
                prompts.remember("Refactor the parser\nand keep the tests green", 300);
                prompts.remember("Refactor the parser\nand keep the tests green", 400);
                prompts.toggle_pin(prompts.entries()[0].id);
            }
            expect(fs::exists(workspace / ".stellar" / "notifications.json") && fs::exists(workspace / ".stellar" / "recall.json"), "without a store they are files, as before");
            auto gate = std::make_shared<WorkspaceStore>(workspace);
            expect(!gate->there() && !gate->get(false), "a workspace that kept nothing in a store has none");
            {
                NotificationStore alerts(workspace, gate);
                expect(alerts.entries().size() == 2 && alerts.entries()[1].error && alerts.entries()[1].target == "run-9" && alerts.entries()[0].created_at == 100, "the alerts of the file are read");
                expect(gate->there() && !fs::exists(workspace / ".stellar" / "notifications.json") && fs::exists(workspace / ".stellar" / "notifications.json.imported"),
                       "they are now in the store, and the file is set aside as a backup");
                const auto third = alerts.add({"", "Stellar · Knowledge review ready", "one note", "knowledge", "proposal", "", 300, false});
                alerts.update_body(third.id, "two notes");
                RecallStore prompts(workspace, gate);
                expect(prompts.entries().size() == 1 && prompts.entries()[0].uses == 2 && prompts.entries()[0].pinned && prompts.storage_exists(), "the saved prompts too, with their uses and pin");
                expect(!fs::exists(workspace / ".stellar" / "recall.json") && fs::exists(workspace / ".stellar" / "recall.json.imported"), "and their file is set aside");
                prompts.remember("Explain the build", 500);
            }
            expect(!fs::exists(workspace / ".stellar" / "notifications.json") && !fs::exists(workspace / ".stellar" / "recall.json"), "nothing is written back to the project");
            {
                auto again = std::make_shared<WorkspaceStore>(workspace);
                NotificationStore alerts(workspace, again);
                expect(alerts.entries().size() == 3 && alerts.entries()[2].body == "two notes" && alerts.entries()[0].title == "Stellar · Run complete", "opened again they are as they were left, oldest first");
                const auto kept = alerts.entries();
                alerts.clear();
                expect(NotificationStore(workspace, again).entries().empty(), "cleared, they are gone from the store");
                alerts.restore(kept);
                expect(NotificationStore(workspace, again).entries().size() == 3, "and Undo brings them back");
                RecallStore prompts(workspace, again);
                expect(prompts.entries().size() == 2, "the prompts are kept between openings");
                prompts.erase(prompts.entries()[0].id);
                prompts.erase(prompts.entries()[0].id);
                expect(RecallStore(workspace, again).entries().empty() && RecallStore(workspace, again).storage_exists(), "erased, they stay erased and are not seeded again");
                // An agent finds them with the same verbs.
                auto* store = again->get(false);
                expect(store && store->search("verification failed").size() == 1 && store->search("checks", "symbelmine").size() == 1, "an alert is a record like any other");
            }
            // Solo's sessions, a folder a day, keep to one store: yesterday's alerts are there today.
            {
                const auto solo = root / "data" / "stellar" / "solo";
                const auto monday = solo / "solo-2026-12-21", tuesday = solo / "solo-2026-12-22";
                fs::create_directories(monday / ".stellar");
                fs::create_directories(tuesday / ".stellar");
                expect(Store::folder_for(monday) == Store::folder_for(tuesday) && Store::folder_for(monday).filename() == "solo" && Store::folder_for(root / "solo-x") != Store::folder_for(monday) &&
                       Store::folder_for(solo / "desk") == Store::folder_for(monday),
                       "the desk and every earlier Solo session have the same store, and a folder elsewhere named like one does not");
                {
                    // (a day that had a store of its own before gives it to all of them)
                    Store own(Store::dated_folder(fs::weakly_canonical(monday)) / "store.db", key);
                    StoreRecord note;
                    note.kind = "note";
                    note.title = "From the day's own store";
                    own.remember(note);
                }
                { NotificationStore file(tuesday); file.add({"", "Stellar · Run complete", "from a file", "run", "agent", "", 50, false}); }
                auto first = std::make_shared<WorkspaceStore>(monday);
                NotificationStore(monday, first).add({"", "Stellar · Run complete", "on Monday", "run", "agent", "", 10, false});
                expect(first->get(false)->recall("From the day's own store").has_value() && !fs::exists(Store::dated_folder(fs::weakly_canonical(monday))), "the day's own store became the shared one");
                auto second = std::make_shared<WorkspaceStore>(tuesday);
                NotificationStore next(tuesday, second);
                expect(next.entries().size() == 2 && next.entries()[0].body == "on Monday" && next.entries()[1].body == "from a file",
                       "the next day sees the day before's alerts, and a day's old file adds to them without replacing them");
                expect(NotificationStore(monday, first).entries().size() == 2, "and so does the day before");
            }
            // Without a key the store stays closed and the files are used: nothing is lost.
            setenv("STELLAR_STORE_KEY", "not-a-key", 1);
            const auto other = root / "ws2";
            auto closed = std::make_shared<WorkspaceStore>(other);
            NotificationStore fallback(other, closed);
            fallback.add({"", "Stellar · Run complete", "x", "run", "agent", "", 1, false});
            expect(!closed->trouble().empty() && fs::exists(other / ".stellar" / "notifications.json") && !closed->there(), "a store that cannot be opened says why, and the file is used");
            unsetenv("STELLAR_STORE_KEY");
            unsetenv("XDG_DATA_HOME");
        }
        fs::remove_all(root);
        std::cout << "All store tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::error_code ignored;
        fs::remove_all(root, ignored);
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
}
