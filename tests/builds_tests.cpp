// The sound map and the builds (core/soundmap, core/builds): the moments of a game and the cue each plays,
// the mix, the build strip, the controls, the person's own plays and notes, and what the game says while it runs.
#include "builds.hpp"
#include "checkpoints.hpp"
#include "music.hpp"
#include "soundmap.hpp"
#include "studio.hpp"
#include "workspace.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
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

// A folder of its own for one test, emptied first.
fs::path game_folder(const std::string& name) {
    const auto root = fs::temp_directory_path() / ("stellar-builds-tests-" + std::to_string(::getpid())) / name;
    fs::remove_all(root);
    fs::create_directories(root);
    return root;
}

const SoundMoment* moment_named(const SoundMap& map, const std::string& word) {
    for (const auto& moment : map.moments) if (moment.moment == word) return &moment;
    return nullptr;
}

const char* kPhaserScene =
    "export class Game extends Phaser.Scene {\n"                                                             // 1
    "  preload() {\n"                                                                                        // 2
    "    this.load.audio('coin', 'assets/audio/sfx/coin.wav');\n"                                            // 3
    "    this.load.audio('theme', ['assets/audio/music/theme.ogg', 'assets/audio/music/theme.mp3']);\n"      // 4
    "    this.load.audio('ouch', 'assets/audio/sfx/ouch.wav');\n"                                            // 5
    "  }\n"                                                                                                  // 6
    "  create() {\n"                                                                                         // 7
    "    this.sound.play('theme', { loop: true });\n"                                                        // 8
    "    this.player.play('walk');\n"                                                                        // 9
    "  }\n"                                                                                                  // 10
    "  collect(player, coin) {\n"                                                                            // 11
    "    coin.destroy();\n"                                                                                  // 12
    "    this.sound.play('coin');\n"                                                                         // 13
    "  }\n"                                                                                                  // 14
    "  hurt() {\n"                                                                                           // 15
    "    this.sound.play('ouch');\n"                                                                         // 16
    "  }\n"                                                                                                  // 17
    "  jump() {\n"                                                                                           // 18
    "    this.player.setVelocityY(-320);\n"                                                                  // 19
    "  }\n"                                                                                                  // 20
    "}\n";

