#include "antigravity.hpp"
#include "terminal.hpp"
#include "codex.hpp"
#include "live.hpp"
#include "solo.hpp"
#include "file_tree.hpp"
#include "folders.hpp"
#include "code_outline.hpp"
#include "review.hpp"
#include "place.hpp"
#include "markdown_lines.hpp"
#include "handoff.hpp"
#include "chatter.hpp"
#include "shortcut_text.hpp"
#include "checkpoints.hpp"
#include "claude.hpp"
#include "compare.hpp"
#include "composer.hpp"
#include "diff.hpp"
#include "missions.hpp"
#include "notifications.hpp"
#include "profile.hpp"
#include "recall.hpp"
#include "recovery.hpp"
#include "run_digest.hpp"
#include "catalog.hpp"
#include "session.hpp"
#include "tesseract_document.hpp"
#include "tesseract_export.hpp"
#include "encore.hpp"
#include "endurance.hpp"
#include "pricing.hpp"
#include "threads.hpp"
#include "verification.hpp"
#include "voice.hpp"
#include "agent_maker.hpp"
#include "workspace.hpp"
#include "insignia.hpp"
#include "commands.hpp"

#include <csignal>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <unistd.h>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void workspace_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-core-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::Workspace workspace(root);
    std::filesystem::create_directories(root);
    workspace.initialize();

    expect(workspace.agents_root() == root / ".stellar" / "agents", "shared agent directory was not selected");
    expect(workspace.agents().size() == 3, "default agents were not created");
    for (const auto& agent : workspace.agents()) {
        expect(agent.orchestrator == (agent.name == "orchestrator"), "only the default orchestrator leads a team");
        expect(agent.category == (agent.name == "code-reviewer" ? "Quality" : agent.name == "wiki-curator" ? "Writing" : ""),
            "the default agents carry their kind");
    }
    {
        // A workflow's "orchestrator" is the workspace's lead, whatever the lead is called.
        auto agents = workspace.agents();
        expect(stellar::Workspace::resolve_agent(agents, "code-reviewer") == "code-reviewer", "a named agent was not kept");
        expect(stellar::Workspace::resolve_agent(agents, "orchestrator") == "orchestrator", "the default lead was not found");
        for (auto& agent : agents) if (agent.name == "orchestrator") agent.name = "elentari";
        expect(stellar::Workspace::resolve_agent(agents, "orchestrator") == "elentari", "orchestrator did not name the renamed lead");
        for (auto& agent : agents) agent.orchestrator = false;
        expect(stellar::Workspace::resolve_agent(agents, "orchestrator").empty(), "a workspace without a lead resolved orchestrator");
        expect(stellar::Workspace::resolve_agent(agents, "nobody").empty(), "an unknown agent resolved");
    }
    {
        const std::string agent = "---\nname: scout\n\ntools: Read, \norchestrator: \n---\nLook around.\n\n";
        const auto keys = stellar::agent_completions(agent, 2, "");
        expect(keys.size() == 4 && keys[0].text == "description: " && keys[1].text == "disallowedTools: " && keys[2].text == "category: ",
            "missing attributes were not proposed");
        const auto kinds = stellar::agent_completions("---\nname: scout\ncategory: \n---\n", 2, "category: ");
        expect(!kinds.empty() && kinds.front().text == "Build", "agent categories were not proposed");
        const auto tools = stellar::agent_completions(agent, 3, "tools: Read, ");
        expect(!tools.empty() && tools[0].text == "Grep", "tools already listed were proposed again");
        const auto roles = stellar::agent_completions(agent, 4, "orchestrator: ");
        expect(roles.size() == 2 && roles[0].text == "true", "orchestrator values were not proposed");
        expect(stellar::agent_completions(agent, 7, "").empty(), "attributes were proposed in the instructions");
        expect(stellar::agent_completions("No attributes\n\n", 1, "").empty(), "attributes were proposed without frontmatter");
    }
    {
        const std::string plain = "---\nname: scout\ndescription: Looks\n---\nicon: not this line\n";
        const auto with = stellar::with_agent_icon(plain, "compass");
        expect(with == "---\nname: scout\ndescription: Looks\nicon: compass\n---\nicon: not this line\n", "the icon was not written");
        expect(stellar::with_agent_icon(with, "team").find("icon: team\n---") != std::string::npos && stellar::with_agent_icon(with, "team").find("compass") == std::string::npos, "the icon was not replaced");
        expect(stellar::with_agent_icon(with, "") == plain, "the icon was not taken out");
        const std::string folded = "---\nname: scout\ndescription: >\n  Looks\n  around\ntools: Read\n---\nBody\n";
        expect(stellar::with_agent_icon(folded, "compass") == "---\nname: scout\ndescription: >\n  Looks\n  around\nicon: compass\ntools: Read\n---\nBody\n", "a description of several lines was cut");
        expect(stellar::with_agent_icon("No attributes\n", "compass") == "No attributes\n" && stellar::with_agent_icon("---\nname: a\n", "compass") == "---\nname: a\n", "a file that is no definition was changed");
        for (const auto& icon : stellar::agent_icons()) expect(std::filesystem::exists(std::filesystem::path(STELLAR_IDE_UI_DIR) / "icons" / (std::string(icon.name) + ".png")), "an icon has no picture");
    }
    const auto agent = workspace.create_agent("Security Reviewer");
    expect(agent.name == "security-reviewer", "agent name was not normalized");
    const auto note = workspace.create_note("Architecture");
    expect(std::filesystem::exists(note.path), "wiki note was not created");
    stellar::write_file(note.path, "# Architecture\n\nSee [[Home]] and [[Decisions|ADR index]].\n");
    stellar::write_file(root / ".stellar" / "wiki" / "Home.md", "# Home\n\n[[Architecture]]\n");

    const auto notes = workspace.wiki_notes();
    const auto architecture = std::find_if(notes.begin(), notes.end(), [](const auto& item) {
        return item.title == "Architecture";
    });
    expect(architecture != notes.end(), "wiki note was not indexed");
    expect(architecture->links.size() == 2, "wiki links were not extracted");
    expect(architecture->backlinks.size() == 1 && architecture->backlinks[0] == "Home", "backlinks were not indexed");
    {
        // A note renamed: its file, its heading, and the links to it, aliases kept.
        auto home = std::find_if(notes.begin(), notes.end(), [](const auto& item) { return item.title == "Home"; });
        expect(home != notes.end(), "the Home note was not indexed");
        const auto renamed = workspace.rename_note(*home, "  Start here ");
        expect(renamed.title == "Start here" && std::filesystem::exists(renamed.path) && !std::filesystem::exists(home->path), "the note was not renamed");
        expect(stellar::read_file(renamed.path).rfind("# Start here\n", 0) == 0, "the note's heading did not follow its name");
        const auto linked = stellar::read_file(note.path);
        expect(linked.find("[[Start here]]") != std::string::npos && linked.find("[[Home]]") == std::string::npos && linked.find("[[Decisions|ADR index]]") != std::string::npos, "a link to the note was not renamed");
        bool refused = false;
        try { workspace.rename_note(renamed, "architecture"); } catch (const std::exception&) { refused = true; }
        expect(refused, "a name taken by another note was accepted");
        refused = false;
        try { workspace.rename_note(renamed, "a/b"); } catch (const std::exception&) { refused = true; }
        expect(refused, "a name with a slash was accepted");
        const auto back = workspace.rename_note(renamed, "Home");
        expect(back.title == "Home" && stellar::read_file(note.path).find("[[Home]]") != std::string::npos, "the note did not take its name back");
    }
    expect(stellar::Workspace::expand_wiki_links("See [[Home|start]].") == "See [start](wiki:Home).", "wiki link expansion failed");
    expect(stellar::Workspace::expand_wiki_links("[[Session Expiry]]") == "[Session Expiry](wiki:Session%20Expiry)",
           "wiki link targets were not URL encoded");

    const auto proposal = workspace.validate_proposal("Test", {{"Architecture.md", "# New\n"}});
    expect(proposal.edits.size() == 1, "wiki proposal was not validated");
    expect(stellar::Workspace::diff(proposal.edits[0].before, proposal.edits[0].after).find("+ # New") != std::string::npos,
           "wiki diff did not contain the addition");
    workspace.apply_proposal(proposal);
    expect(stellar::read_file(note.path) == "# New\n", "wiki proposal was not applied");

    bool rejected = false;
    try {
        workspace.validate_proposal("Unsafe", {{"../outside.md", "no"}});
    } catch (const std::exception&) {
        rejected = true;
    }
    expect(rejected, "wiki path traversal was accepted");

    stellar::write_file(note.path, "changed after review");
    rejected = false;
    try {
        workspace.apply_proposal(proposal);
    } catch (const std::exception&) {
        rejected = true;
    }
    expect(rejected, "stale wiki proposal overwrote a note");
    std::filesystem::remove_all(root);
}

void agent_definition_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-agent-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::Workspace workspace(root);
    stellar::write_file(root / ".claude" / "agents" / "orchestrator.md",
        "---\nname: orchestrator\ndescription: Custom lead\n---\nCustom orchestrator\n");
    workspace.initialize();

    const auto shared_orchestrator = workspace.agents_root() / "orchestrator.md";
    expect(std::filesystem::exists(shared_orchestrator), "legacy orchestrator was not migrated");
    expect(!std::filesystem::exists(root / ".claude" / "agents" / "orchestrator.md"), "migrated agent still has a legacy source");
    expect(stellar::read_file(shared_orchestrator).find("Custom orchestrator") != std::string::npos,
           "migration replaced the existing agent prompt");

    stellar::write_file(workspace.agents_root() / "reviewer.md",
        "---\nname: reviewer\ndescription: Reviews code\ntools:\n  - Read\n  - Grep\ndisallowedTools: [Write, Edit]\n---\nReport findings.\n");
    const auto definitions = nlohmann::json::parse(stellar::claude_agents_json(workspace.agents()));
    expect(definitions["orchestrator"]["description"] == "Custom lead", "Claude description conversion failed");
    expect(definitions["orchestrator"]["prompt"] == "Custom orchestrator\n", "Claude prompt conversion failed");
    expect(definitions["wiki-curator"]["tools"].size() == 3 && definitions["wiki-curator"]["tools"][0] == "Read",
           "comma-separated tools were not converted");
    expect(definitions["reviewer"]["tools"].size() == 2 && definitions["reviewer"]["tools"][1] == "Grep",
           "YAML tool list was not converted");
    expect(definitions["reviewer"]["disallowedTools"].size() == 2 && definitions["reviewer"]["disallowedTools"][1] == "Edit",
           "inline tool list was not converted");

    workspace.delete_agent(workspace.agents_root() / "reviewer.md");
    expect(!std::filesystem::exists(workspace.agents_root() / "reviewer.md"), "custom agent was not deleted");

    stellar::write_file(root / ".stellar" / "outside.md", "do not delete");
    bool rejected = false;
    try {
        workspace.delete_agent(workspace.agents_root() / "../outside.md");
    } catch (const std::exception&) {
        rejected = true;
    }
    expect(rejected && std::filesystem::exists(root / ".stellar" / "outside.md"), "agent path traversal was accepted");

    for (const auto* name : {"orchestrator.md", "code-reviewer.md", "wiki-curator.md"}) {
        rejected = false;
        try {
            workspace.delete_agent(workspace.agents_root() / name);
        } catch (const std::exception&) {
            rejected = true;
        }
        expect(rejected && std::filesystem::exists(workspace.agents_root() / name), "built-in agent was not protected");
    }

    stellar::write_file(root / ".claude" / "agents" / "orchestrator.md", "conflicting legacy copy");
    workspace.initialize();
    expect(stellar::read_file(shared_orchestrator).find("Custom orchestrator") != std::string::npos,
           "conflicting legacy agent overwrote the shared source");
    std::filesystem::remove_all(root);
}

void knowledge_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-knowledge-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::KnowledgeGraph graph(root / "wiki");
    const stellar::GraphOperation alpha{stellar::GraphOpKind::UpsertEntity, "repo-alpha", "repository", "repo-alpha", "", "", "wiki/Architecture.md", 1.0, {{"role", "ingestion"}}};
    const stellar::GraphOperation beta{stellar::GraphOpKind::Relate, "repo-alpha|depends_on|repo-beta", "depends_on", "", "repo-alpha", "repo-beta", "wiki/Architecture.md", 0.9, {}};
    graph.stage(alpha);
    graph.stage({stellar::GraphOpKind::UpsertEntity, "repo-beta", "repository", "repo-beta", "", "", "wiki/Architecture.md", 1.0, {{"role", "queries"}}});
    graph.apply(graph.staged(), graph.revision());
    graph.stage(beta);
    graph.apply(graph.staged(), graph.revision());

    const auto stats = graph.stats();
    expect(stats.entities == 2 && stats.relations == 1 && stats.staged == 0, "graph apply/staging counts are wrong");
    const auto context = graph.context("repo-alpha");
    expect(context.find("role=ingestion") != std::string::npos, "graph context missed entity properties");
    expect(context.find("INFER repo-alpha -depends_on(depth=1)-> repo-beta") != std::string::npos,
           "transitive inference missing from graph context");
    expect(context.find("source=wiki/Architecture.md") != std::string::npos, "provenance missing from graph context");

    bool rejected = false;
    try {
        graph.apply({alpha}, "stale-revision");
    } catch (const std::exception&) {
        rejected = true;
    }
    expect(rejected, "stale graph revision was accepted");
    rejected = false;
    try {
        graph.apply(std::vector<stellar::GraphOperation>{{stellar::GraphOpKind::Relate, "bad|depends_on|missing", "depends_on", "", "bad", "missing", "test", 1.0, {}}}, graph.revision());
    } catch (const std::exception&) {
        rejected = true;
    }
    expect(rejected, "relation with missing endpoint was accepted");
    expect(graph.stats().relations == 1, "failed relation changed graph state");
    expect(graph.forget("repo-alpha"), "accepted entity could not be forgotten");
    expect(graph.stats().entities == 1 && graph.stats().relations == 0, "forget did not clean touching relations");
    expect(!graph.forget("missing"), "forgetting an unknown record reported success");
    stellar::KnowledgeGraph reloaded(root / "wiki");
    expect(reloaded.stats().entities == 1 && reloaded.stats().relations == 0, "forget did not persist atomically");

    stellar::KnowledgeGraph vectors(root / "vectors");
    vectors.stage({stellar::GraphOpKind::UpsertEntity, "run:renewal", "episode", "Token renewal", "", "", "run:renewal", 1.0,
        {{"transcript", "Renewal extends authentication credentials."}}});
    vectors.stage({stellar::GraphOpKind::UpsertEntity, "run:deploy", "episode", "Deployment", "", "", "run:deploy", 1.0,
        {{"transcript", "Packaging a release for production."}}});
    vectors.apply(vectors.staged(), vectors.revision());
    expect(vectors.context("renewing login").find("run:renewal") != std::string::npos,
           "deterministic local vectors did not recall a morphological paraphrase");
    expect(vectors.context("renewing login", 8, false).empty(), "disabling vector recall did not restore lexical-only matching");
    std::filesystem::remove_all(root);
}

void memory_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-memory-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    stellar::Workspace workspace(root);
    workspace.initialize();

    workspace.stage_run_episode("session-1", "Fix authentication timeout", "Kimi Code",
        "USER:\nFix authentication timeout\n\nASSISTANT:\nUpdated token refresh logic.", "completed");
    workspace.stage_run_episode("session-1", "Authentication timeout fix", "Kimi Code",
        "USER:\nFix authentication timeout\n\nASSISTANT:\nUpdated token refresh logic.", "completed");
    const auto staged = workspace.knowledge().staged();
    expect(staged.size() == 1 && staged[0].entity_type == "episode", "completed run did not stage an episode");
    expect(staged[0].name == "Authentication timeout fix", "a re-staged episode did not replace the earlier version");
    expect(staged[0].properties.at("memory") == "episodic" && staged[0].properties.at("session_id") == "session-1",
           "episode metadata is incomplete");
    workspace.knowledge().apply(staged, workspace.knowledge().revision());

    auto stats = workspace.knowledge().stats();
    expect(stats.entities == 1 && stats.episodes == 1 && stats.staged == 0, "accepted episode was not persisted");
    const auto recalled = workspace.knowledge_context("authentication timeout");
    expect(recalled.find("Updated token refresh logic") != std::string::npos && recalled.find("episode") != std::string::npos,
           "relevant episode was not recalled");

    workspace.stage_run_episode("session-1", "Fix authentication timeout", "Kimi Code",
        "USER:\nFix authentication timeout\n\nASSISTANT:\nAdjusted refresh expiry.", "completed");
    workspace.knowledge().apply(workspace.knowledge().staged(), workspace.knowledge().revision());
    stats = workspace.knowledge().stats();
    expect(stats.entities == 1 && stats.episodes == 1, "resumed session duplicated its episode");
    expect(workspace.knowledge_context("refresh expiry").find("Adjusted refresh expiry") != std::string::npos,
           "resumed session did not update remembered content");

    stellar::KnowledgeGraph reloaded(workspace.wiki_root());
    expect(reloaded.stats().episodes == 1, "episode did not survive graph reload");
    expect(reloaded.context("authentication").find("run:session-1") != std::string::npos,
           "reloaded episode could not be retrieved");

    workspace.stage_run_episode("session-2", "Large memory", "Claude Code", std::string(20'000, 'x'), "completed");
    const auto bounded = workspace.knowledge().staged();
    expect(bounded.size() == 1 && bounded[0].properties.at("transcript").size() <= 16'000,
           "episode transcript was not bounded");
    std::filesystem::remove_all(root);
}

void composer_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-composer-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::write_file(root / ".agents" / "skills" / "test-skill" / "SKILL.md",
        "---\nname: test-skill\ndescription: Test workflow\n---\nFollow the test workflow.\n");
    stellar::write_file(root / "src" / "main.cpp", "int main() {}\n");
    stellar::write_file(root / "docs" / "with space.md", "# Test\n");
    stellar::write_file(root / "build" / "ignored.cpp", "ignored\n");
    stellar::write_file(root / ".stellar" / "threads.json", "sentinel\n");
    stellar::write_file(root / "src" / "main", std::string("\xCF\xFA\xED\xFE\x07\0\0\x01", 8));
    stellar::write_file(root / "target" / "debug.txt", "cargo output\n");

    stellar::ComposerIndex index;
    index.set_workspace(root);
    index.refresh();
    const auto skills = index.skills("test", false);
    expect(skills.size() == 1 && skills[0].text == "test-skill" && skills[0].detail == "Test workflow",
           "project skill completion failed");
    const auto namespaced = index.skills("test", true);
    expect(namespaced.size() == 1 && namespaced[0].text == "test-skill", "namespaced skill completion failed");
    {
        // Claude Code's skills (.claude/skills) are offered too, as /name, and a message names them.
        stellar::write_file(root / ".claude" / "skills" / "polish" / "SKILL.md", "---\nname: polish\ndescription: Polish the UI\n---\nDo it.\n");
        index.refresh();
        const auto plain = index.skills("", false, true);
        expect(std::any_of(plain.begin(), plain.end(), [](const auto& item) { return item.text == "polish"; }), "a .claude skill was not offered as /name");
        const auto asked = index.asked_skills("/polish the header, then /skill:test-skill and x/polish and /nothing");
        expect(asked.size() == 2 && asked[0].first == "polish" && asked[0].second.filename() == "SKILL.md" && asked[1].first == "test-skill",
               "the skills a message asks for were not found");
        // What a skill takes: its argument-hint, and the commands its table lists, links and headers left out.
        stellar::write_file(root / ".claude" / "skills" / "design" / "SKILL.md",
            "---\nname: design\ndescription: Design work\nargument-hint: \"[command] [target]\"\n---\n| Command | Category | Description | Reference |\n|---|---|---|---|\n"
            "| `critique [target]` | Evaluate | UX design review with heuristic scoring | [reference/critique.md](reference/critique.md) |\n"
            "| `init` | Build | Capture durable product context | [reference/init.md](reference/init.md) |\n| `Not A Command` | x | y |\n");
        index.refresh();
        const auto arguments = index.skill_arguments("design");
        expect(arguments.size() == 3 && arguments[0].name.empty() && arguments[0].takes == "[command] [target]" &&
               arguments[1].name == "critique" && arguments[1].takes == "[target]" && arguments[1].detail == "UX design review with heuristic scoring" &&
               arguments[2].name == "init" && arguments[2].takes.empty() && index.skill_arguments("skill:design").size() == 3 && index.skill_arguments("polish").empty(),
               "a skill's commands were not read from its SKILL.md");
        std::filesystem::remove_all(root / ".claude");
        index.refresh();
    }
    const auto files = index.files("src/", "ma");
    expect(files.size() == 1 && files[0].text == "main.cpp" && files[0].detail == "src",
           "nested workspace file completion failed");
    expect(!index.has_file("build/ignored.cpp"), "build output leaked into file completion");
    expect(!index.has_file("src/main") && !index.has_file("target/debug.txt"),
           "a compiled binary or build directory leaked into file completion");
    const auto mentions = index.mentions("Read @src/main.cpp and @\"docs/with space.md\"");
    expect(mentions.size() == 2 && mentions[0].filename() == "main.cpp" && mentions[1].filename() == "with space.md",
           "workspace resource mentions were not extracted");
    const auto details = index.mention_details("Read @src/main.cpp and @\"docs/with space.md\"");
    expect(details.size() == 2 && details[0].bytes > 0 && details[0].tokens >= 1 && details[1].tokens >= 1,
           "attachment token estimates are incorrect");
    expect(index.strip_mention("Read @src/main.cpp and @\"docs/with space.md\"", "src/main.cpp") == "Read and @\"docs/with space.md\"",
           "single attachment removal damaged the remaining prompt");
    expect(index.strip_mention("@src/main.cpp explains it", "src/main.cpp") == "explains it" &&
           index.strip_mention("Explain @src/main.cpp", "src/main.cpp") == "Explain",
           "a mention at either end left a stray space");
    expect(index.mentions("Read @../outside.cpp").empty(), "outside file mention was accepted");
    expect(index.strip_mentions("Read @src/main.cpp and @\"docs/with space.md\" then @../outside.cpp") ==
           "Read and then @../outside.cpp", "valid context mentions were not removed safely");
    // Short mentions: a file's name alone when no other file ends so, and back in full to send.
    expect(index.resolve_mention("main.cpp") == "src/main.cpp" && index.resolve_mention("src/main.cpp") == "src/main.cpp",
           "a short mention did not resolve to its file");
    expect(index.resolve_mention("ain.cpp").empty() && index.resolve_mention("nothing.cpp").empty(),
           "a part of a name or a missing file resolved");
    expect(index.short_mention("src/main.cpp") == "main.cpp", "a mention was not shortened to its name");
    expect(index.mentions("Read @main.cpp").size() == 1 && index.mention_details("Read @main.cpp").size() == 1,
           "a short mention was not attached");
    expect(index.expand_mentions("Read @main.cpp and @\"with space.md\" now") ==
           "Read @src/main.cpp and @\"docs/with space.md\" now", "short mentions were not written in full");
    expect(index.strip_mention("Read @main.cpp now", "src/main.cpp") == "Read now", "a short mention was not removed");
    stellar::write_file(root / "tests" / "main.cpp", "int main() { return 1; }\n");
    index.refresh();
    expect(index.resolve_mention("main.cpp").empty() && index.short_mention("src/main.cpp") == "src/main.cpp",
           "a name two files share resolved to one of them");
    std::filesystem::remove(root / "tests" / "main.cpp");
    index.refresh();
    expect(index.search_files("MAIN").size() == 1, "case-insensitive file search failed");
    const auto matches = index.search_content("INT MAIN");
    expect(matches.size() == 1 && matches[0].path == "src/main.cpp" && matches[0].line == 1,
           "global content search returned the wrong location");
    expect(index.search_content("sentinel").empty(), "Stellar state leaked into global search");
    std::filesystem::remove_all(root);
}

