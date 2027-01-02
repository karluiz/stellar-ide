#include "claude.hpp"

#include "antigravity.hpp"
#include "codex.hpp"

#include "wake.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cctype>
#include <csignal>
#include <optional>
#include <utility>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <thread>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <poll.h>
#include <unistd.h>

namespace stellar {

const char* harness_label(Harness harness) {
    switch (harness) {
    case Harness::KimiCode: return "Kimi Code";
    case Harness::Copilot: return "GitHub Copilot";
    case Harness::Codex: return "Codex";
    case Harness::Grok: return "Grok";
    case Harness::Cursor: return "Cursor";
    case Harness::Antigravity: return "Antigravity";
    case Harness::ClaudeCode: break;
    }
    return "Claude Code";
}

const char* harness_key(Harness harness) {
    switch (harness) {
    case Harness::KimiCode: return "kimi";
    case Harness::Copilot: return "copilot";
    case Harness::Codex: return "codex";
    case Harness::Grok: return "grok";
    case Harness::Cursor: return "cursor";
    case Harness::Antigravity: return "antigravity";
    case Harness::ClaudeCode: break;
    }
    return "claude";
}

const char* harness_executable(Harness harness) {
    return harness == Harness::Cursor ? "cursor-agent" : harness == Harness::Antigravity ? "agy" : harness_key(harness);
}

const char* harness_login(Harness harness) {
    switch (harness) {
    case Harness::KimiCode: return "kimi login";
    case Harness::Copilot: return "copilot login";
    case Harness::Codex: return "codex login";
    case Harness::Grok: return "grok login";
    case Harness::Cursor: return "cursor-agent login";
    case Harness::Antigravity: return "agy login";
    case Harness::ClaudeCode: break;
    }
    return "claude auth login";
}

Harness harness_from_key(const std::string& key, Harness fallback) {
    if (key == "claude") return Harness::ClaudeCode;
    if (key == "kimi") return Harness::KimiCode;
    if (key == "copilot") return Harness::Copilot;
    if (key == "codex") return Harness::Codex;
    if (key == "grok") return Harness::Grok;
    if (key == "cursor") return Harness::Cursor;
    if (key == "antigravity") return Harness::Antigravity;
    return fallback;
}

bool harness_known(const std::string& key) {
    for (const auto harness : kHarnesses) if (key == harness_key(harness)) return true;
    return false;
}

Harness harness_at(int index) { return index > 0 && index < static_cast<int>(std::size(kHarnesses)) ? static_cast<Harness>(index) : Harness::ClaudeCode; }

namespace {

// An agent can exit while a request is still being written to it. Without this the write raises SIGPIPE
// and takes the whole application down; ignored, it fails with EPIPE and the caller reports the error.
const bool pipe_signal_ignored = (std::signal(SIGPIPE, SIG_IGN), true);

using json = nlohmann::json;

std::string string_at(const json& value, const char* key) {
    return value.is_object() && value.contains(key) && value[key].is_string() ? value[key].get<std::string>() : "";
}

std::string image_mime_type(const std::filesystem::path& path) {
    auto extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (extension == ".jpg" || extension == ".jpeg") return "image/jpeg";
    if (extension == ".bmp") return "image/bmp";
    if (extension == ".tga") return "image/tga";
    return "image/png";
}

std::uint64_t token_at(const json& value, const char* key) {
    return value.is_object() && value.contains(key) && value[key].is_number_unsigned()
        ? value[key].get<std::uint64_t>() : 0;
}

void apply_usage(ClaudeEvent& event, const json& input) {
    if (!input.is_object()) return;
    if (input.contains("total_cost_usd") && input["total_cost_usd"].is_number()) {
        event.cost_usd = input["total_cost_usd"].get<double>();
        event.has_usage = true;
    }
    if (!input.contains("usage") || !input["usage"].is_object()) return;
    const auto& usage = input["usage"];
    // ACP's usage (Copilot) is camelCase, and its inputTokens already include the cached ones.
    if (usage.contains("inputTokens") || usage.contains("outputTokens")) {
        event.input_tokens = token_at(usage, "inputTokens");
        event.output_tokens = token_at(usage, "outputTokens") + token_at(usage, "thoughtTokens");
        event.cache_tokens = token_at(usage, "cachedReadTokens");
        event.has_usage = true;
        return;
    }
    event.input_tokens = token_at(usage, "input_tokens") + token_at(usage, "cache_creation_input_tokens") +
        token_at(usage, "cache_read_input_tokens");
    event.output_tokens = token_at(usage, "output_tokens");
    event.cache_tokens = token_at(usage, "cache_read_input_tokens");
    event.has_usage = true;
}

std::string content_text(const json& content) {
    if (content.is_string()) return content.get<std::string>();
    if (content.is_object() && string_at(content, "type") == "text") return string_at(content, "text");
    std::string result;
    if (!content.is_array()) return result;
    for (const auto& block : content) {
        if (block.is_object() && string_at(block, "type") == "text") {
            if (!result.empty()) result += "\n";
            result += string_at(block, "text");
        }
    }
    return result;
}

ClaudeEvent base_event(const json& input, EventKind kind) {
    ClaudeEvent event;
    event.kind = kind;
    event.session_id = string_at(input, "session_id");
    event.parent_tool_id = string_at(input, "parent_tool_use_id");
    event.message_id = string_at(input, "uuid");
    return event;
}

// Antigravity spells what a tool is given with capitals ({"CommandLine": …}, {"Path": …}): the same
// under the names the other harnesses use, which the steps, the checks and the permissions read.
json plain_input(const json& input) {
    static constexpr std::pair<const char*, const char*> names[] = {
        {"CommandLine", "command"}, {"Path", "file_path"}, {"AbsolutePath", "file_path"}, {"TargetFile", "file_path"},
        {"Content", "content"}, {"CodeContent", "content"}, {"Url", "url"}, {"Query", "query"}, {"Pattern", "pattern"},
        {"SearchDirectory", "path"}, {"DirectoryPath", "path"}};
    json plain = input;
    if (!plain.is_object()) return plain;
    for (const auto& [theirs, ours] : names) {
        if (!plain.contains(theirs) || plain.contains(ours)) continue;
        plain[ours] = plain[theirs];
        plain.erase(theirs);
    }
    return plain;
}

// A step's name over ACP: its title, but for Antigravity, which also says the tool ("write_file") while
// its title is only the file's ("File notes.md").
std::string acp_tool_name(const json& update) {
    static constexpr std::pair<const char*, const char*> names[] = {
        {"read_file", "Read"}, {"view_file", "Read"}, {"write_file", "Write"}, {"write_to_file", "Write"}, {"edit_file", "Edit"},
        {"replace_file_content", "Edit"}, {"multi_replace_file_content", "Edit"}, {"run_command", "Bash"}, {"grep_search", "Grep"},
        {"find_by_name", "Glob"}, {"list_dir", "Glob"}, {"search_web", "WebSearch"}, {"read_url_content", "WebFetch"}};
    const auto tool = string_at(update, "name");
    for (const auto& [theirs, ours] : names) if (tool == theirs) return ours;
    const auto title = string_at(update, "title");
    return title.empty() ? string_at(update, "kind") : title;
}

std::string tool_detail(const json& input) {
    if (!input.is_object()) return {};
    for (const char* key : {"description", "command", "file_path", "path", "pattern", "url", "query"}) {
        if (input.contains(key) && input[key].is_string()) return input[key].get<std::string>();
    }
    return {};
}

std::string trimmed(const std::string& value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::string scalar(const std::string& value) {
    const auto result = trimmed(value);
    if (result.size() >= 2 && ((result.front() == '"' && result.back() == '"') ||
        (result.front() == '\'' && result.back() == '\''))) {
        return result.substr(1, result.size() - 2);
    }
    return result;
}

json tool_list(const std::string& value) {
    auto list = trimmed(value);
    if (list.size() >= 2 && list.front() == '[' && list.back() == ']') {
        list = list.substr(1, list.size() - 2);
    }
    json result = json::array();
    std::istringstream input(list);
    std::string tool;
    while (std::getline(input, tool, ',')) {
        auto name = scalar(tool);
        if (!name.empty()) result.push_back(std::move(name));
    }
    return result;
}

json claude_agent_definition(const AgentDefinition& agent) {
    json definition = {{"description", agent.description}, {"prompt", agent.content}};
    std::istringstream input(agent.content);
    std::string line;
    if (!std::getline(input, line) || trimmed(line) != "---") return definition;
    while (std::getline(input, line)) {
        if (trimmed(line) == "---") {
            definition["prompt"] = std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
            break;
        }
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        const auto key = trimmed(line.substr(0, colon));
        const auto value = trimmed(line.substr(colon + 1));
        if (key == "description") {
            definition[key] = scalar(value);
        } else if (key == "tools" || key == "disallowedTools") {
            if (!value.empty()) {
                definition[key] = tool_list(value);
                continue;
            }
            json tools = json::array();
            while (input.peek() == ' ' || input.peek() == '\t') {
                std::string item;
                std::getline(input, item);
                item = trimmed(item);
                if (item.rfind("- ", 0) != 0) continue;
                auto name = scalar(item.substr(2));
                if (!name.empty()) tools.push_back(std::move(name));
            }
            definition[key] = std::move(tools);
        }
    }
    return definition;
}

} // namespace

std::string base64_encode(std::string_view data) {
    static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    result.reserve((data.size() + 2) / 3 * 4);
    for (size_t i = 0; i < data.size(); i += 3) {
        const auto a = static_cast<unsigned char>(data[i]);
        const auto b = i + 1 < data.size() ? static_cast<unsigned char>(data[i + 1]) : 0;
        const auto c = i + 2 < data.size() ? static_cast<unsigned char>(data[i + 2]) : 0;
        result.push_back(alphabet[a >> 2]);
        result.push_back(alphabet[((a & 0x03) << 4) | (b >> 4)]);
        result.push_back(i + 1 < data.size() ? alphabet[((b & 0x0f) << 2) | (c >> 6)] : '=');
        result.push_back(i + 2 < data.size() ? alphabet[c & 0x3f] : '=');
    }
    return result;
}

std::vector<ClaudeEvent> ClaudeEventParser::parse(const std::string& line) const {
    std::vector<ClaudeEvent> events;
    const json input = json::parse(line);
    const auto type = string_at(input, "type");

    if (type == "system" && string_at(input, "subtype") == "init") {
        auto event = base_event(input, EventKind::SessionStarted);
        event.name = string_at(input, "model");
        event.detail = string_at(input, "cwd");
        events.push_back(std::move(event));
    } else if (type == "stream_event" && input.contains("event")) {
        const auto& stream = input["event"];
        const auto subtype = string_at(stream, "type");
        if (subtype == "content_block_delta" && stream.contains("delta") &&
            string_at(stream["delta"], "type") == "text_delta") {
            auto event = base_event(input, EventKind::AssistantDelta);
            event.text = string_at(stream["delta"], "text");
            events.push_back(std::move(event));
        }
    } else if (type == "assistant" && input.contains("message")) {
        const auto& message = input["message"];
        for (const auto& block : message.value("content", json::array())) {
            const auto block_type = string_at(block, "type");
            if (block_type == "text") {
                auto event = base_event(input, EventKind::AssistantMessage);
                event.message_id = string_at(message, "id");
                event.text = string_at(block, "text");
                events.push_back(std::move(event));
            } else if (block_type == "tool_use") {
                const auto name = string_at(block, "name");
                const bool subagent = name == "Task" || name == "Agent";
                auto event = base_event(input, subagent ? EventKind::SubagentStarted : EventKind::ToolStarted);
                event.tool_id = string_at(block, "id");
                event.name = subagent && block.contains("input") ? string_at(block["input"], "subagent_type") : name;
                if (event.name.empty()) event.name = name;
                event.detail = block.contains("input") ? tool_detail(block["input"]) : "";
                event.text = block.contains("input") ? block["input"].dump() : "";
                events.push_back(std::move(event));
            }
        }
    } else if (type == "user" && input.contains("message")) {
        for (const auto& block : input["message"].value("content", json::array())) {
            if (string_at(block, "type") != "tool_result") continue;
            auto event = base_event(input, EventKind::ToolFinished);
            event.tool_id = string_at(block, "tool_use_id");
            event.is_error = block.value("is_error", false);
            event.text = content_text(block.value("content", json()));
            events.push_back(std::move(event));
        }
    } else if (type == "result") {
        auto event = base_event(input, EventKind::RunFinished);
        event.text = input.contains("structured_output") ? input["structured_output"].dump() : string_at(input, "result");
        event.detail = string_at(input, "subtype");
        event.is_error = input.value("is_error", false);
        apply_usage(event, input);
        events.push_back(std::move(event));
    } else if (type == "error" || (type == "system" && string_at(input, "level") == "error")) {
        auto event = base_event(input, EventKind::Error);
        event.text = string_at(input, "content");
        if (event.text.empty()) event.text = string_at(input, "error");
        event.is_error = true;
        events.push_back(std::move(event));
    }
    return events;
}

std::vector<ClaudeEvent> KimiEventParser::parse(const std::string& line) const {
    std::vector<ClaudeEvent> events;
    const json input = json::parse(line);
    const auto role = string_at(input, "role");
    const auto type = string_at(input, "type");

    if (role == "assistant" && input.contains("tool_calls")) {
        for (const auto& call : input["tool_calls"]) {
            const auto& function = call["function"];
            const auto name = string_at(function, "name");
            const auto arguments = function.contains("arguments") && function["arguments"].is_string()
                ? json::parse(function["arguments"].get<std::string>()) : json::object();
            const bool subagent = name == "Agent" || name == "AgentSwarm";
            auto event = base_event(input, subagent ? EventKind::SubagentStarted : EventKind::ToolStarted);
            event.tool_id = string_at(call, "id");
            event.name = subagent ? string_at(arguments, "subagent_type") : name;
            if (event.name.empty()) event.name = name;
            event.detail = tool_detail(arguments);
            event.text = arguments.dump();
            events.push_back(std::move(event));
        }
    } else if (role == "assistant" && input.contains("content") && input["content"].is_string()) {
        auto event = base_event(input, EventKind::AssistantMessage);
        event.text = input["content"].get<std::string>();
        if (!event.text.empty()) events.push_back(std::move(event));
    } else if (role == "tool") {
        auto event = base_event(input, EventKind::ToolFinished);
        event.tool_id = string_at(input, "tool_call_id");
        event.text = string_at(input, "content");
        event.is_error = event.text.find("status: failed") != std::string::npos;
        events.push_back(std::move(event));
    } else if (type == "session.resume_hint") {
        auto started = base_event(input, EventKind::SessionStarted);
        started.name = "Kimi Code";
        events.push_back(started);
        auto finished = base_event(input, EventKind::RunFinished);
        finished.detail = "success";
        apply_usage(finished, input);
        events.push_back(std::move(finished));
    } else if (role == "error" || type == "error") {
        auto event = base_event(input, EventKind::Error);
        event.text = string_at(input, "content");
        event.is_error = true;
        events.push_back(std::move(event));
    }
    return events;
}

std::vector<ClaudeEvent> KimiAcpEventParser::parse(const std::string& line) const {
    std::vector<ClaudeEvent> events;
    const json input = json::parse(line);
    if (string_at(input, "method") != "session/update" || !input.contains("params")) return events;
    const auto& params = input["params"];
    if (!params.contains("update")) return events;
    const auto& update = params["update"];
    const auto type = string_at(update, "sessionUpdate");
    const auto base = [&](EventKind kind) {
        ClaudeEvent event;
        event.kind = kind;
        event.session_id = string_at(params, "sessionId");
        return event;
    };

    if (type == "agent_thought_chunk" || type == "agent_message_chunk") {
        auto event = base(type == "agent_thought_chunk" ? EventKind::ThoughtDelta : EventKind::AssistantDelta);
        if (update.contains("content")) event.text = content_text(update["content"]);
        if (!event.text.empty()) events.push_back(std::move(event));
    } else if (type == "tool_call") {
        const auto name = acp_tool_name(update);
        const bool subagent = name == "Agent" || name == "AgentSwarm" || name == "Task";
        auto event = base(subagent ? EventKind::SubagentStarted : EventKind::ToolStarted);
        event.tool_id = string_at(update, "toolCallId");
        event.name = name;
        if (update.contains("rawInput")) {
            const auto given = plain_input(update["rawInput"]);
            if (subagent) {
                const auto agent_name = string_at(given, "subagent_type");
                if (!agent_name.empty()) event.name = agent_name;
            }
            event.detail = tool_detail(given);
            event.text = given.dump();
        }
        events.push_back(std::move(event));
    } else if (type == "tool_call_update") {
        const auto status = string_at(update, "status");
        if (status == "in_progress" && update.contains("rawInput")) {
            auto event = base(EventKind::ToolStarted);
            event.tool_id = string_at(update, "toolCallId");
            const auto given = plain_input(update["rawInput"]);
            event.name = acp_tool_name(update);
            event.detail = tool_detail(given);
            event.text = given.dump();
            events.push_back(std::move(event));
            return events;
        }
        if (status != "completed" && status != "failed" && status != "cancelled") return events;
        auto event = base(EventKind::ToolFinished);
        event.tool_id = string_at(update, "toolCallId");
        event.is_error = status != "completed";
        if (update.contains("content")) event.text = content_text(update["content"]);
        if (event.text.empty() && update.contains("rawOutput")) {
            event.text = update["rawOutput"].is_string() ? update["rawOutput"].get<std::string>() : update["rawOutput"].dump();
        }
        events.push_back(std::move(event));
    }
    return events;
}

std::string wiki_schema() {
    json schema;
    schema["type"] = "object";
    schema["additionalProperties"] = false;
    schema["required"] = {"summary", "edits", "graph"};
    schema["properties"]["summary"] = {{"type", "string"}};
    schema["properties"]["title"] = {{"type", "string"}};
    schema["properties"]["edits"] = {
        {"type", "array"},
        {"items", {
            {"type", "object"},
            {"additionalProperties", false},
            {"required", {"path", "content"}},
            {"properties", {{"path", {{"type", "string"}}}, {"content", {{"type", "string"}}}}}
        }}
    };
    schema["properties"]["graph"] = {
        {"type", "array"},
        {"items", {
            {"type", "object"},
            {"additionalProperties", false},
            {"required", {"op", "id", "type", "source", "confidence", "properties"}},
            {"properties", {
                {"op", {{"type", "string"}, {"enum", {"upsert_entity", "relate"}}}},
                {"id", {{"type", "string"}}},
                {"type", {{"type", "string"}}},
                {"name", {{"type", "string"}}},
                {"source_id", {{"type", "string"}}},
                {"target_id", {{"type", "string"}}},
                {"source", {{"type", "string"}}},
                {"confidence", {{"type", "number"}, {"minimum", 0}, {"maximum", 1}}},
                {"properties", {{"type", "object"}, {"additionalProperties", {{"type", "string"}}}}}
            }}
        }}
    };
    return schema.dump();
}

std::string claude_agents_json(const std::vector<AgentDefinition>& agents) {
    json definitions = json::object();
    for (const auto& agent : agents) definitions[agent.name] = claude_agent_definition(agent);
    return definitions.dump();
}

namespace {

// True when `name` resolves to an executable on PATH, mirroring what execvp will search.
bool executable_on_path(const std::string& name) {
    if (name.find('/') != std::string::npos) return access(name.c_str(), X_OK) == 0;
    const char* path = std::getenv("PATH");
    std::stringstream directories(path ? path : "/usr/bin:/bin");
    std::string directory;
    while (std::getline(directories, directory, ':')) {
        const auto candidate = (directory.empty() ? std::string(".") : directory) + "/" + name;
        struct stat info {};
        if (stat(candidate.c_str(), &info) == 0 && S_ISREG(info.st_mode) && access(candidate.c_str(), X_OK) == 0) return true;
    }
    return false;
}

} // namespace

struct ClaudeProcess::Impl {
    mutable std::mutex mutex;
    std::deque<ClaudeEvent> events;
    std::thread worker;
    std::atomic<bool> running{false};
    std::atomic<bool> stopping{false};   // the person asked it to stop: nothing more is read from it
    // What the agent printed next, or 0 when it has ended or was asked to stop. A stopped agent's
    // children can hold its output open long after it is gone; they are not waited for.
    ssize_t read_some(int fd, char* into, size_t room) {
        while (!stopping.load()) {
            pollfd waiting{fd, POLLIN, 0};
            const int ready = poll(&waiting, 1, 100);
            if (ready < 0 && errno != EINTR) return -1;
            if (ready > 0) return read(fd, into, room);
        }
        return 0;
    }
    std::atomic<pid_t> pid{-1};
    // Antigravity: the agy of this run, which stays open for the next one when the run ends well.
    OpenAntigravity agy;
    bool left_open = false;
    // The agent's input, kept open while the run can be steered: Claude Code reads stream-json user
    // messages from it; an ACP agent (Kimi, Copilot) its JSON-RPC requests.
    std::mutex input_mutex;
    int input_fd = -1;
    bool claude_stream = false;
    bool acp = false;
    std::string acp_session;
    bool acp_prompting = false;
    // Codex: the turn a message can join, and the messages the server has not taken yet, by request.
    bool codex = false;
    std::string codex_thread, codex_turn;
    std::map<int, std::string> codex_steers;
    int codex_request = 1000;
    std::deque<std::string> steers;   // ACP: messages waiting for the prompt in flight to be cancelled

