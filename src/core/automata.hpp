#pragma once

#include "sandbox.hpp"
#include "service.hpp"

#include <atomic>
#include <memory>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace stellar {

// Automata: the automatons that live in a workspace. Each is born there with a name and one sentence
// of purpose, and from then on decides for itself what to do about it and when. The workspace is its
// home: it reads and changes things only there. The harness is its heart and its brain: a heartbeat
// is one turn in which it looks at what changed in its home, says how it feels about its purpose,
// keeps its own goals, and decides one thing: rest, take a step, or tell the person something. A
// step is made in a Git worktree of its own and waits there for the person; nothing lands by itself.
//
// Each one has a folder of its own, .stellar/automata/<slug>/:
//   self.md      who it is: its name, its purpose, why the person wanted it, what it must never
//                touch, when it was born, its energy for a day, and whether it is asleep
//   goals.md     the goals it set itself, each with its reason; it rewrites them at a heartbeat
//   journal.md   what it did and thought, in its own voice; it reads the end of it at every heartbeat
// Beside them, for the home: settings.json (awake or not, the day's limit for all of them, the
// harness), state.json (how each one feels, when its heart beats next, what waits for the person)
// and log.jsonl. One process runs the loop and owns state.json; every other one asks through files.

struct AutomatonGoal {
    std::string text;
    std::string because;    // why it chose this, in its own words
};

struct Automaton {
    std::string slug;       // its folder's name
    std::string name;
    std::string purpose;    // what it is for, in its own voice ("I keep main green.")
    std::string why;        // why the person wanted it
    std::string never;      // what it must not touch
    std::string born;       // the day, as 2026-12-24
    double energy_usd = 5.0;   // what it may spend in a day
    bool asleep = false;
    // Its own mind, which only its person sets: the harness it thinks with, and the model and the effort for a step
    // and for a glance. An empty harness: it has none of its own, and thinks as the workspace's default says.
    std::string harness, model, effort, beat_model, beat_effort;
    std::string sandbox;       // where its turns run: "open", "fenced" or "sealed" (sandbox.hpp); empty: as the workspace says. Only its person sets it.
    std::string face;          // how the person chose it to look ("rose round lashes ribbon": colour, head, eyes, what it wears); empty: from its name
    std::vector<std::string> skills;   // the workspace's skills the person gave it, by name
    std::string notes;         // what the person wants it to know, in their words: everything in self.md that is not a field
    std::vector<AutomatonGoal> goals;
};

struct AutomatonEntry {
    std::string when;       // "2026-12-24 20:55"
    std::string text;
};

// A name as a folder: lowercase letters, digits and dashes ("Inbox Keeper" is "inbox-keeper").
std::string automaton_slug(const std::string& name);
// self.md and back.
Automaton parse_self(const std::string& text);
std::string self_text(const Automaton& who);
// The same text asleep or awake: its State line written or removed. Every other line stays.
std::string self_with_state(const std::string& text, bool asleep);
// The same text with another energy for a day: its Energy line rewritten, or added after its fields.
std::string self_with_energy(const std::string& text, double usd);
std::string self_with_sandbox(const std::string& text, const std::string& key);
// goals.md and back: "- the goal — because the reason".
std::vector<AutomatonGoal> parse_goals(const std::string& text);
std::string goals_text(const std::string& name, const std::vector<AutomatonGoal>& goals);
// journal.md: "## 2026-12-24 20:55" then what it wrote. The newest `newest` entries, oldest first.
std::vector<AutomatonEntry> parse_journal(const std::string& text, size_t newest = 8);

