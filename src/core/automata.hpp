#pragma once

#include "sandbox.hpp"
#include "service.hpp"

#include <atomic>
#include <memory>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <deque>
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
    std::vector<std::string> skills;   // the skills the person gave it, by name: the workspace's, an insignia's or one on this machine
    std::string skills_told;   // not kept: where the given ones outside the workspace are written, and which it was not given (Automata::automatons)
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
    std::vector<std::string> others;        // what the others who live here have waiting for the person, a line each: not to be made again
    std::vector<std::string> lessons;       // its playbook: what the person's answers to its work have taught it (playbook.md)
    std::vector<std::string> decisions;     // what the person decided here, for everyone who lives here (decisions.md)
    std::vector<std::string> issues;        // open issues the person wrote on GitHub, "#12 the title" each
    std::vector<std::string> ideas;         // what the person left for whoever fits (ideas.md), not taken yet
    std::vector<std::string> proposed;      // what it proposed itself and the person has not answered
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
    std::string idea;               // the idea of its person's that its step takes up, as it was written
    std::string propose;            // something worth making that nobody asked for: its person says yes or no
};
AutomatonBeat automaton_beat(const std::string& answer);

// The task for the step it decided on, in a worktree of its own.
// `lessons`: its playbook, so that what it makes is what gets merged here.
std::string automaton_contract(const Automaton& who, const std::string& step, const std::vector<std::string>& lessons = {});
// A change larger than this is not opened: it is turned back to be made in parts, because nobody reads it.
constexpr int kAutomatonMostFiles = 20, kAutomatonMostLines = 600;
// What kind of change it is, by its files: "docs", "tests", "config" or "code". The Captain's word is counted by kind.
std::string automaton_change_kind(const std::vector<std::string>& files);
// The Captain, in a turn of its own after the second reader: would the person merge this? It is given the change,
// what was checked, and what the person merged and closed here before, with their reasons. It ends "CAPTAIN: merge|close — why".
std::string automaton_judge_prompt(const Automaton& who, const std::string& title, const std::string& kind, const std::string& size,
                                   const std::string& diff, const std::string& checked, const std::vector<std::string>& decisions);
// Its playbook has grown long: it is asked to keep what the lines say in a few, adding nothing ("RULE: …" each).
std::string automaton_learn_prompt(const Automaton& who, const std::vector<std::string>& lessons);
std::vector<std::string> automaton_rules(const std::string& answer);
// The task of bringing a pull request of its own up to date: the base was merged into its worktree and
// `files` came out with both sides in them.
std::string automaton_mend_prompt(const Automaton& who, const std::string& title, const std::string& base, const std::vector<std::string>& files);
// The task of answering what was said on a pull request of its own, or what its checks showed.
std::string automaton_answer_prompt(const Automaton& who, const std::string& title, const std::string& asks);
// What a pull request asks of its author, from what GitHub says of it (`pull`: "comments", "reviews", "inline",
// "statusCheckRollup", "headRefOid"): words by those who may write to the repository, and checks that failed.
// `mark`: what was already taken up; it comes back as what now is. Empty when nothing new asks for anything.
std::string automaton_asks(const nlohmann::json& pull, std::string& mark);
// How a step's answer ends: "RESULT: done" or "RESULT: blocked: why", and "PROOF: what was checked".
struct AutomataResult {
    bool said = false;      // the answer has a RESULT line
    bool done = false;
    std::string reason;     // why it is blocked
    std::string proof;
    std::string title;      // its pull request's title
    std::string what;       // what it changed
    std::string why;        // the goal the change serves
    std::string look;       // where whoever reviews it should look first
    std::string left;       // what is left for a later change, when the work was larger than this one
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

// What a turn is doing, said in a few words from one event of its agent ("Reading src/core/automata.cpp",
// "Running cmake --build build"): empty for an event that says nothing of it. `root`: where the turn works,
// taken off the paths. `file`: the file it changes, when it changes one.
std::string automaton_doing(const ClaudeEvent& event, const std::string& root, std::string* file = nullptr);
// The same, with what is under the words: its sign ("run", "read", "edit", "find", "web", "list", "help",
// "use"), the thing itself (the whole command, the path, the pattern) and the file it changes. A command
// that says what it is for is told by that, and the command is its detail.
struct AutomatonStep {
    std::string line, sign, detail, file;
};
AutomatonStep automaton_step(const ClaudeEvent& event, const std::string& root);

// A skill and the shelf it is on: "workspace" (.stellar/skills, .agents/skills, .claude/skills of the
// workspace), "insignia" (those switched on here) or "machine" (~/.claude/skills, ~/.agents/skills). A name
// on two shelves is on the first. `describe`: read each one's description too.
struct ShelfSkill {
    std::string name, description, shelf, insignia;
    std::filesystem::path file;   // its SKILL.md
};
std::vector<ShelfSkill> skills_on_shelves(const std::filesystem::path& workspace, bool describe);
// The skills an answer says it missed ("MISSED: animate"), and the answer without those lines.
std::vector<std::string> automaton_missed(std::string& answer);

// A turn as it was written while it happened (.stellar/automata/turns/<its chat>.jsonl, out of git like
// the rest of .stellar): "start", then "think" and "say" (its words), "step" (something it did, with the
// thing itself in `detail`), "out" (what came of the step of that `id`) and "end" (with what it cost).
struct AutomatonTurnLine {
    std::string type;
    std::int64_t at = 0;
    std::string id, line, sign, detail, file, text, kind, who;
    bool error = false;
    double cost = 0.0;
};
// The file of a turn, by its chat (or, for a turn with none, its kind and when it began).
std::filesystem::path automaton_turn_file(const std::filesystem::path& folder, const std::string& thread);
std::vector<AutomatonTurnLine> automaton_turn(const std::filesystem::path& file);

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
    std::string kind;           // what kind of change it is: "docs", "tests", "config" or "code"
    double cost_usd = 0.0;
    std::int64_t at = 0;
    bool conflicts = false;     // GitHub says its pull request cannot be merged: the base changed the same lines since
    bool behind = false;        // its checks fail and its branch is behind the base: Stellar brings it up to date before anything is asked
    int mends = 0;              // how many times its author tried to bring it up to date since it last could be merged
    std::string mend_note;      // why the last try did not work
    bool mending = false;       // it was brought up to date and waits for Stellar's check before it is pushed again
    bool mend_asked = false;    // its person asked for it: it is done awake or not (not kept)
    std::string asks;           // what was said on its pull request, or which of its checks failed, and waits for its author's answer
    std::string asks_mark;      // what of that was already seen
    int answers = 0;            // how many times its author tried to answer it
    std::string answer_note;    // why the last try did not work
    bool answering = false;     // an answer was made and waits for Stellar's check before it is pushed
    bool stale = false;         // it waited a fortnight without a word, and its author was told so
    std::string snapshot;       // the change as it was before an answer was begun, to put back when the answer fails
};