void verification_tests() {
    expect(stellar::verification_command_kind("ctest --output-on-failure") == "test", "ctest was not recognized");
    expect(stellar::verification_command_kind("cmake --build build") == "build", "CMake build was not recognized");
    expect(stellar::verification_command_kind("cc -Wall -Wextra -o main main.c") == "build", "a plain C compiler call was not recognized");
    expect(stellar::verification_command_kind("clang -o tool tool.c && ./tool") == "build", "a clang compile was not recognized");
    expect(stellar::verification_command_kind("ls src/cc") != "build", "a path containing cc was taken for a compiler");
    expect(stellar::verification_command_kind("cmake --build build && ctest") == "test", "combined build and test was not recognized");
    expect(stellar::verification_command_kind("npm run test") == "test", "npm test was not recognized");
    expect(stellar::verification_command_kind("cat docs/testing.md").empty(), "unrelated command became a verification check");

    expect(stellar::verification_command_kind("bun test src") == "test" && stellar::verification_command_kind("npx vitest run") == "test" &&
           stellar::verification_command_kind("make test") == "test" && stellar::verification_command_kind("npx astro build") == "build", "a common check was not recognized");
    expect(stellar::tool_command(R"({"command":"ctest --test-dir build","description":"Run the tests"})") == "ctest --test-dir build" &&
           stellar::tool_command(R"({"file_path":"a"})").empty() && stellar::tool_command("not json").empty(), "the command of a tool call was not read");
    const auto counts = [](const std::string& output, int passed, int failed) {
        const auto found = stellar::parse_test_counts(output);
        expect(found.known && found.passed == passed && found.failed == failed, ("test totals were misread: " + output).c_str());
    };
    counts("100% tests passed, 0 tests failed out of 8\n", 8, 0);
    counts("88% tests passed, 1 tests failed out of 8\n", 7, 1);
    counts("===== 2 failed, 40 passed, 1 skipped in 3.21s =====\n", 40, 2);
    counts("5 passed in 0.10s\n", 5, 0);
    counts("test result: ok. 12 passed; 0 failed; 0 ignored\ntest result: FAILED. 3 passed; 1 failed; 0 ignored\n", 15, 1);
    counts("Tests:       1 failed, 41 passed, 42 total\n", 41, 1);
    counts("\x1b[2m      Tests \x1b[22m \x1b[1m\x1b[31m2 failed\x1b[39m\x1b[22m | \x1b[32m9 passed\x1b[39m (11)\n", 9, 2);
    counts("  12 passing (34ms)\n  2 failing\n", 12, 2);
    counts(" 7 pass\n 1 fail\n", 7, 1);
    counts("Ran 9 tests in 0.004s\n\nFAILED (failures=2, errors=1)\n", 6, 3);
    counts("Passed!  - Failed:     0, Passed:    12, Skipped:     0, Total:    12\n", 12, 0);
    counts("--- PASS: TestA (0.00s)\n--- FAIL: TestB (0.00s)\nFAIL\n", 1, 1);
    expect(!stellar::parse_test_counts("nothing to see").known, "totals were invented");
    using stellar::VerificationStatus;
    const auto proof = stellar::prove({{"1", "ctest", "test", VerificationStatus::Failed, "50% tests passed, 1 tests failed out of 2"},
        {"2", "make", "build", VerificationStatus::Passed, ""}, {"3", "ctest", "test", VerificationStatus::Passed, "100% tests passed, 0 tests failed out of 2"}});
    expect(proof.ok() && proof.failing == -1 && stellar::test_words(proof) == "2 tests passed" && stellar::build_words(proof) == "Build passed", "a fixed test still counted as failed");
    {
        // The run in the picture: the suite listed, run with -j2 (one fails), that test alone, then the whole suite another way.
        counts("100% tests passed out of 10\n", 10, 0);
        const std::string failed = "90% tests passed, 1 tests failed out of 10\n\nThe following tests FAILED:\n\t  6 - remote-tests (Failed)\nErrors while running CTest\n";
        std::vector<stellar::VerificationCheck> run{{"1", "ctest --test-dir build -N", "test", VerificationStatus::Passed, "Total Tests: 10"},
            {"2", "ctest --test-dir build --output-on-failure -j2", "test", VerificationStatus::Failed, failed}};
        auto still = stellar::prove(run);
        expect(!still.ok() && still.failing == 1 && stellar::test_words(still) == "1 of 10 tests failed" && stellar::proof_detail(still) == "remote-tests", "the failing test was not named");
        run.push_back({"3", "ctest --test-dir build -R '^remote-tests$' --output-on-failure", "test", VerificationStatus::Passed, "1/1 Test #6: remote-tests ....   Passed   12.56 sec\n\n100% tests passed out of 1"});
        auto alone = stellar::prove(run);
        expect(alone.ok() && alone.failing == -1 && stellar::test_words(alone) == "10 tests passed" && stellar::proof_detail(alone) == "remote-tests failed once, then passed", "a test that passed by itself still counted as failed");
        run.push_back({"4", "ctest --test-dir build --output-on-failure 2>&1 | tail -20", "test", VerificationStatus::Passed, "100% tests passed out of 10"});
        auto whole = stellar::prove(run);
        expect(whole.ok() && stellar::test_words(whole) == "10 tests passed" && stellar::proof_detail(whole) == "remote-tests failed once, then passed", "the suite run another way did not replace the one that failed");
        run.push_back({"5", "ctest --test-dir build", "test", VerificationStatus::Failed, failed});
        auto back = stellar::prove(run);
        expect(!back.ok() && back.failing == 4 && back.recovered.empty() && stellar::proof_detail(back) == "remote-tests", "a test that fails at the end was called recovered");
        // Another folder is another suite, and a failure there is not answered by this one.
        expect(!stellar::prove({{"1", "ctest --test-dir a", "test", VerificationStatus::Failed, failed}, {"2", "ctest --test-dir b", "test", VerificationStatus::Passed, "100% tests passed out of 3"}}).ok(), "a failure was answered by another suite");
        expect(stellar::verification_suite("cmake --build build -j16 2>&1 | grep error") == "cmake --build build", "a build's -j or pipe changed its suite");
        expect(stellar::verification_suite("make && make test || true") == "make && make test || true", "|| was taken for a pipe");
        expect(stellar::failed_tests("FAILED tests/a.py::test_one - assert 1\ntest parser::eof ... FAILED\n--- FAIL: TestB (0.00s)\n").size() == 3, "failed tests of other runners were not named");
    }
    const auto broken = stellar::prove({{"1", "ctest | tail", "test", VerificationStatus::Passed, "88% tests passed, 1 tests failed out of 8"}});
    expect(!broken.ok() && broken.failing == 0 && stellar::test_words(broken) == "1 of 8 tests failed", "a failure behind a pipe was missed");

    const auto diagnostics = stellar::parse_diagnostics(
        "src/main.cpp:4:9: error: expected semicolon\n"
        "src/main.cpp:8: warning: unused value\n"
        "  File \"tests/test_app.py\", line 17, in test_answer\n"
        "  --> src/lib.rs:12:5\n");
    expect(diagnostics.size() == 4, "diagnostics were not parsed");
    expect(diagnostics[0].path == "src/main.cpp" && diagnostics[0].line == 4 && diagnostics[0].column == 9 &&
           diagnostics[0].severity == "error", "native diagnostic fields are incorrect");
    expect(diagnostics[1].severity == "warning", "warning severity was not preserved");
    expect(diagnostics[2].path == "tests/test_app.py" && diagnostics[2].line == 17,
           "Python diagnostic location is incorrect");
    expect(diagnostics[3].path == "src/lib.rs" && diagnostics[3].column == 5,
           "Rust diagnostic location is incorrect");

    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-verification-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    stellar::CheckpointStore store(root);
    const auto id = store.begin("Run regression checks");
    const std::vector<stellar::VerificationCheck> checks = {
        {"tool-1", "ctest --output-on-failure", "test", stellar::VerificationStatus::Failed,
         "src/main.cpp:4:9: error: expected semicolon\n"}
    };
    const auto checkpoint = store.finish(id, "complete", checks);
    expect(checkpoint.changes.empty() && checkpoint.checks.size() == 1,
           "verification-only checkpoint has incorrect contents");
    expect(std::filesystem::exists(root / ".stellar" / "checkpoints" / id / "checkpoint.json"),
           "verification-only checkpoint was not retained");
    stellar::CheckpointStore loaded(root);
    loaded.load();
    expect(loaded.checkpoints().size() == 1 && loaded.find(id)->checks[0].status == stellar::VerificationStatus::Failed &&
           loaded.find(id)->checks[0].output == checks[0].output,
           "verification results did not survive reload");
    const auto passed = stellar::run_verification_command("tool-1", "printf 'RERUN_OK\\n'", root);
    expect(passed.status == stellar::VerificationStatus::Passed && passed.output.find("RERUN_OK") != std::string::npos,
           "passing rerun returned the wrong result");
    const auto failed = stellar::run_verification_command("tool-1", "exit 3", root);
    expect(failed.status == stellar::VerificationStatus::Failed, "failing rerun returned the wrong result");
    store.update_check(id, passed);
    stellar::CheckpointStore updated(root);
    updated.load();
    expect(updated.find(id)->checks[0].status == stellar::VerificationStatus::Passed &&
           updated.find(id)->checks[0].output == passed.output, "rerun result did not persist");
    std::filesystem::remove_all(root);
}

void checkpoint_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-checkpoint-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::write_file(root / "src" / "main.cpp", "int main() { return 0; }\n");
    stellar::write_file(root / "src" / "obsolete.txt", "remove me\n");
    stellar::CheckpointStore store(root);
    const auto id = store.begin("Update source files");
    stellar::write_file(root / "src" / "main.cpp", "int main() { return 1; }\n");
    stellar::write_file(root / "src" / "created.txt", "new file\n");
    stellar::write_file(root / "build" / "ignored.txt", "build output\n");
    std::filesystem::remove(root / "src" / "obsolete.txt");
    stellar::write_file(root / "src" / "program", std::string("\x7f" "ELF\x02\x01\x01\0", 8));
    stellar::write_file(root / "src" / "unit.o", "object code\n");

    const auto checkpoint = store.finish(id, "complete");
    expect(checkpoint.changes.size() == 3, "checkpoint did not detect added, modified, and deleted files");
    expect(store.diff(id, "src/main.cpp").find("+int main() { return 1; }") != std::string::npos,
           "checkpoint source diff is missing the modification");
    expect(store.diff(id, "src/created.txt").find("+new file") != std::string::npos,
           "checkpoint source diff is missing the addition");
    expect(std::none_of(checkpoint.changes.begin(), checkpoint.changes.end(), [](const auto& change) {
        return change.path.find("build/") == 0;
    }), "build output leaked into a checkpoint");
    expect(std::none_of(checkpoint.changes.begin(), checkpoint.changes.end(), [](const auto& change) {
        return change.path == "src/program" || change.path == "src/unit.o";
    }), "a compiled executable or object file appeared as a checkpoint change");

    stellar::CheckpointStore loaded(root);
    loaded.load();
    expect(loaded.checkpoints().size() == 1 && loaded.find(id) != nullptr,
           "checkpoint did not survive reload");
    stellar::write_file(root / "src" / "main.cpp", "user work after the run\n");
    bool rejected = false;
    try {
        loaded.restore(id);
    } catch (const std::exception&) {
        rejected = true;
    }
    expect(rejected && stellar::read_file(root / "src" / "main.cpp") == "user work after the run\n" &&
           std::filesystem::exists(root / "src" / "created.txt"),
           "stale checkpoint restore overwrote later work or partially applied");

    stellar::write_file(root / "src" / "main.cpp", "int main() { return 1; }\n");
    loaded.restore(id);
    expect(stellar::read_file(root / "src" / "main.cpp") == "int main() { return 0; }\n" &&
           !std::filesystem::exists(root / "src" / "created.txt") &&
           stellar::read_file(root / "src" / "obsolete.txt") == "remove me\n",
           "checkpoint did not restore all change types");
    rejected = false;
    try {
        loaded.restore(id);
    } catch (const std::exception&) {
        rejected = true;
    }
    expect(rejected, "a restored checkpoint could be applied twice");

    const auto empty_id = loaded.begin("No source changes");
    const auto empty = loaded.finish(empty_id, "complete");
    expect(empty.changes.empty() && !std::filesystem::exists(root / ".stellar" / "checkpoints" / empty_id),
           "empty checkpoint was retained");
    std::filesystem::remove_all(root);
}

void hunk_review_tests() {
    const std::string patch =
        "diff --git a/src/a.cpp b/src/a.cpp\n"
        "--- a/src/a.cpp\n"
        "+++ b/src/a.cpp\n"
        "@@ -1 +1 @@\n"
        "-old\n"
        "+new\n"
        "diff --git a/src/b.cpp b/src/b.cpp\n"
        "--- a/src/b.cpp\n"
        "+++ b/src/b.cpp\n"
        "@@ -1 +1 @@\n"
        "-before\n"
        "+after\n";
    const auto files = stellar::parse_unified_diff(patch);
    expect(files.size() == 2 && files[0].hunks.size() == 1 && files[1].hunks.size() == 1,
           "unified diff files or hunks were not parsed");
    const auto selected = stellar::build_patch(files, {"src/a.cpp#0"});
    expect(selected.find("+new") != std::string::npos && selected.find("+after") == std::string::npos,
           "hunk selection included the wrong patch");

    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-hunk-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::write_file(root / "src" / "main.cpp", "one\ntwo\n");
    stellar::CheckpointStore store(root);
    const auto id = store.begin("Partial restore");
    stellar::write_file(root / "src" / "main.cpp", "one\nchanged\n");
    stellar::write_file(root / "created.txt", "new file\n");
    store.finish(id, "complete");
    store.restore_hunks(id, {"src/main.cpp#0"});
    expect(stellar::read_file(root / "src" / "main.cpp") == "one\ntwo\n" && std::filesystem::exists(root / "created.txt"),
           "partial restore changed the wrong files");
    expect(store.find(id)->applied_hunks.size() == 1, "restored hunk was not persisted");
    store.restore(id);
    expect(!std::filesystem::exists(root / "created.txt") && store.find(id)->status == "restored",
           "full restore did not complete the remaining hunks");
    std::filesystem::remove_all(root);
}

// Review: changes undone one at a time, put back, kept and commented on.
void change_review_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-change-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    const auto file = root / "src" / "main.cpp";
    stellar::write_file(file, "a\nb\nc\nd\ne\nf\ng\nh\ni\nj\n");
    stellar::write_file(root / "gone.txt", "kept once\n");
    stellar::CheckpointStore store(root);
    const auto id = store.begin("Two changes");
    const std::string after = "a\nB\nc\nd\ne\nf\ng\nh\nnew\ni\n";   // b changed, "new" added, j removed
    stellar::write_file(file, after);
    stellar::write_file(root / "made.txt", "one\ntwo\n");
    std::filesystem::remove(root / "gone.txt");
    store.finish(id, "complete");
    expect(store.find(id)->changes.size() == 3, "the task's changes were not recorded");

    const stellar::ChangeSpan first{2, 1, 2, 1}, second{8, 0, 9, 1}, last{10, 1, 10, 0};
    const auto key = stellar::CheckpointStore::change_key("src/main.cpp", store.texts(id, "src/main.cpp"), last);
    store.undo_change(id, "src/main.cpp", first);
    expect(stellar::read_file(file) == "a\nb\nc\nd\ne\nf\ng\nh\nnew\ni\n", "undoing one change touched the others");
    expect(stellar::CheckpointStore::change_key("src/main.cpp", store.texts(id, "src/main.cpp"), last) == key, "a change lost its name when another was undone");
    store.set_comments(id, {{"src/main.cpp", false, 10, "i", "Below the change"}, {"src/main.cpp", false, 2, "b", "Above it"}});
    store.undo_change(id, "src/main.cpp", second);
    expect(store.find(id)->comments[0].line == 9 && store.find(id)->comments[1].line == 2, "a comment did not stay on its line");
    expect(stellar::read_file(file) == "a\nb\nc\nd\ne\nf\ng\nh\ni\n", "a second change of the file could not be undone");
    expect(store.can_redo_change(id) && store.redo_change() && stellar::read_file(file) == "a\nb\nc\nd\ne\nf\ng\nh\nnew\ni\n", "an undone change was not put back");
    store.undo_change(id, "src/main.cpp", second);
    store.undo_change(id, "src/main.cpp", {10, 1, 9, 0});
    expect(stellar::read_file(file) == "a\nb\nc\nd\ne\nf\ng\nh\ni\nj\n" && store.find(id)->changes.size() == 2, "a file back to what it was stayed in the diff");

    store.undo_change(id, "made.txt", {0, 0, 1, 2});
    expect(!std::filesystem::exists(root / "made.txt"), "an added file was not removed");
    store.undo_change(id, "gone.txt", {1, 1, 0, 0});
    expect(stellar::read_file(root / "gone.txt") == "kept once\n" && store.find(id)->status == "restored", "a deleted file did not come back");

    // Edited since: the change is found where its lines still are, and refused where they are not.
    const auto later = store.begin("Edited after");
    stellar::write_file(file, "a\nB\nc\nd\ne\nf\ng\nh\ni\nj\n");
    store.finish(later, "complete");
    stellar::write_file(file, "top\na\nB\nc\nd\ne\nf\ng\nh\ni\nj\n");
    store.undo_change(later, "src/main.cpp", first);
    expect(stellar::read_file(file) == "top\na\nb\nc\nd\ne\nf\ng\nh\ni\nj\n", "a change in an edited file was not undone in place");
    const auto conflict = store.begin("Conflict");
    stellar::write_file(file, "top\na\nBB\nc\nd\n");
    store.finish(conflict, "complete");
    stellar::write_file(file, "top\na\nmine\nc\nd\n");
    bool refused = false;
    try { store.undo_change(conflict, "src/main.cpp", {3, 1, 3, 1}); } catch (const std::exception&) { refused = true; }
    expect(refused && stellar::read_file(file) == "top\na\nmine\nc\nd\n", "an undo overwrote lines edited after the run");

    store.set_kept(conflict, {"abc"});
    store.set_comments(conflict, {{"src/main.cpp", false, 3, "BB", "Use the old name"}});
    stellar::CheckpointStore loaded(root);
    loaded.load();
    expect(loaded.find(conflict)->kept.size() == 1 && loaded.find(conflict)->comments.at(0).text == "Use the old name", "review marks were not saved");
    std::filesystem::remove_all(root);
}

// A run recorded step by step: each tool's files, the workspace after any step, and going back.
void step_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-step-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::write_file(root / "a.txt", "one\n");
    stellar::write_file(root / "b.txt", "bee\n");
    stellar::write_file(root / "same.txt", "same\n");
    stellar::CheckpointStore store(root);
    const auto id = store.begin("Steps");
    expect(!store.record_step(id, "Read", "a.txt", "a.txt"), "a tool that changed nothing made a step");
    stellar::write_file(root / "a.txt", "one\ntwo\n");
    expect(store.record_step(id, "Edit", "a.txt", (root / "a.txt").string()), "an edit was not recorded");
    std::filesystem::remove(root / "b.txt");
    stellar::write_file(root / "sub" / "c.txt", "sea\n");
    stellar::write_file(root / "same.txt", "other\n");
    expect(store.record_step(id, "Bash", "a command"), "what a command changed was not recorded");
    stellar::write_file(root / "a.txt", "one\ntwo\nthree\n");
    stellar::write_file(root / "same.txt", "same\n");
    store.finish(id, "complete");
    const auto& steps = store.steps(id);
    expect(steps.size() == 3 && steps[0].changes.size() == 1 && steps[1].changes.size() == 3 && steps[2].tool.empty() && steps[2].changes.size() == 2,
           "the steps of the run are wrong");
    expect(store.text_at(id, 0, "a.txt") == "one\n" && store.text_at(id, 1, "a.txt") == "one\ntwo\n" && store.text_at(id, 3, "a.txt") == "one\ntwo\nthree\n",
           "a file could not be read as it was after a step");
    expect(store.text_at(id, 1, "b.txt") == "bee\n" && !store.text_at(id, 2, "b.txt") && !store.text_at(id, 1, "sub/c.txt") && store.text_at(id, 1, "same.txt") == "same\n",
           "added and deleted files are wrong at a step");

    stellar::CheckpointStore loaded(root);   // as after a restart
    loaded.load();
    expect(loaded.steps(id).size() == 3, "the steps were not saved");
    const auto back = loaded.rewind(id, 1);
    expect(stellar::read_file(root / "a.txt") == "one\ntwo\n" && stellar::read_file(root / "b.txt") == "bee\n" && !std::filesystem::exists(root / "sub" / "c.txt"),
           "going back to a step left the wrong files");
    loaded.restore(back);
    expect(stellar::read_file(root / "a.txt") == "one\ntwo\nthree\n" && !std::filesystem::exists(root / "b.txt"), "going back could not be undone");
    stellar::write_file(root / "a.txt", "mine\n");
    bool refused = false;
    try { loaded.rewind(id, 1); } catch (const std::exception&) { refused = true; }
    expect(refused && stellar::read_file(root / "a.txt") == "mine\n", "going back overwrote a later edit");
    std::filesystem::remove_all(root);
}

// "Initialize Git here": the folder becomes a repository a mission can start from at once.
void initialize_repository_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-git-init-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::write_file(root / "notes.txt", "kept\n");
    stellar::write_file(root / ".stellar" / "session.json", "{}\n");
    // The first commit needs an author wherever the tests run.
    for (const char* name : {"GIT_AUTHOR_NAME", "GIT_COMMITTER_NAME"}) setenv(name, "Stellar", 0);
    for (const char* name : {"GIT_AUTHOR_EMAIL", "GIT_COMMITTER_EMAIL"}) setenv(name, "stellar@example.test", 0);
    stellar::initialize_repository(root);
    const auto listed = [&](const std::filesystem::path& folder, const std::string& arguments) {
        const auto out = std::filesystem::temp_directory_path() / ("stellar-ide-git-init-out-" + std::to_string(getpid()) + ".txt");
        const auto command = "git -C \"" + folder.string() + "\" " + arguments + " > \"" + out.string() + "\" 2>/dev/null";
        expect(std::system(command.c_str()) == 0, "Git query failed after initializing");
        const auto text = stellar::read_file(out);
        std::filesystem::remove(out);
        return text;
    };
    const auto files = listed(root, "ls-tree -r --name-only HEAD");
    expect(files.find("notes.txt") != std::string::npos, "first commit does not hold the workspace files");
    expect(files.find(".stellar") == std::string::npos, "Stellar's own records were committed");
    stellar::GitMissionStore store(root);
    const auto mission = store.create(root, "Start from the first commit");
    expect(std::filesystem::exists(mission.worktree / "notes.txt"), "a mission could not start from the new repository");
    store.discard(mission.id);

    const auto refused = [](const std::filesystem::path& folder, const char* expected) {
        try {
            stellar::initialize_repository(folder);
        } catch (const std::exception& error) {
            return std::string(error.what()).find(expected) != std::string::npos;
        }
        return false;
    };
    expect(refused(root, "already a Git repository"), "an existing repository was initialized again");
    std::filesystem::create_directories(root / "inner");
    expect(refused(root / "inner", "inside the Git repository"), "a repository was nested inside another");
    expect(!std::filesystem::exists(root / "inner" / ".git"), "a refused folder was left changed");

    // A worktree starts from a commit, so an empty folder gets one too.
    const auto empty = std::filesystem::temp_directory_path() / ("stellar-ide-git-init-empty-" + std::to_string(getpid()));
    std::filesystem::remove_all(empty);
    std::filesystem::create_directories(empty);
    stellar::initialize_repository(empty);
    expect(!listed(empty, "rev-parse HEAD").empty(), "an empty folder got no first commit");
    std::filesystem::remove_all(empty);
    std::filesystem::remove_all(root);
}

