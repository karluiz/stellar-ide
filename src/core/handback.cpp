#include "handback.hpp"

#include "captain.hpp"
#include "claude.hpp"
#include "threads.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace stellar {
namespace {

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string bare(std::string text) {
    std::string out;
    for (const char c : text) if (c != '*' && c != '`' && c != '_') out += c;
    const auto from = out.find_first_not_of(" \t");
    if (from == std::string::npos) return {};
    return out.substr(from, out.find_last_not_of(" \t\r") - from + 1);
}

// "1. Keep it: the old way stays" → "Keep it". "" when the line is no item of a list.
std::string list_item(const std::string& line) {
    const auto from = line.find_first_not_of(" \t");
    if (from == std::string::npos) return {};
    size_t at = from;
    if (line[at] == '-' || line[at] == '*') ++at;
    else {
        while (at < line.size() && std::isalnum(static_cast<unsigned char>(line[at])) && at - from < 2) ++at;
        if (at == from || at >= line.size() || (line[at] != '.' && line[at] != ')')) return {};
        ++at;
    }
    if (at >= line.size() || line[at] != ' ') return {};
    auto item = line.substr(at);
    // Its name, when it has one: bold, or before a colon or a dash.
    if (const auto open = item.find("**"); open != std::string::npos && open < 3)
        if (const auto close = item.find("**", open + 2); close != std::string::npos) item = item.substr(open + 2, close - open - 2);
    for (const char* stop : {": ", " — ", " – ", " - ", ". "}) if (const auto cut = item.find(stop); cut != std::string::npos) item.resize(cut);
    item = bare(item);
    while (!item.empty() && (item.back() == ':' || item.back() == '.' || item.back() == ';' || item.back() == ',')) item.pop_back();
    return item;
}

} // namespace

AgentQuestion agent_question(const std::string& answer) {
    AgentQuestion out;
    out.text = captain_question(answer);
    if (out.text.empty()) return out;
    const auto said = lower(out.text);
    const bool spanish = said.find("\xC2\xBF") != std::string::npos;
    out.yes = spanish ? "Sí, hazlo" : "Yes, do it";
    out.no = spanish ? "No, déjalo así" : "No, leave it";
    // The list that stands just before it: two or three things short enough to press.
    std::vector<std::string> lines;
    std::istringstream input(answer);
    for (std::string line; std::getline(input, line);) if (!bare(line).empty()) lines.push_back(line);
    if (lines.size() >= 3) {
        for (size_t i = lines.size() - 1; i-- > 0;) {
            const auto item = list_item(lines[i]);
            if (item.empty()) break;
            out.choices.insert(out.choices.begin(), item);
        }
        const bool fit = out.choices.size() >= 2 && out.choices.size() <= 3 && std::all_of(out.choices.begin(), out.choices.end(), [](const auto& one) { return one.size() <= 44; });
        // (a list of what was done, then "Do you want…?", is no list of answers)
        const bool which = said.find("which") != std::string::npos || said.find("cuál") != std::string::npos || said.find("what would you") != std::string::npos ||
                           said.find("prefer") != std::string::npos || said.find(" or ") != std::string::npos || said.find("prefier") != std::string::npos;
        if (!fit || !which) out.choices.clear();
    }
    static const char* const starts[] = {"do you want", "should i", "shall i", "want me", "would you like me", "can i ", "may i ", "ok to ", "okay to ", "is it ok", "¿quieres que", "¿debo", "¿lo ", "¿la ", "¿los ", "¿las ", "¿puedo", "¿te parece"};
    const bool either = said.find(" or ") != std::string::npos || (spanish && said.find(" o ") != std::string::npos);
    if (out.choices.empty() && !either) for (const char* start : starts) if (said.rfind(start, 0) == 0) out.yes_no = true;
    return out;
}

AgentQuestion chat_question(const std::vector<ThreadMessage>& messages) {
    for (auto message = messages.rbegin(); message != messages.rend(); ++message) {
        if (message->user || message->role.ends_with("ERROR")) return {};
        if (message->has_close || message->role == "RUN CLOSE") {
            if (message->close.stopped) return {};
            continue;
        }
        return agent_question(message->text);
    }
    return {};
}

RunTrouble run_trouble(const std::string& error, Harness harness) {
    const auto said = lower(error);
    const std::string name = harness_label(harness);
    const auto any = [&](std::initializer_list<const char*> words) { return std::any_of(words.begin(), words.end(), [&](const char* word) { return said.find(word) != std::string::npos; }); };
    RunTrouble out;
    if (any({"not logged in", "/login", "log in", "login required", "unauthorized", "authentication", "invalid api key", "invalid x-api-key", "oauth token", "401"})) {
        out.way = RunTrouble::Way::SignIn;
        out.title = name + " is not signed in";
        out.command = harness == Harness::ClaudeCode ? "claude auth login" : harness == Harness::KimiCode ? "kimi login" : harness == Harness::Codex ? "codex login" : "copilot login";
        out.help = "Sign in with `" + out.command + "` in a terminal, then try again.";
    } else if (any({"usage limit", "spend limit", "rate limit", "rate_limit", "quota", "limit reached", "hit your limit", "credit balance", "out of credits", "429"})) {
        out.way = RunTrouble::Way::OtherAgent;
        out.title = name + " has reached its limit";
        out.help = "Your files are as the run left them. Go on with another agent or model now, or try again when the limit resets.";
    } else if (any({"prompt is too long", "context window", "context length", "maximum context", "too many tokens"})) {
        out.way = RunTrouble::Way::NewChat;
        out.title = "This chat has grown too long";
        out.help = "The agent cannot read all of it any more. Go on in a new chat and say what matters from this one.";
    } else if (any({"folder is not there", "status 126"})) {
        out.way = RunTrouble::Way::Folder;
        out.title = "The project's folder is not there";
        out.help = "It was moved, renamed or is on a disk that is not connected. Open it where it is now, or bring it back and try again.";
    } else if (any({"command not found", "no such file or directory: '" , "executable", "is not installed", "is not on path", "not found on path", "status 127", "enoent"})) {
        out.way = RunTrouble::Way::OtherAgent;
        out.title = name + " could not be started";
        out.help = "It may not be installed, or not where Stellar looks for programs. Choose another agent, or install it and try again.";
    } else if (any({"model not found", "invalid model", "unknown model", "does not have access to", "not_found_error", "model is not available"})) {
        out.way = RunTrouble::Way::OtherAgent;
        out.title = "That model is not available";
        out.help = "Choose another model for this chat, then try again.";
    } else if (any({"overloaded", "529", "503", "502", "500 internal", "internal server error", "service unavailable"})) {
        out.title = name + " is busy right now";
        out.help = "The trouble is on its side, not in your project. Try again in a moment.";
    } else if (any({"network", "enotfound", "econnrefused", "econnreset", "etimedout", "timed out", "timeout", "fetch failed", "could not resolve", "connection error", "offline"})) {
        out.title = "The connection was lost";
        out.help = "Check that you are online, then try again. Your files are as the run left them.";
    } else {
        out.title = "The run stopped before it finished";
        out.help = "Your files are as the run left them. Try again, or tell the agent what to do differently.";
    }
    return out;
}

} // namespace stellar
