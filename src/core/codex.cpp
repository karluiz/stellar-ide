#include "codex.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace stellar {
namespace {

using json = nlohmann::json;

std::string text_at(const json& value, const char* key) {
    return value.is_object() && value.contains(key) && value[key].is_string() ? value[key].get<std::string>() : std::string();
}

std::uint64_t count_at(const json& value, const char* key) {
    return value.is_object() && value.contains(key) && value[key].is_number_unsigned() ? value[key].get<std::uint64_t>() : 0;
}

// Codex runs everything in a shell ("/usr/bin/bash -lc 'npm test'"): the command itself is what is shown.
std::string plain_command(const json& item) {
    std::string out;
    if (item.contains("commandActions") && item["commandActions"].is_array())
        for (const auto& action : item["commandActions"]) if (const auto one = text_at(action, "command"); !one.empty()) out += (out.empty() ? "" : " && ") + one;
    return out.empty() ? text_at(item, "command") : out;
}

// A unified diff's two sides, as the edit tools of the other agents give them.
json edit_sides(const std::string& path, const std::string& diff, const std::string& kind) {
    // (a file that is new or gone comes whole, not as a diff)
    const bool whole = diff.rfind("@@", 0) != 0;
    if (kind == "add" && whole) return {{"file_path", path}, {"content", diff}};
    if (kind == "delete" && whole) return {{"file_path", path}, {"old_string", diff}, {"new_string", ""}};
    std::string before, after;
    std::istringstream lines(diff);
    for (std::string line; std::getline(lines, line);) {
        if (line.rfind("@@", 0) == 0 || line.rfind("--- ", 0) == 0 || line.rfind("+++ ", 0) == 0 || line.rfind("\\", 0) == 0) continue;
        const auto rest = line.empty() ? line : line.substr(1);
        if (line.empty() || line[0] != '+') before += rest + "\n";
        if (line.empty() || line[0] != '-') after += rest + "\n";
    }
    if (kind == "add") return {{"file_path", path}, {"content", after}};
    return {{"file_path", path}, {"old_string", before}, {"new_string", after}};
}

std::string without_front_matter(std::string text) {
    if (text.rfind("---", 0) != 0) return text;
    const auto end = text.find("\n---", 3);
    if (end == std::string::npos) return text;
    const auto line = text.find('\n', end + 1);
    return line == std::string::npos ? std::string() : text.substr(line + 1);
}

} // namespace

