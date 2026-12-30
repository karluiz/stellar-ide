#include "session.hpp"
#include "direction.hpp"
#include "new_project.hpp"
#include "spaces.hpp"
#include "catalog.hpp"
#include "nebula_taxonomy.hpp"
#include <nlohmann/json.hpp>
#include <set>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <unistd.h>

using namespace stellar;
namespace fs = std::filesystem;
namespace {
std::string read_tuning_text(const std::string& text) { return text; }

void expect(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }

const char* answer = R"(Here it is.
```project
{"headline": "One page with your week on it.", "name": "Habits!", "stack": "Astro", "stack_why": "Like my-site", "run": "npm run dev",
 "agents": [{"name": "frontend", "description": "", "from": "my-site"}, {"name": "ghost", "description": "Writes", "from": "nowhere"}, {"name": "orchestrator", "description": "x"}],
 "decisions": [{"text": "No accounts", "reason": "Only you"}], "parts": ["The week", "Logging", "Storage"],
 "tasks": [{"title": "Set up", "note": "It runs", "task": "Create it"}, {"title": "The week", "note": "", "task": "Draw it"}, {"title": "Log", "note": "", "task": "Save"}],
 "questions": [{"ask": "Where?", "options": [{"label": "Browser", "decisions": [{"text": "Kept in the browser", "reason": ""}]},
   {"label": "MongoDB", "stack": "Astro and MongoDB", "stack_why": "As my-site", "agents": [{"name": "backend", "description": "Data"}], "parts": [{"n": 3, "name": "MongoDB"}, {"n": 9, "name": "no"}],
    "tasks": [{"n": 3, "title": "Log to MongoDB", "note": "", "task": "Save there"}]}]}, {"ask": "One option only", "options": [{"label": "a"}]}]}
```)";

ProjectNeighbour site(const fs::path& root) {
    ProjectNeighbour one;
    one.root = root;
    one.name = "my-site";
    one.stack = "Astro and MongoDB";
    one.agents = {{"frontend", "Builds pages", {}, "---\nname: frontend\ndescription: Builds pages\n---\nMine\n"}};
    return one;
}

void read_tests() {
    ProjectPlan plan;
    std::string error;
    expect(project_read(answer, {site("/x")}, plan, error) && error.empty(), "a good draft was not read");
    expect(plan.name == "habits" && plan.tasks.size() == 3 && plan.questions.size() == 1, "the draft was misread");
    expect(plan.agents.size() == 2 && plan.agents[0].from == "my-site" && plan.agents[0].description == "Builds pages" && plan.agents[1].from.empty(), "the crew was misread");
    auto settled = project_settled(plan);
    expect(settled.stack == "Astro" && settled.decisions.size() == 2 && settled.parts[2] == "Storage", "the first answer was not applied");
    plan.questions[0].chosen = 1;
    settled = project_settled(plan);
    expect(settled.stack == "Astro and MongoDB" && settled.parts[2] == "MongoDB" && settled.tasks[2].title == "Log to MongoDB" && settled.agents.size() == 3 && settled.questions.empty(), "the answer did not change the plan");
    for (const char* bad : {"", "no plan", "```project\n{broken\n```", "```project\n{\"name\": \"x\"}\n```", "```project", "{\"tasks\": [1, 2, {\"title\": 4}]}"}) expect(!project_read(bad, {}, plan, error) && !error.empty(), "a bad draft was accepted");
    const auto prompt = project_prompt({.idea = "Log my habits", .change = "call it weeks", .draft = &plan, .like = "my-site", .neighbours = {site("/x")}, .materials = {{.title = "A chat", .text = "words"}}, .taken = {"raven"}});
    for (const char* part : {"Log my habits", "call it weeks", "set up like this", "Astro and MongoDB", "raven", "A chat"}) expect(prompt.find(part) != std::string::npos, "the prompt left something out");
}

void name_tests(const fs::path& root) {
    expect(project_folder_name("  Mi Página / ../etc ") == "mi-pgina-etc" || !project_folder_name("  Mi Página / ../etc ").empty(), "a name was lost");
    for (const char* name : {"..", "/", "../../etc", ".hidden", "-rf"}) {
        const auto folder = project_folder_name(name);
        expect(folder.find('/') == std::string::npos && (folder.empty() || (folder[0] != '.' && folder[0] != '-')), "an unsafe folder name got through");
    }
    fs::create_directories(root / "habits");
    expect(project_free_name(root, "habits") == "habits-2" && project_free_name(root, "other") == "other", "a taken name was not stepped over");
    expect(project_home({"/a/x", "/b/y", "/b/z"}) == "/b", "the home of the projects is wrong");
}

void make_tests(const fs::path& root) {
    ProjectPlan plan;
    std::string error;
    project_read(answer, {site("/x")}, plan, error);
    write_file(root / "idea.md", "an idea");
    const auto settled = project_settled(plan);
    const std::vector<ProjectMaterial> materials{{.title = "Notes", .files = {root / "idea.md"}}};
    const auto made = root / "made";
    project_make(made, "Log my habits", settled, {site("/x")}, materials);
    expect(fs::is_directory(made / ".git") && fs::is_regular_file(made / "notes" / "idea.md"), "the project is missing something");
    Workspace workspace(made);
    const auto agents = workspace.agents();
    expect(std::any_of(agents.begin(), agents.end(), [](const auto& one) { return one.name == "frontend" && one.content.find("Mine") != std::string::npos; }), "an agent was not copied");
    expect(std::any_of(agents.begin(), agents.end(), [](const auto& one) { return one.name == "ghost" && one.description == "Writes"; }), "an agent was not made");
    const auto facts = workspace.knowledge().entities();
    expect(std::count_if(facts.begin(), facts.end(), [](const auto& one) { return one.entity_type == "decision"; }) == 3, "the decisions were not kept");
    bool refused = false;
    try { project_make(made, "x", settled, {}, {}); } catch (const std::exception&) { refused = true; }
    expect(refused && fs::is_directory(made / ".git"), "a folder in use was written over");
    const auto written = read_file(made / "notes" / "plan.md");
    for (const char* part : {"Log my habits", "Create it", "Draw it", "npm run dev", "No accounts", "began with", "Save"}) expect(written.find(part) != std::string::npos, "the plan is not written whole");
    const auto prompt = project_first_prompt("Log my habits", settled);
    for (const char* part : {"notes/plan.md", "Set up, then The week", "npm run dev", "for later"}) expect(prompt.find(part) != std::string::npos, "the first run is not told everything");
    expect(project_next_prompt(settled.tasks[2]).find("Save") != std::string::npos, "the next run is not told its task");
    // The chat shows the idea and the tasks of Stellar's own asks, not the instructions to the crew.
    expect(project_prompt_shown(prompt) == "Log my habits\n\nFirst: Set up, then The week.", "the first ask is not shown short");
    expect(project_prompt_shown(project_next_prompt(settled.tasks[2])) == "Next task: " + settled.tasks[2].title, "the next ask is not shown short");
    expect(project_prompt_shown("Begin this project: by hand") == "Begin this project: by hand" && project_prompt_shown("fix the bug") == "fix the bug", "a person's own words were changed");
    ProjectStore store(made);
    store.name = "habits";
    store.next = {settled.tasks[2]};
    store.state = "making";
    store.save();
    ProjectStore again(made);
    again.load();
    expect(again.known() && again.next.size() == 1 && again.next[0].task == "Save" && again.state == "making" && !again.entered, "the project did not come back");
    write_file(made / ".stellar" / "project.json", "{oops");
    again.load();
    expect(!again.known(), "a damaged file was not left out");
}

