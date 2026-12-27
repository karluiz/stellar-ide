#include "run_prompt.hpp"
#include "composer.hpp"

#include <sstream>

namespace stellar {

std::string compose_run_prompt(const RunPromptInput& input) {
    std::string prompt;
    if (input.mode == RunMode::Build) {
        prompt =
            "Act as a coding agent, not a chat-only assistant. For implementation requests, inspect the relevant code, make the changes with your tools, and run the project's relevant build and tests before responding. Do not stop at a plan or instructions when you can complete the task. Investigate before answering codebase questions. Keep narration concise and do not announce every tool call. Finish with the outcome, the key files changed, and the checks actually run; never claim unrun checks or unmade edits.\n\n"
            "You have a reviewed neurosymbolic knowledge layer. Read relevant context with `" + input.knowledge_tool +
            " context \"your query\"`. Queue durable facts with `" + input.knowledge_tool +
            " propose '<operation JSON>'`; never edit graph.jsonl directly. Graph writes are applied only after human review.\n";
    } else if (input.mode == RunMode::Ask) {
        prompt =
            "Answer the user's question with read-only investigation. Use available read-only tools to inspect relevant code when needed. Do not edit, create, delete, or stage any files or knowledge writes, and do not implement changes. Give a direct answer with useful workspace paths and line references. Keep narration concise.\n\n"
            "Relevant accepted knowledge can be read with `" + input.knowledge_tool + " context \"your query\"`.\n";
    } else {
        prompt =
            "Act as a read-only code reviewer. Inspect the relevant implementation and report only actionable findings, ordered by severity with workspace path and line references. Explain the failure scenario and a concrete fix, but do not edit, create, delete, or stage any files or knowledge writes. If there are no material findings, say so plainly and mention residual test gaps. Keep narration concise.\n\n"
            "Relevant accepted knowledge can be read with `" + input.knowledge_tool + " context \"your query\"`.\n";
    }
    if (const auto& knowledge = input.knowledge_context; !knowledge.empty()) {
        prompt += "\nRELEVANT GRAPH CONTEXT (with provenance and inference):\n" + knowledge;
    }
    // Stellar splits this section off the answer and shows it under the turn (take_team_note).
    // An automaton's own turn has no team to tell and ends with the lines its turn asks for (RESULT, DECISION,
    // SOUND…): asked to end with a team note as well, it wrote the note and left those lines out, and work it
    // had finished was counted as not done.
    const bool automaton = input.task.rfind("Automata \xC2\xB7 ", 0) == 0;
    if (!automaton) prompt += input.before_team_note;
    if (!automaton) prompt +=
        "\nEnd your final message with a paragraph on its own line that starts with `For the team:` followed by two or three plain sentences, in the user's language, for teammates who were not watching: what the human orchestrator asked for and where (workspace, files, branch), and what you did and verified. Do not repeat this section anywhere else.\n";
    if (!input.prior_conversation.empty()) {
        constexpr size_t limit = 24000;
        const auto start = input.prior_conversation.size() > limit ? input.prior_conversation.size() - limit : 0;
        prompt += "\nCONVERSATION SO FAR (this chat continues in a new agent session):\n" +
            std::string(start > 0 ? "…" : "") + input.prior_conversation.substr(start) + "\n";
    }
    prompt += "\nUSER TASK:\n" + input.task;
    return prompt;
}

// A readable conversation title from a prompt: first sentence of the first line, collapsed
// whitespace, at most six words, capitalised, without trailing punctuation.
std::string conversation_title(const std::string& prompt) {
    auto line = prompt.substr(0, prompt.find('\n'));
    // (a pasted text's token is not a word of the title; a prompt that is only one is named for it)
    const auto pasted = paste_tokens(line);
    for (const int number : pasted) line = strip_paste_token(line, number);
    if (!pasted.empty() && line.find_first_not_of(" \t\r") == std::string::npos) return "Pasted text";
    std::string collapsed;
    for (const char c : line) {
        const bool space = c == ' ' || c == '\t' || c == '\r';
        if (space && (collapsed.empty() || collapsed.back() == ' ')) continue;
        collapsed.push_back(space ? ' ' : c);
    }
    for (const char* stop : {". ", "? ", "! ", ": "}) {
        const auto end = collapsed.find(stop);
        if (end != std::string::npos && end >= 12) collapsed.resize(end);
    }
    std::string title;
    int words = 0;
    std::istringstream stream(collapsed);
    for (std::string word; stream >> word && words < 6; ++words) title += (title.empty() ? "" : " ") + word;
    while (!title.empty() && std::string(".,;:!?-").find(title.back()) != std::string::npos) title.pop_back();
    if (!title.empty() && title[0] >= 'a' && title[0] <= 'z') title[0] = static_cast<char>(title[0] - 'a' + 'A');
    return title.empty() ? "New conversation" : title;
}

} // namespace stellar
