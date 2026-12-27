#pragma once

#include "claude.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace stellar {


// A file a run changed, with its added and removed line counts.
struct TurnFile {
    std::string path;
    char kind = 'M';    // A added, M modified, D deleted
    int added = 0;
    int removed = 0;
};

// A commit a run made in the workspace repository.
struct TurnCommit {
    std::string sha;
    std::string subject;
    int added = 0;
    int removed = 0;
};

// Figures for the closing line of a finished or stopped run.
struct ThreadRunClose {
    bool stopped = false;
    double elapsed_seconds = 0.0;
    int steps = 0;
    int changed_files = 0;
    int failed_steps = 0;
    bool usage_reported = false;
    double cost_usd = -1.0;
    int input_tokens = 0;
    int output_tokens = 0;
    std::string checkpoint_id;
    int cache_tokens = 0;   // input tokens read from the prompt cache, a part of input_tokens
    std::vector<TurnFile> files;
    std::vector<TurnCommit> commits;
    std::string team_note;  // the agent's own summary for the team, split off its answer
    int rating = 0;         // 1 helpful, -1 not helpful, 0 not rated
    std::string feedback;   // why it was not helpful
    size_t transcript_end = 0; // length of the chat transcript when this run ended, for forking
    // When the harness reported tokens but no cost: an estimate at list prices, and what it used.
    double estimated_cost_usd = -1.0;
    std::string estimate_basis;
};

struct ThreadMessage {
    std::string role;
    std::string text;
    bool user = false;
    // Absolute paths of the images sent with a user message, in the order of their [Image #N] numbers.
    std::vector<std::string> images;
    std::vector<int> image_numbers;
    // A "RUN CLOSE" entry closes a run: its figures, changes and the team note.
    bool has_close = false;
    ThreadRunClose close;
    std::int64_t at = 0;  // when a user message was sent (Unix seconds); 0 for older chats
    std::string reaction;  // how the agent reacted to a user message (a reaction_keys() word), if it did
    std::string insignia;  // the Stellar insignia an answer was made with (its id), if any
};

struct ConversationThread {
    std::string id;
    std::string title;
    std::string session_id;
    std::string transcript;
    Harness harness = Harness::KimiCode;
    std::string agent;   // who the chat is with; empty in chats saved before the picker existed
    std::int64_t updated_at = 0;
    bool archived = false;
    bool failed = false; // the last run in this chat ended in an error
    bool settled = false; // what its last answer asks was set aside by the person
    std::vector<ThreadMessage> messages;
    // Empty when the last run failed or the chat has not finished a run since these fields existed.
    ThreadRunClose last_run_close;
    bool has_last_run_close = false;
    std::string last_run_error; // set when failed is true and the run ended with an error message
};

// A talk an automaton had with itself (Automata: a heartbeat, a step, a birth). It lives on that
// automaton's page, where each heartbeat has a link to it, and not among the person's chats. The title
// is how those were named before they had an agent of their own.
inline bool automaton_talk(const ConversationThread& thread) {
    return thread.agent == "automaton" || thread.title.rfind("Automata \xC2\xB7 ", 0) == 0;
}

// The lead ends its last message with "For the team: …", a summary for teammates who were not
// watching. Removes that section from `text` and returns it; returns "" and leaves `text` alone
// when there is none.
std::string split_team_note(std::string& text);
// Agent reactions: the answer may open with a line "Reaction: copy". split_reaction takes that line
// off the text and returns its word when it is one of reaction_keys() ("" otherwise, the line still
// taken off). reaction_line_pending says the text so far may still become that line.
const std::vector<std::string>& reaction_keys();
std::string split_reaction(std::string& text);
bool reaction_line_pending(const std::string& text);

class ThreadStore {
public:
    explicit ThreadStore(std::filesystem::path workspace);

    void load();
    void save() const;
    void upsert(ConversationThread thread);
    // Takes chats away for good. Their ids are kept in the file ("removed"), so another process that
    // still holds one of them (the desktop app beside the background service) does not write it back.
    void remove(const std::vector<std::string>& ids);
    ConversationThread* find(const std::string& id);
    const ConversationThread* find(const std::string& id) const;
    const ConversationThread* latest() const;
    const std::vector<ConversationThread>& threads() const;

private:
    std::filesystem::path path_;
    std::vector<ConversationThread> threads_;
    std::vector<std::string> removed_;   // the ids taken away, the newest last
};

} // namespace stellar
