#include "app.hpp"
#include "watchdog.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace stellar {
namespace {

constexpr int kCompareView = 6;

std::string compact_count(std::uint64_t value) {
    char buffer[32];
    if (value >= 1'000'000) std::snprintf(buffer, sizeof buffer, "%.1fM", static_cast<double>(value) / 1e6);
    else if (value >= 1'000) std::snprintf(buffer, sizeof buffer, "%.1fk", static_cast<double>(value) / 1e3);
    else std::snprintf(buffer, sizeof buffer, "%llu", static_cast<unsigned long long>(value));
    return buffer;
}

std::string duration(std::int64_t seconds) {
    if (seconds < 0) seconds = 0;
    if (seconds < 60) return std::to_string(seconds) + "s";
    return std::to_string(seconds / 60) + "m " + std::to_string(seconds % 60) + "s";
}

std::string money(double usd) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, usd < 0.01 ? "$%.4f" : "$%.2f", usd);
    return buffer;
}

std::string short_date(std::int64_t seconds) {
    const auto time = static_cast<std::time_t>(seconds);
    std::tm local{};
    localtime_r(&time, &local);
    char buffer[32];
    std::strftime(buffer, sizeof buffer, "%b %d %H:%M", &local);
    return buffer;
}

std::string one_line(std::string text, std::size_t limit) {
    std::replace(text.begin(), text.end(), '\n', ' ');
    std::replace(text.begin(), text.end(), '\r', ' ');
    if (text.size() > limit) text = text.substr(0, limit) + "…";
    return text;
}

// Every harness/model pair the run setup offers; efforts follow the user's per-harness choice.
std::vector<CompareConfig> compare_configurations() {
    std::vector<CompareConfig> configs;
    const std::pair<const char*, const char*> claude[] = {{"", "Default model"}, {"sonnet", "Sonnet"}, {"opus", "Opus"}, {"haiku", "Haiku"}};
    const std::pair<const char*, const char*> kimi[] = {
        {"", "Default model"}, {"kimi-code/kimi-for-coding", "K2.8 Preview"}, {"kimi-code/kimi-for-coding-highspeed", "K2.7 Code Highspeed"},
        {"kimi-code/k3", "K3"}, {"kimi-code/k3-256k", "K3-256k"}, {"kimi-code/k3.1-pro", "K3.1 Pro"},
        {"kimi-code/k3.1-pro-highspeed", "K3.1 Pro Highspeed"}};
    for (const auto& [model, label] : claude) configs.push_back({Harness::ClaudeCode, model, "", std::string("Claude · ") + label});
    for (const auto& [model, label] : kimi) configs.push_back({Harness::KimiCode, model, "", std::string("Kimi · ") + label});
    return configs;
}

} // namespace

void App::open_compare() {
    dismiss_splash();
    set_sidebar_visibility(false, false);
    compare_.load();
    if (compare_configs_.empty()) {
        compare_configs_ = compare_configurations();
        for (const char* box : {"compare.a.config", "compare.b.config"}) {
            Rcombo_box_clear_items(id(box));
            for (const auto& config : compare_configs_) Rcombo_box_add_item(id(box), config.label.c_str());
        }
        // A: what the run setup has selected now. B: the other harness's default, the usual question.
        const auto current = std::find_if(compare_configs_.begin(), compare_configs_.end(), [&](const auto& config) {
            return config.harness == harness_ && config.model == current_model();
        });
        const auto other = std::find_if(compare_configs_.begin(), compare_configs_.end(), [&](const auto& config) {
            return config.harness != harness_ && config.model.empty();
        });
        Rcombo_box_set_selected(id("compare.a.config"), current == compare_configs_.end() ? 0 : static_cast<int>(current - compare_configs_.begin()));
        Rcombo_box_set_selected(id("compare.b.config"), other == compare_configs_.end() ? 1 : static_cast<int>(other - compare_configs_.begin()));
    }
    Rcombo_box_clear_items(id("compare.repo"));
    compare_repository_rows_.clear();
    for (const auto& repository : repositories_) {
        compare_repository_rows_.push_back(repository.string());
        const auto label = repository == workspace_.root() ? workspace_.name() + " (root)" : repository.filename().string();
        Rcombo_box_add_item(id("compare.repo"), label.c_str());
    }
    Rcombo_box_set_selected(id("compare.repo"), repositories_.empty() ? -1 : 0);
    set_active_view(id("center.tabs"), kCompareView);
    refresh_compare();
    // Without a repository the view has one thing to do; start on it.
    Rwidget_focus(id(repositories_.empty() ? "compare.nogit.init" : "compare.prompt"));
    if (!repositories_.empty()) set_status("Compare · one task, two agents, two worktrees");
}