void stack_tests(const fs::path& root) {
    fs::create_directories(root / "many" / "web");
    write_file(root / "many" / "web" / "package.json", R"({"dependencies":{"astro":"6","mongodb":"6"},"devDependencies":{"typescript":"5"}})");
    expect(project_stack(root / "many") == "Astro, TypeScript and MongoDB", "the stack was misread");
    write_file(root / "many" / "CMakeLists.txt", "project(x CXX)");
    expect(project_stack(root / "many") == "C++ and CMake", "the root does not come first");
    expect(project_stack(root / "nowhere").empty(), "a stack out of nothing");
}

void command_tests(const fs::path& root) {
    BackgroundCommand command;
    std::string error;
    expect(command.start(root, "printf '  Local    \\033[36mhttp://localhost:4321/\\033[39m\\n'; sleep 30", error), "a command did not start");
    for (int i = 0; i < 200 && local_address(command.output()).empty(); ++i) usleep(10000);
    expect(local_address(command.output()) == "http://localhost:4321/" && command.running(), "the address was not found");
    command.stop();
    expect(!command.running(), "a stopped command still runs");
    command.start(root, "exit 3", error);
    for (int i = 0; i < 200 && command.running(); ++i) usleep(10000);
    expect(command.status() == 3, "how it ended was lost");
    expect(local_address("http://0.0.0.0:80") == "http://localhost:80/" && local_address("see https://example.com:443/").empty(), "a wrong address");
    expect(clone_source("karl/site").first == "https://github.com/karl/site" && clone_source("karl/site").second == "site", "owner/name was not understood");
    expect(clone_source("git clone git@github.com:a/b.git").second == "b" && clone_source("github.com/a/b/").first == "https://github.com/a/b", "an address was not understood");
    for (const char* bad : {"", "--upload-pack=x", "word", "a b/c", "file:///etc"}) expect(clone_source(bad).first.empty(), "something that is no repository got through");
}

void space_tests(const fs::path& root) {
    ProjectPlan plan;
    std::string error;
    const auto draft = [&](const std::string& rest) {
        return project_read("```project\n{\"headline\": \"A workshop\", \"name\": \"taller\", \"stack\": \"React\", \"run\": \"npm start\", " + rest +
            ", \"tasks\": [{\"title\": \"The story\", \"note\": \"\", \"task\": \"Write it\"}, {\"title\": \"The slides\", \"note\": \"\", \"task\": \"Draw them\"}]}\n```", {}, plan, error);
    };
    expect(draft(R"("kind": "ready", "ends": "file", "show": "../../etc/Slides One.html", "reads": "3 files", "leaves": "slides.html", "web": true)") && plan.ends == "file" && plan.show == "slides-one.html" && plan.stack.empty() && plan.run.empty() && plan.web, "a space to get ready was misread");
    const auto ready = root / "taller";
    project_make(ready, "Un taller", plan, {}, {});
    expect(!fs::exists(ready / ".git") && read_file(ready / "notes" / "plan.md").find("Built with") == std::string::npos && read_file(ready / "notes" / "plan.md").find("## Ends with") != std::string::npos, "a space that is no program speaks of one");
    const auto told = project_first_prompt("Un taller", plan);
    expect(told.find("slides-one.html") != std::string::npos && told.find("Run the tests") == std::string::npos, "its first run is told the wrong thing");
    expect(draft(R"("kind": "watch", "when": "0 8 * * 1-5", "look": "Open it")") && plan.ends == "looks" && plan.when == "0 8 * * 1-5" && project_plan_text("x", plan, {}, false).find("looks.jsonl") != std::string::npos, "a space that watches was misread");
    expect(draft(R"("kind": "watch", "when": "every day")") && plan.when == "0 8 * * 1-5" && plan.look == "Draw them", "a time no clock can follow got through");
    expect(draft(R"("kind": "nonsense")") && plan.kind == "build" && plan.ends == "page", "an unknown kind is not a project");
    expect(draft(R"("kind": "order", "ends": "file")") && plan.ends == "file" && plan.show == "report.html", "a check of files was misread");
    expect(draft(R"("kind": "order", "folder": "~/Downloads")") && plan.ends == "moves" && plan.folder == "~/Downloads", "a space to put in order was misread");

    const auto mess = root / "mess";
    fs::create_directories(mess / "old" / "deep");
    fs::create_directories(mess / "repo" / ".git");
    for (const char* name : {"a.png", "b.png", "c.pdf", "taken.txt", "old/deep/d.txt"}) write_file(mess / name, name);
    fs::create_directories(mess / "Work");
    write_file(mess / "Work" / "taken.txt", "mine");
    fs::create_directory_symlink(root, mess / "out");
    project_make(mess, "Order", plan, {}, {});
    expect(fs::is_regular_file(mess / ".stellar" / "plan.md") && !fs::exists(mess / "notes") && !fs::exists(mess / ".git"), "putting in order left its own mess");
    const auto listing = read_file(mess / ".stellar" / "listing.txt");
    expect(listing.find("old/deep/d.txt") != std::string::npos && listing.find("repo/\tfolder") != std::string::npos && listing.find(".stellar") == std::string::npos, "the listing is wrong");
    std::string answer = "Here.\n```moves\n{\"moves\": [{\"from\": \"a.png\", \"to\": \"Pictures/New/\", \"why\": \"a picture\"}, {\"from\": \"b.png\", \"to\": \"Pictures/New/b.png\"}, {\"from\": \"c.pdf\", \"to\": \"Papers/bill.pdf\", \"sure\": false},"
        "{\"from\": \"../idea.md\", \"to\": \"x\"}, {\"from\": \"taken.txt\", \"to\": \"Work/taken.txt\"}, {\"from\": \"old\", \"to\": \"old/inside\"}, {\"from\": \"a.png\", \"to\": \"again.png\"}, {\"from\": \"taken.txt\", \"to\": \"/tmp/x\"},"
        "{\"from\": \"taken.txt\", \"to\": \"out/x.txt\"}, {\"from\": \"gone\", \"to\": \"y\"}, {\"from\": \"taken.txt\", \"to\": \".stellar/x\"}, 7]}\n```\nThat is all.";
    SpaceMoves moves(mess);
    int refused = 0;
    expect(take_space_moves(answer, mess, moves.proposed, refused) && moves.proposed.size() == 3 && refused == 9, "the moves were misread");
    expect(answer.find("moves") == std::string::npos && answer.find("Here.") == 0 && answer.find("That is all.") != std::string::npos, "the list stayed in the words");
    const auto groups = group_space_moves(moves.proposed);
    expect(groups.size() == 2 && groups[0].title == "a.png and 1 more" && groups[0].place == "Pictures / New" && groups[1].place == "Papers / bill.pdf" && !groups[1].sure, "the moves were not gathered");
    expect(!moves.proposed[2].chosen, "an unsure move was chosen for the person");
    std::string problem;
    expect(moves.apply(problem) == 2 && problem.empty() && fs::exists(mess / "Pictures" / "New" / "a.png") && fs::exists(mess / "c.pdf") && moves.proposed.size() == 1, "the moves were not made");
    SpaceMoves again(mess);
    again.load();
    expect(again.done.size() == 2 && again.proposed.size() == 1 && !again.proposed[0].chosen, "the moves did not come back");
    write_file(mess / "a.png", "another");
    expect(again.undo(problem) == 1 && !problem.empty() && again.done.size() == 1 && fs::exists(mess / "b.png") && read_file(mess / "a.png") == "another", "undoing wrote over something");
    fs::remove(mess / "a.png");
    problem.clear();
    expect(again.undo(problem) == 1 && problem.empty() && again.proposed.size() == 3 && read_file(mess / "a.png") == "a.png" && !fs::exists(mess / "Pictures") && fs::exists(mess / "Work"), "not everything went back");
    bool twice = false;
    ProjectStore store(mess);
    store.name = "mess"; store.kind = "order"; store.ends = "moves"; store.web = true;
    store.save();
    try { project_make(mess, "Order", plan, {}, {}); } catch (const std::exception&) { twice = true; }
    expect(twice && space_reads_web(mess) && !space_reads_web(ready), "a space was made twice in one folder");
    ProjectStore back(mess);
    back.load();
    expect(back.kind == "order" && back.ends == "moves" && !back.builds(), "its kind did not come back");

    { std::ofstream out(space_looks_file(mess)); out << "{\"at\": 5, \"changed\": true, \"title\": \"New version\", \"detail\": \"x\"}\nnonsense\n{\"at\": 9, \"changed\": false}\n"; }
    for (const auto& [words, kind] : {std::pair{"A two-hour workshop about intent", "ready"}, {"Un taller para mi equipo", "ready"}, {"Every morning, tell me what changed", "watch"}, {"Put my Downloads folder in order", "order"},
                                      {"Comparar tres herramientas", "find"}, {"A page to log my habits", "build"}, {"A game where every night you hide", "game"}, {"Un juego de plataformas", "game"}, {"hmm", ""}}) expect(space_kind_of(words) == kind, words);
    const auto looks = read_space_looks(mess);
    expect(looks.size() == 2 && looks[0].changed && looks[1].title == "Nothing changed", "the looks were misread");
}