// Stellar Worktree Protocol: a named folder under .stellar/wt, a named base, landing as a commit on
// the base without touching the workspace's checkout, sync, and no leftovers.
void worktree_protocol_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-worktree-protocol-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::write_file(root / "src" / "main.cpp", "int main() { return 0; }\n");
    stellar::write_file(root / "README.md", "one\n");
    const auto git = [&](const std::string& arguments) {
        const auto command = "git -C \"" + root.string() + "\" " + arguments + " >/dev/null 2>&1";
        expect(std::system(command.c_str()) == 0, "Git test setup failed");
    };
    const auto said = [&](const std::string& arguments) {
        std::string output;
        FILE* pipe = popen(("git -C \"" + root.string() + "\" " + arguments + " 2>/dev/null").c_str(), "r");
        char buffer[512];
        while (pipe && std::fgets(buffer, sizeof buffer, pipe)) output += buffer;
        if (pipe) pclose(pipe);
        while (!output.empty() && (output.back() == '\n' || output.back() == ' ')) output.pop_back();
        return output;
    };
    git("init -b main");
    git("config user.email stellar@example.test");
    git("config user.name Stellar");
    git("config commit.gpgsign false");
    git("add -A");
    git("commit -m initial");
    git("branch develop");

    expect(stellar::worktree_name("Fix the login redirect") == "fix-login-redirect" && stellar::worktree_name("¿?") == "worktree" &&
           stellar::worktree_name("Rewrite all of the parsing code in one long go today") == "rewrite-all-parsing-code",
           "a worktree was not named after its task");

    stellar::GitMissionStore store(root);
    expect(store.current_branch(root) == "main" && store.has_branch(root, "develop") && !store.has_branch(root, "hover"), "branches were not read");
    const auto made = store.create(root, "Fix the login redirect", {"develop", "chat"});
    expect(made.id == "fix-login-redirect" && made.worktree == root / ".stellar" / "wt" / "fix-login-redirect" &&
           std::filesystem::is_regular_file(root / ".stellar" / "wt" / "fix-login-redirect.json") &&
           made.branch == "stellar/fix-login-redirect" && made.base_branch == "develop" && made.origin == "chat",
           "a worktree was not laid out as the protocol says");
    expect(stellar::profile_workspace(made.worktree) == root, "a worktree did not use its workspace's profile");
    expect(store.create(root, "Fix the login redirect").id == "fix-login-redirect-2", "a second worktree of the same name was not numbered");
    expect(store.find("fix-login-redirect-2")->base_branch == "main", "a worktree with no base named did not take the checked-out branch");
    store.discard("fix-login-redirect-2");
    bool refused = false;
    try { store.create(root, "Nowhere", {"no-such-branch", ""}); } catch (const std::exception&) { refused = true; }
    expect(refused && store.missions().size() == 1, "a worktree was cut from a branch that does not exist");

    // Its base is develop and the workspace is on main: Apply is not its landing, a commit is.
    stellar::write_file(made.worktree / "src" / "main.cpp", "int main() { return 2; }\n");
    stellar::write_file(made.worktree / "docs" / "new.md", "new\n");
    const auto stats = store.stats(made.id);
    expect(stats.files == 2 && stats.added == 2 && stats.removed == 1, "what is left to land was miscounted");
    expect(!store.base_checked_out(made.id), "a base on another branch read as checked out");
    refused = false;
    try { store.apply(made.id); } catch (const std::exception&) { refused = true; }
    expect(refused && stellar::read_file(root / "src" / "main.cpp") == "int main() { return 0; }\n", "a worktree on develop was applied over main");

    // develop moves on: the worktree is behind, and sync replays it with its uncommitted work.
    git("checkout -q develop");
    stellar::write_file(root / "README.md", "two\n");
    git("commit -qam moved");
    git("checkout -q main");
    expect(store.behind(made.id) == 1, "a base that moved on was not noticed");
    expect(store.sync(made.id).empty() && store.behind(made.id) == 0, "sync did not bring the worktree to its base's tip");
    expect(stellar::read_file(made.worktree / "README.md") == "two\n" &&
           stellar::read_file(made.worktree / "src" / "main.cpp") == "int main() { return 2; }\n", "sync lost the base's commit or the worktree's work");
    expect(store.stats(made.id).files == 2, "after a sync the diff holds something other than the worktree's work");

    const auto before = said("rev-parse develop");
    const auto main_before = said("rev-parse main");
    const auto landed = store.land_commit(made.id);
    expect(landed.mode == "commit" && landed.base == "develop" && landed.before == before && said("rev-parse develop") == landed.after &&
           said("rev-parse develop^") == before, "the landing is not one commit on the base");
    expect(said("show develop:src/main.cpp") == "int main() { return 2; }" && said("show develop:docs/new.md") == "new" &&
           said("log -1 --format=%s develop") == "Fix the login redirect", "the landing commit does not hold the worktree's work");
    expect(said("rev-parse main") == main_before && said("status --porcelain").empty() &&
           stellar::read_file(root / "src" / "main.cpp") == "int main() { return 0; }\n", "landing on develop moved the workspace on main");
    store.load();
    expect(store.find(made.id)->status == "landed" && store.find(made.id)->landed_as == "commit" && store.find(made.id)->landed_commit == landed.after,
           "the landing was not recorded");
    refused = false;
    try { store.land_commit(made.id); } catch (const std::exception&) { refused = true; }
    expect(refused, "a worktree landed twice");

    // A base that is checked out here: the commit lands and the files follow it; other work stays.
    const auto here = store.create(root, "Greet");
    stellar::write_file(here.worktree / "src" / "main.cpp", "int main() { return 7; }\n");
    stellar::write_file(root / "notes.txt", "mine\n");
    expect(store.base_checked_out(here.id), "the checked-out base was not seen");
    store.land_commit(here.id);
    expect(said("log -1 --format=%s main") == "Greet" && stellar::read_file(root / "src" / "main.cpp") == "int main() { return 7; }\n" &&
           said("status --porcelain") == "?? notes.txt", "a commit on the checked-out base left its files behind");

    // Uncommitted work on the same file stops the landing before anything moves.
    const auto clash = store.create(root, "Clash");
    stellar::write_file(clash.worktree / "src" / "main.cpp", "int main() { return 8; }\n");
    stellar::write_file(root / "src" / "main.cpp", "int main() { return 99; }\n");
    const auto tip = said("rev-parse main");
    refused = false;
    try { store.land_commit(clash.id); } catch (const std::exception&) { refused = true; }
    expect(refused && said("rev-parse main") == tip && stellar::read_file(root / "src" / "main.cpp") == "int main() { return 99; }\n",
           "a landing overwrote uncommitted work");
    git("checkout -q -- src/main.cpp");

    // A pull request: one commit pushed to the worktree's branch at origin; without gh, a note.
    const auto remote = std::filesystem::temp_directory_path() / ("stellar-ide-worktree-protocol-remote-" + std::to_string(getpid()) + ".git");
    std::filesystem::remove_all(remote);
    expect(std::system(("git init -q --bare \"" + remote.string() + "\"").c_str()) == 0, "Git test setup failed");
    git("remote add origin \"" + remote.string() + "\"");
    git("push -q origin main");
    const auto review = store.land_pull_request(clash.id);
    const auto pushed = "git --git-dir=\"" + remote.string() + "\" rev-parse --verify --quiet refs/heads/stellar/clash >/dev/null";
    expect(review.mode == "pr" && std::system(pushed.c_str()) == 0 && store.find(clash.id)->status == "in-review" &&
           std::filesystem::is_directory(clash.worktree), "a pull-request landing did not push the worktree's branch and keep the worktree");
    std::filesystem::remove_all(remote);

    // Leftovers are named and removed: a record whose checkout is gone, a checkout with no record.
    expect(store.strays().empty(), "a tidy store reported leftovers");
    std::filesystem::remove_all(clash.worktree);
    git("worktree add -q -b stellar/orphan .stellar/wt/orphan main");
    expect(store.strays().size() == 2 && store.remove_strays() == 2 && store.strays().empty() && !store.find(clash.id) &&
           !std::filesystem::exists(root / ".stellar" / "wt" / "orphan") && said("branch --list stellar/orphan").empty() &&
           said("branch --list stellar/clash").empty(), "leftovers were not removed");

    // A task from before the protocol still loads from .stellar/missions and can be discarded.
    const auto old = root / ".stellar" / "missions" / "mission-1-1";
    git("worktree add -q -b stellar/mission-1-1 .stellar/missions/mission-1-1/worktree main");
    stellar::write_file(old / "mission.json", nlohmann::json({{"id", "mission-1-1"}, {"title", "Old"}, {"repository", root.string()},
        {"worktree", (old / "worktree").string()}, {"branch", "stellar/mission-1-1"}, {"base_head", said("rev-parse main")}, {"status", "ready"}}).dump());
    store.load();
    expect(store.find("mission-1-1") && store.find("mission-1-1")->legacy && store.base_checked_out("mission-1-1"), "a task from before the protocol was not read");
    store.discard("mission-1-1");
    expect(!std::filesystem::exists(old) && said("branch --list stellar/mission-1-1").empty(), "a task from before the protocol was not discarded");

    stellar::write_file(root / ".stellar" / "wt.yaml", "base: develop\nland: commit\nsetup: echo ready\n");
    const auto defaults = stellar::worktree_defaults(root);
    expect(defaults.base == "develop" && defaults.land == "commit" && defaults.setup == "echo ready", "wt.yaml was not read");
    stellar::write_file(root / ".stellar" / "wt.yaml", "land: merge\n");
    refused = false;
    try { stellar::worktree_defaults(root); } catch (const std::exception&) { refused = true; }
    expect(refused, "a landing that does not exist was accepted from wt.yaml");

    using Verb = stellar::WorktreeCall::Verb;
    const auto open = stellar::parse_worktree_call("fix the login redirect on develop");
    expect(open.verb == Verb::Open && open.base == "develop" && open.plain == "fix the login redirect" && open.task == "fix the login redirect on develop",
           "/wt did not read a task and its base");
    expect(stellar::parse_worktree_call("").verb == Verb::List && stellar::parse_worktree_call("back").verb == Verb::Back &&
           stellar::parse_worktree_call("go fix-login").name == "fix-login" && stellar::parse_worktree_call("sync").verb == Verb::Sync &&
           stellar::parse_worktree_call("drop fix-login").verb == Verb::Drop, "/wt did not read its verbs");
    const auto land = stellar::parse_worktree_call("land commit fix-login");
    expect(land.verb == Verb::Land && land.mode == "commit" && land.name == "fix-login" && stellar::parse_worktree_call("land").mode.empty(), "/wt land was not read");
    expect(stellar::parse_worktree_call("drop the legacy parser").verb == Verb::Open && stellar::parse_worktree_call("land the plane softly").verb == Verb::Open,
           "a task that starts with a verb's word was taken for the verb");
    std::filesystem::remove_all(root);
}

void mission_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-mission-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::write_file(root / "src" / "main.cpp", "int main() { return 0; }\n");
    const auto git = [&](const std::string& arguments) {
        const auto command = "git -C \"" + root.string() + "\" " + arguments + " >/dev/null 2>&1";
        expect(std::system(command.c_str()) == 0, "Git test setup failed");
    };
    git("init");
    git("config user.email stellar@example.test");
    git("config user.name Stellar");
    git("add src/main.cpp");
    git("commit -m initial");
    stellar::write_file(root / ".agents" / "agents" / "orchestrator.md", "shared agent\n");
    stellar::write_file(root / ".stellar" / "wiki" / "Home.md", "shared knowledge\n");

    stellar::GitMissionStore store(root);
    const auto mission = store.create(root, "Verify isolated change");
    expect(std::filesystem::is_directory(mission.worktree) && !mission.base_head.empty(), "mission worktree was not created");
    stellar::write_file(mission.worktree / "src" / "main.cpp", "int main() { return 2; }\n");
    stellar::write_file(mission.worktree / "docs" / "new.md", "untracked change\n");
    stellar::write_file(mission.worktree / "tool-binary", std::string("ELF\0\1\2", 6));
    const auto difference = store.diff(mission.id);
    expect(difference.find("return 2") != std::string::npos && difference.find("docs/new.md") != std::string::npos,
           "mission diff missed tracked or untracked changes");
    expect(difference.find(".agents") == std::string::npos && difference.find("wiki/Home.md") == std::string::npos,
           "shared agent or wiki context leaked into the mission patch");
    expect(difference.find("tool-binary") == std::string::npos, "untracked binary artifact leaked into the mission patch");
    store.apply_hunks(mission.id, {"src/main.cpp#0"});
    expect(stellar::read_file(root / "src" / "main.cpp") == "int main() { return 2; }\n" &&
           !std::filesystem::exists(root / "docs" / "new.md"), "mission hunk applied the wrong files");
    expect(store.find(mission.id)->status == "partially-applied" && store.find(mission.id)->applied_hunks.size() == 1,
           "partial mission apply was not persisted");
    store.apply(mission.id);
    expect(stellar::read_file(root / "src" / "main.cpp") == "int main() { return 2; }\n" &&
           stellar::read_file(root / "docs" / "new.md") == "untracked change\n" &&
           !std::filesystem::exists(root / "tool-binary"), "mission did not complete the remaining hunks");
    store.load();
    expect(store.find(mission.id)->status == "applied", "applied mission state did not persist");
    bool rejected = false;
    try {
        store.apply(mission.id);
    } catch (const std::exception&) {
        rejected = true;
    }
    expect(rejected, "mission applied twice");

    const auto conflict = store.create(root, "Conflicting change");
    stellar::write_file(conflict.worktree / "src" / "main.cpp", "int main() { return 3; }\n");
    stellar::write_file(root / "src" / "main.cpp", "int main() { return 99; }\n");
    rejected = false;
    try {
        store.apply(conflict.id);
    } catch (const std::exception&) {
        rejected = true;
    }
    expect(rejected && stellar::read_file(root / "src" / "main.cpp") == "int main() { return 99; }\n",
           "conflicting mission overwrote user work");
    store.discard(conflict.id);
    expect(!std::filesystem::exists(conflict.worktree) && store.missions().size() == 1, "mission discard did not clean up");
    std::filesystem::remove_all(root);
}

void recovery_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-recovery-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::RecoveryStore store(root);
    const std::string png("\x89PNG\r\n\x1a\n", 8);
    expect(!stellar::is_valid_utf8(png) && stellar::is_valid_utf8("Stellar · draft") &&
           !stellar::is_valid_utf8(std::string("\xC0\xAF", 2)), "UTF-8 validation accepted binary or rejected text");
    store.set_draft(png);
    stellar::RecoveryStore sanitized(root);
    expect(!sanitized.draft().empty() && stellar::is_valid_utf8(sanitized.draft()),
           "recovery did not sanitize a binary clipboard draft");
    store.set_draft("unfinished prompt");
    store.set_editor("code", root / "src" / "main.cpp", "recovered edit", "saved version");
    stellar::RecoveryStore loaded(root);
    expect(loaded.draft() == "unfinished prompt" && loaded.editors().size() == 1 &&
           loaded.editors()[0].content == "recovered edit" && loaded.editors()[0].saved_content == "saved version",
           "recovery data did not survive reload");
    loaded.set_draft(" \r\n\t ");
    stellar::RecoveryStore blank(root);
    expect(blank.draft().empty(), "a whitespace-only draft was restored into the composer");
    loaded.clear_editor("code", root / "src" / "main.cpp");
    loaded.clear_draft();
    stellar::RecoveryStore cleared(root);
    expect(cleared.draft().empty() && cleared.editors().empty(), "saved recovery data was not cleared");
    std::filesystem::remove_all(root);
}

void thread_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-thread-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::ThreadStore store(root);
    store.load();
    stellar::ConversationThread alpha;
    alpha.id = "alpha";
    alpha.title = "First conversation";
    alpha.session_id = "session-alpha";
    alpha.transcript = "USER:\nFirst";
    alpha.harness = stellar::Harness::KimiCode;
    alpha.updated_at = 10;
    alpha.messages = {{"YOU", "First", true}, {"ORCHESTRATOR", "Answer", false}};
    store.upsert(alpha);
    stellar::ConversationThread beta;
    beta.id = "beta";
    beta.title = "Second conversation";
    beta.harness = stellar::Harness::ClaudeCode;
    beta.updated_at = 20;
    beta.messages = {{"YOU", "Second", true}};
    store.upsert(beta);
    store.save();

    stellar::ThreadStore loaded(root);
    loaded.load();
    expect(loaded.threads().size() == 2 && loaded.latest()->id == "beta", "thread recency ordering failed");
    const auto* restored = loaded.find("alpha");
    expect(restored && restored->session_id == "session-alpha" && restored->messages.size() == 2 &&
           restored->messages[1].text == "Answer" && restored->harness == stellar::Harness::KimiCode,
           "thread messages or session did not survive reload");
    alpha.updated_at = 30;
    loaded.upsert(alpha);
    expect(loaded.latest()->id == "alpha", "updated thread did not move to recent history");
    loaded.find("alpha")->archived = true;
    loaded.save();
    expect(loaded.latest()->id == "beta", "archived thread remained in active recency");

    stellar::ThreadStore archived(root);
    archived.load();
    const auto* archived_alpha = archived.find("alpha");
    expect(archived_alpha && archived_alpha->archived && archived_alpha->messages.size() == 2 &&
           archived_alpha->session_id == "session-alpha" && archived.latest()->id == "beta",
           "archive state or content did not survive reload");
    archived.find("alpha")->archived = false;
    archived.save();

    stellar::ThreadStore restored_active(root);
    restored_active.load();
    expect(restored_active.latest()->id == "alpha" && !restored_active.find("alpha")->archived,
           "restored thread did not return to active recency");
    expect(std::filesystem::exists(root / ".stellar" / "threads.json"), "thread store was not persisted");
    std::filesystem::remove_all(root);
}

void thread_run_close_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-thread-close-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    stellar::ThreadStore store(root);
    stellar::ConversationThread thread;
    thread.id = "close";
    thread.title = "Finished chat";
    thread.failed = false;
    thread.has_last_run_close = true;
    thread.last_run_close = {false, 92.0, 12, 3, 1, true, 0.12, 400, 80, "checkpoint-1"};
    thread.messages = {{"YOU", "go", true}, {"ORCHESTRATOR", "done", false}};
    store.upsert(thread);
    store.save();

    stellar::ThreadStore loaded(root);
    loaded.load();
    const auto* restored = loaded.find("close");
    expect(restored && restored->has_last_run_close && restored->last_run_close.elapsed_seconds == 92.0 &&
           restored->last_run_close.steps == 12 && restored->last_run_close.changed_files == 3 &&
           restored->last_run_close.failed_steps == 1 && restored->last_run_close.usage_reported &&
           restored->last_run_close.cost_usd == 0.12 && restored->last_run_close.input_tokens == 400 &&
           restored->last_run_close.output_tokens == 80 && restored->last_run_close.checkpoint_id == "checkpoint-1",
           "last run close fields did not round-trip");

    stellar::ConversationThread turns;
    turns.id = "turns";
    turns.title = "Two turns";
    stellar::ThreadMessage close{"RUN CLOSE", "", false, {}, {}};
    close.has_close = true;
    close.close.cache_tokens = 900;
    close.close.files = {{"src/a.cpp", 'A', 27, 0}, {"docs/b.md", 'M', 3, 120}};
    close.close.commits = {{"179024c", "Publish the pilot", 27, 120}};
    close.close.team_note = "Built the pilot for Linux.";
    close.close.rating = -1;
    close.close.feedback = "It skipped the tests";
    close.close.transcript_end = 42;
    turns.messages = {{"YOU", "go", true}, {"ORCHESTRATOR", "done", false}, close};
    loaded.upsert(turns);
    loaded.save();
    stellar::ThreadStore turns_loaded(root);
    turns_loaded.load();
    const auto& turn = turns_loaded.find("turns")->messages.back();
    expect(turn.has_close && turn.close.cache_tokens == 900 && turn.close.files.size() == 2 &&
           turn.close.files[0].kind == 'A' && turn.close.files[1].removed == 120 &&
           turn.close.commits.size() == 1 && turn.close.commits[0].sha == "179024c" &&
           turn.close.team_note == "Built the pilot for Linux." && turn.close.rating == -1 &&
           turn.close.feedback == "It skipped the tests" && turn.close.transcript_end == 42 &&
           !turns_loaded.find("turns")->messages.front().has_close,
           "a turn's close did not round-trip");

    {
        stellar::EncoreGroup group;
        expect(stellar::encore_open(group, "a") == 0 && stellar::encore_open(group, "b") == 1, "chats open in places of their own");
        stellar::encore_open(group, "c");
        stellar::encore_open(group, "d");
        expect(stellar::encore_open(group, "e") == 3 && group.slots.size() == 4 && group.slots[3].threads.size() == 2 &&
               group.slots[3].shown() == "e", "a fifth chat stacks on the last place");
        expect(stellar::encore_stack(group, 0, "b") == 0 && group.slots.size() == 3 && group.slots[0].shown() == "b" &&
               stellar::encore_slot_of(group, "c") == 1, "stacking a chat moves it and closes its empty place");
        expect(stellar::encore_show(group, "a") && group.focus == 0 && group.slots[0].shown() == "a", "showing a stacked chat");
        group.focus = 2;
        stellar::encore_remove(group, "d");
        expect(group.slots[2].threads.size() == 1 && group.slots[2].shown() == "e" && group.focus == 2, "removing the shown chat of a stack");
        stellar::encore_remove(group, "e");
        expect(group.slots.size() == 2 && group.focus == 1 && stellar::encore_focused_thread(group) == "c", "the focus follows a removed place");
        stellar::EncoreGroup moved;
        moved.slots = {{{"x"}, 0}, {{"y"}, 0}, {{"z"}, 0}};
        expect(stellar::encore_stack(moved, 2, "x") == 1 && moved.slots.size() == 2 && moved.slots[1].shown() == "x",
               "stacking a chat from an earlier place on a later one lands on the same place");

        stellar::EncoreStore store(root);
        auto& saved = store.create_group("");
        saved.slots = {{{"t1", "t2"}, 1}, {{"t3"}, 0}};
        saved.focus = 1;
        store.on = true;
        expect(saved.name == "Side by side" && store.next_name() == "Side by side 2", "group names");
        store.save();
        stellar::EncoreStore loaded_store(root);
        loaded_store.load();
        const auto* back = loaded_store.active_group();
        expect(loaded_store.on && back && back->slots.size() == 2 && back->slots[0].top == 1 && back->slots[0].shown() == "t2" &&
               back->focus == 1, "Encore groups round-trip");
    }

    {
        stellar::PriceTable prices;
        const auto k3 = prices.find(stellar::Harness::KimiCode, "kimi-code/k3");
        expect(k3 && k3->input == 3.0 && k3->output == 15.0 && k3->cache_read == 0.30, "Kimi K3 list price");
        // 1M input of which 600k cached, 100k output: 0.4*3 + 0.6*0.3 + 0.1*15 = 2.88
        expect(std::abs(stellar::estimate_cost(*k3, 1'000'000, 100'000, 600'000) - 2.88) < 1e-9, "estimate with cache");
        const auto opus = prices.find(stellar::Harness::ClaudeCode, "claude-opus-5-5");
        expect(opus && opus->output == 20.0, "a full Claude id is priced by its family");
        expect(!prices.find(stellar::Harness::KimiCode, "unknown-model"), "an unknown model has no price");
        const auto file = root / "prices.json";
        stellar::write_file(file, R"({"unknown-model": {"name": "Custom", "input": 1, "output": 2}})");
        prices.load(file);
        const auto custom = prices.find(stellar::Harness::KimiCode, "unknown-model");
        expect(custom && custom->model == "Custom" && custom->cache_read == 1.0, "prices.json adds a model, cache defaulting to input");
    }

    {
        std::string answer = "Done.\n\nFor the team: Built it and ran the tests.";
        expect(stellar::split_team_note(answer) == "Built it and ran the tests." && answer == "Done.", "plain team note");
        answer = "Done.\n\n---\n**For the team:** Shipped.\n";
        expect(stellar::split_team_note(answer) == "Shipped." && answer == "Done.", "bold team note after a rule");
        answer = "I wrote For the team: nothing here";
        expect(stellar::split_team_note(answer).empty() && answer == "I wrote For the team: nothing here", "inline mention is not a note");
        answer = "No note at all";
        expect(stellar::split_team_note(answer).empty(), "no team note");
    }

    {
        // A long file with one line changed is one small hunk, not the whole file twice.
        std::string before, after;
        for (int line = 1; line <= 12000; ++line) {
            before += "line " + std::to_string(line) + "\n";
            after += (line == 6000 ? std::string("changed") : "line " + std::to_string(line)) + "\n";
        }
        const auto unified = stellar::Workspace::unified_diff(before, after);
        expect(unified.rfind("@@ -5997,7 +5997,7 @@\n", 0) == 0 && unified.find("-line 6000\n+changed\n") != std::string::npos &&
               std::count(unified.begin(), unified.end(), '\n') == 9, "one changed line in a long file is one small hunk");
        const auto two = stellar::Workspace::unified_diff("a\nb\nc\n", "a\nc\nd\n");
        expect(two == "@@ -1,3 +1,3 @@\n a\n-b\n c\n+d\n", "removal and addition in one hunk");
        expect(stellar::Workspace::unified_diff("", "x\n") == "@@ -0,0 +1,1 @@\n+x\n", "new file hunk");
        const auto full = stellar::Workspace::diff(before, after);
        expect(full.find("- line 6000\n+ changed\n") != std::string::npos && full.find("- line 5999") == std::string::npos,
               "the full diff of a long file keeps its unchanged lines");
    }

    {
        std::string answer = "Reaction: copy\nOn it.";
        expect(stellar::split_reaction(answer) == "copy" && answer == "On it.", "reaction line taken off");
        answer = "**Reaction:** Turbulence\n\nCareful here.";
        expect(stellar::split_reaction(answer) == "turbulence" && answer == "Careful here.", "bold reaction, any case");
        answer = "Reaction: wave\nHi.";
        expect(stellar::split_reaction(answer).empty() && answer == "Hi.", "unknown word: line still taken off");
        answer = "The Reaction: copy is in the middle";
        expect(stellar::split_reaction(answer).empty() && answer == "The Reaction: copy is in the middle", "only an opening line");
        answer = "Reaction: correct";
        expect(stellar::split_reaction(answer) == "correct" && answer.empty(), "answer that is only the line");
        expect(stellar::reaction_line_pending("") && stellar::reaction_line_pending("Reac") &&
               stellar::reaction_line_pending("Reaction: co") && !stellar::reaction_line_pending("Reaction: copy\nOn") &&
               !stellar::reaction_line_pending("Hello"), "pending while it may still be the line");
    }

    stellar::ConversationThread failed;
    failed.id = "fail";
    failed.failed = true;
    failed.last_run_error = "rate limited";
    failed.messages = {{"YOU", "try", true}};
    loaded.upsert(failed);
    loaded.save();
    stellar::ThreadStore failed_loaded(root);
    failed_loaded.load();
    expect(failed_loaded.find("fail")->failed && failed_loaded.find("fail")->last_run_error == "rate limited" &&
           !failed_loaded.find("fail")->has_last_run_close,
           "failed run error did not round-trip");

    const auto legacy = root / ".stellar" / "threads-legacy.json";
    stellar::write_file(legacy, R"({
  "version": 1,
  "threads": [
    {"id": "legacy", "title": "Old", "messages": [{"role": "YOU", "text": "hi", "user": true}], "failed": false}
  ]
}
)");
    std::filesystem::remove(root / ".stellar" / "threads.json");
    std::filesystem::rename(legacy, root / ".stellar" / "threads.json");
    stellar::ThreadStore legacy_store(root);
    legacy_store.load();
    const auto* old = legacy_store.find("legacy");
    expect(old && !old->has_last_run_close && old->last_run_error.empty() && old->messages.size() == 1,
           "legacy thread file without new fields did not load");
    std::filesystem::remove_all(root);
}

