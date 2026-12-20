#pragma once

// Ship (Nebula): the door out. Stellar reads the game's own files for what a stranger meets (a title
// screen, how to play, pause, sound on and off, an end), weighs what the game ships, holds every picture
// and sound to assets/CREDITS.md, and packs the folder a web host takes into ship/<name>-web.zip.
// It also reads the game's interface (fonts, text size, keys, a mode without time pressure) and the
// palette as a colour-blind player sees it. Stellar publishes nowhere: it says where the file is and
// what to do with it.
#include "studio.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

// ---- What the game's files say --------------------------------------------------------------------
struct ShipFound {
    bool found = false;
    std::string file;          // from the game's root, "src/scenes/title.js"
    int line = 0;
    std::string word;          // the word of the table that was met
    std::string place() const; // "src/scenes/title.js:12"; "" when not found
};

// One row of the table the scans read: the fact, a word that shows it, and whether the word must be
// words the game says (inside quotes, or anywhere in an .html file) and not a name in the code.
struct ShipWord { const char* id; const char* word; bool said; };
// Ids: "title", "howto", "pause", "sound", "end", "saves", and of the interface "keys", "textsize", "nopressure".
const std::vector<ShipWord>& ship_words();

struct ShipScan {
    ShipFound title;           // a title screen
    ShipFound howto;           // how to play
    ShipFound pause;
    ShipFound sound;           // sound on and off, or its volume
    ShipFound end;
    ShipFound saves;
    int files = 0;             // text files read
};
// Reads src/, public/ and the code at the top of the root (index.html with it): at most 600 files of
// .js .ts .jsx .tsx .html .gd .cs .lua .py, each at most 512 KiB. Case does not matter.
ShipScan scan_game(const std::filesystem::path& root);

// ---- Weight ---------------------------------------------------------------------------------------
constexpr std::uintmax_t web_weight_budget = 10u * 1024u * 1024u;   // 10 MiB for a web game

struct WeightFile { std::string place; std::uintmax_t bytes = 0; };
struct GameWeight {
    std::string folder;        // "dist", "build", "public", "." (the root's own files); "" when nothing ships
    std::uintmax_t bytes = 0;
    int files = 0;
    std::vector<WeightFile> heaviest;   // five at most, heaviest first
    std::uintmax_t budget = web_weight_budget;
    bool over() const { return bytes > budget; }
};
// What the game ships: the files package_game would pack.
GameWeight game_weight(const std::filesystem::path& root);
// "3.4 MiB", "512 KiB", "90 bytes"
std::string weight_words(std::uintmax_t bytes);

// ---- Credits --------------------------------------------------------------------------------------
struct AssetCredit {
    std::string place;         // from the root, "assets/audio/jump.wav"
    bool credited = false;
    std::string line;          // the line of CREDITS.md that names it
};
struct CreditScan {
    bool has_file = false;     // there is a CREDITS.md
    std::vector<AssetCredit> assets;
    int missing = 0;
};
// Every picture and sound under assets/ (and public/assets/), at most 2000, held to CREDITS.md by its
// file name or its stem. What a crew member made here is expected there too: "made here" is a source.
CreditScan asset_credits(const std::filesystem::path& root);

// ---- The game's interface, and who can play it ----------------------------------------------------
struct FontFamily { std::string name; std::string place; };   // lowered; where it was first named
// Words the game draws at a place its code names in numbers (a score, a life count): where, and which
// edge of the picture they come too near to.
struct HudText { std::string place; double x = 0, y = 0; std::string edge; bool worked_out = false; };   // worked_out: from the code's own numbers (MARGIN, width - 8)
struct InterfaceScan {
    std::vector<FontFamily> families;
    bool many_families = false;     // more than one
    double smallest_px = 0;         // the smallest font size the code names, in px; 0 when none
    std::string smallest_place;
    bool small_text = false;        // under 12 px at the game's own scale
    ShipFound keys;                 // keys can be changed
    ShipFound text_size;            // text can be made larger
    ShipFound no_pressure;          // a mode without time pressure
    // The HUD and the safe area: a screen can cut the rim of the picture, so words stay a little inside it.
    int view_w = 0, view_h = 0;     // the game's own size in px, when its code says it (0: not said)
    std::string view_place;
    double safe_px = 0;             // how far inside words stay: 3.5% of the shorter side, 4 px at least
    int hud_texts = 0;              // words drawn at a place said in numbers
    std::vector<HudText> hud_close; // those nearer an edge than that, or past it (at most 12)
    int files = 0;
};
// The same files as scan_game, and its .css.
InterfaceScan scan_interface(const std::filesystem::path& root);

