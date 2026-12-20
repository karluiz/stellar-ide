// A level as text (core/level): reading and writing the file, painting, the checks, the data the game loads,
// bringing a Tiled map in, the playtest's marks, the command.
#include "level.hpp"
#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unistd.h>

namespace {

using namespace stellar;

void expect(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// Three gaps of two cells: the first over a pit one can climb out of, the second over nothing, the
// third over water.
const char* kFirst =
    "# The first gap\n"
    "size 24 8\n"
    "cell 16\n"
    "\n"
    "tile # ground solid\n"
    "tile ~ water deadly\n"
    "thing S start\n"
    "thing G goal\n"
    "thing e enemy\n"
    "\n"
    "rows\n"
    "........................\n"
    "........................\n"
    "........................\n"
    "........................\n"
    "..S...........e.......G.\n"
    "######..####..#####~~###\n"
    "######..####..##########\n"
    "############..##########\n";

const char* kRoom =
    "# The key room\n"
    "size 8 5\n"
    "tile # wall solid\n"
    "thing S start\n"
    "thing G goal\n"
    "thing k key\n"
    "rows\n"
    "########\n"
    "#S.#..G#\n"
    "#..#...#\n"
    "#.k....#\n"
    "########\n";

const LevelCheck& check(const std::vector<LevelCheck>& checks, const std::string& id) {
    for (const auto& one : checks) if (one.id == id) return one;
    throw std::runtime_error("no check " + id);
}

bool says(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

LevelPhysics jump(int up, int across) {
    LevelPhysics out;
    out.jump_cells_up = up, out.jump_cells_across = across;
    return out;
}

void format_tests() {
    const auto level = parse_level(kFirst, "the-first-gap");
    expect(level.problems.empty(), "the level reads: " + (level.problems.empty() ? std::string() : level.problems[0]));
    expect(level.name == "the-first-gap" && level.title == "The first gap", "name and title");
    expect(level.width == 24 && level.height == 8 && level.cell == 16, "size and cell");
    expect(level.tiles.size() == 2 && level.tiles[0].solid && !level.tiles[0].deadly && level.tiles[1].deadly && !level.tiles[1].solid, "the tiles, with what they do");
    expect(level.things.size() == 3 && level.things[2].what == "enemy", "the things");
    expect(level.rows.size() == 8 && level.at(2, 4) == 'S' && level.at(0, 5) == '#' && level.at(-1, 0) == '.' && level.at(0, 99) == '.', "the rows, and nothing outside");
    expect(level.solid(0, 5) && !level.solid(2, 4) && level.deadly(19, 5) && !level.solid(19, 5) && !level.solid(0, 8), "solid and deadly by cell");
    expect(level_text(level) == kFirst, "the text is written as it was read");
    expect(level_text(parse_level(level_text(level), "x")) == level_text(level), "and reads back the same");

    // What a file gets wrong is said with its line, and the level is still a whole grid.
    const auto bad = parse_level("# Bad\nsize 4 2\nwobble 3\ntile # ground solid sticky\ntile # other\nthing .. start\nrows\n##\n#?..\n", "bad");
    const auto all = [&] { std::string out; for (const auto& one : bad.problems) out += one + "\n"; return out; }();
    expect(says(all, "Line 3: does not know `wobble`"), "an unknown word: " + all);
    expect(says(all, "Line 4:") && says(all, "sticky"), "an unknown word of a tile");
    expect(says(all, "Line 5: the letter # is already taken"), "a letter twice");
    expect(says(all, "Line 6: thing takes one letter"), "a thing without a letter");
    expect(says(all, "Line 8: the row has 2 letters, the level is 4 wide"), "a short row");
    expect(says(all, "Line 9: no tile or thing has the letter ?"), "an unknown letter");
    expect(bad.rows.size() == 2 && bad.rows[0] == "##.." && bad.rows[1] == "#?..", "short rows are filled");
    expect(!parse_level("# Nothing\nsize 3 3\n", "n").problems.empty(), "no rows is said");
    expect(says(parse_level("size 3 1\nrows\n...\n...\n", "n").problems.at(0), "2 rows, its size says 1"), "too many rows is said");
    const auto unsized = parse_level("tile # g solid\nrows\n###\n#\n", "u");
    expect(unsized.width == 3 && unsized.height == 2 && unsized.rows[1] == "#.." && unsized.title == "u" && unsized.problems.size() == 1, "without a size the rows give it, and it is said");
    expect(parse_level("size 2 1\ntile # hash solid\nrows\n# \n", "h").rows[0] == "#.", "a # after rows is a tile, not a comment");

    const auto fresh = parse_level(new_level_text("Marsh one", 0, 0), "marsh-one");
    expect(fresh.problems.empty() && fresh.width == 40 && fresh.height == 12 && fresh.title == "Marsh one", "a new level reads");
    int x = 0, y = 0, gx = 0, gy = 0;
    expect(level_start(fresh, x, y) && x == 2 && y == 10 && level_goal(fresh, gx, gy) && gx == 37 && gy == 10, "with a start and a goal on its floor");
    const auto tiny = parse_level(new_level_text("", 1, 1), "tiny");
    expect(tiny.problems.empty() && tiny.rows[0] == "S", "even at one cell");
}

void paint_tests() {
    auto level = parse_level(kFirst, "the-first-gap");
    expect(set_level_cell(level, 6, 5, '#') && level.at(6, 5) == '#', "a tile is painted");
    expect(set_level_cell(level, 6, 5, '.') && level.at(6, 5) == '.', "and rubbed out");
    expect(!set_level_cell(level, 24, 0, '#') && !set_level_cell(level, 0, -1, '#'), "not outside the level");
    expect(!set_level_cell(level, 0, 0, 'Z'), "not a letter the level does not have");
    expect(set_level_cell(level, 4, 4, 'S') && level.at(4, 4) == 'S' && level.at(2, 4) == '.', "the start moves: there is one");
    expect(set_level_cell(level, 10, 4, 'G') && level.at(22, 4) == 'G', "a second goal leaves the first");
    int x = 0, y = 0;
    expect(level_start(level, x, y) && x == 4 && y == 4, "the start is found");
    expect(level_goal(level, x, y) && x == 10 && y == 4, "and the first goal");
    expect(level_things(level).size() == 4, "every thing of the rows");

    resize_level(level, 12, 10);
    expect(level.width == 12 && level.height == 10 && level.rows.size() == 10 && level.rows[9] == "............" && level.at(4, 4) == 'S', "larger keeps what is there");
    expect(!level_goal(level, x, y) || x == 10, "and smaller cuts what is past the edge");
    resize_level(level, 0, 9999);
    expect(level.width == 1 && level.height == 512, "within 1 and 512");
    const auto empty = parse_level("size 2 2\nrows\n..\n..\n", "e");
    expect(!level_start(empty, x, y) && !level_goal(empty, x, y), "no start, no goal");
}

void check_tests() {
    const auto level = parse_level(kFirst, "the-first-gap");
    auto checks = check_level(level, jump(3, 4));
    expect(checks.size() == 7, "seven checks");
    for (const auto& one : checks) expect(one.passes, "the level passes " + one.id + ": " + one.words);
    expect(level_checks_failing(checks) == 0, "nothing fails");
    expect(says(check(checks, "text").words, "24 by 8"), "text says the size");
    expect(says(check(checks, "ground").words, "ground"), "ground names what is under the start");
    expect(says(check(checks, "reach").words, "3 up and 4 across") && says(check(checks, "reach").words, "assumed") && check(checks, "reach").x == 22, "reach says the jump, and that it was assumed");
    expect(says(check(checks, "gaps").words, "3 gaps, the widest 2 cells at column 7, row 5") && check(checks, "gaps").x == 6 && check(checks, "gaps").y == 4, "the widest gap is named: " + check(checks, "gaps").words);
    expect(says(check(checks, "teaches").words, "first gap comes at column 7") && check(checks, "teaches").x == 6, "the first obstacle is named: " + check(checks, "teaches").words);

    // text
    checks = check_level(parse_level("# Bad\nsize 4 2\nwobble\nrows\n....\n....\n", "bad"), jump(3, 4));
    expect(!check(checks, "text").passes && says(check(checks, "text").words, "wobble"), "text fails on what the file gets wrong");

    // start
    const auto with = [&](int x, int y, char letter) {
        auto other = level;
        other.rows[static_cast<size_t>(y)][static_cast<size_t>(x)] = letter;
        return other;
    };
    checks = check_level(with(2, 4, '.'), jump(3, 4));
    expect(!check(checks, "start").passes && says(check(checks, "start").words, "No start"), "no start");
    expect(!check(checks, "ground").passes && !check(checks, "reach").passes && !check(checks, "teaches").passes, "and nothing that needs one passes");
    expect(check(checks, "gaps").passes, "the gaps are still read");
    checks = check_level(with(4, 4, 'S'), jump(3, 4));
    expect(!check(checks, "start").passes && says(check(checks, "start").words, "2 starts") && check(checks, "start").x == 4, "two starts");
    checks = check_level(with(22, 4, '.'), jump(3, 4));
    expect(!check(checks, "start").passes && says(check(checks, "start").words, "No goal") && !check(checks, "reach").passes, "no goal");

    // walls
    const auto buried = parse_level("size 5 4\ntile # ground solid\nthing S start\nthing G goal\nthing e enemy\nrows\n.....\nS.#.G\n##e##\n#####\n", "b");
    checks = check_level(buried, jump(3, 4));
    expect(!check(checks, "walls").passes && says(check(checks, "walls").words, "Enemy at column 3, row 3") && check(checks, "walls").x == 2 && check(checks, "walls").y == 2, "a thing shut inside a wall: " + check(checks, "walls").words);
    expect(check(checks, "reach").passes, "the goal past a one-cell step is reached");

    // ground
    auto hung = with(2, 4, '.');
    hung.rows[2][2] = 'S';
    checks = check_level(hung, jump(3, 4));
    expect(!check(checks, "ground").passes && says(check(checks, "ground").words, "hangs 2 cells"), "a start in the air: " + check(checks, "ground").words);
    expect(check(checks, "reach").passes, "it falls to the ground and goes on");
    auto over = with(2, 4, '.');
    over.rows[4][12] = 'S';
    checks = check_level(over, jump(3, 4));
    expect(!check(checks, "ground").passes && says(check(checks, "ground").words, "no ground"), "a start over nothing");
    expect(!check(checks, "reach").passes, "and it goes nowhere");

    // reach and gaps: a jump that crosses one cell does not cross two over nothing
    checks = check_level(level, jump(3, 1));
    expect(!check(checks, "reach").passes && says(check(checks, "reach").words, "cannot be reached") && check(checks, "reach").x == 11, "the player stops at the second gap: " + check(checks, "reach").words);
    expect(!check(checks, "gaps").passes && says(check(checks, "gaps").words, "The gap at column 13, row 5 is 2 cells wide; the jump crosses 1") && check(checks, "gaps").x == 12, "which is the gap named (the first is climbed out of): " + check(checks, "gaps").words);
    expect(level_checks_failing(checks) == 2, "two checks fail");
    expect(check_level(level, jump(3, 2)).at(4).passes, "a jump as wide as the gap crosses it");

    // reach: a wall as high as the jump is climbed, one higher is not
    const auto wall = parse_level("size 7 7\ntile # ground solid\nthing S start\nthing G goal\nrows\n.......\n.......\n...#..G\n...####\n...####\n.S.####\n#######\n", "w");
    expect(check(check_level(wall, jump(4, 4)), "reach").passes, "four up climbs four");
    expect(!check(check_level(wall, jump(3, 4)), "reach").passes, "three up does not");
    // a goal in the air is touched by a jump through it
    const auto air = parse_level("size 5 5\ntile # ground solid\nthing S start\nthing G goal\nrows\n.....\n...G.\n.....\nS....\n#####\n", "a");
    expect(check(check_level(air, jump(3, 4)), "reach").passes && !check(check_level(air, jump(1, 4)), "reach").passes, "a goal in the air");
    // a deadly tile in the way is not walked through
    const auto spikes = parse_level("size 6 3\ntile # ground solid\ntile ^ spikes deadly\nthing S start\nthing G goal\nrows\n######\nS.^..G\n######\n", "s");
    expect(!check(check_level(spikes, jump(3, 4)), "reach").passes, "no way through spikes under a ceiling");

    // teaches
    auto water = level;
    water.rows[5][4] = '~';
    checks = check_level(water, jump(3, 4));
    expect(!check(checks, "teaches").passes && says(check(checks, "teaches").words, "ends the try") && check(checks, "teaches").x == 4, "a first gap that kills: " + check(checks, "teaches").words);
    auto above = level;
    above.rows[0][3] = '~';
    checks = check_level(above, jump(3, 4));
    expect(!check(checks, "teaches").passes && says(check(checks, "teaches").words, "A deadly tile at column 4, row 1 comes before the first gap"), "a deadly tile before the first obstacle: " + check(checks, "teaches").words);
    const auto flat = parse_level(new_level_text("Flat", 40, 6), "flat");
    checks = check_level(flat, jump(3, 4));
    expect(!check(checks, "teaches").passes && says(check(checks, "teaches").words, "ask nothing"), "a first screen with nothing in it");
    expect(check(checks, "reach").passes && check(checks, "gaps").passes && says(check(checks, "gaps").words, "No gaps") && level_checks_failing(checks) == 1, "the rest of a flat level passes");
    // towards the goal, also when it is on the left
    const auto leftwards = parse_level("size 12 4\ntile # ground solid\nthing S start\nthing G goal\nrows\n............\n............\nG....#....S.\n############\n", "l");
    checks = check_level(leftwards, jump(3, 4));
    expect(check(checks, "teaches").passes && says(check(checks, "teaches").words, "first step comes at column 6"), "the first screen is read towards the goal: " + check(checks, "teaches").words);

    // top-down
    LevelPhysics walk;
    walk.topdown = true;
    const auto room = parse_level(kRoom, "room");
    checks = check_level(room, walk);
    for (const auto& one : checks) expect(one.passes, "the room passes " + one.id + ": " + one.words);
    expect(says(check(checks, "reach").words, "on foot") && says(check(checks, "gaps").words, "top-down"), "said as a top-down level");
    auto shut = room;
    shut.rows[3][3] = '#';
    checks = check_level(shut, walk);
    expect(!check(checks, "reach").passes && check(checks, "walls").passes, "a wall across the room: the goal is not reached");
    expect(check_level(room, jump(3, 4)).size() == 7, "the same room is read as a platformer too");
}

void physics_tests() {
    auto physics = level_physics({}, 16);
    expect(!physics.topdown && physics.jump_cells_up == 3 && physics.jump_cells_across == 4 && !physics.from_tuning, "no tuning: 3 up, 4 across, assumed");

    std::vector<TuningValue> tuning(3);
    tuning[0].name = "jump_velocity", tuning[0].value = 480;
    tuning[1].name = "gravity", tuning[1].value = 1200;
    tuning[2].name = "run_speed", tuning[2].value = 200;
    physics = level_physics(tuning, 16);
    // h = 480² / 2400 = 96 px = 6 cells; airtime = 0.8 s; across = 160 px = 10 cells
    expect(!physics.topdown && physics.from_tuning && physics.jump_cells_up == 6 && physics.jump_cells_across == 10, "the jump of tuning.json: " + std::to_string(physics.jump_cells_up) + " up, " + std::to_string(physics.jump_cells_across) + " across");
    physics = level_physics(tuning, 32);
    expect(physics.jump_cells_up == 3 && physics.jump_cells_across == 5, "in larger cells");

    tuning[0].name = "player.jump_speed", tuning[0].value = -480;
    tuning[2].name = "player.move_speed";
    physics = level_physics(tuning, 16);
    expect(physics.jump_cells_up == 6 && physics.jump_cells_across == 10, "by other names, in a section, upwards as a negative");

    tuning.pop_back();
    physics = level_physics(tuning, 16);
    expect(physics.jump_cells_up == 6 && physics.jump_cells_across == 4 && physics.from_tuning, "no speed: the height is known, the reach assumed");
    tuning.pop_back();
    physics = level_physics(tuning, 16);
    expect(!physics.topdown && physics.jump_cells_up == 6 && physics.jump_cells_across == 4 && physics.from_tuning, "a jump speed without gravity falls as most web engines make it fall");
    tuning.push_back({});
    tuning[1].name = "gravity_fall", tuning[1].value = 1.5;
    expect(level_physics(tuning, 16).jump_cells_up == 6, "a gravity of 1.5 is a multiplier, not an acceleration");
    tuning.pop_back();
    tuning[0].name = "jump_height", tuning[0].value = 40;
    expect(level_physics(tuning, 16).jump_cells_up == 2, "a jump's height, said outright");

    std::vector<TuningValue> walk(2);
    walk[0].name = "move_speed", walk[0].value = 120;
    walk[1].name = "feel.shake", walk[1].value = 0.3;
    physics = level_physics(walk, 16);
    expect(physics.topdown, "values, and no jump or gravity among them: top-down");
    tuning[0].name = "jump_velocity", tuning[0].value = 10;
    tuning.push_back({});
    tuning[1].name = "gravity", tuning[1].value = 2000;
    expect(level_physics(tuning, 16).jump_cells_up == 1, "never less than a cell");
}

void pack_tests() {
    const auto level = parse_level(kFirst, "the-first-gap");
    const auto data = nlohmann::json::parse(level_json(level));
    expect(data["name"] == "the-first-gap" && data["title"] == "The first gap" && data["width"] == 24 && data["height"] == 8 && data["cell"] == 16, "the level's size");
    const auto& tiles = data["layers"]["tiles"];
    expect(tiles.size() == 8 && tiles[0].size() == 24, "a row of names a row of the level");
    expect(tiles[5][0] == "ground" && tiles[4][0].is_null() && tiles[5][19] == "water" && tiles[4][2].is_null(), "tiles by name, null where there is none (a thing is not a tile)");
    expect(data["layers"]["solid"][5][0] == true && data["layers"]["solid"][5][19] == false && data["layers"]["solid"][4][0] == false, "what blocks");
    expect(data["layers"]["deadly"][5][19] == true && data["layers"]["deadly"][5][0] == false, "what ends a try");
    const auto& things = data["things"];
    expect(things.size() == 3 && things[0]["name"] == "start" && things[0]["x"] == 32 && things[0]["y"] == 64 && things[0]["col"] == 2 && things[0]["row"] == 4, "things in pixels and in cells");
    expect(things[1]["name"] == "enemy" && things[2]["name"] == "goal" && things[2]["x"] == 352, "in the order of the rows");
    const auto none = nlohmann::json::parse(level_json(parse_level("size 2 1\nrows\n..\n", "none")));
    expect(none["things"].empty() && none["layers"]["tiles"][0][1].is_null(), "an empty level packs too");
}

void file_tests() {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("stellar-level-tests-" + std::to_string(getpid()));
    fs::remove_all(root);
    fs::create_directories(root / "src" / "levels");
    expect(levels_folder(root) == root / "src" / "levels", "levels in src/ when the game keeps them there");
    write_file(root / "src" / "levels" / "zeta.level", kRoom);
    fs::create_directories(root / "levels");
    expect(levels_folder(root) == root / "levels", "levels/ first");
    write_file(root / "levels" / "the-first-gap.level", kFirst);
    write_file(root / "levels" / "notes.txt", "not a level");

    const auto files = level_files(root);
    expect(files.size() == 2 && files[0].stem() == "the-first-gap" && files[1].stem() == "zeta", "the levels are found, by name");
    const auto level = read_level(files[0]);
    expect(level.name == "the-first-gap" && level.file == files[0] && level.problems.empty(), "read");
    expect(!read_level(root / "levels" / "gone.level").problems.empty(), "a file that is not there is a problem, not a throw");

    expect(level_file_name(root, "The first gap!") == "the-first-gap-2" && level_file_name(root, "Marsh  One") == "marsh-one" && level_file_name(root, "??") == "level", "file names");

    expect(level_export_stale(level), "no data yet");
    expect(export_level(level).empty(), "the data is written");
    expect(fs::is_regular_file(root / "levels" / "the-first-gap.json") && !level_export_stale(level), "beside the level");
    expect(nlohmann::json::parse(read_file(root / "levels" / "the-first-gap.json"))["width"] == 24, "and it is the level");
    fs::last_write_time(files[0], fs::last_write_time(root / "levels" / "the-first-gap.json") + std::chrono::seconds(5));
    expect(level_export_stale(level), "stale once the text is newer");
    expect(!export_level(Level{}).empty(), "a level without a file is not written");
    expect(level_files(root).size() == 2, "the data is not taken for a level");
    fs::remove_all(root);
}

void import_tests() {
    // 4 by 3: a floor of tile 1, one of them tile 2 turned over; a start, a goal, an enemy, and an object with no name.
    const char* map = R"({
        "orientation": "orthogonal", "infinite": false, "width": 4, "height": 3, "tilewidth": 16, "tileheight": 16,
        "layers": [
            {"type": "imagelayer", "name": "sky"},
            {"type": "tilelayer", "name": "Ground", "width": 4, "height": 3, "data": [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2684354562, 1]},
            {"type": "tilelayer", "name": "Decor", "width": 4, "height": 3, "data": [9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9]},
            {"type": "objectgroup", "name": "Things", "objects": [
                {"name": "start", "point": true, "x": 8, "y": 20},
                {"name": "Goal", "x": 48, "y": 16, "width": 16, "height": 16},
                {"name": "", "type": "Marsh Crab", "x": 24, "y": 20, "point": true},
                {"name": "", "x": 2, "y": 2},
                {"name": "far", "x": 400, "y": 2}
            ]}
        ]})";
    const auto got = import_tiled_json("From Tiled", map);
    expect(got.problem.empty(), "the map is read: " + got.problem);
    expect(got.width == 4 && got.height == 3 && got.tiles == 2 && got.cells == 4 && got.things == 3 && got.dropped == 2, "what came in is counted");
    const auto level = parse_level(got.text, "from-tiled");
    expect(level.problems.empty(), "the text it becomes is a level: " + (level.problems.empty() ? std::string() : level.problems[0]));
    expect(level.title == "From Tiled" && level.width == 4 && level.height == 3 && level.cell == 16, "of the map's size");
    expect(level.tiles.size() == 2 && level.tiles[0].letter == 'a' && level.tiles[0].name == "tile-1" && level.tiles[1].letter == 'b' && level.tiles[1].name == "tile-2", "gids become letters, without how they are turned");
    expect(level.tiles[0].solid && level.tiles[1].solid, "a layer named Ground blocks");
    expect(level.rows[0] == "...." && level.rows[1] == "@0.*" && level.rows[2] == "aaba", "the rows: " + level.rows[1] + " / " + level.rows[2]);
    expect(level.thing('@')->what == "start" && level.thing('*')->what == "goal" && level.thing('0')->what == "marsh-crab", "the objects, by name");
    expect(says(got.notes, "tile-<gid>") && says(got.notes, "no name") && says(got.notes, "outside the map") && !says(got.notes, "which tiles block"), "what the person should know: " + got.notes);
    const auto checks = check_level(level, jump(3, 4));
    expect(check(checks, "reach").passes && check(checks, "ground").passes, "and it plays");

    // Solid from the tileset; no start and no goal.
    const auto plain = import_tiled_json("", R"({"width": 2, "height": 1, "tilewidth": 8, "layers": [{"type": "tilelayer", "name": "Layer 1", "data": [5, 6]}],
        "tilesets": [{"firstgid": 5, "tiles": [{"id": 1, "properties": [{"name": "solid", "type": "bool", "value": true}, {"name": "deadly", "value": true}]}]}]})");
    const auto small = parse_level(plain.text, "s");
    expect(plain.problem.empty() && small.cell == 8 && small.title == "Layer 1" && !small.tiles[0].solid && small.tiles[1].solid && small.tiles[1].deadly, "the tileset says what blocks");
    expect(says(plain.notes, "named start") && says(plain.notes, "named goal"), "no start and no goal are said");
    const auto bare = import_tiled_json("", R"({"width": 1, "height": 1, "layers": [{"type": "tilelayer", "data": [3]}]})");
    expect(says(bare.notes, "which tiles block"), "nothing says what blocks, and that is said");

