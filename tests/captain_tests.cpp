#include "handback.hpp"
#include "threads.hpp"
#include "captain.hpp"
#include "checkpoints.hpp"
#include "profile.hpp"
#include "workspace.hpp"

#include <algorithm>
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

std::int64_t local_time(int year, int month, int day, int hour) {
    std::tm time{};
    time.tm_year = year - 1900; time.tm_mon = month - 1; time.tm_mday = day; time.tm_hour = hour; time.tm_isdst = -1;
    return std::mktime(&time);
}

ConversationThread chat(const std::string& id, const std::string& title, std::int64_t at, const std::string& ask, const std::string& answer) {
    ConversationThread thread;
    thread.id = id;
    thread.title = title;
    thread.updated_at = at;
    thread.agent = "orchestrator";
    ThreadMessage asked{"YOU", ask, true, {}, {}};
    asked.at = at;
    thread.messages = {asked, {"ORCHESTRATOR", answer, false, {}, {}}};
    return thread;
}

void question_tests() {
    // The turn handed back: the answers that fit the question, and a failure's reason.
    {
        const auto fix = agent_question("I read it all. Refunds round per line too. Do you want me to fix them the same way?");
        expect(fix.yes_no && fix.yes == "Yes, do it" && fix.choices.empty(), "a yes or no question has no answers");
        const auto which = agent_question("Two ways:\n\n1. **Keep the session**: nobody is signed out\n2. **Sign out once** — safer\n\nWhich do you prefer?");
        expect(!which.yes_no && which.choices == std::vector<std::string>{"Keep the session", "Sign out once"}, "the choices listed were not read");
        const auto done = agent_question("Changed:\n- parser.cpp\n- lexer.cpp\n\nShould I run the tests?");
        expect(done.yes_no && done.choices.empty(), "a list of what was done was offered as answers");
        expect(agent_question("¿Quieres que lo arregle?").yes == "Sí, hazlo" && !agent_question("What should it be called?").yes_no && agent_question("Done.").text.empty(), "the answers are not in the question's language");
        std::vector<ThreadMessage> chat{{"YOU", "Fix it", true, {}, {}}, {"ORCHESTRATOR", "Should I go on?", false, {}, {}}};
        expect(chat_question(chat).yes_no, "a chat that waits does not say so");
        chat.push_back({"YOU", "Yes", true, {}, {}});
        expect(chat_question(chat).text.empty(), "an answered chat still waits");
        expect(run_trouble("Invalid API key · Please run /login", Harness::ClaudeCode).command == "claude auth login" &&
               run_trouble("You've hit your limit · resets 3pm", Harness::ClaudeCode).way == RunTrouble::Way::OtherAgent &&
               run_trouble("fake failure", Harness::KimiCode).way == RunTrouble::Way::Retry &&
               run_trouble("Not logged in · 401", Harness::Codex).command == "codex login" &&
               run_trouble("The folder is not there: /work/gone", Harness::Codex).way == RunTrouble::Way::Folder &&
               run_trouble("Codex was not found: `codex` is not on PATH.", Harness::Codex).way == RunTrouble::Way::OtherAgent, "a failure's reason was missed");
    }
    expect(captain_question("All done.").empty(), "an answer that ends is not a question");
    expect(captain_question("I changed it. Keep the old session, or sign people out once?") == "Keep the old session, or sign people out once?", "the question was not cut out");
    expect(captain_question("Two ways:\n- **Which one do you want?**") == "Which one do you want?", "Markdown around a question stayed");
    expect(captain_question("See src/app.cpp for it. Ship v1.2?") == "Ship v1.2?", "a dot inside a word ended a sentence");
}

