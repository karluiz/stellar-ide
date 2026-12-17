#pragma once

#include "workspace.hpp"

#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace stellar {

enum class Harness {
    ClaudeCode,
    KimiCode,
    Copilot,  // GitHub Copilot CLI, driven over ACP (copilot --acp --stdio)
};

// "Claude Code", "Kimi Code", "GitHub Copilot": the harness as the interface names it.
const char* harness_label(Harness harness);
// "claude", "kimi", "copilot": the harness as files and flags spell it.
const char* harness_key(Harness harness);
// The harness a key names, or `fallback` for an unknown key.
Harness harness_from_key(const std::string& key, Harness fallback);

enum class EventKind {
    SessionStarted,
    ThoughtDelta,
    AssistantDelta,
    AssistantMessage,
    ToolStarted,
    ToolFinished,
    SubagentStarted,
    SubagentFinished,
    RunFinished,
    Error,
};

struct ClaudeEvent {
    EventKind kind = EventKind::Error;
    std::string session_id;
    std::string message_id;
    std::string parent_tool_id;
    std::string tool_id;
    std::string name;
    std::string text;
    std::string detail;
    bool is_error = false;
    double cost_usd = -1.0;
    std::uint64_t input_tokens = 0;
    std::uint64_t output_tokens = 0;
    std::uint64_t cache_tokens = 0; // read from the prompt cache; already counted in input_tokens
    bool has_usage = false;
};

class ClaudeEventParser {
public:
    std::vector<ClaudeEvent> parse(const std::string& line) const;
};

class KimiEventParser {
public:
    std::vector<ClaudeEvent> parse(const std::string& line) const;
};

class KimiAcpEventParser {
public:
    std::vector<ClaudeEvent> parse(const std::string& line) const;
};

struct RunOptions {
    std::filesystem::path working_directory;
    std::string prompt;
    // The chat's run, which the person can steer (ClaudeProcess::steer): Claude Code then takes its
    // prompt as stream-json on an input left open. Other runs pass the prompt as an argument.
    bool steerable = false;
    std::string session_id;
    std::string agent;
    std::string model;
    std::string effort;
    std::filesystem::path agent_file;
    std::filesystem::path knowledge_binary;
    std::vector<std::filesystem::path> resource_links;
    std::vector<std::filesystem::path> image_links;
    Harness harness = Harness::ClaudeCode;
    bool read_only = false;
    bool web = false;          // may search and read the web (a space whose plan says so)
    bool wiki_schema = false;
};

class ClaudeProcess {
public:
    ClaudeProcess();
    ~ClaudeProcess();

    ClaudeProcess(const ClaudeProcess&) = delete;
    ClaudeProcess& operator=(const ClaudeProcess&) = delete;

    bool start(const RunOptions& options, std::string& error);
    void stop();
    bool running() const;
    // A message for the run while it works (Claude Code: at the next tool boundary, same turn;
    // Kimi and Copilot: the prompt in flight is cancelled and this one follows in the same session).
    // False when the run cannot take one (not running, a knowledge review).
    bool steer(const std::string& text);
    std::deque<ClaudeEvent> drain();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    bool run_acp(int output_fd, int input_fd, const RunOptions& options);
};

std::string wiki_schema();
std::string claude_agents_json(const std::vector<AgentDefinition>& agents);
std::string base64_encode(std::string_view data);

} // namespace stellar
