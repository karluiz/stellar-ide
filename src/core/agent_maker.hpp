// The Captain writes an agent: from what a person says it is for, or a change to one that exists.
// Here are the words sent to the model, the reading of what comes back (whole or still streaming),
// and the lines that differ between two definitions. Nothing here touches a file.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace stellar {

struct AgentMakerContext {
    std::vector<std::pair<std::string, std::string>> agents;   // the workspace's others: name, description
    std::vector<std::pair<std::string, std::string>> skills;   // skills in the workspace: name, description
    std::string name;                    // the open agent's name
    std::string current;                 // its definition, when one is being changed; "" for a new one
    std::vector<std::string> attached;   // the skills it has now
};

struct AgentMakerTurn {
    bool captain = false;
    std::string said;
    std::vector<std::string> options;   // quick answers under a question of the Captain's
};

std::string agent_maker_prompt(const AgentMakerContext& context, const std::vector<AgentMakerTurn>& talk);

struct AgentMakerReply {
    std::string words;                  // what the Captain says: its question, or what it made and why
    std::vector<std::string> options;   // when it asks
    bool asks = false;
    std::string definition;             // the Markdown, as far as it has come
    bool complete = false;              // the definition is whole
    bool names_skills = false;          // it said which skills; without this the agent keeps its own
    std::vector<std::string> skills;
};
AgentMakerReply agent_maker_reply(const std::string& text);

// A definition nobody has written yet: no instructions, or only the line a new agent starts with.
bool agent_blank(const std::string& definition);
// The `name:` of a definition, as a file name can carry it; "" when it has none.
std::string agent_definition_name(const std::string& definition);

struct AgentLine {
    enum class Kind { Same, Gone, New };
    Kind kind = Kind::Same;
    std::string text;
};
// The lines of `after` against `before`, in order. Blank lines that did not change are left out.
std::vector<AgentLine> agent_changes(const std::string& before, const std::string& after);
// How many separate places changed.
int agent_change_count(const std::vector<AgentLine>& lines);

} // namespace stellar