void parser_tests() {
    const auto schema = nlohmann::json::parse(stellar::wiki_schema());
    expect(schema["required"].size() == 3 && schema["properties"]["graph"]["items"]["properties"]["op"]["enum"].size() == 2,
           "wiki graph schema is invalid");

    stellar::ClaudeEventParser parser;
    const auto init = parser.parse(R"({"type":"system","subtype":"init","session_id":"abc","model":"sonnet"})");
    expect(init.size() == 1 && init[0].kind == stellar::EventKind::SessionStarted && init[0].session_id == "abc",
           "session event was not parsed");

    const auto delta = parser.parse(R"({"type":"stream_event","session_id":"abc","event":{"type":"content_block_delta","delta":{"type":"text_delta","text":"hello"}}})");
    expect(delta.size() == 1 && delta[0].text == "hello", "assistant delta was not parsed");

    const auto task = parser.parse(R"({"type":"assistant","parent_tool_use_id":null,"message":{"id":"m1","content":[{"type":"tool_use","id":"t1","name":"Task","input":{"subagent_type":"Explore","description":"Inspect auth"}}]}})");
    expect(task.size() == 1 && task[0].kind == stellar::EventKind::SubagentStarted && task[0].tool_id == "t1" &&
           task[0].name == "Explore" && task[0].detail == "Inspect auth", "subagent event was not parsed");

    const auto child = parser.parse(R"({"type":"stream_event","parent_tool_use_id":"t1","event":{"type":"content_block_delta","delta":{"type":"text_delta","text":"child"}}})");
    expect(child.size() == 1 && child[0].parent_tool_id == "t1", "subagent parent was not preserved");

    const auto result = parser.parse(R"({"type":"result","subtype":"success","result":"done","is_error":false})");
    expect(result.size() == 1 && result[0].kind == stellar::EventKind::RunFinished && result[0].text == "done",
           "result event was not parsed");

    const auto structured = parser.parse(R"({"type":"result","result":"Returning the requested output.","structured_output":{"summary":"OK","edits":[]},"is_error":false})");
    expect(structured.size() == 1 && structured[0].text == R"({"edits":[],"summary":"OK"})",
           "structured output was not preferred");

    const auto usage = parser.parse(R"({"type":"result","subtype":"success","result":"done","total_cost_usd":0.125,"usage":{"input_tokens":100,"cache_creation_input_tokens":20,"cache_read_input_tokens":30,"output_tokens":45}})");
    expect(usage.size() == 1 && usage[0].has_usage && usage[0].cost_usd == 0.125 &&
           usage[0].input_tokens == 150 && usage[0].output_tokens == 45,
           "run cost or token usage was not parsed");

    stellar::KimiEventParser kimi;
    const auto kimi_task = kimi.parse(R"({"role":"assistant","tool_calls":[{"type":"function","id":"tool_1","function":{"name":"Agent","arguments":"{\"description\":\"Inspect workspace\",\"subagent_type\":\"explore\",\"prompt\":\"Read only\"}"}}]})");
    expect(kimi_task.size() == 1 && kimi_task[0].kind == stellar::EventKind::SubagentStarted &&
           kimi_task[0].tool_id == "tool_1" && kimi_task[0].name == "explore" && kimi_task[0].detail == "Inspect workspace",
           "Kimi subagent event was not parsed");
    const auto kimi_tool_result = kimi.parse(R"({"role":"tool","tool_call_id":"tool_1","content":"status: completed"})");
    expect(kimi_tool_result.size() == 1 && kimi_tool_result[0].kind == stellar::EventKind::ToolFinished,
           "Kimi tool result was not parsed");
    const auto kimi_session = kimi.parse(R"({"role":"meta","type":"session.resume_hint","session_id":"session_abc","command":"kimi -r session_abc"})");
    expect(kimi_session.size() == 2 && kimi_session[0].kind == stellar::EventKind::SessionStarted &&
           kimi_session[0].session_id == "session_abc" && kimi_session[1].kind == stellar::EventKind::RunFinished,
           "Kimi session completion was not parsed");

    stellar::KimiAcpEventParser acp;
    const auto thought = acp.parse(R"({"jsonrpc":"2.0","method":"session/update","params":{"sessionId":"s1","update":{"sessionUpdate":"agent_thought_chunk","content":{"type":"text","text":"I need"}}}})");
    expect(thought.size() == 1 && thought[0].kind == stellar::EventKind::ThoughtDelta && thought[0].text == "I need" &&
           thought[0].session_id == "s1", "ACP thought chunk was not parsed");
    const auto message = acp.parse(R"({"jsonrpc":"2.0","method":"session/update","params":{"sessionId":"s1","update":{"sessionUpdate":"agent_message_chunk","content":{"type":"text","text":"OK"}}}})");
    expect(message.size() == 1 && message[0].kind == stellar::EventKind::AssistantDelta && message[0].text == "OK",
           "ACP message chunk was not parsed");
    const auto acp_tool = acp.parse(R"({"jsonrpc":"2.0","method":"session/update","params":{"sessionId":"s1","update":{"sessionUpdate":"tool_call","toolCallId":"t1","title":"Bash","status":"in_progress","rawInput":{"command":"pwd"}}}})");
    expect(acp_tool.size() == 1 && acp_tool[0].kind == stellar::EventKind::ToolStarted && acp_tool[0].tool_id == "t1" &&
           acp_tool[0].detail == "pwd", "ACP tool start was not parsed");
    const auto acp_write = acp.parse(R"({"jsonrpc":"2.0","method":"session/update","params":{"sessionId":"s1","update":{"sessionUpdate":"tool_call","toolCallId":"t2","title":"Write","status":"in_progress","rawInput":{"path":"main.cpp","content":"int main() {}"}}}})");
    expect(acp_write.size() == 1 && acp_write[0].detail == "main.cpp", "ACP file path was not parsed");
    const auto acp_progress = acp.parse(R"({"jsonrpc":"2.0","method":"session/update","params":{"sessionId":"s1","update":{"sessionUpdate":"tool_call_update","toolCallId":"t2","title":"Write","status":"in_progress","rawInput":{"path":"src/main.cpp"}}}})");
    expect(acp_progress.size() == 1 && acp_progress[0].kind == stellar::EventKind::ToolStarted &&
           acp_progress[0].tool_id == "t2" && acp_progress[0].detail == "src/main.cpp",
           "ACP progress did not preserve late tool input");
    const auto acp_result = acp.parse(R"({"jsonrpc":"2.0","method":"session/update","params":{"sessionId":"s1","update":{"sessionUpdate":"tool_call_update","toolCallId":"t1","status":"completed","content":[{"type":"text","text":"/workspace"}]}}})");
    expect(acp_result.size() == 1 && acp_result[0].kind == stellar::EventKind::ToolFinished && !acp_result[0].is_error &&
           acp_result[0].text == "/workspace", "ACP tool completion was not parsed");
    const auto acp_raw = acp.parse(R"({"jsonrpc":"2.0","method":"session/update","params":{"sessionId":"s1","update":{"sessionUpdate":"tool_call_update","toolCallId":"t3","status":"failed","rawOutput":"src/main.cpp:4:5: error: expected ';'\nnext line\n"}}})");
    expect(acp_raw.size() == 1 && acp_raw[0].text == "src/main.cpp:4:5: error: expected ';'\nnext line\n",
           "ACP raw output stayed JSON escaped");
    expect(stellar::parse_diagnostics(acp_raw[0].text).size() == 1, "real ACP output did not produce a diagnostic");

    // Codex's app server, as it says a run (recorded from codex-cli 0.179).
    stellar::CodexEventParser codex;
    const auto codex_run = codex.parse(R"({"method":"item/started","params":{"threadId":"t","turnId":"u","item":{"type":"commandExecution","id":"e1","command":"/usr/bin/bash -lc 'npm test'","status":"inProgress","commandActions":[{"type":"unknown","command":"npm test"}]}}})");
    expect(codex_run.size() == 1 && codex_run[0].kind == stellar::EventKind::ToolStarted && codex_run[0].name == "Bash" && codex_run[0].detail == "npm test" && codex_run[0].session_id == "t" &&
           codex_run[0].text.find("\"command\":\"npm test\"") != std::string::npos, "a Codex command was not parsed as itself");
    const auto codex_ran = codex.parse(R"({"method":"item/completed","params":{"threadId":"t","item":{"type":"commandExecution","id":"e1","command":"x","status":"completed","commandActions":[],"aggregatedOutput":"1 failed","exitCode":1}}})");
    expect(codex_ran.size() == 1 && codex_ran[0].kind == stellar::EventKind::ToolFinished && codex_ran[0].is_error && codex_ran[0].text == "1 failed", "a Codex command that failed passed");
    const auto codex_read = codex.parse(R"({"method":"item/started","params":{"threadId":"t","item":{"type":"commandExecution","id":"e2","command":"cat a.txt","status":"inProgress","commandActions":[{"type":"read","command":"cat a.txt","name":"a.txt","path":"a.txt"}]}}})");
    expect(codex_read.size() == 1 && codex_read[0].name == "Read" && codex_read[0].detail == "a.txt", "a file Codex reads is not a read");
    const auto codex_edit = codex.parse(R"({"method":"item/started","params":{"threadId":"t","item":{"type":"fileChange","id":"f1","status":"inProgress","changes":[{"path":"a.c","kind":{"type":"update"},"diff":"@@ -1,2 +1,2 @@\n int a;\n-int b;\n+int c;\n"},{"path":"b.c","kind":{"type":"add"},"diff":"new\n"}]}}})");
    expect(codex_edit.size() == 2 && codex_edit[0].name == "Edit" && codex_edit[0].tool_id == "f1:0" && codex_edit[0].text.find("int c;") != std::string::npos && codex_edit[1].name == "Write",
           "a Codex edit of two files is not two steps");
    const auto codex_edited = codex.parse(R"({"method":"item/completed","params":{"threadId":"t","item":{"type":"fileChange","id":"f1","status":"completed","changes":[{"path":"a.c","kind":{"type":"update"},"diff":""},{"path":"b.c","kind":{"type":"add"},"diff":""},{"path":"c.c","kind":{"type":"delete"},"diff":""}]}}})");
    expect(codex_edited.size() == 4 && codex_edited[2].kind == stellar::EventKind::ToolStarted && codex_edited[2].detail == "c.c" && !codex_edited[3].is_error, "a file known only at the end of a Codex edit was lost");
    const auto codex_delta = codex.parse(R"({"method":"item/agentMessage/delta","params":{"threadId":"t","turnId":"u","itemId":"m","delta":"do"}})");
    const auto codex_said = codex.parse(R"({"method":"item/completed","params":{"threadId":"t","item":{"type":"agentMessage","id":"m","text":"done","phase":"final_answer"}}})");
    expect(codex_delta.size() == 1 && codex_delta[0].kind == stellar::EventKind::AssistantDelta && codex_said.size() == 1 && codex_said[0].text == "done" && codex_said[0].message_id == "m", "a Codex answer was not parsed");
    for (int i = 0; i < 2; ++i) codex.parse(R"({"method":"thread/tokenUsage/updated","params":{"threadId":"t","tokenUsage":{"last":{"inputTokens":100,"cachedInputTokens":80,"outputTokens":5},"total":{"inputTokens":900}}}})");
    expect(codex.has_usage && codex.input_tokens == 200 && codex.cache_tokens == 160 && codex.output_tokens == 10, "Codex's tokens are not those of the run");
    expect(stellar::codex_error(R"({"message":"401","codexErrorInfo":"unauthorized"})") == "Not logged in · 401" &&
           stellar::codex_error(R"({"message":"{\"error\":{\"message\":\"No such model\"}}"})") == "No such model", "a Codex error is not in words");
    expect(stellar::harness_at(3) == stellar::Harness::Codex && stellar::harness_from_key("codex", stellar::Harness::ClaudeCode) == stellar::Harness::Codex &&
           std::string(stellar::harness_label(stellar::Harness::Codex)) == "Codex" && stellar::harness_at(9) == stellar::Harness::ClaudeCode, "Codex is not a harness");
    // Grok and Cursor: after Codex in every list, started as grok and cursor-agent, their model left to their own CLI.
    expect(stellar::harness_at(4) == stellar::Harness::Grok && stellar::harness_at(5) == stellar::Harness::Cursor &&
           stellar::harness_from_key("grok", stellar::Harness::ClaudeCode) == stellar::Harness::Grok &&
           stellar::harness_from_key("cursor", stellar::Harness::ClaudeCode) == stellar::Harness::Cursor &&
           std::string(stellar::harness_label(stellar::Harness::Grok)) == "Grok" && std::string(stellar::harness_label(stellar::Harness::Cursor)) == "Cursor", "Grok and Cursor are not harnesses");
    expect(std::string(stellar::harness_executable(stellar::Harness::Cursor)) == "cursor-agent" && std::string(stellar::harness_executable(stellar::Harness::Grok)) == "grok" &&
           std::string(stellar::harness_executable(stellar::Harness::Copilot)) == "copilot", "a harness is started as the wrong program");
    expect(std::string(stellar::harness_login(stellar::Harness::Grok)) == "grok login" && std::string(stellar::harness_login(stellar::Harness::Cursor)) == "cursor-agent login" &&
           std::string(stellar::harness_login(stellar::Harness::ClaudeCode)) == "claude auth login", "the sign-in command of a harness is wrong");
    expect(stellar::harness_plain(stellar::Harness::Copilot) && stellar::harness_plain(stellar::Harness::Grok) && stellar::harness_plain(stellar::Harness::Cursor) &&
           !stellar::harness_plain(stellar::Harness::Codex) && !stellar::harness_plain(stellar::Harness::KimiCode), "the harnesses that keep their model to their own CLI are told wrongly");
    expect(stellar::harness_known("grok") && stellar::harness_known("cursor") && stellar::harness_known("copilot") && !stellar::harness_known("cursor-agent") && !stellar::harness_known(""), "a harness key is told wrongly");
    // Antigravity: last in every list, started as agy, its model left to its own CLI.
    expect(stellar::harness_at(6) == stellar::Harness::Antigravity && stellar::harness_at(7) == stellar::Harness::ClaudeCode &&
           stellar::harness_from_key("antigravity", stellar::Harness::ClaudeCode) == stellar::Harness::Antigravity && stellar::harness_known("antigravity") && !stellar::harness_known("agy") &&
           std::string(stellar::harness_label(stellar::Harness::Antigravity)) == "Antigravity" && std::string(stellar::harness_executable(stellar::Harness::Antigravity)) == "agy" &&
           std::string(stellar::harness_login(stellar::Harness::Antigravity)) == "agy login" && stellar::harness_plain(stellar::Harness::Antigravity), "Antigravity is not a harness");
    // It names its tools in its own way, and what they are given with capitals.
    const stellar::KimiAcpEventParser antigravity;
    const auto agy_command = antigravity.parse(R"({"method":"session/update","params":{"sessionId":"s","update":{"sessionUpdate":"tool_call","toolCallId":"c1","name":"run_command","kind":"execute","title":"make test","rawInput":{"CommandLine":"make test","WaitMsBeforeAsync":5000}}}})");
    expect(agy_command.size() == 1 && agy_command[0].kind == stellar::EventKind::ToolStarted && agy_command[0].name == "Bash" && agy_command[0].detail == "make test" &&
           agy_command[0].text.find("\"command\":\"make test\"") != std::string::npos, "an Antigravity command is not read as one");
    const auto agy_write = antigravity.parse(R"({"method":"session/update","params":{"sessionId":"s","update":{"sessionUpdate":"tool_call_update","toolCallId":"c2","name":"write_file","status":"in_progress","title":"File a.md","rawInput":{"Path":"/w/a.md","Content":"x"}}}})");
    expect(agy_write.size() == 1 && agy_write[0].name == "Write" && agy_write[0].detail == "/w/a.md", "an Antigravity edit does not say its file");
    const auto other_tool = antigravity.parse(R"({"method":"session/update","params":{"sessionId":"s","update":{"sessionUpdate":"tool_call","toolCallId":"c3","title":"Read file","kind":"read","rawInput":{"path":"b.md"}}}})");
    expect(other_tool.size() == 1 && other_tool[0].name == "Read file" && other_tool[0].detail == "b.md", "another harness's step lost its title");
    // A read-only run holds by refusing what it asks: settings that let it change things unasked are told.
    expect(stellar::antigravity_unasked("").empty() && stellar::antigravity_unasked("not json").empty() && stellar::antigravity_unasked("[]").empty() &&
           stellar::antigravity_unasked(R"j({"toolPermission":"request-review","permissions":{"allow":["command(git status)","read_file(*)"]}})j").empty() &&
           stellar::antigravity_unasked(R"j({"toolPermission":"always-proceed"})j") == "toolPermission: always-proceed" &&
           stellar::antigravity_unasked(R"j({"permissions":{"allow":["read_file(*)","write_file(src/)"]}})j") == "write_file(src/)" &&
           stellar::antigravity_unasked(R"j({"permissions":{"allow":["command(*)"]}})j") == "command(*)", "what Antigravity may do unasked is told wrongly");
    // Its models: one for each effort there, one here, with the effort chosen apart.
    const auto agy_models = stellar::antigravity_model_list("Fetching available models...\ngemini-4-neon-high\tGemini Neon (High)\ngemini-4-neon-xhigh\tGemini Neon (XHigh)\r\ngemini-pro-orchestrator\tOrchestrator (Carbon)\nsolo-high\tSolo (High)\nclaude-opus-5-5-low\tClaude Opus 5.5 (Low)\nclaude-opus-5-5-high\tClaude Opus 5.5 (High)\n");
    expect(agy_models == stellar::AntigravityModels{{"gemini-4-neon", "Gemini Neon"}, {"gemini-pro-orchestrator", "Orchestrator (Carbon)"}, {"solo-high", "Solo (High)"}, {"claude-opus-5-5", "Claude Opus 5.5"}}, "Antigravity's models are listed wrongly");
    expect(stellar::antigravity_model_list("").empty() && stellar::antigravity_model_list("Please sign in\nerror:\tnot now\nnot signed in\tyet").empty(), "what is not a list of models was read as one");
    expect(stellar::antigravity_effort("high", {"low", "medium", "high"}) == "high" && stellar::antigravity_effort("xhigh", {"low", "medium", "high"}) == "high" &&
           stellar::antigravity_effort("low", {"medium", "high"}) == "medium" && stellar::antigravity_effort("high", {}).empty(), "an effort a model does not offer is asked of it");
    // What a read-only Antigravity run may do in the shell: look, and nothing that writes or runs.
    for (const char* looks : {"ls -la src", "find . -maxdepth 4 -not -path '*/.*' && echo \"---RG---\" && rg -n -i \"cart|total\" .",
            "git log -n 5 --oneline && echo \"--- SHOW ---\" && git show --stat HEAD && git show HEAD", "cat a.txt | head -20", "cd api; git -C web --no-pager diff --exit-code",
            "rg foo 2>/dev/null | sort -u | uniq -c | sort -rn", "sed -n '1,80p' src/a.cpp", "sed -n 5p a", "grep -rn \"a > b; rm\" . 2>&1", "git grep -n Open", "git log -SOrder", "ls *.md", "ls\nls src\n"})
        expect(stellar::command_only_reads(looks), (std::string("a command that only looks was refused: ") + looks).c_str());
    for (const char* acts : {"", " ; ", "rm -rf x", "ls; rm x", "ls && touch a", "ls | sh", "ls & rm x", "ls > a", "ls 2>/dev/nullx", "ls 2>a", "echo a >> b", "cat <(rm x)", "echo $(rm x)", "echo \"$(rm x)\"", "echo `rm x`",
            "echo \"`rm x`\"", "find . -delete", "find . -exec rm {} +", "find . -ex''ec rm x", "find . \\-delete", "find . -fprint a", "find *", "rg --pre ./x a", "rg --pre=./x a", "rg a *", "git commit -m a", "git diff --output=a",
            "git diff --outp=a", "git diff --ext-diff", "git -c core.pager=x log", "git grep -nOsh a", "git grep --open-files-in-pager=sh a", "git", "git -C", "git branch x", "sort -o a b", "sort --compress-program=x a", "uniq a b",
            "sed -i s/a/b/ f", "sed -n 'w a' f", "sed -n p -i f", "sed -n 1p -i f", "A=1 ls", "ls # it's\nrm x", "ls 'a", "ls \\\n", "ls &&", "ls |", "&& ls", "ls || ", "awk 1 a", "xargs rm", "python3 a.py", "make", "./ls", "ls |& sh", "{ ls; }", "(ls)"})
        expect(!stellar::command_only_reads(acts), (std::string("a command that is not only a look was let through: ") + acts).c_str());
    for (const auto harness : stellar::kHarnesses) expect(stellar::harness_from_key(stellar::harness_key(harness), stellar::Harness::ClaudeCode) == harness, "a harness does not come back from its key");
    // Voice: what was dictated as a composer takes it, and the command a spoken order means.
    expect(stellar::voice_composer_text("Haz el salto más pesado y corre barra Playtest.") == "Haz el salto más pesado y corre /playtest" &&
           stellar::voice_composer_text("mira arroba src/main.cpp, luego slash review") == "mira @src/main.cpp, luego /review" &&
           stellar::voice_composer_text("  Fix the jump.  ") == "Fix the jump.", "dictated words are not written as a composer takes them");
    {
        const std::vector<stellar::VoiceCommand> commands = {
            {"Ask the Captain", "What was done, where things are, and what to do next", "captain.open"},
            {"New chat", "Start an empty conversation", "thread.new"},
            {"Archive chat", "Move the open conversation to Archived", "thread.archive"},
            {"Next workspace tab", "Switch to the workspace on the right", "workspace.next"},
            {"Previous workspace tab", "Switch to the workspace on the left", "workspace.previous"},
            {"Settings", "Theme, harness, voice and the rest", "nav.settings"},
            {"Review code changes", "Open checkpoints and verification", "checkpoint.review"},
        };
        const auto settings = stellar::voice_match("Abre los ajustes, por favor.", commands);
        const auto next = stellar::voice_match("siguiente pestaña", commands);
        const auto chat = stellar::voice_match("New chat", commands);
        const auto vague = stellar::voice_match("la pestaña del espacio", commands);
        const auto none = stellar::voice_match("qué hora es en Lima", commands);
        expect(settings.index == 5 && settings.query == "settings", "abre los ajustes does not mean Settings");
        expect(next.index == 3 && chat.index == 1, "a spoken order does not find its command");
        expect(vague.index == -1 && vague.query == "tab workspace", "an order that fits two commands chose one");
        expect(none.index == -1, "words that name no command chose one");
        std::string rest;
        expect(stellar::voice_addressed("Stellar, abre los ajustes.", rest) == stellar::VoiceTo::Stellar && rest == "abre los ajustes." &&
               stellar::voice_addressed("Capitán: ¿qué falta?", rest) == stellar::VoiceTo::Captain && rest == "¿qué falta?" &&
               stellar::voice_addressed("Haz el salto más alto", rest) == stellar::VoiceTo::Text && rest == "Haz el salto más alto" &&
               stellar::voice_addressed("Stellar", rest) == stellar::VoiceTo::Text, "who a dictation is for is not read from its first word");
        expect(stellar::voice_action_asks("thread.archive") && stellar::voice_action_asks("workspace.close") && !stellar::voice_action_asks("nav.settings"), "which orders ask first is wrong");
    }
    {
        // The microphone's levels as Voxtype sends them, in pieces, and the bars drawn from them.
        stellar::VoiceLevels levels;
        std::string sent;
        for (std::uint32_t n = 0; n < 20; ++n) {
            const float high = n >= 8 && n < 12 ? 0.5f : 0.0001f, low = -high, db = 0.0f;
            char record[16];
            std::memcpy(record, &n, 4); std::memcpy(record + 4, &low, 4); std::memcpy(record + 8, &high, 4); std::memcpy(record + 12, &db, 4);
            sent.append(record, 16);
        }
        levels.feed(sent.data(), 7);
        levels.feed(sent.data() + 7, sent.size() - 7);
        const auto bars = levels.bars(6, 4);   // bars of four levels: 0-3, 4-7, 8-11 (loud), 12-15, 16-19, and the one not begun
        expect(bars.size() == 6 && bars[0] == 0.0f && bars[1] == 0.0f && bars[2] > 0.85f && bars[3] == 0.0f && bars[5] == 0.0f, "the microphone's levels do not become their bars");
        expect(levels.bars(2, 4)[0] == 0.0f && levels.bars(3, 4)[0] == bars[3], "a bar changed with how many are asked for");
    }
#ifndef _WIN32
    {
        // Antigravity itself, played by a script: the agy of a run stays open for the next one.
        const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-agy-tests-" + std::to_string(getpid()));
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "bin");
        std::filesystem::create_directories(root / "work");
        std::filesystem::create_directories(root / "other");
        std::filesystem::create_directories(root / ".gemini/antigravity-cli");
        {
            std::ofstream script(root / "bin" / "agy");
            script << R"j(#!/bin/sh
echo "start $$" >> "$HOME/log"
n=0
while IFS= read -r line; do
  echo "$line" >> "$HOME/log"
  id=$(printf '%s' "$line" | sed -n 's/.*"id":\([0-9]*\).*/\1/p')
  s=$(printf '%s' "$line" | sed -n 's/.*"sessionId":"\([^"]*\)".*/\1/p')
  case "$line" in
    *'"session/new"'*) n=$((n+1)); echo "{\"jsonrpc\":\"2.0\",\"id\":$id,\"result\":{\"sessionId\":\"$$-$n\"}}";;
    *'"session/prompt"'*)
      case "$line" in *WAIT*) echo waiting >> "$HOME/log"; sleep 20;; esac
      echo "{\"jsonrpc\":\"2.0\",\"method\":\"session/update\",\"params\":{\"sessionId\":\"$s\",\"update\":{\"sessionUpdate\":\"agent_message_chunk\",\"content\":{\"type\":\"text\",\"text\":\"from $s\"}}}}"
      echo "{\"jsonrpc\":\"2.0\",\"id\":$id,\"result\":{\"stopReason\":\"end_turn\"}}"
      echo "{\"jsonrpc\":\"2.0\",\"method\":\"session/update\",\"params\":{\"sessionId\":\"$s\",\"update\":{\"sessionUpdate\":\"agent_message_chunk\",\"content\":{\"type\":\"text\",\"text\":\"LATE\"}}}}"
      echo "{\"jsonrpc\":\"2.0\",\"id\":\"ask-$s\",\"method\":\"session/request_permission\",\"params\":{\"sessionId\":\"$s\",\"toolCall\":{\"kind\":\"edit\"},\"options\":[{\"optionId\":\"yes\",\"kind\":\"allow_once\"},{\"optionId\":\"no\",\"kind\":\"reject_once\"}]}}";;
    *'"method"'*) echo "{\"jsonrpc\":\"2.0\",\"id\":$id,\"result\":{}}";;
  esac