void sound_map_tests() {
    const auto root = game_folder("sound");
    write_file(root / "src" / "scenes" / "Game.js", kPhaserScene);
    write_file(root / "assets" / "audio" / "sfx" / "coin.wav", "RIFF");
    write_file(root / "assets" / "audio" / "music" / "theme.ogg", "OggS");
    // (code the studio does not read)
    write_file(root / "node_modules" / "lib" / "index.js", "function win() {}\n");

    expect(game_code_files(root).size() == 1, "the game's code is its own files, not node_modules");
    auto map = read_sound_map(root);
    expect(map.moments.size() == 4, "four moments: music, collect, hurt and jump (found " + std::to_string(map.moments.size()) + ")");
    const auto* music = moment_named(map, "music");
    expect(music && music->key == "theme" && music->cue == "assets/audio/music/theme.ogg" && music->exists, "the theme is the music, and its file is there");
    expect(music->where == "src/scenes/Game.js:8", "where the music is played: " + music->where);
    const auto* collect = moment_named(map, "collect");
    expect(collect && collect->key == "coin" && collect->cue == "assets/audio/sfx/coin.wav" && collect->exists, "a sound is named for the function it is played in");
    expect(collect->where == "src/scenes/Game.js:13", "where the coin is played: " + collect->where);
    const auto* hurt = moment_named(map, "hurt");
    expect(hurt && hurt->key == "ouch" && hurt->cue == "assets/audio/sfx/ouch.wav" && !hurt->exists && !hurt->silent(), "a cue the code plays whose file is missing");
    const auto* jump = moment_named(map, "jump");
    expect(jump && jump->silent() && jump->where == "src/scenes/Game.js:18", "the jump plays nothing");
    expect(map.silent == 1, "one silent moment");
    expect(!moment_named(map, "walk"), "an animation that is played is no sound");
    expect(!moment_named(map, "win"), "and node_modules is not the game");

    const auto prompt = silent_moments_prompt(map);
    expect(prompt.rfind("sfx ", 0) == 0 && prompt.find("jump (src/scenes/Game.js:18)") != std::string::npos, "the request names the silent moment and its place: " + prompt);
    expect(prompt.find("hurt") == std::string::npos, "and no moment that plays something");

    // The person gives the jump a cue and a level; the map file keeps it.
    for (auto& moment : map.moments) {
        if (moment.moment != "jump") continue;
        moment.cue = "assets/audio/sfx/jump.wav", moment.level_db = -6, moment.has_level = true;
    }
    expect(write_sound_map(root, map).empty(), "the map is written");
    expect(sound_map_file(root) == root / "data" / "sounds.json", "to data/sounds.json");
    auto again = read_sound_map(root);
    expect(again.moments.size() == 4, "the map read again has the same moments (found " + std::to_string(again.moments.size()) + ")");
    jump = moment_named(again, "jump");
    expect(jump && jump->cue == "assets/audio/sfx/jump.wav" && jump->has_level && jump->level_db == -6 && !jump->exists, "the jump's cue and level come back, the file not yet there");
    expect(jump->where == "src/scenes/Game.js:18", "and the code still says where the jump is");
    expect(again.silent == 0 && silent_moments_prompt(again).empty(), "no moment is silent now, and nothing is asked for");
    music = moment_named(again, "music");
    expect(music && music->key == "theme" && music->where == "src/scenes/Game.js:8" && !music->has_level, "a moment with no level set has none");
    write_file(root / "assets" / "audio" / "sfx" / "jump.wav", "RIFF");
    again = read_sound_map(root);
    expect(moment_named(again, "jump")->exists, "once the file is made, it is there");

    // The mix: the theme at -14, the coin 1 dB above it, the ouch well above, the jump at -6 with -6 of gain.
    const std::map<std::string, double> levels = {{"assets/audio/music/theme.ogg", -14.0}, {"assets/audio/sfx/coin.wav", -13.0},
                                                  {"assets/audio/sfx/ouch.wav", -8.0}, {"assets/audio/sfx/jump.wav", -6.0}};
    const auto mix = sound_mix(again, levels, -12.0);
    expect(mix.size() == 1 && mix[0].has_bed && mix[0].bed_db == -14.0 && mix[0].lines.size() == 4 && mix[0].lines[0].bed, "one bed, the music, against three effects");
    const auto line_of = [&](const std::string& word) -> const MixLine& {
        for (const auto& line : mix[0].lines) if (line.moment == word) return line;
        throw std::runtime_error("the mix has no " + word);
    };
    expect(line_of("collect").buried && !line_of("collect").hot && line_of("collect").words.find("The music buries the collect") != std::string::npos, "the music buries the coin: " + line_of("collect").words);
    expect(!line_of("hurt").buried && line_of("hurt").hot, "the ouch is heard, and is hotter than the lock");
    expect(std::fabs(line_of("jump").level_db + 12.0) < 1e-9 && line_of("jump").buried && !line_of("jump").hot, "the map's gain counts: the jump sits 2 dB above the music");
    expect(!line_of("music").hot && !line_of("music").buried && mix[0].flagged == 3, "three lines flagged, the bed not one of them");
    expect(sound_mix(again, {}, -12.0)[0].flagged == 0, "nothing measured, nothing flagged");
    expect(sound_mix(again, levels, 0)[0].flagged == 2, "no lock, nothing hot");
    expect(sound_mix({}, levels, -12.0).empty(), "no cues, no mix");

    // A game with a map of its own under assets/audio, and code in another engine.
    const auto godot = game_folder("sound-godot");
    write_file(godot / "assets" / "audio" / "map.json", R"({"moments":[{"moment":"win","cue":"assets/audio/fanfare.ogg","level":-3}]})");
    write_file(godot / "player.gd",
        "func _on_coin_collected():\n"
        "\tscore += 1\n"
        "\n"
        "func die():\n"
        "\t$Player.stream = load(\"res://assets/audio/sfx/thud.ogg\")\n"
        "\t$Player.play()\n");
    const auto other = read_sound_map(godot);
    expect(sound_map_file(godot) == godot / "assets" / "audio" / "map.json", "the map a game keeps under assets/audio is read");
    const auto* win = moment_named(other, "win");
    expect(win && win->where.empty() && win->has_level && win->level_db == -3 && !win->exists, "a moment only the map file names has no place in the code");
    const auto* lose = moment_named(other, "lose");
    expect(lose && lose->key == "res://assets/audio/sfx/thud.ogg" && lose->cue == "assets/audio/sfx/thud.ogg" && !lose->exists && lose->where == "player.gd:5", "Godot's load is a sound played, in the function that dies");
    const auto* coin = moment_named(other, "collect");
    expect(coin && coin->silent() && coin->where == "player.gd:1" && other.silent == 1, "and the coin that is collected plays nothing");
}

