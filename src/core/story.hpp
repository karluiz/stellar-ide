#pragma once

// Story (Nebula): the words of a game with words are text the crew can read. A .story file under
// story/ holds one scene: who speaks, the line, the choices and where each leads. Stellar reads the
// scenes as a script and as a branch map, checks them the way a player will meet them, and packs the
// one file the game loads. The characters are sheets in story/characters.json.
//
//     # The ferry at dusk
//     scene ferry                 the scene's id (default: the file's stem)
//     start                       this scene is where the story begins (one scene says so)
//     Oro: You are late.          a line: who speaks, a colon, the words
//     : The water is black.       a line nobody speaks (narration)
//     ? Pay him                   a choice…
//       -> ferry-paid             …and where it leads: a scene id, or `end`
//     ? Refuse
//       Oro: Then swim.           lines said after choosing, indented
//       -> shore
//     -> shore                    where the scene goes when no choice is taken (or `end`)
//
// The first line that begins with # is the title; any other such line is a note and is not kept.
// A choice with no `->` of its own goes on to the scene's `->`.
#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

struct StoryLine {
    std::string speaker;                // "" when nobody speaks (narration)
    std::string words;
};

struct StoryChoice {
    std::string label;                  // what the player picks
    std::vector<StoryLine> lines;       // said after choosing
    std::string leads;                  // a scene id, "end", or "" when it says none
};

enum class StoryBeatKind { Line, Choice };

struct StoryBeat {
    StoryBeatKind kind = StoryBeatKind::Line;
    StoryLine line;                     // when it is a line
    StoryChoice choice;                 // when it is a choice
    int at = 0;                         // the line of the file it begins on (1 is the first), 0 when made in memory
};

struct StoryScene {
    std::string id;                     // what `->` names
    bool id_said = false;               // the file says `scene <id>` itself
    std::string title;                  // its first comment line, or the id
    std::filesystem::path file;
    bool start = false;
    std::vector<StoryBeat> beats;
    std::string next;                   // the fall-through: a scene id, "end", or ""
    std::vector<std::string> problems;  // what the text itself gets wrong, with the line

    int line_count() const;             // lines said, those inside choices too
    int choice_count() const;
};

// story/ (else public/story, src/story or data/story when the game keeps it there).
std::filesystem::path story_folder(const std::filesystem::path& root);
// The .story files, at most 300, by name.
std::vector<std::filesystem::path> story_files(const std::filesystem::path& root);

StoryScene parse_story(const std::string& text, const std::string& name);
StoryScene read_story(const std::filesystem::path& file);
// The file as Stellar writes it: the same words in the same order, so a change is a small diff.
std::string story_text(const StoryScene& scene);

// A new scene: its title, its id, one line of narration and a way out.
std::string new_story_text(const std::string& title);
// "The ferry at dusk" → "the-ferry-at-dusk"; a second one of the same name gets "-2".
std::string story_file_name(const std::filesystem::path& root, const std::string& title);

// ---- Characters -----------------------------------------------------------------------------------
struct StoryCharacter {
    std::string name;
    std::string wants;                  // what they want
    std::string speaks;                 // how they speak: prose, and the hints the voices check reads
    std::string sprite;                 // the sprite that shows them, "" when none
};
// story/characters.json: [{"name","wants","speaks","sprite"}]. `problem` says why it does not read.
std::vector<StoryCharacter> read_characters(const std::filesystem::path& root, std::string* problem = nullptr);
std::string characters_json(const std::vector<StoryCharacter>& characters);
// Where a line breaks its speaker's sheet, in words ("14 words at most, this has 19"); empty when it
// keeps to it. The hints read in `speaks`: short, no questions, formal, never says X.
std::vector<std::string> story_voice_breaks(const StoryCharacter& character, const std::string& words);

// ---- The whole story ------------------------------------------------------------------------------
struct Story {
    std::filesystem::path root;         // the game's folder, "" when the story was made in memory
    std::filesystem::path folder;       // its story folder
    std::vector<StoryScene> scenes;
    std::vector<StoryCharacter> characters;
    std::string characters_problem;     // why characters.json does not read, "" when it does (or is not there)