    bool write_input(const std::string& data) {
        std::lock_guard lock(input_mutex);
        if (input_fd < 0) return false;
        size_t written = 0;
        while (written < data.size()) {
            const auto count = write(input_fd, data.data() + written, data.size() - written);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) return false;
            written += static_cast<size_t>(count);
        }
        return true;
    }

    void close_input() {
        std::lock_guard lock(input_mutex);
        if (input_fd >= 0) close(input_fd);
        input_fd = -1;
    }

    // False when the run is being stopped: its agy goes with it.
    bool leave_open(const std::string& unread, const std::string& session) {
        const auto process = pid.exchange(-1);
        if (process <= 0) return false;
        {
            std::lock_guard lock(input_mutex);
            agy.input = std::exchange(input_fd, -1);
        }
        if (agy.input < 0) {
            pid = process;
            return false;
        }
        agy.pid = process;
        agy.unread = unread;
        if (std::find(agy.sessions.begin(), agy.sessions.end(), session) == agy.sessions.end()) agy.sessions.push_back(session);
        agy.requests += 1000;
        keep_antigravity_open(std::move(agy));
        return left_open = true;
    }

    void push(std::vector<ClaudeEvent> incoming) {
        if (incoming.empty()) return;
        {
            std::lock_guard lock(mutex);
            for (auto& event : incoming) events.push_back(std::move(event));
        }
        wake();
    }