void library_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-captain-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "src");
    Workspace workspace(root);
    workspace.initialize();
    write_file(root / "src" / "total.ts", "const a = round(line)\n");
    const auto now = std::time(nullptr);
    CheckpointStore tasks(root);
    const auto id = tasks.begin("Checkout totals");
    write_file(root / "src" / "total.ts", "const a = roundTotal(sum)\n");
    VerificationCheck check;
    check.id = "1"; check.command = "npm test"; check.kind = "test"; check.status = VerificationStatus::Failed;
    check.output = "Tests:       1 failed, 41 passed, 42 total\n";
    tasks.finish(id, "complete", {check});

    ThreadStore store(root);
    auto totals = chat("t1", "Checkout totals are off by a cent", now - 100, "The rounding loses a cent in la sesión de pago", "I moved the rounding after the sum.");
    totals.has_last_run_close = true;
    totals.last_run_close.checkpoint_id = id;
    totals.last_run_close.files = {{"src/total.ts", 'M', 1, 1}};
    totals.last_run_close.team_note = "Rounding now happens once, on the total.";
    store.upsert(totals);
    store.upsert(chat("t2", "Login redirect", now - 50, "Fix the login redirect", "Done. Keep the old session, or sign people out once?"));
    auto old = chat("t3", "Old experiment", now - 40, "rounding in the archive", "Nothing.");
    old.archived = true;
    store.upsert(old);
    store.save();

    auto library = captain_read(root, {});
    expect(library.chats.size() == 2 && library.chats[0].id == "t2", "chats are read newest first, without the archived ones");
    expect(library.chats[1].proof == "1 of 42 tests failed" && library.chats[1].proof_failed && library.chats[1].changed && !library.chats[1].reviewed, "the task of a chat was not joined to it");
    expect(captain_read(root, {.archived = true}).chats.size() == 3, "archived chats were not read when asked");
    const auto none = captain_read(root, {.chats = false, .changes = false, .knowledge = false});
    expect(none.records.empty() && none.chats.empty(), "something was read that the settings leave out");

    const auto hits = captain_search(library, "rounding");
    expect(!hits.empty() && library.records[hits[0].record].kind == CaptainKind::Chat && hits[0].excerpt.find("ounding") != std::string::npos, "search did not find a word in a chat");
    expect(!captain_search(library, "sesion").empty(), "search must not need accents");
    expect(captain_search(library, "rounding zebra").empty(), "every word must be found");
    const auto change = captain_search(library, "roundTotal");
    expect(change.size() == 1 && library.records[change[0].record].kind == CaptainKind::Change && library.records[change[0].record].thread == "t1", "a changed line did not lead to its change and chat");
    const auto marked = captain_search(library, "cent");
    expect(!marked.empty() && marked[0].title_marks.size() == 1 && marked[0].title_marks[0].second == 4, "the match in the title was not marked");

    auto brief = captain_brief(library, now - 1000, now, {});
    expect(brief.needs.size() == 2 && brief.needs[0].why == CaptainNeed::Why::Question && brief.needs[1].why == CaptainNeed::Why::Checks, "a question and a failing test need the person");
    brief = captain_brief(library, now - 1000, now, {brief.needs[0].key});
    expect(brief.needs.size() == 1 && brief.since_last && brief.landed.size() == 1, "a need put away is one that landed");
    {
        // A turn of an automaton's (a heartbeat, a reading) is neither a thing that landed nor one that needs the person.
        auto with = library;
        CaptainChat beat;
        beat.id = "auto1";
        beat.title = "Automata · heartbeat: Keeper";
        beat.updated_at = now - 10;
        beat.automata = true;
        with.chats.insert(with.chats.begin(), beat);
        beat.id = "auto2";
        beat.failed = true;
        with.chats.insert(with.chats.begin(), beat);
        const auto same = captain_brief(with, now - 1000, now, {});
        const auto before = captain_brief(library, now - 1000, now, {});
        expect(same.needs.size() == before.needs.size() && same.landed.size() == before.landed.size(), "an automaton's turns are not counted in the brief");
    }
    expect(captain_headline(3, true, 2, 0) == "Three things landed while you were away. Two need you.", "headline: landed and needs");
    expect(captain_headline(0, false, 1, 0) == "One thing needs you.", "headline: only a need");
    expect(captain_headline(1, false, 0, 0) == "All quiet. Nothing needs you.", "headline: quiet");

    const CaptainCrew crew{{{"orchestrator", "Leads"}, {"code-reviewer", "Reviews"}}, {Harness::ClaudeCode, Harness::KimiCode}, Harness::ClaudeCode};
    const auto question = captain_ask(library, "Where did we leave the checkout rounding?", "", crew, now);
    expect(!question.sources.empty() && question.sources[0].thread == "t1", "the best source is not the first");
    expect(std::any_of(question.sources.begin(), question.sources.end(), [](const auto& source) { return source.kind == CaptainKind::Check; }), "a chat came without its checks");
    expect(question.prompt.find("[1] ") != std::string::npos && question.prompt.find("Where did we leave") != std::string::npos, "the prompt lacks its sources or question");
    expect(question.prompt.size() < 80000, "the prompt is too long for a command line");
    std::filesystem::remove_all(root);
}

