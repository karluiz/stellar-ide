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
    Codex,    // OpenAI's Codex CLI, through its app server (codex app-server; codex.hpp)
    Grok,     // xAI's Grok Build CLI, driven over ACP (grok agent stdio)
    Cursor,   // Cursor's agent CLI, driven over ACP (cursor-agent acp)
    Antigravity, // Google's Antigravity CLI, driven over ACP (agy acp)
};

// "Claude Code", "Kimi Code", "GitHub Copilot", "Codex", "Grok", "Cursor", "Antigravity": the harness as the interface names it.
const char* harness_label(Harness harness);
// "claude", "kimi", "copilot", "codex", "grok", "cursor", "antigravity": the harness as files and flags spell it.
const char* harness_key(Harness harness);
// The program a harness is started as: its key, but for Cursor, whose CLI is cursor-agent, and Antigravity, whose CLI is agy.
const char* harness_executable(Harness harness);
// The command that signs the person in to a harness, as they would type it in a terminal.
const char* harness_login(Harness harness);
// Every harness, in the order of the lists that offer them.
inline constexpr Harness kHarnesses[] = {Harness::ClaudeCode, Harness::KimiCode, Harness::Copilot, Harness::Codex, Harness::Grok, Harness::Cursor, Harness::Antigravity};
// A harness that keeps its model and effort to its own CLI and takes no skill of Stellar's by name
// (Copilot, Grok, Cursor, Antigravity): Stellar offers its default and nothing to choose, but for
// Antigravity, whose models and efforts it lists (antigravity.hpp).
inline bool harness_plain(Harness harness) { return harness == Harness::Copilot || harness == Harness::Grok || harness == Harness::Cursor || harness == Harness::Antigravity; }
// A harness whose mark is of one colour, drawn in the colour of the text.
inline bool harness_mark_tinted(Harness harness) { return harness_plain(harness) || harness == Harness::Codex; }
// Whether a key names a harness.
bool harness_known(const std::string& key);
// The harness a key names, or `fallback` for an unknown key.
Harness harness_from_key(const std::string& key, Harness fallback);
// The harness of a list's row (the order of the enum), Claude Code for a row that is none.
Harness harness_at(int index);
// It takes a skill as a task told which file to follow, and a message in the middle of a turn.
inline bool harness_like_claude(Harness harness) { return harness == Harness::ClaudeCode || harness == Harness::Codex; }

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
    // Never sent by an agent: the chat marks where the person steered the run (text: their message, detail: when, in
    // seconds), so a run that is replayed or digested puts the message back where it was said.
    Steered,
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
    // What the harness is started inside (a sandbox: sandbox.hpp), put before its command; empty: as the person.
    std::vector<std::string> wrap;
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
    // Codex: in the turn under way; Kimi and Copilot: the prompt in flight is cancelled and this one follows in the same session).
    // False when the run cannot take one (not running, a knowledge review).
    bool steer(const std::string& text);
    std::deque<ClaudeEvent> drain();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    bool run_acp(int output_fd, int input_fd, const RunOptions& options);
    bool run_codex(int output_fd, const RunOptions& options, const std::string& instructions);
};

std::string wiki_schema();
std::string claude_agents_json(const std::vector<AgentDefinition>& agents);
std::string base64_encode(std::string_view data);

} // namespace stellar