void build_tests() {
    const auto root = game_folder("builds");
    expect(read_builds(root).empty(), "no builds yet");
    BuildEntry first;
    first.checkpoint = "c1", first.when = 1797700000, first.title = "The player jumps", first.files = 3;
    expect(record_build(root, first) == 1, "the first build is number 1");
    BuildEntry second;
    second.checkpoint = "c2", second.when = 1797700600, second.title = "Coins", second.files = 5;
    expect(record_build(root, second) == 2, "the second is number 2");
    first.title = "The player jumps, with coyote time", first.files = 4;
    expect(record_build(root, first) == 1, "the same checkpoint is the same build");
    auto builds = read_builds(root);
    expect(builds.size() == 2 && builds[0].number == 1 && builds[0].title == "The player jumps, with coyote time" && builds[0].files == 4, "brought up to date, oldest first");
    expect(builds[0].flat == -1 && builds[0].photo.empty() && build_photo_path(root, builds[0]).empty(), "no photograph yet");

    // A photograph of 4 by 4: red, but for one blue pixel.
    std::vector<std::uint8_t> pixels(4 * 4 * 4, 255);
    for (size_t i = 0; i < 16; ++i) pixels[i * 4 + 1] = 0, pixels[i * 4 + 2] = 0;
    pixels[0] = 0, pixels[2] = 255;
    expect(set_build_photo(root, "c1", pixels.data(), 4, 4).empty(), "the photograph is kept");
    expect(!set_build_photo(root, "nowhere", pixels.data(), 4, 4).empty(), "but not for a checkpoint that is no build");
    expect(!set_build_photo(root, "c1", nullptr, 4, 4).empty(), "nor when there is no picture");
    expect(set_build_note(root, 2, "  more fun ").empty() && !set_build_note(root, 9, "no").empty(), "a note on a build that exists");
    builds = read_builds(root);
    expect(builds[0].photo == "build-0001.png" && std::fabs(builds[0].flat - 15.0 / 16.0) < 1e-9, "the entry names its photograph and how flat it is");
    const auto photo = build_photo_path(root, builds[0]);
    expect(photo == root / "notes" / "builds" / "build-0001.png" && fs::is_regular_file(photo), "the PNG is in notes/builds");
    expect(read_file(photo).compare(1, 3, "PNG") == 0, "and is a PNG");
    expect(builds[1].note == "more fun" && builds[1].photo.empty(), "the note is the person's words");
    first.title.clear();
    expect(record_build(root, first) == 1, "recorded again");
    builds = read_builds(root);
    expect(builds[0].photo == "build-0001.png" && builds[0].title == "The player jumps, with coyote time", "its photograph and its line stay");
    BuildEntry sneaky = builds[0];
    sneaky.photo = "../../secret.png";
    expect(build_photo_path(root, sneaky) == root / "notes" / "builds" / "secret.png", "a photograph is always in the builds' folder");

    // 400 kept: the oldest go, with their photographs, and no number comes back.
    for (int i = 0; i < 400; ++i) {
        BuildEntry more;
        more.checkpoint = "m" + std::to_string(i), more.when = 1797701000 + i, more.title = "Build";
        expect(record_build(root, more) == 3 + i, "numbers go on in order");
    }
    builds = read_builds(root);
    expect(builds.size() == 400 && builds.front().number == 3 && builds.back().number == 402, "400 builds are kept, the newest");
    expect(!fs::exists(photo), "the photograph of a build that was dropped is removed");
    BuildEntry last;
    expect(record_build(root, last) == 403 && read_builds(root).back().when > 0, "a build with no checkpoint is a new one, dated now");
}

