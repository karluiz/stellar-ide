#include "compare.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <stdexcept>

namespace stellar {
namespace {

namespace fs = std::filesystem;
using json = nlohmann::json;

constexpr std::size_t kMaxOutput = 64 * 1024;
constexpr std::size_t kMaxDiff = 512 * 1024;
constexpr std::size_t kKeptRuns = 50;
constexpr std::int64_t kSideTimeoutSeconds = 30 * 60;

std::int64_t now_seconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string bounded(const std::string& text, std::size_t limit) {
    if (text.size() <= limit) return text;
    return "…" + text.substr(text.size() - limit);
}

const char* harness_key(Harness harness) { return harness == Harness::KimiCode ? "kimi" : "claude"; }

json side_json(const CompareSide& side) {
    return {
        {"harness", harness_key(side.config.harness)}, {"model", side.config.model}, {"effort", side.config.effort},
        {"label", side.config.label}, {"mission_id", side.mission_id}, {"status", side.status},
        {"session_id", side.session_id}, {"output", side.output}, {"error", side.error},
        {"cost_usd", side.cost_usd}, {"input_tokens", side.input_tokens}, {"output_tokens", side.output_tokens},
        {"tool_calls", side.tool_calls}, {"started_at", side.started_at}, {"finished_at", side.finished_at},
        {"files", side.files}, {"additions", side.additions}, {"deletions", side.deletions},
        {"diff", bounded(side.diff, kMaxDiff)},
    };
}

CompareSide side_from(const json& value) {
    CompareSide side;
    side.config.harness = value.value("harness", "claude") == "kimi" ? Harness::KimiCode : Harness::ClaudeCode;
    side.config.model = value.value("model", "");
    side.config.effort = value.value("effort", "");
    side.config.label = value.value("label", "");
    side.mission_id = value.value("mission_id", "");
    side.status = value.value("status", "ready");
    side.session_id = value.value("session_id", "");
    side.output = value.value("output", "");
    side.error = value.value("error", "");
    side.cost_usd = value.value("cost_usd", -1.0);
    side.input_tokens = value.value("input_tokens", std::uint64_t{0});
    side.output_tokens = value.value("output_tokens", std::uint64_t{0});
    side.tool_calls = value.value("tool_calls", 0);
    side.started_at = value.value("started_at", std::int64_t{0});
    side.finished_at = value.value("finished_at", std::int64_t{0});
    side.files = value.value("files", 0);
    side.additions = value.value("additions", 0);
    side.deletions = value.value("deletions", 0);
    side.diff = value.value("diff", "");
    return side;
}

} // namespace

DiffStats compare_diff_stats(const std::string& patch) {
    DiffStats stats;
    // "--- a/x" and "+++ b/x" are headers only between "diff --git" and the first hunk; inside a
    // hunk the same text is a removed "-- …" or added "++ …" line.
    bool in_header = false;
    std::size_t begin = 0;
    while (begin < patch.size()) {
        auto end = patch.find('\n', begin);
        if (end == std::string::npos) end = patch.size();
        const std::string_view line(patch.data() + begin, end - begin);
        if (line.rfind("diff --git ", 0) == 0) {
            ++stats.files;
            in_header = true;
        } else if (line.rfind("@@", 0) == 0) {
            in_header = false;
        } else if (!in_header && !line.empty() && line.front() == '+') {
            ++stats.additions;
        } else if (!in_header && !line.empty() && line.front() == '-') {
            ++stats.deletions;
        }
        begin = end + 1;
    }
    return stats;
}

bool compare_side_finished(const std::string& status) {
    return status == "completed" || status == "failed" || status == "stopped";
}

namespace {

bool side_completed(const CompareSide& side) { return side.status == "completed"; }

bool side_terminal_failure(const CompareSide& side) {
    return side.status == "failed" || side.status == "stopped";
}

bool side_could_not_start(const CompareSide& side) {
    return side.status == "failed" && side.tool_calls == 0 && side.output.empty() && side.input_tokens == 0 &&
           side.output_tokens == 0;
}

std::string format_duration(std::int64_t seconds) {
    if (seconds < 0) seconds = 0;
    if (seconds < 60) return std::to_string(seconds) + "s";
    return std::to_string(seconds / 60) + "m " + std::to_string(seconds % 60) + "s";
}

std::string format_money(double usd) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, usd < 0.01 ? "$%.4f" : "$%.2f", usd);
    return buffer;
}

