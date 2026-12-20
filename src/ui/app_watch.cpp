// Watch: the code of a run beside its chat. While the run works it shows each step as it lands, the
// new lines glowing for a moment; afterwards the same pane plays the run back. The timeline at its
// foot goes to any step, and "Continue from here" puts the files back to it.
#include "app.hpp"
#include "controls.hpp"
#include "living_light.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace stellar {
namespace {

constexpr float kTimelinePad = 12.0f;
constexpr double kGlowSeconds = 1.8;
constexpr auto kPlayStep = std::chrono::milliseconds(1300);

std::string file_name(const std::string& path) { return std::filesystem::path(path).filename().string(); }

// "Edited session.cpp", "Created 2 files"…
std::string said(const CheckpointStep& step) {
    const auto all = [&](CheckpointChangeKind kind) {
        return std::all_of(step.changes.begin(), step.changes.end(), [&](const auto& change) { return change.kind == kind; });
    };
    const std::string verb = all(CheckpointChangeKind::Added) ? "Created " : all(CheckpointChangeKind::Deleted) ? "Deleted " : "Edited ";
    return step.changes.size() == 1 ? verb + file_name(step.changes.front().path) : verb + std::to_string(step.changes.size()) + " files";
}

std::string clock(std::int64_t milliseconds) {
    const auto seconds = std::max<std::int64_t>(0, milliseconds / 1000);
    return std::to_string(seconds / 60) + ":" + (seconds % 60 < 10 ? "0" : "") + std::to_string(seconds % 60);
}

} // namespace

void App::setup_watch() {
    // The code's frame: the field's ground and the theme's border, in every theme.
    Rwidget_set_color_role(id("watch.frame"), R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
    Rborder_set_outline_role(id("watch.frame"), 1, R_COLOR_BORDER, 1.0f);
    Rwidget_set_color_role(id("watch.diff"), R_COLOR_INPUT, R_COLOR_INPUT, 0.0f);
    const auto timeline = id("watch.timeline");
    Rcustom_set_paint_callback(timeline, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_watch_timeline(widget, painter, width, height);
    }, this);
    Rwidget_set_focusable(timeline, R_TRUE);
    Rwidget_set_event_callback(timeline, [](Rid widget, const REvent* event, void* user) -> int {
        return static_cast<App*>(user)->watch_timeline_event(widget, event);
    }, this);
    Rcustom_set_paint_callback(id("watch.glow"), [](Rid widget, RPainter* painter, float, float height, void* user) {
        static_cast<App*>(user)->paint_watch_glow(widget, painter, height);
    }, this);
}

// After each tool of a run: what it changed becomes a step. Tools that only read are not looked at.
void App::record_run_step(const ClaudeEvent& event, const std::string& checkpoint, std::map<std::string, std::pair<std::string, std::string>>& tools, CheckpointStore* store) {
    if (event.kind == EventKind::ToolStarted || event.kind == EventKind::SubagentStarted) {
        tools[event.tool_id] = {event.name, event.detail};
        return;
    }
    if (event.kind != EventKind::ToolFinished || checkpoint.empty()) return;
    const auto tool = tools.find(event.tool_id);
    const auto name = tool == tools.end() ? std::string("Tool") : tool->second.first;
    const auto detail = tool == tools.end() ? std::string() : tool->second.second;
    auto lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const char* reading : {"read", "grep", "glob", "search", "fetch", "todo", "list", "think"}) if (lower.find(reading) != std::string::npos) return;
    const bool names_file = !detail.empty() && detail.size() < 400 && detail.find(' ') == std::string::npos && detail.find('\n') == std::string::npos;
    bool changed = false;
    try {
        changed = (store ? *store : checkpoint_store_).record_step(checkpoint, name, detail, names_file ? detail : std::string());
    } catch (const std::exception&) {
        return;   // the run goes on; only its playback misses a step
    }
    if (!changed || checkpoint != active_checkpoint_id_) return;
    if (lead_process_->running()) refresh_live_files();
    if (watch_checkpoint_ == active_checkpoint_id_ && watch_open()) {
        if (watch_live_) show_watch_step(checkpoint_store_.steps(watch_checkpoint_).size());
        else Rwidget_invalidate(id("watch.timeline"));
    } else if (watch_wanted_ && !encore_.on && !watch_open()) {
        open_watch(active_checkpoint_id_, true);
    }
}