void control_tests() {
    const auto root = game_folder("controls");
    expect(!read_controls(root).found, "no controls.json yet");
    write_file(root / "src" / "scenes" / "Game.js",
        "create() {\n"
        "  this.cursors = this.input.keyboard.createCursorKeys();\n"
        "  this.jumpKey = this.input.keyboard.addKey('SPACE');\n"
        "  this.pauseKey = this.input.keyboard.addKey(Phaser.Input.Keyboard.KeyCodes.ESC);\n"
        "}\n"
        "window.addEventListener('keydown', (e) => {\n"
        "  if (e.code === 'KeyX') shoot();\n"
        "  if (e.key === 'ArrowLeft' || e.key === 'a') player.vx = -1;\n"
        "});\n");
    const auto guessed = guess_controls(root);
    const auto keys_of = [&](const std::string& action) {
        std::string out;
        for (const auto& control : guessed) if (control.action == action) for (const auto& key : control.keys) out += key + " ";
        return out;
    };
    expect(guessed.size() == 4, "four actions guessed (found " + std::to_string(guessed.size()) + ")");
    expect(std::all_of(guessed.begin(), guessed.end(), [](const GameControl& control) { return control.guessed; }), "each marked as a guess");
    expect(keys_of("move") == "Arrows Left A ", "the cursor keys and the keys that go left move: " + keys_of("move"));
    expect(keys_of("jump") == "Space " && keys_of("pause") == "Esc " && keys_of("shoot") == "X ", "the keys the code names, with what the line says they do");
    expect(controls_line(guessed) == "Arrows/A move \xC2\xB7 Space jump \xC2\xB7 Esc pause \xC2\xB7 X shoot", "the guess as a line: " + controls_line(guessed));

    write_file(root / "data" / "controls.json", R"({"controls":[{"action":"Dash","keys":"Shift"}]})");
    expect(read_controls(root).found && read_controls(root).controls.size() == 1, "data/controls.json is read when the root has none");
    write_file(root / "controls.json", R"({"controls":[
        {"action":"Move","keys":["ArrowLeft","ArrowRight"],"pad":["Left stick"]},
        {"action":"Jump","keys":["Space","W"],"pad":["A"]},
        {"action":"Pause","keys":["Escape"]},
        {"action":"Rumble","keys":[],"pad":["B"]}]})");
    const auto controls = read_controls(root);
    expect(controls.found && controls.controls.size() == 4, "controls.json at the root is the one read");
    expect(controls.controls[1].action == "Jump" && controls.controls[1].keys.size() == 2 && controls.controls[1].pad == std::vector<std::string>{"A"} && !controls.controls[1].guessed, "an action, its keys and its pad button");
    expect(controls_line(controls.controls) == "Arrows move \xC2\xB7 Space/W jump \xC2\xB7 Esc pause \xC2\xB7 pad B rumble", "the line the Stage shows: " + controls_line(controls.controls));
    std::vector<GameControl> many;
    for (int i = 0; i < 9; ++i) many.push_back({"act" + std::to_string(i), {std::string(1, static_cast<char>('A' + i))}, {}, false});
    const auto line = controls_line(many);
    expect(line.find("F act5") != std::string::npos && line.find("act6") == std::string::npos, "six actions at most");
    expect(controls_line({}).empty(), "no controls, no line");
    expect(controls_prompt().find("engine-engineer") != std::string::npos && controls_prompt().find("controls.json") != std::string::npos, "the request names who writes what");

    const auto godot = game_folder("controls-godot");
    write_file(godot / "player.gd", "func _physics_process(delta):\n\tif Input.is_action_just_pressed(\"jump\"):\n\t\tjump()\n\tif Input.is_action_pressed(\"ui_left\"):\n\t\tvelocity.x = -SPEED\n");
    const auto actions = guess_controls(godot);
    expect(actions.size() == 2 && actions[0].action == "jump" && actions[0].keys.empty() && actions[1].action == "move" && actions[1].keys == std::vector<std::string>{"Left"}, "Godot's actions: the game's own has no key in the code, the engine's has");
    expect(controls_line(actions) == "Left move", "and only what has a key is shown");
}