std::string format_compact(std::uint64_t value) {
    char buffer[32];
    if (value >= 1'000'000) std::snprintf(buffer, sizeof buffer, "%.1fM", static_cast<double>(value) / 1e6);
    else if (value >= 1'000) std::snprintf(buffer, sizeof buffer, "%.1fk", static_cast<double>(value) / 1e3);
    else std::snprintf(buffer, sizeof buffer, "%llu", static_cast<unsigned long long>(value));
    return buffer;
}

std::string format_short_date(std::int64_t seconds) {
    const auto time = static_cast<std::time_t>(seconds);
    std::tm local{};
    localtime_r(&time, &local);
    char buffer[32];
    std::strftime(buffer, sizeof buffer, "%b %d %H:%M", &local);
    return buffer;
}

std::string side_outcome_phrase(const CompareSide& side, const char* letter) {
    const std::string name = letter;
    if (side.status == "completed") {
        if (side.files == 0 && side.additions == 0 && side.deletions == 0) return name + " finished with no file changes";
        return name + " finished";
    }
    if (side.status == "stopped") return name + " was stopped";
    if (side_could_not_start(side)) return name + " could not start";
    if (side.status == "failed") return name + " failed";
    return name + " did not finish";
}

std::string bounded_one_line(std::string text, std::size_t limit) {
    std::replace(text.begin(), text.end(), '\n', ' ');
    std::replace(text.begin(), text.end(), '\r', ' ');
    if (text.size() > limit) text = text.substr(0, limit) + "…";
    return text;
}

} // namespace

CompareSideView compare_side_view(const CompareRun& run, int side_index, std::int64_t now_seconds) {
    CompareSideView view;
    const auto& side = run.sides[side_index];
    if (run.status == "decided") {
        view.heading = run.winner == side_index ? "Kept" : "Discarded";
        view.heading_danger = false;
    } else if (run.status == "discarded") {
        view.heading = "Discarded";
    } else if (side.status == "running") {
        view.heading = "Running";
    } else if (side.status == "completed") {
        view.heading = "Finished";
    } else if (side.status == "failed") {
        view.heading = "Failed";
        view.heading_danger = true;
    } else if (side.status == "stopped") {
        view.heading = "Stopped";
        view.heading_danger = true;
    }

    if (side_completed(side)) {
        view.stats = std::to_string(side.files) + (side.files == 1 ? " file" : " files") + " · +" + std::to_string(side.additions) +
                       " −" + std::to_string(side.deletions) + " · ";
        view.stats += side.cost_usd >= 0.0 ? format_money(side.cost_usd) : "cost not reported";
        view.stats += " · " + format_compact(side.input_tokens) + " in / " + format_compact(side.output_tokens) + " out";
        view.stats += " · " + std::to_string(side.tool_calls) + (side.tool_calls == 1 ? " tool call" : " tool calls");
        if (side.finished_at > 0) view.stats += " · " + format_duration(side.finished_at - side.started_at);
    }
    if (!side.error.empty() && side_terminal_failure(side)) view.error = bounded_one_line(side.error, 160);
    (void)now_seconds;
    return view;
}

std::string compare_footer_message(const CompareRun* run, bool busy) {
    if (!run) return "Nothing reaches your workspace until you keep one side.";
    if (busy) return "Both agents work in separate worktrees · your workspace is untouched until you keep one.";
    if (run->status == "decided") {
        return std::string("Kept ") + (run->winner == 0 ? "A" : "B") + " · applied to the workspace on " +
               format_short_date(run->decided_at) + ".";
    }
    if (run->status == "discarded") return "Both sides were discarded.";
    if (run->status != "ready") return "Both sides were discarded.";

    const auto& a = run->sides[0];
    const auto& b = run->sides[1];
    const bool a_ok = side_completed(a);
    const bool b_ok = side_completed(b);
    if (a_ok && b_ok) {
        std::string footer = "Both finished · ";
        // A tie names no winner: equal costs used to read "A was cheaper".
        if (a.cost_usd >= 0.0 && b.cost_usd >= 0.0 && a.cost_usd != b.cost_usd) {
            footer += std::string(a.cost_usd < b.cost_usd ? "A" : "B") + " was cheaper · ";
        }
        if (a.finished_at > 0 && b.finished_at > 0) {
            const auto a_seconds = a.finished_at - a.started_at;
            const auto b_seconds = b.finished_at - b.started_at;
            if (a_seconds != b_seconds) footer += std::string(a_seconds < b_seconds ? "A" : "B") + " was faster · ";
        }
        footer += "keep one to apply it.";
        return footer;
    }
    if (a_ok && !b_ok) {
        return side_outcome_phrase(a, "A") + " · " + side_outcome_phrase(b, "B") + ". Keep A or discard both.";
    }
    if (!a_ok && b_ok) {
        return side_outcome_phrase(a, "A") + " · " + side_outcome_phrase(b, "B") + ". Keep B or discard both.";
    }
    return side_outcome_phrase(a, "A") + " · " + side_outcome_phrase(b, "B") + ". Discard both.";
}

