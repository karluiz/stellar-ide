#pragma once

// Nebula, Stellar Creative's game studio: a space made to build a game. The Captain drafts it as
// it drafts any project, with a game's own questions (the verb, the feeling, the loss, the reward,
// the length of a session), a crew of niche agents who each carry their craft, and a Studio Bible
// every run reads first. The game stays playable beside the chat from the first task on.
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace stellar {

// What a game is, in five answers and a look: the heart of the Studio Bible.
struct StudioBible {
    std::string verb;      // what the player does most ("jump between drifting platforms")
    std::string feeling;   // what it should feel like ("calm, then a held breath")
    std::string loss;      // how a try ends ("falling into the dark")
    std::string reward;    // why one more try ("a new light on the map")
    std::string session;   // how long one sitting is ("five minutes")
    std::string look;      // the style, in a few words ("soft pixel art, 3 colours and a glow")
    bool empty() const { return verb.empty() && feeling.empty() && loss.empty() && reward.empty() && session.empty() && look.empty(); }
};

// One niche agent of the studio crew, with the craft its advice is named after.
struct StudioRole {
    const char* name;      // the agent's file name: "game-designer"
    const char* title;     // "Game designer"
    const char* does;      // a line: what it is for
    const char* craft;     // the theory it carries: "MDA · core loops · flow"
    const char* body;      // its instructions
};
const std::vector<StudioRole>& studio_crew();
const StudioRole* studio_role(const std::string& name);
// The roles every game begins with, whatever the draft names.
const std::vector<std::string>& studio_core_crew();
// The agent file of a role, for the game `name`.
std::string studio_agent_text(const StudioRole& role, const std::string& game, const std::string& stack);

// What the Captain is told when the space is a game (added to the draft's prompt).
std::string studio_draft_rules();
// What a game's first playable must look like, in one paragraph for the crew: a sketch that already
// reads as this game (its colours, things drawn as what they are, bars with names), never grey boxes.
// It is still a sketch: the look the person chooses later replaces it.
std::string studio_first_sketch();
// The blood skill (.stellar/skills/blood/SKILL.md): what a game written in Blood can do in the browser and the
// techniques that work there. install_studio_skills writes it into a workspace that holds a package.blood.
const char* blood_skill_text();
// notes/studio-bible.md: the game in its answers, what was decided, and how the crew works.
// The Bible's six answers, read back from notes/studio-bible.md (an answer still to decide is empty).
StudioBible read_studio_bible(const std::filesystem::path& root);
std::string studio_bible_text(const std::string& idea, const std::string& headline, const std::string& stack, const StudioBible& bible);
// What every run in a game's space is told: the lead is the studio's creative director.
std::string studio_guide();

// The studio's own commands (/pitch, /prototype, /juice, /playtest, /level, /balance, /asset):
// shown in the / menu of a game's space only. Each starts a run with its craft's instructions.
struct StudioCommand {
    const char* name;
    const char* argument;   // "" when it takes none
    const char* summary;
    const char* role;       // the crew member it is for
};
const std::vector<StudioCommand>& studio_commands();
const StudioCommand* find_studio_command(const std::string& name);
std::string studio_command_prompt(const StudioCommand& command, const std::string& argument);

// ---- The feel dial ----------------------------------------------------------------------------
// The numbers that shape the feel live in tuning.json (at the top of the game's folder, or in src/
// or public/): {"jump_velocity": {"value": 520, "min": 200, "max": 900, "step": 10, "note": "How high a jump goes"}}.
// A section of them ("feel": {"squash_s": …}) gives its numbers as "feel.squash_s".
// A plain number is a value too, its range from 0 to twice it. Stellar shows each as a slider and
// writes the value back; the game reads the file again when it changes.
struct TuningValue {
    std::string name;
    double value = 0, min = 0, max = 1, step = 0;
    std::string note;
};
std::optional<std::filesystem::path> find_tuning(const std::filesystem::path& root);
std::vector<TuningValue> read_tuning(const std::filesystem::path& file);
// Writes one value, leaving everything else in the file as it was. Throws when it cannot.
void write_tuning(const std::filesystem::path& file, const std::string& name, double value);
// "520", "0.35", "1.2e-3": as short as the step allows.
std::string tuning_words(const TuningValue& value, double number);

// ---- Ghost runs ---------------------------------------------------------------------------------
// The playtester's tries, in notes/playtests/: runs.jsonl holds one try a line,
// {"run": 1, "strategy": "always right", "seconds": 12.4, "end": "fell", "points": [[0, 40, 300], [0.1, 44, 298], …]}
// (points are [seconds, x, y] in the level's own units; end is "won", "fell", "hit", "quit" or "time"),
// and level.json says the level's size and its picture: {"width": 1600, "height": 600, "picture": "level.png"}.
struct GhostRun {
    int run = 0;
    std::string strategy, end;
    double seconds = 0;
    std::vector<std::array<float, 3>> points;
    bool won() const { return end == "won"; }
};
struct DropSpot { float x = 0, y = 0; int count = 0; std::string why; };
struct GhostRuns {
    float width = 0, height = 0;               // of the level; from the points when level.json says none
    std::filesystem::path picture;             // "" when there is none
    std::vector<GhostRun> runs;
    std::vector<DropSpot> spots;               // where tries that did not win ended, two or more together, most first
    double median_seconds = 0;
    int won = 0;
};
std::filesystem::path ghost_runs_file(const std::filesystem::path& root);
GhostRuns read_ghost_runs(const std::filesystem::path& root);
// The same, from another file of tries (a playtest of the history).
GhostRuns read_ghost_runs(const std::filesystem::path& root, const std::filesystem::path& tries);

// ---- Playtests, one after another --------------------------------------------------------------
// The playtester writes runs.jsonl again each time; Stellar keeps each one it sees in
// notes/playtests/history/<date-time>.jsonl, so a playtest can be compared with the one before.
struct Playtest { std::filesystem::path file; std::string when; int number = 0; };
// Keeps runs.jsonl in the history when it is new (not the same as the last one kept); the history, oldest first.
std::vector<Playtest> keep_playtest(const std::filesystem::path& root);
// What a playtest says, for someone who has never made a game: its problems (where plays got stuck),
// most first, each against the playtest before (the same spot, within a tenth of the level).
struct PlaytestProblem {
    DropSpot spot;
    int before = -1;             // how many got stuck there last time; -1: not a problem then
    std::string words;           // "10 of 46 plays ran out of time here, on the left"
};
struct PlaytestVerdict {
    int number = 0, plays = 0, reached = 0;
    std::string when;
    bool compared = false;       // there was a playtest before
    int compared_number = 0;
    std::vector<PlaytestProblem> problems;   // three at most
    int gone = 0;                // problems of last time that are not there any more
    std::string headline;        // "Same 3 problems as last time", "2 problems, 1 fewer than last time"
    int tone = 0;                // 0 neutral, 1 better, 2 worse
};
PlaytestVerdict playtest_verdict(const GhostRuns& now, const GhostRuns* before, int number, const std::string& when, int compared_number);

// ---- The style lock ----------------------------------------------------------------------------
// style-lock.json at the top of the game's folder, written by the art director:
// {"palette": [{"name": "night", "hex": "#0A141C"}, …], "grid": 16, "light": "from the top left",
//  "outline": "1 px, the darkest colour", "scale": 3}
// Every picture under assets/ is held to it: its colours on the palette (transparent pixels aside),
// its size a whole number of grid cells.
struct StyleColour { std::string name; std::uint8_t r = 0, g = 0, b = 0; };
struct StyleLock {
    std::vector<StyleColour> palette;
    int grid = 0;              // 0: none said
    std::string light, outline;
    int scale = 0;
    bool known = false;        // the file is there and holds a palette
    bool mood = false;         // the palette is only where a look begins: no picture is held to it yet
};
std::filesystem::path style_lock_file(const std::filesystem::path& root);
StyleLock read_style_lock(const std::filesystem::path& root);
// The pictures held to it: the PNGs under assets/ (and public/assets/), at most 200, by path.
std::vector<std::filesystem::path> style_assets(const std::filesystem::path& root);
struct StyleVerdict {
    int off_colours = 0;       // distinct colours not on the palette
    int off_pixels = 0;
    bool off_grid = false;
    bool passes() const { return off_colours == 0 && !off_grid; }
    std::string words(int width, int height, int grid) const;   // "Passes", "3 colours off the palette · 17×17 is off the 16 grid"
};
// RGBA8 pixels, as Raven decodes them. A colour within a small distance of one on the palette is on it.
StyleVerdict check_style(const StyleLock& lock, const std::uint8_t* rgba, int width, int height);

// ---- Balance sims --------------------------------------------------------------------------------
// The systems designer's simulations, one file each in notes/balance/:
// {"title": "Gold over a session", "x": "minutes", "y": "gold", "series": [{"name": "careful", "points": [[0, 0], [1, 30]]}],
//  "marks": [{"from": 3, "to": 5, "label": "stuck: nothing to buy"}]}
struct BalanceSeries { std::string name; std::vector<std::array<double, 2>> points; };
struct BalanceMark { double from = 0, to = 0; std::string label; };
struct BalanceSim {
    std::string title, x, y;
    std::filesystem::path file;
    std::vector<BalanceSeries> series;
    std::vector<BalanceMark> marks;
    double min_x = 0, max_x = 1, min_y = 0, max_y = 1;
};
// Newest first, at most 12.
std::vector<BalanceSim> read_balance_sims(const std::filesystem::path& root);

// ---- A new game, step by step -------------------------------------------------------------------
// The Captain's door for a game: after the idea, a genre, a core verb, the crew and the feel. What is
// chosen goes to the Captain with the sentence, and seeds the game's first tuning.json and style lock.
struct StudioGenre {
    const char* name;
    const char* detail;        // a line on its card
    const char* about;         // what makes it work, for the side panel
    std::vector<int> verbs;    // in studio_verbs(); the first is its starter
    int easy, feel, art, levels;   // 1..5: how easy to make, how much feel to tune, art and levels to make
    const char* lead;          // the crew member who leads it, as said
    const char* lead_role;     // and by name (studio_role)
    const char* engine;
    int kind;                  // what its feel tunes: 0 action (jumps, speed), 1 story (text, choices), 2 systems (pace, economy)
    int scope;                 // the scope it suggests (studio_scopes())
    const char* words;         // (kept short; the full signals are in src/core/nebula/taxonomy.json)
};
struct StudioVerb { const char* name; const char* detail; };
struct StudioPalette { const char* name; const char* hex[5]; const char* names[5]; };
const std::vector<StudioGenre>& studio_genres();
const std::vector<StudioVerb>& studio_verbs();
const std::vector<StudioPalette>& studio_palettes();
extern const char* const kStudioSessions[4];   // "1 min", "5 min", "15 min", "An hour"
extern const char* const kStudioLooks[4];      // "Pixel", "Vector", "Hand-drawn", "Low-poly"

// ---- Understanding the game a person describes -------------------------------------------------
// Every dimension of a game (genre and subgenre, theme, tone, perspective, players, platform,
// audience, mechanics, scope, verb) read from the sentence against Nebula's taxonomy
// (src/core/nebula/taxonomy.json, compiled in): the words that say each one, what mechanics imply,
// and rules that combine them. Each pick keeps the words it came from.
struct StudioPick {
    std::string id, name, detail;
    double score = 0;
    std::vector<std::string> because;   // the words in the sentence that said it
    bool known() const { return !id.empty(); }
};
struct StudioProfile {
    int genre = -1;                      // in studio_genres(); -1 when nothing said one
    std::vector<int> genres;             // every genre the sentence points at, best first
    StudioPick genre_pick, subgenre, theme, tone, perspective, players, platform, audience;
    std::vector<StudioPick> mechanics;
    int scope = -1, verb = -1;
    std::vector<std::string> rules;      // why the rules that fired did ("anime characters and a bond that grows: a dating sim")
    std::vector<std::string> open;       // the questions still open, as the person reads them
    double confidence = 0;               // 0 a guess .. 1 sure
    std::string reference, like;         // a game the sentence names, and the kind of game it stands for ("counter strike", "a team tactical shooter")
    std::string seen;                    // how games of that kind are seen, in traits ("pixel art seen from above: a map of square tiles, …"); empty when not known
    int look = -1;                       // the look that kind is known by, in kStudioLooks; -1 when it says none
    std::string summary() const;         // one line for the Captain: "Dating sim (visual novel) · anime · romantic · …"
};
StudioProfile studio_understand(const std::string& idea);
// The kind of game a sentence points at by naming a known one ("something like Counter Strike"): empty
// when it names none. A named game says a kind; nothing of it is copied.
std::string studio_reference_said(const std::string& idea);

// A game's own skills, in its workspace: sprite (the asset smith's) and score (the sound designer's),
// written to .stellar/skills when missing (one that is there, maybe edited, is kept) and attached to
// their crew member when the game has one. Returns the names it wrote.
std::vector<std::string> install_studio_skills(const std::filesystem::path& root, const std::filesystem::path& agents_root);
// Every game has its artists: the art director and the asset smith, written when they are not there.
std::vector<std::string> install_studio_artists(const std::filesystem::path& agents_root, const std::string& game, const std::string& stack);

// ---- A game that is already there ------------------------------------------------------------------
// A folder that holds a game says so with a file its engine leaves: project.godot, Unity's
// ProjectSettings, a .uproject, a package.json that asks for Phaser. Looked for at the top of the
// folder and one level down, the top first. Nothing is run and nothing is written.
struct GameFound {
    std::string engine;   // "Godot", "Unity", "Phaser"; empty when the folder is no game Stellar can tell
    std::string stack;    // as a game's stack is written: "Godot 4, GDScript"
    std::string run;      // the command that starts it where Stellar can show it (a web game); else empty
    std::string name;     // the game's own name, when its files give one
    std::string sign;     // the file that said it, from the folder: "game/project.godot"
    bool known() const { return !engine.empty(); }
};
GameFound detect_game(const std::filesystem::path& root);

// What the sentence already says: the genres it points at, best first, and why.
struct StudioRead {
    std::vector<int> genres;   // matched, best first; empty when nothing matched
    int genre = -1, verb = -1, scope = -1;
    std::string why;           // the words that said it: "waifu", "simulator"
};
StudioRead studio_read(const std::string& idea);
// The order the genre step shows them in: the read's first, then the others, "Your own" last.
std::vector<int> studio_genre_order(const StudioRead& read);

struct StudioChoices {
    std::string understood;                // what was understood of the sentence (StudioProfile::summary)
    int scope = 1;                         // studio_scopes(): 0 jam, 1 indie, 2 RPG, 3 an online world
    int genre = 0, verb = 0;
    std::string own_verb;                  // a verb in the person's words, over the chosen one
    std::vector<std::string> crew;         // added to the three who always come, at most two
    float feeling = 0.4f, difficulty = 0.45f;   // 0 calm / gentle .. 1 tense / demanding
    int session = 1, look = 1, palette = 0;
    // What the sentence left open, asked in the Scope step: -1 until it is said (studio_open_questions()).
    int players = -1, platform = -1, view = -1;
    int engine = -1;                       // what it is written in: -1 or 0 what fits the game, kStudioEngineBlood
};
constexpr int kStudioEngineBlood = 1;
// A game the person asked to be written in Blood (blood-lang.org): its start is in the folder before the first run.
bool studio_in_blood(const StudioChoices& choices);
// That start, as (path in the folder, text): a paddle and a ball that build to WebAssembly and play in the
// browser beside the chat with `sh play.sh` (kStudioBloodRun).
std::vector<std::pair<std::string, std::string>> studio_blood_start();
inline constexpr const char* kStudioBloodRun = "sh play.sh";
inline constexpr const char* kStudioBloodStack = "Blood, its ui and ui.web packages, WebAssembly";
// The questions a sentence most often leaves open, each with its few answers; `id` is the
// taxonomy's own (StudioProfile::players and so on), so what was understood comes chosen. The last
// (what it is written in) is never read from the sentence.
struct StudioQuestion { const char* key; const char* ask; std::vector<std::pair<const char*, const char*>> answers; };
const std::vector<StudioQuestion>& studio_open_questions();
// The feel's first numbers as the play they make ("A day lasts about ten minutes. …"), for someone
// who has never tuned a game; the numbers themselves stay in tuning.json.
std::string studio_feel_sentence(const StudioChoices& choices);
// Three names for a game, from the words of its idea.
std::vector<std::string> studio_name_ideas(const std::string& idea);
// "Calm", "Calm, a little tense", "Tense"; "Gentle" … "Demanding".
std::string studio_feeling_words(float feeling);
std::string studio_difficulty_words(float difficulty);
std::string studio_verb_words(const StudioChoices& choices);
// The first numbers of the feel dial, from the feeling and the difficulty.
std::vector<TuningValue> studio_feel_values(const StudioChoices& choices);
// What the Captain is told the person chose.
std::string studio_choices_prompt(const StudioChoices& choices);
// The files a new game begins with: tuning.json from the feel, style-lock.json from the look and palette.
std::string studio_tuning_json(const StudioChoices& choices);
std::string studio_style_lock_json(const StudioChoices& choices);

// ---- Scope: from a jam to an online world ----------------------------------------------------
// Past a small game the studio changes shape: departments with a lead each instead of a crew,
// production phases with gates instead of milestones, and content made as data the game loads.
struct StudioScope {
    const char* name;      // "Jam", "Indie", "RPG", "Online world"
    const char* sub;       // "A weekend · one mechanic"
    const char* team, *plan, *engine, *systems, *content, *adds;
};
const std::vector<StudioScope>& studio_scopes();
constexpr int kStudioScopeRpg = 2;      // from here on: departments, phases, content pipelines
struct StudioDepartment {
    const char* name;
    const char* does;
    std::vector<const char*> roles;     // the first leads it
};
// The departments of a large game (RPG: six; an online world: eight); none for a small one.
std::vector<StudioDepartment> studio_departments(int scope);
// Every crew member a game of that scope begins with.
std::vector<std::string> studio_scope_crew(int scope, const std::vector<std::string>& added);
// notes/production.md: the phases, their gates, and where the game is.
std::string studio_production_text(const std::string& headline, int scope);

// ---- Content pipelines ---------------------------------------------------------------------------
// A large game's content is data the game loads, in data/: zones.json, quests.json, items.json
// (the schema is in data/README.md). Stellar checks it the way a person would not have time to.
struct ContentFinding {
    int level = 1;              // 2 a problem, 1 a warning
    std::string table, id;      // "items", "IT-0416"
    std::string words;          // "drops from nowhere: no source and no quest gives it"
    std::string role;           // who fixes it: "quest-designer", "systems-designer"
};
struct ContentReport {
    bool known = false;         // data/ holds at least one of the tables
    int zones = 0, quests = 0, items = 0;
    std::vector<ContentFinding> findings;   // problems first
    int problems() const;
};
ContentReport validate_content(const std::filesystem::path& root);
// data/README.md and the three empty tables a large game begins with.
std::string content_schema_readme();

} // namespace stellar