// Nebula: a game is a build with its Bible, its crew and its own commands.
void studio_tests(const fs::path& root) {
    const std::string answer = "```project\n{\"kind\": \"game\", \"headline\": \"Drift between lights\", \"name\": \"driftlight\", \"stack\": \"Phaser 3\", \"run\": \"npm run dev\","
        "\"bible\": {\"verb\": \"Jump\", \"feeling\": \"Calm\", \"look\": \"Pixel art\"}, \"agents\": [{\"name\": \"level-designer\", \"description\": \"Levels\", \"from\": \"\"}],"
        "\"tasks\": [{\"title\": \"The jump\", \"task\": \"x\"}, {\"title\": \"Feel\", \"task\": \"y\"}],"
        "\"questions\": [{\"ask\": \"How hard?\", \"options\": [{\"label\": \"Gentle\"}, {\"label\": \"Hard\", \"bible\": {\"feeling\": \"Tense\"}}]}]}\n```";
    ProjectPlan plan;
    std::string error;
    expect(project_read(answer, {}, plan, error), ("a game's draft was not read: " + error).c_str());
    expect(plan.kind == "build" && plan.game && plan.bible.verb == "Jump" && plan.bible.feeling == "Calm", "a game is a build with its Bible");
    plan.questions[0].chosen = 1;
    const auto settled = project_settled(plan);
    expect(settled.bible.feeling == "Tense" && settled.bible.verb == "Jump", "an answer did not settle its line of the Bible");
    expect(project_prompt({"A game", "", nullptr, "", "game", {}, {}, {}}).find("FOR game") != std::string::npos, "the Captain was not told how to draft a game");

    const auto game = root / "driftlight";
    project_make(game, "A game where you jump", settled, {}, {});
    for (const char* name : {"game-designer", "feel-engineer", "playtester", "level-designer"})
        expect(fs::is_regular_file(Workspace(game).agents_root() / (std::string(name) + ".md")), (std::string("the crew lacks ") + name).c_str());
    std::ifstream bible(game / "notes" / "studio-bible.md");
    const std::string text((std::istreambuf_iterator<char>(bible)), std::istreambuf_iterator<char>());
    expect(text.find("**Feeling:** Tense") != std::string::npos && text.find("(to decide:") != std::string::npos, "the Studio Bible lacks its answers or its open ones");

    expect(find_studio_command("juice") && !find_studio_command("remember"), "the studio's commands are not its own");
    expect(studio_command_prompt(*find_studio_command("playtest"), "the second gap").find("playtester") != std::string::npos, "/playtest does not go to the playtester");
    expect(studio_guide().find("studio-bible.md") != std::string::npos, "the lead is not pointed at the Bible");
    // A game named as a reference says how its kind is seen: "like Golden Sun" is pixel art from above, not flat vectors.
    {
        const auto said = studio_understand("A RPG Game Similar to Golden Sun");
        expect(said.reference == "golden sun" && said.look == 0 && said.perspective.id == "top" && said.seen.find("tiles") != std::string::npos,
               "a game like Golden Sun is not read as pixel art seen from above");
        expect(said.summary().find("pixel art seen from above") != std::string::npos && said.summary().find("copy nothing") != std::string::npos,
               "the plan is not told how the named kind of game is seen, or that nothing of it is copied");
        expect(studio_understand("a game about a lighthouse keeper").look == -1, "a sentence that names no game chose a look");
        for (const char* part : {"never a circle on a stick", "seen from above is a map of tiles", "Photograph it running"}) expect(studio_first_sketch().find(part) != std::string::npos, "the first sketch may still be a diagram of sticks");
        expect(studio_draft_rules().find("The second is always the look") != std::string::npos, "the look is not chosen right after the sketch");
    }
    // A game's first screen is a sketch that reads as the game: the plan's rules, /prototype, every run and
    // the first run say so, and nothing asks for grey boxes any more.
    {
        const auto sketch = studio_first_sketch();
        for (const char* part : {"never grey boxes", "Every bar and counter carries its name", "fill the window", "replaces all of it"}) expect(sketch.find(part) != std::string::npos, "the first sketch is not described whole");
        expect(studio_draft_rules().find(sketch) != std::string::npos && studio_draft_rules().find("in grey boxes") == std::string::npos, "the plan's first task still asks for grey boxes");
        expect(studio_command_prompt(*find_studio_command("prototype"), "").find(sketch) != std::string::npos, "/prototype does not ask for the sketch");
        expect(studio_guide().find(sketch) != std::string::npos, "a game's run is not told what its first screen is");
        ProjectPlan tool = settled;   // (the same build, not a game)
        tool.game = false;
        expect(project_first_prompt("A farm", settled).find(sketch) != std::string::npos && project_first_prompt("A farm", tool).find(sketch) == std::string::npos, "the first run of a game, and only of a game, is told the sketch");
    }

    // The feel dial: values with their ranges, plain numbers too; a move writes one value and keeps the rest.
    expect(!find_tuning(game), "a tuning.json was found where there is none");
    fs::create_directories(game / "src");
    { std::ofstream out(game / "src" / "tuning.json"); out << "{\"jump_velocity\": {\"value\": 520, \"min\": 200, \"max\": 900, \"step\": 10, \"note\": \"How high\"}, \"shake\": 0.3, \"name\": \"x\"}"; }
    const auto tuning = find_tuning(game);
    expect(tuning && *tuning == game / "src" / "tuning.json", "src/tuning.json was not found");
    auto values = read_tuning(*tuning);
    expect(values.size() == 2 && values[0].name == "jump_velocity" && values[0].max == 900 && values[0].note == "How high" && values[1].max > 0.5, "the tuning was misread");
    write_tuning(*tuning, "jump_velocity", 610);
    write_tuning(*tuning, "shake", 0.45);
    values = read_tuning(*tuning);
    expect(values[0].value == 610 && values[0].min == 200 && std::abs(values[1].value - 0.45) < 1e-9, "a value was not written, or its range was lost");
    expect(tuning_words(values[0], 610) == "610" && tuning_words({"g", 1.4, 0, 3, 0.1, ""}, 1.4) == "1.4", "the dial's numbers read oddly");

    // Ghost runs: tries, the picture of the level, and where tries that did not win ended together.
    fs::create_directories(game / "notes" / "playtests");
    { std::ofstream out(game / "notes" / "playtests" / "level.json"); out << "{\"width\": 1000, \"height\": 400, \"picture\": \"../../../elsewhere.png\"}"; }
    {
        std::ofstream out(ghost_runs_file(game));
        out << "{\"run\": 1, \"end\": \"fell\", \"seconds\": 4, \"points\": [[0, 10, 300], [4, 400, 380]]}\n"
               "{\"run\": 2, \"end\": \"fell\", \"seconds\": 5, \"points\": [[0, 10, 300], [5, 410, 385]]}\n"
               "not json\n"
               "{\"run\": 3, \"end\": \"won\", \"seconds\": 30, \"points\": [[0, 10, 300], [30, 990, 300]]}\n"
               "{\"run\": 4, \"end\": \"hit\", \"seconds\": 9, \"points\": [[0, 10, 300], [9, 800, 100]]}\n";
    }
    const auto ghosts = read_ghost_runs(game);
    expect(ghosts.runs.size() == 4 && ghosts.won == 1 && ghosts.width == 1000 && ghosts.picture.empty(), "the ghost runs were misread, or a picture outside the folder was taken");
    expect(ghosts.spots.size() == 1 && ghosts.spots[0].count == 2 && ghosts.spots[0].why == "fell" && std::abs(ghosts.median_seconds - 7) < 1e-9, "the drop spot or the median is wrong");

    // The style lock: a palette, a grid; a picture's colours on it (transparent ones aside) and its size in whole cells.
    expect(!read_style_lock(game).known, "a style lock was read where there is none");
    { std::ofstream out(style_lock_file(game)); out << "{\"palette\": [{\"name\": \"night\", \"hex\": \"#0A141C\"}, \"#7FD1A2\", \"nonsense\"], \"grid\": 2, \"light\": \"top left\"}"; }
    const auto lock = read_style_lock(game);
    expect(lock.known && lock.palette.size() == 2 && lock.palette[1].g == 0xD1 && lock.grid == 2 && lock.light == "top left", "the style lock was misread");
    const std::uint8_t on[] = {10, 20, 28, 255, 130, 207, 160, 255, 0, 0, 0, 0, 10, 20, 28, 255};      // night, mint (near), clear, night
    const std::uint8_t off[] = {10, 20, 28, 255, 255, 0, 0, 255, 0, 0, 255, 200};                      // night, red, blue
    expect(check_style(lock, on, 2, 2).passes(), "a picture on the palette and the grid failed");
    const auto verdict = check_style(lock, off, 3, 1);
    expect(verdict.off_colours == 2 && verdict.off_grid && verdict.words(3, 1, 2) == "2 colours off the palette · 3×1 is off the 2 grid", "a picture off the lock passed, or was said oddly");
    fs::create_directories(game / "assets" / "sprites");
    { std::ofstream out(game / "assets" / "sprites" / "a.png"); out << "x"; }
    { std::ofstream out(game / "assets" / "notes.txt"); out << "x"; }
    expect(style_assets(game).size() == 1, "the pictures held to the lock are not the PNGs under assets/");

    // Balance sims: series, the stretches marked, an axis from zero.
    fs::create_directories(game / "notes" / "balance");
    { std::ofstream out(game / "notes" / "balance" / "gold.json"); out << "{\"title\": \"Gold\", \"x\": \"minutes\", \"series\": [{\"name\": \"careful\", \"points\": [[0, 5], [10, 50], [\"x\", 1]]}], \"marks\": [{\"from\": 6, \"to\": 3, \"label\": \"stuck\"}]}"; }
    { std::ofstream out(game / "notes" / "balance" / "broken.json"); out << "{\"title\": \"No series\"}"; }
    const auto sims = read_balance_sims(game);
    expect(sims.size() == 1 && sims[0].series[0].points.size() == 2 && sims[0].min_y == 0 && sims[0].max_x == 10 && sims[0].marks[0].from == 3, "the balance sims were misread");
    expect(find_studio_command("lock") && find_studio_command("trailer") && studio_role("trailer-editor"), "/lock, /trailer or the trailer editor is missing");

    // Nebula's steps: the choices are told to the Captain and seed tuning.json and the style lock.
    StudioChoices calm, tense;
    calm.feeling = 0.0f, calm.difficulty = 0.0f;
    tense.feeling = 1.0f, tense.difficulty = 1.0f, tense.look = 0, tense.palette = 3, tense.crew = {"level-designer"}, tense.own_verb = "rewind time";
    const auto soft = studio_feel_values(calm), hard = studio_feel_values(tense);
    expect(soft[1].value < hard[1].value && soft[2].value > hard[2].value, "a tense, demanding feel did not fall heavier or forgive less");
    const auto told = studio_choices_prompt(tense);
    expect(told.find("rewind time") != std::string::npos && told.find("level-designer") != std::string::npos && told.find("Tense") != std::string::npos && told.find("Ink") != std::string::npos,
           "the Captain was not told what was chosen");
    ProjectAsk asked{"A game", "", nullptr, "", "game", {}, {}, {}};
    asked.studio = &tense;
    // Written in Blood: the Captain is told, the folder gets a start that plays, and that start is known again as a game.
    {
        expect(told.find("BLOOD") == std::string::npos && !studio_in_blood(tense), "a game nobody asked to be in Blood was planned in it");
        auto blood = tense;
        blood.engine = kStudioEngineBlood;
        const auto said = studio_choices_prompt(blood);
        expect(said.find("IT IS WRITTEN IN BLOOD") != std::string::npos && said.find(kStudioBloodRun) != std::string::npos && said.find("game.blood") != std::string::npos, "the Captain was not told the game is in Blood");
        expect(studio_open_questions().back().answers[kStudioEngineBlood].second == std::string("Blood"), "Blood is not among what a game can be written in");
        ProjectPlan plan;
        plan.kind = "build", plan.game = true, plan.name = "paddle", plan.headline = "Paddle", plan.stack = kStudioBloodStack, plan.run = kStudioBloodRun, plan.chosen = blood;
        plan.tasks = {{"Sketch", "It plays", "Write the game"}, {"Feel", "It feels good", "Tune it"}};
        const auto made = root / "in-blood";
        project_make(made, "A paddle and a ball", plan, {}, {});
        for (const char* file : {"package.blood", "frame.blood", "game.blood", "web/index.html", "play.sh", "tuning.json"}) expect(fs::is_regular_file(made / file), (std::string("a game in Blood began without ") + file).c_str());
        // What was learnt of Blood's browser build comes with it, as a skill the crew reads.
        expect(fs::is_regular_file(made / ".stellar" / "skills" / "blood" / "SKILL.md") && std::string(blood_skill_text()).find("v.image` compiles and draws nothing") != std::string::npos &&
               std::string(blood_skill_text()).find("256 strokes") != std::string::npos, "a game in Blood began without the blood skill");
        const auto found = detect_game(made);
        expect(found.engine == "Blood" && found.stack == "Blood, WebAssembly" && found.sign == "package.blood" && found.run == kStudioBloodRun, ("a game in Blood was read as " + found.stack).c_str());
        const auto tool = root / "blood-tool";
        fs::create_directories(tool);
        write_file(tool / "package.blood", "Package {\n    name: \"grep\"\n    entry: \"grep.main\"\n    deps: [Dep { name: \"regex\", source: .Blood }]\n}\n");
        expect(!detect_game(tool).known(), "a Blood program that draws nothing was read as a game");
        tense.engine = -1;
        plan.chosen = tense;
        project_make(root / "not-in-blood", "A paddle and a ball", plan, {}, {});
        expect(!fs::exists(root / "not-in-blood" / "package.blood"), "a game that is not in Blood got Blood's start");
    }
    expect(project_prompt(asked).find("WHAT THE PERSON CHOSE") != std::string::npos, "the steps did not reach the prompt");
    const auto made = game.parent_path() / "chosen";
    auto chosen = settled;
    chosen.chosen = tense;
    project_make(made, "A game", chosen, {}, {});
    const auto lock_made = read_style_lock(made);
    const auto dial = read_tuning(made / "tuning.json");
    expect(lock_made.known && lock_made.grid == 16 && lock_made.palette.size() == 5 && dial.size() == soft.size() && dial[0].name == "jump_velocity", "the chosen feel and look were not written");

    // The sentence is read: its genre, verb and scope come chosen, and the feel follows the kind of game.
    const auto name_of = [](const StudioRead& read) { return read.genre >= 0 ? std::string(studio_genres()[static_cast<size_t>(read.genre)].name) : std::string(); };
    const auto waifu = studio_read("We want to create a waifu simulator game");
    expect(name_of(waifu).rfind("Visual novel", 0) == 0 && std::string(studio_verbs()[static_cast<size_t>(waifu.verb)].name) == "Talk" && waifu.scope == 1 && waifu.why.find("waifu") != std::string::npos,
           ("a waifu simulator was read as " + name_of(waifu)).c_str());
    expect(name_of(studio_read("Un MMO de fantasía con dragones")) == "RPG" && studio_read("Un MMO de fantasía con dragones").scope == 3, "an MMO was not read as an online RPG");
    expect(name_of(studio_read("a kart racing game")) == "Racing" && name_of(studio_read("un juego de cartas tipo deckbuilder")) == "Card game", "racing or cards were missed");
    const auto jam = studio_read("a tiny puzzle for a jam");
    expect(name_of(jam) == "Puzzle" && jam.scope == 0, "a jam's puzzle was missed");
    expect(studio_read("something nobody has made").genre == -1, "a sentence with no genre was given one");
    // A game that is already there: its engine's own file says so, at the top or one folder down.
    {
        const auto base = fs::temp_directory_path() / ("stellar-import-" + std::to_string(::getpid()));
        fs::remove_all(base);
        const auto godot = base / "farm_prototype";
        fs::create_directories(godot / ".git" / "info");
        write_file(godot / "project.godot", "config_version=5\n[application]\nconfig/name=\"Farm Prototype\"\n");
        write_file(godot / "README.md", "# Farm\n\nGrow crops and sell them before winter.\n\nMore.\n");
        const auto found = detect_game(godot);
        expect(found.engine == "Godot" && found.stack == "Godot 4, GDScript" && found.name == "Farm Prototype" && found.sign == "project.godot" && found.run.empty(), ("a Godot game was read as " + found.stack).c_str());
        const auto web = base / "site";
        fs::create_directories(web / "client");
        write_file(web / "client" / "package.json", R"({"name":"dig","scripts":{"dev":"vite"},"dependencies":{"phaser":"^3.80"},"devDependencies":{"typescript":"^5","vite":"^5"}})");
        const auto phaser = detect_game(web);
        expect(phaser.engine == "Phaser" && phaser.stack == "Phaser, TypeScript, Vite" && phaser.sign == "client/package.json" && phaser.run == "cd client && npm run dev", ("a Phaser game one folder down was read as " + phaser.stack + " / " + phaser.run).c_str());
        const auto unity = base / "u";
        fs::create_directories(unity / "Assets");
        write_file(unity / "ProjectSettings" / "ProjectVersion.txt", "m_EditorVersion: 2022.3.14f1\n");
        expect(detect_game(unity).stack == "Unity 2022.3, C#", "a Unity project was missed");
        const auto plain = base / "plain";
        fs::create_directories(plain);
        write_file(plain / "package.json", R"({"name":"shop","dependencies":{"react":"^18","three":"^0.160"}})");
        write_file(plain / "requirements.txt", "flask\npygments\n");
        expect(!detect_game(plain).known(), "a web shop was read as a game");
        // A browser game that carries its engine with it: the page and the game's own words say so, in any language.
        const auto huerta = base / "huerta";
        fs::create_directories(huerta);
        write_file(huerta / "package.json", R"({"name":"huerta-nueva","description":"Juego de granja y crafteo en 3D","scripts":{"test":"node --test","servir":"npx serve ."},"devDependencies":{"@gltf-transform/cli":"^4"}})");
        write_file(huerta / "README.md", "# Huerta Nueva\n\nJuego de granja en 3D (three.js).\n");
        write_file(huerta / "index.html", "<script type=\"importmap\">{ \"imports\": { \"three\": \"./js/vendor/three.module.js\" } }</script><canvas id=\"lienzo\"></canvas>");
        const auto farm = detect_game(huerta);
        expect(farm.engine == "three.js" && farm.stack == "three.js, JavaScript" && farm.name == "Huerta Nueva" && farm.sign == "index.html" && farm.run == "npm run servir", ("a three.js farm game was read as " + farm.stack + " / " + farm.name + " / " + farm.run).c_str());
        const auto chart = base / "chart";
        fs::create_directories(chart);
        write_file(chart / "index.html", "<title>Sales</title><canvas id=\"plot\"></canvas>");
        write_file(chart / "README.md", "# Sales dashboard\n\nCharts of the quarter.\n");
        expect(!detect_game(chart).known(), "a page with a chart was read as a game");
        const auto words_only = base / "words";
        fs::create_directories(words_only);
        write_file(words_only / "README.md", "# Notes\n\nA game design diary.\n");
        expect(!detect_game(words_only).known(), "a readme that mentions a game was read as a game");
        // Brought in: it is a game in Nebula, its crew is there, its own files are as they were, and git does not see what was written.
        const auto before = read_file(godot / "project.godot");
        const auto wrote = import_game(godot, found);
        ProjectStore store(godot);
        store.load();
        expect(store.game && store.name == "Farm Prototype" && store.stack == "Godot 4, GDScript" && store.entered && store.idea == "Grow crops and sell them before winter.", ("the imported game's store is wrong: " + store.idea).c_str());
        expect(fs::is_regular_file(godot / "notes" / "studio-bible.md") && read_file(godot / "project.godot") == before && !wrote.empty(), "the import did not write the Bible, or touched the game");
        const auto exclude = read_file(godot / ".git" / "info" / "exclude");
        expect(exclude.find("\n.stellar/\n") != std::string::npos && exclude.find("notes/studio-bible.md") != std::string::npos, "what the import wrote is not kept out of git");
        bool again = false;
        try { import_game(godot, found); } catch (const std::exception&) { again = true; }
        expect(again && import_first_prompt(found).find("Change none") != std::string::npos, "a game was imported twice, or its first job may change it");
        fs::remove_all(base);
    }
    // A clone's progress, from what git has written.
    {
        const auto at = clone_progress("Cloning into 'x'...\nremote: Enumerating objects: 1995, done.\rremote: Counting objects: 100% (200/200), done.\nReceiving objects:  62% (1240/1995), 18.40 MiB | 2.10 MiB/s\r");
        expect(at.stage == 1 && at.percent == 62 && at.detail == "1,240 of 1,995 objects · 18.40 MiB · 2.10 MiB/s" && at.whole > 0.4f && at.whole < 0.6f, ("a clone's progress was read as " + at.detail).c_str());
        const auto done = clone_progress("Receiving objects: 100% (1995/1995), 30 MiB | 2 MiB/s, done.\nResolving deltas: 100% (1795/1795), done.\n");
        expect(done.stage == 2 && done.percent == 100 && clone_progress("").stage == 0 && clone_progress("").percent == -1, "a clone's later stage was missed");
    }
    // A game named as a reference says a kind: it is a game, its genre is read, and the Captain is told to copy nothing.
    const auto shooter = studio_understand("i want to create a counter strike");
    expect(space_kind_of("i want to create a counter strike") == "game" && shooter.genre_pick.id == "shooter" && shooter.subgenre.id == "fps" && shooter.players.id == "pvp" && shooter.reference == "counter strike",
           ("a named shooter was read as " + shooter.genre_pick.id + " / " + shooter.subgenre.id).c_str());
    expect(shooter.summary().find("copy nothing") != std::string::npos && !shooter.rules.empty(), "the Captain is not told a named game is only a reference");
    expect(studio_understand("algo tipo mario kart").subgenre.id == "kart" && studio_understand("un juego como mario").genre_pick.id == "platformer", "mario kart and mario were not told apart");
    expect(space_kind_of("quiero hacer un tetris") == "game" && space_kind_of("something like pac-man") == "game" && studio_understand("something like pac-man").genre == -1, "a classic was not read as a game");
    // (a name that is also an ordinary word needs the sentence to say game, or to lead into it)
    expect(space_kind_of("A customer portal for my shop") != "game" && space_kind_of("Mario needs a page for his bakery") != "game" && space_kind_of("a tool written in rust") != "game", "an ordinary word was read as a game");
    expect(space_kind_of("something like doom") == "game" && studio_understand("a game like portal").subgenre.id == "physics-puzzle", "a loose name with its cue was missed");
    const auto order = studio_genre_order(waifu);
    expect(order.front() == waifu.genre && studio_genres()[static_cast<size_t>(order.back())].name == std::string("Your own") && order.size() == studio_genres().size(), "the genres are not ordered by the read");
    for (const auto& genre : studio_genres()) for (const int verb : genre.verbs) expect(verb >= 0 && verb < static_cast<int>(studio_verbs().size()), (std::string("a verb of ") + genre.name + " does not exist").c_str());
    StudioChoices story;
    story.genre = waifu.genre;
    expect(studio_feel_values(story).front().name == "text_speed" && read_tuning_text(studio_tuning_json(story)).find("jump") == std::string::npos, "a story's feel still tunes a jump");

    // Understanding: every dimension, the rules, and the taxonomy pointing only at what exists.
    {
        const auto taxonomy = nlohmann::json::parse(stellar::kNebulaTaxonomy);
        std::set<std::string> genre_ids, sub_ids;
        for (const auto& genre : taxonomy["genres"]) {
            genre_ids.insert(genre["id"].get<std::string>());
            const int studio = genre["studio"].get<int>();
            expect(studio >= 0 && studio < static_cast<int>(studio_genres().size()), "a genre of the taxonomy has no studio genre");
            for (const auto& sub : genre["subgenres"]) expect(sub_ids.insert(sub["id"].get<std::string>()).second, "a subgenre id is used twice");
        }
        for (const auto& mechanic : taxonomy["mechanics"]) for (const auto& [id, weight] : mechanic["implies"].items())
            expect(genre_ids.count(id) || sub_ids.count(id), ("a mechanic implies a genre that is not there: " + id).c_str());
        for (const auto& rule : taxonomy["rules"]) {
            const auto& then = rule["then"];
            if (then.contains("genre")) expect(genre_ids.count(then["genre"].get<std::string>()) > 0, "a rule names a genre that is not there");
            if (then.contains("subgenre")) expect(sub_ids.count(then["subgenre"].get<std::string>()) > 0, "a rule names a subgenre that is not there");
        }
    }
    const auto dating = studio_understand("We want to create a waifu simulator game");
    expect(dating.subgenre.id == "dating-sim" && dating.theme.id == "anime" && dating.tone.id == "romantic" && !dating.rules.empty() && dating.confidence > 0.7 &&
           !dating.mechanics.empty() && dating.mechanics.front().id == "affection", ("a waifu simulator was understood as " + dating.summary()).c_str());
    const auto haunted = studio_understand("quiero un juego de terror en primera persona en una casa embrujada");
    expect(haunted.genre_pick.id == "horror" && haunted.theme.id == "horror-theme" && haunted.perspective.id == "first", ("Spanish horror was understood as " + haunted.summary()).c_str());
    const auto rome = studio_understand("un juego de estrategia por turnos en el imperio romano para jugar con amigos online");
    expect(rome.genre_pick.id == "strategy" && rome.players.id == "online-coop" && rome.scope != 3 && rome.theme.id == "historical", ("friends online were taken for an MMO: " + rome.summary()).c_str());
    expect(studio_understand("Un MMO de fantasía con dragones y gremios").scope == 3 && studio_understand("a cozy farming game for my phone").subgenre.id == "farming-sim" &&
           studio_understand("a cozy farming game for my phone").platform.id == "mobile", "an MMO or a farming game on phones was missed");
    expect(studio_understand("a racing game").open.size() >= 3 && studio_understand("").genre == -1, "what is open was not said, or nothing was understood as something");

    // Playtests: each one kept once, and read against the one before in plain words.
    {
        const auto root = std::filesystem::temp_directory_path() / ("stellar-playtests-" + std::to_string(::getpid()));
        std::filesystem::remove_all(root);
        const auto tries = root / "notes" / "playtests" / "runs.jsonl";
        const auto write_tries = [&](int stuck) {
            std::string text = "{\"run\":1,\"strategy\":\"walker\",\"end\":\"won\",\"points\":[[0,0,0],[1,900,100]]}\n";
            for (int i = 0; i < stuck; ++i) text += "{\"run\":" + std::to_string(i + 2) + ",\"strategy\":\"idle\",\"end\":\"time\",\"points\":[[0,0,0],[300,100,90]]}\n";
            stellar::write_file(tries, text);
        };
        write_tries(6);
        auto history = stellar::keep_playtest(root);
        expect(history.size() == 1 && stellar::keep_playtest(root).size() == 1, "a playtest was kept twice, or not at all");
        auto first = stellar::read_ghost_runs(root);
        auto verdict = stellar::playtest_verdict(first, nullptr, 1, history.back().when, 0);
        expect(verdict.problems.size() == 1 && verdict.problems[0].spot.count == 6 && verdict.headline == "1 problem found" &&
               verdict.problems[0].words.find("6 of 7 plays ran out of time here") == 0, ("a first playtest was not said plainly: " + verdict.headline).c_str());
        write_tries(2);
        history = stellar::keep_playtest(root);
        const auto before = stellar::read_ghost_runs(root, history[0].file);
        verdict = stellar::playtest_verdict(stellar::read_ghost_runs(root), &before, 2, history.back().when, 1);
        expect(history.size() == 2 && verdict.compared && verdict.problems.size() == 1 && verdict.problems[0].before == 6 && verdict.tone == 1 &&
               verdict.headline == "1 problem, 1 better", ("a second playtest was not compared with the first: " + verdict.headline).c_str());
        std::filesystem::remove_all(root);
    }

    expect(stellar::project_home({stellar::SessionStore::normalize(stellar::SessionStore::start_place())}) == std::filesystem::path(std::getenv("HOME")), "a first project would go into Stellar's own folder");
    // The person directs: the look chosen from pictures, the crew's questions, the next move, the photograph.
    {
        using namespace stellar;
        const auto root = fs::temp_directory_path() / ("stellar-direction-" + std::to_string(::getpid()));
        fs::remove_all(root);
        write_file(root / "notes" / "look" / "a.png", "x");
        write_file(root / "notes" / "look" / "b.png", "x");
        write_file(root / "notes" / "studio-bible.md", "# Studio Bible\n\n## The style lock\n\n(The art director writes it here)\n\n## The core loop\n\nrun\n");
        write_file(root / "style-lock.json", R"({"palette":[{"name":"night","hex":"#0C1626"}],"mood":true,"grid":16})");
        expect(read_style_lock(root).mood && read_look_board(root).options.empty(), "a game without pictures has a board");
        write_file(look_board_file(root), R"({"scene":"The farm","options":[{"id":"a","name":"Lantern","picture":"a.png","palette":[{"name":"grass","hex":"#3e6b52"},{"name":"bad","hex":"red"}],"light":"moon"},
            {"id":"b","name":"Noon","picture":"../look/b.png","recommended":true},{"id":"c","name":"Lost","picture":"none.png"},{"id":"a","name":"Twice","picture":"a.png"}]})");
        auto board = read_look_board(root);
        expect(board.waits() && board.options.size() == 2 && board.options[0].palette.size() == 1 && board.options[0].palette[0].second == "#3E6B52" && board.options[1].recommended, "the directions were not read");
        StudioState state;
        state.builds = 2, state.starts = true;
        expect(studio_next_move(state).prompt == "/look directions", "a game with no look is not offered one");
        state.board = board;
        expect(studio_next_move(state).kind == NextMove::Kind::ChooseLook, "the pictures do not come first");
        write_file(root / "notes" / "look" / "review.json", R"({"verdict":"there"})");
        choose_look(root, "a");
        const auto lock = read_style_lock(root);
        board = read_look_board(root);
        expect(!board.waits() && board.pick()->name == "Lantern" && !lock.mood && lock.grid == 16 && lock.light == "moon" && lock.palette[0].name == "grass", "the chosen look is not the lock");
        expect(read_look_review(root).verdict == LookVerdict::None, "an older verdict outlived the choice");
        const auto bible = read_file(root / "notes" / "studio-bible.md");
        expect(bible.find("**Lantern**") != std::string::npos && bible.find("writes it here") == std::string::npos && bible.find("## The core loop\n\nrun") != std::string::npos, "the Bible does not say the look");
        state.board = board;
        expect(studio_next_move(state).prompt == "/look build", "the chosen look is not built next");
        write_file(root / "notes" / "look" / "review.json", R"({"verdict":"there","gaps":["one","two","three","four"]})");
        state.review = read_look_review(root);
        expect(state.review.gaps.size() == 3 && studio_next_move(state).prompt == "/playtest", "a game that looks right is not playtested next");
        // What Stellar saw goes over what the agent said.
        state.photographed = true, state.scene.flat = 0.8f;
        expect(studio_next_move(state).prompt == "/look improve", "a flat screen passed for finished");

        std::vector<std::uint8_t> pixels(160 * 90 * 4, 0);
        const auto paint = [&](int x0, int y0, int x1, int y1, int shade) { for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) { auto* p = &pixels[(y * 160 + x) * 4]; p[0] = shade, p[1] = shade / 2 + 20, p[2] = 60, p[3] = 255; } };
        expect(measure_scene(pixels.data(), 160, 90).blank, "a black screen was judged");
        paint(0, 20, 160, 70, 40);
        paint(10, 30, 30, 50, 200);
        const auto flat = measure_scene(pixels.data(), 160, 90);
        expect(flat.empty() && flat.flat > 0.9f && !flat.blank, "the bars round the game were counted, or a flat ground passed");
        for (int x = 0; x < 160; ++x) paint(x, 20, x + 1, 70, 20 + x);
        expect(!measure_scene(pixels.data(), 160, 90).empty(), "a shaded ground was called flat");

        write_file(decisions_file(root), R"({"decisions":[{"id":"seeds","question":"Should seeds run out?","options":[{"label":"Yes","current":true},{"label":"No","effect":"Only the clock"}]},{"question":"One option?","options":["a"]},{"question":"Longer day?","options":["Yes","No"]}]})");
        auto decisions = read_decisions(root);
        bool changes = false;
        expect(decisions.size() == 2 && decisions[0].open() && decisions[1].id == "Longer day?" && decisions_prompt(decisions, changes).empty(), "the crew's questions were not read");
        answer_decision(root, "seeds", "Yes");
        decisions = read_decisions(root);
        expect(!decisions[0].open() && !decisions_prompt(decisions, changes).empty() && !changes, "keeping the game as it is asked for a run");
        answer_decision(root, "Longer day?", "No");
        decisions = read_decisions(root);
        expect(decisions_prompt(decisions, changes).find("Longer day? → No") != std::string::npos && changes, "an answer is not told");
        decisions_were_sent(root);
        expect(decisions_prompt(read_decisions(root), changes).empty() && !changes, "an answer was told twice");

        // The feel dial: sections too, and no slider for a number the game never reads.
        write_file(root / "tuning.json", R"({"speed":{"value":2,"min":0,"max":9},"unused":3,"feel":{"squash_s":{"value":0.1,"min":0,"max":1}}})");
        write_file(root / "scripts" / "main.gd", "var a = t(\"speed\") + feel(\"squash_s\") # unused_too\n");
        auto dial = read_tuning(root / "tuning.json");
        expect(dial.size() == 3 && dial[2].name == "feel.squash_s" && unused_tuning(root, dial) == std::vector<std::string>{"unused"}, "the dial's sections or its dead numbers were missed");
        write_tuning(root / "tuning.json", "feel.squash_s", 0.5);
        dial = read_tuning(root / "tuning.json");
        expect(dial[2].value == 0.5 && dial[0].value == 2, "a section's number was not written");
        expect(look_command_prompt("build").find("chose") != std::string::npos && look_command_prompt("").find("three") != std::string::npos && studio_guide().find("decisions.json") != std::string::npos &&
               studio_guide().find("\"options\"") != std::string::npos, "/look or the guide does not say how the person decides");
        fs::remove_all(root);
    }

    // A game's own skills: written once, attached to the crew member who uses them, an edit kept.
    {
        const auto root = std::filesystem::temp_directory_path() / ("stellar-studio-skills-" + std::to_string(::getpid()));
        std::filesystem::remove_all(root);
        const auto agents = root / ".stellar" / "agents";
        stellar::write_file(agents / "asset-smith.md", "---\nname: asset-smith\ndescription: Sprites\n---\n\nDraw.\n");
        const auto wrote = stellar::install_studio_skills(root, agents);
        expect(wrote.size() == 3 && std::filesystem::is_regular_file(root / ".stellar" / "skills" / "look" / "SKILL.md") && std::filesystem::is_regular_file(root / ".stellar" / "skills" / "sprite" / "SKILL.md") &&
               std::filesystem::is_regular_file(root / ".stellar" / "skills" / "score" / "SKILL.md"), "a game's skills were not written");
        const auto attached = stellar::attached_skills(stellar::read_file(agents / "asset-smith.md"));
        expect(attached.size() == 1 && attached[0] == "sprite", "the sprite skill was not attached to the asset smith");
        stellar::write_file(root / ".stellar" / "skills" / "sprite" / "SKILL.md", "---\nname: sprite\ndescription: Ours\n---\nOur style.\n");
        expect(stellar::install_studio_skills(root, agents).empty() && stellar::read_file(root / ".stellar" / "skills" / "sprite" / "SKILL.md").find("Our style") != std::string::npos &&
               stellar::attached_skills(stellar::read_file(agents / "asset-smith.md")).size() == 1, "installing again wrote over an edit or attached twice");
        std::filesystem::remove_all(root);
    }

    // Scope: a large game brings departments, a production plan and the schema of its content.
    expect(studio_scope_crew(0, {}).size() == 3 && studio_departments(1).empty(), "a small game grew a studio");
    const auto rpg_crew = studio_scope_crew(2, {}), online_crew = studio_scope_crew(3, {});
    expect(std::find(rpg_crew.begin(), rpg_crew.end(), "quest-designer") != rpg_crew.end() && std::find(rpg_crew.begin(), rpg_crew.end(), "producer") != rpg_crew.end() &&
           std::find(rpg_crew.begin(), rpg_crew.end(), "network-engineer") == rpg_crew.end() && std::find(online_crew.begin(), online_crew.end(), "network-engineer") != online_crew.end(),
           "the scopes' crews are wrong");
    for (const auto& name : online_crew) expect(studio_role(name) != nullptr, ("no role for " + name).c_str());
    StudioChoices big;
    big.scope = 3;
    expect(studio_choices_prompt(big).find("THIS IS A LARGE GAME") != std::string::npos && studio_choices_prompt(tense).find("THIS IS A LARGE GAME") == std::string::npos, "the Captain was not told the game is large");
    expect(studio_production_text("x", 3).find("Live") != std::string::npos && studio_production_text("x", 2).find("Live") == std::string::npos, "the phases do not follow the scope");
    auto large = settled;
    large.chosen = big;
    const auto world = game.parent_path() / "world";
    project_make(world, "An online world", large, {}, {});
    expect(fs::is_regular_file(world / "notes" / "production.md") && fs::is_regular_file(world / "data" / "README.md") &&
           fs::is_regular_file(Workspace(world).agents_root() / "network-engineer.md"), "a large game did not begin with its plan, its schema and its studio");
    const auto empty = validate_content(world);
    expect(empty.known && empty.findings.empty() && empty.items == 0, "empty tables are not a clean start");

    // Content: references, reachability, level bands, the power curve.
    {
        std::ofstream(world / "data" / "zones.json") << R"([{"id": "marsh", "levels": [1, 8]}, {"id": "hills", "levels": [8, 14]}])";
        std::ofstream(world / "data" / "quests.json") << R"([
            {"id": "arrive", "zone": "marsh", "giver": "Ferrin", "level": 2, "rewards": ["IT-1"]},
            {"id": "bell", "zone": "hills", "giver": "Ava", "level": 30, "requires": ["arrive"], "rewards": ["IT-9"]},
            {"id": "shrine", "zone": "hills", "giver": "Ava", "level": 10},
            {"id": "loop-a", "zone": "hills", "giver": "Ava", "level": 10, "requires": ["loop-b"]},
            {"id": "loop-b", "zone": "hills", "giver": "Ava", "level": 10, "requires": ["loop-a"]},
            {"id": "ghost", "zone": "moon", "giver": "", "requires": ["nothing"]}])";
        std::ofstream(world / "data" / "items.json") << R"([
            {"id": "IT-1", "rarity": "common", "power": 10},
            {"id": "IT-2", "rarity": "epic", "power": 8, "sources": ["zone:marsh"]},
            {"id": "IT-3", "rarity": "rare", "power": 12},
            {"id": "IT-3", "rarity": "shiny", "sources": ["quest:nope"]}])";
    }
    const auto report = validate_content(world);
    const auto has = [&](const std::string& id, const std::string& words) {
        return std::any_of(report.findings.begin(), report.findings.end(), [&](const ContentFinding& one) { return one.id == id && one.words.find(words) != std::string::npos; });
    };
    expect(report.zones == 2 && report.quests == 6 && report.items == 3, "the tables were miscounted");
    expect(has("bell", "outside its zone's band") && has("bell", "IT-9") && has("shrine", "unreachable") && has("loop-a", "unreachable") && has("ghost", "moon") && has("ghost", "nothing") && has("ghost", "no giver"),
           "a quest problem was missed");
    expect(has("IT-3", "used twice") && has("IT-3", "drops from nowhere") && has("IT-3", "nope") && has("IT-3", "shiny") && has("", "the curve does not rise") && !has("IT-1", "nowhere") && !has("arrive", "unreachable"),
           "an item problem was missed, or a good one flagged");
    expect(report.findings.front().level == 2, "problems do not come first");
}

} // namespace

int main() {
    const auto root = fs::temp_directory_path() / ("stellar-new-project-" + std::to_string(getpid()));
    fs::create_directories(root);
    int result = 0;
    try {
        read_tests();
        name_tests(root);
        make_tests(root);
        stack_tests(root);
        space_tests(root);
        command_tests(root);
        studio_tests(root);
        std::cout << "All new project tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    fs::remove_all(root);
    return result;
}
