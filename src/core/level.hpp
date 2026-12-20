#pragma once

// The level room (Nebula): a game's levels are text the crew can read, as its sprites are. A .level
// file under levels/ says the level's size, a letter for each tile and thing (from the sprites and
// tiles the game has), and the rows. Stellar checks it the way the player will meet it, with the
// jump tuning.json gives, and packs the data the game loads. The text is the source.
//
//     # The first gap
//     size 40 12                columns rows
//     cell 16                   pixels a cell
//     tile # ground solid       a letter, the tile's name (a sprite or tile of the game), and `solid` when it blocks
//     tile ~ water deadly       `deadly` ends a try
//     thing S start             a letter, and what it is: start | goal | a sprite's name (enemy, light…)
//     thing G goal
//     rows
//     ........................................
//     ....S.........####......G...............
//
// One letter a cell; . is nothing. Everything after `rows` is the level, so # can be a tile there.
#include "studio.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

struct LevelTile {
    char letter = 0;
    std::string name;          // a sprite or tile of the game
    bool solid = false;        // it blocks
    bool deadly = false;       // it ends a try
};

struct LevelThing {
    char letter = 0;
    std::string what;          // "start", "goal", or a sprite's name
};

struct Level {
    std::string name;                   // the file's stem
    std::string title;                  // its first comment line, or the name
    std::filesystem::path file;
    int width = 0, height = 0;          // in cells
    int cell = 16;                      // pixels a cell
    std::vector<LevelTile> tiles;
    std::vector<LevelThing> things;
    std::vector<std::string> rows;      // height rows of width letters
    std::vector<std::string> problems;  // what the text itself gets wrong, with the line

    const LevelTile* tile(char letter) const;
    const LevelThing* thing(char letter) const;
    // The letter of a cell; '.' outside the level.
    char at(int x, int y) const;
    bool inside(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height; }
    // False outside the level: what is past the edge is open, and below the last row there is no ground.
    bool solid(int x, int y) const;
    bool deadly(int x, int y) const;
};

// levels/, else public/levels/ or src/levels/ when the game keeps them there.
std::filesystem::path levels_folder(const std::filesystem::path& root);
// The .level files of those folders, at most 200, by name.
std::vector<std::filesystem::path> level_files(const std::filesystem::path& root);

Level parse_level(const std::string& text, const std::string& name);
Level read_level(const std::filesystem::path& file);
// The file as Stellar writes it: the same words in the same order, so a change is a small diff.
std::string level_text(const Level& level);

// A new level: that size (40 by 12 when none is said), a floor along the bottom, a start on its left
// and a goal on its right.
std::string new_level_text(const std::string& title, int width, int height);
// "The first gap" → "the-first-gap"; a second one of the same name gets "-2".
std::string level_file_name(const std::filesystem::path& root, const std::string& title);

// ---- Painting -------------------------------------------------------------------------------------
// Puts a letter in a cell: '.', or a letter of the legends. The start is one: placing it takes the
// old one away. False when the cell is outside the level or the letter is not known.
bool set_level_cell(Level& level, int x, int y, char letter);
struct LevelSpot { std::string what; int x = 0, y = 0; };
// Every thing the rows hold, row by row.
std::vector<LevelSpot> level_things(const Level& level);
// The first start and the first goal. False when there is none.
bool level_start(const Level& level, int& x, int& y);
bool level_goal(const Level& level, int& x, int& y);
// A new size, 1 to 512 a side: what is there keeps its place from the top left, the rest is nothing.
void resize_level(Level& level, int width, int height);

// ---- Checks ---------------------------------------------------------------------------------------
// How the player moves, in cells. A jump rises at most jump_cells_up cells, and flies over at most
// jump_cells_across cells to land on the one after (a gap that wide is the widest it crosses).
struct LevelPhysics {
    bool topdown = false;      // no gravity: the player walks in four directions
    int jump_cells_up = 3;
    int jump_cells_across = 4;
    bool from_tuning = false;  // the jump was read from tuning.json, not assumed
};
// From tuning.json's values, by name: a jump's speed (jump_velocity, jump_speed, jump_force…) or its
// height (jump_height), gravity, and a speed (run_speed, move_speed, walk_speed, speed), with
// h = v² / 2g, airtime = 2v / g, across = speed × airtime, all in pixels, then in cells of `cell`.
// 3 up and 4 across where a value is missing. Top-down when there are values and none is a jump or gravity.
LevelPhysics level_physics(const std::vector<TuningValue>& tuning, int cell);

