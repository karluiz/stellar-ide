// The person directs the game (Nebula): what the crew leaves for them to decide, as files Stellar
// turns into choices on the Stage.
//   notes/look/directions.json  three pictures of the game, to choose its look by eye
//   notes/look/review.json      how the running game compares with the picture chosen
//   notes/decisions.json        what the crew needs the person to say
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

struct StyleLock;
struct TuningValue;

// ---- The look, chosen by eye ------------------------------------------------------------------
struct LookOption {
    std::string id, name, why, cost, light, outline;
    std::filesystem::path picture;                                  // a file that is there
    std::vector<std::pair<std::string, std::string>> palette;       // name, "#RRGGBB"
    bool recommended = false;
};
struct LookBoard {
    std::string scene, chosen;
    std::vector<LookOption> options;                                // three at most, each with its picture
    bool waits() const { return !options.empty() && chosen.empty(); }
    const LookOption* pick() const;                                 // the one chosen
};
std::filesystem::path look_board_file(const std::filesystem::path& root);
LookBoard read_look_board(const std::filesystem::path& root);
// The person chose: the style lock takes the picture's palette, light and outline and names it as its
// target; the Studio Bible says which look it is. Throws when it cannot be written.
void choose_look(const std::filesystem::path& root, const std::string& id);

// ---- The honest check ---------------------------------------------------------------------------
enum class LookVerdict { None, Prototype, Close, There };
struct LookReview {
    LookVerdict verdict = LookVerdict::None;
    std::string why;
    std::vector<std::string> gaps;                                  // three at most, worst first
};
LookReview read_look_review(const std::filesystem::path& root);
// What a photograph of the running game says by itself: the share of it that is one flat colour.
struct SceneMeasure {
    float flat = 0;                                                 // 0..1, black bars round the game aside
    bool blank = false;                                             // nothing drawn yet (one colour, all of it)
    bool empty() const { return !blank && flat > 0.45f; }
};
SceneMeasure measure_scene(const std::uint8_t* rgba, int width, int height);

// ---- Your call -----------------------------------------------------------------------------------
struct DecisionOption { std::string label, effect; bool recommended = false, current = false; };
struct Decision {
    std::string id, question, why, answer;
    std::vector<DecisionOption> options;                            // two or three
    bool sent = false;                                              // the crew has been told
    bool open() const { return answer.empty(); }
};
std::filesystem::path decisions_file(const std::filesystem::path& root);
std::vector<Decision> read_decisions(const std::filesystem::path& root);
void answer_decision(const std::filesystem::path& root, const std::string& id, const std::string& label);
// A question Stellar itself asks (a friend's note, a way to play the genre makes matter): added to the
// file as an open call, unless one with its id is there already. False when it was there.
bool offer_decision(const std::filesystem::path& root, const Decision& one);
// What the crew is told of the answers it has not heard; "" when there are none. Answers that keep the game
// as it is need no run: `changes` says whether any asks for one.
std::string decisions_prompt(const std::vector<Decision>& decisions, bool& changes);
void decisions_were_sent(const std::filesystem::path& root);

// ---- One next move -------------------------------------------------------------------------------
struct StudioState {
    bool starts = false;         // the game has a command that starts it
    int builds = 0;              // runs that changed it
    LookBoard board;
    LookReview review;
    SceneMeasure scene;          // the last photograph of the running game
    bool photographed = false;
    int plays = 0, stuck = 0;    // the last playtest
    std::string task, task_note; // the plan's next task
};
struct NextMove {
    enum class Kind { None, ChooseLook, Prompt, Playtest, Task } kind = Kind::None;
    std::string title, why, button, prompt;
};
NextMove studio_next_move(const StudioState& state);

// ---- /look --------------------------------------------------------------------------------------
const char* look_skill_text();
std::string look_command_prompt(const std::string& said);
// What every run in a game is told about leaving choices to the person.
std::string direction_rules();

// The names of the feel dial's numbers the game's own code never reads (none when the code reads them in
// a way that cannot be told, or when there is no code yet).
std::vector<std::string> unused_tuning(const std::filesystem::path& root, const std::vector<TuningValue>& values);

} // namespace stellar