struct AutomataLogLine {
    std::int64_t at = 0;
    std::string kind;       // "beat", "do", "ready", "blocked", "tell", "landed", "dropped", "born", "stop", "on", "off", "skip", "check", "read", "captain"
    std::string who;        // an automaton's name, or empty
    std::string text;
    std::string slug;       // whose line it is, as its folder; empty for the home's own
    std::string thread;     // the chat of the turn it tells of, when it tells of one
};

// Something an automaton made that its person already decided on: kept, so its past work can be read.
struct AutomataPast {
    std::int64_t at = 0;    // when it was merged or closed
    std::string who;        // its slug
    std::string name;
    std::string title;
    std::string url;        // its pull request, when it had one
    bool merged = false;    // merged (or landed); otherwise closed (or dropped)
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
    std::vector<std::string> allowed;    // the hosts a sealed one may reach ("github.com", ".npmjs.org" for all under it); empty: all, as before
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
    std::string learned;            // the day it last went over its playbook
    std::map<std::string, int> missed;   // a skill it was not given and said it would have used: how many turns said so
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
    // Its pull requests are asked about again now (one was refused), and one change is brought up to date
    // with its base by its author, awake or not: asked of whichever process runs the loop.
    void ask_look() const { ask("look"); }
    void ask_mend(const std::string& worktree) const { ask(("mend." + worktree).c_str()); }
    void ask_heard(const std::string& thread) const { ask(("heard." + thread).c_str()); }   // what it told its person is seen to
    // What was said on one change's pull request is answered by its author, awake or not.
    void ask_answer(const std::string& worktree) const { ask(("answer." + worktree).c_str()); }
    // Why the person closes one change, in their words: its author learns from it, and so does everyone here. Any process may,
    // before the pull request is closed.
    void ask_why(const std::string& worktree, const std::string& words) const;
    // Something the person would like done here, left for whoever it fits (ideas.md). Any process may.
    void add_idea(const std::string& words) const;
    void drop_idea(const std::string& words) const;
    // What is in ideas.md: each line, and who took it up when someone did.
    // `proposed`: one of them proposed it and the person has not said yes yet; it is not anyone's to make until they do.
    struct Idea { std::string text; std::string taken; std::string proposed; };
    // The person says yes to what one of them proposed: it becomes an idea, and its proposer is told it is its to make.
    void accept_idea(const std::string& words) const;
    std::vector<Idea> ideas() const;
    // What one has learned (playbook.md), and what was decided here for all (decisions.md): the newest lines, oldest first.
    std::vector<std::string> lessons(const std::string& slug, size_t newest = 40) const;
    std::vector<std::string> decisions(size_t newest = 40) const;
    // What happened since `since`, counted from the log: for whoever comes back.
    nlohmann::json recap(std::int64_t since, std::int64_t now) const;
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
    // What was decided on already, newest first: one's own (its slug), or everyone's (empty).
    std::vector<AutomataPast> past(const std::string& slug = "", size_t newest = 40) const;
    // Who the person needs, in loose words: an agent names it and writes its purpose, and it is born,
    // awake or not. Only for the process that runs the loop.
    void add_wish(const std::string& words, std::int64_t now);
    // Everything a client shows: the settings, who lives here and how each is, what waits, the log.
    nlohmann::json to_json(std::int64_t now) const;

private:
    struct Current {
        std::string kind;       // "mend" (it brings a pull request of its own up to date with its base), "beat", "do", "talk", "birth", "check" (Stellar's own check runs), "read" (the second reader) or "captain" (the Captain's answer in shadow to what one tells)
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
    // The talk under way, when its person speaks to one: it is answered beside whatever turn is under way, not after it.
    Current talking_;
    bool talk_capped_ = false;
    bool beside_ = false;                     // a talk is ending while another turn runs: what it decided to make waits for its heartbeat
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
    // The turn under way as it happens, for whoever watches: kept in now.json beside state.json, written at
    // most once a second and removed when the turn ends. Nothing is asked of a model for it.
    struct Trace {
        std::string key;                      // the turn it is of: its kind and its chat
        std::int64_t since = 0;
        std::string line;                     // what it does now
        std::deque<std::pair<std::int64_t, std::string>> trail;   // what it did before, the newest last
        std::vector<std::string> files;       // what it changed
        std::string thought, saying;          // the end of what it thinks and of what it says
        int tools = 0;
        bool dirty = false;
        std::int64_t written = 0;
        std::string log;                      // the file the whole turn is written to, line by line
        std::string thinking, speaking;       // its words since the last line written, whole
        double cost = 0.0;
    };
    Trace trace_;
    void follow(const std::vector<ServiceEvent>& events, std::int64_t now);
    void write_turn(const nlohmann::json& line);       // one more line of the turn under way
    void write_turn_words(std::int64_t now);           // what it thought and said since the last one
    int captain_judged_ = 0, captain_agreed_ = 0;   // the Captain in shadow against what the person did
    // The same by kind of change: how many it judged, how many as the person did, and how many it would have merged that they closed.
    struct Tally { int judged = 0, agreed = 0, false_accepts = 0; };
    std::map<std::string, Tally> captain_kinds_;
    // Issues on GitHub: the highest number seen (-1: never looked), when it was last asked, and those open that the person wrote.
    int issues_mark_ = -1;
    std::int64_t issues_checked_ = 0;
    std::int64_t egress_checked_ = 0;         // when the filter for sealed ones was last made sure of
    std::string egress_mark_;                 // the list and the image it was made sure of
    bool egress(std::int64_t now);            // the filter beside the sealed ones is up, when their person set a list
    std::vector<std::string> issues_;
    bool sense(std::int64_t now);                                    // what the person opened on GitHub since
    void write_lesson(const std::string& slug, std::int64_t at, const std::string& text) const;
    void write_decision(std::int64_t at, const std::string& text) const;
    bool judge(CoreService& service, const Automaton& who, std::int64_t now);        // the Captain's own turn, after the reader
    bool learn(CoreService& service, const Automaton& who, std::int64_t now);        // its playbook is long: it keeps it in a few lines