void play_tests() {
    const auto root = game_folder("plays");
    expect(read_own_runs(root).empty() && read_moment_notes(root).empty(), "nothing played yet");
    OwnRun run;
    run.seconds = 12.4, run.end = "fell", run.build = 14;
    run.points = {{0.0f, 40.0f, 300.0f}, {0.1f, 44.0f, 298.0f}, {12.4f, 610.0f, 720.0f}};
    expect(append_own_run(root, run).empty(), "a play is kept");
    run.seconds = 30, run.end = "something else", run.points = {{0.0f, 40.0f, 300.0f}}, run.build = 0;
    expect(append_own_run(root, run).empty(), "and another");
    const auto text = read_file(own_runs_file(root));
    expect(own_runs_file(root) == root / "notes" / "playtests" / "yours.jsonl" && std::count(text.begin(), text.end(), '\n') == 2, "one line a play, in yours.jsonl");
    expect(text.find("\"strategy\":\"you\"") != std::string::npos && text.find("\"by\":\"you\"") != std::string::npos && text.find("[0.1,44.0,298.0]") != std::string::npos, "marked as the person's, the points as they were: " + text);
    const auto runs = read_own_runs(root);
    expect(runs.size() == 2 && runs[0].run == 1 && runs[1].run == 2, "numbered in order, newest last");
    expect(runs[0].end == "fell" && runs[0].seconds == 12.4 && runs[0].build == 14 && runs[0].points.size() == 3 && runs[0].points[2][1] == 610.0f && runs[0].when > 0, "a play comes back as it was");
    expect(runs[1].end == "quit" && runs[1].build == 0, "an end that is none of the three is a quit");
    // (the same lines as the playtester's: the ghost reader takes them)
    const auto ghosts = read_ghost_runs(root, own_runs_file(root));
    expect(ghosts.runs.size() == 2 && ghosts.runs[0].strategy == "you" && ghosts.runs[0].end == "fell", "the person's plays are ghost runs too");
    for (int i = 0; i < 205; ++i) append_own_run(root, run);
    const auto many = read_own_runs(root);
    expect(many.size() == 200 && many.back().run == 207 && many.front().run == 8, "the newest 200 are read");

    MomentNote note;
    note.when = 1797700000, note.build = 14, note.seconds = 12, note.x = 0.1, note.y = 0.5;
    note.words = "this jump is too far", note.photo = "moment-1.png";
    expect(add_moment_note(root, note).empty(), "a note is kept");
    expect(moment_note_prompt(note) == "While playing build 14, 12 s in, at the left of the screen: this jump is too far. The picture of that moment is notes/playtests/moment-1.png.", "what the crew is told: " + moment_note_prompt(note));
    MomentNote later;
    later.when = 1797700100, later.seconds = 3.5, later.x = 0.9, later.y = 0.9, later.words = "Why does it stop here?";
    expect(add_moment_note(root, later).empty(), "and a later one");
    const auto notes = read_moment_notes(root);
    expect(notes.size() == 2 && notes[0].words == "Why does it stop here?" && notes[1].photo == "moment-1.png" && notes[1].build == 14 && notes[1].x == 0.1, "newest first, each as it was");
    expect(moment_note_prompt(later) == "While playing the game, 3.5 s in, at the bottom right of the screen: Why does it stop here?", "no build, no picture: " + moment_note_prompt(later));
    MomentNote bare;
    bare.words = "nice";
    expect(moment_note_prompt(bare) == "While playing the game: nice.", "a place that is not known is not said");
    bare.x = 0.5, bare.y = 0.5, bare.build = 2;
    expect(moment_note_prompt(bare) == "While playing build 2, in the middle of the screen: nice.", "the middle is the middle");
    write_file(root / "notes" / "playtests" / "moment-1.png", "png");
    for (int i = 0; i < 200; ++i) add_moment_note(root, bare);
    expect(read_moment_notes(root).size() == 200 && !fs::exists(root / "notes" / "playtests" / "moment-1.png"), "200 notes are kept; the picture of a dropped one goes");
}