void App::refresh_compare_history() {
    loading_compare_ = true;
    Rcombo_box_clear_items(id("compare.history"));
    compare_history_rows_.clear();
    int selected = -1;
    const auto* current = compare_.current();
    for (const auto& run : compare_.history()) {
        if (current && run.id == current->id) selected = static_cast<int>(compare_history_rows_.size());
        compare_history_rows_.push_back(run.id);
        std::string state = run.status;
        if (run.status == "decided" && run.winner >= 0) state = std::string("kept ") + (run.winner == 0 ? "A" : "B");
        Rcombo_box_add_item(id("compare.history"), (short_date(run.created_at) + " · " + state + " · " + one_line(run.prompt, 40)).c_str());
    }
    Rcombo_box_set_selected(id("compare.history"), selected);
    Rwidget_set_visibility(id("compare.history"), compare_history_rows_.empty() ? R_COLLAPSED : R_VISIBLE);
    loading_compare_ = false;
}

void App::refresh_compare() {
    const auto* run = compare_.current();
    const bool busy = compare_.busy();
    Rwidget_set_visibility(id("compare.start"), busy ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("compare.stop"), busy ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_enabled(id("compare.history"), busy ? R_FALSE : R_TRUE);
    Rwidget_set_enabled(id("compare.discard"), run && run->status == "ready" ? R_TRUE : R_FALSE);
    // Without a repository there is nothing to compare in: one empty state replaces the task, the
    // two panes and the footer.
    const bool has_repository = !compare_repository_rows_.empty();
    set_action_enabled("compare.start", has_repository);
    Rwidget_set_visibility(id("compare.nogit"), has_repository ? R_COLLAPSED : R_VISIBLE);
    if (has_repository) Rwidget_set_visibility(id("compare.nogit.error"), R_COLLAPSED);
    for (const char* part : {"compare.form", "compare.panes", "compare.footer.row"}) {
        Rwidget_set_visibility(id(part), has_repository ? R_VISIBLE : R_COLLAPSED);
    }
    if (!run || run->id != compare_shown_id_) {
        compare_shown_id_ = run ? run->id : "";
        compare_output_shown_ = {};
        compare_diff_shown_ = {};
        refresh_compare_history();
    }

    const std::int64_t now = std::time(nullptr);
    for (int index = 0; index < 2; ++index) {
        const std::string key = index == 0 ? "compare.a." : "compare.b.";
        const std::string letter = index == 0 ? "A" : "B";
        if (!run) {
            Rlabel_set_text(id((key + "title").c_str()), letter.c_str());
            Rlabel_set_text(id((key + "state").c_str()), "");
            Rlabel_set_text(id((key + "stats").c_str()), "Not started");
            Rwidget_set_visibility(id((key + "empty").c_str()), R_VISIBLE);
            set_action_enabled((key + "keep").c_str(), false);
            Rwidget_set_enabled(id((key + "review").c_str()), R_FALSE);
            continue;
        }
        const auto& side = run->sides[index];
        Rwidget_set_visibility(id((key + "empty").c_str()), side.output.empty() ? R_VISIBLE : R_COLLAPSED);
        Rlabel_set_text(id((key + "title").c_str()), (letter + " · " + side.config.label).c_str());
        std::string state = side.status;
        if (run->status == "decided") state = run->winner == index ? "Kept ✓" : "Discarded";
        else if (run->status == "discarded") state = "Discarded";
        else if (side.status == "running") state = "Working · " + duration(now - side.started_at);
        else if (side.status == "completed") state = "Finished";
        else if (side.status == "failed") state = "Failed";
        else if (side.status == "stopped") state = "Stopped";
        Rlabel_set_text(id((key + "state").c_str()), state.c_str());

        std::string stats;
        if (compare_side_finished(side.status)) {
            stats = std::to_string(side.files) + (side.files == 1 ? " file" : " files") + " · +" + std::to_string(side.additions) +
                    " −" + std::to_string(side.deletions) + " · ";
        }
        stats += side.cost_usd >= 0.0 ? money(side.cost_usd) : std::string("cost not reported");
        stats += " · " + compact_count(side.input_tokens) + " in / " + compact_count(side.output_tokens) + " out";
        stats += " · " + std::to_string(side.tool_calls) + (side.tool_calls == 1 ? " tool call" : " tool calls");
        if (side.finished_at > 0) stats += " · " + duration(side.finished_at - side.started_at);
        if (!side.error.empty()) stats += "\n" + one_line(side.error, 160);
        Rlabel_set_text(id((key + "stats").c_str()), stats.c_str());

        // Editors are only rewritten when their text changed, so reading or selecting is not reset each frame.
        if (side.output != compare_output_shown_[index]) {
            compare_output_shown_[index] = side.output;
            Rtext_editor_set_text(id((key + "output").c_str()), side.output.c_str());
        }
        if (side.diff != compare_diff_shown_[index]) {
            compare_diff_shown_[index] = side.diff;
            Rtext_editor_set_text(id((key + "diff").c_str()), side.diff.c_str());
        }
        const bool decidable = run->status == "ready" && side.status == "completed";
        set_action_enabled((key + "keep").c_str(), decidable);
        Rwidget_set_enabled(id((key + "review").c_str()), run->status == "ready" ? R_TRUE : R_FALSE);
    }

    std::string footer;
    if (!run) {
        footer = "Nothing reaches your workspace until you keep one side.";
    } else if (busy) {
        footer = "Both agents work in separate worktrees · your workspace is untouched until you keep one.";
    } else if (run->status == "ready") {
        const auto& a = run->sides[0];
        const auto& b = run->sides[1];
        footer = "Both finished · ";
        if (a.cost_usd >= 0.0 && b.cost_usd >= 0.0) {
            footer += std::string(a.cost_usd <= b.cost_usd ? "A" : "B") + " was cheaper · ";
        }
        footer += std::string(a.finished_at - a.started_at <= b.finished_at - b.started_at ? "A" : "B") + " was faster · keep one to apply it.";
    } else if (run->status == "decided") {
        footer = std::string("Kept ") + (run->winner == 0 ? "A" : "B") + " · applied to the workspace on " + short_date(run->decided_at) + ".";
    } else {
        footer = "Both sides were discarded.";
    }
    Rlabel_set_text(id("compare.footer"), footer.c_str());
}

void App::start_compare() {
    if (compare_.busy()) {
        set_status("A comparison is already running");
        return;
    }
    const auto repository = Rcombo_box_get_selected(id("compare.repo"));
    if (repository < 0 || repository >= static_cast<int>(compare_repository_rows_.size())) {
        set_status("Select a Git repository for both worktrees");
        return;
    }
    const auto a = Rcombo_box_get_selected(id("compare.a.config"));
    const auto b = Rcombo_box_get_selected(id("compare.b.config"));
    if (a < 0 || b < 0 || a >= static_cast<int>(compare_configs_.size()) || b >= static_cast<int>(compare_configs_.size())) return;
    auto config_a = compare_configs_[a];
    auto config_b = compare_configs_[b];
    for (auto* config : {&config_a, &config_b}) {
        config->effort = config->harness == Harness::KimiCode ? profile_store_.data.kimi_effort : profile_store_.data.claude_effort;
    }
    const char* text = Rtext_editor_get_text(id("compare.prompt"));
    const std::string prompt = text ? text : "";
    const std::string knowledge_binary = std::filesystem::exists(STELLAR_IDE_INSTALLED_KNOWLEDGE_BIN)
        ? STELLAR_IDE_INSTALLED_KNOWLEDGE_BIN : STELLAR_IDE_KNOWLEDGE_BIN;
    mission_store_.load();
    set_status("Creating two worktrees…");
    std::string error;
    if (!compare_.start(prompt, compare_repository_rows_[repository], config_a, config_b, knowledge_binary, vector_recall_, error)) {
        set_status("Comparison not started · " + error);
        return;
    }
    watchdog::note("compare start");
    refresh_compare();
    set_status("Comparing " + config_a.label + " with " + config_b.label);
}

void App::pump_compare() {
    if (!compare_.busy()) return;
    const bool changed = compare_.tick();
    if (active_view(id("center.tabs")) == kCompareView) {
        // The running clocks advance even when no event arrived.
        static std::int64_t shown_second = 0;
        const std::int64_t now = std::time(nullptr);
        if (changed || now != shown_second) {
            shown_second = now;
            refresh_compare();
        }
    }
    if (!compare_.busy()) {
        const auto* run = compare_.current();
        const bool failed = run && run->sides[0].status != "completed" && run->sides[1].status != "completed";
        notify_event(failed ? "Stellar · Comparison failed" : "Stellar · Comparison ready",
                     run ? one_line(run->prompt, 120) : "", failed, "compare", "compare");
        refresh_compare();
        set_status(failed ? "Neither side finished · see the errors in Compare" : "Comparison ready · keep A or B");
    }
}

void App::keep_compare(int side) {
    const auto* run = compare_.current();
    if (!run) return;
    const auto letter = std::string(side == 0 ? "A" : "B");
    if (!confirm("Keep " + letter + "?", "Side " + letter + " (" + run->sides[side].config.label + ") is applied to " +
                 run->repository.filename().string() + " and the other worktree is removed.", "Keep " + letter, false)) return;
    std::string error;
    if (!compare_.choose(side, error)) {
        set_status("Could not keep " + letter + " · " + error);
        Rmessage_box(window_, ("Could not keep " + letter).c_str(), error.c_str(), R_MESSAGE_OK);
        return;
    }
    refresh_compare_history();
    refresh_compare();
    refresh_workspace();
    set_status("Kept " + letter + " · its changes are in the workspace");
}

void App::review_compare(int side) {
    const auto* run = compare_.current();
    if (!run) return;
    selected_mission_id_ = run->sides[side].mission_id;
    set_sidebar_visibility(false, false);
    refresh_missions();
    set_active_view(id("more.tabs"), 3);
    set_active_view(id("center.tabs"), 3);
    review_mission(selected_mission_id_);
}

void App::discard_compare() {
    if (!confirm("Discard both sides?", "Both worktrees are removed and nothing is applied to the workspace.", "Discard both", true)) return;
    std::string error;
    if (!compare_.discard(error)) set_status("Discard incomplete · " + error);
    else set_status("Both sides discarded");
    refresh_compare_history();
    refresh_compare();
}

} // namespace stellar
