#include "agent_maker.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <sstream>

namespace stellar {
namespace {

std::string trimmed(const std::string& value) {
    const auto start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    return value.substr(start, value.find_last_not_of(" \t\r\n") - start + 1);
}

std::vector<std::string> lines_of(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream stream(text);
    for (std::string line; std::getline(stream, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        lines.push_back(line);
    }
    return lines;
}

// The instructions under the attributes; the whole text when it has no attributes.
std::string body_of(const std::string& definition) {
    const auto lines = lines_of(definition);
    if (lines.empty() || trimmed(lines[0]) != "---") return trimmed(definition);
    for (size_t i = 1; i < lines.size(); ++i) {
        if (trimmed(lines[i]) != "---") continue;
        std::string body;
        for (size_t k = i + 1; k < lines.size(); ++k) body += lines[k] + "\n";
        return trimmed(body);
    }
    return {};
}

std::vector<std::string> names_in(const std::string& list) {
    std::vector<std::string> names;
    std::istringstream parts(list);
    for (std::string part; std::getline(parts, part, ',');) {
        part = trimmed(part);
        while (!part.empty() && (part.front() == '`' || part.front() == '"')) part.erase(part.begin());
        while (!part.empty() && (part.back() == '`' || part.back() == '"' || part.back() == '.')) part.pop_back();
        if (!part.empty() && part != "none") names.push_back(part);
    }
    return names;
}

} // namespace

std::string agent_maker_prompt(const AgentMakerContext& context, const std::vector<AgentMakerTurn>& talk) {
    const bool change = !context.current.empty();
    std::string prompt =
        "You are the Captain, and you write agent definitions for this workspace. An agent definition is a Markdown file: "
        "attributes between two --- lines, then the instructions the agent follows on every run.\n\n";
    prompt += change
        ? "The person has the agent `" + context.name + "` open and wants it changed. Read what they say, look at the workspace when that "
          "helps, and write the whole definition again with the change made. Change only what they ask for: keep its name and every line "
          "that still holds, word for word.\n\n"
        : "The person is creating a new agent and tells you what it is for. Look at the workspace (its code, its README, how it is "
          "tested) so the agent fits this place, then write its definition.\n\n";
    prompt +=
        "ATTRIBUTES\nname: lower-case words joined by hyphens, saying what it does (security-reviewer, test-writer).\n"
        "description: one sentence saying when to hand it work.\n"
        "category: one of Build, Quality, Security, Research, Writing, Design, Data, Operations, Workflow.\n\n"
        "INSTRUCTIONS\nWritten to the agent as \"you\". Say what it looks at, what it hands back and in what shape, and what it must never "
        "do. Name real folders and commands of this workspace where you found them. Short paragraphs or a short list; no headings above "
        "the second level; never three backticks in a row.\n\n";
    if (!context.agents.empty()) {
        prompt += "AGENTS ALREADY HERE (do not write one of these again; say so if the person asks for one)\n";
        for (const auto& [name, description] : context.agents) prompt += "- " + name + ": " + description + "\n";
        prompt += "\n";
    }
    if (!context.skills.empty()) {
        prompt += "SKILLS IN THIS WORKSPACE (a skill is a method an agent follows; attach only the ones that fit)\n";
        for (const auto& [name, description] : context.skills) prompt += "- " + name + ": " + description + "\n";
        prompt += "\n";
    }
    if (change) {
        prompt += "ITS SKILLS NOW: ";
        for (size_t i = 0; i < context.attached.size(); ++i) prompt += (i ? ", " : "") + context.attached[i];
        if (context.attached.empty()) prompt += "none";
        prompt += "\n\nTHE DEFINITION NOW\n" + context.current + "\n\n";
    }
    prompt +=
        "HOW TO ANSWER\nEither ask, once and only when a wrong guess would make a different agent (never ask what you can find in the "
        "workspace, and never ask twice):\n"
        "```ask\n{\"question\": \"one question\", \"options\": [\"a short answer\", \"another\"]}\n```\n"
        "Or write it. First one or two plain sentences: what you made" + std::string(change ? " different" : "") +
        " and why. Then, when skills fit, a line `SKILLS: name, name` with every skill the agent should have (`SKILLS: none` to take "
        "all away). Then the definition, whole:\n"
        "```agent\n---\nname: …\ndescription: …\ncategory: …\n---\nthe instructions\n```\n"
        "Nothing after the block. You only read: you never write files yourself.\n\n"
        "THE CONVERSATION\n";
    for (const auto& turn : talk) prompt += std::string(turn.captain ? "CAPTAIN: " : "PERSON: ") + turn.said + "\n";
    return prompt;
}

AgentMakerReply agent_maker_reply(const std::string& text) {
    AgentMakerReply reply;
    std::string words = text;
    if (const auto ask = text.find("```ask"); ask != std::string::npos) {
        words = text.substr(0, ask);
        const auto from = text.find('\n', ask);
        const auto to = from == std::string::npos ? std::string::npos : text.find("```", from);
        if (to != std::string::npos) {
            const auto parsed = nlohmann::json::parse(text.substr(from, to - from), nullptr, false);
            if (parsed.is_object() && parsed.value("question", "") != "") {
                reply.asks = true;
                words = trimmed(words);
                words += (words.empty() ? "" : "\n\n") + parsed.value("question", "");
                if (parsed.contains("options") && parsed["options"].is_array())
                    for (const auto& option : parsed["options"]) if (option.is_string() && reply.options.size() < 4) reply.options.push_back(option.get<std::string>());
            }
        }
    } else if (const auto block = text.find("```agent"); block != std::string::npos) {
        words = text.substr(0, block);
        const auto from = text.find('\n', block);
        if (from != std::string::npos) {
            auto definition = text.substr(from + 1);
            // The block ends at a line of three backticks; until it comes, the definition is still being written.
            auto end = definition.rfind("\n```");
            if (end != std::string::npos && trimmed(definition.substr(end + 4)).empty()) {
                definition.erase(end);
                reply.complete = !body_of(definition).empty();
            }
            reply.definition = trimmed(definition);
            if (!reply.definition.empty()) reply.definition += "\n";
        }
    }
    std::string kept;
    for (const auto& line : lines_of(words)) {
        const auto plain = trimmed(line);
        if (plain.rfind("SKILLS:", 0) == 0) {
            reply.names_skills = true;
            reply.skills = names_in(plain.substr(7));
            continue;
        }
        kept += line + "\n";
    }
    reply.words = trimmed(kept);
    return reply;
}

bool agent_blank(const std::string& definition) {
    const auto body = body_of(definition);
    return body.empty() || body == "Describe this agent's role, boundaries, and expected output.";
}

std::string agent_definition_name(const std::string& definition) {
    const auto lines = lines_of(definition);
    if (lines.empty() || trimmed(lines[0]) != "---") return {};
    for (size_t i = 1; i < lines.size() && trimmed(lines[i]) != "---"; ++i) {
        if (lines[i].rfind("name:", 0) != 0) continue;
        std::string name;
        for (const char c : trimmed(lines[i].substr(5))) {
            const auto u = static_cast<unsigned char>(c);
            if (std::isalnum(u)) name += static_cast<char>(std::tolower(u));
            else if ((c == '-' || c == '_' || c == ' ') && !name.empty() && name.back() != '-') name += '-';
        }
        while (!name.empty() && name.back() == '-') name.pop_back();
        return name.size() > 60 ? name.substr(0, 60) : name;
    }
    return {};
}

std::vector<AgentLine> agent_changes(const std::string& before, const std::string& after) {
    const auto a = lines_of(before), b = lines_of(after);
    // The longest run of lines both keep, in order; what is outside it went or came.
    std::vector<std::vector<int>> keep(a.size() + 1, std::vector<int>(b.size() + 1, 0));
    for (size_t i = a.size(); i-- > 0;)
        for (size_t k = b.size(); k-- > 0;)
            keep[i][k] = a[i] == b[k] ? keep[i + 1][k + 1] + 1 : std::max(keep[i + 1][k], keep[i][k + 1]);
    std::vector<AgentLine> out;
    const auto add = [&](AgentLine::Kind kind, const std::string& text) {
        if (trimmed(text).empty()) return;   // a blank line says nothing in a list of changes
        out.push_back({kind, text});
    };
    size_t i = 0, k = 0;
    while (i < a.size() || k < b.size()) {
        if (i < a.size() && k < b.size() && a[i] == b[k]) { add(AgentLine::Kind::Same, a[i]); ++i; ++k; }
        else if (i < a.size() && (k >= b.size() || keep[i + 1][k] >= keep[i][k + 1])) add(AgentLine::Kind::Gone, a[i++]);
        else add(AgentLine::Kind::New, b[k++]);
    }
    return out;
}

int agent_change_count(const std::vector<AgentLine>& lines) {
    int count = 0;
    bool inside = false;
    for (const auto& line : lines) {
        const bool changed = line.kind != AgentLine::Kind::Same;
        if (changed && !inside) ++count;
        inside = changed;
    }
    return count;
}

} // namespace stellar