std::vector<ClaudeEvent> CodexEventParser::parse(const std::string& line) {
    std::vector<ClaudeEvent> events;
    const json input = json::parse(line);
    const auto method = text_at(input, "method");
    if (method.empty() || !input.contains("params")) return events;
    const auto& params = input["params"];
    const auto event_of = [&](EventKind kind) {
        ClaudeEvent event;
        event.kind = kind;
        event.session_id = text_at(params, "threadId");
        return event;
    };

    if (method == "item/agentMessage/delta") {
        auto event = event_of(EventKind::AssistantDelta);
        event.message_id = text_at(params, "itemId");
        event.text = text_at(params, "delta");
        if (!event.text.empty()) events.push_back(std::move(event));
    } else if (method == "item/reasoning/summaryTextDelta" || method == "item/reasoning/textDelta") {
        auto event = event_of(EventKind::ThoughtDelta);
        event.text = text_at(params, "delta");
        if (!event.text.empty()) events.push_back(std::move(event));
    } else if (method == "thread/tokenUsage/updated" && params.contains("tokenUsage") && params["tokenUsage"].contains("last")) {
        // One model call at a time; its input already counts what came from the cache.
        const auto& last = params["tokenUsage"]["last"];
        input_tokens += count_at(last, "inputTokens");
        output_tokens += count_at(last, "outputTokens");
        cache_tokens += count_at(last, "cachedInputTokens");
        has_usage = true;
    } else if (method == "error" && params.contains("error") && !params.value("willRetry", false)) {
        // (the turn's own end says it again, with its status: said once, there)
    } else if ((method == "item/started" || method == "item/completed") && params.contains("item")) {
        const auto& item = params["item"];
        const auto type = text_at(item, "type"), id = text_at(item, "id"), status = text_at(item, "status");
        const bool started = method == "item/started";
        const bool failed = status == "failed" || status == "declined" || status == "errored";
        const auto begin = [&](EventKind kind, const std::string& tool, const std::string& name, const std::string& detail, const json& arguments) {
            auto event = event_of(kind);
            event.tool_id = tool;
            event.name = name;
            event.detail = detail;
            event.text = arguments.dump();
            events.push_back(std::move(event));
        };
        const auto finish = [&](const std::string& tool, const std::string& text, bool error) {
            auto event = event_of(EventKind::ToolFinished);
            event.tool_id = tool;
            event.text = text;
            event.is_error = error;
            events.push_back(std::move(event));
        };
        if (type == "agentMessage" && !started) {
            auto event = event_of(EventKind::AssistantMessage);
            event.message_id = id;
            event.text = text_at(item, "text");
            if (!event.text.empty()) events.push_back(std::move(event));
        } else if (type == "commandExecution") {
            if (started) {
                // A command that only reads or searches is said as that, as the other agents' own tools are.
                const auto& actions = item.contains("commandActions") ? item["commandActions"] : json::array();
                const auto action = actions.is_array() && actions.size() == 1 ? text_at(actions[0], "type") : std::string();
                const auto command = plain_command(item);
                const auto path = action.empty() ? std::string() : text_at(actions[0], "path");
                if (action == "read" && !path.empty()) begin(EventKind::ToolStarted, id, "Read", path, {{"file_path", path}, {"command", command}});
                else if (action == "search") begin(EventKind::ToolStarted, id, "Grep", text_at(actions[0], "query").empty() ? command : text_at(actions[0], "query"), {{"command", command}});
                else if (action == "listFiles") begin(EventKind::ToolStarted, id, "Glob", path.empty() ? command : path, {{"command", command}});
                else begin(EventKind::ToolStarted, id, "Bash", command, {{"command", command}});
            } else finish(id, text_at(item, "aggregatedOutput"), failed || (item.contains("exitCode") && item["exitCode"].is_number_integer() && item["exitCode"].get<int>() != 0));
        } else if (type == "fileChange" && item.contains("changes") && item["changes"].is_array()) {
            // One step for each file. Some edits are only said once they are done.
            size_t index = 0;
            auto& known = edits_[id];
            for (const auto& change : item["changes"]) {
                const auto path = text_at(change, "path"), tool = id + ":" + std::to_string(index);
                const auto kind = change.contains("kind") ? text_at(change["kind"], "type") : std::string();
                if (index >= known) begin(EventKind::ToolStarted, tool, kind == "add" ? "Write" : "Edit", path, edit_sides(path, text_at(change, "diff"), kind));
                if (!started) finish(tool, failed ? "The edit was not applied" : "", failed);
                ++index;
            }
            known = std::max(known, index);
            if (!started) edits_.erase(id);
        } else if (type == "mcpToolCall") {
            const auto& arguments = item.contains("arguments") ? item["arguments"] : json::object();
            if (started) begin(EventKind::ToolStarted, id, text_at(item, "tool"), text_at(item, "server"), arguments);
            else finish(id, item.contains("error") && item["error"].is_object() ? text_at(item["error"], "message") : std::string(), failed);
        } else if (type == "webSearch") {
            if (started) begin(EventKind::ToolStarted, id, "WebSearch", text_at(item, "query"), {{"query", text_at(item, "query")}});
            else {
                // (what it looks for is often known only now)
                if (const auto query = text_at(item, "query"); !query.empty()) begin(EventKind::ToolStarted, id, "WebSearch", query, {{"query", query}});
                finish(id, "", failed);
            }
        } else if (type == "imageView") {
            if (started) begin(EventKind::ToolStarted, id, "Read", text_at(item, "path"), {{"file_path", text_at(item, "path")}});
            else finish(id, "", failed);
        } else if (type == "collabAgentToolCall" && text_at(item, "tool") == "spawnAgent") {
            if (started) begin(EventKind::SubagentStarted, id, "Agent", text_at(item, "prompt").substr(0, 160), {{"description", text_at(item, "prompt")}});
            else finish(id, "", failed);
        }
    }
    return events;
}