// What an automaton is told at a heartbeat, beside who it is.
struct BeatContext {
    std::string now;                        // "2026-12-24 20:55, Thursday"
    std::string last_beat;                  // how long ago its heart last beat; empty at its first
    std::string changes;                    // what changed in its home since: commits and files, as git says it
    std::vector<AutomatonEntry> journal;    // the end of its journal
    std::vector<std::string> waiting;       // its changes that wait for the person, a line each
    std::vector<std::string> news;          // what became of its work since (landed, dropped, a step that did not work)
    std::string absent;                     // what git ignores in its home, a path each: a step's worktree has none of it
    double energy_left = 0.0;
    bool may_step = true;                   // false while a change of its waits for the person
    std::vector<std::string> tried;         // what it tried lately and how each went, a line each (tried.md)
    bool calm = false;                      // three steps in a row did not work: it may only rest or tell
};
std::string automaton_beat_prompt(const Automaton& who, const BeatContext& context);

// What it answered: how it feels, its goals now, and the one thing it decided.
struct AutomatonBeat {
    bool said = false;              // the answer has a DECISION line
    std::string feeling;            // one word: uneasy, settled, proud…
    std::string feeling_line;       // and why, in a sentence
    bool has_goals = false;
    std::vector<AutomatonGoal> goals;
    std::string decision;           // "rest", "step" or "tell"
    std::string step;               // the one small change it will make
    std::string tell;               // what it needs the person to know
    std::string journal;
    int next_minutes = 0;           // when it wants to wake next; 0: it did not say
};
AutomatonBeat automaton_beat(const std::string& answer);

// The task for the step it decided on, in a worktree of its own.
std::string automaton_contract(const Automaton& who, const std::string& step);
// How a step's answer ends: "RESULT: done" or "RESULT: blocked: why", and "PROOF: what was checked".
struct AutomataResult {
    bool said = false;      // the answer has a RESULT line
    bool done = false;
    std::string reason;     // why it is blocked
    std::string proof;
    std::string title;      // its pull request's title
    std::string what;       // what it changed
    std::string why;        // the goal the change serves
};
AutomataResult automata_result(const std::string& answer);
// Its pull request's description: what it changed, why, what it checked, and its name and purpose under it.
// `proof`: what Stellar itself checked and what a second reader said, put before its name.
std::string automaton_pull_request(const Automaton& who, const AutomataResult& result, const std::string& step, const std::string& proof = {});

// A second reader, who is not the one who made the change: it sees the change and what Stellar's own
// check showed, never the author's words. It says whether the change is sound, whether the "never"
// rule was kept, and, as the Captain in shadow, whether it would merge it in the person's name.
std::string automaton_reader_prompt(const Automaton& who, const std::string& step, const std::string& diff, const std::string& checked);
struct ReaderVerdict {
    bool said = false;              // the answer has a SOUND line
    bool sound = true;
    std::string sound_line;
    bool never_kept = true;
    std::string never_line;
    std::string captain;            // "merge" or "close"; empty: it did not say
    std::string captain_line;
};
ReaderVerdict automaton_reader(const std::string& answer);
// One of them has something to tell its person. The Captain, in shadow, says what it would answer in
// their name ("ANSWER: …"), or that only they can ("PERSON: why"). Nothing comes of it by itself: the
// person sees it beside what they were told, and may send it as their own word.
std::string automaton_captain_prompt(const Automaton& who, const std::string& tell, const std::string& intent, const std::vector<AutomatonEntry>& journal);
struct CaptainAnswer {
    bool answers = false;       // it would answer; false: only the person can, or it did not say
    std::string text;           // its answer, or why only the person can
};
CaptainAnswer automaton_captain(const std::string& answer);
// What Stellar itself sees of how one is doing, beside what it says it feels: empty when nothing strains it.
std::string automaton_strain(int setbacks, double spent, double energy, int waiting);

// Its person speaks to it. What it is told, and what it answered: its words to them (everything before
// the first of the lines it may end with), and what it decided about what they said.
struct TalkLine {
    std::int64_t at = 0;
    bool you = false;       // the person's words; false: its own
    std::string text;
};
struct TalkContext {
    std::string now;
    std::vector<AutomatonEntry> journal;
    std::vector<std::string> waiting;
    std::vector<TalkLine> before;           // what was said between them lately
    std::string absent;
    bool may_step = true;
};
std::string automaton_talk_prompt(const Automaton& who, const TalkContext& context, const std::string& words);
std::string automaton_reply(const std::string& answer);
// The beginning of what it said, on one line, cut at the end of a sentence where there is one.
std::string automata_said(const std::string& answer, size_t most);