// (open is where it is going: a pane closing into the edge is already closed)
bool App::watch_open() const { return watch_grow_.to && Rwidget_get_visibility(id("watch.pane")) == R_VISIBLE; }

// The chat narrows or widens beside the pane: a reader at its end stays there.
void App::keep_chat_end() {
    const auto scroll = id("transcript.scroll");
    if (Rwidget_get_child_count(scroll) == 0) return;
    float x = 0.0f, offset = 0.0f, y, width, height, content, content_width;
    Rscroll_box_get_offset(scroll, &x, &offset);
    Rwidget_get_rect(scroll, &x, &y, &width, &height);
    Rwidget_get_rect(Rwidget_get_child(scroll, 0), &x, &y, &content_width, &content);
    if (offset < content - height - 320.0f) return;   // (the last turn's card may have unfolded below the fold)
    transcript_follow_frames_ = 4;
    transcript_jump_ = true;
}

void App::open_watch(const std::string& checkpoint, bool live) {
    watch_checkpoint_ = checkpoint;
    watch_thread_ = current_thread_id_;
    watch_live_ = live;
    watch_playing_ = false;
    watch_path_.clear();
    watch_fresh_.clear();
    if (!watch_open()) {
        if (browse_open()) close_browse();
        if (ghosts_open()) close_ghosts();
        keep_chat_end();
        grow_pane(watch_grow_, true);
    }
    show_watch_step(checkpoint_store_.steps(checkpoint).size());
}

void App::close_watch() {
    if (!watch_open()) return;
    keep_chat_end();
    grow_pane(watch_grow_, false);
    watch_playing_ = false;
    // (the run it shows is kept: the pane goes on drawing it while it closes into the edge, and
    // opening it again names the run to show)
}

