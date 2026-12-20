// A story as text (core/story): reading and writing a scene, the characters, the branch map, the checks, the pack.
#include "story.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unistd.h>

namespace {

using namespace stellar;
namespace fs = std::filesystem;

void expect(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

const char* kFerry =
    "# The ferry at dusk\n"
    "scene ferry\n"
    "start\n"
    "Oro: You are late.\n"
    ": The water is black.\n"
    "? Pay him\n"
    "  -> ferry-paid\n"
    "? Refuse\n"
    "  Oro: Then swim.\n"
    "  -> shore\n"
    "-> shore\n";

const char* kPaid =
    "# Paid\n"
    "Oro: Sit down.\n"
    "-> shore\n";

const char* kShore =
    "# The far shore\n"
    ": Sand, at last.\n"
    "-> end\n";

Story story_of(const std::vector<std::pair<std::string, std::string>>& scenes) {
    Story story;
    for (const auto& [name, text] : scenes) story.scenes.push_back(parse_story(text, name));
    story.characters = {{"Oro", "The fare", "short, no questions", "oro"}};
    return story;
}

Story whole() { return story_of({{"ferry", kFerry}, {"ferry-paid", kPaid}, {"shore", kShore}}); }

StoryCheck check(const std::vector<StoryCheck>& all, const std::string& id) {
    for (const auto& one : all) if (one.id == id) return one;
    throw std::runtime_error("no check " + id);
}

void write(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

struct Folder {
    fs::path root = fs::temp_directory_path() / ("stellar-story-tests-" + std::to_string(getpid()));
    Folder() { fs::remove_all(root); fs::create_directories(root); }
    ~Folder() { std::error_code error; fs::remove_all(root, error); }
};

void format_tests() {
    const auto scene = parse_story(kFerry, "the-ferry");
    expect(scene.problems.empty(), "the ferry reads: " + (scene.problems.empty() ? std::string() : scene.problems.front()));
    expect(scene.id == "ferry" && scene.id_said && scene.title == "The ferry at dusk" && scene.start, "its id, title and start");
    expect(scene.beats.size() == 4 && scene.next == "shore", "four beats and a fall-through");
    expect(scene.beats[0].kind == StoryBeatKind::Line && scene.beats[0].line.speaker == "Oro" && scene.beats[0].line.words == "You are late.", "a line: who and what");
    expect(scene.beats[0].at == 4 && scene.beats[2].at == 6, "beats know their line of the file");
    expect(scene.beats[1].line.speaker.empty() && scene.beats[1].line.words == "The water is black.", "narration has no speaker");
    expect(scene.beats[2].kind == StoryBeatKind::Choice && scene.beats[2].choice.label == "Pay him" && scene.beats[2].choice.leads == "ferry-paid", "a choice and where it leads");
    expect(scene.beats[3].choice.lines.size() == 1 && scene.beats[3].choice.lines[0].words == "Then swim." && scene.beats[3].choice.leads == "shore", "a choice with lines");
    expect(scene.line_count() == 3 && scene.choice_count() == 2, "three lines, two choices");
    expect(story_word_count(scene) == 3 + 4 + 2 + 1 + 2, "twelve words: lines and choices, not names");

    const auto text = story_text(scene);
    const auto again = parse_story(text, "the-ferry");
    expect(story_text(again) == text, "the text round trips");
    expect(again.beats.size() == 4 && again.next == "shore" && again.start && again.id == "ferry" && again.problems.empty(), "and says the same");
    expect(text.find("? Refuse\n  Oro: Then swim.\n  -> shore\n") != std::string::npos && text.find("\n: The water is black.\n") != std::string::npos, "as the format writes it");

    const auto plain = parse_story(kPaid, "ferry-paid");
    expect(plain.id == "ferry-paid" && !plain.id_said && !plain.start, "the id defaults to the file's stem");
    expect(story_text(plain).find("scene ") == std::string::npos, "and is not written when the file did not say it");
    expect(parse_story("Oro: Hi.\n-> end\n", "hello").title == "hello", "the title defaults to the id");

    const auto colon = parse_story("Oro: Listen: the tide turns.\n-> end\n", "a");
    expect(colon.beats[0].line.words == "Listen: the tide turns.", "only the first colon parts speaker and words");

    const auto bad = parse_story("# Bad\nwhat is this\nOro:\n  -> nowhere\n->\n", "bad");
    expect(bad.problems.size() == 4, "four problems, got " + std::to_string(bad.problems.size()));
    expect(bad.problems[0].rfind("line 2:", 0) == 0 && bad.problems[1].rfind("line 3:", 0) == 0, "each with its line");

    const auto fresh = parse_story(new_story_text("The far shore"), "x");
    expect(fresh.problems.empty() && fresh.id == "the-far-shore" && fresh.title == "The far shore" && fresh.next == "end" && fresh.beats.size() == 1, "a new scene reads");
}

void file_tests() {
    Folder folder;
    const auto& root = folder.root;
    expect(story_folder(root) == root / "story" && story_files(root).empty(), "story/ when there is none");
    expect(story_file_name(root, "The Ferry, at dusk!") == "the-ferry-at-dusk", "a title becomes a file name");
    expect(story_file_name(root, "End") == "the-end", "never end");
    write(root / "story" / "ferry.story", kFerry);
    write(root / "story" / "ferry-paid.story", kPaid);
    write(root / "story" / "shore.story", kShore);
    write(root / "story" / "notes.txt", "not a scene");
    expect(story_files(root).size() == 3, "three scenes, by name");
    expect(story_file_name(root, "Ferry") == "ferry-2", "a second of the same name gets -2");
    expect(read_story(root / "story" / "shore.story").id == "shore", "a file reads");
    expect(!read_story(root / "story" / "missing.story").problems.empty(), "a missing file says so");

    std::string problem;
    expect(read_characters(root, &problem).empty() && problem.empty(), "no sheets is not a problem");
    const std::vector<StoryCharacter> sheets = {{"Oro", "The fare", "short, never says please", "oro"}, {"Mira", "To cross", "formal", ""}};
    write(root / "story" / "characters.json", characters_json(sheets));
    const auto read = read_characters(root, &problem);
    expect(problem.empty() && read.size() == 2 && read[0].name == "Oro" && read[0].speaks == "short, never says please" && read[1].wants == "To cross" && read[0].sprite == "oro", "the sheets round trip");

    auto story = read_whole_story(root);
    expect(story.scenes.size() == 3 && story.characters.size() == 2 && story.start() && story.start()->id == "ferry", "the whole story reads");
    expect(story.character("oro") && !story.character("nobody") && story.scene("shore"), "characters whatever their case");
    expect(story_checks_failing(check_story(story, 10)) == 0, "and passes its checks");

    expect(story_export_stale(root), "nothing packed yet");
    expect(export_story(root, story).empty(), "the pack is written");
    expect(fs::exists(root / "story" / "story.json") && !story_export_stale(root), "and is fresh");
    fs::last_write_time(root / "story" / "shore.story", fs::last_write_time(root / "story" / "story.json") + std::chrono::seconds(5));
    expect(story_export_stale(root), "until a scene changes");

    write(root / "story" / "characters.json", "{ not json");
    story = read_whole_story(root);
    expect(!story.characters_problem.empty() && !check(check_story(story, 10), "text").passes, "sheets that do not read fail the text check");

    Folder other;
    write(other.root / "public" / "story" / "a.story", kShore);
    expect(story_folder(other.root) == other.root / "public" / "story" && story_files(other.root).size() == 1, "public/story when the game keeps it there");
    expect(!story_export_stale(folder.root / "nowhere"), "no scenes, nothing stale");
}

void graph_tests() {
    auto story = whole();
    story.scenes.push_back(parse_story("# Lost\n: Nobody comes here.\n-> shore\n", "attic"));
    const auto graph = story_graph(story);
    expect(graph.nodes.size() == 5, "four scenes and the end");
    const auto at = [&](const std::string& id) { const auto* node = graph.node(id); expect(node != nullptr, "no node " + id); return *node; };
    expect(at("ferry").column == 0 && at("ferry").row == 0 && at("ferry").start && at("ferry").reachable, "the start is first");
    expect(at("ferry-paid").column == 1 && at("ferry-paid").row == 0 && at("shore").column == 1 && at("shore").row == 1, "what it leads to is the next column, in order");
    expect(at("attic").column == 0 && at("attic").row == 1 && !at("attic").reachable, "a scene nobody reaches sits under the start");
    expect(at("end").end && at("end").column == 2 && at("end").reachable, "the end has the last column");
    expect(graph.columns == 3 && graph.rows == 2, "a grid of three by two");
    expect(at("ferry").words == 12 && at("ferry").lines == 3, "nodes carry their words and lines");
    expect(graph.edges.size() == 6, "six ways, got " + std::to_string(graph.edges.size()));
    expect(graph.edges[0].from == "ferry" && graph.edges[0].to == "ferry-paid" && graph.edges[0].label == "Pay him" && graph.edges[0].beat == 2, "a choice is an edge with its words");
    expect(graph.edges[2].to == "shore" && graph.edges[2].label.empty() && graph.edges[2].beat == -1, "the fall-through has none");

    auto broken = story_of({{"a", "start\n: Hm.\n-> b\n"}});
    const auto small = story_graph(broken);
    expect(small.nodes.size() == 1 && small.edges.size() == 1 && small.edges[0].broken && small.columns == 1, "a way to no scene is a broken edge");
    expect(story_graph(Story{}).nodes.empty(), "an empty story draws nothing");
}

void check_tests() {
    const auto good = check_story(whole(), 10);
    expect(good.size() == 8, "eight checks");
    for (const auto& one : good) expect(one.passes && !one.words.empty(), "the whole story passes " + one.id + ": " + one.words);
    expect(story_checks_failing(good) == 0, "none fail");

    {   // text
        auto story = whole();
        story.scenes[1] = parse_story("# Paid\nthis is nothing\n-> shore\n", "ferry-paid");
        const auto text = check(check_story(story, 10), "text");
        expect(!text.passes && text.scene == "ferry-paid" && text.words.find("line 2") != std::string::npos, "a line that does not read: " + text.words);
        story = whole();
        story.scenes.push_back(parse_story(kShore, "shore"));
        expect(!check(check_story(story, 10), "text").passes, "two files of one id");
    }
    {   // start
        auto story = whole();
        story.scenes[0].start = false;
        auto checks = check_story(story, 10);
        expect(!check(checks, "start").passes && !check(checks, "reach").passes && !check(checks, "ending").passes, "no start: nothing begins, is reached or ends");
        story.scenes[0].start = story.scenes[2].start = true;
        checks = check_story(story, 10);
        expect(!check(checks, "start").passes && check(checks, "start").words.find("shore") != std::string::npos, "two starts are named");
    }
    {   // reach
        auto story = whole();
        story.scenes.push_back(parse_story(": Dust.\n-> shore\n", "attic"));
        const auto reach = check(check_story(story, 10), "reach");
        expect(!reach.passes && reach.scene == "attic" && reach.words.find("attic") != std::string::npos, "a scene nobody reaches is named");
    }
    {   // leads
        auto story = whole();
        story.scenes[0].beats[2].choice.leads = "harbour";
        auto leads = check(check_story(story, 10), "leads");
        expect(!leads.passes && leads.scene == "ferry" && leads.beat == 2 && leads.words.find("harbour") != std::string::npos, "a choice to no scene: " + leads.words);

        story = whole();
        story.scenes[0].beats[2].choice.leads.clear();
        expect(check(check_story(story, 10), "leads").passes, "a choice with no -> goes on to the scene's");
        story.scenes[0].next.clear();
        leads = check(check_story(story, 10), "leads");
        expect(!leads.passes && leads.beat == 2 && leads.words.find("Pay him") != std::string::npos, "and leads nowhere when the scene has none: " + leads.words);

        story = whole();
        story.scenes[1].next.clear();
        leads = check(check_story(story, 10), "leads");
        expect(!leads.passes && leads.scene == "ferry-paid" && leads.words.find("no way out") != std::string::npos, "a scene with no way out");
    }
    {   // ending
        auto story = whole();
        story.scenes[2].next = "ferry";
        const auto ending = check(check_story(story, 10), "ending");
        expect(!ending.passes && ending.scene == "ferry", "a story that goes round for ever");
    }
    {   // length
        auto story = whole();
        // ferry: 3 + 4 + 2 + 1 through, then the longest choice that leads on; paid 2; shore 3.
        expect(story_longest_words(story) == 10 + 2 + 3, "the longest way pays, got " + std::to_string(story_longest_words(story)));
        expect(story_reading_minutes(300) == 1.5 && story_reading_minutes(0) == 0, "200 words a minute");
        std::string long_line;
        for (int i = 0; i < 500; ++i) long_line += "word ";
        story.scenes[1].beats[0].line = {"", long_line};
        auto length = check(check_story(story, 2), "length");
        expect(!length.passes && length.words.find("2.6 minutes") != std::string::npos, "over the session, with the minutes: " + length.words);
        expect(check(check_story(story, 3), "length").passes, "within a longer one");
        expect(check(check_story(story, 0), "length").passes, "and no promise is no failure");

        auto loop = story_of({{"a", "start\n: One two.\n-> b\n"}, {"b", ": Three.\n? Back\n  -> a\n-> end\n"}});
        expect(story_longest_words(loop) == 4, "a loop is walked once");
    }
    {   // strings
        auto story = whole();
        StoryStrings found;
        found.scanned = true;
        expect(check(check_story(story, 10, found), "strings").passes, "nothing in the code");
        found.count = 3, found.examples = {"src/ui.js:4: You are late again, friend"};
        const auto strings = check(check_story(story, 10, found), "strings");
        expect(!strings.passes && strings.words.find("3 sentences") != std::string::npos && strings.words.find("src/ui.js:4") != std::string::npos, "sentences in the code are counted: " + strings.words);
        expect(!check(check_story(Story{}, 10), "strings").passes, "and a story with no lines has none in files");
    }
}

void voice_tests() {
    const StoryCharacter oro{"Oro", "", "Short. No questions, never says \"please\", never says sorry", ""};
    expect(story_voice_breaks(oro, "Sit down.").empty(), "a line that keeps to the sheet");
    expect(story_voice_breaks(oro, "one two three four five six seven eight nine ten eleven twelve thirteen fourteen").empty(), "fourteen words is short");
    expect(story_voice_breaks(oro, "one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen").size() == 1, "fifteen is not");
    expect(story_voice_breaks(oro, "Why are you late?").size() == 1, "a question");
    expect(story_voice_breaks(oro, "Please, sit.").size() == 1 && story_voice_breaks(oro, "I am sorry.").size() == 1, "a word never said");
    expect(story_voice_breaks(oro, "It is pleased.").empty(), "but not inside another word");

    const StoryCharacter mira{"Mira", "", "formal", ""};
    expect(story_voice_breaks(mira, "I do not know.").empty() && story_voice_breaks(mira, "The ferryman's boat is old.").empty(), "formal, and a possessive is fine");
    for (const char* line : {"I don't know.", "I can't.", "I'm late.", "It's late.", "We\xE2\x80\x99ll see.", "They've gone."})
        expect(story_voice_breaks(mira, line).size() == 1, std::string("a contraction: ") + line);
    expect(story_voice_breaks({"Pim", "", "informal, shortly spoken", ""}, "I don't know why, do you?").empty(), "hints are whole words");

    auto story = whole();
    story.scenes[0].beats[0].line.speaker = "Mira";
    auto voices = check(check_story(story, 10), "voices");
    expect(!voices.passes && voices.scene == "ferry" && voices.beat == 0 && voices.words.find("Mira") != std::string::npos && voices.words.find("no character sheet") != std::string::npos, "a speaker with no sheet: " + voices.words);
    expect(story_speakers_without_sheet(story) == std::vector<std::string>{"Mira"}, "is listed");

    story = whole();
    story.scenes[0].beats[3].choice.lines[0].words = "Then why not swim?";
    voices = check(check_story(story, 10), "voices");
    expect(!voices.passes && voices.scene == "ferry" && voices.beat == 3 && voices.words.find("Oro asks no questions") != std::string::npos, "a voice that drifts, inside a choice: " + voices.words);

    story = whole();
    story.scenes[0].beats[1].line.words = "Is the water black? Nobody on the ferry could ever tell you the truth of it, not now.";
    expect(check(check_story(story, 10), "voices").passes, "narration keeps to no sheet");
}

void pack_tests() {
    auto story = whole();
    story.scenes[0].beats[2].choice.leads.clear();
    const auto packed = nlohmann::json::parse(story_json(story));
    expect(packed["start"] == "ferry" && packed["scenes"].size() == 3 && packed["characters"].size() == 1, "the start, the scenes by id, the characters");
    const auto& ferry = packed["scenes"]["ferry"];
    expect(ferry["title"] == "The ferry at dusk" && ferry["next"] == "shore" && ferry["beats"].size() == 4, "a scene with its beats");
    expect(ferry["beats"][0]["speaker"] == "Oro" && ferry["beats"][0]["words"] == "You are late." && ferry["beats"][1]["speaker"] == "", "lines");
    expect(ferry["beats"][2]["choice"] == "Pay him" && ferry["beats"][2]["leads"] == "shore", "a choice with no -> is packed with the scene's");
    expect(ferry["beats"][3]["lines"][0]["words"] == "Then swim." && ferry["beats"][3]["leads"] == "shore", "choices with their lines");
    expect(packed["characters"][0]["name"] == "Oro" && packed["characters"][0]["speaks"] == "short, no questions", "the sheets");
    expect(!export_story("/nonexistent", Story{}).empty(), "nothing to pack says so");
}

void words_tests() {
    Folder folder;
    const auto& root = folder.root;
    expect(!game_has_words(root, "A platformer about a crab. Tight controls."), "a platformer has none");
    for (const char* idea : {"A visual novel about a ferry", "Dating sim, cozy", "A small RPG", "Narrative puzzle", "An interactive fiction", "Point and click adventure",
                             "Heavy on dialogue", "A story-driven roguelike", "Una novela visual corta", "Un juego de rol", "Una AVENTURA gr\xC3\xA1" "fica",
                             "Mucho di\xC3\xA1logo", "Mucho DI\xC3\x81LOGO", "La historia de un faro"})
        expect(game_has_words(root, idea), std::string("has words: ") + idea);
    expect(!game_has_words(root, "Full control of a trolley") && !game_has_words(root, "Prehistory tower defence"), "whole words only");
    write(root / "story" / "a.story", kShore);
    expect(game_has_words(root, "A platformer"), "story files say so whatever the genre");

    write(root / "src" / "ui.js", "import { a } from 'some long module path here';\nconst greeting = \"You are late again, friend\";\nconst key = 'player-idle';\n"
                                  "console.log(\"this is only a log line\");\nlabel.text = 'Press any key to begin';\nconst path = \"assets/sprites/a b c d\";\n");
    write(root / "src" / "node_modules" / "x.js", "const a = \"This should never be read\";\n");
    write(root / "src" / "notes.md", "\"These are words in a note\"\n");
    const auto found = story_strings_in_code(root);
    expect(found.scanned && found.count == 2, "two sentences in the code, got " + std::to_string(found.count));
    expect(found.examples.size() == 2 && found.examples[0] == "src/ui.js:2: You are late again, friend", "with where they are: " + (found.examples.empty() ? std::string() : found.examples[0]));
    expect(story_strings_in_code(root / "nowhere").count == 0, "no src, none");
}

void command_tests() {
    expect(story_commands().size() == 7 && std::string(story_commands().front().name) == "write" && std::string(story_commands().back().name) == "critique", "seven commands");
    StoryContext context;
    context.scene = "ferry", context.beat = 2;
    context.failing = "Voices: Oro asks no questions and this line asks one (ferry)";
    auto prompt = story_command_prompt("voice Oro", context);
    expect(prompt.find("narrative-designer") != std::string::npos && prompt.find("Bring the lines of Oro back to the sheet") != std::string::npos, "voice names the character");
    expect(prompt.find("the scene ferry (under story/) open, on beat 3") != std::string::npos && prompt.find("asks no questions") != std::string::npos, "and carries what is open and what fails");
    expect(prompt.find("do not write it") != std::string::npos, "and says what Stellar packs");
    prompt = story_command_prompt("make the ferryman kinder", context);
    expect(prompt.find("For the scene ferry (under story/): make the ferryman kinder") != std::string::npos, "plain words are passed on");
    context.folder = "public/story";
    expect(story_command_prompt("branch", context).find("public/story/") != std::string::npos, "where the game keeps its story");
    expect(story_command_prompt("critique", {}).find("Change nothing") != std::string::npos, "critique changes nothing");
    expect(story_command_prompt("write the harbour at dawn", {}).find("the scene: the harbour at dawn") != std::string::npos, "write takes a scene");
}

} // namespace

int main() {
    try {
        format_tests();
        file_tests();
        graph_tests();
        check_tests();
        voice_tests();
        pack_tests();
        words_tests();
        command_tests();
        std::cout << "All story tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