    // More tiles than letters.
    std::string many = R"({"width": 60, "height": 1, "tilewidth": 16, "layers": [{"type": "tilelayer", "name": "t", "data": [)";
    for (int i = 1; i <= 60; ++i) many += std::to_string(i) + (i < 60 ? "," : "");
    many += "]}]}";
    const auto crowd = import_tiled_json("Many", many);
    expect(crowd.tiles == 52 && crowd.dropped == 8 && crowd.cells == 52 && parse_level(crowd.text, "m").problems.empty() && says(crowd.notes, "8 tiles past the 52 letters"), "52 tiles get a letter");

    // What cannot be read says why.
    expect(import_tiled_json("x", "not json").text.empty() && !import_tiled_json("x", "not json").problem.empty(), "not a map");
    expect(says(import_tiled_json("x", R"({"orientation": "isometric", "layers": []})").problem, "isometric"), "not orthogonal");
    expect(says(import_tiled_json("x", R"({"infinite": true, "layers": []})").problem, "infinite"), "infinite");
    expect(says(import_tiled_json("x", R"({"width": 2, "height": 2, "layers": [{"type": "objectgroup", "objects": []}]})").problem, "no tile layer"), "no tile layer");
    expect(says(import_tiled_json("x", R"({"width": 2, "height": 2, "layers": [{"type": "tilelayer", "encoding": "base64", "data": "AAAA"}]})").problem, "CSV"), "encoded data");
    expect(says(import_tiled_json("x", R"({"width": 0, "height": 2, "layers": [{"type": "tilelayer", "data": []}]})").problem, "size"), "no size");
}