std::string compare_history_state(const CompareRun& run) {
    if (run.status == "running") return "running";
    if (run.status == "decided" && run.winner >= 0) return std::string("kept ") + (run.winner == 0 ? "A" : "B");
    if (run.status == "discarded") return "discarded";
    const bool a_ok = side_completed(run.sides[0]);
    const bool b_ok = side_completed(run.sides[1]);
    if (a_ok && b_ok) return "ready";
    if (a_ok != b_ok) return "one side failed";
    if (side_terminal_failure(run.sides[0]) && side_terminal_failure(run.sides[1])) return "failed";
    return "ready";
}

std::string compare_side_output_text(const CompareSide& side) {
    if (!side.output.empty()) return side.output;
    if (side_terminal_failure(side)) {
        return side.error.empty() ? "This side did not produce an answer." : side.error;
    }
    return "";
}

bool compare_side_can_review(const CompareRun& run, int side_index) {
    return run.status == "ready" && side_completed(run.sides[side_index]);
}

CompareStore::CompareStore(fs::path workspace_root) : root_(std::move(workspace_root) / ".stellar" / "compare") {}

std::vector<CompareRun> CompareStore::load() const {
    std::vector<CompareRun> runs;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(root_, error)) {
        if (entry.path().extension() != ".json") continue;
        try {
            const auto value = json::parse(read_file(entry.path()));
            CompareRun run;
            run.id = value.value("id", entry.path().stem().string());
            run.prompt = value.value("prompt", "");
            run.repository = value.value("repository", "");
            run.status = value.value("status", "ready");
            run.created_at = value.value("created_at", std::int64_t{0});
            run.decided_at = value.value("decided_at", std::int64_t{0});
            run.winner = value.value("winner", -1);
            if (value.contains("sides") && value["sides"].is_array() && value["sides"].size() == 2) {
                run.sides[0] = side_from(value["sides"][0]);
                run.sides[1] = side_from(value["sides"][1]);
            }
            // A comparison still running when Stellar closed lost its agents.
            if (run.status == "running") {
                run.status = "ready";
                for (auto& side : run.sides) {
                    if (!compare_side_finished(side.status)) {
                        side.status = "stopped";
                        side.error = "Stellar closed while this side was running";
                    }
                }
            }
            runs.push_back(std::move(run));
        } catch (const std::exception&) {
            // A damaged record is skipped rather than hiding the others.
        }
    }
    std::sort(runs.begin(), runs.end(), [](const auto& a, const auto& b) { return a.created_at > b.created_at; });
    return runs;
}

void CompareStore::save(const CompareRun& run) const {
    const json value = {
        {"id", run.id}, {"prompt", run.prompt}, {"repository", run.repository.string()}, {"status", run.status},
        {"created_at", run.created_at}, {"decided_at", run.decided_at}, {"winner", run.winner},
        {"sides", json::array({side_json(run.sides[0]), side_json(run.sides[1])})},
    };
    write_file(root_ / (run.id + ".json"), value.dump(2) + "\n");
    // Keep the newest records only.
    std::vector<std::pair<fs::file_time_type, fs::path>> files;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(root_, error)) {
        if (entry.path().extension() == ".json") files.emplace_back(entry.last_write_time(error), entry.path());
    }
    if (files.size() <= kKeptRuns) return;
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (std::size_t i = kKeptRuns; i < files.size(); ++i) fs::remove(files[i].second, error);
}

CompareController::CompareController(Workspace& workspace, GitMissionStore& missions)
    : workspace_(workspace), missions_(missions) {}

void CompareController::load() {
    history_ = CompareStore(workspace_.root()).load();
    if (!busy()) current_.reset();
    if (!current_ && !history_.empty()) current_ = history_.front();
}

bool CompareController::busy() const {
    return current_ && current_->status == "running";
}

bool CompareController::open(const std::string& id) {
    if (busy()) return false;
    const auto found = std::find_if(history_.begin(), history_.end(), [&](const auto& run) { return run.id == id; });
    if (found == history_.end()) return false;
    current_ = *found;
    return true;
}

