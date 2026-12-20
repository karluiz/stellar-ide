// Milestones and Ship (core/milestone, core/ship): the six gates, the decisions log, what the game's files say,
// its weight and credits, the interface and colour checks, Ready to show, the package, the store page, a friend's notes.
#include "milestone.hpp"
#include "ship.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unistd.h>

namespace {

using namespace stellar;
namespace fs = std::filesystem;

void expect(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void write(const fs::path& file, const std::string& content) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << content;
}

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

// A folder of its own for one test, emptied first.
fs::path fresh(const std::string& name) {
    const auto folder = fs::temp_directory_path() / ("stellar-ship-tests-" + std::to_string(getpid())) / name;
    fs::remove_all(folder);
    fs::create_directories(folder);
    return folder;
}

const Milestone& named(const std::vector<Milestone>& all, const std::string& id) {
    for (const auto& one : all)
        if (one.id == id) return one;
    throw std::runtime_error("no milestone " + id);
}

const ShipCheck& check(const std::vector<ShipCheck>& all, const std::string& id) {
    for (const auto& one : all)
        if (one.id == id) return one;
    throw std::runtime_error("no check " + id);
}

void milestone_tests() {
    // A game with nothing: six milestones in order, none reached, the first is where it is.
    auto all = game_milestones({});
    expect(all.size() == 6, "six milestones");
    const char* ids[] = {"plays", "feels", "looks", "sounds", "whole", "show"};
    const char* names[] = {"It plays", "It feels good", "It looks like itself", "It sounds like itself", "It is whole", "Ready to show"};
    for (int i = 0; i < 6; ++i) {
        expect(all[i].id == ids[i], std::string("milestone id ") + ids[i]);
        expect(all[i].name == names[i], std::string("milestone name ") + names[i]);
        expect(!all[i].reached, std::string("nothing is reached with no facts: ") + ids[i]);
        expect(!all[i].why.empty() && !all[i].move.empty() && !all[i].items.empty(), std::string("every milestone says why, a move and a gate: ") + ids[i]);
    }
    expect(milestones_reached(all) == 0, "none reached");
    expect(current_milestone(all) == &all[0], "the game is at It plays");
    expect(all[0].items[0].words == "One command starts the game" && !all[0].items[0].done, "the first gate's words");

    // It runs, was played, but few reach the end and the dial is untouched.
    GameFacts facts;
    facts.has_run_command = true;
    facts.playtests = 1;
    facts.plays = 40;
    facts.plays_reached_end = 6;
    all = game_milestones(facts);
    expect(all[0].reached && all[0].move.empty(), "It plays is reached, and asks for no move");
    const auto& feels = all[1];
    expect(!feels.reached && current_milestone(all) == &feels, "the game is at It feels good");
    expect(feels.items.size() == 3 && feels.items[0].done, "a playtest was run");
    expect(feels.items[1].words == "More than half of the plays reach the end (6 of 40 now)" && !feels.items[1].done, "the plays that reach the end are said: " + feels.items[1].words);
    expect(feels.items[2].words == "The feel dial has been turned" && !feels.items[2].done, "the feel dial's words");
    expect(feels.move.find("/playtest") != std::string::npos, "the move closes the first open item: " + feels.move);

    facts.plays_reached_end = 20;
    expect(!named(game_milestones(facts), "feels").items[1].done, "half is not more than half");
    facts.plays_reached_end = 21;
    all = game_milestones(facts);
    expect(named(all, "feels").items[1].done, "21 of 40 is more than half");
    expect(named(all, "feels").move == "/juice the verb", "the dial is what is left: " + named(all, "feels").move);

    // A later gate that is closed is still not reached while an earlier one is open.
    facts.look_chosen = true;
    facts.look_verdict = 3;
    all = game_milestones(facts);
    expect(!named(all, "looks").reached, "It looks like itself waits for It feels good");
    expect(named(all, "looks").items[0].done && named(all, "looks").items[1].done, "though its own gate is closed");
    expect(milestones_reached(all) == 1, "one reached");

    facts.feel_touched = true;
    all = game_milestones(facts);
    expect(milestones_reached(all) == 3 && current_milestone(all)->id == "sounds", "then three are reached at once");
    expect(current_milestone(all)->move.find("Sound") != std::string::npos, "with no sound map, the move is to name the moments");

    facts.sound_moments = 9;
    facts.sound_silent = 3;
    all = game_milestones(facts);
    expect(named(all, "sounds").move == "/score sfx for every silent moment", "silent moments ask for /score sfx");
    expect(named(all, "sounds").items[1].words.find("3 of 9") != std::string::npos, "and are counted: " + named(all, "sounds").items[1].words);

    facts.look_verdict = 2;
    all = game_milestones(facts);
    expect(named(all, "looks").move == "/look improve" && named(all, "looks").items[1].words.find("close") != std::string::npos, "a look that is close asks for /look improve");
    expect(!named(all, "looks").reached && current_milestone(all)->id == "looks", "and the game falls back to it");
    facts.look_chosen = false;
    expect(named(game_milestones(facts), "looks").move == "/look directions", "no look asks for /look directions");
    facts.look_chosen = true;
    facts.look_verdict = 3;

    facts.sound_silent = 0;
    facts.has_start_screen = facts.has_end = facts.has_pause = true;
    all = game_milestones(facts);
    expect(current_milestone(all)->id == "whole" && current_milestone(all)->move.find("how to play") != std::string::npos, "how to play is what It is whole still asks");
    facts.has_how_to_play = true;
    all = game_milestones(facts);
    expect(current_milestone(all)->id == "show" && !current_milestone(all)->items[0].done, "an unchecked Ready to show list is not passed");
    facts.ready_total = 9;
    facts.ready_failing = 2;
    all = game_milestones(facts);
    expect(current_milestone(all)->items[0].words.find("7 of 9") != std::string::npos, "the list is counted: " + current_milestone(all)->items[0].words);
    facts.ready_failing = 0;
    all = game_milestones(facts);
    expect(milestones_reached(all) == 6 && current_milestone(all) == nullptr, "all six reached");

    // The feel dial's marker.
    const auto root = fresh("feel");
    expect(!feel_dial_touched(root), "the dial starts untouched");
    expect(mark_feel_touched(root).empty() && feel_dial_touched(root), "and is marked");
    expect(mark_feel_touched(root).empty() && fs::exists(root / ".stellar" / "feel-touched"), "twice is the same");
}

void decisions_tests() {
    const auto root = fresh("decisions");
    expect(read_decisions_log(root).empty(), "no log is an empty one");
    DecisionEntry first;
    first.when = 1000;
    first.question = "Do the lights fade or cut?";
    first.chose = "Fade";
    first.why = "A cut reads as a bug in the dark \"marsh\"";
    first.by = "you";
    expect(append_decision(root, first).empty(), "a decision is written");
    DecisionEntry second;
    second.question = "One life or three?";
    second.chose = "Three";
    second.by = "game designer";
    expect(append_decision(root, second).empty(), "and a second");
    auto log = read_decisions_log(root);
    expect(log.size() == 2, "two decisions");
    expect(log[0].when == 1000 && log[0].question == first.question && log[0].chose == "Fade" && log[0].why == first.why && log[0].by == "you", "the first comes back as it was");
    expect(log[1].chose == "Three" && log[1].when > 1000000000, "the newest is last, and its time was set");
    expect(fs::exists(root / "notes" / "decisions-log.json"), "it lives in notes/decisions-log.json");
    expect(!append_decision(root, {}).empty(), "an empty decision is refused");

    for (int i = 0; i < 510; ++i) {
        DecisionEntry one;
        one.when = 2000 + i;
        one.question = "q" + std::to_string(i);
        one.chose = "a";
        expect(append_decision(root, one).empty(), "many decisions");
    }
    log = read_decisions_log(root);
    expect(log.size() == 500 && log.back().question == "q509" && log.front().question == "q10", "the newest 500 are kept");

    write(root / "notes" / "decisions-log.json", "{ not a list");
    expect(read_decisions_log(root).empty(), "a broken log reads as empty");
    expect(!append_decision(root, first).empty() && read(root / "notes" / "decisions-log.json") == "{ not a list", "and is not written over");
}

void scan_tests() {
    const auto root = fresh("scan");
    expect(scan_game(root).files == 0 && !scan_game(root).title.found, "an empty folder has nothing");

    write(root / "index.html", "<html><body><script src=\"src/main.js\"></script></body></html>\n");
    write(root / "src" / "main.js",
          "import { TitleScene } from './scenes/title.js';\n"
          "// at the end of the list the controls are read\n"
          "const game = new Game([TitleScene]);\n");
    write(root / "src" / "scenes" / "title.js",
          "export class TitleScene {\n"
          "  create() {\n"
          "    this.add.text(10, 10, 'LANTERN MARSH', { fontFamily: '\"Press Start 2P\", monospace', fontSize: '16px' });\n"
          "    this.add.text(10, 40, 'Press Start', { font: '10px Courier' });\n"
          "  }\n"
          "}\n");
    write(root / "node_modules" / "lib" / "index.js", "function pause() {}\nlocalStorage.x = 1;\n");
    write(root / "src" / "node_modules" / "lib.js", "const isPaused = true;\n");
    write(root / "dist" / "bundle.js", "const s = 'Game Over';\n");

    auto scan = scan_game(root);
    expect(scan.files == 3, "three files read, none of node_modules or dist: " + std::to_string(scan.files));
    expect(scan.title.found && scan.title.file == "src/main.js" && scan.title.line == 1, "the title scene is found where it is first named: " + scan.title.place());
    expect(scan.title.place() == "src/main.js:1", "a place is file:line");
    expect(!scan.pause.found && !scan.saves.found, "what lives in node_modules is not the game's");
    expect(!scan.howto.found, "\"controls\" in a comment is not telling the player: " + scan.howto.place());
    expect(!scan.end.found, "\"the end\" in a comment is no end, nor is dist's: " + scan.end.place());
    expect(!scan.sound.found, "no sound toggle yet");

    write(root / "src" / "scenes" / "play.js",
          "export class Play {\n"
          "  update() {\n"
          "    if (this.isPaused) return;\n"
          "    if (this.lives === 0) this.add.text(0, 0, 'GAME OVER');\n"
          "    if (this.keys.M.isDown) this.sound.setMute(!this.sound.mute);\n"
          "    window.localStorage.setItem('best', this.score);\n"
          "  }\n"
          "  help() { return \"How to play: arrows move, Z jumps\"; }\n"
          "  immutable() { return this.commuter; }\n"
          "}\n");
    scan = scan_game(root);
    expect(scan.pause.found && scan.pause.place() == "src/scenes/play.js:3", "isPaused is a pause: " + scan.pause.place());
    expect(scan.end.found && scan.end.line == 4 && scan.end.word == "game over", "GAME OVER is an end, in any case: " + scan.end.place());
    expect(scan.sound.found && scan.sound.line == 5, "setMute is the sound toggle: " + scan.sound.place());
    expect(scan.saves.found && scan.saves.line == 6, "localStorage is a save: " + scan.saves.place());
    expect(scan.howto.found && scan.howto.line == 8, "how to play is found in what the game says: " + scan.howto.place());

    // The table is one list, and every row has an id a scan reads.
    for (const auto& row : ship_words()) {
        const std::string id = row.id;
        expect(id == "title" || id == "howto" || id == "pause" || id == "sound" || id == "end" || id == "saves" || id == "keys" || id == "textsize" || id == "nopressure",
               "a row of the table has a known id: " + id);
    }

    // The interface.
    write(root / "src" / "style.css", "body { font-family: \"Press Start 2P\", monospace; font-size: 14px; }\n.hud { font: bold 9px/1.2 Arial, sans-serif; }\n.big { font-size: 2em; }\n");
    auto face = scan_interface(root);
    expect(face.files == 5, "the css is read too: " + std::to_string(face.files));
    std::string families;
    for (const auto& family : face.families) families += family.name + "|";
    expect(face.families.size() == 3 && face.many_families, "three families are named: " + families);
    expect(families.find("press start 2p|") != std::string::npos && families.find("courier|") != std::string::npos && families.find("arial|") != std::string::npos, "by their names: " + families);
    expect(face.smallest_px == 9 && face.small_text && face.smallest_place == "src/style.css:2", "the smallest text is 9 px: " + std::to_string(face.smallest_px) + " at " + face.smallest_place);
    expect(!face.keys.found && !face.text_size.found && !face.no_pressure.found, "nothing is offered yet");
    write(root / "src" / "options.js", "export const options = { rebindKeys: true, textScale: 1, assistMode: false };\n");
    face = scan_interface(root);
    expect(face.keys.found && face.text_size.found && face.no_pressure.found, "keys, text size and a mode without pressure are found");
    expect(face.keys.place() == "src/options.js:1", "with their place");

    // The HUD and the safe area.
    const int words_before = face.hud_texts;
    const auto close_before = face.hud_close.size();
    write(root / "src" / "hud.js", "const config = { type: AUTO, width: 320, height: 180 };\n"
                                   "ctx.fillText('Score ' + score, 2, 12);\n"
                                   "ctx.fillText(`Lives ${lives}, max (3)`, 160, 16);\n"
                                   "this.add.text(300, 178, 'v1');\n"
                                   "ctx.fillText(name, hero.x, hero.y - 8);\n"
                                   "ctx.fillText('gone', -20, 40);\n");
    face = scan_interface(root);
    expect(face.view_w == 320 && face.view_h == 180 && face.view_place == "src/hud.js:1", "the game's size is read: " + std::to_string(face.view_w) + "x" + std::to_string(face.view_h) + " at " + face.view_place);
    expect(face.safe_px == 6, "the safe area is 3.5% of the shorter side: " + std::to_string(face.safe_px));
    expect(face.hud_texts - words_before == 4, "four words stand at a place said in numbers, the one that follows the hero is not read: " + std::to_string(face.hud_texts - words_before));
    std::string close;
    for (const auto& one : face.hud_close) close += one.place + " " + one.edge + "|";
    expect(face.hud_close.size() - close_before == 3, "three more are too near an edge: " + close);
    expect(close.find("src/hud.js:2 the left edge|") != std::string::npos && close.find("src/hud.js:4 the bottom edge|") != std::string::npos && close.find("src/hud.js:6 outside the picture|") != std::string::npos, "each with its edge: " + close);

    // A place worked out from the code's own numbers is read too.
    const int words_then = face.hud_texts;
    const auto close_then = face.hud_close.size();
    write(root / "src" / "hud2.js", "const MARGIN = 2;\nconst LINE = 20;\nlet shake = 1;\nshake = 3;\n"
                                    "ctx.fillText('lives', MARGIN, LINE);\n"
                                    "ctx.fillText('time', canvas.width - 3, LINE * 2);\n"
                                    "ctx.fillText('mid', GAME_WIDTH / 2, (height - 20));\n"
                                    "ctx.fillText('wobble', 40 + shake, 40);\n"
                                    "ctx.fillText('name', label(hero), 40);\n");
    face = scan_interface(root);
    expect(face.hud_texts - words_then == 3, "three more places are worked out; one that moves and one that is asked of a function are not: " + std::to_string(face.hud_texts - words_then));
    close.clear();
    for (const auto& one : face.hud_close) close += one.place + " " + one.edge + (one.worked_out ? " (worked out)" : "") + "|";
    expect(face.hud_close.size() - close_then == 2, "two of them are too near an edge: " + close);
    expect(close.find("src/hud2.js:5 the left edge (worked out)|") != std::string::npos && close.find("src/hud2.js:6 the right edge (worked out)|") != std::string::npos, "by the margin and by the width: " + close);
}

void weight_and_credit_tests() {
    const auto root = fresh("weight");
    expect(game_weight(root).files == 0 && game_weight(root).folder.empty(), "nothing ships from an empty folder");
    write(root / "index.html", "<html></html>");
    write(root / "main.js", std::string(100, 'a'));
    write(root / "README.md", std::string(5000, 'r'));
    write(root / "src" / "game.js", std::string(300, 'b'));
    write(root / "assets" / "hero.png", std::string(2000, 'p'));
    write(root / "assets" / "audio" / "jump.wav", std::string(4000, 'w'));
    write(root / "assets" / "audio" / "marsh-theme.ogg", std::string(1000, 'o'));
    write(root / "assets" / "notes.txt", "not a picture");
    write(root / "notes" / "plan.md", std::string(9000, 'n'));
    write(root / ".stellar" / "state.json", "{}");
    auto weight = game_weight(root);
    expect(weight.folder == ".", "the root ships when nothing is built");
    expect(weight.files == 7, "index.html, main.js, src and assets, not the notes: " + std::to_string(weight.files));
    expect(weight.bytes == 13 + 100 + 300 + 2000 + 4000 + 1000 + 13, "the bytes are summed: " + std::to_string(weight.bytes));
    expect(weight.heaviest.size() == 5 && weight.heaviest[0].place == "assets/audio/jump.wav" && weight.heaviest[0].bytes == 4000, "the heaviest comes first");
    expect(weight.budget == 10u * 1024u * 1024u && !weight.over(), "under ten MiB");
    weight.budget = 1000;
    expect(weight.over(), "and over a smaller budget");
    expect(weight_words(90) == "90 bytes" && weight_words(2048) == "2 KiB" && weight_words(3u * 1024u * 1024u + 512u * 1024u) == "3.5 MiB", "weights in words");

    write(root / "dist" / "index.html", std::string(50, 'h'));
    write(root / "dist" / "assets" / "app.js", std::string(700, 'j'));
    weight = game_weight(root);
    expect(weight.folder == "dist" && weight.files == 2 && weight.bytes == 750, "a built folder is what ships");
    expect(weight.heaviest[0].place == "dist/assets/app.js", "its files are named from the root");

    // Credits.
    auto credits = asset_credits(root);
    expect(!credits.has_file && credits.assets.size() == 3 && credits.missing == 3, "with no CREDITS.md nothing is credited: " + std::to_string(credits.assets.size()));
    write(root / "assets" / "CREDITS.md",
          "# Credits\n\n"
          "- hero.png: made here by the asset smith, CC0\n"
          "- Marsh-Theme by A. Composer, CC BY 4.0, https://example.org/marsh\n"
          "- jumper.wav: someone else's\n");
    credits = asset_credits(root);
    expect(credits.has_file && credits.missing == 1, "one is missing: " + std::to_string(credits.missing));
    for (const auto& asset : credits.assets) {
        if (asset.place == "assets/hero.png") expect(asset.credited && asset.line.find("made here") != std::string::npos, "made here is a source");
        else if (asset.place == "assets/audio/marsh-theme.ogg") expect(asset.credited, "a stem names its file, in any case");
        else if (asset.place == "assets/audio/jump.wav") expect(!asset.credited, "jumper is not jump");
        else expect(false, "an asset nobody made: " + asset.place);
    }

    // Ready to show, from these facts.
    ShipFacts facts;
    facts.scan = scan_game(root);
    facts.weight = game_weight(root);
    facts.credits = credits;
    auto checks = ready_to_show(facts);
    const char* ids[] = {"title", "howto", "pause", "sound", "end", "credits", "weight", "fps", "errors"};
    expect(checks.size() == 9, "nine checks");
    for (int i = 0; i < 9; ++i) {
        expect(checks[i].id == ids[i], std::string("check ") + ids[i]);
        expect(!checks[i].title.empty() && !checks[i].words.empty(), std::string("a check says what it found: ") + ids[i]);
        expect(checks[i].passes == checks[i].fix.empty(), std::string("a check that does not pass says its fix, one that passes says none: ") + ids[i]);
        expect(!(checks[i].passes && checks[i].unknown), std::string("unknown is never passing: ") + ids[i]);
    }
    expect(!check(checks, "title").passes && !check(checks, "title").unknown, "no title screen");
    expect(!check(checks, "credits").passes && check(checks, "credits").words.find("assets/audio/jump.wav") != std::string::npos, "the uncredited file is named: " + check(checks, "credits").words);
    expect(check(checks, "weight").passes, "the weight passes");
    expect(check(checks, "fps").unknown && check(checks, "errors").unknown, "what was never measured is unknown");
    expect(check(checks, "fps").fix.find("command") != std::string::npos, "with no run command, that is the fix");
    expect(ship_checks_failing(checks) == 8 && ship_checks_unknown(checks) == 2, "eight do not pass, two of them unknown: " + std::to_string(ship_checks_failing(checks)));

    facts.has_run_command = true;
    facts.errors_seen = 0;
    facts.fps_low = 58;
    facts.scan.title = facts.scan.howto = facts.scan.pause = facts.scan.sound = facts.scan.end = ShipFound{true, "src/a.js", 3, "pause"};
    facts.credits.missing = 0;
    for (auto& asset : facts.credits.assets) asset.credited = true;
    checks = ready_to_show(facts);
    expect(ship_checks_failing(checks) == 0, "a ready game fails none");
    expect(check(checks, "pause").words == "Found at src/a.js:3", "a found fact says where");
    facts.fps_low = 31;
    facts.errors_seen = 2;
    facts.weight.bytes = 11u * 1024u * 1024u;
    checks = ready_to_show(facts);
    expect(!check(checks, "fps").passes && !check(checks, "errors").passes && !check(checks, "weight").passes && ship_checks_failing(checks) == 3, "a slow, heavy game with errors fails three");
    expect(check(checks, "fps").words.find("31") != std::string::npos && check(checks, "errors").words.find("2 errors") != std::string::npos, "with their numbers");
    facts.weight = {};
    expect(check(ready_to_show(facts), "weight").unknown, "nothing to weigh is unknown");
}

std::uint32_t crc32_of(const std::string& bytes) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (const auto c : bytes) {
        crc ^= static_cast<std::uint8_t>(c);
        for (int k = 0; k < 8; ++k) crc = (crc & 1u) ? 0xEDB88320u ^ (crc >> 1) : crc >> 1;
    }
    return ~crc;
}

