#pragma once

#include <string>

namespace stellar {

// What a run may do: Build edits and runs checks; Ask and Review only read.
enum class RunMode { Build, Ask, Review };

// The parts of a chat run's prompt that do not depend on how it is shown.
struct RunPromptInput {
    RunMode mode = RunMode::Build;
    std::string task;               // what the user wrote
    std::string knowledge_tool;     // the shell command that reads and proposes knowledge
    std::string knowledge_context;  // accepted knowledge relevant to the task, or empty
    // The conversation so far, for a chat that continues in a fresh agent session (forked or
    // compacted, or resumed on another machine); empty when the agent session resumes.
    std::string prior_conversation;
    // Guidance placed just before the team-note instruction, such as the desktop's reaction line
    // (reaction_prompt); empty for runs that do not take it (a remote turn).
    std::string before_team_note;
};

// The prompt a chat run sends to its agent: the mode's working rules, the knowledge layer, the
// team-note instruction, the earlier conversation when needed, and the task. Slash commands are
// sent as written and do not go through here.
std::string compose_run_prompt(const RunPromptInput& input);

// A readable conversation title from a prompt: first sentence of the first line, collapsed
// whitespace, at most six words, capitalised, without trailing punctuation.
std::string conversation_title(const std::string& prompt);

} // namespace stellar