struct LevelCheck {
    std::string id;            // "text", "start", "walls", "ground", "reach", "gaps", "teaches"
    bool passes = true;
    std::string title;         // "Reach"
    std::string words;         // "The goal is reached from the start"
    int x = -1, y = -1;        // the cell to look at, when it names one
};
// text: the file reads. start: one start, a goal at least. walls: no thing is shut inside solid tiles
// (one letter a cell, so a thing inside a wall is one with a solid tile or the level's edge on all
// four sides). ground: the start stands on something solid. reach: the goal can be reached from the
// start. gaps: every gap in the ground the player reaches can be crossed; the widest is named.
// teaches: the first screen (20 columns from the start, towards the goal) has the first obstacle,
// with no deadly tile before it and no death in it.
std::vector<LevelCheck> check_level(const Level& level, const LevelPhysics& physics);
int level_checks_failing(const std::vector<LevelCheck>& checks);

// ---- The data the game loads ---------------------------------------------------------------------
// {"name", "title", "width", "height", "cell", "layers": {"tiles": rows of a tile's name or null,
// "solid": rows of booleans, "deadly": the same}, "things": [{"name", "x", "y", "col", "row"}]}:
// x and y are the pixels of the cell's top left corner, col and row the cell.
std::string level_json(const Level& level);
// Writes <name>.json beside the .level. "" on success, else why not.
std::string export_level(const Level& level);
// True when the data is missing or older than the text.
bool level_export_stale(const Level& level);

// ---- Bringing a Tiled map in ---------------------------------------------------------------------
struct LevelImport {
    std::string text;          // the .level it becomes; "" when the map could not be read
    std::string problem;       // why not, "" when it could
    int width = 0, height = 0;
    int tiles = 0;             // distinct tiles of the map that got a letter
    int cells = 0;             // cells that hold a tile
    int things = 0;            // objects placed
    int dropped = 0;           // tiles past the 52 letters, and objects outside the map or past the letters
    std::string notes;         // what the person should know, one a line
};
// A Tiled map (.json or .tmj; orthogonal, not infinite, its first tile layer with plain or CSV data)
// becomes a level: every gid a letter a to z then A to Z, named tile-<gid>, solid when the tileset
// or the layer says so; the objects of its object layers become things by their name (start is @,
// goal is *, the others 0 to 9).
LevelImport import_tiled_json(const std::string& title, const std::string& json_text);

// ---- The playtest's marks ------------------------------------------------------------------------
struct LevelMark {
    int x = 0, y = 0;          // the cell
    int count = 0;             // the tries that ended there
    std::string why;           // "fell", "hit"…, as the ghost runs say it
};
// Where the ghost runs' tries ended, in the level's cells, most first. The runs are in the level's
// own units: their width and height are the whole level's (the level's pixels when they say none).
std::vector<LevelMark> level_marks(const Level& level, const GhostRuns& runs);

// ---- The command ----------------------------------------------------------------------------------
struct LevelCommand { const char* name; const char* takes; const char* summary; };
// What /level takes: build, fix, teach, gap, import, critique.
const std::vector<LevelCommand>& level_commands();
// What the level designer is asked, for "/level <words>": the command, and what the room has open.
struct LevelContext {
    std::string level;              // "" when none is open
    std::string folder = "levels";  // where the game keeps them, from its root
    std::string failing;            // the checks that fail, one a line
    int x = -1, y = -1;             // the cell pointed at, when one is
    std::string problem;            // the playtest's problem it is opened for, "" when none
};
std::string level_command_prompt(const std::string& words, const LevelContext& context);

} // namespace stellar