std::uint32_t le(const std::string& bytes, size_t at, int count) {
    expect(at + static_cast<size_t>(count) <= bytes.size(), "the zip ends before a field");
    std::uint32_t out = 0;
    for (int i = 0; i < count; ++i) out |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[at + static_cast<size_t>(i)])) << (8 * i);
    return out;
}

// Reads a zip by its central directory: every name with its bytes, each checked against its sum.
std::vector<std::pair<std::string, std::string>> unpack(const std::string& zip) {
    expect(zip.size() >= 22, "a zip has an end record");
    const auto end = zip.size() - 22;
    expect(le(zip, end, 4) == 0x06054b50u, "the end record is the last 22 bytes");
    const auto count = le(zip, end + 10, 2);
    expect(le(zip, end + 8, 2) == count, "one disk");
    const auto size = le(zip, end + 12, 4), start = le(zip, end + 16, 4);
    expect(start + size == end, "the central directory ends at the end record");
    std::vector<std::pair<std::string, std::string>> out;
    size_t at = start;
    for (std::uint32_t i = 0; i < count; ++i) {
        expect(le(zip, at, 4) == 0x02014b50u, "a central header");
        expect(le(zip, at + 10, 2) == 0, "stored");
        const auto crc = le(zip, at + 16, 4), packed = le(zip, at + 20, 4), whole = le(zip, at + 24, 4);
        const auto name_size = le(zip, at + 28, 2), extra = le(zip, at + 30, 2), comment = le(zip, at + 32, 2);
        const auto local = le(zip, at + 42, 4);
        const auto name = zip.substr(at + 46, name_size);
        expect(packed == whole, "stored sizes agree: " + name);
        expect(le(zip, local, 4) == 0x04034b50u, "a local header: " + name);
        expect(le(zip, local + 8, 2) == 0, "stored, locally: " + name);
        expect(le(zip, local + 14, 4) == crc && le(zip, local + 18, 4) == whole && le(zip, local + 22, 4) == whole, "the local header says the same sum and size: " + name);
        const auto local_name = le(zip, local + 26, 2), local_extra = le(zip, local + 28, 2);
        expect(zip.substr(local + 30, local_name) == name, "and the same name: " + name);
        const auto data = zip.substr(local + 30 + local_name + local_extra, whole);
        expect(data.size() == whole && crc32_of(data) == crc, "the sum is right: " + name);
        expect(!name.empty() && name[0] != '/' && name.find('\\') == std::string::npos && name.find("..") == std::string::npos, "a plain forward-slash path: " + name);
        out.push_back({name, data});
        at += 46 + name_size + extra + comment;
    }
    expect(at == end, "the directory holds exactly its entries");
    return out;
}