done
echo "left $$" >> "$HOME/log"
)j";
        }
        std::filesystem::permissions(root / "bin" / "agy", std::filesystem::perms::owner_all);
        const std::string old_path = std::getenv("PATH") ? std::getenv("PATH") : "", old_home = std::getenv("HOME") ? std::getenv("HOME") : "";
        setenv("PATH", ((root / "bin").string() + ":" + old_path).c_str(), 1);
        setenv("HOME", root.c_str(), 1);
        const auto log = [&] {
            std::ifstream in(root / "log");
            return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        };
        const auto times = [&](const std::string& what) {
            const auto text = log();
            int found = 0;
            for (auto at = text.find(what); at != std::string::npos; at = text.find(what, at + what.size())) ++found;
            return found;
        };
        const auto soon = [&](const std::string& what, int count) {
            for (int i = 0; i < 250 && times(what) < count; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
            return times(what) == count;
        };
        stellar::RunOptions options;
        options.harness = stellar::Harness::Antigravity;
        options.working_directory = root / "work";
        options.prompt = "hello";
        std::string session, said;
        // Each run has a process of its own, as a chat and the review of its run have.
        const auto run = [&] {
            stellar::ClaudeProcess process;
            std::string error;
            session.clear();
            said.clear();
            if (!process.start(options, error)) return false;
            for (int i = 0; i < 500; ++i) {
                for (const auto& event : process.drain()) {
                    if (event.kind == stellar::EventKind::SessionStarted) session = event.session_id;
                    if (event.kind == stellar::EventKind::AssistantDelta) said += event.text;
                    if (event.kind == stellar::EventKind::RunFinished) return !event.is_error;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            return false;
        };
        expect(run() && said == "from " + session && times("start ") == 1, "a run with agy did not end");
        const auto first = session;
        expect(run() && said == "from " + session && session != first && times("start ") == 1 && times("\"initialize\"") == 1, "the agy of a run was not taken by the next, or what it said late was shown in it");
        expect(soon("\"optionId\":\"no\"", 1) && times("\"optionId\":\"yes\"") == 0, "what a run of before asked was answered yes in the next");
        options.session_id = first;
        expect(run() && session == first && said == "from " + first && times("start ") == 1 && times("\"session/resume\"") == 1, "an open agy did not take a chat up again");
        options.session_id.clear();
        options.model = "m";
        expect(run() && times("start ") == 1, "choosing a model started another agy");
        options.model.clear();
        expect(run() && times("start ") == 2 && soon("left ", 1), "a run left to the default model got the one chosen before");
        { std::ofstream settings(root / ".gemini/antigravity-cli/settings.json"); settings << "{\"model\":\"x\"}"; }
        expect(run() && times("start ") == 3 && soon("left ", 2), "an agy with the settings of before was used");
        options.working_directory = root / "other";
        expect(run() && times("start ") == 4 && soon("left ", 3), "an agy of another workspace was used");
        {
            stellar::ClaudeProcess process;
            std::string error;
            options.prompt = "WAIT";
            expect(process.start(options, error) && soon("waiting", 1), "the run to stop did not start");
            process.stop();
            expect(!process.running() && times("start ") == 4, "a stopped run goes on");
        }
        options.prompt = "hello";
        expect(run() && times("start ") == 5, "the agy of a stopped run was used again");
        const auto last = stellar::take_open_antigravity(root / "none", "", false, false);
        expect(!last && soon("left ", 4), "an agy that does not fit stays open");
        setenv("PATH", old_path.c_str(), 1);
        if (old_home.empty()) unsetenv("HOME"); else setenv("HOME", old_home.c_str(), 1);
        std::filesystem::remove_all(root);
    }
#endif
#ifndef _WIN32
    {
        // Voxtype itself, played by a script: start records, stop writes the words and the outcome.
        const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-voice-tests-" + std::to_string(getpid()));
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "bin");
        std::filesystem::create_directories(root / "run" / "voxtype");
        {
            std::ofstream script(root / "bin" / "voxtype");
            script << "#!/bin/sh\nR=\"$XDG_RUNTIME_DIR/voxtype\"\ncase \"$2\" in\n"
                      "start) for a in \"$@\"; do case \"$a\" in --file=*) echo \"${a#--file=}\" > \"$R/want\";; esac; done; echo recording > \"$R/state\";;\n"
                      "stop) printf 'Hola mundo.\\n' > \"$(cat \"$R/want\")\"; echo idle > \"$R/state\"; printf '{\"outcome\":\"ok\",\"at_ms\":%s}' \"$(( $(date +%s) + 1 ))000\" > \"$R/outcome.json\";;\n"
                      "cancel) echo idle > \"$R/state\";;\nesac\n";
        }
        std::filesystem::permissions(root / "bin" / "voxtype", std::filesystem::perms::owner_all);
        const std::string old_path = std::getenv("PATH") ? std::getenv("PATH") : "", old_run = std::getenv("XDG_RUNTIME_DIR") ? std::getenv("XDG_RUNTIME_DIR") : "";
        setenv("XDG_RUNTIME_DIR", (root / "run").c_str(), 1);
        stellar::Voice voice(root / "heard.txt");
        std::string error, text;
        setenv("PATH", "/nonexistent", 1);
        expect(!voice.start(error) && error.find("not found") != std::string::npos, "voice started without Voxtype");
        setenv("PATH", ((root / "bin").string() + ":" + old_path).c_str(), 1);
        expect(!voice.start(error) && error.find("not running") != std::string::npos, "voice started with Voxtype stopped");
        { std::ofstream pid(root / "run" / "voxtype" / "pid"); pid << getpid(); }
        { std::ofstream state(root / "run" / "voxtype" / "state"); state << "idle\n"; }
        expect(stellar::voice_status().running && stellar::voice_status().state == "idle", "a running Voxtype is not seen");
        expect(voice.start(error) && voice.phase() == stellar::Voice::Phase::Listening, "voice did not start listening");
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        expect(voice.poll(text) == stellar::Voice::Heard::Nothing, "voice heard words while still listening");
        voice.stop();
        auto heard = stellar::Voice::Heard::Nothing;
        for (int i = 0; i < 100 && heard == stellar::Voice::Heard::Nothing; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            heard = voice.poll(text);
        }
        expect(heard == stellar::Voice::Heard::Text && text == "Hola mundo." && voice.phase() == stellar::Voice::Phase::Idle, "what was said did not come back");
        expect(voice.start(error), "voice did not start a second time");
        voice.cancel();
        expect(voice.phase() == stellar::Voice::Phase::Idle && voice.poll(text) == stellar::Voice::Heard::Nothing, "a cancelled dictation gave words");
        setenv("PATH", old_path.c_str(), 1);
        if (old_run.empty()) unsetenv("XDG_RUNTIME_DIR"); else setenv("XDG_RUNTIME_DIR", old_run.c_str(), 1);
        std::filesystem::remove_all(root);
    }
#endif
    {
        // Without Voxtype, an engine hears in its place behind the same start, stop and poll.
        struct Told : stellar::VoiceEngine {
            bool can = true, stopped = false, cancelled = false;
            std::string words;
            bool start(std::string& error) override { if (!can) error = "no microphone"; return can; }
            void stop() override { stopped = true; }
            void cancel() override { cancelled = true; }
            stellar::Voice::Heard poll(std::string& text) override {
                if (!stopped) return stellar::Voice::Heard::Nothing;
                text = words;
                return words.empty() ? stellar::Voice::Heard::Silence : stellar::Voice::Heard::Text;
            }
        } engine;
        stellar::Voice voice;
        voice.use(&engine);
        std::string error, text;
        engine.can = false;
        expect(voice.own() && !voice.start(error) && error == "no microphone" && voice.phase() == stellar::Voice::Phase::Idle, "an engine that cannot listen started");
        engine.can = true;
        expect(voice.start(error) && voice.phase() == stellar::Voice::Phase::Listening, "the engine did not start listening");
        expect(voice.poll(text) == stellar::Voice::Heard::Nothing, "the engine gave words while still listening");
        engine.words = "Hola mundo.";
        voice.stop();
        expect(engine.stopped && voice.phase() == stellar::Voice::Phase::Writing, "the engine was not told to stop");
        expect(voice.poll(text) == stellar::Voice::Heard::Text && text == "Hola mundo." && voice.phase() == stellar::Voice::Phase::Idle, "what the engine heard did not come back");
        engine.stopped = false;
        expect(voice.start(error), "the engine did not start a second time");
        voice.cancel();
        expect(engine.cancelled && voice.phase() == stellar::Voice::Phase::Idle, "the engine was not told to drop it");
        voice.use(nullptr);
        expect(!voice.own(), "Voxtype did not come back");
    }
}

void image_attachment_tests() {
    expect(stellar::base64_encode("") == "", "empty image encoding failed");
    expect(stellar::base64_encode("f") == "Zg==", "one-byte image encoding failed");
    expect(stellar::base64_encode("fo") == "Zm8=", "two-byte image encoding failed");
    expect(stellar::base64_encode("foo") == "Zm9v", "three-byte image encoding failed");
    expect(stellar::base64_encode(std::string("\x89PNG\r\n\x1a\n", 8)) == "iVBORw0KGgo=", "PNG signature encoding failed");
}

void notification_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-notification-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::NotificationStore store(root);
    for (int i = 0; i < 55; ++i) {
        store.add({"", "Run " + std::to_string(i), "Body", "run", "agent", "", 1000 + i, false});
    }
    expect(store.entries().size() == 50 && store.entries().front().title == "Run 5" && store.entries().back().title == "Run 54",
           "notification history did not retain the newest 50 entries");
    stellar::NotificationStore reloaded(root);
    expect(reloaded.entries().size() == 50 && reloaded.find(store.entries().back().id).has_value(),
           "notification history or action metadata did not survive reload");
    const auto latest_id = reloaded.entries().back().id;
    reloaded.update_body(latest_id, "Run cost · $0.25");
    expect(stellar::NotificationStore(root).find(latest_id)->body == "Run cost · $0.25",
           "run receipt update was not persisted");
    reloaded.clear();
    expect(reloaded.entries().empty() && stellar::NotificationStore(root).entries().empty(), "clearing notifications was not persisted");
    // Undo: what was cleared comes back before what arrived since, within the same limit.
    const auto cleared = store.entries();
    reloaded.add({"", "After", "", "run", "", "", 0, false});
    reloaded.restore(cleared);
    expect(reloaded.entries().size() == 50 && reloaded.entries().back().title == "After" && reloaded.entries().front().title == "Run 6",
           "cleared notifications did not come back in order");
    expect(stellar::NotificationStore(root).entries().size() == 50, "restored notifications were not saved");
    std::filesystem::remove_all(root);
}

void recall_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-recall-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::RecallStore store(root);
    expect(!store.storage_exists() && store.entries().empty(), "new Recall library was not empty");
    store.remember("  Fix the auth boundary  ", 10);
    store.remember("Fix the auth boundary", 20);
    store.remember("Write the release notes", 30);
    expect(store.entries().size() == 2 && store.storage_exists(), "Recall prompts were not persisted");
    const auto ranked = store.recommend();
    expect(ranked.size() == 2 && ranked[0]->text == "Fix the auth boundary" && ranked[0]->uses == 2,
           "Recall did not rank repeated prompts first");
    const auto docs = store.recommend("release");
    expect(docs.size() == 1 && store.toggle_pin(docs[0]->id), "Recall search or pin failed");
    expect(store.recommend()[0]->text == "Write the release notes", "pinned prompt did not move to the top");
    stellar::RecallStore reloaded(root);
    expect(reloaded.entries().size() == 2 && reloaded.recommend()[0]->pinned &&
           reloaded.recommend("auth")[0]->uses == 2, "Recall ranking did not survive reload");
    reloaded.erase(reloaded.recommend("auth")[0]->id);
    expect(stellar::RecallStore(root).entries().size() == 1, "forgetting a Recall prompt was not persisted");
    std::filesystem::remove_all(root);
}

void profile_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-profile-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    stellar::WorkspaceProfileStore store(root);
    store.data.interface_zoom = 1.35f;
    store.data.editor_zoom = 1.2f;
    store.data.theme = 16;
    store.data.harness = 1;
    store.data.run_mode = 2;
    store.data.claude_model = "opus";
    store.data.claude_effort = "xhigh";
    store.data.kimi_model = "kimi-code/kimi-for-coding";
    store.data.kimi_effort = "high";
    store.data.left_sidebar = false;
    store.data.right_sidebar = true;
    store.data.vector_recall = false;
    store.data.watch_checks = true;
    store.data.opening_sound = false;
    store.data.shortcuts["memory.open"] = "Ctrl+Alt+M";
    store.save();
    stellar::WorkspaceProfileStore reloaded(root);
    expect(reloaded.data.interface_zoom == 1.35f && reloaded.data.editor_zoom == 1.2f && reloaded.data.theme == 16,
           "appearance profile did not survive reload");
    expect(reloaded.data.harness == 1 && reloaded.data.run_mode == 2 && !reloaded.data.left_sidebar &&
           reloaded.data.right_sidebar && !reloaded.data.vector_recall && reloaded.data.watch_checks &&
           !reloaded.data.opening_sound, "workspace behavior profile did not survive reload");
    expect(reloaded.data.shortcuts.at("memory.open") == "Ctrl+Alt+M", "shortcut profile did not survive reload");
    expect(reloaded.data.claude_model == "opus" && reloaded.data.claude_effort == "xhigh" &&
           reloaded.data.kimi_model == "kimi-code/kimi-for-coding" && reloaded.data.kimi_effort == "high",
           "model or effort profile did not survive reload");
    {
        std::ofstream legacy(root / ".stellar" / "profile.json", std::ios::trunc);
        legacy << "{\"version\":1,\"right_sidebar\":true}\n";
    }
    stellar::WorkspaceProfileStore migrated(root);
    expect(!migrated.data.right_sidebar, "legacy profile did not migrate to a folded context panel");
    migrated.save();
    expect(stellar::WorkspaceProfileStore(root).data.right_sidebar == false,
           "migrated context preference did not survive reload");
    for (const int theme : {19, 20, 21}) {
        stellar::WorkspaceProfileStore graphite(root);
        graphite.data.theme = theme;
        graphite.save();
        expect(stellar::WorkspaceProfileStore(root).data.theme == theme, "Wormhole theme did not survive reload");
    }
    {
        stellar::WorkspaceProfileStore unknown(root);
        unknown.data.theme = 22;
        unknown.save();
        expect(stellar::WorkspaceProfileStore(root).data.theme == 12, "unknown theme did not fall back to Earth Dark");
    }
    // An isolated task's worktree uses the profile of the workspace it was created from.
    expect(stellar::profile_workspace(root / ".stellar" / "wt" / "fix-login") == root && stellar::profile_workspace(root / "wt" / "fix-login") == root / "wt" / "fix-login",
           "a worktree under .stellar/wt did not resolve to its workspace");
    const auto worktree = root / ".stellar" / "missions" / "mission-1-1" / "worktree";
    expect(stellar::profile_workspace(worktree) == root, "a mission worktree did not resolve to its workspace's profile");
    expect(stellar::profile_workspace(worktree / "") == root, "a trailing separator changed the profile's workspace");
    expect(stellar::profile_workspace(worktree / ".stellar" / "missions" / "mission-2-1" / "worktree") == root,
           "a worktree inside a worktree did not resolve to the outermost workspace");
    expect(stellar::profile_workspace(root) == root, "a plain workspace does not own its profile");
    expect(stellar::profile_workspace(worktree / "src") == worktree / "src", "a folder inside a worktree was taken for a task");
    expect(stellar::profile_workspace(root / ".stellar" / "compare" / "run-1" / "worktree") == root / ".stellar" / "compare" / "run-1" / "worktree",
           "a comparison worktree was taken for a task");
    expect(stellar::profile_workspace(root / "missions" / "one" / "worktree") == root / "missions" / "one" / "worktree",
           "a folder named worktree outside .stellar was taken for a task");
    {
        stellar::WorkspaceProfileStore parent(root);
        parent.data.theme = 21;
        parent.data.claude_model = "opus";
        parent.data.shortcuts["memory.open"] = "Ctrl+Alt+M";
        parent.save();
        std::filesystem::create_directories(worktree);
        stellar::WorkspaceProfileStore inside(worktree);
        expect(inside.data.theme == 21 && inside.data.claude_model == "opus" &&
               inside.data.shortcuts.at("memory.open") == "Ctrl+Alt+M", "a task did not start with its workspace's profile");
        // A setting changed inside the task is the workspace's setting after returning.
        inside.data.theme = 20;
        inside.data.harness = 1;
        inside.save();
        expect(!std::filesystem::exists(worktree / ".stellar" / "profile.json"), "a task wrote a profile of its own");
        const stellar::WorkspaceProfileStore returned(root);
        expect(returned.data.theme == 20 && returned.data.harness == 1 && returned.data.claude_model == "opus",
               "a setting changed inside a task was lost on return");
    }
    std::filesystem::remove_all(root);
}

} // namespace

void file_tree_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-file-tree-test-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "src");
    std::filesystem::create_directories(root / "Docs");
    std::filesystem::create_directories(root / ".git");
    stellar::write_file(root / "b.txt", "b");
    stellar::write_file(root / "A.md", "a");
    stellar::write_file(root / ".env", "secret");
    const auto entries = stellar::list_file_tree(root);
    std::vector<std::string> names;
    for (const auto& entry : entries) names.push_back(entry.path.filename().string() + (entry.directory ? "/" : ""));
    expect(names == std::vector<std::string>{"Docs/", "src/", "A.md", "b.txt"}, "file tree lists folders first, sorted, without hidden entries");
    expect(stellar::list_file_tree(root / "missing").empty(), "a missing folder lists nothing");
    const auto icon = stellar::file_tree_icon(stellar::FileTreeIcon::Folder, 40, 1.0f, 0.5f, 0.0f, 1.0f);
    expect(icon.size() == 40u * 40u * 4u, "icon has size x size RGBA pixels");
    expect(icon[(20 * 40 + 20) * 4 + 3] == 255 && icon[3] == 0, "folder icon is opaque inside and clear in the margin");
    expect(icon[(20 * 40 + 20) * 4 + 1] == 128, "icon pixels carry the requested colour");
    std::filesystem::remove_all(root);
}

void shortcut_text_tests() {
    using stellar::native_shortcut_text;
    expect(native_shortcut_text("Start a new conversation (Ctrl+N)", false) == "Start a new conversation (Ctrl+N)",
           "shortcut text changed outside macOS");
    expect(native_shortcut_text("Start a new conversation (Ctrl+N)", true) == "Start a new conversation (⌘N)",
           "Ctrl did not become Command on macOS");
    expect(native_shortcut_text("Ctrl+Shift+P", true) == "⇧⌘P", "macOS shortcut symbols are not in Apple order");
    expect(native_shortcut_text("Ctrl+Alt+A and Ctrl+Enter", true) == "⌥⌘A and ⌘↩", "several shortcuts in one text");
    expect(native_shortcut_text("Ctrl+,", true) == "⌘,", "punctuation key was lost");
    expect(native_shortcut_text("Add Ctrl, Alt, or Super", true) == "Add Ctrl, Alt, or Super", "prose without a key changed");
}

void tesseract_export_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-tesseract-export-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    const auto file = root / ".stellar" / "tesseract.json";
    stellar::write_file(file, R"({
      "version":"stellar-tesseract/1",
      "variables":{"accent":"#65C18C","ink":"#131714"},
      "children":[
        {"type":"frame","id":"login","name":"login form","width":420,"layout":"vertical","padding":[8,24],"gap":12,"fill":"#FFFFFF","children":[
           {"type":"text","id":"title","content":"Say \"hi\"\n</p>{x}","fontSize":28,"fontWeight":"bold"},
           {"type":"frame","id":"row","width":"fill_container","height":44,"layout":"horizontal","justifyContent":"space_between","children":[
             {"type":"rect","id":"primary","width":"fill_container","height":44,"fill":"$accent","opacity":0.5,"stroke":"$missing","strokeWidth":2}
           ]},
           {"type":"rect","id":"badge","x":10,"y":4,"width":20,"height":20,"fill":"$accent"}
         ]},
        {"type":"frame","id":"free","name":"9 lives","width":200,"height":100,"layout":"none","children":[
           {"type":"rect","id":"dot","x":5,"y":6,"width":10,"height":10}
        ]},
        {"type":"frame","id":"dup","name":"Login form","width":100,"children":[]}
      ]
    })");
    stellar::TesseractDocument canvas;
    canvas.open(file);
    expect(canvas.error().empty(), "export test document did not load");
    {
        // While it is made: a part still to come holds its place, who made a part is kept, and a
        // moment of the making can be shown without writing it.
        stellar::TesseractDocument live;
        live.open(file);
        const auto own = live.text();
        expect(live.preview(R"({"version":"stellar-tesseract/1","children":[{"type":"frame","id":"page","width":400,"layout":"vertical","children":[
            {"type":"frame","id":"hero","name":"Hero","by":"copywriter","width":"fill_container","children":[{"type":"text","id":"t","content":"Hi"}]},
            {"type":"frame","id":"next","name":"Pricing","planned":true}]}]})"), "a moment of the making was not shown");
        const auto* hero = live.find("hero");
        const auto* next = live.find("next");
        expect(hero && hero->by == "copywriter" && !hero->planned, "who made a part was not kept");
        expect(next && next->planned && next->bounds.height == 96.0f && next->bounds.width == 400.0f, "a part still to come does not hold its place");
        expect(!live.preview("{not json") && live.find("next"), "a broken moment replaced the one shown");
        live.load();
        expect(live.text() == own && !live.find("next"), "the file's own document did not come back after a moment was shown");
    }
    {
        // Pictures, gradients and shadows; takes on a frame and keeping one; the workspace's own tokens.
        const auto folder = std::filesystem::temp_directory_path() / ("stellar-art-" + std::to_string(::getpid()));
        std::filesystem::create_directories(folder / ".stellar");
        std::filesystem::create_directories(folder / "src");
        { std::ofstream css(folder / "src" / "globals.css"); css << ":root {\n  --brand: #F06A9B;\n  --ink:#131714;\n  --space: 8px;\n  --font-display: 'Space Grotesk', sans-serif;\n}\n"; }
        { std::ofstream config(folder / "tailwind.config.js"); config << "module.exports = { theme: { colors: { sand: '#FDF6F1', \"night\": \"#1C1326\" } } }\n"; }
        const auto art = folder / ".stellar" / "tesseract.json";
        { std::ofstream out(art); out << R"JSON({"version":"stellar-tesseract/1","variables":{"pink":"#FF0000"},"children":[
            {"type":"frame","id":"hero","name":"Hero","x":40,"y":60,"width":300,"fill":"linear-gradient(90deg, $pink, #0000FF)","shadow":{"y":12,"blur":24,"color":"#00000033"},"children":[
               {"type":"image","id":"art","name":"Art","src":".stellar/art/hero.svg","fit":"contain","width":200,"height":150}]},
            {"type":"frame","id":"a","name":"Hero · bold","variantOf":"hero","width":300,"children":[]},
            {"type":"frame","id":"b","name":"Hero · quiet","variantOf":"hero","width":300,"children":[]}]})JSON"; }
        stellar::TesseractDocument made;
        made.open(art);
        expect(made.error().empty(), ("a document with a picture, a gradient and a shadow did not load: " + made.error()).c_str());
        const auto* picture = made.find("art");
        expect(picture && picture->kind == stellar::TesseractNodeKind::Image && picture->src == ".stellar/art/hero.svg" && picture->fit == "contain" &&
               picture->bounds.width == 200.0f && picture->bounds.height == 150.0f, "an image node was not read");
        const auto* hero = made.find("hero");
        expect(hero && hero->shadow_blur == 24.0f && hero->shadow_y == 12.0f, "a shadow was not read");
        const auto blend = stellar::tesseract_gradient(hero->fill, made.variables());
        expect(blend.stops.size() == 2 && blend.angle == 90.0f && blend.stops[0].r == 1.0f && blend.stops[1].b == 1.0f, "a gradient was not read");
        expect(stellar::tesseract_gradient("#FF0000", made.variables()).stops.empty(), "a plain colour was read as a gradient");
        expect(made.variants_of("hero").size() == 2, "the takes on a frame were not found");
        std::vector<const stellar::TesseractNode*> all;
        for (const auto& node : made.roots()) all.push_back(&node);
        const auto react = stellar::tesseract_to_react(all, made.variables()).code;
        expect(react.find("bg-[linear-gradient(90deg,#FF0000,#0000FF)]") != std::string::npos && react.find("<img className=") != std::string::npos &&
               react.find("object-contain") != std::string::npos && react.find("shadow-[0px_12px_24px_#00000033]") != std::string::npos,
               "the export leaves out the picture, the gradient or the shadow");
        expect(made.keep_variant("a"), "a take was not kept");
        expect(made.roots().size() == 1 && made.find("a") && made.find("a")->variant_of.empty() && made.find("a")->x == 40.0f && !made.find("hero") && !made.find("b"),
               "keeping a take did not leave it alone where the frame stood");
        expect(made.undo() && made.roots().size() == 3, "keeping a take cannot be undone");
        const auto tokens = stellar::tesseract_project_tokens(folder);
        expect(tokens.find("brand #F06A9B") != std::string::npos && tokens.find("ink #131714") != std::string::npos && tokens.find("sand #FDF6F1") != std::string::npos &&
               tokens.find("night #1C1326") != std::string::npos && tokens.find("8px") == std::string::npos && tokens.find("Space Grotesk") != std::string::npos,
               ("the workspace's tokens were not found: " + tokens).c_str());
        expect(stellar::tesseract_project_tokens(folder / "src" / "none").empty(), "tokens were found where there is no workspace");
        std::filesystem::remove_all(folder);
    }
    std::vector<const stellar::TesseractNode*> roots;
    for (const auto& node : canvas.roots()) roots.push_back(&node);
    const auto exported = stellar::tesseract_to_react(roots, canvas.variables());
    const auto& code = exported.code;
    const auto has = [&](const char* text) { return code.find(text) != std::string::npos; };
    expect(exported.components == std::vector<std::string>{"LoginForm", "Frame9Lives", "LoginForm2"},
           "export component names are not unique PascalCase identifiers");
    expect(has("export function LoginForm() {") && has("export function LoginForm2() {"), "export does not declare each component");
    expect(has("relative flex flex-col items-start gap-[12px] w-[420px] py-[8px] px-[24px] bg-[#FFFFFF]"),
           "vertical root frame classes are wrong");
    expect(has("{\"Say \\\"hi\\\"\\n</p>{x}\"}"), "text content is not escaped as a JavaScript string");
    expect(has("text-[28px]") && has("font-bold") && has("text-[#131714]") && has("whitespace-pre\""),
           "text style classes are wrong");
    expect(has("flex flex-row justify-between items-start self-stretch h-[44px]"), "fill_container across a column did not stretch");
    expect(has("flex-1 min-w-0 h-[44px] bg-[#65C18C]/[0.5] ring-inset ring-[2px] ring-[#1F2421]/[0.5]"),
           "fill along a row, opacity, or the stroke fallback colour is wrong");
    expect(has("absolute left-[34px] top-[12px] w-[20px] h-[20px]"), "positioned child is not offset by the parent padding");
    expect(has("relative w-[200px] h-[100px]") && has("absolute left-[5px] top-[6px]"), "free layout frame is wrong");
    std::filesystem::remove_all(root);
}