    void push(ClaudeEvent event) {
        {
            std::lock_guard lock(mutex);
            events.push_back(std::move(event));
        }
        wake();
    }
};

ClaudeProcess::ClaudeProcess() : impl_(std::make_unique<Impl>()) {}

ClaudeProcess::~ClaudeProcess() { stop(); }

bool ClaudeProcess::start(const RunOptions& options, std::string& error) {
    if (running()) {
        error = "A Claude run is already active";
        return false;
    }
    if (impl_->worker.joinable()) impl_->worker.join();
    if (options.prompt.empty()) {
        error = "A prompt is required";
        return false;
    }

    const bool codex = options.harness == Harness::Codex;
    if (std::error_code missing; !std::filesystem::is_directory(options.working_directory, missing)) {
        error = "The folder is not there: " + options.working_directory.string();
        return false;
    }
    std::string agent_definitions, instructions;
    if (codex && !options.wiki_schema) {
        try {
            instructions = codex_instructions(Workspace(options.working_directory).agents(), options.agent);
        } catch (const std::exception& exception) {
            error = exception.what();
            return false;
        }
    }
    if (options.harness == Harness::ClaudeCode) {
        try {
            auto agents = Workspace(options.working_directory).agents();
            // Only an orchestrator gets the team. Any other lead works alone, with just its own definition.
            const auto lead = std::find_if(agents.begin(), agents.end(), [&](const auto& agent) { return agent.name == options.agent; });
            if (lead != agents.end() && !lead->orchestrator) agents = {*lead};
            agent_definitions = claude_agents_json(agents);
        } catch (const std::exception& exception) {
            error = exception.what();
            return false;
        }
    }

    // Fail before forking with a message the user can act on. A missing CLI otherwise surfaces
    // only as "exited with status 127".
    const char* executable = harness_executable(options.harness);
    if (!executable_on_path(executable)) {
        error = std::string(harness_label(options.harness)) + " was not found: `" +
            executable + "` is not on PATH. Install the CLI, or start Stellar from a shell where it is available.";
        return false;
    }

    const bool antigravity = options.harness == Harness::Antigravity;
    const auto settings = antigravity ? antigravity_settings() : std::string();
    if (antigravity && options.read_only) {
        if (const auto rule = antigravity_unasked(settings); !rule.empty()) {
            error = "This run only reads, and your Antigravity settings let it make changes without asking (`" + rule +
                "` in ~/.gemini/antigravity-cli/settings.json). Take that out, or choose another agent for Ask and Review.";
            return false;
        }
    }

    // Kimi runs over ACP except for the curator (stream-json); Copilot, Grok, Cursor and Antigravity always do, curator included.
    const bool acp = (options.harness == Harness::KimiCode && !options.wiki_schema) || harness_plain(options.harness);
    // Claude Code takes its prompt as a stream-json message on its input, which stays open so the
    // person can steer the run (steer): a message written while tools run reaches Claude when they
    // finish, in the same turn. The curator keeps the plain prompt.
    const bool claude_stream = options.harness == Harness::ClaudeCode && !options.wiki_schema && options.steerable;
    const bool piped = acp || claude_stream || codex;
    // Antigravity: the agy an earlier run left open, when there is one that fits.
    auto open_agy = antigravity ? take_open_antigravity(options.working_directory, settings, !options.model.empty(), !options.effort.empty()) : std::nullopt;
    int input_pipe[2] = {-1, open_agy ? open_agy->input : -1};
    if (!open_agy && piped && pipe(input_pipe) != 0) {
        error = std::strerror(errno);
        return false;
    }
    int output_pipe[2] = {open_agy ? open_agy->output : -1, -1};
    if (!open_agy && pipe(output_pipe) != 0) {
        if (piped) {
            close(input_pipe[0]);
            close(input_pipe[1]);
        }
        error = std::strerror(errno);
        return false;
    }

    std::vector<std::string> arguments;
    if (codex) {
        // Everything else (model, sandbox, what it may ask) goes with the thread: run_codex.
        arguments = {"codex", "app-server"};
    } else if (options.harness == Harness::Copilot) {
        // GitHub Copilot CLI as an ACP server. Its ACP mode approves tool calls by itself (it does
        // not ask the client), so what a read-only run may not do is denied at launch.
        arguments = {"copilot", "--acp", "--stdio"};
        if (!options.model.empty()) arguments.insert(arguments.end(), {"--model", options.model});
        if (options.read_only) {
            arguments.insert(arguments.end(), {"--deny-tool", "write"});
            if (options.knowledge_binary.empty()) arguments.insert(arguments.end(), {"--deny-tool", "shell"});
            else arguments.insert(arguments.end(), {"--allow-tool", "shell(" + options.knowledge_binary.string() + ")"});
        } else {
            arguments.push_back("--allow-all-tools");
        }
    } else if (options.harness == Harness::Grok) {
        // Grok Build as an ACP server. A run that may write approves its own tools; a read-only one
        // asks for each, and run_acp answers (reading yes, writing and commands no).
        arguments = {"grok", "agent"};
        if (!options.model.empty()) arguments.insert(arguments.end(), {"--model", options.model});
        if (!options.effort.empty()) arguments.insert(arguments.end(), {"--reasoning-effort", options.effort});
        if (!options.read_only) arguments.push_back("--always-approve");
        arguments.push_back("stdio");
    } else if (options.harness == Harness::Cursor) {
        // Cursor's agent as an ACP server. It refuses a folder it was not told to trust; the folder is
        // the workspace the person opened. Its model and its mode are set on the session: run_acp.
        arguments = {"cursor-agent", "--trust", "acp"};
    } else if (options.harness == Harness::Antigravity) {
        // Google's Antigravity CLI as an ACP server. It asks before each edit and command, and run_acp
        // answers: yes to a run that may write; to a read-only one, only for a command that looks.
        arguments = {"agy", "acp"};
    } else if (acp) {
        arguments = {"kimi"};
        if (!options.model.empty()) arguments.insert(arguments.end(), {"--model", options.model});
        if (options.session_id.empty() && !options.agent_file.empty()) {
            arguments.insert(arguments.end(), {"--agent-file", options.agent_file.string()});
        }
        arguments.push_back("acp");
    } else if (options.harness == Harness::KimiCode) {
        arguments = {"kimi", "-p", "\n" + options.prompt, "--output-format", "stream-json"};
        if (!options.model.empty()) arguments.insert(arguments.end(), {"--model", options.model});
        if (!options.session_id.empty()) arguments.insert(arguments.end(), {"--session", options.session_id});
        else if (!options.agent_file.empty()) arguments.insert(arguments.end(), {"--agent-file", options.agent_file.string()});
    } else {
        arguments = {
            "claude", "-p", "--output-format", "stream-json", "--verbose",
            "--include-partial-messages", "--forward-subagent-text", "--prompt-suggestions", "false",
            "--permission-prompts", "none"
        };
        // Project and local settings only: a run follows the workspace, not the personal CLAUDE.md,
        // plugins and MCP servers of whoever launched Stellar. Users whose authentication lives in
        // ~/.claude/settings.json (apiKeyHelper, env) opt back in with STELLAR_CLAUDE_USER_SETTINGS=1.
        const char* user_settings = std::getenv("STELLAR_CLAUDE_USER_SETTINGS");
        if (!user_settings || std::string(user_settings) != "1") arguments.insert(arguments.end(), {"--setting-sources", "project,local"});
        if (!options.model.empty()) arguments.insert(arguments.end(), {"--model", options.model});
        if (!options.effort.empty()) arguments.insert(arguments.end(), {"--effort", options.effort});
        // A picture kept outside the folder the run works in (a solo chat works in a project, its
        // pictures stay on the desk) is in a folder the agent may read: nobody can answer the prompt.
        std::vector<std::string> picture_folders;
        for (const auto& image : options.image_links) {
            const auto folder = image.parent_path().lexically_normal();
            const auto inside = folder.lexically_relative(options.working_directory.lexically_normal());
            if (folder.empty() || (!inside.empty() && *inside.begin() != "..")) continue;
            if (std::find(picture_folders.begin(), picture_folders.end(), folder.string()) == picture_folders.end()) picture_folders.push_back(folder.string());
        }
        for (const auto& folder : picture_folders) arguments.insert(arguments.end(), {"--add-dir", folder});
        // Every --allowedTools value is collected and passed once at the end.
        std::vector<std::string> allowed_tools;
        if (options.read_only) {
            arguments.insert(arguments.end(), {"--tools", options.wiki_schema ? "" : options.web ? "Read,Glob,Grep,WebSearch,WebFetch" : "Read,Glob,Grep"});
        } else {
            arguments.insert(arguments.end(), {"--permission-mode", "acceptEdits"});
            // acceptEdits only covers file edits. Nothing can answer a permission prompt in a
            // headless run, so without this every build and test command is denied and a Build
            // run can never verify its own change. Kimi runs already approve tool calls.
            allowed_tools.push_back("Bash");
        }
        // (nobody can answer a permission prompt: what is not allowed here is refused)
        if (options.web && !options.wiki_schema) allowed_tools.insert(allowed_tools.end(), {"WebSearch", "WebFetch"});
        if (!agent_definitions.empty()) arguments.insert(arguments.end(), {"--agents", agent_definitions});
        if (!options.agent.empty()) arguments.insert(arguments.end(), {"--agent", options.agent});
        if (!options.session_id.empty()) arguments.insert(arguments.end(), {"--resume", options.session_id});
        if (options.wiki_schema) {
            allowed_tools.push_back("StructuredOutput");
            arguments.insert(arguments.end(), {"--json-schema", wiki_schema()});
        }
        if (!options.knowledge_binary.empty()) allowed_tools.push_back("Bash(" + options.knowledge_binary.string() + " *)");
        if (!allowed_tools.empty()) {
            arguments.push_back("--allowedTools");
            arguments.insert(arguments.end(), allowed_tools.begin(), allowed_tools.end());
        }
    }
    if (claude_stream) arguments.insert(arguments.end(), {"--input-format", "stream-json"});
    else if (options.harness == Harness::ClaudeCode) arguments.insert(arguments.end(), {"--", options.prompt});

    if (std::getenv("STELLAR_IDE_DEBUG")) {
        std::fprintf(stderr, "[Harness launch]");
        for (const auto& argument : arguments) {
            const bool prompt = argument == options.prompt || argument == "\n" + options.prompt;
            std::fprintf(stderr, " %s", prompt ? "<prompt>" : argument.c_str());
        }
        std::fprintf(stderr, "\n");
    }

    if (!open_agy && !options.wrap.empty()) arguments.insert(arguments.begin(), options.wrap.begin(), options.wrap.end());
    const auto pid = open_agy ? open_agy->pid : fork();
    if (pid < 0) {
        error = std::strerror(errno);
        if (piped) {
            close(input_pipe[0]);
            close(input_pipe[1]);
        }
        close(output_pipe[0]);
        close(output_pipe[1]);
        return false;
    }
    if (pid == 0) {
        // Own process group: Stop and shutdown signal the whole group, so commands the agent
        // started (builds, test runners, dev servers) do not outlive the run, and Ctrl+C in the
        // launching terminal is delivered to Stellar rather than straight to the harness.
        setpgid(0, 0);
        // Stellar blocks SIGINT/SIGTERM for its own shutdown handling; the mask is inherited, and
        // a harness that kept it could not be stopped.
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, nullptr);
        if (chdir(options.working_directory.c_str()) != 0) _exit(126);
        // (agy replaces itself in the background when a newer one is out: not in the middle of a run)
        if (options.harness == Harness::Antigravity) setenv("AGY_CLI_DISABLE_AUTO_UPDATE", "true", 1);
        if (piped) {
            dup2(input_pipe[0], STDIN_FILENO);
            close(input_pipe[0]);
            close(input_pipe[1]);
        } else {
            // A headless run must never wait on the terminal Stellar was started from.
            const int null_input = open("/dev/null", O_RDONLY);
            if (null_input >= 0) {
                dup2(null_input, STDIN_FILENO);
                close(null_input);
            }
        }
        dup2(output_pipe[1], STDOUT_FILENO);
        dup2(output_pipe[1], STDERR_FILENO);
        close(output_pipe[0]);
        close(output_pipe[1]);
        std::vector<char*> argv;
        for (auto& argument : arguments) argv.push_back(argument.data());
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }

    // Also set from the parent so the group exists before stop() can run.
    if (!open_agy) {
        setpgid(pid, pid);
        if (piped) close(input_pipe[0]);
        close(output_pipe[1]);
    }
    impl_->left_open = false;
    if (antigravity) {
        impl_->agy = open_agy ? std::move(*open_agy) : OpenAntigravity{};
        impl_->agy.output = output_pipe[0];
        impl_->agy.folder = options.working_directory;
        impl_->agy.settings = settings;
        impl_->agy.model |= !options.model.empty();
        impl_->agy.effort |= !options.effort.empty();
    }
    impl_->pid = pid;
    {
        std::lock_guard lock(impl_->input_mutex);
        impl_->input_fd = piped ? input_pipe[1] : -1;
    }
    impl_->claude_stream = claude_stream;
    impl_->acp = acp;
    {
        std::lock_guard lock(impl_->mutex);
        impl_->codex = codex;
        impl_->codex_thread.clear();
        impl_->codex_turn.clear();
        impl_->codex_steers.clear();
    }
    impl_->acp_session.clear();
    impl_->acp_prompting = false;
    impl_->steers.clear();
    impl_->running = true;
    impl_->worker = std::thread([this, fd = output_pipe[0], input_fd = acp ? input_pipe[1] : -1, pid,
        harness = options.harness, options, acp, claude_stream, codex, instructions] {
        std::string buffer;
        char chunk[8192];
        ClaudeEventParser claude_parser;
        KimiEventParser kimi_parser;
        const auto parse = [&](const std::string& line) {
            return harness == Harness::KimiCode ? kimi_parser.parse(line) : claude_parser.parse(line);
        };
        bool received_result = false;
        (void)input_fd;
        if (claude_stream) {
            // The task, as the first message of the stream.
            const json message = {{"type", "user"}, {"message", {{"role", "user"}, {"content", options.prompt}}}, {"parent_tool_use_id", nullptr}};
            impl_->write_input(message.dump() + "\n");
        }
        if (codex) {
            received_result = run_codex(fd, options, instructions);
            // The server has nothing left to do: its input closes, and it is told to leave if it stays.
            impl_->close_input();
            for (int wait = 0; wait < 30; ++wait) {
                siginfo_t gone{};
                if (waitid(P_PID, static_cast<id_t>(pid), &gone, WEXITED | WNOHANG | WNOWAIT) != 0 || gone.si_pid == pid) break;
                if (impl_->stopping.load()) break;
                if (wait == 29) kill(pid, SIGTERM);
                usleep(100'000);
            }
        } else if (acp) {
            received_result = run_acp(fd, input_fd, options);
            if (impl_->left_open) {
                impl_->running = false;
                wake();
                return;
            }
            impl_->close_input();
        } else {
            while (true) {
                const auto count = impl_->read_some(fd, chunk, sizeof(chunk));
                if (count <= 0) break;
                buffer.append(chunk, static_cast<size_t>(count));
                size_t newline;
                while ((newline = buffer.find('\n')) != std::string::npos) {
                    auto line = buffer.substr(0, newline);
                    buffer.erase(0, newline + 1);
                    if (line.empty()) continue;
                    try {
                        auto events = parse(line);
                        for (const auto& event : events) received_result |= event.kind == EventKind::RunFinished;
                        // The turn is over: closing the input lets Claude Code end (nothing more to steer).
                        if (received_result && claude_stream) impl_->close_input();
                        impl_->push(std::move(events));
                    } catch (const std::exception&) {
                        if (harness == Harness::KimiCode && line.rfind("error", 0) != 0 && line.rfind("Error", 0) != 0) continue;
                        ClaudeEvent event;
                        event.kind = EventKind::Error;
                        event.text = line;
                        impl_->push(std::move(event));
                    }
                }
            }
        }
        close(fd);
        impl_->close_input();
        if (!buffer.empty()) {
            try {
                impl_->push(parse(buffer));
            } catch (const std::exception&) {
            }
        }
        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        // stop() clears `running` before it signals the agent: an exit the person asked for is not a failure.
        if (!received_result && impl_->running.load() && (!WIFEXITED(status) || WEXITSTATUS(status) != 0)) {
            ClaudeEvent event;
            event.kind = EventKind::RunFinished;
            event.is_error = true;
            event.detail = "process_failed";
            event.text = WIFEXITED(status)
                ? std::string(harness_label(harness)) + " exited with status " + std::to_string(WEXITSTATUS(status))
                : std::string(harness_label(harness)) + " stopped unexpectedly";
            impl_->push(std::move(event));
        }
        impl_->running = false;
        wake();
    });
    return true;
}

// One run over the Agent Client Protocol (Kimi Code, GitHub Copilot, Grok, Cursor, Antigravity): initialize, open or resume
// the session, set what the harness lets a client set, send the prompt, relay the updates.
bool ClaudeProcess::run_acp(int output_fd, int input_fd, const RunOptions& options) {
    const std::string label = harness_label(options.harness);
    // The curator's answer arrives in pieces; it is handed over whole with the end of the run.
    std::string answer;
    // While a loaded session replays its history, the updates are not news: they are not shown.
    bool replaying = false;
    // Copilot opens an answer with notices about its own setup ("Warning: 24 of 42 skills exceeded
    // the skill prompt budget…", "Warning: Run /login again to use Connectors…"). They are about the
    // user's Copilot, not the task: until the answer itself starts, they go to diagnostics.
    bool answer_started = false;
    KimiAcpEventParser parser;
    std::string buffer;
    std::string diagnostics;
    const bool antigravity = options.harness == Harness::Antigravity;
    const bool asks = options.harness == Harness::Grok || options.harness == Harness::Cursor || antigravity;
    // Antigravity ends its turn at a refusal, without a word: a read-only run was refused something and
    // nothing has been said since.
    bool refused = false;
    // An agy an earlier run left open: it has said hello, its ids go on from there, and what it still has to
    // say about the sessions of before is not of this run.
    const bool reopened = antigravity && impl_->agy.requests > 0;
    const int first_id = reopened ? impl_->agy.requests : 0;
    if (reopened) buffer = std::move(impl_->agy.unread);
    std::string open_session;
    const auto of_before = [&](const json& input) {
        if (!reopened) return false;
        const auto session = input.contains("params") ? string_at(input["params"], "sessionId") : std::string();
        return open_session.empty() || (session != open_session && std::find(impl_->agy.sessions.begin(), impl_->agy.sessions.end(), session) != impl_->agy.sessions.end());
    };
    auto fail = [&](const std::string& text) {
        if (!impl_->running.load()) return true; // stopped on request, not a failure
        ClaudeEvent event;
        event.kind = EventKind::RunFinished;
        event.session_id = options.session_id;
        event.is_error = true;
        event.detail = "acp_error";
        event.text = diagnostics.empty() ? text : text + "\n" + diagnostics;
        impl_->push(std::move(event));
        return true;
    };
    (void)input_fd;
    // Steer writes to the same input from the interface's thread: every write goes through one lock.
    auto send = [&](json request) {
        if (first_id && request.contains("method") && request.contains("id")) request["id"] = request["id"].get<int>() + first_id;
        return impl_->write_input(request.dump() + "\n");
    };
    auto read_line = [&](std::string& line) {
        while (true) {
            const auto newline = buffer.find('\n');
            if (newline != std::string::npos) {
                line = buffer.substr(0, newline);
                buffer.erase(0, newline + 1);
                return true;
            }
            char chunk[8192];
            const auto count = impl_->read_some(output_fd, chunk, sizeof(chunk));
            if (count <= 0) return false;
            buffer.append(chunk, static_cast<size_t>(count));
        }
    };
    auto read_response = [&](int id, json& response) {
        std::string line;
        while (read_line(line)) {
            json input;
            try {
                input = json::parse(line);
            } catch (const std::exception&) {
                if (!line.empty()) {
                    if (!diagnostics.empty()) diagnostics += "\n";
                    diagnostics += line;
                    if (diagnostics.size() > 8192) diagnostics.erase(0, diagnostics.size() - 8192);
                }
                continue;
            }
            if (string_at(input, "method") == "session/request_permission" && input.contains("id")) {
                // Grok, Cursor and Antigravity ask before a tool runs. A run that may write is answered yes; a read-only
                // one may read, search and fetch, and run the knowledge command and nothing else.
                bool allowed = !of_before(input);
                if (allowed && asks && options.read_only) {
                    const json call = input.contains("params") && input["params"].contains("toolCall") ? input["params"]["toolCall"] : json::object();
                    const auto kind = string_at(call, "kind");
                    allowed = kind == "read" || kind == "search" || kind == "fetch" || kind == "think";
                    // (Antigravity has no tool of its own to list or search files: it runs ls, rg or git log)
                    if (kind == "execute" && antigravity && call.contains("rawInput")) allowed = command_only_reads(string_at(plain_input(call["rawInput"]), "command"));
                    if (kind == "execute" && !allowed && !options.knowledge_binary.empty() && call.contains("rawInput")) {
                        const auto command = string_at(plain_input(call["rawInput"]), "command");
                        // (as the prompt spells it, in quotes, or without them)
                        const auto runs = [&](const std::string& binary) {
                            return command.rfind(binary, 0) == 0 && (command.size() == binary.size() || command[binary.size()] == ' ');
                        };
                        const auto binary = options.knowledge_binary.string();
                        allowed = (runs(binary) || runs("'" + binary + "'")) && command.find_first_of(";|&`$<>\n") == std::string::npos;
                    }
                    if (!allowed) refused = true;
                }
                std::string option_id;
                if (input.contains("params") && input["params"].contains("options")) {
                    for (const auto& option : input["params"]["options"]) {
                        const auto candidate = string_at(option, "optionId");
                        if (option_id.empty() && allowed) option_id = candidate;
                        if (string_at(option, "kind") == (allowed ? "allow_once" : "reject_once")) {
                            option_id = candidate;
                            break;
                        }
                    }
                }
                json outcome = option_id.empty()
                    ? json({{"outcome", "cancelled"}})
                    : json({{"outcome", "selected"}, {"optionId", option_id}});
                send({{"jsonrpc", "2.0"}, {"id", input["id"]}, {"result", {{"outcome", outcome}}}});
                continue;
            }
            if (input.contains("id") && input["id"].is_number_integer() && input["id"].get<int>() == id + first_id) {
                response = std::move(input);
                return true;
            }
            if (replaying || of_before(input)) continue;
            try {
                auto events = parser.parse(line);
                if (options.harness == Harness::Copilot && !answer_started) {
                    std::erase_if(events, [&](const ClaudeEvent& event) {
                        if (event.kind != EventKind::AssistantDelta) return false;
                        if (event.text.rfind("Warning: ", 0) == 0) {
                            if (std::getenv("STELLAR_IDE_DEBUG")) std::fprintf(stderr, "[Copilot] %s\n", event.text.c_str());
                            return true;
                        }
                        answer_started = true;
                        return false;
                    });
                }
                for (const auto& event : events) {
                    if (event.kind != EventKind::AssistantDelta) continue;
                    if (options.wiki_schema) answer += event.text;
                    if (event.text.find_first_not_of(" \t\r\n") != std::string::npos) refused = false;
                }
                impl_->push(std::move(events));
            } catch (const std::exception&) {
            }
        }
        return false;
    };
    auto response_ok = [&](const json& response) {
        if (!response.contains("error")) return true;
        fail(string_at(response["error"], "message"));
        return false;
    };

    json response;
    if (!reopened) {
        send({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", {
            {"protocolVersion", 1}, {"clientInfo", {{"name", "Stellar"}, {"version", "0.1.0"}}},
            {"clientCapabilities", json::object()}
        }}});
        if (!read_response(1, response)) return fail(label + " closed the ACP connection during initialization");
        if (!response_ok(response)) return true;
    }

    // Kimi, Grok and Antigravity resume a session; Copilot and Cursor load it (ACP's loadSession), replaying what was said.
    const auto method = options.session_id.empty() ? "session/new"
        : options.harness == Harness::Copilot || options.harness == Harness::Cursor ? "session/load" : "session/resume";
    replaying = method == std::string("session/load");
    json params = {{"cwd", options.working_directory.string()}, {"mcpServers", json::array()}};
    if (!options.session_id.empty()) params["sessionId"] = options.session_id;
    send({{"jsonrpc", "2.0"}, {"id", 2}, {"method", method}, {"params", params}});
    if (!read_response(2, response)) return fail(label + " closed the ACP connection while opening the session");
    replaying = false;
    // Grok, Cursor and Antigravity are not signed in from here: that opens a browser, and it is the person's to do.
    if (asks && response.contains("error")) {
        auto said = string_at(response["error"], "message");
        if (response["error"].contains("data") && response["error"]["data"].is_string()) said += " " + response["error"]["data"].get<std::string>();
        std::string lower = said;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower.find("authenticat") != std::string::npos || lower.find("not logged in") != std::string::npos || lower.find("login") != std::string::npos)
            return fail(label + " is not signed in. Sign in with `" + harness_login(options.harness) + "` in a terminal, then send again.");
    }
    if (!response_ok(response)) return true;

    auto session_id = options.session_id;
    if (response.contains("result")) {
        const auto created = string_at(response["result"], "sessionId");
        if (!created.empty()) session_id = created;
    }
    if (session_id.empty()) return fail(label + " did not return an ACP session ID");
    open_session = session_id;
    ClaudeEvent started;
    started.kind = EventKind::SessionStarted;
    started.session_id = session_id;
    started.name = label;
    impl_->push(std::move(started));

    // Kimi takes its mode, model and thinking as session options; Copilot was given its model and
    // its tool rules at launch.
    if (options.harness == Harness::KimiCode) {
        send({{"jsonrpc", "2.0"}, {"method", "session/set_mode"}, {"params", {{"sessionId", session_id}, {"modeId", "auto"}}}});
    }
    auto set_config = [&](int request_id, const char* config_id, const std::string& value) {
        if (value.empty()) return true;
        send({{"jsonrpc", "2.0"}, {"id", request_id}, {"method", "session/set_config_option"}, {"params", {
            {"sessionId", session_id}, {"configId", config_id}, {"value", value}
        }}});
        if (!read_response(request_id, response)) {
            fail(label + " closed the ACP connection while setting " + config_id);
            return false;
        }
        return response_ok(response);
    };
    if (options.harness == Harness::KimiCode && (!set_config(3, "model", options.model) || !set_config(4, "thinking", options.effort))) return true;
    // Cursor takes its mode and its model on the session. Its Ask mode neither edits nor runs commands:
    // that is a read-only run (Agent, its own default, is the other).
    if (options.harness == Harness::Cursor) {
        const auto set = [&](int request_id, const char* method, const char* key, const std::string& value, const char* what) {
            send({{"jsonrpc", "2.0"}, {"id", request_id}, {"method", method}, {"params", {{"sessionId", session_id}, {key, value}}}});
            if (!read_response(request_id, response)) {
                fail(label + " closed the ACP connection while setting its " + what);
                return false;
            }
            return response_ok(response);
        };
        if (options.read_only && !set(3, "session/set_mode", "modeId", "ask", "mode")) return true;
        if (!options.model.empty() && !set(4, "session/set_model", "modelId", options.model, "model")) return true;
    }
    // Antigravity takes them as options of the session. Its Default mode asks before each edit and command,
    // whatever mode the person's own settings start in. Each model has its own efforts, some none.
    if (antigravity) {
        json session = response.value("result", json::object());
        if (options.read_only && !set_config(3, "mode", "default")) return true;
        if (!options.model.empty()) {
            if (!set_config(4, "model", options.model)) return true;
            session = response.value("result", json::object());
        }
        std::vector<std::string> efforts;
        if (session.contains("configOptions") && session["configOptions"].is_array()) {
            for (const auto& option : session["configOptions"]) {
                if (string_at(option, "id") != "thought_level" || !option.contains("options") || !option["options"].is_array()) continue;
                for (const auto& one : option["options"]) efforts.push_back(string_at(one, "value"));
            }
        }
        if (!options.effort.empty() && !set_config(40, "thought_level", antigravity_effort(options.effort, efforts))) return true;
    }
    // Copilot, Grok, Cursor and Antigravity have no agent file flag: a new session starts with the agent's instructions before the task.
    std::string text = options.prompt;
    if (harness_plain(options.harness) && options.session_id.empty() && !options.wiki_schema && !options.agent_file.empty()) {
        std::ifstream file(options.agent_file);
        std::string definition{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        if (definition.rfind("---", 0) == 0) {
            const auto end = definition.find("\n---", 3);
            if (end != std::string::npos) definition.erase(0, definition.find('\n', end + 1) == std::string::npos ? definition.size() : definition.find('\n', end + 1) + 1);
        }
        if (definition.find_first_not_of(" \t\r\n") != std::string::npos) text = "AGENT INSTRUCTIONS:\n" + definition + "\n\nTASK:\n" + options.prompt;
    }
    json prompt_blocks = json::array({{{"type", "text"}, {"text", text}}});
    for (const auto& path : options.image_links) {
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        if (error || size == 0 || size > 20 * 1024 * 1024) {
            prompt_blocks.push_back({{"type", "resource_link"}, {"uri", path.string()}, {"name", path.filename().string()}});
            continue;
        }
        std::ifstream input(path, std::ios::binary);
        const std::string data{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        if ((input.good() || input.eof()) && data.size() == size) {
            prompt_blocks.push_back({{"type", "image"}, {"data", base64_encode(data)}, {"mimeType", image_mime_type(path)}});
        } else {
            prompt_blocks.push_back({{"type", "resource_link"}, {"uri", path.string()}, {"name", path.filename().string()}});
        }
    }
    for (const auto& path : options.resource_links) {
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        if (!error && size <= 512 * 1024) {
            std::ifstream input(path, std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
            if ((input.good() || input.eof()) && text.find('\0') == std::string::npos) {
                json block = json::object();
                block["type"] = "resource";
                block["resource"] = json::object({{"uri", path.string()}, {"mimeType", "text/plain"}, {"text", text}});
                prompt_blocks.push_back(std::move(block));
                continue;
            }
        }
        prompt_blocks.push_back({{"type", "resource_link"}, {"uri", path.string()}, {"name", path.filename().string()}});
    }
    // Antigravity counts each prompt by itself, and its inputTokens leave the cached ones out while its
    // outputTokens hold the thinking: the run's figures are their sum, as the others count.
    ClaudeEvent spent;
    const auto count = [&] {
        if (!antigravity || !response.contains("result") || !response["result"].contains("usage")) return;
        const auto& usage = response["result"]["usage"];
        const auto cached = token_at(usage, "cachedReadTokens");
        spent.input_tokens += token_at(usage, "inputTokens") + cached + token_at(usage, "cachedWriteTokens");
        spent.output_tokens += token_at(usage, "outputTokens");
        spent.cache_tokens += cached;
        spent.has_usage = true;
    };
    {
        std::lock_guard lock(impl_->mutex);
        impl_->acp_session = session_id;
        impl_->acp_prompting = true;
    }
    send({{"jsonrpc", "2.0"}, {"id", 5}, {"method", "session/prompt"}, {"params", {
        {"sessionId", session_id}, {"prompt", prompt_blocks}
    }}});
    if (!read_response(5, response)) return fail(label + " closed the ACP connection before completing the run");
    if (!response_ok(response)) return true;
    count();
    int reminders = 0;
    // Steering: the prompt in flight was cancelled (or ended) with messages waiting; they go as the
    // next prompt of the same session, and so on until a prompt ends with none left.
    for (int prompt_id = 6;; ++prompt_id) {
        std::string steer;
        {
            std::lock_guard lock(impl_->mutex);
            for (const auto& message : impl_->steers) steer += (steer.empty() ? "" : "\n\n") + message;
            impl_->steers.clear();
            if (steer.empty() && antigravity && refused && reminders++ < 4)
                steer = "That step was refused: this run only reads, so it changes nothing. Go on without it and answer the task. You may read files, and look with ls, cat, head, tail, wc, find, grep, rg, and git log, show, diff, status or blame; no redirection to a file, no scripts and no other program.";
            refused = false;
            impl_->acp_prompting = !steer.empty();
        }
        if (steer.empty() || !impl_->running.load()) break;
        send({{"jsonrpc", "2.0"}, {"id", prompt_id}, {"method", "session/prompt"}, {"params", {
            {"sessionId", session_id}, {"prompt", json::array({{{"type", "text"}, {"text", steer}}})}
        }}});
        if (!read_response(prompt_id, response)) return fail(label + " closed the ACP connection before completing the run");
        if (!response_ok(response)) return true;
        count();
    }

    ClaudeEvent finished;
    finished.kind = EventKind::RunFinished;
    finished.session_id = session_id;
    finished.detail = response.contains("result") ? string_at(response["result"], "stopReason") : "success";
    if (response.contains("result")) apply_usage(finished, response["result"]);
    if (spent.has_usage) {
        finished.input_tokens = spent.input_tokens;
        finished.output_tokens = spent.output_tokens;
        finished.cache_tokens = spent.cache_tokens;
    }
    if (options.wiki_schema) finished.text = answer;
    // (before the end is told: what follows it, the review of the run, starts at once and takes this agy)
    if (antigravity) impl_->leave_open(buffer, session_id);
    impl_->push(std::move(finished));
    return true;
}

// One run through Codex's app server: the handshake, the thread (a new one, or an earlier one taken up),
// the turn, and what it says until it ends. A message sent while it works joins the turn (steer).
bool ClaudeProcess::run_codex(int output_fd, const RunOptions& options, const std::string& instructions) {
    CodexEventParser parser;
    std::string buffer, diagnostics, answer, thread = options.session_id;
    const auto send = [&](const json& request) { return impl_->write_input(request.dump() + "\n"); };
    const auto finish = [&](bool is_error, const std::string& detail, const std::string& text) {
        if (!impl_->running.load()) return true;   // stopped on request, not a failure
        ClaudeEvent event;
        event.kind = EventKind::RunFinished;
        event.session_id = thread;
        event.is_error = is_error;
        event.detail = detail;
        event.text = text;
        event.has_usage = parser.has_usage;
        event.input_tokens = parser.input_tokens;
        event.output_tokens = parser.output_tokens;
        event.cache_tokens = parser.cache_tokens;
        impl_->push(std::move(event));
        return true;
    };
    const auto lost = [&](const char* where) { return finish(true, "codex_error", std::string("Codex closed the connection ") + where + (diagnostics.empty() ? "" : "\n" + diagnostics)); };
    const auto read_message = [&](json& message) {
        while (true) {
            const auto newline = buffer.find('\n');
            if (newline != std::string::npos) {
                const auto line = buffer.substr(0, newline);
                buffer.erase(0, newline + 1);
                message = json::parse(line, nullptr, false);
                if (message.is_object()) return true;
                // Its log goes to the same pipe: the end of it says why it left, when it does.
                if (!line.empty()) diagnostics += (diagnostics.empty() ? "" : "\n") + line;
                if (diagnostics.size() > 4096) diagnostics.erase(0, diagnostics.size() - 4096);
                continue;
            }
            char chunk[8192];
            const auto count = impl_->read_some(output_fd, chunk, sizeof(chunk));
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) return false;
            buffer.append(chunk, static_cast<size_t>(count));
        }
    };
    // What the server asks of its client. A Build run may leave the sandbox when a command needs it (a
    // package cache, a commit), as the other agents may; a read-only one may not.
    const auto answer_request = [&](const json& message) {
        const auto method = string_at(message, "method");
        json result;
        if (method == "item/commandExecution/requestApproval" || method == "item/fileChange/requestApproval") result = {{"decision", options.read_only ? "decline" : "accept"}};
        else if (method == "item/permissions/requestApproval") {
            result = {{"permissions", options.read_only || !message.contains("params") ? json::object() : message["params"].value("permissions", json::object())}};
        } else if (method == "item/tool/requestUserInput") result = {{"answers", json::object()}};   // (it asks in its answer instead)
        else if (method == "mcpServer/elicitation/request") result = {{"action", "decline"}};
        else {
            send({{"id", message["id"]}, {"error", {{"code", -32601}, {"message", "Stellar does not offer " + method}}}});
            return;
        }
        send({{"id", message["id"]}, {"result", result}});
    };
    const auto wait_for = [&](int id, json& response) {
        while (read_message(response)) {
            if (response.contains("id") && response.contains("method")) { answer_request(response); continue; }
            if (response.contains("id") && response["id"].is_number_integer() && response["id"].get<int>() == id) return true;
        }
        return false;
    };
    const auto refused = [&](const json& response) { return response.contains("error") ? string_at(response["error"], "message") : std::string(); };

    send({{"id", 1}, {"method", "initialize"}, {"params", {{"clientInfo", {{"name", "stellar"}, {"title", "Stellar"}, {"version", "0.1.0"}}}}}});
    json response;
    if (!wait_for(1, response)) return lost("while it started");
    if (const auto why = refused(response); !why.empty()) return finish(true, "codex_error", why);
    send({{"method", "initialized"}});

    json params = {{"cwd", options.working_directory.string()},
                   {"approvalPolicy", options.read_only ? "never" : "on-request"},
                   {"sandbox", options.read_only ? "read-only" : "workspace-write"},
                   {"config", {{"web_search", options.web ? "live" : "disabled"}}}};
    if (!options.model.empty()) params["model"] = options.model;
    if (!instructions.empty()) params["developerInstructions"] = instructions;
    if (options.session_id.empty()) {
        if (options.wiki_schema) params["ephemeral"] = true;   // (a knowledge review is no conversation to come back to)
    } else {
        params["threadId"] = options.session_id;
        params["excludeTurns"] = true;
    }
    send({{"id", 2}, {"method", options.session_id.empty() ? "thread/start" : "thread/resume"}, {"params", params}});
    if (!wait_for(2, response)) return lost("while opening the conversation");
    if (const auto why = refused(response); !why.empty()) return finish(true, "codex_error", why);
    if (response.contains("result") && response["result"].contains("thread")) if (const auto id = string_at(response["result"]["thread"], "id"); !id.empty()) thread = id;
    if (thread.empty()) return finish(true, "codex_error", "Codex did not say which conversation it opened");
    ClaudeEvent started;
    started.kind = EventKind::SessionStarted;
    started.session_id = thread;
    started.name = response.contains("result") ? string_at(response["result"], "model") : std::string();
    if (started.name.empty()) started.name = "Codex";
    impl_->push(std::move(started));
    {
        std::lock_guard lock(impl_->mutex);
        impl_->codex_thread = thread;
    }

    json input = json::array({{{"type", "text"}, {"text", options.prompt}}});
    for (const auto& image : options.image_links) input.push_back({{"type", "localImage"}, {"path", image.string()}});
    for (int turn = 3;; ++turn) {
        json request = {{"threadId", thread}, {"input", input}};
        if (!options.effort.empty()) request["effort"] = options.effort;
        // The network, for installs and for the knowledge tool's like; the sandbox still holds what is written.
        request["sandboxPolicy"] = options.read_only ? json{{"type", "readOnly"}, {"networkAccess", options.web}}
                                                     : json{{"type", "workspaceWrite"}, {"networkAccess", true}, {"writableRoots", codex_writable(options.working_directory)}};
        send({{"id", turn}, {"method", "turn/start"}, {"params", request}});
        answer.clear();
        bool over = false;
        while (!over) {
            json message;
            if (!read_message(message)) return lost("before it finished");
            if (message.contains("id") && message.contains("method")) { answer_request(message); continue; }
            if (message.contains("id") && message["id"].is_number_integer()) {
                const int id = message["id"].get<int>();
                const auto why = refused(message);
                if (id == turn) {
                    if (!why.empty()) return finish(true, "codex_error", why);
                    continue;
                }
                std::lock_guard lock(impl_->mutex);
                if (const auto sent = impl_->codex_steers.find(id); sent != impl_->codex_steers.end()) {
                    if (!why.empty()) impl_->steers.push_back(sent->second);   // too late for this turn: it begins the next
                    impl_->codex_steers.erase(sent);
                }
                continue;
            }
            const auto method = string_at(message, "method");
            // (a subagent's thread speaks on the same connection: only this one ends the run)
            const bool own = !message.contains("params") || string_at(message["params"], "threadId").empty() || string_at(message["params"], "threadId") == thread;
            if (!own) continue;
            if (method == "turn/started" && message["params"].contains("turn")) {
                std::deque<std::string> waiting;
                {
                    std::lock_guard lock(impl_->mutex);
                    impl_->codex_turn = string_at(message["params"]["turn"], "id");
                    waiting.swap(impl_->steers);
                }
                for (const auto& text : waiting) steer(text);
                continue;
            }
            if (method == "turn/completed" && message["params"].contains("turn")) {
                const auto& done = message["params"]["turn"];
                {
                    std::lock_guard lock(impl_->mutex);
                    impl_->codex_turn.clear();
                    // Sent as it ended, and never answered: they are not lost.
                    for (auto& [id, text] : impl_->codex_steers) impl_->steers.push_back(text);
                    impl_->codex_steers.clear();
                }
                if (string_at(done, "status") == "failed") return finish(true, "codex_error", codex_error(done.contains("error") ? done["error"].dump() : std::string()));
                over = true;
                continue;
            }
            try {
                auto events = parser.parse(message.dump());
                for (const auto& event : events) if (event.kind == EventKind::AssistantMessage) answer = event.text;
                if (options.wiki_schema) std::erase_if(events, [](const auto& event) { return event.kind == EventKind::AssistantDelta || event.kind == EventKind::AssistantMessage; });
                impl_->push(std::move(events));
            } catch (const std::exception&) {
            }
        }
        std::string more;
        {
            std::lock_guard lock(impl_->mutex);
            for (const auto& text : impl_->steers) more += (more.empty() ? "" : "\n\n") + text;
            impl_->steers.clear();
        }
        if (more.empty() || !impl_->running.load()) break;
        input = json::array({{{"type", "text"}, {"text", more}}});
    }
    return finish(false, "success", options.wiki_schema ? answer : std::string());
}

void ClaudeProcess::stop() {
    // (taken, not read: an agy this run has just left open for the next one is no longer its own)
    const auto pid = impl_->pid.exchange(-1);
    impl_->stopping = true;   // (also when it has ended by itself and something it started still holds its output)
    impl_->close_input();
    if (pid > 0 && impl_->running.exchange(false)) {
        // Asked kindly first; an agent that is still there a second later is ended, with all it started.
        // Stop is pressed by a person who is waiting: it never takes longer than that.
        if (kill(-pid, SIGTERM) != 0) kill(pid, SIGTERM);
        bool gone = false;
        for (int wait = 0; wait < 50 && !gone; ++wait) {
            siginfo_t state{};
            gone = waitid(P_PID, static_cast<id_t>(pid), &state, WEXITED | WNOHANG | WNOWAIT) != 0 || state.si_pid == pid;
            if (!gone) usleep(20'000);
        }
        if (!gone && kill(-pid, SIGKILL) != 0) kill(pid, SIGKILL);
    }
    if (impl_->worker.joinable()) impl_->worker.join();
    impl_->stopping = false;
    impl_->pid = -1;
}

bool ClaudeProcess::running() const { return impl_->running.load(); }

// A message for the run while it works. Claude Code reads it once the tools in flight finish and
// answers it in the same turn. An ACP agent has its prompt in flight cancelled, then gets the
// message as the next prompt of the same session, with everything so far in its context.
bool ClaudeProcess::steer(const std::string& text) {
    if (!impl_->running.load() || text.empty()) return false;
    if (impl_->claude_stream) {
        const json message = {{"type", "user"}, {"message", {{"role", "user"}, {"content", text}}}, {"parent_tool_use_id", nullptr}};
        return impl_->write_input(message.dump() + "\n");
    }
    if (impl_->codex) {
        json message;
        {
            std::lock_guard lock(impl_->mutex);
            if (impl_->codex_turn.empty()) { impl_->steers.push_back(text); return true; }   // no turn yet: it joins the one that starts
            const int id = impl_->codex_request++;
            impl_->codex_steers[id] = text;
            message = {{"id", id}, {"method", "turn/steer"}, {"params", {{"threadId", impl_->codex_thread}, {"expectedTurnId", impl_->codex_turn},
                       {"input", json::array({{{"type", "text"}, {"text", text}}})}}}};
        }
        return impl_->write_input(message.dump() + "\n");
    }
    if (!impl_->acp) return false;
    std::string session;
    bool prompting = false;
    {
        std::lock_guard lock(impl_->mutex);
        impl_->steers.push_back(text);
        session = impl_->acp_session;
        prompting = impl_->acp_prompting;
    }
    if (prompting && !session.empty()) {
        const json cancel = {{"jsonrpc", "2.0"}, {"method", "session/cancel"}, {"params", {{"sessionId", session}}}};
        impl_->write_input(cancel.dump() + "\n");
    }
    return true;
}

std::deque<ClaudeEvent> ClaudeProcess::drain() {
    std::lock_guard lock(impl_->mutex);
    auto result = std::move(impl_->events);
    impl_->events.clear();
    return result;
}

} // namespace stellar
