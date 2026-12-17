// Updates in the window: a release is looked for and installed in the background (core/update.hpp),
// then a chip in the status bar says it is ready and its card offers the restart.
#include "app.hpp"
#include "controls.hpp"
#include "wake.hpp"

#include <ctime>
#include <thread>

namespace stellar {

namespace {

constexpr long long check_every_seconds = 6 * 60 * 60;

}

// An update never restarts over an agent at work, nor over a message waiting for its turn.
bool App::runs_working() const {
    const bool background = std::any_of(detached_runs_.begin(), detached_runs_.end(), [](const auto& run) { return !run->finished; });
    const bool captain = (captain_process_ && captain_process_->running()) ||
        std::any_of(captain_seats_.begin(), captain_seats_.end(), [](const auto& seat) { return seat.second.working(); });
    // A plan being drawn, or a repository being cloned, would be lost with the window.
    const bool drafting = new_project_.working || new_project_.cloning;
    return background || captain || drafting || lead_process_->running() || wiki_process_->running() || encore_busy() || endurance_.busy() ||
        compare_.busy() || !queued_prompt_.empty() || !core_->running_threads().empty();
}

void App::start_updates() {
    update_options_ = default_update_options();
    update_reason_ = update_unavailable(update_options_, current_executable());
    if (update_reason_.empty()) {
        hold_running_version(update_options_);
        if (const auto started = update_started(update_options_)) update_started_ = started->version;
        if (const auto waiting = waiting_release(update_options_)) update_ready_ = *waiting;
        // Soon after the window is up, then every hour: the releases are asked when the last answer is old.
        Rtimer_create(15.0, R_FALSE, [](Rid, void* user) { static_cast<App*>(user)->update_tick(); }, this);
        Rtimer_create(3600.0, R_TRUE, [](Rid, void* user) { static_cast<App*>(user)->update_tick(); }, this);
    }
    refresh_update_settings();
}

void App::announce_update() {
    if (!update_started_.empty()) set_status("Stellar was updated to " + update_started_ + " · see what is new", "update.notes");
}

void App::update_tick() {
    // Installed or rolled back meanwhile from a terminal (`stellar-ide update`): the chip follows.
    if (const auto waiting = waiting_release(update_options_).value_or(Release{}); waiting.version != update_ready_.version && !update_work_) {
        update_ready_ = waiting;
        if (update_ready_.version.empty()) update_when_idle_ = false;
        refresh_update_settings();
        Rwindow_request_redraw(window_);
    }
    if (!update_ready_.version.empty() || !automatic_updates(update_options_)) return;
    if (static_cast<long long>(std::time(nullptr)) - last_update_check(update_options_) >= check_every_seconds) look_for_update(false);
}

void App::look_for_update(bool asked) {
    if (update_work_ || !update_reason_.empty()) return;
    update_asked_ = asked;
    update_error_.clear();
    // Detached: closing the window does not wait for a download.
    update_work_ = std::make_shared<UpdateWork>();
    std::thread([work = update_work_, options = update_options_] {
        try {
            if (const auto release = latest_release(options, work->error)) install_release(options, *release, work->error);
        } catch (const std::exception& failure) {
            work->error = failure.what();
        }
        work->done = true;
        wake();
    }).detach();
    refresh_update_settings();
}

void App::pump_update() {
    if (update_work_ && update_work_->done) {
        update_error_ = std::exchange(update_work_, nullptr)->error;
        if (const auto waiting = waiting_release(update_options_)) {
            update_ready_ = *waiting;
            Raccessibility_announce(("Stellar " + update_ready_.version + " is ready. Restart to use it.").c_str(), R_FALSE);
        } else if (update_asked_) {
            set_status(update_error_.empty() ? "Stellar " + update_options_.running + " is up to date"
                                             : "Could not look for updates · " + update_error_);
        }
        refresh_update_settings();
    }
    std::string text;
    if (!update_ready_.version.empty()) text = update_when_idle_ ? "Restarts when the runs finish" : "Update ready · " + update_ready_.version;
    if (text != update_chip_shown_) {
        update_chip_shown_ = text;
        const auto chip = id("update.chip");
        Rwidget_set_visibility(chip, text.empty() ? R_COLLAPSED : R_VISIBLE);
        if (!text.empty()) {
            Rlabel_set_text(id("update.chip.label"), text.c_str());
            Rwidget_set_accessible_name(chip, text.c_str());
            const auto dot = id("update.chip.dot");
            Rwidget_clear_children(dot);
            Rwidget_add_child(dot, controls::status_dot(window_, update_when_idle_ ? "waiting" : "succeeded"));
        }
    }
}

// After the frame's run events and queued messages: what they started counts as work.
void App::pump_update_restart() {
    if (update_when_idle_ && !runs_working()) restart_for_update();
}

void App::show_update_card(bool shown) {
    const auto card = id("update.card");
    if (shown == (Rwidget_get_visibility(card) == R_VISIBLE)) return;
    if (!shown) {
        Rwidget_set_visibility(card, R_COLLAPSED);
        restore_overlay_focus();
        return;
    }
    const bool working = runs_working();
    Rlabel_set_text(id("update.card.title"), ("Stellar " + update_ready_.version + " is ready").c_str());
    const std::string detail = !update_ready_.notes.empty() ? update_ready_.notes
        : "It is installed and opens the next time Stellar starts. Tabs and drafts come back after a restart.";
    Rlabel_set_text(id("update.card.detail"), detail.c_str());
    Rbutton_set_text(id("update.restart"), working ? "Restart when runs finish" : "Restart to update");
    Rwidget_set_tooltip(id("update.restart"), working ? "Agents are working: Stellar restarts by itself once they are done"
                                                      : "Close Stellar and open the new version; tabs and drafts come back");
    remember_overlay_focus();
    Rwidget_set_visibility(card, R_VISIBLE);
    Rwidget_focus(id("update.restart"));
}

void App::restart_for_update() {
    update_when_idle_ = false;
    // What was typed in the last second is in the draft the next start brings back.
    recovery_save_due_ = std::chrono::steady_clock::now();
    pump_recovery();
    restart_requested_ = true;
    Rquit(0);
}

void App::refresh_update_settings() {
    Rlabel_set_text(id("update.version"), ("Stellar " + version_text()).c_str());
    std::string status;
    if (!update_reason_.empty()) status = update_reason_;
    else if (update_work_) status = "Looking for a newer version…";
    else if (!update_ready_.version.empty()) status = "Stellar " + update_ready_.version + " is installed · restart to use it";
    else if (!update_error_.empty()) status = "Could not look for updates · " + update_error_;
    else if (const auto checked = static_cast<std::time_t>(last_update_check(update_options_)); checked > 0) {
        char when[32] = {};
        std::strftime(when, sizeof(when), "%b %e, %H:%M", std::localtime(&checked));
        status = std::string("Up to date · last checked ") + when;
    } else status = "Releases are looked for every few hours.";
    Rlabel_set_text(id("update.status"), status.c_str());
    const bool available = update_reason_.empty();
    Rwidget_set_enabled(id("update.check"), available && !update_work_ ? R_TRUE : R_FALSE);
    Rwidget_set_enabled(id("settings.updates"), available ? R_TRUE : R_FALSE);
    Rcheckbox_set_checked(id("settings.updates"), available && automatic_updates(update_options_) ? R_TRUE : R_FALSE);
}

bool App::update_action(const std::string& name) {
    const bool ready = !update_ready_.version.empty();
    if (name == "update.open") show_update_card(ready && Rwidget_get_visibility(id("update.card")) != R_VISIBLE);
    else if (name == "update.later") {
        update_when_idle_ = false;
        show_update_card(false);
    }
    else if (name == "update.restart") {
        show_update_card(false);
        if (!ready) return true;
        if (runs_working()) {
            update_when_idle_ = true;
            set_status("Stellar restarts to update when the runs finish");
        } else restart_for_update();
    }
    else if (name == "update.check") look_for_update(true);
    else if (name == "update.notes") {
        const auto version = update_started_.empty() ? update_ready_.version : update_started_;
        Ropen_url((update_options_.releases_url + "/tag/v" + version).c_str());
    }
    else if (name == "settings.updates") {
        const bool on = Rcheckbox_is_checked(id("settings.updates"));
        if (!update_reason_.empty() || on == automatic_updates(update_options_)) return true;
        set_automatic_updates(update_options_, on);
        set_status(on ? "Updates on · new releases install in the background and wait for a restart"
                      : "Updates off · Stellar looks for a release only when asked");
    }
    else return false;
    return true;
}

} // namespace stellar