void run_digest_tests() {
    using stellar::EventKind;
    const auto event = [](EventKind kind, const std::string& text, const std::string& parent = {}) {
        stellar::ClaudeEvent item;
        item.kind = kind;
        item.text = text;
        item.parent_tool_id = parent;
        return item;
    };
    std::vector<stellar::ClaudeEvent> events;
    expect(!stellar::digest_run(events).finished && stellar::digest_run(events).messages.empty(), "empty run was not empty");
    auto started = event(EventKind::SessionStarted, "");
    started.session_id = "session-1";
    events = {started, event(EventKind::AssistantDelta, "Look"), event(EventKind::AssistantDelta, "ing"),
              event(EventKind::AssistantDelta, "subagent text", "tool-1"), event(EventKind::AssistantMessage, "subagent answer", "tool-1"),
              event(EventKind::AssistantMessage, "Looking at the code."), event(EventKind::AssistantDelta, "Done")};
    auto digest = stellar::digest_run(events);
    expect(digest.session_id == "session-1" && !digest.finished, "running digest lost the session or finished early");
    expect(digest.messages.size() == 2 && digest.messages[0].text == "Looking at the code." && digest.messages[1].text == "Done",
           "streamed and complete answers were not folded");
    expect(digest.transcript == "\n\nASSISTANT:\nLooking at the code.\n\nASSISTANT:\nDone", "digest transcript is wrong");
    events.push_back(event(EventKind::RunFinished, ""));
    digest = stellar::digest_run(events);
    expect(digest.finished && !digest.failed && digest.messages.size() == 2, "finished run duplicated or lost its last answer");
    auto failure = event(EventKind::RunFinished, "rate limited");
    failure.is_error = true;
    digest = stellar::digest_run({failure});
    expect(digest.finished && digest.failed && digest.error == "rate limited" && digest.messages.empty(), "failed run was not reported");
    // A message the person sent while the run worked stays in the conversation, where they said it.
    auto steered = event(EventKind::Steered, "use the other file");
    steered.detail = "1700000000";
    digest = stellar::digest_run({event(EventKind::AssistantDelta, "Reading"), steered, event(EventKind::AssistantMessage, "Switched."), event(EventKind::RunFinished, "")});
    expect(digest.messages.size() == 3 && digest.messages[0].text == "Reading" && digest.messages[1].user && digest.messages[1].role == "YOU" &&
           digest.messages[1].text == "use the other file" && digest.messages[1].at == 1700000000 && digest.messages[2].text == "Switched.",
           "a steering message was lost from the digest of its run");
    expect(digest.transcript == "\n\nASSISTANT:\nReading\n\nUSER:\nuse the other file\n\nASSISTANT:\nSwitched.", "a steering message was lost from the digest's transcript");
}

void catalog_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-catalog-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    const auto shipped = std::filesystem::path(STELLAR_IDE_UI_DIR) / "catalog";
    stellar::Catalog catalog(shipped);
    expect(catalog.agents().size() >= 10, "the shipped catalog has too few agent templates");
    expect(catalog.skills().size() >= 20, "the shipped catalog has fewer than twenty skills");
    for (const auto& agent : catalog.agents()) {
        expect(!agent.description.empty() && !agent.category.empty(), "a catalog agent lacks a description or category");
        expect(agent.content.find("\nskills:") == std::string::npos, "the catalog's skills key leaked into an agent's Markdown");
        expect(agent.content.find("\ncategory: " + agent.category + "\n") != std::string::npos,
               "an agent added from the catalog loses its category, and with it its sign");
        for (const auto& name : agent.skills) expect(catalog.skill(name) != nullptr, "a catalog agent names a skill that is not shipped");
    }
    {
        const auto folded = std::filesystem::temp_directory_path() / ("stellar-folded-skill-" + std::to_string(::getpid()));
        std::filesystem::create_directories(folded / ".agents" / "skills" / "folded");
        std::ofstream(folded / ".agents" / "skills" / "folded" / "SKILL.md") << "---\nname: folded\ndescription: >-\n  Builds things\n  in two lines\nmetadata:\n  description: not this\n---\nBody\n";
        const auto found = stellar::workspace_skills(folded);
        expect(found.size() == 1 && found[0].description == "Builds things in two lines", "a folded YAML description was not read as text");
        stellar::ComposerIndex index;
        index.set_workspace(folded);
        index.refresh();
        const auto offered = index.skills("folded", true);
        expect(!offered.empty() && offered[0].detail == "Builds things in two lines", "the skill list shows a folded description as a marker");
        std::filesystem::remove_all(folded);
    }
    expect(catalog.skill("terse-replies") && catalog.skill("terse-replies")->category == "Token economy", "the token economy skills are missing");
    expect(stellar::Catalog(root / "missing").agents().empty(), "a missing catalog was not empty");

    const auto workspace = root / "workspace";
    std::filesystem::create_directories(workspace);
    const auto* tdd = catalog.skill("test-driven-development");
    expect(tdd && stellar::install_skill(workspace, *tdd), "a catalog skill was not installed");
    expect(!stellar::install_skill(workspace, *tdd), "an installed skill was overwritten");
    auto installed = stellar::workspace_skills(workspace);
    expect(installed.size() == 1 && installed[0].name == "test-driven-development" && !installed[0].description.empty(),
           "the installed skill was not listed");

    const std::string agent = "---\nname: a\ndescription: d\n---\nDo the work.\n";
    const auto attached = stellar::with_attached_skills(agent, installed);
    expect(stellar::attached_skills(attached) == std::vector<std::string>{"test-driven-development"}, "the attached skill was not read back");
    expect(attached.rfind(agent, 0) == 0, "attaching a skill changed the agent's own text");
    expect(stellar::with_attached_skills(attached, installed) == attached, "attaching twice changed the Markdown");
    expect(stellar::with_attached_skills(attached, {}) == agent, "detaching did not restore the agent");
    expect(stellar::attached_skills(agent).empty(), "an agent without a block reported skills");
    expect(stellar::renamed_agent(agent, "b") == "---\nname: b\ndescription: d\n---\nDo the work.\n", "an agent was not renamed");

    stellar::remove_skill(workspace, "test-driven-development");
    expect(stellar::workspace_skills(workspace).empty(), "a removed skill is still listed");
    bool refused = false;
    try { stellar::remove_skill(workspace, "../workspace"); } catch (const std::exception&) { refused = true; }
    expect(refused, "a path outside the skills folder was accepted for removal");
    std::filesystem::remove_all(root);
}

void session_zoom_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-session-zoom-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "a");
    stellar::SessionStore store(root / "session.json");
    store.load();
    expect(!store.interface_zoom && !store.editor_zoom, "a new session invented a zoom");
    store.open(root / "a");
    store.interface_zoom = 1.3f;
    store.editor_zoom = 9.0f;
    store.save();
    stellar::SessionStore loaded(root / "session.json");
    loaded.load();
    expect(loaded.interface_zoom && *loaded.interface_zoom == 1.3f, "interface zoom did not survive a save");
    expect(loaded.editor_zoom && *loaded.editor_zoom == 2.5f, "editor zoom was not clamped on load");
    std::filesystem::remove_all(root);
}

void image_token_tests() {
    expect(stellar::image_token(3) == "[Image #3]", "image token text is wrong");
    const auto numbers = stellar::image_tokens("fix [Image #2] like [Image #1], not [Image #2] or [Image #x] [Image #] [Image #0] [Image #7");
    expect(numbers.size() == 2 && numbers[0] == 2 && numbers[1] == 1, "image tokens were not read in order, once each");
    expect(stellar::image_tokens("no images [here]").empty(), "plain brackets were read as an image");
    expect(stellar::strip_image_token("fix [Image #1] and [Image #12] now [Image #1]", 1) == "fix and [Image #12] now ", "image token was not stripped");

    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-image-thread-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    stellar::ThreadStore store(root);
    stellar::ConversationThread thread;
    thread.id = "t1";
    thread.title = "Images";
    stellar::ThreadMessage message{"YOU", "fix [Image #2]", true, {"/tmp/a.png"}, {2}};
    thread.messages = {message, {"ORCHESTRATOR", "done", false, {}, {}}};
    store.upsert(thread);
    store.save();
    stellar::ThreadStore loaded(root);
    loaded.load();
    const auto* saved = loaded.find("t1");
    expect(saved && saved->messages.size() == 2 && saved->messages[0].images.size() == 1 && saved->messages[0].images[0] == "/tmp/a.png" &&
           saved->messages[0].image_numbers[0] == 2 && saved->messages[1].images.empty(), "message images did not survive a save");
    std::filesystem::remove_all(root);
}

void session_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-session-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    const auto a = root / "a", b = root / "b", c = root / "c";
    for (const auto& folder : {a, b, c}) std::filesystem::create_directories(folder);
    const auto file = root / "config" / "session.json";

    stellar::SessionStore session(file);
    session.load();
    expect(session.tabs().empty() && session.active() == -1, "missing session file was not empty");
    expect(session.open(a) == 0 && session.open(b) == 1, "workspaces did not open as tabs");
    expect(session.open(a / "") == 0 && session.tabs().size() == 2, "reopening a workspace created a second tab");
    expect(session.open(c) == 1 && session.tabs()[1] == c && session.tabs()[2] == b, "new tab did not open beside the active one");
    // Now a, c (active), b: moving tabs keeps the active workspace active.
    session.move(1, 2);
    expect(session.tabs()[2] == c && session.active() == 2, "moving the active tab lost the selection");
    session.move(0, 2);
    expect(session.tabs()[2] == a && session.tabs()[static_cast<size_t>(session.active())] == c, "moving a tab past the active one lost the selection");
    session.move(2, 0);
    session.move(2, 1);
    session.move(0, 3);
    expect(session.tabs()[0] == a && session.tabs()[1] == c && session.tabs()[2] == b && session.active() == 1, "tabs did not move back");
    expect(session.close(1) == 0 && session.tabs().size() == 2, "closing the active tab did not select its left neighbour");
    expect(session.recent().size() == 1 && session.recent()[0] == c, "closed workspace was not listed as recent");
    session.activate(1);
    expect(session.close(0) == 0 && session.tabs()[0] == b, "closing a tab before the active one lost the selection");
    expect(session.recent().size() == 2 && session.recent()[0] == a, "last closed workspace was not first in the recent list");
    expect(session.close(0) == -1 && session.tabs().size() == 1, "last tab was closed");
    session.open(a);
    session.save();

    std::filesystem::remove_all(c);
    stellar::SessionStore restored(file);
    restored.load();
    expect(restored.tabs().size() == 2 && restored.tabs()[restored.active()] == a, "tabs or active tab were not restored");
    expect(restored.recent().empty(), "deleted workspace was offered as recent");
    std::filesystem::remove_all(a);
    restored.load();
    expect(restored.tabs().size() == 1 && restored.active() == 0, "deleted workspace kept its tab");

    stellar::write_file(file, "{ not json");
    restored.load();
    expect(restored.tabs().empty() && restored.active() == -1, "damaged session file was not ignored");
    for (int i = 0; i < 20; ++i) {
        std::filesystem::create_directories(root / ("w" + std::to_string(i)));
        restored.open(root / ("w" + std::to_string(i)));
    }
    expect(restored.tabs().size() == stellar::SessionStore::max_tabs, "tab limit was not enforced");
    std::filesystem::remove_all(root);
}

void compare_presentation_tests() {
    stellar::CompareRun run;
    run.status = "ready";
    run.sides[0].status = "completed";
    run.sides[0].started_at = 100;
    run.sides[0].finished_at = 130;
    run.sides[0].cost_usd = 0.02;
    run.sides[0].files = 1;
    run.sides[0].additions = 1;
    run.sides[1].status = "failed";
    run.sides[1].error = "Kimi Code was not found: executable `kimi` not in PATH";
    run.sides[1].started_at = 100;
    run.sides[1].finished_at = 101;

    const auto footer = stellar::compare_footer_message(&run, false);
    expect(footer.find("faster") == std::string::npos, "footer claimed a faster side when one failed");
    expect(footer.find("cheaper") == std::string::npos, "footer claimed a cheaper side when one failed");
    expect(footer.find("Keep A") != std::string::npos && footer.find("could not start") != std::string::npos,
           "footer did not explain the failed side");

    expect(stellar::compare_side_view(run, 0, 0).heading == "Finished", "side A heading was wrong");
    expect(stellar::compare_side_view(run, 1, 0).heading == "Failed" && stellar::compare_side_view(run, 1, 0).heading_danger,
           "side B heading was wrong");
    expect(stellar::compare_side_view(run, 1, 0).stats.empty(), "failed side showed zeroed stats");
    expect(!stellar::compare_side_view(run, 1, 0).error.empty(), "failed side error was hidden");

    run.sides[1] = run.sides[0];
    run.sides[0].status = "completed";
    run.sides[0].files = 0;
    run.sides[0].additions = 0;
    run.sides[0].deletions = 0;
    run.sides[1].finished_at = 150;
    const auto no_changes = stellar::compare_footer_message(&run, false);
    expect(no_changes.find("Both finished") != std::string::npos && no_changes.find("keep one") != std::string::npos,
           "both completed runs lost the decision line");
    expect(no_changes.find("faster") != std::string::npos, "both completed runs lost the timing line");
    expect(no_changes.find("cheaper") == std::string::npos, "equal costs named a cheaper side");
    run.sides[1].cost_usd = 0.05;
    expect(stellar::compare_footer_message(&run, false).find("A was cheaper") != std::string::npos,
           "the cheaper side was not named");

    run.sides[0].status = "failed";
    run.sides[0].error = "simulated";
    run.sides[1].status = "failed";
    run.sides[1].error = "also failed";
    const auto both_failed = stellar::compare_footer_message(&run, false);
    expect(both_failed.find("Discard both") != std::string::npos && both_failed.find("faster") == std::string::npos,
           "both failed footer was wrong");

    run.status = "ready";
    run.sides[0].status = "completed";
    run.sides[1].status = "completed";
    expect(stellar::compare_history_state(run) == "ready", "history label for a ready run was wrong");
    run.sides[1].status = "failed";
    expect(stellar::compare_history_state(run) == "one side failed", "history label for one failure was wrong");
    run.sides[0].status = "failed";
    expect(stellar::compare_history_state(run) == "failed", "history label for two failures was wrong");
    run.status = "decided";
    run.winner = 0;
    expect(stellar::compare_history_state(run) == "kept A", "history label for a kept side was wrong");

    run.status = "ready";
    run.sides[0].status = "completed";
    run.sides[1].status = "failed";
    expect(stellar::compare_side_can_review(run, 0), "completed side could not be reviewed");
    expect(!stellar::compare_side_can_review(run, 1), "failed side could be reviewed");

    run.sides[1].status = "failed";
    run.sides[1].output.clear();
    run.sides[1].error = "missing binary";
    expect(stellar::compare_side_output_text(run.sides[1]).find("missing binary") != std::string::npos,
           "failed side kept the answer placeholder");
}

void chatter_tests() {
    using stellar::Chatter;
    using stellar::ChatterKind;
    expect(stellar::chatter_kind("read") == ChatterKind::Read && stellar::chatter_kind("command") == ChatterKind::Run &&
           stellar::chatter_kind("delegation") == ChatterKind::Delegate && stellar::chatter_kind("plan update") == ChatterKind::Think,
           "activity nouns map to the wrong kind of chatter");
    expect(stellar::chatter_world(14) == "earth" && stellar::chatter_world(16) == "mann" && stellar::chatter_world(99).empty(),
           "theme indexes map to the wrong world");
    expect(stellar::chatter_clock(22) == "T+00:22" && stellar::chatter_clock(3729) == "T+1:02:09", "the mission clock is misformatted");
    expect(stellar::chatter_detail(22, 1100, "Read · notes.txt") == "T+00:22 · ↓ ≈1.1k tokens · Read · notes.txt" &&
           stellar::chatter_detail(5, 0, "") == "T+00:05", "the chatter figures are misformatted");

    // A new kind of work shows a word of its own kind at once, even inside the 8-second hold.
    const std::vector<std::string> read = {"Surveying the terrain", "Reading the star charts", "Combing the archives", "Studying the landing site"};
    Chatter chatter;
    chatter.start(7);
    chatter.advance(0.0, "miller");
    chatter.set_kind(ChatterKind::Read);
    expect(chatter.advance(1.0, "miller"), "a new kind of work did not change the verb");
    expect(std::find(read.begin(), read.end(), chatter.verb()) != read.end(), "reading did not use a reading verb");
    // The same work keeps its word for 8 seconds, then changes it, never to the same word.
    const auto held = chatter.verb();
    expect(!chatter.advance(5.0, "miller") && chatter.verb() == held, "the verb changed before 8 seconds of the same work");
    for (double t = 10.0; t < 100.0; t += 9.0) {
        const auto before = chatter.verb();
        chatter.advance(t, "miller");
        expect(chatter.verb() != before, "the same verb was picked twice in a row");
        expect(std::find(read.begin(), read.end(), chatter.verb()) != read.end(), "a short reading stretch strayed from reading verbs");
    }
}

void folder_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-folders-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    const std::string mission = "version: 1\nname: Old\nsteps:\n  - id: a\n    agent: orchestrator\n    prompt: Look\n";
    const auto old_project = [&](const std::string& name) {
        const auto place = root / name;
        stellar::write_file(place / "wiki" / "Home.md", "# Workspace knowledge\n");
        stellar::write_file(place / "wiki" / "graph.jsonl", "{\"op\":\"upsert_entity\",\"id\":\"fact:a\",\"type\":\"fact\",\"name\":\"A\",\"source\":\"t\",\"confidence\":1.0}\n");
        stellar::write_file(place / "endurance" / "old.yaml", mission);
        stellar::write_file(place / "endurance" / "results.csv", "theirs\n");
        return place;
    };
    // Not in git: it moves by itself, whole, and what is the project's own stays.
    const auto plain = old_project("plain");
    stellar::Workspace first(plain);
    expect(first.knowledge().entities().size() == 1, "an old wiki is not read before it moves");
    first.initialize();
    expect(first.wiki_root() == plain / ".stellar" / "wiki" && !std::filesystem::exists(plain / "wiki") && first.knowledge().entities().size() == 1, "the wiki did not move into .stellar");
    expect(stellar::EnduranceStore(plain).load_workflows().size() == 1 && !std::filesystem::exists(plain / "endurance" / "old.yaml") && std::filesystem::exists(plain / "endurance" / "results.csv"), "the missions did not move, or took a file that is not theirs");
    expect(first.moved_folders().size() == 2 && std::filesystem::exists(plain / ".stellar" / ".gitignore"), "the move was not told");
    first.initialize();
    expect(first.knowledge().entities().size() == 1, "preparing a workspace twice lost something");
    // Moved by someone else while a window was open: the window follows it.
    const auto race = old_project("race");
    stellar::Workspace window(race), other(race);
    other.initialize();
    window.initialize();
    auto changed = window.knowledge().entities().front();
    changed.name = "Changed";
    window.knowledge().apply({changed}, window.knowledge().revision());
    expect(!std::filesystem::exists(race / "wiki") && stellar::KnowledgeGraph(race / ".stellar" / "wiki").entities().front().name == "Changed", "a window went on writing where the wiki was");
    // In git: it stays, and is still used, until the person says so.
    const auto shared = old_project("shared");
    const auto git = [&](const std::string& what) { return std::system(("git -C '" + shared.string() + "' " + what + " >/dev/null 2>&1").c_str()); };
    git("init -q"); git("add -A");
    stellar::Workspace second(shared);
    second.initialize();
    expect(second.wiki_root() == shared / "wiki" && stellar::EnduranceStore(shared).load_workflows().size() == 1 && stellar::tracked_stellar_folders(shared).size() == 2, "a folder git tracks was moved without asking");
    expect(second.gather_folders() && second.wiki_root() == shared / ".stellar" / "wiki" && second.knowledge().entities().size() == 1 && stellar::tracked_stellar_folders(shared).empty(), "it did not move when asked");
    // Private files are ignored, the knowledge is not.
    stellar::write_file(shared / ".stellar" / "threads.json", "{}");
    stellar::write_file(shared / ".stellar" / "wiki" / "graph-proposals.jsonl", "");
    expect(git("check-ignore -q .stellar/threads.json") == 0 && git("check-ignore -q .stellar/wiki/graph-proposals.jsonl") == 0 && git("check-ignore -q .stellar/wiki/graph.jsonl") != 0 && git("check-ignore -q .stellar/endurance/missions/old.yaml") != 0, "git would share the wrong files");
    // Agents and the skills Stellar gave them move too; a skill of another tool does not.
    const auto crew = root / "crew";
    const std::string block = "---\nname: orchestrator\n---\nLead.\n";
    const auto skill = [&](const std::string& name) { stellar::write_file(crew / ".agents" / "skills" / name / "SKILL.md", "---\nname: " + name + "\ndescription: d\n---\nDo\n"); };
    for (const char* name : {"ours", "theirs", "loose"}) skill(name);
    stellar::write_file(crew / ".agents" / ".skill-lock.json", "{\"skills\":{\"theirs\":{}}}");
    auto installed = stellar::workspace_skills(crew);
    std::erase_if(installed, [](const auto& one) { return one.name == "loose"; });
    stellar::write_file(crew / ".agents" / "agents" / "orchestrator.md", stellar::with_attached_skills(block, installed));
    stellar::write_file(crew / ".agents" / "agents" / "mine.md", "---\nname: mine\n---\nMine\n");
    stellar::Workspace fourth(crew);
    expect(fourth.agents().size() == 2, "old agents are not read before they move");
    fourth.initialize();
    const auto lead = stellar::read_file(crew / ".stellar" / "agents" / "orchestrator.md");
    expect(fourth.agents().size() == 4 && !std::filesystem::exists(crew / ".agents" / "agents") && fourth.moved_folders() == std::vector<std::string>{".agents"}, "the agents did not move into .stellar");
    expect(std::filesystem::exists(crew / ".stellar" / "skills" / "ours" / "SKILL.md") && !std::filesystem::exists(crew / ".agents" / "skills" / "ours") && lead.find("`.stellar/skills/ours/SKILL.md`") != std::string::npos, "a skill of ours did not move with its agent");
    expect(std::filesystem::exists(crew / ".agents" / "skills" / "theirs" / "SKILL.md") && std::filesystem::exists(crew / ".agents" / "skills" / "loose" / "SKILL.md") && lead.find("`.agents/skills/theirs/SKILL.md`") != std::string::npos, "a skill of another tool was moved");
    expect(stellar::workspace_skills(crew).size() == 3 && stellar::attached_skills(lead).size() == 2, "skills were lost in the move");
    // Tracked by git: in use where they are until asked; then shared from .stellar.
    const auto team = root / "team";
    stellar::write_file(team / ".agents" / "agents" / "orchestrator.md", block);
    stellar::write_file(team / ".stellar" / ".gitignore", "# mine\n*\n");
    std::system(("git -C '" + team.string() + "' init -q && git -C '" + team.string() + "' add -A").c_str());
    stellar::Workspace fifth(team);
    fifth.initialize();
    expect(fifth.agents_root() == team / ".agents" / "agents" && stellar::tracked_stellar_folders(team) == std::vector<std::string>{".agents"}, "agents git tracks were moved without asking");
    expect(fifth.gather_folders() && fifth.agents_root() == team / ".stellar" / "agents" && !std::filesystem::exists(team / ".agents") && fifth.agents().size() == 3, "tracked agents did not move when asked");
    expect(stellar::read_file(team / ".stellar" / ".gitignore") == "# mine\n*\n", "a .gitignore the person wrote was changed");
    expect(git("check-ignore -q .stellar/agents/orchestrator.md") != 0, "git would not share the agents");
    // A new project gets nothing but hidden folders, and a wiki/ of its own is not ours.
    const auto fresh = root / "fresh";
    stellar::write_file(fresh / "wiki" / "Guide.md", "# Our guide\n");
    stellar::write_file(fresh / "endurance" / "race.yaml", "runners: 12\n");
    stellar::Workspace third(fresh);
    third.initialize();
    expect(third.wiki_root() == fresh / ".stellar" / "wiki" && std::filesystem::exists(fresh / "wiki" / "Guide.md") && std::filesystem::exists(fresh / "endurance" / "race.yaml") && !std::filesystem::exists(fresh / "wiki" / "Home.md"), "a project's own folders were taken");
    expect(stellar::EnduranceStore(fresh).create_workflow("claude").name == "Ship with confidence" && std::filesystem::exists(fresh / ".stellar" / "endurance" / "missions" / "mission-1.yaml"), "a new mission is not in .stellar");
    std::filesystem::remove_all(root);
}