void mark_tests() {
    const auto level = parse_level(kFirst, "the-first-gap");
    GhostRuns runs;
    runs.width = 768, runs.height = 256;   // the playtester's units: twice the level's pixels
    runs.spots = {{200, 140, 5, "fell"}, {600, 40, 6, "hit"}, {208, 144, 2, "quit"}, {9999, -5, 1, "time"}};
    auto marks = level_marks(level, runs);
    expect(marks.size() == 3, "two spots of one cell are one mark");
    expect(marks[0].x == 6 && marks[0].y == 4 && marks[0].count == 7 && marks[0].why == "fell", "the first gap, 7 tries, most first");
    expect(marks[1].x == 18 && marks[1].y == 1 && marks[1].count == 6 && marks[1].why == "hit", "then the next");
    expect(marks[2].x == 23 && marks[2].y == 0 && marks[2].count == 1, "a spot outside is held to the edge");

    runs.width = runs.height = 0;
    runs.spots = {{100, 70, 3, "fell"}};
    marks = level_marks(level, runs);
    expect(marks.size() == 1 && marks[0].x == 6 && marks[0].y == 4, "without a size the runs are in the level's pixels");
    expect(level_marks(Level{}, runs).empty() && level_marks(level, GhostRuns{}).empty(), "no level or no spots, no marks");
}