// The file a step changed (the one on screen, if it is among them), from the run's start to that
// step, at the lines the step wrote.
void App::show_watch_step(size_t step, const std::string& chosen) {
    const auto& steps = checkpoint_store_.steps(watch_checkpoint_);
    const auto diff = id("watch.diff");
    step = std::min(step, steps.size());
    const bool same = step == watch_step_ && !watch_path_.empty() && chosen.empty();
    watch_step_ = step;
    watch_fresh_.clear();

    auto path = chosen;
    if (path.empty() && step > 0) {
        const auto& changes = steps[step - 1].changes;
        const auto here = std::find_if(changes.begin(), changes.end(), [&](const auto& change) { return change.path == watch_path_; });
        const auto written = std::find_if(changes.begin(), changes.end(), [](const auto& change) { return change.kind != CheckpointChangeKind::Deleted; });
        path = here != changes.end() ? here->path : written != changes.end() ? written->path : changes.front().path;
    }
    if (path.empty()) path = watch_path_;
    if (path.empty() && !steps.empty()) path = steps.front().changes.front().path;
    watch_path_ = path;

    std::string message;
    const auto before = path.empty() ? std::nullopt : checkpoint_store_.text_at(watch_checkpoint_, 0, path);
    const auto now = path.empty() ? std::nullopt : checkpoint_store_.text_at(watch_checkpoint_, step, path);
    if (steps.empty()) message = lead_process_->running() ? "The code appears here as the lead writes it." : "This run changed no files.";
    else if ((before && before->find('\0') != std::string::npos) || (now && now->find('\0') != std::string::npos)) message = file_name(path) + " is not text.";
    else if (before == now) message = step == 0 ? file_name(path) + " is as it was before the run." : file_name(path) + " has no changes at this step.";
    Rwidget_set_visibility(id("watch.message"), message.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(diff, message.empty() ? R_VISIBLE : R_COLLAPSED);
    Rlabel_set_text(id("watch.message"), message.c_str());
    if (message.empty()) {
        Rdiff_view_set_language(diff, Rlanguage_for_file(path.c_str()));
        Rdiff_view_set_texts(diff, before.value_or("").c_str(), now.value_or("").c_str());
        if (step > 0) watch_fresh_ = changed_lines(checkpoint_store_.text_at(watch_checkpoint_, step - 1, path).value_or(""), now.value_or(""));
        if (!watch_fresh_.empty()) {
            const int line = std::max(1, watch_fresh_.front().first);
            for (int row = 0; row < Rdiff_view_get_row_count(diff); ++row) {
                int left = 0, right = 0;
                Rdiff_view_get_row(diff, row, &left, &right);
                if (right < line) continue;
                Rdiff_view_scroll_to_row(diff, std::max(0, row - 6));
                break;
            }
        }
        if (!same) watch_fresh_at_ = std::chrono::steady_clock::now();
    }

    // What is on screen, in words.
    const auto icon = path.empty() ? R_INVALID_ID : file_type_icon(path, false);
    Rwidget_set_visibility(id("watch.file.icon"), Rtexture_is_valid(icon) ? R_VISIBLE : R_COLLAPSED);
    if (Rtexture_is_valid(icon)) Rimage_set_texture(id("watch.file.icon"), icon);
    Rlabel_set_text(id("watch.file"), path.c_str());
    Rlabel_set_text(id("watch.step"), step == 0 ? "Before the run" : (said(steps[step - 1])).c_str());
    const auto detail = step == 0 ? std::string() : steps[step - 1].tool.empty() ? std::string("found when the run ended") : steps[step - 1].tool;
    Rlabel_set_text(id("watch.detail"), step == 0 ? "" : (clock(steps[step - 1].at) + " · " + detail).c_str());
    Rwidget_set_tooltip(id("watch.detail"), step == 0 ? "" : steps[step - 1].detail.c_str());

    // The other files of this step, one click away.
    const auto files = id("watch.files");
    Rwidget_clear_children(files);
    const auto count = step == 0 ? size_t{0} : steps[step - 1].changes.size();
    Rwidget_set_visibility(files, count > 1 ? R_VISIBLE : R_COLLAPSED);
    if (count > 1) {
        for (size_t i = 0; i < std::min<size_t>(count, 8); ++i) {
            const auto& change = steps[step - 1].changes[i];
            const auto chip = Rwidget_add_child(files, controls::button(file_name(change.path).c_str(), controls::Button::Inline));
            Rbutton_set_style(chip, change.path == path ? R_BUTTON_DEFAULT : R_BUTTON_FLAT);
            Rwidget_set_tooltip(chip, change.path.c_str());
            Rwidget_set_user_handle(chip, reinterpret_cast<void*>(static_cast<std::uintptr_t>(i)));
            Rbutton_set_clicked_callback(chip, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
                app.encore_pending_.push_back([&app, at] {
                    const auto& steps = app.checkpoint_store_.steps(app.watch_checkpoint_);
                    if (app.watch_step_ == 0 || app.watch_step_ > steps.size() || at >= steps[app.watch_step_ - 1].changes.size()) return;
                    const auto path = steps[app.watch_step_ - 1].changes[at].path;
                    app.show_watch_step(app.watch_step_, path);
                });
            }, this);
        }
    }
    Rwidget_set_accessible_name(id("watch.timeline"), ("Timeline, step " + std::to_string(step) + " of " + std::to_string(steps.size())).c_str());
    Rwidget_invalidate(id("watch.timeline"));
    Rwindow_request_redraw(window_);
}