void reply_tests() {
    std::vector<CaptainRecord> sources(3);
    sources[0].title = "a"; sources[1].title = "b"; sources[1].thread = "chat-b"; sources[2].title = "c";
    const CaptainCrew crew{{{"orchestrator", ""}, {"code-reviewer", ""}}, {Harness::ClaudeCode}, Harness::ClaudeCode};
    auto reply = captain_reply("The cause is found. [3]\n\nIt was rounding [3], you chose the total [1, 2]. Not `list[1]`, nor this [9].", sources, crew);
    expect(reply.headline == "The cause is found.", "the headline keeps its citation");
    expect(reply.sources.size() == 3 && reply.sources[0].title == "c" && reply.sources[1].title == "a", "sources are not numbered as they are cited");
    expect(reply.body == "It was rounding[¹](captain:1), you chose the total[²](captain:2)\u00A0[³](captain:3). Not `list[1]`, nor this.", "citations were not turned into links");
    reply = captain_reply("Fine.\n\nBoth.[1][2] More.", sources, crew);
    expect(reply.body == "Both.[¹](captain:1)\u00A0[²](captain:2) More.", "two citations in a row read as one number");
    reply = captain_reply("Fine.\n\nText.\n\n```ord", sources, crew);
    expect(reply.body == "Text.", "the start of a block showed while it streamed");
    const std::string orders = "Two orders.\n\nThe second waits.\n\n```orders\n{\"done\":\"tests pass\",\"orders\":["
        "{\"title\":\"Fix\",\"task\":\"Fix it\",\"kind\":\"build\",\"agent\":\"orchestrator\",\"chat\":2,\"files\":[\"src/a.ts\"]},"
        "{\"title\":\"Look\",\"task\":\"Look at refunds\",\"kind\":\"read\",\"agent\":\"nobody\",\"harness\":\"kimi\",\"needs\":[2,7]},"
        "{\"title\":\"Test\",\"task\":\"Add tests\",\"kind\":\"build\",\"files\":[\"src/\"]},"
        "{\"title\":\"Docs\",\"task\":\"Write\",\"kind\":\"build\",\"files\":[\"docs/a.md\"],\"needs\":[2]}]}\n```";
    reply = captain_reply(orders.substr(0, orders.size() - 20), sources, crew);
    expect(reply.plan.orders.empty() && reply.body == "The second waits.", "an unfinished block was shown or read");
    reply = captain_reply(orders, sources, crew);
    auto plan = reply.plan;
    expect(plan.orders.size() == 4 && plan.done == "tests pass", "the orders were not read");
    expect(plan.orders[0].thread == "chat-b", "an order did not find its chat");
    expect(plan.orders[1].agent.empty() && plan.orders[1].harness == Harness::ClaudeCode && plan.orders[1].read_only && plan.orders[1].needs.empty(), "an unknown agent, a missing harness or a wait for itself was kept");
    expect(plan.orders[2].needs == std::vector<int>{0}, "an order that changes the same folder must wait");
    expect(plan.orders[3].needs == std::vector<int>{1}, "orders with nothing in common must not wait");
    for (auto& order : plan.orders) order.state = "waiting";
    expect(captain_ready(plan) == std::vector<size_t>({0, 1}), "the first orders did not start");
    plan.orders[0].state = "failed"; plan.orders[1].state = "landed";
    expect(captain_ready(plan) == std::vector<size_t>{3} && plan.orders[2].state == "held", "an order went on after the one it needs failed");
    expect(captain_reply("```orders\nnot json\n```", sources, crew).plan.orders.empty(), "a broken block was not refused");
}

