#pragma once

#include "claude.hpp"
#include "endurance.hpp"
#include "knowledge.hpp"
#include "threads.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

// The Captain: one voice that knows what every chat, change, check, mission and accepted decision of
// a workspace says. Everything here reads what Stellar already stores; only a question goes to a model.
namespace stellar {

// What the Captain may read (Settings › Captain).
struct CaptainReads {
    bool chats = true;
    bool changes = true;     // changes and checks
    bool knowledge = true;
    bool archived = false;
};

enum class CaptainKind { Decision, Chat, Change, Check, Mission, Knowledge };
const char* captain_kind_label(CaptainKind kind);    // "Decision"
const char* captain_kind_heading(CaptainKind kind);  // "Decisions"

// One thing that can be found, quoted and opened.
struct CaptainRecord {
    CaptainKind kind = CaptainKind::Chat;
    std::filesystem::path workspace;
    std::string title;
    std::string summary;     // one line under the title
    std::string text;        // everything searched, and what a model is given
    std::int64_t at = 0;     // Unix seconds, 0 when unknown
    bool failed = false;
    // Where it opens: a chat, a task's file in Review, a check, a mission's run, a knowledge record.
    std::string thread;
    std::string checkpoint;
    std::string path;
    std::string target;
};

// A chat as the briefing and the log see it.
struct CaptainChat {
    std::filesystem::path workspace;
    std::string id;
    std::string title;
    std::string agent;
    std::int64_t updated_at = 0;
    bool archived = false;
    bool failed = false;
    std::string error;
    std::string question;    // what the agent asked last, when its answer ends by asking
    std::string note;        // the last summary it left for the team
    std::string proof;       // "8 tests passed"; empty when nothing was checked
    bool proof_failed = false;
    bool changed = false;    // its last task changed files…
    bool reviewed = false;   // …and some of them were kept
    std::string checkpoint;  // its last task
    std::vector<std::string> files;
    std::vector<std::int64_t> sent;   // when each message was sent
    bool automata = false;   // a turn of an automaton's (a heartbeat, a step, a reading): found by a search, never counted as a thing done
};

struct CaptainLibrary {
    std::vector<CaptainRecord> records;
    std::vector<CaptainChat> chats;       // newest first
    void add(CaptainLibrary other);
};

// Reads a workspace's stores. A store that cannot be read is left out, never fatal: call it off the
// interface thread, it reads many files.
CaptainLibrary captain_read(const std::filesystem::path& workspace, const CaptainReads& reads);

// The sentence an answer ends with when it asks something; "" when it does not.
std::string captain_question(const std::string& answer);

struct CaptainHit {
    size_t record = 0;
    double score = 0.0;
    std::string excerpt;                                  // the words around the match
    std::vector<std::pair<size_t, size_t>> title_marks;   // matches in the title: from, length (bytes)
};
// Every word of the query must be found. Best first; at most `per_kind` of each kind.
std::vector<CaptainHit> captain_search(const CaptainLibrary& library, const std::string& query, size_t per_kind = 4);

// What to say before anything is asked.
struct CaptainNeed {
    enum class Why { Question, Failed, Checks };
    Why why = Why::Question;
    size_t chat = 0;
    std::string key;         // names this very need, so setting it aside lasts until the chat moves on
    std::string text;
};
struct CaptainBrief {
    std::vector<CaptainNeed> needs;
    std::vector<size_t> landed;     // chats that finished since the last visit, newest first
    bool since_last = false;        // false: nothing new, `landed` holds the latest ones instead
};
CaptainBrief captain_brief(const CaptainLibrary& library, std::int64_t since, std::int64_t now,
                           const std::vector<std::string>& set_aside);
std::string captain_headline(size_t landed, bool since_last, size_t needs, size_t running);

// What has been worked on: the chats of some days, gathered by the part of the project they changed.
struct CaptainBar {
    int from = 0, to = 0;    // days, both included
    size_t chat = 0;
    enum class State { Landed, Waiting, Running } state = State::Landed;
};
struct CaptainLane {
    std::string name;
    std::string detail;                        // "4 chats, 1 test run failing"
    std::vector<std::vector<CaptainBar>> rows; // bars of a row never overlap
    size_t chats = 0;
    size_t more = 0;                           // chats that found no room
};
struct CaptainLog {
    std::string headline;
    std::string detail;
    std::int64_t first_day = 0;                // local midnight of the first day
    int days = 7;
    std::vector<CaptainLane> lanes;
};
// `end` is any moment of the last day shown. `running` holds the chats working now.
CaptainLog captain_log(const CaptainLibrary& library, std::int64_t end, int days, const std::vector<std::string>& running);
// The log as a note for a stand-up, in Markdown.
std::string captain_standup(const CaptainLibrary& library, const CaptainLog& log);

// Work the Captain proposes. Nothing runs until the person launches it.
struct CaptainOrder {
    std::string title;
    std::string task;
    std::string note;                  // why, or what it is based on
    std::string agent;
    Harness harness = Harness::ClaudeCode;
    bool read_only = false;
    std::string thread;                // the chat it goes on in; empty: one of its own
    std::vector<std::string> files;    // what it expects to change
    std::vector<int> needs;            // indices of the orders that must land first
    // "proposed", then "waiting", "running", and "landed", "failed", "stopped" or "held" (a need failed).
    std::string state = "proposed";
};
struct CaptainPlan {
    std::string done;                  // what done means
    std::vector<CaptainOrder> orders;
    bool live() const;                 // launched, and something still runs or waits
};
// Two orders that write the same file, or that do not say what they write, go one after the other.
void captain_sequence(CaptainPlan& plan);
// Orders whose needs have landed; marks "held" those that can no longer start.
std::vector<size_t> captain_ready(CaptainPlan& plan);

// Something of Stellar's own that the Captain proposes to make: knowledge to keep, a design session,
// a mission. Like an order, it exists only once the person says so.
struct CaptainCreation {
    enum class Kind { Knowledge, Design, Mission };
    Kind kind = Kind::Knowledge;
    std::string title;
    std::string note;             // why, in a sentence
    GraphOperation fact;          // Knowledge
    std::vector<GraphOperation> links;   // Knowledge: what it applies to, and what it disagrees with
    std::string brief;            // Design: what Tesseract is asked for
    EnduranceWorkflow mission;    // Mission; its path is chosen when it is saved
    std::string error;            // why it cannot be made as it stands
    std::string draft;            // the text as it was last typed, while it makes no sense yet
    std::string state = "proposed";   // then "made"
    std::string made;             // what it became: the record's id, the mission's file
};
// The text a creation can be changed through, and back. Knowledge: its name, then its reason.
// A mission: its YAML. `error` says when the text makes no sense.
std::string captain_creation_text(const CaptainCreation& creation);
void captain_edit_creation(CaptainCreation& creation, const std::string& text);

// "Weekdays at 09:00", "Every hour, at 15 past"; the expression itself when it says something rarer.
std::string captain_schedule_words(const EnduranceRecurrence& recurrence);
// How often a schedule fires in the next 30 days, counted up to `limit`.
int captain_runs_a_month(const EnduranceRecurrence& recurrence, std::int64_t now, int limit = 1000);
// What to know before a mission is saved: that it changes files, and whether it asks first.
std::string captain_mission_effects(const EnduranceWorkflow& mission);

// Accepts one record without touching what waits for review: accepting a proposal clears the staged
// writes, and those belong to another review.
void captain_keep(KnowledgeGraph& graph, const GraphOperation& fact, const std::vector<GraphOperation>& links = {});
// Saves a mission under a file name of its own and returns it. Never replaces a mission.
std::filesystem::path captain_save_mission(const EnduranceStore& store, EnduranceWorkflow mission);

// A question for the model, with the sources it may cite as [1], [2]…
struct CaptainQuestion {
    std::string prompt;
    std::vector<CaptainRecord> sources;
};
struct CaptainCrew {
    std::vector<std::pair<std::string, std::string>> agents;  // name, description
    std::vector<Harness> harnesses;                            // installed here
    Harness harness = Harness::ClaudeCode;                     // the one new chats use
    std::vector<std::string> missions;                         // each saved mission and when it runs
    std::vector<std::string> facts;                            // ids of accepted records, to say when one is replaced
    std::string knowledge;                                     // knowledge_digest of them
};
CaptainQuestion captain_ask(const CaptainLibrary& library, const std::string& question, const std::string& earlier,
                            const CaptainCrew& crew, std::int64_t now);

// What came back. Sources are renumbered in the order the answer cites them.
struct CaptainReply {
    std::string headline;
    std::string body;                  // Markdown; each citation is a link to captain:N (from 1)
    std::vector<CaptainRecord> sources;
    CaptainPlan plan;
    std::vector<CaptainCreation> creations;
};
// Reads an answer, whole or still streaming: a block of orders is kept out of the text from its
// first line, and read once it is complete.
CaptainReply captain_reply(const std::string& text, const std::vector<CaptainRecord>& sources, const CaptainCrew& crew);

// "today", "yesterday", "Tuesday", "3 weeks ago".
std::string captain_when(std::int64_t at, std::int64_t now);

// What the Captain remembers in a workspace: .stellar/captain.json.
class CaptainStore {
public:
    CaptainStore() = default;
    explicit CaptainStore(std::filesystem::path workspace);
    void load();
    void save() const;

    std::int64_t last_seen = 0;             // when the briefing was last closed
    std::vector<std::string> set_aside;     // needs put away
    std::vector<std::string> asked;         // the newest first, at most 12
    CaptainPlan plan;                       // the orders launched last

private:
    std::filesystem::path path_;
};

} // namespace stellar
