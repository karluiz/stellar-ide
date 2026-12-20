#pragma once

// The sprite workshop (Nebula): a game's sprites are text the crew can read. A .sprite file under
// assets/sprites/ holds the pixels one letter each, in the colours of the style lock, with the
// states the game plays and the frames of each. Stellar checks it the way the game will meet it,
// and packs the sheet and atlas the engine loads. The pictures are never the source: the text is.
//
//     # Lantern-bearer
//     size 16 16
//     colour k night            a colour of the style lock, by its name
//     colour s #E8C9A0 skin     or a colour of its own, with a name
//     hitbox 3 1 10 15
//     state run loops fps 8     loops | once | holds, then fps N, ms N (the whole state) or from NAME (a tuning.json value, in ms)
//     frame stride              a frame, and the moment of the motion it shows
//     ......kkkk......          one letter a pixel; . is nothing
//     …
#include "studio.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace stellar {

struct SpriteColour {
    char letter = 0;
    std::string name;          // the lock's name for it, or its own
    std::string hex;           // "#RRGGBB" when the file says one
    std::uint8_t r = 0, g = 0, b = 0;
    bool known = false;        // it resolved to a colour
    bool locked = false;       // and that colour is on the style lock
};

struct SpriteFrame {
    std::string moment;                 // "take-off", "the top"; "" when none is said
    std::vector<std::string> rows;      // height rows of width letters
};

enum class SpritePlay { Loops, Once, Holds };

struct SpriteState {
    std::string name;
    SpritePlay play = SpritePlay::Loops;
    double fps = 0, ms = 0;             // one of them, or neither
    std::string from;                   // a tuning.json value that says the state's length, in ms
    std::vector<SpriteFrame> frames;
};

struct Sprite {
    std::string name;                   // the file's stem
    std::string title;                  // its first comment line, or the name
    std::filesystem::path file;
    int width = 0, height = 0;
    std::vector<SpriteColour> colours;
    bool has_hitbox = false;
    int hit_x = 0, hit_y = 0, hit_w = 0, hit_h = 0;
    std::vector<SpriteState> states;
    std::vector<std::string> problems;  // what the text itself gets wrong, with the line
    // A tile (`kind tile`, or `kind tile joins left right`): a picture laid beside itself. `joins` holds
    // the sides it claims to join on, of "lrtb"; all four when the line names none.
    bool tile = false;
    std::string joins;

    int frame_count() const;
    const SpriteColour* colour(char letter) const;
    const SpriteState* state(const std::string& name) const;
};

// assets/sprites/ (or public/assets/sprites/ when the game keeps its assets there).
std::filesystem::path sprites_folder(const std::filesystem::path& root);
// The .sprite files, at most 200, by name.
std::vector<std::filesystem::path> sprite_files(const std::filesystem::path& root);

Sprite parse_sprite(const std::string& text, const std::string& name);

// ---- Drawing, a frame at a time (the workshop's tools; '.' is nothing) -----------------------------
// Every pixel joined to (x, y) that has its letter becomes `letter`.
void sprite_fill(SpriteFrame& frame, int width, int height, int x, int y, char letter);
void sprite_line(SpriteFrame& frame, int width, int height, int x0, int y0, int x1, int y1, char letter);
// The outline of the rectangle between two corners.
void sprite_rect(SpriteFrame& frame, int width, int height, int x0, int y0, int x1, int y1, char letter);
// Left for right.
void sprite_flip(SpriteFrame& frame, int width);
// Moved by whole pixels; what leaves one side comes back on the other.
void sprite_shift(SpriteFrame& frame, int width, int height, int dx, int dy);
Sprite read_sprite(const std::filesystem::path& file);
// The file as Stellar writes it: the same words in the same order, so a change is a small diff.
std::string sprite_text(const Sprite& sprite);
// Gives every colour its values: from the lock by name, else its own hex. A hex within the lock's
// reach counts as the lock's.
void resolve_sprite(Sprite& sprite, const StyleLock& lock);

// A new sprite: an empty grid of that size with the lock's colours lettered, one idle frame.
std::string new_sprite_text(const std::string& title, int width, int height, const StyleLock& lock);
// "Marsh crab" → "marsh-crab"; a second one of the same name gets "-2".
std::string sprite_file_name(const std::filesystem::path& root, const std::string& title);