bool has_unzip() { return std::system("command -v unzip >/dev/null 2>&1") == 0; }

void package_tests() {
    expect(crc32_of("123456789") == 0xCBF43926u, "the test's own sum is CRC-32");

    const auto root = fresh("package");
    auto result = package_game(root, "Lantern Marsh");
    expect(!result.error.empty() && result.zip.empty() && !fs::exists(root / "ship" / "lantern-marsh-web.zip"), "no index.html, no package");
    expect(ship_instructions(result).find("No package") != std::string::npos, "and the words say so");

    std::string picture;
    for (int i = 0; i < 70000; ++i) picture += static_cast<char>((i * 7 + i / 256) & 0xFF);
    write(root / "index.html", "<html><script src=\"main.js\"></script></html>\n");
    write(root / "main.js", "console.log('hi');\n");
    write(root / "style.css", "body { margin: 0 }\n");
    write(root / "package.json", "{}\n");
    write(root / "src" / "scenes" / "play.js", "export const play = 1;\n");
    write(root / "assets" / "hero.png", picture);
    write(root / "assets" / "empty.txt", "");
    write(root / "levels" / "one.level", "....\n");
    write(root / "data" / "strings.json", "{\"title\": \"Lantern Marsh ñ\"}\n");
    write(root / "story" / "intro.md", "Once.\n");
    write(root / "notes" / "plan.md", "secret plan\n");
    write(root / ".stellar" / "state.json", "{}\n");
    write(root / "node_modules" / "x" / "index.js", "x\n");
    write(root / "src" / "node_modules" / "y.js", "y\n");
    write(root / "ship" / "old.zip", "old\n");

    result = package_game(root, "Lantern Marsh!");
    expect(result.error.empty(), "the package is made: " + result.error);
    expect(result.zip == root / "ship" / "lantern-marsh-web.zip" && fs::exists(result.zip), "at ship/<name>-web.zip: " + result.zip.string());
    expect(result.folder == "." && result.files == 9, "nine files from the root: " + std::to_string(result.files));
    auto files = unpack(read(result.zip));
    expect(files.size() == 9, "nine entries");
    std::string names;
    std::uintmax_t bytes = 0;
    for (const auto& [name, data] : files) {
        names += name + "|";
        bytes += data.size();
        expect(name.rfind("notes", 0) != 0 && name.find(".stellar") == std::string::npos && name.find("node_modules") == std::string::npos && name.rfind("ship", 0) != 0 && name != "package.json",
               "what is not the game stays out: " + name);
        if (name == "assets/hero.png") expect(data == picture, "a picture comes back byte for byte");
        if (name == "assets/empty.txt") expect(data.empty(), "an empty file is an empty entry");
    }
    expect(bytes == result.bytes, "the bytes are counted");
    for (const char* name : {"index.html|", "main.js|", "style.css|", "src/scenes/play.js|", "assets/hero.png|", "levels/one.level|", "data/strings.json|", "story/intro.md|"})
        expect(("|" + names).find(std::string("|") + name) != std::string::npos, std::string("the zip holds ") + name + " in " + names);
    expect(game_weight(root).bytes == result.bytes && game_weight(root).files == result.files, "the weight is what the package holds");
    if (has_unzip()) expect(std::system(("unzip -tqq '" + result.zip.string() + "' >/dev/null 2>&1").c_str()) == 0, "unzip -t passes");

    const auto words = ship_instructions(result);
    expect(words.find("lantern-marsh-web.zip") != std::string::npos && words.find("itch.io") != std::string::npos && words.find("index.html") != std::string::npos, "the instructions name the file and what to do: " + words);

    // A built folder is taken whole, with index.html at the top of the zip.
    write(root / "dist" / "index.html", "<html>built</html>\n");
    write(root / "dist" / "assets" / "app-1a2b.js", "built();\n");
    write(root / "dist" / ".stellar" / "x", "x\n");
    result = package_game(root, "");
    expect(result.error.empty() && result.folder == "dist" && result.files == 2, "dist is what ships: " + result.error);
    expect(result.zip.filename() == "game-web.zip", "a game with no name is game");
    files = unpack(read(result.zip));
    expect(files.size() == 2 && files[1].first == "index.html" && files[1].second == "<html>built</html>\n" && files[0].first == "assets/app-1a2b.js", "index.html is at the zip's top");
    if (has_unzip()) expect(std::system(("unzip -tqq '" + result.zip.string() + "' >/dev/null 2>&1").c_str()) == 0, "unzip -t passes for dist");

    // build/ and public/ only when they hold an index.html.
    fs::remove_all(root / "dist");
    write(root / "build" / "CMakeCache.txt", "not a game\n");
    write(root / "public" / "index.html", "<html>public</html>\n");
    expect(package_game(root, "x").folder == "public", "a build/ with no index.html is passed over for public/");
}

