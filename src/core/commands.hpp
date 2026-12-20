#pragma once

// Stellar commands: typed in the chat composer like a skill (/remember …), they do their work in
// Stellar itself. Most need no model; the ones that start an agent or ask the Captain say so.
#include "endurance.hpp"
#include "knowledge.hpp"

#include <optional>
#include <string>
#include <vector>

namespace stellar {

enum class CommandKind { Instant, Agent, Captain };

struct StellarCommand {
    const char* name;      // without the slash
    const char* argument;  // what the rest of the line is, "" when it takes none
    const char* family;    // Memory, Work, Chat, Look
    const char* summary;   // a line for the / menu
    CommandKind kind;
};

const std::vector<StellarCommand>& stellar_commands();
const StellarCommand* find_command(const std::string& name);
// What the kind means in the / menu and on the card: "Instant", "Runs an agent", "Asks the Captain".
const char* command_kind_words(CommandKind kind);
// The line icon (ui/icons) a command shows in the / menu and on its chip, Stellar's and a game studio's.
const char* command_icon(const std::string& name);

struct CommandCall {
    const StellarCommand* command = nullptr;
    std::string argument;   // the rest of the message, trimmed
};
// A message that is a Stellar command: "/name" at its very start, alone or followed by a space.
std::optional<CommandCall> parse_command(const std::string& message);

// /wt: the worktree protocol from the chat. Alone it lists; with a task it opens a worktree; and
// go, back, sync, land and drop move one. A verb is read as one only when at most a name (or, for
// land, a way and a name) follows it, so "/wt drop the legacy parser" is still a task.
struct WorktreeCall {
    enum class Verb { List, Open, Go, Back, Sync, Land, Drop } verb = Verb::List;
    std::string task;   // Open: the whole argument
    std::string plain;  // Open: the task without a closing "on <branch>"
    std::string base;   // Open: that branch; the caller uses it only if the repository has it
    std::string name;   // Go, Sync, Land, Drop: which one; empty for the one the chat is in
    std::string mode;   // Land: "apply", "commit" or "pr"; empty for the repository's default
};
WorktreeCall parse_worktree_call(const std::string& argument);

// /remember: what you say becomes an accepted record, you being its source.
GraphOperation remembered_record(const std::string& fact, const std::string& chat_title);
// /forget and /know: accepted records whose name or reason holds every word, best first.
std::vector<GraphOperation> records_matching(const std::vector<GraphOperation>& records, const std::string& words, size_t limit = 5);

// /schedule: "every weekday at 9", "every day at 18:30", "mondays at 8", "every hour", "at 7:15" or
// a cron expression, as a mission's times. Empty when it cannot be read.
std::optional<EnduranceTimes> schedule_from_words(const std::string& words);

} // namespace stellar