// Once a frame: the button that opens the pane, what its controls offer, and the playback.
void App::refresh_watch() {
    const bool running = !active_checkpoint_id_.empty() && lead_process_->running();
    if (watch_open() && (encore_.on || watch_thread_ != current_thread_id_)) close_watch();
    const auto shown = [&](const char* name, bool on) {
        if ((Rwidget_get_visibility(id(name)) == R_VISIBLE) != on) Rwidget_set_visibility(id(name), on ? R_VISIBLE : R_COLLAPSED);
    };
    // Offered once the run has changed code (before that there is nothing to watch).
    const auto changes = running ? checkpoint_store_.steps(active_checkpoint_id_).size() : 0;
    const bool offered = changes > 0 && !encore_.on && !watch_open();
    shown("watch.open.box", offered);
    if (offered) {
        const auto text = std::to_string(changes);
        if (send_paint_["watch.open"] != text) {
            send_paint_["watch.open"] = text;
            const auto tip = "See the code as it is written · " + text + (changes == 1 ? " change" : " changes");
            Rwidget_set_tooltip(id("watch.open"), tip.c_str());
            Rwidget_set_accessible_name(id("watch.open"), tip.c_str());
        }
    }
    if (!watch_open()) return;
    const auto count = checkpoint_store_.steps(watch_checkpoint_).size();
    const bool live = watch_checkpoint_ == active_checkpoint_id_ && running;
    if (watch_dragging_) {
        float x = 0.0f, y = 0.0f;
        Rwindow_get_mouse_position(window_, &x, &y);
        watch_dragging_ = Rwindow_is_mouse_button_down(window_, R_MOUSE_LEFT);
        if (watch_dragging_) go_to_watch_step(step_under(x));
    }
    if (!live && watch_live_) {
        // The run ended: the last step is there (what no tool accounted for), and the pane is its playback.
        watch_live_ = false;
        show_watch_step(count);
    }
    if (const std::string title = live && watch_live_ ? "Live" : live ? "Paused" : "Playback"; title != Rlabel_get_text(id("watch.title"))) Rlabel_set_text(id("watch.title"), title.c_str());
    shown("watch.dot", live && watch_live_);
    shown("watch.live", live && !watch_live_);
    shown("watch.review", !live && checkpoint_store_.find(watch_checkpoint_));
    shown("watch.play", count > 0 && !(live && watch_live_));
    shown("watch.continue", !live && !lead_process_->running() && watch_step_ < count && checkpoint_store_.find(watch_checkpoint_));
    if (live && watch_live_ && !Raccessibility_get_reduce_motion()) {
        const auto seconds = std::chrono::duration<float>(std::chrono::steady_clock::now().time_since_epoch()).count();
        Rwidget_set_opacity(id("watch.dot"), 0.65f + 0.35f * std::sin(seconds * 3.2f));
    }
    if (const char* word = watch_playing_ ? "Pause" : "Play"; send_paint_["watch.play"] != word) Rbutton_set_text(id("watch.play"), (send_paint_["watch.play"] = word).c_str());
    if (watch_playing_) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= watch_play_at_) {
            if (watch_step_ < count) show_watch_step(watch_step_ + 1);
            watch_play_at_ = now + kPlayStep;
            if (watch_step_ >= count) watch_playing_ = false;
        }
        Rwindow_request_redraw(window_);
    }
}

// The lines a step wrote light up and settle into the diff's own green.
void App::paint_watch_glow(Rid widget, RPainter* painter, float height) {
    if (watch_fresh_.empty() || Rwidget_get_visibility(id("watch.diff")) != R_VISIBLE) return;
    const double age = std::chrono::duration<double>(std::chrono::steady_clock::now() - watch_fresh_at_).count();
    if (age > kGlowSeconds || Raccessibility_get_reduce_motion()) return;
    const auto diff = id("watch.diff");
    const float left = 1.0f - static_cast<float>(age / kGlowSeconds);
    float c[4], wx, wy, ww, wh;
    Rwidget_get_color(Rwindow_get_content(window_), R_COLOR_SUCCESS, &c[0], &c[1], &c[2], &c[3]);
    Rwidget_get_rect(widget, &wx, &wy, &ww, &wh);
    for (int row = Rdiff_view_get_first_visible_row(diff); row >= 0 && row < Rdiff_view_get_row_count(diff); ++row) {
        float x, y, w, h;
        Rdiff_view_get_row_rect(diff, row, &x, &y, &w, &h);
        if (y - wy > height) break;
        int before = 0, line = 0;
        const auto kind = Rdiff_view_get_row(diff, row, &before, &line);
        if (kind == R_DIFF_ROW_NOTE || kind == R_DIFF_ROW_FOLD || kind == R_DIFF_ROW_REMOVED || line <= 0) continue;
        const bool fresh = std::any_of(watch_fresh_.begin(), watch_fresh_.end(), [&](const auto& range) { return line >= range.first && line < range.first + range.second; });
        if (!fresh) continue;
        Rdraw_rect(painter, x - wx, y - wy, w, h, 0.0f, c[0], c[1], c[2], 0.30f * left * left);
        Rdraw_rect(painter, x - wx, y - wy, 3.0f, h, 0.0f, c[0], c[1], c[2], left);
    }
    Rwindow_request_redraw(window_);
}