void colour_tests() {
    const StyleColour black{"black", 0, 0, 0}, white{"white", 255, 255, 255};
    expect(std::fabs(contrast_ratio(black, white) - 21.0) < 0.001 && std::fabs(contrast_ratio(white, black) - 21.0) < 0.001, "black on white is 21");
    expect(std::fabs(contrast_ratio(white, white) - 1.0) < 0.001, "a colour on itself is 1");
    expect(std::fabs(contrast_ratio({"grey", 118, 118, 118}, white) - 4.54) < 0.02, "#767676 on white is about 4.54");
    expect(std::fabs(colour_delta_e(black, white) - 100.0) < 0.01 && colour_delta_e(white, white) < 0.001, "black to white is 100 apart");

    // A red and a green of the same weight without green cones, a blue and a yellow anyone tells apart.
    const std::vector<StyleColour> palette = {{"ember", 203, 63, 48}, {"moss", 89, 139, 48}, {"night", 20, 30, 90}, {"lamp", 250, 220, 90}};
    const auto pairs = palette_confusions(palette);
    expect(pairs.size() == 1, "one pair is confused: " + std::to_string(pairs.size()));
    expect(pairs[0].a == 0 && pairs[0].b == 1 && pairs[0].a_name == "ember" && pairs[0].b_name == "moss", "the red and the green");
    expect(pairs[0].apart >= 20 && pairs[0].deutan && pairs[0].deuteranopia < 12, "far apart, and close without green cones: " + std::to_string(pairs[0].apart) + " to " + std::to_string(pairs[0].deuteranopia));
    expect(pairs[0].protan == (pairs[0].protanopia < 12), "protanopia is said by its own number");
    const auto red = as_deuteranopia(palette[0]), green = as_deuteranopia(palette[1]);
    expect(std::abs(red.r - green.r) <= 3 && std::abs(red.g - green.g) <= 3 && red.r == red.g, "the two become the same yellow: " + std::to_string(red.r) + " and " + std::to_string(green.r));
    expect(as_protanopia(white).r == 255 && as_protanopia(white).g == 255 && as_protanopia(white).b == 255 && as_deuteranopia(black).r == 0, "white stays white and black black");
    expect(palette_confusions({}).empty() && palette_confusions({black}).empty() && palette_confusions({black, white}).empty(), "nothing to confuse in black and white");
    // Two near greens were never apart: they are not a colour-blind matter.
    expect(palette_confusions({{"a", 89, 139, 48}, {"b", 92, 141, 50}}).empty(), "colours already alike are not reported");
}