void place_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-place-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / ".stellar");
    expect(!stellar::load_place(root), "A workspace never left had a place");
    stellar::WorkspacePlace place;
    place.center = 1; place.review = 1; place.thread = "t1"; place.thread_offset = 240.5f; place.file = "docs/gu\"ide.md"; place.preview = true; place.page_offset = 512.0f;
    place.line = 12; place.column = 3; place.top_line = 8; place.folders = {"docs", "src/ui"}; place.checkpoint = "c9"; place.review_file = "src/a.cpp"; place.review_change = 2; place.review_part = 1;
    stellar::save_place(root, place);
    expect(stellar::load_place(root) == place, "A place did not come back as it was left");
    std::ofstream(root / ".stellar" / "place.json") << "{ half";
    expect(!stellar::load_place(root), "A broken place was taken for a good one");
    std::filesystem::remove_all(root);
}

void review_tests() {
    using Kind = stellar::CheckpointChangeKind;
    // a build proves nothing of a log or a README; of one line of code it does
    expect(!stellar::review_needs_proof({{"Log/log.md", Kind::Modified}, {"docs/shot.png", Kind::Added}, {"run.log", Kind::Added}}), "documents alone need no build or test");
    expect(stellar::review_needs_proof({{"Log/log.md", Kind::Modified}, {"src/main.c", Kind::Modified}}), "code beside a document needs proof");
    expect(!stellar::path_needs_proof("hathaway-noa-official.png") && stellar::path_needs_proof("src/main.c"), "a picture alone was taken for code to build");
    expect(stellar::path_is_picture("docs/Shot.PNG") && !stellar::path_is_picture("notes.md") && !stellar::path_is_picture("icon.svg"), "a picture was not told from a file with lines to review");
    expect(stellar::review_needs_proof({{"src/old.c", Kind::Deleted}}), "deleted code needs proof");
    expect(!stellar::review_needs_proof({{"notes/old.md", Kind::Deleted}}), "a deleted note needs none");
    const auto order = stellar::review_order({{"assets/icon.svg", Kind::Deleted}, {"config.yaml", Kind::Added}, {"docs/guide.md", Kind::Modified}, {"CMakeLists.txt", Kind::Modified},
        {"src/session.cpp", Kind::Modified}, {"src/retry.cpp", Kind::Added}, {"tests/app_test.cpp", Kind::Modified}, {"web/view.spec.ts", Kind::Added}});
    std::string names;
    for (const auto& change : order) names += change.path + " ";
    expect(names == "src/retry.cpp src/session.cpp tests/app_test.cpp web/view.spec.ts CMakeLists.txt config.yaml docs/guide.md assets/icon.svg ", (std::string("The files of a task are not in the order they are read: ") + names).c_str());

    const std::string answer = "I changed how it waits.\n\n- **`src/retry.cpp`**: doubles the wait after each failure, up to a minute.\n- [session.cpp](src/session.cpp) — closes on a timeout. It was never closed before.\n"
        "- my_app.cpp is untouched\n\nThe test in `app_test.cpp` covers both ends. Run it with ctest.\n```\nguide.md in a block of code here\n```\n- docs/other.md\n";
    expect(stellar::review_reason(answer, "src/retry.cpp") == "doubles the wait after each failure, up to a minute.", (std::string("The reason for a file kept its name or its marks: ") + stellar::review_reason(answer, "src/retry.cpp")).c_str());
    expect(stellar::review_reason(answer, "src/session.cpp") == "closes on a timeout.", (std::string("The reason for a linked file is wrong: ") + stellar::review_reason(answer, "src/session.cpp")).c_str());
    expect(stellar::review_reason(answer, "tests/app_test.cpp") == "The test in app_test.cpp covers both ends.", (std::string("The sentence that names a file was not found: ") + stellar::review_reason(answer, "tests/app_test.cpp")).c_str());
    for (const char* silent : {"app.cpp", "guide.md", "docs/other.md"}) expect(stellar::review_reason(answer, silent).empty(), (std::string("A reason was made up for ") + silent).c_str());

    // A commit of some files takes nothing else, from a folder inside the repository too.
    const auto top = std::filesystem::temp_directory_path() / ("stellar-review-" + std::to_string(getpid()));
    std::filesystem::remove_all(top);
    const auto root = top / "app";
    std::filesystem::create_directories(root);
    const auto write = [&](const char* name, const char* text) { std::ofstream(root / name) << text; };
    const auto git = [&](const std::string& what) { return std::system(("git -C '" + top.string() + "' " + what + " >/dev/null 2>&1").c_str()) == 0; };
    write("a.txt", "a\n"); write("gone.txt", "x\n"); write("other.txt", "o\n");
    expect(stellar::uncommitted(root, {"a.txt"}).empty(), "A folder without Git had something to commit");
    expect(git("init -q") && git("config user.email t@example.com") && git("config user.name Test") && git("config commit.gpgsign false") && git("add -A") && git("commit -qm first"), "The test repository was not made");
    expect(stellar::uncommitted(root, {"a.txt", "gone.txt"}).empty(), "Files already committed were offered again");
    write("a.txt", "b\n"); write("new file's.txt", "n\n"); write("other.txt", "p\n");
    std::filesystem::remove(root / "gone.txt");
    expect(git("add app/other.txt"), "The other file was not staged");
    const auto waiting = stellar::uncommitted(root, {"a.txt", "gone.txt", "new file's.txt", "same.txt"});
    expect(waiting.size() == 3, "The files waiting for a commit are not the three that changed");
    expect(!stellar::commit_paths(root, waiting, "It's done").empty() && stellar::uncommitted(root, waiting).empty(), "The files were not committed");
    expect(!git("diff --cached --quiet") && git("diff --quiet"), "What was staged of another file did not stay staged");
    std::filesystem::remove_all(top);
}

void code_outline_tests() {
    const auto methods = [](const std::vector<std::string>& lines) { return stellar::method_lines(lines); };
    using Lines = std::vector<int>;
    expect(methods({"namespace a {", "class B {", "    int size() const {", "        for (int i = 0; i < 3; ++i) {", "        }", "    }", "};",
        "void B::run(const std::string& name,", "            int times) {", "    each([&] {", "    });", "}", "int main()", "{", "}"}) == Lines{2, 8, 13}, "C++ methods were not found, or a loop was taken for one");
    expect(methods({"class A:", "    def one(self):", "        pass", "    async def two(self):", "        pass", "if x:", "    y()"}) == Lines{1, 3}, "Python methods were not found");
    expect(methods({"export function a(b) {", "}", "const c = async (d) => {", "}", "  render() {", "  }", "items.forEach((x) => {", "});", "const o = make({", "});", "if (a) {", "}"}) == Lines{0, 2, 4}, "JavaScript methods were not found");
    expect(methods({"func (s *Server) Run(ctx context.Context) error {", "}", "pub fn read(path: &str) -> Vec<u8> {", "}", "impl Foo {", "}", "@media (min-width: 3px) {", "}", ".a:not(.b) {", "}", "// void old() {"}) == Lines{0, 2}, "Go or Rust were missed, or a style sheet was taken for code");
}

void markdown_line_tests() {
    const std::string source = "# Slide 3\n\n**DO:** read [the pairs](docs/pairs-list.md) aloud.\n\n**NEXT:** when you finish.\n\n## Slide 4\n\n"
        "- [ ] click **Loose order**\n- two\n\n```cpp src/a.cpp\nint read = 1;\n```\n\n**NEXT:** when you finish.\n\n> A quote that\n> goes on\n";
    const std::string page = "Slide 3\nDO: read the pairs aloud.\nNEXT: when you finish.\nSlide 4\nclick Loose order\ntwo\nint read = 1;\nNEXT: when you finish.\nA quote that goes on";
    const auto lines = [&](const std::string& words, int which) {
        size_t at = page.find(words);
        while (which-- > 0) at = page.find(words, at + 1);
        return stellar::markdown_source_lines(source, page.substr(0, at), words);
    };
    const auto is = [](const stellar::SourceLines& got, int from, int to) { return got.found && got.from == from && got.to == to; };
    expect(is(lines("NEXT: when you finish.", 0), 4, 4) && is(lines("NEXT: when you finish.", 1), 15, 15), "the wrong one of two equal sentences was found");
    expect(is(lines("read the pairs aloud", 0), 2, 2) && is(lines("read = 1", 0), 12, 12), "words were matched in a link or a fence");
    expect(is(lines("click Loose order\ntwo", 0), 8, 9) && is(lines("that goes on", 0), 17, 18), "a selection over several lines lost some");
    expect(is(lines("oose", 0), 8, 8) && !stellar::markdown_source_lines(source, "", "  ").found, "a piece of a word lost its line");
}

void handoff_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-handoff-" + std::to_string(getpid()));
    std::filesystem::create_directories(root / "a folder");
    const auto socket = root / "s.sock";
    expect(!stellar::hand_off(root, socket) && !stellar::handoff_ready(socket), "a folder was handed to nobody");
    {
        std::atomic<int> arrived{0};
        stellar::HandoffListener window, second;
        expect(window.start([&] { ++arrived; }, socket), "the window does not listen");
        expect(!second.start({}, socket), "a second window took the first one's socket");
        expect(stellar::handoff_ready(socket), "the window is not found");
        expect(stellar::hand_off(root / "a folder", socket) && stellar::hand_off("", socket), "the window did not answer");
        expect(window.take() == std::vector<std::string>({(root / "a folder").string(), ""}) && window.take().empty(), "the folders did not arrive in order, once");
    }
    expect(!std::filesystem::exists(socket), "the socket outlived its window");
    stellar::write_file(socket, "not a socket");
    stellar::HandoffListener window;
    expect(!window.start({}, socket) && std::filesystem::exists(socket), "a file that is not a socket was removed");
    const auto ask = [&](std::vector<std::string> words) { return stellar::shell_request(words, root / "a folder"); };
    const auto here = std::filesystem::canonical(root / "a folder");
    expect(ask({"."})->folder == here && ask({".."})->folder == here.parent_path() && ask({here.string()})->folder == here, "a folder was not understood");
    expect(ask({}) && ask({})->folder.empty() && ask({})->error.empty(), "stellar alone asks for no folder");
    expect(!ask({"missing"})->error.empty() && !ask({"../s.sock"})->error.empty(), "a wrong folder was accepted");
    expect(!ask({"--help"}) && !ask({"serve"}) && !ask({"--prompt", "x"}), "flags belong to stellar-ide");
    expect(ask({"solo"})->solo && ask({"solo"})->folder == here && ask({"solo", ".."})->folder == here.parent_path() && ask({"solo"})->wire() == "solo:" + here.string() &&
           !ask({"."})->solo && ask({"."})->wire() == here && !ask({"solo", "missing"})->error.empty() && !ask({"solo", ".", "x"}), "stellar solo does not ask for a chat in the folder");
    std::filesystem::remove_all(root);
}