// RGBA8, width × height, transparent where the frame says nothing (and where a letter is unknown).
std::vector<std::uint8_t> render_sprite_frame(const Sprite& sprite, const SpriteFrame& frame);

// How long each frame of a state shows, in ms: from its fps, its ms, or the tuning value it follows.
// 0 when the state says none (the game decides).
double sprite_frame_ms(const SpriteState& state, const std::vector<TuningValue>& tuning);

// ---- Checks ---------------------------------------------------------------------------------------
struct SpriteCheck {
    std::string id;            // "text", "palette", "grid", "feet", "readable", "hitbox", "states"
    bool passes = true;
    std::string title;         // "Palette"
    std::string words;         // "Nine of nine colours in the lock"
    int state = -1, frame = -1;   // where to look, when it names one
};
// The grounds a sprite is read against: the lock's "grounds" (names of its colours), in style-lock.json.
std::vector<StyleColour> sprite_grounds(const std::filesystem::path& root, const StyleLock& lock);
// The states the game's code plays for a sprite: every "<sprite>-<state>" it names (src/, at most 400 files).
std::map<std::string, std::set<std::string>> sprite_states_asked(const std::filesystem::path& root, const std::vector<std::string>& sprites);
std::vector<SpriteCheck> check_sprite(const Sprite& sprite, const StyleLock& lock, const std::vector<StyleColour>& grounds,
                                      const std::set<std::string>& asked);
int sprite_checks_failing(const std::vector<SpriteCheck>& checks);

// ---- The sheet the game loads --------------------------------------------------------------------
struct SpriteSheet {
    int width = 0, height = 0, columns = 0;
    std::vector<std::uint8_t> rgba;
    struct Cell { int state = 0, frame = 0, x = 0, y = 0; };
    std::vector<Cell> cells;
};
SpriteSheet pack_sprite_sheet(const Sprite& sprite);
// A Phaser atlas (JSON hash): frames "<state>/<n>", and animations "<sprite>-<state>" with their rate.
std::string sprite_atlas_json(const Sprite& sprite, const SpriteSheet& sheet, const std::vector<TuningValue>& tuning);
// A PNG file's bytes (no compression: a sheet is small).
std::string encode_png(const std::uint8_t* rgba, int width, int height);
// Writes <name>.png and <name>.json beside the .sprite. "" on success, else why not.
std::string export_sprite(const Sprite& sprite, const std::vector<TuningValue>& tuning);
// True when the sheet is missing or older than the text.
bool sprite_sheet_stale(const Sprite& sprite);

// ---- Bringing a picture in -----------------------------------------------------------------------
struct SpriteImport {
    std::string text;          // the .sprite it becomes
    int colours_before = 0;    // distinct colours of the picture
    int colours_after = 0;     // and of the sprite
    int frames = 0;
};
// RGBA8 pixels become a sprite: every colour moved to the nearest of the lock's (kept as its own when
// there is no lock, up to 40). `cell` > 0 cuts the picture into frames that wide; 0 takes it whole.
SpriteImport import_sprite_pixels(const std::string& title, const std::uint8_t* rgba, int width, int height, int cell, const StyleLock& lock);

// ---- The skill ------------------------------------------------------------------------------------
// The sprite skill's SKILL.md, as Stellar ships it (ui/catalog/skills/sprite/SKILL.md, compiled in).
const char* sprite_skill_text();
struct SpriteCommand { const char* name; const char* takes; const char* summary; };
// What /sprite takes: draw, animate, variants, fix, retime, import, sheet, critique.
const std::vector<SpriteCommand>& sprite_commands();
// What the asset smith is asked, for "/sprite <words>": the command, and what the workshop has open.
struct SpriteContext {
    std::string sprite, state;      // "" when none is open
    int frame = -1;
    std::string failing;            // the checks that fail, one a line
    std::string skill_file;         // where the workspace keeps the skill, "" for the built-in text
};
std::string sprite_command_prompt(const std::string& words, const SpriteContext& context);

} // namespace stellar
