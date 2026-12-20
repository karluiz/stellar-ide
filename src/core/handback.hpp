// When a run ends, the turn is the person's: what it asked, with the answers that fit it, and, when it
// failed, what went wrong in plain words with what can be done about it.
#pragma once

#include <string>
#include <vector>

namespace stellar {

enum class Harness;
struct ThreadMessage;

struct AgentQuestion {
    std::string text;                        // "" when the answer ends without one
    bool yes_no = false;                     // "Do you want me to…?", "Should I…?"
    std::vector<std::string> choices;        // two or three, when the answer lists them before it
    std::string yes, no;                     // the answers, in the question's language
};
AgentQuestion agent_question(const std::string& answer);
// What a chat waits for an answer to: its last answer's question ("" when the last word is the person's).
AgentQuestion chat_question(const std::vector<ThreadMessage>& messages);

struct RunTrouble {
    enum class Way { Retry, SignIn, OtherAgent, NewChat, Settings } way = Way::Retry;
    std::string title;                       // "Claude Code is not signed in"
    std::string help;                        // what to do, one or two sentences
    std::string command;                     // a command to copy, when the way is one
};
RunTrouble run_trouble(const std::string& error, Harness harness);

} // namespace stellar