std::string codex_error(const std::string& turn_error_json) {
    const auto error = json::parse(turn_error_json, nullptr, false);
    if (!error.is_object()) return "Codex stopped before it finished";
    auto text = text_at(error, "message");
    // The server wraps the model's own error: {"error":{"message":"…"}}.
    if (const auto inner = json::parse(text, nullptr, false); inner.is_object()) {
        if (inner.contains("error") && !text_at(inner["error"], "message").empty()) text = text_at(inner["error"], "message");
        else if (const auto detail = text_at(inner, "detail"); !detail.empty()) text = detail;
    }
    if (text.empty()) text = "Codex stopped before it finished";
    if (const auto more = text_at(error, "additionalDetails"); !more.empty()) text += "\n" + more;
    const auto kind = text_at(error, "codexErrorInfo");
    static const std::pair<const char*, const char*> kinds[] = {
        {"unauthorized", "Not logged in"}, {"usageLimitExceeded", "Usage limit reached"}, {"rateLimitExceeded", "Rate limit reached"},
        {"contextWindowExceeded", "The context window is full"}, {"modelNotFound", "Model not found"}, {"serverOverloaded", "Codex is overloaded"}};
    for (const auto& [name, words] : kinds) if (kind == name) text = std::string(words) + " · " + text;
    if (kind.find("SpendLimitExceeded") != std::string::npos) text = "Usage limit reached · " + text;
    return text;
}

std::string codex_instructions(const std::vector<AgentDefinition>& agents, const std::string& agent) {
    const auto lead = std::find_if(agents.begin(), agents.end(), [&](const auto& one) { return one.name == agent; });
    if (lead == agents.end()) return {};
    auto out = without_front_matter(lead->content);
    if (!lead->orchestrator) return out;
    std::string team;
    for (const auto& one : agents) if (one.name != agent && one.name != "wiki-curator") team += "- " + one.name + ": " + one.description + " (" + one.path.string() + ")\n";
    if (!team.empty()) out += "\n\nYOUR TEAM\nHand a part of the work to one of these when its craft helps, if you can start subagents: give the subagent the instructions in its file and the part of the task that is its own. Otherwise do that part yourself, the way its file says.\n" + team;
    return out;
}

std::vector<std::string> codex_writable(const std::filesystem::path& workspace) {
    namespace fs = std::filesystem;
    std::vector<std::string> out;
    std::error_code error;
    const auto add = [&](const fs::path& folder) { if (fs::is_directory(folder, error) && std::find(out.begin(), out.end(), folder.string()) == out.end()) out.push_back(folder.string()); };
    auto repositories = Workspace(workspace).repositories();
    repositories.push_back(workspace);
    for (const auto& repository : repositories) {
        const auto git = repository / ".git";
        add(git);
        // A worktree's .git is a file that says where its own is, inside the repository it came from.
        if (!fs::is_regular_file(git, error)) continue;
        std::ifstream in(git);
        std::string line;
        std::getline(in, line);
        if (line.rfind("gitdir: ", 0) != 0) continue;
        auto own = fs::path(line.substr(8));
        if (own.is_relative()) own = (repository / own).lexically_normal();
        if (own.parent_path().filename() == "worktrees") add(own.parent_path().parent_path());
        else add(own);
    }
    if (const char* home = std::getenv("HOME"); home && *home)
        for (const char* cache : {".cache", ".npm", ".cargo", ".rustup", ".gradle", ".m2", ".bun", ".deno", ".nuget", "go", ".local/share/pnpm", ".local/share/uv", ".local/state/pnpm", ".local/share/godot"}) add(fs::path(home) / cache);
    return out;
}

std::vector<std::pair<std::string, std::string>> codex_models() {
    const char* home = std::getenv("CODEX_HOME");
    const char* user = std::getenv("HOME");
    const auto file = (home && *home ? std::filesystem::path(home) : std::filesystem::path(user ? user : "") / ".codex") / "models_cache.json";
    // Read again only when Codex wrote it again: the lists ask for it often.
    static std::filesystem::file_time_type seen{};
    static std::vector<std::pair<std::string, std::string>> models;
    std::error_code error;
    const auto written = std::filesystem::last_write_time(file, error);
    if (error) { models.clear(); seen = {}; return models; }
    if (written == seen) return models;
    seen = written;
    models.clear();
    std::ifstream in(file);
    const auto data = json::parse(in, nullptr, false);
    if (!data.is_object() || !data.contains("models") || !data["models"].is_array()) return models;
    for (const auto& one : data["models"]) {
        const auto slug = text_at(one, "slug"), name = text_at(one, "display_name");
        if (!slug.empty() && text_at(one, "visibility") == "list" && models.size() < 12) models.emplace_back(slug, name.empty() ? slug : name);
    }
    return models;
}

} // namespace stellar