// Stellar insignia: switched on for every workspace, off in one, found where the user keeps a copy,
// and named to the agent with their files. (No fetch here: that needs the network.)
void insignia_tests() {
    const auto home = std::filesystem::temp_directory_path() / ("stellar-insignia-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(home);
    const auto keep = [](const char* name) { const char* value = std::getenv(name); return value ? std::string(value) : std::string(); };
    const auto old_home = keep("HOME"), old_config = keep("XDG_CONFIG_HOME"), old_data = keep("XDG_DATA_HOME");
    setenv("HOME", home.c_str(), 1);
    setenv("XDG_CONFIG_HOME", (home / "config").c_str(), 1);
    setenv("XDG_DATA_HOME", (home / "data").c_str(), 1);
    expect(stellar::insignia_catalog().size() == 4 && stellar::find_insignia("pstack") && stellar::find_insignia("pstack")->pack, "the insignia catalogue is not as shipped");
    for (const auto& one : stellar::insignia_catalog()) {
        expect(one.commit.size() == 40 && !one.licence.empty() && !one.repository.empty(), "an insignia is not pinned or has no licence");
        expect(std::filesystem::exists(std::filesystem::path(STELLAR_IDE_UI_DIR) / "icons" / ("insignia-" + one.id + ".png")), "an insignia has no patch");
    }
    const auto workspace = home / "work";
    std::filesystem::create_directories(workspace);
    expect(stellar::insignia_on().empty() && stellar::active_insignia_skills(workspace).empty(), "an insignia is on before it was switched on");
    // The user's own copy of Taste is used; nothing of HyperFrames is on this machine.
    stellar::write_file(home / ".agents" / "skills" / "design-taste-frontend" / "SKILL.md", "---\nname: design-taste-frontend\ndescription: >-\n  Anti-slop\n  frontend\n---\nDo it.\n");
    stellar::set_insignia_on({"taste", "hyperframes", "nonsense"});
    expect(stellar::insignia_on() == std::set<std::string>{"hyperframes", "taste"}, "the insignia switched on were not kept (or an unknown one was)");
    expect(stellar::insignia_source(*stellar::find_insignia("taste")) == "yours" && stellar::insignia_source(*stellar::find_insignia("hyperframes")).empty(), "where an insignia was found is wrong");
    auto active = stellar::active_insignia_skills(workspace);
    expect(active.size() == 1 && active[0].name == "design-taste-frontend" && active[0].description == "Anti-slop frontend" && active[0].entry, "the insignia worn were not found");
    const auto guide = stellar::insignia_guide(active);
    expect(guide.find("design-taste-frontend (Taste)") != std::string::npos && guide.find("SKILL.md") != std::string::npos, "the agent is not told which insignia it may wear");
    // A fetched pack offers its way in, and keeps the rest known.
    stellar::write_file(home / "data" / "stellar" / "insignia" / "pstack" / "poteto-mode" / "SKILL.md", "---\nname: poteto-mode\ndescription: Rigour\n---\n");
    stellar::write_file(home / "data" / "stellar" / "insignia" / "pstack" / "tdd" / "SKILL.md", "---\nname: tdd\ndescription: Tests first\n---\n");
    stellar::set_insignia_on({"taste", "pstack"});
    active = stellar::active_insignia_skills(workspace);
    expect(active.size() == 3 && std::count_if(active.begin(), active.end(), [](const auto& one) { return one.entry; }) == 2, "a pack's way in was not told from its other skills");
    expect(stellar::insignia_guide(active).find("other skills are folders beside it") != std::string::npos, "the agent is not told where a pack's other skills are");
    stellar::set_insignia_off_in(workspace, {"pstack"});
    active = stellar::active_insignia_skills(workspace);
    expect(active.size() == 1 && active[0].insignia == "taste", "an insignia switched off in a workspace was still worn there");
    stellar::ComposerIndex index;
    index.set_workspace(workspace);
    index.set_insignia({{"poteto-mode", "pstack · insignia", home / "x" / "SKILL.md", true}, {"tdd", "pstack · insignia", home / "y" / "SKILL.md", false}});
    index.refresh();
    const auto offered = index.skills("", false, true);
    expect(!offered.empty() && offered[0].text == "poteto-mode" && std::none_of(offered.begin(), offered.end(), [](const auto& one) { return one.text == "tdd"; }), "the insignia do not lead the / menu, or a pack's inner skill is offered");
    const auto asked = index.asked_skills("/tdd then /poteto-mode");
    expect(asked.size() == 2 && index.is_insignia("TDD"), "a message naming an insignia's skill was not understood");
    setenv("HOME", old_home.c_str(), 1);
    if (old_config.empty()) unsetenv("XDG_CONFIG_HOME"); else setenv("XDG_CONFIG_HOME", old_config.c_str(), 1);
    if (old_data.empty()) unsetenv("XDG_DATA_HOME"); else setenv("XDG_DATA_HOME", old_data.c_str(), 1);
    std::filesystem::remove_all(home);
}

// Stellar commands: read from a message, memory written and found, a schedule read from words.
void command_tests() {
    const auto call = stellar::parse_command("  /remember   Secrets live in ~/karlSoul  ");
    expect(call && std::string(call->command->name) == "remember" && call->argument == "Secrets live in ~/karlSoul", "a command and its argument were not read");
    expect(stellar::parse_command("/Review") && stellar::parse_command("/review")->argument.empty(), "a command alone was not read");
    expect(!stellar::parse_command("/impeccable polish") && !stellar::parse_command("please /remember this") && !stellar::parse_command("/rememberx"), "a message that is no command was taken for one");
    const auto record = stellar::remembered_record("Secrets on this PC live in ~/karlSoul (/home/x/karlSoul)", "First part");
    stellar::KnowledgeGraph::validate(record);
    expect(record.id == "fact:secrets-on-this-pc-live-in-karlsoul-home-x-karlsoul" && record.source == "you" && record.properties.at("said_in") == "First part", "a remembered fact is not the record it should be");
    std::vector<stellar::GraphOperation> records{record};
    auto other = stellar::remembered_record("The API runs on port 8000", "");
    records.push_back(other);
    auto found = stellar::records_matching(records, "karlsoul secrets");
    expect(found.size() == 1 && found[0].id == record.id, "a record was not found by its words");
    expect(stellar::records_matching(records, "port").size() == 1 && stellar::records_matching(records, "nothing here").empty(), "records were found that do not hold every word");
    const auto weekdays = stellar::schedule_from_words("every weekday at 9");
    expect(weekdays && stellar::endurance_cron(*weekdays) == "0 9 * * 1-5", "every weekday at 9 was not read");
    const auto evening = stellar::schedule_from_words("mondays and fridays at 6:30pm");
    expect(evening && evening->hour == 18 && evening->minute == 30 && evening->days == std::set<int>{1, 5}, "named days at a time were not read");
    const auto hourly = stellar::schedule_from_words("every hour");
    expect(hourly && hourly->kind == stellar::EnduranceTimes::Kind::Hourly, "every hour was not read");
    const auto rule = stellar::schedule_from_words("*/15 * * * *");
    expect(rule && rule->kind == stellar::EnduranceTimes::Kind::Rule && rule->rule == "*/15 * * * *", "a cron expression was not kept");
    expect(!stellar::schedule_from_words("sometime soon") && !stellar::schedule_from_words("mondays"), "words with no time were taken for a schedule");
}

// Solo: the session folder and its name, a folder per chat, the memory as a list, the Scratch as a shelf.
void live_tests() {
    using namespace stellar;
    // For the ear: the marks go, a link is its words, a path is its file name.
    expect(live_for_ear("## **Done**: see `src/ui/app.cpp` and [the plan](https://example.com/plan).") == "Done: see app.cpp and the plan.", "an answer is cleaned for the ear");
    expect(live_vocabulary({"Stellar", "alpha"}, {"I changed `AccessRule` in src/core/access_rule.cpp, see the README.md and run ```\nnpm test\n``` again. Stellar is fine."}) == "Stellar, alpha, AccessRule, access_rule.cpp, README.md", "the ear's vocabulary is the names given and the names in what was said");
    expect(live_vocabulary({}, {"Nothing special was said here, only plain words. Fine."}).empty(), "plain words are not vocabulary");
    expect(live_vocabulary({}, {"useState and useEffect and useMemo"}, 2) == "useState, useEffect", "the vocabulary keeps to its limit");
    expect(live_for_ear("- 1. First point") == "First point", "the marks that open a line are taken off");
    expect(live_for_ear("---").empty() && live_for_ear("```").empty(), "a line with nothing to say is nothing");
    expect(live_for_ear("Read https://example.com/a/b.html now") == "Read a link now", "an address is not read");
    expect(live_spanish("El perfil de administrador sigue pasando y un caso falla.") && !live_spanish("The admin profile still passes and one case fails."), "Spanish is told from English");

    // Sentences come out as the text completes them, and never sooner.
    LiveCutter cutter;
    expect(cutter.feed("I added six te").empty(), "half a sentence waits");
    auto said = cutter.feed("sts. The admin profile still pas");
    expect(said.size() == 1 && said[0] == "I added six tests.", "a sentence is spoken as soon as it is whole");
    said = cutter.feed("ses, e.g. for 2.5 users.\n\n```ts\nconst a = 1. \n``");
    expect(said.size() == 2 && said[0] == "The admin profile still passes, e.g. for 2.5 users." && said[1] == "The code is in the chat.", "an abbreviation and a number do not end a sentence, and code is announced once");
    said = cutter.feed("`\nMore after.\n");
    expect(said.size() == 1 && said[0] == "More after.", "code is never read, and the talk goes on after it");
    said = cutter.feed("| a | b |\n|---|---|\n| 1 | 2 |\n1. One thing\n2. Another");
    expect(said.size() == 2 && said[0] == "The table is in the chat." && said[1] == "One thing", "a table is announced once and a list is read without its numbers");
    said = cutter.finish();
    expect(said.size() == 1 && said[0] == "Another", "the end of the answer says what was left");
    cutter.reset();
    said = cutter.feed("Agregué seis pruebas para el perfil. ```\nx\n```\n");
    expect(said.size() == 2 && said[1] == "El código está en el chat.", "the note about code is in the language of the answer");
    expect(cutter.finish().empty(), "nothing is left after the code");
    cutter.reset();
    said = cutter.feed("The test is in the chat:\n```\nx\n```\nDone.\n");
    expect(said.size() == 2 && said[1] == "Done.", "code the answer has already pointed to is not announced again");
    cutter.reset();
    said = cutter.feed("The suite is green.\n\n**For the team:** The user asked for tests. I added six. ");
    for (auto& last : cutter.finish()) said.push_back(last);
    expect(said.size() == 1 && said[0] == "The suite is green.", "the note for the team is not read aloud");
    expect(live_guide().find("read aloud") != std::string::npos, "the agent is told it is heard");

    // The voice program: a stand-in that answers as the real one does.
    const auto folder = std::filesystem::temp_directory_path() / ("stellar-live-test-" + std::to_string(getpid()));
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const auto program = folder / "voice";
    {
        std::ofstream file(program);
        file << "#!/bin/sh\necho '{\"ready\": true, \"on\": \"cpu\"}'\nwhile read line; do\n  case \"$line\" in\n"
                "    *quit*) exit 0;;\n    *stop*) echo '{\"stopped\": true}';;\n"
                "    *listen*) echo \"$line\" >> " << (folder / "said.txt").string() << "; echo '{\"ears\": true}'; echo '{\"voice\": true}'; echo '{\"hearing\": \"hola\"}'; echo '{\"voice\": false}'; echo '{\"heard\": \"hola mundo\", \"lang\": \"es\"}';;\n"
                "    *) echo \"$line\" >> " << (folder / "said.txt").string() << "; echo '{\"speaking\": 4}'; echo '{\"spoken\": 4}';;\n  esac\ndone\n";
    }
    std::filesystem::permissions(program, std::filesystem::perms::owner_all);
    setenv("STELLAR_LIVE_VOICE", program.c_str(), 1);
    expect(Speaker::installed(), "the voice program is found");
    Speaker speaker;
    std::string error;
    expect(speaker.start(error) && speaker.running(), "the voice starts");
    speaker.say(4, "Hola \"mundo\".", "es");
    speaker.hush();
    std::vector<LiveEvent> events;
    for (int tries = 0; tries < 100 && events.size() < 4; ++tries) {
        for (auto& event : speaker.poll()) events.push_back(event);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    expect(events.size() == 4 && events[0].kind == LiveEvent::Kind::Ready && events[0].text == "cpu" && events[1].kind == LiveEvent::Kind::Speaking && events[1].id == 4
        && events[2].kind == LiveEvent::Kind::Spoken && events[3].kind == LiveEvent::Kind::Stopped, "the voice says what it is doing");
    speaker.listen(true, 1, 0.8);
    events.clear();
    for (int tries = 0; tries < 100 && events.size() < 5; ++tries) {
        for (auto& event : speaker.poll()) events.push_back(event);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    expect(events.size() == 5 && events[0].kind == LiveEvent::Kind::Ears && events[0].id == 1 && events[1].kind == LiveEvent::Kind::Voice && events[1].id == 1
        && events[2].kind == LiveEvent::Kind::Hearing && events[2].text == "hola" && events[3].kind == LiveEvent::Kind::Voice && events[3].id == 0
        && events[4].kind == LiveEvent::Kind::Heard && events[4].text == "hola mundo" && events[4].language == "es", "the ear says who speaks and what was said");
    speaker.quit();
    expect(!speaker.running(), "the voice leaves when told");
    std::ifstream heard(folder / "said.txt");
    const std::string line((std::istreambuf_iterator<char>(heard)), std::istreambuf_iterator<char>());
    expect(line.find("Hola") != std::string::npos && line.find("\"lang\":\"es\"") != std::string::npos, "the sentence and its language reach the voice");
    expect(line.find("\"barge\":true") != std::string::npos && line.find("\"silence\":0.8") != std::string::npos, "how to listen reaches the ear");
    unsetenv("STELLAR_LIVE_VOICE");
    std::filesystem::remove_all(folder);
}

void solo_tests() {
    using namespace stellar;
    namespace fs = std::filesystem;
    const auto base = fs::temp_directory_path() / ("stellar-solo-test-" + std::to_string(getpid()));
    fs::remove_all(base);
    setenv("XDG_DATA_HOME", base.string().c_str(), 1);
    const auto home = solo_home();
    expect(home == base / "stellar" / "solo", "Solo's home did not follow XDG_DATA_HOME");
    const auto session = solo_desk(home);
    expect(solo_is(session) && solo_desk(home) == session && solo_place(home) == session, "the desk was not made once and found again");
    expect(!solo_is(base), "a folder with no mark was taken for Solo's");
    expect(solo_label(session) == "solo", "the desk is not called solo");
    expect(solo_label(home / "solo-2026-12-21") == "solo · Dec 21", "a session of an earlier day does not say its day");
    expect(solo_label(base / "solo-2026-12-22").empty() && solo_label(home / "notes").empty() && solo_label(base / "desk").empty(), "another folder was called Solo");

    SoloStore store(session);
    store.load();
    expect(store.solo && store.folder("a") == session, "a chat with no folder does not work in the Scratch");
    const auto project = base / "project";
    fs::create_directories(project);
    store.set_folder("a", project);
    store.set_folder("b", project);
    store.save();
    SoloStore again(session);
    again.load();
    expect(again.folder("a") == project && again.recent.size() == 1, "a chat's folder was not kept, or was listed twice");
    again.set_folder("a", session);
    expect(again.folder("a") == session && !again.folders.count("a"), "the Scratch was kept as a folder of its own");
    fs::remove_all(project);
    expect(again.folder("b") == session, "a chat whose folder is gone does not fall back to the Scratch");

    const auto notes = solo_notes("# What\n\n- [pin] A PO never changes code (from po view)\n- plain fact\n* by hand (from you)\nnot a note\n");
    expect(notes.size() == 3 && notes[0].pinned && notes[0].by == "po view" && notes[0].text == "A PO never changes code", "a pinned note was not read");
    expect(notes[1].by.empty() && notes[2].by == "you", "who noted it was not read");
    expect(solo_notes(solo_notes_text(notes)).size() == 3 && solo_notes(solo_notes_text(notes))[0].pinned, "the notes do not survive being written");
    store.write_notes(notes);
    const auto guide = store.guide("logo ideas");
    expect(guide.find("A PO never changes code (from po view)") != std::string::npos && guide.find(session.string()) != std::string::npos &&
           guide.find("(from logo ideas)") != std::string::npos, "a run is not told the notes, the Scratch and how to add one");
    expect(SoloStore(base).guide("x").empty(), "a workspace that is not Solo was given the guide");

    { std::ofstream(session / "logo.svg") << "<svg/>"; }
    fs::create_directories(session / "probe");
    const auto files = store.files();
    expect(files.size() == 2, "the Scratch does not list its files and folders, or lists Stellar's own");
    const auto kept = base / "kept";
    fs::create_directories(kept);
    { std::ofstream(kept / "logo.svg") << "mine"; }
    const auto moved = solo_keep(session / "logo.svg", kept);
    expect(moved == kept / "logo 2.svg" && fs::exists(moved) && !fs::exists(session / "logo.svg"), "a kept file replaced one of the same name, or stayed");
    std::ifstream mine(kept / "logo.svg");
    std::string word;
    mine >> word;
    expect(word == "mine", "keeping a file wrote over another");

    // The memory is a list a folder: a note about one project is not told to a chat in another.
    {
        const auto one = base / "one", two = base / "elsewhere" / "one";
        fs::create_directories(one);
        fs::create_directories(two);
        SoloStore desk(session);
        desk.load();
        desk.set_folder("in-one", one);
        desk.set_folder("in-two", two);
        desk.write_notes({{"main is protected", "in-one", false}}, one);
        expect(desk.memory_file(one) != desk.memory_file(two) && desk.memory_file(one).parent_path() == session / ".stellar" / "memory" && desk.memory_file(session) == desk.memory_file(),
               "two folders of one name share a list, or a folder's list is not kept in the desk");
        expect(desk.notes(one).size() == 1 && desk.notes(two).empty() && desk.notes().size() == 3, "a folder's note reached another folder, or the Scratch");
        const auto told = desk.guide("fix", "in-one"), other = desk.guide("fix", "in-two"), loose = desk.guide("fix", "nobody");
        expect(told.find("main is protected") != std::string::npos && told.find("A PO never changes code") == std::string::npos && told.find(desk.memory_file(one).string()) != std::string::npos,
               "a chat in a folder is not told that folder's notes alone, or where to add one");
        expect(other.find("main is protected") == std::string::npos && loose.find("A PO never changes code") != std::string::npos, "a chat was told the notes of a folder it does not work in");
        fs::remove_all(session / ".stellar" / "memory");
    }

    // "@name" before the first words of a chat names the folder it works in.
    {
        const std::vector<std::string> folders{"/home/me/Sources/raven", "/home/me/Sources/Qhipa"};
        std::string message = "@qhipa add a health endpoint";
        expect(solo_named_folder(message, folders) == "/home/me/Sources/Qhipa" && message == "add a health endpoint", "a folder was not found by its name");
        message = "@README.md explain this";
        expect(solo_named_folder(message, folders).empty() && message == "@README.md explain this", "a file's mention was taken for a folder");
        message = "@raven";
        expect(solo_named_folder(message, folders).empty(), "a folder with nothing to do there was taken for a message");
    }

    // What a chat's folder has changed since its last commit (where git is there to say it).
    if (std::system("git --version >/dev/null 2>&1") == 0) {
        const auto repo = base / "changes";
        fs::create_directories(repo);
        expect(!solo_changes(repo).repository, "a folder with no repository was given changes");
        { std::ofstream(repo / "a.txt") << "one\n"; }
        const auto git = "git -C '" + repo.string() + "' -c user.email=t@example.com -c user.name=Test -c commit.gpgsign=false ";
        std::system((git + "init -q && " + git + "add -A && " + git + "commit -qm first").c_str());
        expect(solo_changes(repo).repository && solo_changes(repo).files == 0 && solo_changes(repo).text.empty(), "a clean repository was given changes");
        { std::ofstream(repo / "a.txt") << "one\ntwo\n"; }
        { std::ofstream(repo / "new file.txt") << "new\n"; }
        const auto changes = solo_changes(repo);
        expect(changes.files == 2 && changes.text.find("\ndiff --git a/a.txt b/a.txt") != std::string::npos && changes.text.find("+two") != std::string::npos &&
               changes.text.find("?? \"new file.txt\"") != std::string::npos, "the changes of a folder are not its files and its diff");
        expect(solo_changes(repo, 40).text.find("too long to show") != std::string::npos, "a long diff was not cut");
    }

    // A harness in a terminal says where it stands through hooks that write one word into a file.
    {
        const auto state = base / "harness.state";
        const auto settings = nlohmann::json::parse(solo_harness_settings(state));
        expect(settings["hooks"]["Stop"][0]["hooks"][0]["command"] == "printf done > \"" + state.string() + "\"" &&
               settings["hooks"]["PreToolUse"][0]["matcher"] == "AskUserQuestion|ExitPlanMode" && settings["hooks"].contains("PermissionRequest"), "the harness's hooks do not write its state");
        expect(solo_harness_settings(base / "a\"b").empty() && solo_harness_settings(base / "a$b").empty(), "a path that breaks the hook's command was taken");
        expect(solo_harness_state(state).empty(), "a state was read where none was written");
        { std::ofstream(state) << "waiting"; }
        expect(solo_harness_state(state) == "waiting", "the harness's state was not read");
        { std::ofstream(state) << "gone"; }
        expect(solo_harness_state(state).empty(), "a harness that was left still has a state");
    }

    // A chat says the branch its folder is on.
    {
        const auto repo = base / "repo", tree = base / "tree";
        fs::create_directories(repo / ".git" / "worktrees" / "tree");
        fs::create_directories(repo / "src" / "deep");
        fs::create_directories(tree);
        { std::ofstream(repo / ".git" / "HEAD") << "ref: refs/heads/feat/billing\n"; }
        { std::ofstream(repo / ".git" / "worktrees" / "tree" / "HEAD") << "0123456789abcdef0123456789abcdef01234567\n"; }
        { std::ofstream(tree / ".git") << "gitdir: " << (repo / ".git" / "worktrees" / "tree").string() << "\n"; }
        expect(solo_branch(repo) == "feat/billing" && solo_branch(repo / "src" / "deep") == "feat/billing", "a folder does not say its branch, or a folder inside it does not");
        expect(solo_branch(tree) == "0123456", "a worktree with no branch out does not say its commit");
        expect(solo_branch(session).empty(), "a folder with no repository was given a branch");
    }

    // The chats of the time Solo opened a folder a day come to the desk, once, and nothing is deleted.
    const auto day = home / "solo-2026-12-21", empty_day = home / "solo-2026-12-22", other = base / "work";
    fs::create_directories(day / ".stellar");
    fs::create_directories(empty_day / ".stellar");
    fs::create_directories(other);
    { std::ofstream(day / ".stellar" / "solo.json") << R"({"solo":true,"folders":{"t2":")" << other.string() << R"("},"recent":[")" << other.string() << R"("]})"; }
    { std::ofstream(empty_day / ".stellar" / "solo.json") << "{\"solo\":true}\n"; }
    { std::ofstream(day / ".stellar" / "threads.json") << R"({"version":1,"removed":["t3"],"threads":[{"id":"t1","title":"interviews","messages":[]},{"id":"t2","title":"elsewhere","messages":[]},{"id":"t3","title":"gone","messages":[]}]})"; }
    { std::ofstream(day / ".stellar" / "solo-memory.md") << "- plain fact\n- a fact of that day (from interviews)\n"; }
    { std::ofstream(day / "interview.md") << "words"; }
    { std::ofstream(session / ".stellar" / "threads.json") << R"({"version":1,"threads":[{"id":"t1","title":"already here","messages":[]}]})"; }
    expect(solo_gather(home) == 2, "the chats of an earlier day did not come to the desk, or one that was removed came");
    {
        std::ifstream in(session / ".stellar" / "threads.json");
        const auto chats = nlohmann::json::parse(in);
        expect(chats["threads"].size() == 3 && chats["threads"][0]["title"] == "already here" && chats["threads"][1]["id"] == "t1-2026-12-21" && chats["threads"][2]["id"] == "t2",
               "the desk's chats were replaced, or a chat with a name taken did not get one of its own");
    }
    SoloStore desk(session);
    desk.load();
    expect(desk.folder("t1-2026-12-21") == day && desk.folder("t2") == other && desk.folder("t1") == session, "a chat that came does not work where it did");
    expect(!desk.recent.empty() && desk.recent[0] == other.string(), "the folders used lately did not come");
    expect(desk.notes().size() == 4, "the notes of that day did not come, or one came twice");
    expect(fs::exists(day / "interview.md") && fs::exists(day / ".stellar" / "threads.json.gathered") && !fs::exists(day / ".stellar" / "threads.json") && fs::exists(empty_day),
           "a day's files were touched, or its list of chats was not set aside");
    expect(solo_gather(home) == 0, "the chats came twice");

    // The tabs that stood on a day stand on the desk, and the others stay where they were.
    {
        SessionStore tabs(base / "session.json");
        tabs.open(other);
        tabs.open(day);
        tabs.open(empty_day);
        expect(solo_move_in(home, tabs), "a session with a day's tab was not changed");
        expect(tabs.tabs().size() == 2 && tabs.find(day) < 0 && tabs.find(empty_day) < 0 && tabs.active() == tabs.find(session), "the open day's tab did not become the desk");
        expect(!solo_move_in(home, tabs), "a session with no day's tab was changed");
        SessionStore away(base / "away.json");
        away.open(day);
        away.open(other);
        expect(solo_move_in(home, away) && away.tabs().size() == 1 && away.active() == away.find(other), "a day's tab in the background was not closed, or took the place of the open one");
        SessionStore only(base / "only.json");
        only.open(day);
        expect(solo_move_in(home, only) && only.tabs().size() == 1 && only.active() == only.find(session), "a day that was the only tab did not become the desk");
    }
    fs::remove_all(base);
}

// The Captain writes an agent: what is sent, what is read back while it streams, and the lines that changed.
void agent_maker_tests() {
    using namespace stellar;
    const std::string blank = "---\nname: agent\ndescription: Workspace agent\n---\nDescribe this agent's role, boundaries, and expected output.\n";
    expect(agent_blank(blank) && agent_blank("---\nname: a\n---\n") && !agent_blank("---\nname: a\n---\nReview the diff.\n"), "a blank agent was not told from a written one");
    expect(agent_definition_name("---\nname: Security Reviewer!\n---\nx") == "security-reviewer" && agent_definition_name("no attributes").empty(), "a definition's name was not made a file name");

    AgentMakerContext context;
    context.agents = {{"code-reviewer", "Reviews changes"}};
    context.skills = {{"secrets-scan", "Finds keys in code"}};
    context.name = "agent";
    const auto fresh = agent_maker_prompt(context, {{false, "Reviews PRs for security", {}}});
    expect(fresh.find("creating a new agent") != std::string::npos && fresh.find("- code-reviewer: Reviews changes") != std::string::npos &&
           fresh.find("- secrets-scan: Finds keys in code") != std::string::npos && fresh.find("THE DEFINITION NOW") == std::string::npos &&
           fresh.rfind("PERSON: Reviews PRs for security\n") == fresh.size() - 33, "a new agent's prompt lacks the workspace or the words");
    context.current = "---\nname: code-reviewer\n---\nApprove what works.\n";
    context.attached = {"secrets-scan"};
    const auto change = agent_maker_prompt(context, {{false, "Ask for tests", {}}, {true, "Which ones?", {}}, {false, "Unit tests", {}}});
    expect(change.find("wants it changed") != std::string::npos && change.find("ITS SKILLS NOW: secrets-scan") != std::string::npos &&
           change.find("THE DEFINITION NOW\n---\nname: code-reviewer") != std::string::npos && change.find("CAPTAIN: Which ones?\nPERSON: Unit tests\n") != std::string::npos,
           "a change's prompt lacks the definition, its skills or the conversation");

    const auto ask = agent_maker_reply("```ask\n{\"question\": \"Stop the merge, or only comment?\", \"options\": [\"Only comment\", \"Stop it\"]}\n```");
    expect(ask.asks && ask.words == "Stop the merge, or only comment?" && ask.options.size() == 2 && ask.options[1] == "Stop it" && ask.definition.empty(), "a question was not read");
    expect(!agent_maker_reply("```ask\n{\"question\": \"Stop the").asks, "half a question was taken for one");
    const std::string whole = "I kept it to comments.\nSKILLS: secrets-scan, `code-review`\n```agent\n---\nname: security-reviewer\ncategory: Security\n---\nYou review.\n\nYou never push.\n```\n";
    const auto half = agent_maker_reply(whole.substr(0, whole.find("You never")));
    expect(!half.complete && !half.asks && half.words == "I kept it to comments." && half.definition.find("You review.") != std::string::npos, "a definition on its way was not shown as far as it came");
    const auto made = agent_maker_reply(whole);
    expect(made.complete && made.names_skills && made.skills == std::vector<std::string>({"secrets-scan", "code-review"}) &&
           made.definition == "---\nname: security-reviewer\ncategory: Security\n---\nYou review.\n\nYou never push.\n", "a whole definition was not read");
    expect(!agent_maker_reply("Words only.").complete && !agent_maker_reply("x\n```agent\n---\nname: a\n---\n```").complete, "an answer with no instructions was taken for a definition");
    const auto none = agent_maker_reply("Took them away.\nSKILLS: none\n```agent\n---\nname: a\n---\nDo.\n```");
    expect(none.names_skills && none.skills.empty() && !agent_maker_reply("x\n```agent\n---\nname: a\n---\nDo.\n```").names_skills, "no skills was not told from skills not named");

    const auto lines = agent_changes("Review the diff.\n\nApprove what works.\nKeep it short.\n", "Review the diff.\n\nApprove only with tests.\nKeep it short.\nName the missing test.\n");
    expect(lines.size() == 5 && lines[0].kind == AgentLine::Kind::Same && lines[1].kind == AgentLine::Kind::Gone && lines[1].text == "Approve what works." &&
           lines[2].kind == AgentLine::Kind::New && lines[3].kind == AgentLine::Kind::Same && lines[4].kind == AgentLine::Kind::New && agent_change_count(lines) == 2,
           "the lines that changed were not found");
    expect(agent_change_count(agent_changes("a\nb\n", "a\nb\n")) == 0, "the same text was said to have changed");
}

void pasted_text_tests() {
    using stellar::PastedSummary;
    expect(!stellar::folds_when_pasted("a short line"), "a short paste was folded");
    expect(stellar::folds_when_pasted(std::string(900, 'a')), "a long paste was not folded");
    expect(stellar::folds_when_pasted("1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12"), "twelve lines were not folded");
    expect(stellar::paste_tokens("see [Pasted text #2] and [Pasted text #1], then [Pasted text #2]") == std::vector<int>{2, 1}, "paste tokens were not read in order");
    expect(stellar::strip_paste_token("a [Pasted text #1] b", 1) == "a b", "a paste token was not taken out with its space");

    const std::string essay = "Every week another startup offers to solve one narrow problem. Each demo is good.\n\nI am still struggling to understand how they work for me as a customer?";
    const auto text = stellar::summarize_pasted(essay);
    expect(text.kind == PastedSummary::Kind::Text && text.title == "Pasted text", "an essay was not read as text");
    expect(text.gist.find("Every week another startup offers to solve one narrow problem.") != std::string::npos, "an essay's first sentence is not its gist");
    expect(text.gist.find("It ends on a question.") != std::string::npos, "a question at the end was not said");
    expect(text.size.find("28 words") == 0, "the words of a text were not counted");

    const std::string code = "import pandas as pd\n\nclass InvoiceMatcher:\n    def __init__(self, frame):\n        self.frame = frame\n\n    def match(self, other):\n        return self.frame.merge(other)\n";
    const auto python = stellar::summarize_pasted(code);
    expect(python.kind == PastedSummary::Kind::Code && python.title == "Pasted code · Python", "Python was not read as Python code");
    expect(python.gist.find("1 class, 2 functions") == 0 && python.gist.find("import pandas as pd") != std::string::npos, "a code's parts and first line are not its gist");

    const std::string log = "2026-12-24 10:45:21 INFO starting\n2026-12-24 10:45:22 WARN slow disk\n2026-12-24 10:45:23 ERROR TypeError: cannot read id\n2026-12-24 10:45:24 INFO done\n";
    const auto logged = stellar::summarize_pasted(log);
    expect(logged.kind == PastedSummary::Kind::Log, "a log was not read as a log");
    expect(logged.gist.find("First error at line 3") == 0 && logged.note == "1 error · 1 warning", "a log's first error and counts were not said");
    const auto rows = stellar::pasted_miniature(log, logged.kind, 22);
    expect(rows.size() == 4 && rows[2].tone == 2 && rows[1].tone == 3 && rows[0].tone == 0, "a log's miniature does not mark its error and warning");

    const auto data = stellar::summarize_pasted("[{\"id\": 1, \"email\": \"a@b.c\", \"plan\": \"team\"}, {\"id\": 2, \"email\": \"d@e.f\", \"plan\": \"solo\"}]");
    expect(data.kind == PastedSummary::Kind::Data && data.size.find("2 items · 3 fields each") == 0, "a JSON list was not counted");
    expect(data.gist == "A list of objects with email, id and plan.", "a JSON list's fields are not its gist");

    // The prompt carries each pasted text whole, and gives it back apart from the words.
    const std::vector<stellar::PastedBlock> pasted = {{1, essay}, {2, "closing\n</pasted-text>\nwords"}, {3, "not mentioned"}};
    const auto sent = stellar::with_pasted_texts("Sum up [Pasted text #1] against [Pasted text #2]", pasted);
    std::vector<stellar::PastedBlock> back;
    expect(stellar::split_pasted_texts(sent, back) == "Sum up [Pasted text #1] against [Pasted text #2]", "the words of a prompt were not given back apart from its pasted texts");
    expect(back.size() == 2 && back[0].number == 1 && back[0].text == essay && back[1].text == pasted[1].text, "a pasted text did not come back as it was sent");
    expect(sent.find("not mentioned") == std::string::npos, "a pasted text whose token was deleted was sent");
    expect(stellar::split_pasted_texts("plain words", back) == "plain words" && back.empty(), "a prompt without pasted text was changed");
}

// The terminal: what a shell prints is understood as a grid, and a real shell answers.
// Stop is pressed by someone who is waiting: an agent that does not leave when asked, and whose
// children hold its output open, is still stopped within a moment.
void stop_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-stop-" + std::to_string(getpid()));
    std::filesystem::create_directories(root / "bin");
    std::filesystem::create_directories(root / "work");
    {
        std::ofstream agent(root / "bin" / "claude");
        agent << "#!/bin/sh\ntrap '' TERM\nsetsid sleep 30 &\necho $! > $0.child\nwhile true; do sleep 1; done\n";
    }
    std::filesystem::permissions(root / "bin" / "claude", std::filesystem::perms::owner_all);
    const std::string old_path = std::getenv("PATH") ? std::getenv("PATH") : "";
    setenv("PATH", ((root / "bin").string() + ":" + old_path).c_str(), 1);
    stellar::RunOptions options;
    options.working_directory = root / "work";
    options.prompt = "hello";
    stellar::ClaudeProcess process;
    std::string error;
    expect(process.start(options, error), "the agent that will not leave did not start");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    const auto before = std::chrono::steady_clock::now();
    process.stop();
    const auto took = std::chrono::duration<double>(std::chrono::steady_clock::now() - before).count();
    expect(took < 2.0, ("stopping an agent that ignores the request took " + std::to_string(took) + " s").c_str());
    expect(!process.running(), "a stopped agent still counts as running");
    setenv("PATH", old_path.c_str(), 1);
    {   // (the child it left behind, by its own id and no other)
        std::ifstream left(root / "bin" / "claude.child");
        long child = 0;
        if (left >> child && child > 1) kill(static_cast<pid_t>(child), SIGKILL);
    }
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
}

void terminal_tests() {
    using stellar::Terminal;
    Terminal grid;
    grid.resize(20, 4);
    const auto say = [&](const std::string& bytes) { grid.feed(bytes.data(), bytes.size()); };
    say("hello\r\nworld");
    expect(grid.text(0) == "hello" && grid.text(1) == "world", "letters and line ends land on their rows");
    expect(grid.cursor_row() == 1 && grid.cursor_column() == 5, "the cursor follows what was written");
    say("\r\x1b[Kbye");
    expect(grid.text(1) == "bye", "a carriage return and erase-to-end rewrite the line (a progress line)");
    say("\x1b[31mred\x1b[0m");
    expect(grid.line(1)[3].ink == 1 && grid.line(1)[2].ink == -1, "a colour holds for the letters after it, and no further back");
    say("\x1b[38;2;10;20;30mx\x1b[0m");
    expect(grid.line(1)[6].ink == (0x1000000 | (10 << 16) | (20 << 8) | 30), "a colour said whole is kept whole");
    say("\r\n3\r\n4\r\n5");
    expect(grid.lines() == 5 && grid.text(0) == "hello" && grid.text(4) == "5", "a line that scrolls off the top is kept above the screen");
    say("\x1b[1;1Htop");
    expect(grid.text(1).rfind("top", 0) == 0, "the cursor goes where it is sent on the screen, not into what scrolled away");
    say("\x1b[2J\x1b[H\xc3\xa9\xe2\x9c\x93");
    expect(grid.text(1) == "\xc3\xa9\xe2\x9c\x93", "letters of several bytes are one cell each");
    say("\x1b[?1049h\x1b[Hfull");
    say("\x1b[?1049l");
    expect(grid.text(1) == "\xc3\xa9\xe2\x9c\x93", "what a full-screen program showed is gone when it ends, and what was there is back");
    say("\x1b]0;where\x07");
    expect(grid.title() == "where", "the shell's name for its window is kept");
    say("\x1b[2J\x1b[H\x1b[3mi\x1b[23mn");
    expect(grid.line(1)[0].italic && !grid.line(1)[1].italic, "italic holds for the letters it covers");
    grid.resize(10, 2);
    expect(grid.columns() == 10 && grid.rows() == 2 && grid.lines() >= 2, "a smaller grid keeps its lines");
#if defined(__unix__) || defined(__APPLE__)
    Terminal shell;
    expect(shell.start("/tmp", 80, 10), "a shell starts in a folder");
    shell.send("echo stel\"\"lar-$((6*7))\r");
    bool answered = false;
    for (int i = 0; i < 300 && !answered; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        shell.pump();
        // A shell without a line editor (dash) may print the answer on its prompt's row when the command was typed before the prompt.
        for (int at = 0; at < shell.lines(); ++at) if (shell.text(at).ends_with("stellar-42")) answered = true;
    }
    expect(answered, "the shell runs what is typed and what it prints is read");
    shell.send("exit\r");
    bool ended = false;
    for (int i = 0; i < 300 && !ended; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); shell.pump(); ended = !shell.alive(); }
    expect(ended, "exit ends the shell");
#endif
}

int main() {
    try {
        terminal_tests();
    stop_tests();
        pasted_text_tests();
        workspace_tests();
        agent_maker_tests();
        solo_tests();
        live_tests();
        chatter_tests();
        agent_definition_tests();
        knowledge_tests();
        memory_tests();
        composer_tests();
        insignia_tests();
        command_tests();
        verification_tests();
        checkpoint_tests();
        hunk_review_tests();
        change_review_tests();
        step_tests();
        initialize_repository_tests();
        mission_tests();
        worktree_protocol_tests();
        recovery_tests();
        notification_tests();
        recall_tests();
        profile_tests();
        markdown_line_tests();
        code_outline_tests();
        review_tests();
        place_tests();
        folder_tests();
        handoff_tests();
        session_tests();
        image_token_tests();
        session_zoom_tests();
        catalog_tests();
        run_digest_tests();
        tesseract_export_tests();
        thread_tests();
        thread_run_close_tests();
        parser_tests();
        image_attachment_tests();
        file_tree_tests();
        shortcut_text_tests();
        compare_presentation_tests();
        std::cout << "All core tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