// The agent the person talks with to make one (.stellar/agents/automata.md): the forge. It finds out
// who they need and writes that automaton's self.md; it never does the work itself.
std::string automata_agent_definition();
// The agent an automaton's own turns run as (.stellar/agents/automaton.md): no brief of its own beyond
// doing what the turn says and ending as the turn asks. Without it those turns would run as the
// workspace's orchestrator, whose own way of ending an answer replaces the lines a heartbeat ends with.
std::string automaton_agent_definition();
// Who the person asked for in loose words, from a device: what an agent is asked, and who is born
// from its answer. The words themselves, as its purpose, when the answer has no one.
std::string automaton_birth_prompt(const std::string& wish, const std::vector<Automaton>& living);
Automaton automaton_born(const std::string& answer, const std::string& wish, const std::vector<Automaton>& living, const std::string& today);

// Something of an automaton's that waits for the person.
struct AutomataItem {
    std::string who;        // its slug
    std::string name;
    std::string step;       // what it did, or tried
    std::string state;      // "ready": in a worktree, to review, with its pull request where one could be opened; "tell": it has something to say
    std::string thread;     // the chat where it was done
    std::string worktree;   // the worktree's id, when it changed files
    std::string proof;
    std::string reason;     // why it is blocked, or what it tells
    std::string title;          // its pull request's title
    std::string pull_request;   // where its pull request is, when one was opened
    std::string note;           // why there is no pull request, when there is none
    std::int64_t checked = 0;   // when its pull request was last asked about
    std::string sandbox;        // where it was made: "open", "fenced" or "sealed"
    std::string check;          // the command Stellar itself ran on the change; empty: none is set
    bool check_passed = false;
    std::string check_tail;     // the end of what that command printed
    std::string reader;         // what the second reader said of it
    std::string captain;        // the Captain in shadow: "merge" or "close" for a change, "answer" or "person" for what it tells; counts for nothing yet
    std::string captain_line;
    int files = 0, added = 0, removed = 0;
    double cost_usd = 0.0;
    std::int64_t at = 0;
};

struct AutomataLogLine {
    std::int64_t at = 0;
    std::string kind;       // "beat", "do", "ready", "blocked", "tell", "landed", "dropped", "born", "stop", "on", "off", "skip", "check", "read", "captain"
    std::string who;        // an automaton's name, or empty
    std::string text;
    std::string slug;       // whose line it is, as its folder; empty for the home's own
    std::string thread;     // the chat of the turn it tells of, when it tells of one
};

struct AutomataSettings {
    bool on = false;                // awake: their hearts beat
    double day_limit_usd = 20.0;    // for all of them together
    std::string harness = "claude";
    std::string model;              // for a step; empty: the harness's own default
    std::string beat_model = "sonnet";   // for a heartbeat and a birth on Claude Code: a glance does not need the largest model; empty: as a step
    std::string effort;             // how hard a step thinks ("low", "medium", "high", "xhigh"); empty: the harness's own default
    std::string beat_effort;        // the same for a heartbeat, a talk, the second reader and the Captain
    std::string sandbox = "fenced";  // where their turns run unless one's self.md says otherwise: the safeguard, on unless its person opens it
    std::vector<std::string> writable;   // what else a fenced or sealed one may write besides its worktree (a build cache: "~/.cache/ccache")
    std::string image;              // the Docker image a sealed one runs in (it must have the harness in it); empty: sealed is fenced
    std::string check;              // the command Stellar itself runs in a step's worktree before its pull request opens (the build, the tests); empty: none
    bool reader = true;             // a second reader reads each change before its pull request opens
    double wake_cap_usd = 1.0;      // the most one heartbeat, talk or reading may spend; 0: no cap
    double step_cap_usd = 8.0;      // the most one step may spend; 0: no cap
};

