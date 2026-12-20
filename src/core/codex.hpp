// Codex, OpenAI's coding agent, through its app server (`codex app-server`): the JSON-RPC protocol its own
// editor extensions use. It streams the answer, says each command and edit, takes a message in the middle of a
// turn and goes on with an earlier thread.
#pragma once

#include "claude.hpp"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace stellar {

// What a notification of the app server says, as the events every agent gives.
class CodexEventParser {
public:
    std::vector<ClaudeEvent> parse(const std::string& line);
    // Since the turn began (the server also counts the whole thread).
    std::uint64_t input_tokens = 0, output_tokens = 0, cache_tokens = 0;
    bool has_usage = false;

private:
    std::map<std::string, size_t> edits_;   // the files an edit still under way touches
};

// The words for a turn that failed: the server's own, with the kind of trouble it names.
std::string codex_error(const std::string& turn_error_json);
// What a new Codex thread is told before the task: the agent's own instructions, and its team when it leads one.
std::string codex_instructions(const std::vector<AgentDefinition>& agents, const std::string& agent);
// What a Build run may write besides its folder: the .git of the repositories in it (Codex keeps them
// read-only, and a commit would fail) and the caches that builds and package managers fill.
std::vector<std::string> codex_writable(const std::filesystem::path& workspace);
// The models Codex last listed for this account ("gpt-…", its name), the ones it shows; empty when it has listed none.
std::vector<std::pair<std::string, std::string>> codex_models();

} // namespace stellar