struct ColourPair {
    int a = 0, b = 0;               // places in the palette
    std::string a_name, b_name;
    double apart = 0;               // delta-E (CIE76) as most players see them
    double deuteranopia = 0;        // and as each kind of colour blindness does
    double protanopia = 0;
    bool deutan = false, protan = false;   // which of them cannot tell the two apart
};
// Pairs 20 or more apart that fall under 12 seen without green cones (deuteranopia) or red ones
// (protanopia): Viénot's matrices, in linear RGB.
std::vector<ColourPair> palette_confusions(const std::vector<StyleColour>& palette);
// A colour as a player without green cones (deuteranopia) or red ones sees it.
StyleColour as_deuteranopia(const StyleColour& colour);
StyleColour as_protanopia(const StyleColour& colour);
// CIE76, between two sRGB colours.
double colour_delta_e(const StyleColour& a, const StyleColour& b);
// WCAG: 1 (the same) to 21 (black on white).
double contrast_ratio(const StyleColour& a, const StyleColour& b);

// ---- Ready to show --------------------------------------------------------------------------------
struct ShipFacts {
    ShipScan scan;
    GameWeight weight;
    CreditScan credits;
    bool has_run_command = false;
    int errors_seen = -1;           // errors in a full play; -1 when no play was watched
    double fps_low = -1;            // the lowest frame rate of a play; -1 when none was measured
    double fps_wanted = 60;         // and the rate the game should hold (nine tenths of it passes)
};
struct ShipCheck {
    std::string id;                 // "title", "howto", "pause", "sound", "end", "credits", "weight", "fps", "errors"
    bool passes = false;
    bool unknown = false;           // Stellar cannot tell yet (never true with passes)
    std::string title;              // "Title screen"
    std::string words;              // what was found, or what is missing
    std::string fix;                // a sentence for the crew that would close it; "" when it passes
};
std::vector<ShipCheck> ready_to_show(const ShipFacts& facts);
// The checks that do not pass, those Stellar cannot tell yet among them: a game is ready when this is 0.
int ship_checks_failing(const std::vector<ShipCheck>& checks);
int ship_checks_unknown(const std::vector<ShipCheck>& checks);

// ---- The package ----------------------------------------------------------------------------------
struct PackageResult {
    std::filesystem::path zip;      // ship/<name>-web.zip
    int files = 0;
    std::uintmax_t bytes = 0;       // of the files, before the zip's own headers
    std::string folder;             // "dist", "build", "public" or "."
    std::string error;              // "" when it was made
};
// Packs what a web host takes, index.html at the zip's top: dist/ when it holds an index.html, else
// build/, else public/, else the root's index.html with src/, assets/, data/, levels/, story/ and the
// .js and .css beside it. Never .stellar, notes, node_modules or .git. The zip is stored, not compressed.
PackageResult package_game(const std::filesystem::path& root, const std::string& name);
// Two or three sentences on what to do with the zip.
std::string ship_instructions(const PackageResult& result);

// ---- The store page -------------------------------------------------------------------------------
struct StorePage {
    std::string name;
    std::string line;                    // the one line under the name
    std::string words;                   // the description
    std::vector<std::string> pictures;   // paths from the root
    std::string trailer;                 // a path from the root, "" when none
    bool known = false;                  // notes/store/page.json was there and read
};
std::filesystem::path store_page_file(const std::filesystem::path& root);
// A missing file gives an empty page with the caller's name.
StorePage read_store_page(const std::filesystem::path& root, const std::string& name = "");
// "" on success, else why not.
std::string write_store_page(const std::filesystem::path& root, const StorePage& page);

// ---- Notes from a friend --------------------------------------------------------------------------
struct FriendNote {
    std::string file;          // the file's name
    std::string who;           // from a first line "From: …"; "" when none
    std::string words;         // the rest
    long long when = 0;        // unix seconds, the file's last change
};
// notes/feedback/*.md and *.txt, newest first, at most 50.
std::vector<FriendNote> read_friend_notes(const std::filesystem::path& root);

} // namespace stellar