bool CompareController::start(const std::string& prompt, const fs::path& repository, const CompareConfig& a,
                              const CompareConfig& b, const fs::path& knowledge_binary, bool vector_recall, std::string& error) {
    if (busy()) {
        error = "A comparison is already running";
        return false;
    }
    if (prompt.find_first_not_of(" \t\r\n") == std::string::npos) {
        error = "Describe the task to compare first";
        return false;
    }
    CompareRun run;
    run.created_at = now_seconds();
    // Seconds alone collide when two comparisons start within the same second.
    run.id = "compare-" + std::to_string(run.created_at);
    for (int n = 2; std::any_of(history_.begin(), history_.end(), [&](const auto& other) { return other.id == run.id; }) ||
                    fs::exists(workspace_.root() / ".stellar" / "compare" / (run.id + ".json")); ++n) {
        run.id = "compare-" + std::to_string(run.created_at) + "-" + std::to_string(n);
    }
    run.prompt = prompt;
    run.repository = repository;
    run.sides[0].config = a;
    run.sides[1].config = b;
    const auto title = prompt.substr(0, std::min<std::size_t>(prompt.find('\n'), 60));
    std::vector<std::string> created;
    try {
        for (int i = 0; i < 2; ++i) {
            const auto mission = missions_.create(repository, std::string("Compare ") + (i == 0 ? "A" : "B") + " · " + title);
            run.sides[i].mission_id = mission.id;
            created.push_back(mission.id);
        }
    } catch (const std::exception& exception) {
        for (const auto& id : created) {
            try { missions_.discard(id); } catch (...) {}
        }
        error = exception.what();
        return false;
    }

    std::string knowledge;
    try { knowledge = workspace_.knowledge_context(prompt, vector_recall); } catch (...) {}
    const auto tool = "\"" + knowledge_binary.string() + "\" --workspace \"" + workspace_.root().string() + "\"";
    current_ = run;
    for (int i = 0; i < 2; ++i) {
        auto& side = current_->sides[i];
        const auto* mission = missions_.find(side.mission_id);
        RunOptions options;
        options.working_directory = mission ? mission->worktree : workspace_.root();
        options.harness = side.config.harness;
        options.model = side.config.model;
        options.effort = side.config.effort;
        options.agent = "orchestrator";
        if (fs::exists(workspace_.agents_root() / "orchestrator.md")) options.agent_file = workspace_.agents_root() / "orchestrator.md";
        options.knowledge_binary = knowledge_binary;
        options.prompt =
            "Act as a coding agent, not a chat-only assistant. You are working in an isolated Git worktree; another agent "
            "is solving the same task separately and the user will keep the better result. Inspect the relevant code, make "
            "the changes with your tools, and run the project's relevant build and tests before responding. Do not stop at a "
            "plan. Keep narration concise. Finish with the outcome, the key files changed, and the checks actually run; never "
            "claim unrun checks or unmade edits. Do not edit wiki/ directly.\n"
            "Accepted workspace knowledge is available with " + tool + " context \"your query\".\n";
        if (!knowledge.empty()) options.prompt += "\nRELEVANT GRAPH CONTEXT (with provenance and inference):\n" + knowledge;
        options.prompt += "\nUSER TASK:\n" + prompt;
        side.started_at = now_seconds();
        side.status = "running";
        saw_delta_[i] = false;
        std::string start_error;
        if (!processes_[i].start(options, start_error)) {
            finish_side(i, true, start_error.empty() ? "The agent could not start" : start_error);
        }
    }
    if (current_->status == "running") persist();
    return true;
}