void command_tests() {
    expect(level_commands().size() == 6, "six commands");
    for (const char* name : {"build", "fix", "teach", "gap", "import", "critique"})
        expect(std::any_of(level_commands().begin(), level_commands().end(), [&](const LevelCommand& one) { return std::string(one.name) == name; }), std::string("the command ") + name);

    LevelContext context;
    context.level = "the-first-gap";
    context.failing = "Gaps: The gap at column 13, row 5 is 2 cells wide; the jump crosses 1";
    context.x = 12, context.y = 4;
    context.problem = "23 of 40 plays fell here, on the left, near the bottom";
    auto prompt = level_command_prompt("fix gaps", context);
    expect(says(prompt, "level-designer") && says(prompt, "Fix levels/the-first-gap.level: the gaps check"), "fix names the level and the check");
    expect(says(prompt, "column 13, row 5") && says(prompt, "the jump crosses 1") && says(prompt, "23 of 40 plays fell here"), "and carries the cell, what fails and the playtest's problem");
    expect(says(prompt, "tile LETTER name") && says(prompt, "do not write that file"), "with how a level is written");

    prompt = level_command_prompt("a cave where the light goes out", context);
    expect(says(prompt, "For levels/the-first-gap.level: a cave where the light goes out"), "plain words are passed on");
    prompt = level_command_prompt("build a swamp crossing", {});
    expect(says(prompt, "Build a new level: a swamp crossing") && says(prompt, "teach, test, twist") && !says(prompt, "has levels/") && !says(prompt, "Checks that fail"), "build, with nothing open");
    expect(says(level_command_prompt("teach the dash", context), "teaches the dash before it tests it"), "teach names the verb");
    expect(says(level_command_prompt("gap", context), "the gaps of levels/the-first-gap.level"), "gap");
    expect(says(level_command_prompt("import maps/one.tmj", {}), "Bring maps/one.tmj in"), "import names the file");
    expect(says(level_command_prompt("critique", context), "Critique levels/the-first-gap.level") && says(level_command_prompt("critique", context), "Change nothing"), "critique changes nothing");
    context.folder = "src/levels";
    expect(says(level_command_prompt("FIX", context), "Fix src/levels/the-first-gap.level: every check that fails"), "where the game keeps its levels");
    expect(says(level_command_prompt("", {}), "level-designer"), "no words at all still asks");
}

} // namespace

int main() {
    const std::pair<const char*, void (*)()> tests[] = {
        {"format", format_tests}, {"paint", paint_tests}, {"check", check_tests}, {"physics", physics_tests}, {"pack", pack_tests},
        {"file", file_tests}, {"import", import_tests}, {"mark", mark_tests}, {"command", command_tests},
    };
    int failed = 0;
    for (const auto& [name, test] : tests) {
        try {
            test();
        } catch (const std::exception& error) {
            std::cerr << name << " tests failed: " << error.what() << '\n';
            ++failed;
        }
    }
    if (failed == 0) std::cout << "All level tests passed\n";
    return failed == 0 ? 0 : 1;
}
