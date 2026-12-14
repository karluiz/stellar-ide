#pragma once

// Helpers shared by the remote_*.cpp files (pairing, devices, server, serve, client). Internal to
// the core library: nothing outside src/core/remote*.cpp includes this.

#include "remote.hpp"

#include "endurance_controller.hpp"
#include "scheduler_lock.hpp"
#include "search_path.hpp"
#include "service.hpp"
#include "tailscale.hpp"
#include "turns.hpp"
#include "wake.hpp"
#include "web_client.hpp"
#include "websocket.hpp"
#include "workspace.hpp"

#include <arpa/inet.h>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <ctime>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <mutex>
#include <poll.h>
#include <sys/file.h>
#include <fcntl.h>
#include <random>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif


namespace stellar::remote_detail {

using json = nlohmann::json;

inline std::string percent_encode(const std::string& value) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out.push_back(static_cast<char>(c));
        else { out.push_back('%'); out.push_back(hex[c >> 4]); out.push_back(hex[c & 15]); }
    }
    return out;
}

inline std::string percent_decode(const std::string& value) {
    std::string out;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && i + 2 < value.size() && std::isxdigit(static_cast<unsigned char>(value[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(value[i + 2]))) {
            out.push_back(static_cast<char>(std::stoi(value.substr(i + 1, 2), nullptr, 16)));
            i += 2;
        } else {
            out.push_back(value[i] == '+' ? ' ' : value[i]);
        }
    }
    return out;
}

// The value of `key` in a "a=1&b=2" query.
inline std::string query_value(const std::string& query, const std::string& key) {
    std::size_t at = 0;
    while (at <= query.size()) {
        const auto end = query.find('&', at);
        const auto part = query.substr(at, end == std::string::npos ? std::string::npos : end - at);
        const auto equals = part.find('=');
        if (part.substr(0, equals) == key) return equals == std::string::npos ? "" : percent_decode(part.substr(equals + 1));
        if (end == std::string::npos) break;
        at = end + 1;
    }
    return {};
}

inline bool same_secret(const std::string& a, const std::string& b) {
    if (a.size() != b.size() || a.empty()) return false;
    unsigned char difference = 0;
    for (std::size_t i = 0; i < a.size(); ++i) difference |= static_cast<unsigned char>(a[i] ^ b[i]);
    return difference == 0;
}

inline std::string random_token() {
    std::random_device random;
    static const char* hex = "0123456789abcdef";
    std::string token;
    for (int i = 0; i < 32; ++i) {
        const auto byte = random() & 0xFF;
        token.push_back(hex[byte >> 4]);
        token.push_back(hex[byte & 15]);
    }
    return token;
}

inline std::string host_name() {
    char name[256] = {};
    if (::gethostname(name, sizeof(name) - 1) != 0) return "Stellar server";
    std::string value = name;
    if (const auto dot = value.find('.'); dot != std::string::npos) value.resize(dot);
    return value.empty() ? "Stellar server" : value;
}

inline const char* mode_key(RunMode mode) { return mode == RunMode::Ask ? "ask" : mode == RunMode::Review ? "review" : "build"; }
inline RunMode mode_from_key(const std::string& key) { return key == "ask" ? RunMode::Ask : key == "review" ? RunMode::Review : RunMode::Build; }

inline const char* event_kind_key(EventKind kind) {
    switch (kind) {
    case EventKind::SessionStarted: return "session";
    case EventKind::ThoughtDelta: return "thinking";
    case EventKind::AssistantDelta: return "delta";
    case EventKind::AssistantMessage: return "message";
    case EventKind::ToolStarted: return "tool";
    case EventKind::ToolFinished: return "tool_done";
    case EventKind::SubagentStarted: return "subagent";
    case EventKind::SubagentFinished: return "subagent_done";
    case EventKind::RunFinished: return "finished";
    case EventKind::Error: return "error";
    }
    return "error";
}

inline json thread_summary(const ConversationThread& thread, bool running) {
    return {{"id", thread.id}, {"title", thread.title}, {"updated_at", thread.updated_at}, {"harness", harness_key(thread.harness)},
            {"agent", thread.agent}, {"failed", thread.failed}, {"running", running}, {"messages", thread.messages.size()}};
}

inline json thread_detail(const ConversationThread& thread, bool running) {
    auto value = thread_summary(thread, running);
    json messages = json::array();
    for (const auto& message : thread.messages) {
        json entry{{"role", message.role}, {"text", message.text}, {"user", message.user}, {"at", message.at}};
        if (message.has_close) {
            const auto& close = message.close;
            entry["close"] = {{"stopped", close.stopped}, {"elapsed_seconds", close.elapsed_seconds}, {"steps", close.steps},
                              {"changed_files", close.changed_files}, {"cost_usd", close.cost_usd}, {"input_tokens", close.input_tokens},
                              {"output_tokens", close.output_tokens}, {"team_note", close.team_note},
                              {"summary", turns::summary(close)}};
        }
        messages.push_back(entry);
    }
    value["messages"] = messages;
    value["last_run_error"] = thread.last_run_error;
    return value;
}

inline json run_summary(const EnduranceRun& run) {
    json steps = json::array();
    json approval = nullptr;
    for (const auto& step : run.snapshot.steps) {
        const auto& result = endurance_result(run, step.id);
        auto output = result.output;
        if (output.size() > 600) output = "…" + output.substr(output.size() - 600);
        steps.push_back({{"id", step.id}, {"type", step.type}, {"agent", step.agent}, {"status", result.status},
                         {"error", result.error}, {"output", output}});
        if (step.type == "approval" && result.status == "waiting") approval = {{"step", step.id}, {"prompt", step.prompt}};
    }
    return {{"id", run.id}, {"workflow", run.workflow_name}, {"workflow_path", run.workflow_path}, {"status", run.status},
            {"error", run.error}, {"scheduled", run.scheduled}, {"created_at", run.created_at}, {"finished_at", run.finished_at},
            {"steps", steps}, {"approval", approval}};
}

inline std::filesystem::path current_executable() {
#ifdef __APPLE__
    char buffer[4096];
    std::uint32_t size = sizeof(buffer);
    if (_NSGetExecutablePath(buffer, &size) == 0) return std::filesystem::weakly_canonical(buffer);
#else
    std::error_code error;
    if (auto path = std::filesystem::read_symlink("/proc/self/exe", error); !error) return path;
#endif
    return "stellar-ide-server";
}

// Server log lines: "2026-12-14T16:27:03-0500 INFO text", on standard error and, with --log, in a
// file (appended under a mutex: the app's share and its own lines may write at once).
inline std::mutex log_mutex;
inline std::ofstream log_file;

template <typename... Parts>
inline void log_line(const char* level, const Parts&... parts) {
    std::ostringstream text;
    (text << ... << parts);
    char stamp[40] = "";
    const std::time_t now = std::time(nullptr);
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%S%z", std::localtime(&now));
    const auto line = std::string(stamp) + " " + level + " " + text.str() + "\n";
    std::lock_guard lock(log_mutex);
    std::cerr << line << std::flush;
    if (log_file.is_open()) log_file << line << std::flush;
}

inline std::atomic<bool>* interrupt_flag = nullptr;
inline void on_interrupt(int) {
    if (interrupt_flag) interrupt_flag->store(true);
}

} // namespace stellar::remote_detail