void App::paint_watch_timeline(Rid widget, RPainter* painter, float width, float height) {
    const auto& steps = checkpoint_store_.steps(watch_checkpoint_);
    const auto content = Rwindow_get_content(window_);
    float accent[4], line[4], ground[4];
    Rwidget_get_color(content, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    Rwidget_get_color(content, R_COLOR_CONTROL_BORDER, &line[0], &line[1], &line[2], &line[3]);
    Rwidget_get_color(content, R_COLOR_WINDOW, &ground[0], &ground[1], &ground[2], &ground[3]);
    const float y = height * 0.5f, span = width - 2.0f * kTimelinePad;
    const auto count = static_cast<float>(std::max<size_t>(1, steps.size()));
    const auto at = [&](size_t step) { return kTimelinePad + span * static_cast<float>(step) / count; };
    // The orbit line of the crew, laid flat: travelled in the accent, the rest waiting.
    const float here = Raccessibility_get_reduce_motion() ? (Rspring_set(&watch_head_, at(watch_step_)), at(watch_step_))
                                                          : Rdraw_spring(painter, &watch_head_, at(watch_step_), R_MOTION_SMOOTH);
    Rdraw_line(painter, kTimelinePad, y, kTimelinePad + span, y, 2.0f, line[0], line[1], line[2], line[3] * 0.6f);
    Rdraw_line(painter, kTimelinePad, y, here, y, 2.0f, accent[0], accent[1], accent[2], 0.9f);
    if (steps.size() <= 120) {
        for (size_t step = 0; step <= steps.size(); ++step) {
            const bool passed = at(step) <= here + 0.5f;
            const auto& c = passed ? accent : line;
            const float radius = steps.size() > 48 ? 2.5f : step == 0 ? 3.0f : 4.0f;
            Rdraw_circle(painter, at(step), y, radius, c[0], c[1], c[2], passed ? 1.0f : c[3]);
            if (!passed) Rdraw_circle(painter, at(step), y, radius - 1.5f, ground[0], ground[1], ground[2], 1.0f);
        }
    }
    const bool held = Rwidget_is_hovered(widget) || Rwidget_is_focused(widget) || watch_dragging_;
    Rdraw_circle(painter, here, y, held ? 9.0f : 8.0f, accent[0], accent[1], accent[2], 0.28f);
    Rdraw_circle(painter, here, y, 5.5f, accent[0], accent[1], accent[2], 1.0f);
}

size_t App::step_under(float x) const {
    float left, y, width, h;
    Rwidget_get_rect(id("watch.timeline"), &left, &y, &width, &h);
    const float share = std::clamp((x - left - kTimelinePad) / std::max(1.0f, width - 2.0f * kTimelinePad), 0.0f, 1.0f);
    return static_cast<size_t>(std::lround(share * static_cast<float>(checkpoint_store_.steps(watch_checkpoint_).size())));
}

void App::go_to_watch_step(size_t step) {
    const bool live = watch_checkpoint_ == active_checkpoint_id_ && lead_process_->running();
    watch_playing_ = false;
    watch_live_ = live && step >= checkpoint_store_.steps(watch_checkpoint_).size();
    if (step != watch_step_) show_watch_step(step);
}

int App::watch_timeline_event(Rid widget, const REvent* event) {
    const auto count = checkpoint_store_.steps(watch_checkpoint_).size();
    const auto go = [&](size_t step) { go_to_watch_step(step); };
    switch (event->type) {
    case R_EVENT_MOUSE_DOWN:
        if (event->button != R_MOUSE_LEFT || count == 0) return R_FALSE;
        watch_dragging_ = true;   // refresh_watch follows the pointer until the button is let go
        Rwidget_focus(widget);
        go(step_under(event->x));
        return R_TRUE;
    case R_EVENT_KEY_DOWN:
        if (event->key == R_KEY_LEFT && watch_step_ > 0) go(watch_step_ - 1);
        else if (event->key == R_KEY_RIGHT && watch_step_ < count) go(watch_step_ + 1);
        else if (event->key == R_KEY_HOME) go(0);
        else if (event->key == R_KEY_END) go(count);
        else if (event->key == R_KEY_SPACE) return watch_action("watch.play") ? R_TRUE : R_FALSE;
        else return R_FALSE;
        return R_TRUE;
    default:
        return R_FALSE;
    }
}

void App::continue_from_step() {
    const auto checkpoint = watch_checkpoint_;
    const auto step = watch_step_;
    const auto& steps = checkpoint_store_.steps(checkpoint);
    if (lead_process_->running()) return set_status("Finish the active run before going back");
    if (step >= steps.size() || !can_discard_code() || !flush_autosave()) return;
    const auto words = step == 0 ? std::string("as they were before the run") : "as they were after step " + std::to_string(step) + " (" + said(steps[step - 1]) + ")";
    const auto files = checkpoint_store_.step_files(checkpoint);
    try {
        // From one step to another: by way of where the run ended.
        if (!watch_back_.empty() && watch_back_from_ == checkpoint) checkpoint_store_.restore(std::exchange(watch_back_, {}));
        watch_back_ = checkpoint_store_.rewind(checkpoint, step);
        watch_back_from_ = checkpoint;
    } catch (const std::exception& error) {
        return set_status(error.what());
    }
    for (const auto& file : files) reload_after_review(file);
    refresh_checkpoint_history();
    // The lead is told where it stands: its own memory of the chat is of the later files.
    const auto composer = id("composer");
    const std::string draft = Rtext_editor_get_text(composer);
    if (draft.find_first_not_of(" \t\r\n") == std::string::npos || (draft.rfind("I put the files back ", 0) == 0 && draft.size() >= 11 && draft.compare(draft.size() - 11, 11, "From here: ") == 0)) {
        Rtext_editor_set_text(composer, ("I put the files back " + words + ". From here: ").c_str());
        const int line = std::max(0, Rtext_editor_get_line_count(composer) - 1);
        const char* text = Rtext_editor_get_line(composer, line);
        Rtext_editor_set_cursor(composer, line, text ? static_cast<int>(std::strlen(text)) : 0);
    }
    Rwidget_focus(composer);
    set_status("The files are " + words + " · undo", "watch.back");
}

bool App::watch_action(const std::string& name) {
    if (name == "watch.open") {
        watch_wanted_ = true;   // and from now on as soon as a run writes code
        save_profile();
        open_watch(active_checkpoint_id_, true);
    } else if (name == "watch.close") {
        if (watch_checkpoint_ == active_checkpoint_id_ && watch_wanted_) {
            watch_wanted_ = false;
            save_profile();
        }
        close_watch();
        Rwidget_focus(id("composer"));
    } else if (name == "watch.live") {
        watch_live_ = true;
        watch_playing_ = false;
        show_watch_step(checkpoint_store_.steps(watch_checkpoint_).size());
    } else if (name == "watch.play") {
        const auto count = checkpoint_store_.steps(watch_checkpoint_).size();
        if (count == 0) return true;
        watch_playing_ = !watch_playing_;
        if (watch_playing_ && watch_step_ >= count) show_watch_step(0);
        watch_play_at_ = std::chrono::steady_clock::now() + kPlayStep / 2;
    } else if (name == "watch.review") {
        run_close_checkpoint_id_ = watch_checkpoint_;
        Raction_fire("checkpoint.review", id("watch.review"));
    } else if (name == "watch.continue") {
        continue_from_step();
    } else if (name == "watch.back") {
        if (watch_back_.empty() || lead_process_->running()) return true;
        const auto back = std::exchange(watch_back_, {});
        const auto files = checkpoint_store_.step_files(back);
        try {
            checkpoint_store_.restore(back);
        } catch (const std::exception& error) {
            set_status(error.what());
            return true;
        }
        for (const auto& file : files) reload_after_review(file);
        refresh_checkpoint_history();
        if (std::string_view(Rtext_editor_get_text(id("composer"))).rfind("I put the files back ", 0) == 0) Rtext_editor_set_text(id("composer"), "");
        set_status("The files are as the run left them");
    } else return false;
    return true;
}

} // namespace stellar