// How one of them is, kept by the loop.
struct AutomatonLife {
    std::string feeling;
    std::string feeling_line;
    std::int64_t last_beat = 0;
    std::int64_t next_beat = 0;     // 0: as soon as it may
    std::string head;               // the commit its home was at when it last looked
    std::string day;
    double spent_today = 0.0;
    int beats_today = 0;
    std::vector<std::string> news;  // what became of its work, to tell it at its next heartbeat
    int setbacks = 0;               // steps in a row that did not work
    std::string last_decision;      // what it decided at its last heartbeat; empty when something since asks for a real one
    int rest_minutes = 0;           // how long it chose to rest then
    int skips = 0;                  // wakes in a row that cost nothing: nothing had changed since it chose to rest
    int skipped_today = 0;
};

class Automata {
public:
    explicit Automata(std::filesystem::path workspace);

    void load();
    const AutomataSettings& settings() const { return settings_; }
    void set_settings(const AutomataSettings& settings, std::int64_t now);
    // Who lives here, read from their folders: the oldest first.
    std::vector<Automaton> automatons() const;
    std::filesystem::path folder() const { return folder_; }
    // Who one is, written again from its fields: its name, birth and sleep are kept as given. Any process may.
    void save_self(const Automaton& who) const;
    // One is put to sleep or woken: its self.md is rewritten. Any process may.
    void set_asleep(const std::string& slug, bool asleep) const;
    // What one may spend in a day: its self.md is rewritten. Any process may.
    void set_energy(const std::string& slug, double usd) const;
    // Where its turns run from its next one: "open", "fenced", "sealed", or empty for what the workspace says.
    void set_sandbox(const std::string& slug, const std::string& key) const;
    // Its own mind, written to its self.md; an empty harness takes it back to the workspace's default.
    void set_mind(const std::string& slug, const std::string& harness, const std::string& model, const std::string& effort, const std::string& beat_model, const std::string& beat_effort) const;
    // What one's turn is started inside, in `directory` (the workspace when empty), with `writable` the worktree it may change.
    SandboxPlan fence(const Automaton& who, const std::filesystem::path& directory = {}, const std::filesystem::path& writable = {}) const;
    // One heart beats now, asked of whichever process runs the loop.
    void ask_wake(const std::string& slug) const { ask(("wake." + slug).c_str()); }
    // Every heart beats at the next advance(), whenever each wanted to wake.
    void wake();
    // The same, and a stop, asked of whichever process runs the loop: it reads them within seconds.
    void ask_wake() const { ask("wake"); }
    void ask_stop() const { ask("stop"); }
    // Who the person needs, in loose words, asked of whichever process runs the loop: a file in wishes/,
    // which that process takes as add_wish() would.
    void ask_birth(const std::string& words) const;
    // The person speaks to one of them, asked of whichever process runs the loop: it answers at once,
    // awake or not, and what was said is kept in its talk.jsonl. Any process may.
    void ask_say(const std::string& slug, const std::string& words) const;
    // What was said between the person and one of them: the newest lines, oldest first.
    std::vector<TalkLine> talk_lines(const std::string& slug, size_t newest = 8) const;

    // The loop. Call it often from the one thread that owns `service`, with what service.poll()
    // just returned. It starts at most one turn at a time. True when something changed.
    bool advance(CoreService& service, const std::vector<ServiceEvent>& events, std::int64_t now);
    // Stops the turn under way: a step's change is discarded and nothing is counted.
    void stop(CoreService& service, std::int64_t now);