    void save() const;
    bool read_settings(AutomataSettings& settings) const;
    void ask(const char* order) const;
    bool orders(CoreService& service, std::int64_t now);             // what the person asked for through the files
    void write_past(std::int64_t at, const std::string& who, const std::string& name, const std::string& title, const std::string& url, bool merged) const;
    void fill_past() const;   // once: what the log tells of from before past work was kept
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
    void land(const Automaton& who, std::int64_t now);
    bool mend(CoreService& service, std::int64_t now);                               // a change that conflicts with its base is brought up to date by its author
    bool mended(CoreService& service, const Automaton& who, AutomataItem item, std::int64_t now);   // the merge is made: the check, then the push
    void reland(const Automaton& who, AutomataItem item, std::int64_t now);          // pushed again to its pull request
    void unanswered(AutomataItem item, const std::string& why, std::int64_t now);    // an answer that did not hold: the change is put back as it was
    void unmended(AutomataItem item, const std::string& why, std::int64_t now);      // it could not: the change waits as it was                               // it opens as a pull request
    void setback(const Automaton& who, const std::string& step, const std::string& why, bool soon, double cost, const std::string& thread, std::int64_t now);
    void write_tried(const std::string& slug, std::int64_t at, const std::string& step, const std::string& outcome) const;
    std::string worktree_path(const std::string& id) const;
    TurnRequest turn(bool glance, const Automaton* who = nullptr) const;   // (who: its own mind, when it has one)                             // a turn as an automaton, on the harness and model of the settings
};

} // namespace stellar