void store_and_notes_tests() {
    const auto root = fresh("store");
    auto page = read_store_page(root, "Lantern Marsh");
    expect(!page.known && page.name == "Lantern Marsh" && page.line.empty() && page.pictures.empty(), "no page is an empty one with the caller's name");
    page.line = "Carry the light across the marsh.";
    page.words = "A short game about a \"lantern\".\nTwo lines.";
    page.pictures = {"notes/builds/3.png", "notes/builds/7.png", "notes/builds/9.png"};
    page.trailer = "notes/store/trailer.mp4";
    expect(write_store_page(root, page).empty() && fs::exists(root / "notes" / "store" / "page.json"), "the page is written to notes/store/page.json");
    const auto back = read_store_page(root, "Another name");
    expect(back.known && back.name == "Lantern Marsh" && back.line == page.line && back.words == page.words && back.pictures == page.pictures && back.trailer == page.trailer, "and comes back as it was");
    write(root / "notes" / "store" / "page.json", "[1, 2");
    expect(!read_store_page(root, "N").known && read_store_page(root, "N").name == "N", "a broken page reads as none");

    expect(read_friend_notes(root).empty(), "no notes yet");
    write(root / "notes" / "feedback" / "ana.md", "From: Ana\n\nI could not find the jump key.\nLoved the lights.\n");
    write(root / "notes" / "feedback" / "plain.txt", "The second level is too long.\n");
    write(root / "notes" / "feedback" / "empty.md", "  \n");
    write(root / "notes" / "feedback" / "picture.png", "not a note");
    const auto now = fs::last_write_time(root / "notes" / "feedback" / "ana.md");
    fs::last_write_time(root / "notes" / "feedback" / "plain.txt", now + std::chrono::seconds(60));
    auto notes = read_friend_notes(root);
    expect(notes.size() == 2, "two notes: " + std::to_string(notes.size()));
    expect(notes[0].file == "plain.txt" && notes[0].who.empty() && notes[0].words == "The second level is too long.", "the newest first, with no name");
    expect(notes[1].file == "ana.md" && notes[1].who == "Ana" && notes[1].words == "I could not find the jump key.\nLoved the lights.", "From: names who wrote it: " + notes[1].words);
    expect(notes[0].when > notes[1].when, "with their times");
    for (int i = 0; i < 60; ++i) write(root / "notes" / "feedback" / ("n" + std::to_string(i) + ".txt"), "note " + std::to_string(i));
    expect(read_friend_notes(root).size() == 50, "fifty at most");
}

struct Test { const char* name; void (*run)(); };

} // namespace

int main() {
    const Test tests[] = {
        {"milestones", milestone_tests}, {"decisions log", decisions_tests}, {"scan", scan_tests}, {"weight, credits and ready to show", weight_and_credit_tests},
        {"package", package_tests}, {"colour", colour_tests}, {"store page and friend notes", store_and_notes_tests},
    };
    int failed = 0;
    for (const auto& test : tests) {
        try {
            test.run();
        } catch (const std::exception& error) {
            std::cerr << "FAILED " << test.name << ": " << error.what() << '\n';
            ++failed;
        }
    }
    std::error_code error;
    fs::remove_all(fs::temp_directory_path() / ("stellar-ship-tests-" + std::to_string(getpid())), error);
    if (failed) return 1;
    std::cout << "All ship tests passed\n";
    return 0;
}