    bool working() const { return !current_.thread.empty(); }
    const std::vector<AutomataItem>& items() const { return items_; }
    std::vector<AutomataLogLine> log(size_t newest = 60) const;
    // Who the person needs, in loose words: an agent names it and writes its purpose, and it is born,
    // awake or not. Only for the process that runs the loop.
    void add_wish(const std::string& words, std::int64_t now);
    // Everything a client shows: the settings, who lives here and how each is, what waits, the log.
    nlohmann::json to_json(std::int64_t now) const;

private:
    struct Current {
        std::string kind;       // "beat", "do", "talk", "birth", "check" (Stellar's own check runs), "read" (the second reader) or "captain" (the Captain's answer in shadow to what one tells)
        std::string who;        // a slug; for a birth, the person's words
        std::string step;       // for a talk, what the person said
        std::string thread;
        std::string worktree;
        double cost_usd = 0.0;  // the highest figure the run has reported
    };

    std::filesystem::path root_;
    std::filesystem::path folder_;
    AutomataSettings settings_;
    Current current_;
    std::vector<AutomataItem> items_;
    std::map<std::string, AutomatonLife> lives_;
    std::string day_;                         // the local day spent_today_ is for
    double spent_today_ = 0.0;                // all of them, and the births
    std::string stopped_;                     // why none of them works, in a sentence; empty while they may
    std::int64_t next_check_ = 0;             // when the files are next read
    std::vector<std::string> wishes_;         // who the person asked for in loose words, not born yet
    // A step that said done, on its way to a pull request: checked by Stellar, read by a second reader.
    AutomataItem pending_;
    AutomataResult pending_result_;
    struct CheckJob { std::atomic<bool> done{false}; int code = -1; std::string out; };
    std::shared_ptr<CheckJob> check_job_;
    bool capped_ = false;                     // the turn under way passed its cap and was stopped
    int captain_judged_ = 0, captain_agreed_ = 0;   // the Captain in shadow against what the person did

    void save() const;
    bool read_settings(AutomataSettings& settings) const;
    void ask(const char* order) const;
    bool orders(CoreService& service, std::int64_t now);             // what the person asked for through the files
    void write_log(std::int64_t at, const std::string& kind, const std::string& who, const std::string& text,
                   const std::string& slug = {}, const std::string& thread = {}) const;
    void write_journal(const std::string& slug, std::int64_t at, const std::string& text) const;
    void write_born(Automaton who, std::int64_t now, const std::string& note);
    void roll_day(std::int64_t now);
    AutomatonLife& life(const std::string& slug, std::int64_t now);
    std::string home_head() const;
    std::string home_changes(const std::string& since) const;
    std::string home_absent() const;
    bool settle(std::int64_t now);                                   // worktrees the person landed or dropped
    bool finish(CoreService& service, std::int64_t now);             // the turn under way has ended
    bool birth(CoreService& service, std::int64_t now);              // the next wish becomes someone
    bool begin(CoreService& service, std::int64_t now);              // whose heart beats now, and start its turn
    bool step(CoreService& service, const Automaton& who, const std::string& what, std::int64_t now);
    bool talk(CoreService& service, std::int64_t now);               // the person spoke to one: it answers
    void write_talk(const std::string& slug, std::int64_t at, bool you, const std::string& text) const;
    bool may_step(const Automaton& who, std::int64_t now);           // it has energy, the home is awake, and fewer than three of its changes wait
    bool rest(const std::string& why, std::int64_t now);
    bool prove(CoreService& service, const Automaton& who, std::int64_t now);        // a step said done: what only its person may change, then the check
    void start_check();
    bool checked(CoreService& service, std::int64_t now);                            // Stellar's check has ended
    bool read_change(CoreService& service, const Automaton& who, std::int64_t now);  // the second reader's turn
    void land(const Automaton& who, std::int64_t now);                               // it opens as a pull request
    void setback(const Automaton& who, const std::string& step, const std::string& why, bool soon, double cost, const std::string& thread, std::int64_t now);
    void write_tried(const std::string& slug, std::int64_t at, const std::string& step, const std::string& outcome) const;
    std::string worktree_path(const std::string& id) const;
    TurnRequest turn(bool glance, const Automaton* who = nullptr) const;   // (who: its own mind, when it has one)                             // a turn as an automaton, on the harness and model of the settings
};

} // namespace stellar