void runtime_tests() {
    GameRuntime runtime;
    expect(runtime_line(runtime) == "no errors", "nothing measured, nothing wrong");
    expect(crash_prompt(runtime).empty(), "and nothing to tell the crew");
    add_console_line(runtime, "log", "Phaser v3.80 ready", "phaser.js", 10);
    add_console_line(runtime, "warning", "Texture missing", "game.js", 7);
    add_console_line(runtime, "log", "stellar:fps 58.2 41.0 117", "", 0);
    add_console_line(runtime, "log", "stellar:load 1258291 840", "", 0);
    expect(runtime.errors.empty() && runtime.fps_average == 58.2 && runtime.fps_low == 41.0 && runtime.frames == 117 && runtime.load_bytes == 1258291 && runtime.load_ms == 840, "the probe's lines are figures, a log is no error");
    expect(runtime_line(runtime) == "58 fps (low 41) \xC2\xB7 1.2 MB \xC2\xB7 no errors", "the line: " + runtime_line(runtime));
    add_console_line(runtime, "error", "Uncaught TypeError: player is undefined", "http://localhost:5173/src/game.js", 42);
    add_console_line(runtime, "ERROR", "Uncaught TypeError: player is undefined", "http://localhost:5173/src/game.js", 42);
    expect(runtime.errors.size() == 1 && runtime.errors[0].count == 2, "the same error from the same place counts up");
    expect(runtime_line(runtime) == "58 fps (low 41) \xC2\xB7 1.2 MB \xC2\xB7 1 error", "one error");
    add_console_line(runtime, "log", "Uncaught (in promise) Error: no level", "loader.js", 3);
    add_console_line(runtime, "severe", "Failed to load resource", "", 0);
    add_console_line(runtime, "error", "Uncaught TypeError: player is undefined", "http://localhost:5173/src/game.js", 43);
    expect(runtime.errors.size() == 4, "an uncaught one at any level, a severe one, and another line are errors of their own");
    expect(runtime_line(runtime).find("4 errors") != std::string::npos, "four errors");
    const auto told = crash_prompt(runtime);
    expect(told.find("Uncaught TypeError: player is undefined (http://localhost:5173/src/game.js:42)") != std::string::npos && told.find("2 times") != std::string::npos, "the crew is told the first error and its place: " + told);
    GameRuntime light;
    add_console_line(light, "log", "stellar:fps 60 59", "", 0);
    add_console_line(light, "log", "stellar:load 20480 120", "", 0);
    add_console_line(light, "error", "stellar:fps nonsense", "", 0);
    expect(runtime_line(light) == "60 fps (low 59) \xC2\xB7 20 KB \xC2\xB7 no errors", "a small game: " + runtime_line(light));
    const auto probe = runtime_probe_js();
    expect(probe.find("requestAnimationFrame") != std::string::npos && probe.find("getEntriesByType('resource')") != std::string::npos, "the probe measures frames and the page's bytes");
    expect(probe.find("'stellar:fps '") != std::string::npos && probe.find("'stellar:load '") != std::string::npos && probe.find("2000") != std::string::npos, "and says the two lines after two seconds");
}

} // namespace

