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
        Rcombo_box_add_item(id("compare.history"),
                            (short_date(run.created_at) + " · " + compare_history_state(run) + " · " + one_line(run.prompt, 40)).c_str());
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
    // Discard both only shows while there is a finished comparison to throw away: not before one
    // starts, not while it runs (Stop is there), not once a side was kept or both discarded. Each side's own actions follow the same rule below.
    Rwidget_set_visibility(id("compare.discard"), run && run->status == "ready" ? R_VISIBLE : R_COLLAPSED);
    // Without a repository there is nothing to compare in: one empty state replaces the task, the
    // two panes and the footer.
    const bool has_repository = !compare_repository_rows_.empty();
    set_action_enabled("compare.start", has_repository);
    Rwidget_set_visibility(id("compare.nogit"), has_repository ? R_COLLAPSED : R_VISIBLE);
    if (has_repository) Rwidget_set_visibility(id("compare.nogit.error"), R_COLLAPSED);
    for (const char* part : {"compare.form", "compare.footer.row"}) {
        Rwidget_set_visibility(id(part), has_repository ? R_VISIBLE : R_COLLAPSED);
    }
    // Before a run, what will happen; once there is one, its two lanes.
    Rwidget_set_visibility(id("compare.intro"), has_repository && !run ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("compare.panes"), has_repository && run ? R_VISIBLE : R_COLLAPSED);
    {
        float accent[4];
        Rwidget_get_color(Rwindow_get_content(window_), R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
        float selection[4];
        Rwidget_get_color(Rwindow_get_content(window_), R_COLOR_SELECTION, &selection[0], &selection[1], &selection[2], &selection[3]);
        for (const char* side : {"a", "b"}) {
            Rborder_set_background(id((std::string("compare.") + side + ".badge").c_str()), selection[0], selection[1], selection[2], selection[3]);
            Rlabel_set_color(id((std::string("compare.") + side + ".badge.letter").c_str()), accent[0], accent[1], accent[2], accent[3]);
        }
        for (const char* name : {"compare.intro.new-chat", "compare.intro.nav-worktrees", "compare.intro.nav-review"}) {
            Rimage_set_tint_text(id(name), R_FALSE);
            Rimage_set_tint_color(id(name), accent[0], accent[1], accent[2], accent[3]);
        }
    }
    if (!run || run->id != compare_shown_id_) {
        compare_shown_id_ = run ? run->id : "";
        compare_output_shown_ = {};
        compare_diff_shown_ = {};
    }
    const std::string history_key =
        run ? run->id + '\x1f' + run->status + '\x1f' + std::to_string(run->winner) : std::string();
    if (history_key != compare_history_key_) {
        compare_history_key_ = history_key;
        refresh_compare_history();
    }

    const std::int64_t now = std::time(nullptr);
    for (int index = 0; index < 2; ++index) {
        const std::string key = index == 0 ? "compare.a." : "compare.b.";
        const std::string letter = index == 0 ? "A" : "B";
        if (!run) {
            Rlabel_set_text(id((key + "title").c_str()), letter.c_str());
            Rlabel_set_text(id((key + "state").c_str()), "");
            set_label_danger(id((key + "state").c_str()), false);
            Rlabel_set_text(id((key + "stats").c_str()), "Not started");
            Rwidget_set_visibility(id((key + "empty").c_str()), R_VISIBLE);
            Rwidget_set_visibility(id((key + "actions").c_str()), R_COLLAPSED);
            continue;
        }
        const auto& side = run->sides[index];
        const auto view = compare_side_view(*run, index, now);
        Rlabel_set_text(id((key + "title").c_str()), (letter + " · " + side.config.label).c_str());
        Rlabel_set_text(id((key + "state").c_str()), view.heading.c_str());
        set_label_danger(id((key + "state").c_str()), view.heading_danger);
        // A side that never ran has no figures; the row stays so both panes keep the same heights.
        Rlabel_set_text(id((key + "stats").c_str()), view.stats.empty() ? " " : view.stats.c_str());

        const std::string output_text = compare_side_output_text(side);
        // The placeholder covers the pane only while there is nothing to read, a failure's message included.
        Rwidget_set_visibility(id((key + "empty").c_str()), output_text.empty() ? R_VISIBLE : R_COLLAPSED);
        // Editors are only rewritten when their text changed, so reading or selecting is not reset each frame.
        if (output_text != compare_output_shown_[index]) {
            compare_output_shown_[index] = output_text;
            Rtext_editor_set_text(id((key + "output").c_str()), output_text.c_str());
        }
        if (side.diff != compare_diff_shown_[index]) {
            compare_diff_shown_[index] = side.diff;
            Rtext_editor_set_text(id((key + "diff").c_str()), side.diff.c_str());
        }
        const bool decidable = run->status == "ready" && side.status == "completed";
        const bool reviewable = compare_side_can_review(*run, index);
        // A side's Review and Keep appear once it has something to review or keep: not while it runs,
        // and not for a side that failed or could not start.
        Rwidget_set_visibility(id((key + "actions").c_str()), decidable || reviewable ? R_VISIBLE : R_COLLAPSED);
        set_action_enabled((key + "keep").c_str(), decidable);
        Rwidget_set_enabled(id((key + "review").c_str()), reviewable ? R_TRUE : R_FALSE);
    }

    Rlabel_set_text(id("compare.footer"), compare_footer_message(run, busy).c_str());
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
        set_status(failed ? "Neither side finished · see the errors in Compare" : run ? compare_footer_message(run, false) : "Comparison ready");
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