void creation_tests() {
    std::vector<CaptainRecord> sources(2);
    sources[1].thread = "chat-b";
    const CaptainCrew crew{{{"elentari", ""}, {"code-reviewer", ""}}, {Harness::ClaudeCode}, Harness::ClaudeCode, {}, {"decision:round-per-line", "fact:cookies"}};
    const std::string answer = "Here it is.\n\nThree things.\n\n```create\n{\"create\":["
        "{\"what\":\"knowledge\",\"title\":\"Round once, on the total\",\"reason\":\"A cent was lost.\",\"type\":\"decision\",\"source\":2},"
        "{\"what\":\"knowledge\",\"area\":\"src/cart\",\"about\":[\"nobody\"],\"conflicts\":[{\"id\":\"fact:cookies\",\"reason\":\"Because\"}],\"title\":\"Decisión: sólo céntimos\",\"type\":\"Decision\",\"replaces\":\"decision:round-per-line\"},"
        "{\"what\":\"design\",\"title\":\"Settings page\",\"brief\":\"Draw it\"},"
        "{\"what\":\"mission\",\"title\":\"Morning review\",\"schedule\":\"0 9 * * 1-5\",\"steps\":["
        "{\"id\":\"Read It\",\"kind\":\"read\",\"agent\":\"code-reviewer\",\"task\":\"Read\"},{\"id\":\"ok\",\"kind\":\"approval\",\"needs\":[\"Read It\"]},"
        "{\"id\":\"fix\",\"kind\":\"build\",\"agent\":\"nobody\",\"task\":\"Fix\",\"needs\":[\"ok\",\"Read It\"]}]},"
        "{\"what\":\"mission\",\"title\":\"Broken\",\"schedule\":\"whenever\",\"steps\":[{\"id\":\"a\",\"kind\":\"read\",\"task\":\"x\"}]},"
        "{\"what\":\"rocket\",\"title\":\"No\"}]}\n```";
    expect(captain_reply(answer.substr(0, answer.size() - 9), sources, crew).body == "Three things.", "an unfinished creation showed");
    expect(captain_reply("Fine.\n\nText.\n\n```cre", sources, crew).body == "Text.", "the start of a creation showed while it streamed");
    const auto reply = captain_reply(answer, sources, crew);
    expect(reply.creations.size() == 5 && reply.body == "Three things." && reply.plan.orders.empty(), "the creations were not read");
    const auto& fact = reply.creations[0].fact;
    expect(fact.id == "decision:round-once-on-the-total" && fact.source == "chat:chat-b" && fact.properties.at("rationale") == "A cent was lost." && fact.properties.at("status") == "accepted", "knowledge lost its id, source or reason");
    KnowledgeGraph::validate(fact);
    KnowledgeGraph::validate(reply.creations[1].fact);
    expect(reply.creations[1].fact.id == "decision:round-per-line", "a corrected record became a second one");
    expect(reply.creations[1].fact.properties.at("area") == "src/cart" && reply.creations[1].links.size() == 1 && knowledge_conflict(reply.creations[1].links[0]) &&
           reply.creations[1].links[0].id == "decision:round-per-line|conflicts_with|fact:cookies", "knowledge lost its part, or what it disagrees with");
    expect(reply.creations[2].brief == "Draw it", "the design lost its brief");
    const auto& mission = reply.creations[3].mission;
    expect(reply.creations[3].error.empty() && mission.recurrence.enabled && mission.steps.size() == 3 && mission.steps[0].id == "read-it" && mission.steps[0].mode == "ask", "the mission was not read");
    expect(mission.steps[2].agent == "orchestrator" && mission.steps[2].needs == std::vector<std::string>({"ok", "read-it"}) && mission.steps[2].prompt.find("${{ steps.read-it.output }}") != std::string::npos, "a step lost its agent, its needs or the report before it");
    expect(mission.steps[2].x > mission.steps[1].x && mission.steps[1].x > mission.steps[0].x, "the steps are not laid out");
    expect(!reply.creations[4].error.empty(), "a schedule that says nothing was accepted");
    expect(captain_mission_effects(mission) == "It changes files only after you approve.", "an approval before a build was missed");
    auto bold = mission;
    bold.steps[2].needs = {"read-it"};
    expect(captain_mission_effects(bold) == "It changes files without asking you first.", "a build without approval was not told");
    bold.steps.pop_back();
    expect(captain_mission_effects(bold).find("no files") != std::string::npos, "a mission that only reads was not told");

    const auto words = [](const char* cron) { EnduranceRecurrence when; when.expression = cron; return captain_schedule_words(when); };
    expect(words("0 9 * * 1-5") == "Weekdays at 09:00" && words("30 18 * * *") == "Every day at 18:30" && words("0 9 * * 1") == "Every Monday at 09:00" &&
           words("0 8 1 * *") == "On day 1 of each month at 08:00" && words("15 * * * *") == "Every hour, at 15 past" && words("*/10 * * * *") == "Every 10 minutes" &&
           words("0 9 * * 1,4") == "Every Monday, Thursday at 09:00" && words("5 4 * 2 *") == "On the schedule 5 4 * 2 *", "a schedule is misworded");
    EnduranceRecurrence daily;
    daily.expression = "0 9 * * *";
    const auto month = captain_runs_a_month(daily, local_time(2026, 12, 7, 10));
    expect(month == 30, "a daily schedule runs thirty times in thirty days");

    const auto root = std::filesystem::temp_directory_path() / ("stellar-captain-create-" + std::to_string(getpid()));
    std::filesystem::create_directories(root);
    Workspace workspace(root);
    workspace.initialize();
    auto other = fact;
    other.id = "fact:waiting";
    other.entity_type = "fact";
    workspace.knowledge().stage(other);
    captain_keep(workspace.knowledge(), fact);
    expect(workspace.knowledge().entities().size() == 1 && workspace.knowledge().staged().size() == 1, "keeping a record dropped what waits for review");
    auto edited = reply.creations[0];
    captain_edit_creation(edited, "Round once\n\nBecause it is right.\n");
    expect(edited.fact.name == "Round once" && edited.fact.properties.at("rationale") == "Because it is right." && edited.fact.id == fact.id, "knowledge could not be edited");
    const EnduranceStore store(root);
    const auto first = captain_save_mission(store, mission), second = captain_save_mission(store, mission);
    expect(first == "morning-review.yaml" && second == "morning-review-2.yaml", "a mission replaced another");
    const auto saved = store.load_workflows();
    expect(std::any_of(saved.begin(), saved.end(), [](const auto& one) { return one.name == "Morning review" && one.recurrence.enabled && !one.input_required && one.steps.size() == 3; }), "the mission did not come back from its file");
    auto again = reply.creations[3];
    captain_edit_creation(again, captain_creation_text(again));
    expect(again.error.empty() && again.mission.steps.size() == 3, "a mission's own text was refused");
    captain_edit_creation(again, "version: 1\nsteps: nonsense");
    expect(!again.error.empty() && captain_creation_text(again) == "version: 1\nsteps: nonsense", "a broken mission was accepted, or what was typed was lost");
    std::filesystem::remove_all(root);
}