void lay_out_tests() {
    const auto root = fs::temp_directory_path() / ("stellar-builds-tests-" + std::to_string(::getpid())) / "layout";
    fs::remove_all(root);
    write_file(root / "src" / "game.js", "const JUMP = 300;\n");
    write_file(root / "index.html", "<script src=src/game.js></script>\n");
    write_file(root / "node_modules" / "lib" / "index.js", "heavy\n");
    CheckpointStore store(root);
    const auto first = store.begin("Build one");
    write_file(root / "src" / "game.js", "const JUMP = 420;\n");
    store.finish(first, "complete");
    ::sleep(1);   // (tasks are told apart by the second they began)
    const auto second = store.begin("Build two");
    write_file(root / "src" / "game.js", "const JUMP = 500;\n");
    write_file(root / "src" / "enemy.js", "enemy\n");
    fs::remove(root / "index.html");
    store.finish(second, "complete");
    expect(store.checkpoints().size() == 2, "two tasks are kept");
    expect(store.checkpoints().front().id == second, "the newest first");

    const auto into = root.parent_path() / "layout-old";
    expect(lay_out_build(root, store, first, into).empty(), "the first build is laid out");
    expect(read_file(into / "src" / "game.js") == "const JUMP = 420;\n", "a file is as the build left it");
    expect(!fs::exists(into / "src" / "enemy.js"), "what a later task added is not there");
    expect(fs::exists(into / "index.html"), "what a later task removed is back");
    expect(fs::is_symlink(into / "node_modules") && fs::exists(into / "node_modules" / "lib" / "index.js"), "node_modules is borrowed, not copied");
    expect(!fs::exists(into / ".stellar"), "the checkpoints are not copied");
    expect(read_file(root / "src" / "game.js") == "const JUMP = 500;\n", "and the game itself is untouched");
    expect(lay_out_build(root, store, second, into).empty() && read_file(into / "src" / "game.js") == "const JUMP = 500;\n", "the latest is the game as it is");
    expect(!lay_out_build(root, store, "nothing", into).empty(), "a build Stellar keeps nothing of is refused");
    expect(!lay_out_build(root, store, first, root).empty(), "and never over the game");

    bool named = false;
    expect(command_at_port("python3 -m http.server 8731", 9100, named) == "export PORT=9100\npython3 -m http.server 9100" && named, "a port the command names is replaced");
    expect(command_at_port("vite --port=5173 --host", 9100, named) == "export PORT=9100\nvite --port=9100 --host" && named, "after an equals sign too");
    expect(command_at_port("npm run dev", 9100, named) == "export PORT=9100\nnpm run dev" && !named, "a command that names none is only told PORT");
    expect(command_at_port("node server.js --seed 20261220", 9100, named).find("20261220") != std::string::npos && !named, "a long number is not a port");
}

int main() {
    const std::pair<const char*, void (*)()> tests[] = {
        {"lay out", lay_out_tests}, {"sound map", sound_map_tests}, {"builds", build_tests}, {"controls", control_tests}, {"plays", play_tests}, {"runtime", runtime_tests}};
    int failed = 0;
    for (const auto& [name, test] : tests) {
        try {
            test();
        } catch (const std::exception& error) {
            std::cerr << "FAILED " << name << ": " << error.what() << '\n';
            ++failed;
        }
    }
    std::error_code error;
    fs::remove_all(fs::temp_directory_path() / ("stellar-builds-tests-" + std::to_string(::getpid())), error);
    if (failed) return 1;
    std::cout << "All builds tests passed\n";
    return 0;
}