    const StoryScene* scene(const std::string& id) const;
    const StoryScene* start() const;    // the first scene that says start
    const StoryCharacter* character(const std::string& name) const;   // whatever its case
};
Story read_whole_story(const std::filesystem::path& root);
// The speakers the scenes use that have no sheet, in the order they first speak.
std::vector<std::string> story_speakers_without_sheet(const Story& story);

// The branch map, laid out: a column is how many steps from the start (breadth first), a row is the
// order within the column. Scenes the start cannot reach are laid out after it from column 0. When
// any `->` says end there is one more node, "end", in a column of its own at the right.
struct StoryNode {
    std::string id, title;
    int words = 0, lines = 0;
    int column = 0, row = 0;
    bool start = false;
    bool reachable = false;             // from the start scene
    bool end = false;                   // the node that stands for `end`: not a scene
};
struct StoryEdge {
    std::string from, to;               // scene ids; `to` may be "end", or a scene that is not there
    std::string label;                  // the choice's words, "" for the fall-through
    int beat = -1;                      // the choice's beat in `from`, -1 for the fall-through
    bool broken = false;                // `to` names no scene
};
struct StoryGraph {
    std::vector<StoryNode> nodes;
    std::vector<StoryEdge> edges;
    int columns = 0, rows = 0;          // the size of the grid the nodes sit on

    const StoryNode* node(const std::string& id) const;
};
StoryGraph story_graph(const Story& story);

// ---- Words and time -------------------------------------------------------------------------------
// Words a player reads: lines and choices, not the speakers' names.
int story_word_count(const StoryScene& scene);
int story_word_count(const Story& story);
// At 200 words a minute.
double story_reading_minutes(int words);
// The words of the longest way through from the start that repeats no scene (one choice a scene).
int story_longest_words(const Story& story);

// ---- Strings still in the code --------------------------------------------------------------------
struct StoryStrings {
    bool scanned = false;
    int count = 0;                      // quoted sentences of four words or more
    std::vector<std::string> examples;  // up to 5: "src/ui.js:12: You are late again, friend"
};
// A light scan of src/ (.js .ts .gd .cs, at most 400 files) for sentences a player would read.
StoryStrings story_strings_in_code(const std::filesystem::path& root);

// ---- Checks ---------------------------------------------------------------------------------------
struct StoryCheck {
    std::string id;            // "text", "start", "reach", "leads", "ending", "voices", "length", "strings"
    bool passes = true;
    std::string title;         // "Voices"
    std::string words;         // "Oro asks a question in ferry"
    std::string scene;         // the scene to open, "" when it names none
    int beat = -1;             // and the beat in it
};
// `session_minutes` is the session the Bible promises; 0 when it says none. `strings` is what
// story_strings_in_code found; left out, the strings check reads the story files alone.
std::vector<StoryCheck> check_story(const Story& story, double session_minutes, const StoryStrings& strings = {});
int story_checks_failing(const std::vector<StoryCheck>& checks);

// ---- What the game loads --------------------------------------------------------------------------
// {"start": id, "scenes": {id: {"title", "beats": [{"speaker","words"} | {"choice","lines","leads"}], "next"}}, "characters": [...]}
std::string story_json(const Story& story);
// Writes story.json in the story folder. "" on success, else why not.
std::string export_story(const std::filesystem::path& root, const Story& story);
// True when story.json is missing or older than a scene or the characters. False with no scenes.
bool story_export_stale(const std::filesystem::path& root);

// True when the story folder has scenes, or the idea and genre say a game with words (a visual novel,
// a dating sim, an RPG, narrative, story, dialogue, adventure, interactive fiction; English and Spanish).
bool game_has_words(const std::filesystem::path& root, const std::string& idea_and_genre);

// ---- The crew's command ---------------------------------------------------------------------------
struct StoryCommand { const char* name; const char* takes; const char* summary; };
// What /story takes: write, branch, character, voice, trim, strings, critique.
const std::vector<StoryCommand>& story_commands();
// What the narrative designer is asked, for "/story <words>": the command, and what Story has open.
struct StoryContext {
    std::string scene;              // the scene's id, "" when none is open
    int beat = -1;
    std::string failing;            // the checks that fail, one a line
    std::string folder = "story";   // where the game keeps its story, from its root
};
std::string story_command_prompt(const std::string& words, const StoryContext& context);

} // namespace stellar