void log_tests() {
    CaptainLibrary library;
    const auto monday = local_time(2026, 12, 7, 10);
    const auto add = [&](const char* id, std::vector<int> days, std::vector<std::string> files) -> CaptainChat& {
        CaptainChat item;
        item.id = id; item.title = id; item.files = std::move(files);
        for (const int day : days) item.sent.push_back(monday + day * 86400);
        item.updated_at = item.sent.back();
        library.chats.push_back(item);
        return library.chats.back();
    };
    add("review", {0, 1, 3}, {"src/ui/a.cpp", "src/ui/b.cpp", "README.md"});
    add("tabs", {1}, {"src/ui/c.cpp"}).question = "Which?";
    add("ask", {2}, {});
    add("old", {-9}, {"src/ui/d.cpp"});
    auto log = captain_log(library, monday + 6 * 86400, 7, {"ask"});
    expect(log.lanes.size() == 2 && log.lanes[0].name == "src/ui" && log.lanes[0].chats == 2, "chats were not gathered by what they changed");
    expect(log.lanes[0].rows.size() == 2 && log.lanes[0].rows[0].size() == 2 && log.lanes[0].rows[0][0].from == 0 && log.lanes[0].rows[0][0].to == 1 && log.lanes[0].rows[0][1].from == 3, "a chat's days were not joined into bars");
    expect(log.lanes[0].rows[1][0].state == CaptainBar::State::Waiting && log.lanes[1].rows[0][0].state == CaptainBar::State::Running, "bars do not say how their chat stands");
    expect(log.headline == "Mostly src/ui. One chat is left open.", "the log's headline is wrong");
    expect(captain_standup(library, log).find("- tabs (waiting for an answer)") != std::string::npos, "the stand-up note lacks a chat");
    expect(captain_log({}, monday, 7, {}).lanes.empty(), "an empty workspace has no lanes");
    expect(captain_when(monday, monday + 86400) == "yesterday" && captain_when(monday, monday + 3 * 86400) == "Monday" && captain_when(monday, monday + 22 * 86400) == "3 weeks ago", "dates are misworded");
}