bool CompareController::tick() {
    if (!busy()) return false;
    bool changed = false;
    for (int i = 0; i < 2; ++i) {
        auto& side = current_->sides[i];
        if (side.status != "running") continue;
        bool finished = false;
        bool failed = false;
        std::string detail;
        for (const auto& event : processes_[i].drain()) {
            changed = true;
            switch (event.kind) {
            case EventKind::SessionStarted: side.session_id = event.session_id; break;
            case EventKind::AssistantDelta:
                saw_delta_[i] = true;
                side.output = bounded(side.output + event.text, kMaxOutput);
                side.activity_noun = "write";
                side.activity_action = "Writing the answer";
                break;
            case EventKind::AssistantMessage:
                if (saw_delta_[i]) side.output = event.text;
                else side.output = side.output.empty() ? event.text : side.output + "\n\n" + event.text;
                side.output = bounded(side.output, kMaxOutput);
                saw_delta_[i] = false;
                break;
            case EventKind::ToolStarted: {
                ++side.tool_calls;
                std::string name = event.name;
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                side.activity_noun = name == "read" ? "read" : name == "grep" || name == "glob" || name == "websearch" ? "search"
                    : name == "edit" || name == "multiedit" || name == "write" ? "edit" : name == "bash" ? "command"
                    : name == "task" || name == "agent" ? "delegation" : "tool call";
                auto detail_text = event.detail.substr(0, event.detail.find('\n'));
                if (detail_text.size() > 60) detail_text = detail_text.substr(0, 59) + "…";
                side.activity_action = event.name + (detail_text.empty() ? "" : " · " + detail_text);
                break;
            }
            case EventKind::SubagentStarted:
                side.activity_noun = "delegation";
                side.activity_action = "Delegate to " + event.name;
                break;
            case EventKind::RunFinished:
                finished = true;
                failed = event.is_error;
                detail = event.text.empty() ? event.detail : event.text;
                break;
            case EventKind::Error:
                if (!event.text.empty()) side.error = event.text;
                break;
            default: break;
            }
            if (event.has_usage) {
                side.cost_usd = event.cost_usd;
                side.input_tokens = event.input_tokens;
                side.output_tokens = event.output_tokens;
            }
        }
        if (!finished && !processes_[i].running()) {
            // The process ended without reporting a result.
            finished = true;
            failed = true;
            detail = side.error.empty() ? "The agent process exited without a result" : side.error;
        }
        if (!finished && now_seconds() - side.started_at > kSideTimeoutSeconds) {
            processes_[i].stop();
            finished = true;
            failed = true;
            detail = "Timed out after 30 minutes";
        }
        if (finished) {
            finish_side(i, failed, detail);
            changed = true;
        }
    }
    if (busy() && changed && now_seconds() - last_save_ >= 2) persist();
    return changed;
}

void CompareController::finish_side(int index, bool failed, const std::string& detail) {
    auto& side = current_->sides[index];
    side.status = failed ? "failed" : "completed";
    if (failed && side.error.empty()) side.error = detail;
    side.finished_at = now_seconds();
    try {
        side.diff = missions_.diff(side.mission_id);
        const auto stats = compare_diff_stats(side.diff);
        side.files = stats.files;
        side.additions = stats.additions;
        side.deletions = stats.deletions;
    } catch (const std::exception& diff_error) {
        if (side.error.empty()) side.error = std::string("Could not read the diff: ") + diff_error.what();
    }
    if (compare_side_finished(current_->sides[0].status) && compare_side_finished(current_->sides[1].status)) {
        current_->status = "ready";
    }
    persist();
}

void CompareController::stop() {
    if (!busy()) return;
    for (int i = 0; i < 2; ++i) {
        if (current_->sides[i].status != "running") continue;
        processes_[i].stop();
        (void)processes_[i].drain();
        current_->sides[i].error = "Stopped by the user";
        finish_side(i, true, "Stopped by the user");
        current_->sides[i].status = "stopped";
    }
    current_->status = "ready";
    persist();
}

bool CompareController::choose(int index, std::string& error) {
    if (!current_ || current_->status != "ready" || index < 0 || index > 1) {
        error = current_ && current_->status == "decided" ? "This comparison was already decided" : "Wait for both sides to finish";
        return false;
    }
    try {
        missions_.load();
        missions_.apply(current_->sides[index].mission_id);
    } catch (const std::exception& exception) {
        error = exception.what();
        return false;
    }
    try {
        missions_.discard(current_->sides[1 - index].mission_id);
    } catch (const std::exception&) {
        // The applied side matters; an orphaned loser can still be discarded from Worktrees.
    }
    current_->winner = index;
    current_->status = "decided";
    current_->decided_at = now_seconds();
    persist();
    return true;
}

bool CompareController::discard(std::string& error) {
    if (!current_ || current_->status != "ready") {
        error = "Only a finished, undecided comparison can be discarded";
        return false;
    }
    error.clear();
    missions_.load();
    for (const auto& side : current_->sides) {
        try { missions_.discard(side.mission_id); } catch (const std::exception& exception) { error = exception.what(); }
    }
    current_->status = "discarded";
    current_->decided_at = now_seconds();
    persist();
    return error.empty();
}

void CompareController::persist() {
    if (!current_) return;
    last_save_ = now_seconds();
    try { CompareStore(workspace_.root()).save(*current_); } catch (...) {}
    const auto found = std::find_if(history_.begin(), history_.end(), [&](const auto& run) { return run.id == current_->id; });
    if (found != history_.end()) *found = *current_;
    else history_.insert(history_.begin(), *current_);
}

} // namespace stellar