void store_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-captain-store-" + std::to_string(getpid()));
    std::filesystem::create_directories(root);
    CaptainStore store(root);
    store.load();
    expect(store.last_seen == 0 && store.asked.empty(), "a new store is not empty");
    store.last_seen = 42;
    store.asked = {"one"};
    store.plan.done = "ok";
    store.plan.orders = {{.title = "a", .task = "b", .files = {"x"}, .state = "running"}, {.title = "c", .task = "d", .needs = {0}, .state = "landed"}};
    store.save();
    CaptainStore again(root);
    again.load();
    expect(again.last_seen == 42 && again.asked.size() == 1 && again.plan.orders.size() == 2 && again.plan.orders[1].needs.size() == 1, "the store did not come back");
    expect(again.plan.orders[0].state == "stopped" && !again.plan.live(), "an order cannot still run after a restart");
    write_file(root / ".stellar" / "captain.json", "{broken");
    again.load();
    expect(again.asked.empty(), "a damaged file was not left out");
    std::filesystem::remove_all(root);
}

void settings_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-captain-profile-" + std::to_string(getpid()));
    std::filesystem::create_directories(root);
    WorkspaceProfileStore profile(root);
    expect(profile.data.captain_harness == -1 && profile.data.captain_model == "haiku" && profile.data.captain_chats && !profile.data.captain_archived, "the Captain's defaults changed");
    profile.data.harness = 2;
    profile.data.captain_harness = 2;
    profile.data.captain_model = "opus";
    profile.data.captain_on_collision = false;
    profile.data.captain_workspaces = true;
    profile.save();
    const WorkspaceProfileStore again(root);
    expect(again.data.captain_harness == 2 && again.data.captain_model == "opus" && !again.data.captain_on_collision && again.data.captain_workspaces, "the Captain's settings did not come back");
    expect(again.data.harness == 2, "GitHub Copilot was forgotten as the harness");
    // Antigravity, the last harness of the list, is kept too, for new chats and for the Captain.
    {
        WorkspaceProfileStore last(root);
        last.data.harness = 6, last.data.captain_harness = 6;
        last.data.antigravity_model = "gemini-4-neon", last.data.antigravity_effort = "low";
        last.save();
        const WorkspaceProfileStore kept(root);
        expect(kept.data.harness == 6 && kept.data.captain_harness == 6 && kept.data.antigravity_model == "gemini-4-neon" && kept.data.antigravity_effort == "low", "Antigravity was forgotten as the harness");
    }
    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        question_tests();
        library_tests();
        reply_tests();
        creation_tests();
        log_tests();
        store_tests();
        settings_tests();
        std::cout << "All captain tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
