// Review: a task's files on the left, the diff of one on the right, and for each change what a
// reviewer does with it: keep it, undo it, or comment on it. Comments wait in a tray and go to the
// lead as one request, in the chat that did the task.
#include "app.hpp"
#include "controls.hpp"
#include "living_light.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace stellar {
namespace {

constexpr int kReviewTab = 4;

std::string one_line(std::string text) {
    for (auto& c : text) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    const auto from = text.find_first_not_of(' ');
    return from == std::string::npos ? std::string() : text.substr(from, text.find_last_not_of(' ') - from + 1);
}

std::string line_at(const std::string& text, int line) {
    size_t at = 0;
    for (int i = 1; i < line && at != std::string::npos; ++i) {
        at = text.find('\n', at);
        if (at != std::string::npos) ++at;
    }
    if (at == std::string::npos || at >= text.size()) return {};
    return text.substr(at, text.find('\n', at) - at);
}

std::vector<ChangeSpan> spans_of(Rid diff) {
    std::vector<ChangeSpan> spans;
    for (int i = 0; i < Rdiff_view_get_change_count(diff); ++i) {
        ChangeSpan span;
        if (Rdiff_view_get_change(diff, i, &span.left_line, &span.left_count, &span.right_line, &span.right_count)) spans.push_back(span);
    }
    return spans;
}

bool has(const std::vector<std::string>& list, const std::string& value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

Rid text_label(Rid parent, const std::string& text, float size, const char* kind) {
    const auto label = Rwidget_add_child(parent, Rlabel_create(text.c_str()));
    Rlabel_set_text_size(label, size);
    if (kind) Rwidget_set_class(label, kind);
    Rwidget_set_hit_testable(label, R_FALSE);
    Rslot_set_valign(label, R_VALIGN_CENTER);
    return label;
}

} // namespace

void App::setup_review() {
    const auto diff = id("review.diff");
    Rdiff_view_set_line_clicked_callback(diff, [](Rid, RDiffSide side, int line, int in_gutter, void* user) {
        auto& app = *static_cast<App*>(user);
        // The numbers are the handle for a comment; a click in the code only puts the reader there.
        if (in_gutter) return app.open_review_note(side == R_DIFF_LEFT, line);
        float x = 0.0f, y = 0.0f;
        Rwindow_get_mouse_position(app.window_, &x, &y);
        const int change = app.review_row_change(Rdiff_view_get_row_at(app.id("review.diff"), x, y));
        if (change >= 0) app.review_change_ = change;
    }, this);
    Rwidget_set_event_callback(diff, [](Rid, const REvent* event, void* user) -> int {
        return static_cast<App*>(user)->review_key(event) ? R_TRUE : R_FALSE;
    }, this);
    Rwidget_set_event_callback(id("review.note.text"), [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
        if (event->key == R_KEY_ESCAPE) { app.close_review_note(false); return R_TRUE; }
        if ((event->key == R_KEY_ENTER || event->key == R_KEY_KP_ENTER) && !(event->modifiers & R_MOD_SHIFT)) {
            app.close_review_note(true);
            return R_TRUE;
        }
        return R_FALSE;
    }, this);
    set_review_mode(review_split_);
}

// Added and removed lines stay readable code on a quiet tint of the theme's own success and danger,
// with the words that changed on a stronger one.
void App::style_diff(Rid diff) {
    const auto content = Rwindow_get_content(window_);
    const auto tint = [&](RColorRole from, RColorRole role, float strength) {
        float ground[4], colour[4];
        Rwidget_get_color(content, R_COLOR_INPUT, &ground[0], &ground[1], &ground[2], &ground[3]);
        Rwidget_get_color(content, from, &colour[0], &colour[1], &colour[2], &colour[3]);
        for (int i = 0; i < 3; ++i) colour[i] = ground[i] + (colour[i] - ground[i]) * strength;
        Rwidget_set_color(diff, role, colour[0], colour[1], colour[2], 1.0f);
    };
    tint(R_COLOR_SUCCESS, R_COLOR_DIFF_ADDED, 0.12f);
    tint(R_COLOR_SUCCESS, R_COLOR_DIFF_ADDED_WORD, 0.34f);
    tint(R_COLOR_DANGER, R_COLOR_DIFF_REMOVED, 0.12f);
    tint(R_COLOR_DANGER, R_COLOR_DIFF_REMOVED_WORD, 0.34f);
}

void App::set_review_mode(bool split) {
    review_split_ = split;
    for (const auto& [name, on] : {std::pair{"review.mode.split", split}, std::pair{"review.mode.unified", !split}}) {
        controls::set_segment(id(name), on);
    }
    // A file made or deleted has one side only.
    const bool both = !review_texts_.before.empty() && !review_texts_.after.empty();
    Rdiff_view_set_mode(id("review.diff"), split && both ? R_DIFF_VIEW_SPLIT : R_DIFF_VIEW_UNIFIED);
    review_rows_.clear();
    Rwindow_request_redraw(window_);
}

void App::open_review(const std::string& checkpoint_id) {
    close_review_note(false);
    review_keys_.clear();
    review_counts_.clear();
    review_bar_change_ = -1;
    const auto* checkpoint = checkpoint_store_.find(checkpoint_id);
    if (checkpoint) {
        // What each file changes, without showing it: the list says how much of it is reviewed.
        const auto counter = Rdiff_view_create();
        for (const auto& change : checkpoint->changes) {
            const auto texts = checkpoint_store_.texts(checkpoint_id, change.path);
            auto& keys = review_keys_[change.path];
            auto& [added, removed] = review_counts_[change.path];
            if (texts.binary) continue;
            Rdiff_view_set_texts(counter, texts.before.c_str(), texts.after.c_str());
            for (const auto& span : spans_of(counter)) {
                keys.push_back(CheckpointStore::change_key(change.path, texts, span));
                added += span.right_count;
                removed += span.left_count;
            }
        }
        Rwidget_destroy(counter);
    }
    const bool still = checkpoint && review_keys_.count(review_file_) > 0;
    show_review_file(still ? review_file_ : checkpoint && !checkpoint->changes.empty() ? checkpoint->changes.front().path : std::string(),
                     still ? std::max(0, review_change_) : 0);
    refresh_review_comments();
}

void App::show_review_file(const std::string& path, int change) {
    const auto diff = id("review.diff");
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    close_review_note(false);
    review_file_ = path;
    review_texts_ = {};
    review_changes_.clear();
    review_rows_.clear();
    review_change_ = -1;
    std::string message;
    if (!checkpoint) {
    } else if (checkpoint->changes.empty()) {
        message = checkpoint->status == "restored" ? "Every change of this task has been undone." : "This task changed no files. Its checks are under Checks.";
    } else {
        review_texts_ = checkpoint_store_.texts(checkpoint->id, path);
        if (review_texts_.binary) message = "This file is not text, so there is no diff to show. Undo everything puts it back.";
    }
    Rwidget_set_visibility(id("review.message"), message.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(diff, message.empty() ? R_VISIBLE : R_COLLAPSED);
    Rlabel_set_text(id("review.message.text"), message.c_str());
    Rlabel_set_text(id("review.file.path"), path.c_str());
    const auto icon = path.empty() ? R_INVALID_ID : file_type_icon(path, false);
    Rwidget_set_visibility(id("review.file.icon"), Rtexture_is_valid(icon) ? R_VISIBLE : R_COLLAPSED);
    if (Rtexture_is_valid(icon)) Rimage_set_texture(id("review.file.icon"), icon);
    for (const char* name : {"review.previous", "review.next", "checkpoint.open"}) Rwidget_set_enabled(id(name), message.empty() && checkpoint ? R_TRUE : R_FALSE);

    Rdiff_view_set_language(diff, path.empty() ? "None" : Rlanguage_for_file(path.c_str()));
    Rdiff_view_set_texts(diff, review_texts_.binary ? "" : review_texts_.before.c_str(), review_texts_.binary ? "" : review_texts_.after.c_str());
    if (checkpoint && !review_texts_.binary) {
        for (const auto& span : spans_of(diff)) {
            ReviewChange item;
            item.span = span;
            item.key = CheckpointStore::change_key(path, review_texts_, span);
            item.kept = has(checkpoint->kept, item.key);
            review_changes_.push_back(std::move(item));
        }
    }
    annotate_review();
    set_review_mode(review_split_);
    refresh_review_files();
    go_to_review_change(std::clamp(change, 0, std::max(0, static_cast<int>(review_changes_.size()) - 1)));
}

// Comments read in place, under their lines.
void App::annotate_review() {
    const auto diff = id("review.diff");
    Rdiff_view_clear_annotations(diff);
    if (const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_)) {
        for (const auto& comment : checkpoint->comments) {
            if (comment.path == review_file_) Rdiff_view_add_annotation(diff, comment.before ? R_DIFF_LEFT : R_DIFF_RIGHT, comment.line, one_line(comment.text).c_str());
        }
    }
    review_rows_.clear();
}

void App::refresh_review_files() {
    tree_dots_dirty_ = true;
    const auto list = id("review.files");
    Rwidget_clear_children(list);
    review_file_rows_.clear();
    refresh_keep_all();
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    if (!checkpoint) return;
    for (const auto& change : checkpoint->changes) {
        const std::filesystem::path path(change.path);
        const auto& keys = review_keys_[change.path];
        const bool done = !keys.empty() && std::all_of(keys.begin(), keys.end(), [&](const auto& key) { return has(checkpoint->kept, key); });
        const auto row = Rwidget_add_child(list, controls::list_row(window_, path.filename().string(), "", change.path == review_file_));
        if (change.path == review_file_) {
            Rbutton_set_style(row, R_BUTTON_DEFAULT);
            Rwidget_set_metric(row, R_METRIC_BORDER_WIDTH, 0.0f);
        }
        const auto line = Rwidget_get_child(row, 0);
        const auto name = Rwidget_get_child(line, 0);
        if (const auto texture = file_type_icon(path, false); Rtexture_is_valid(texture)) {
            const auto icon = Rwidget_create(R_WIDGET_IMAGE);
            Rimage_set_texture(icon, texture);
            Rwidget_set_size(icon, 16.0f, 16.0f);
            Rwidget_set_hit_testable(icon, R_FALSE);
            Rwidget_set_accessible_hidden(icon, R_TRUE);
            Rslot_set_valign(icon, R_VALIGN_CENTER);
            Rwidget_insert_child(line, icon, 0);
        }
        if (change.kind == CheckpointChangeKind::Deleted) Rwidget_set_class(name, "muted");
        const auto [added, removed] = review_counts_[change.path];
        if (added > 0) colour_label(text_label(line, "+" + std::to_string(added), 11, nullptr), R_COLOR_SUCCESS);
        if (removed > 0) colour_label(text_label(line, "−" + std::to_string(removed), 11, nullptr), R_COLOR_DANGER);
        const auto comments = std::count_if(checkpoint->comments.begin(), checkpoint->comments.end(), [&](const auto& comment) { return comment.path == change.path; });
        if (comments > 0) colour_label(text_label(line, "● " + std::to_string(comments), 11, nullptr), R_COLOR_WARNING);
        if (done) colour_label(text_label(line, "✓", 12, nullptr), R_COLOR_ACCENT);
        const char* kind = change.kind == CheckpointChangeKind::Added ? "added" : change.kind == CheckpointChangeKind::Deleted ? "deleted" : "changed";
        Rwidget_set_tooltip(row, (change.path + " · " + kind + (done ? " · reviewed" : "")).c_str());
        Rwidget_set_accessible_name(row, (change.path + ", " + kind + ", " + std::to_string(added) + " added, " + std::to_string(removed) + " removed" + (done ? ", reviewed" : "")).c_str());
        Rwidget_set_user_handle(row, reinterpret_cast<void*>(static_cast<std::uintptr_t>(review_file_rows_.size())));
        review_file_rows_.push_back(change.path);
        Rbutton_set_clicked_callback(row, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            // The list is rebuilt by the choice: after this click, not under it.
            app.encore_pending_.push_back([&app, at] {
                if (at >= app.review_file_rows_.size()) return;
                app.show_review_file(std::string(app.review_file_rows_[at]));
                Rwidget_focus(app.id("review.diff"));
            });
        }, this);
    }
}

int App::review_row_change(int row) const {
    return row >= 0 && row < static_cast<int>(review_rows_.size()) ? review_rows_[static_cast<size_t>(row)] : -1;
}

void App::go_to_review_change(int change) {
    if (change < 0 || change >= static_cast<int>(review_changes_.size())) return;
    review_change_ = change;
    review_bar_change_ = change;
    Rdiff_view_go_to_change(id("review.diff"), change);
    Rwindow_request_redraw(window_);
}

// The next or the previous change, on through the other files.
void App::step_review(int delta) {
    const int next = review_change_ + delta;
    if (next >= 0 && next < static_cast<int>(review_changes_.size())) return go_to_review_change(next);
    const auto at = std::find(review_file_rows_.begin(), review_file_rows_.end(), review_file_);
    if (at == review_file_rows_.end()) return;
    if (delta > 0 && at + 1 != review_file_rows_.end()) show_review_file(std::string(*(at + 1)));
    else if (delta < 0 && at != review_file_rows_.begin()) show_review_file(std::string(*(at - 1)), 1 << 20);
    else set_status(delta > 0 ? "That was the last change" : "This is the first change");
}

void App::keep_review_change() {
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    const int change = review_bar_change_ >= 0 ? review_bar_change_ : review_change_;
    if (!checkpoint || change < 0 || change >= static_cast<int>(review_changes_.size())) return;
    auto& item = review_changes_[static_cast<size_t>(change)];
    auto kept = checkpoint->kept;
    item.kept = !item.kept;
    if (item.kept) kept.push_back(item.key);
    else kept.erase(std::remove(kept.begin(), kept.end(), item.key), kept.end());
    checkpoint_store_.set_kept(checkpoint->id, kept);
    refresh_review_files();
    if (!item.kept) return;
    // On to what is still to be looked at: here, then in the other files.
    review_change_ = change;
    for (int i = 1; i < static_cast<int>(review_changes_.size()); ++i) {
        const int at = (change + i) % static_cast<int>(review_changes_.size());
        if (!review_changes_[static_cast<size_t>(at)].kept) return go_to_review_change(at);
    }
    const auto here = std::find(review_file_rows_.begin(), review_file_rows_.end(), review_file_) - review_file_rows_.begin();
    const auto files = static_cast<std::ptrdiff_t>(review_file_rows_.size());
    for (std::ptrdiff_t i = 1; i < files; ++i) {
        const auto path = review_file_rows_[static_cast<size_t>((here + i) % files)];
        const auto& keys = review_keys_[path];
        const auto open = std::find_if(keys.begin(), keys.end(), [&](const auto& key) { return !has(kept, key); });
        if (open != keys.end()) return show_review_file(path, static_cast<int>(open - keys.begin()));
    }
    celebrate_review();
    set_status(checkpoint->comments.empty() ? "Every change is reviewed" : "Every change is reviewed · your comments are waiting to be sent");
}

void App::keep_everything() {
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    if (!checkpoint) return;
    const auto before = checkpoint->kept;
    auto kept = before;
    for (const auto& [path, keys] : review_keys_) for (const auto& key : keys) if (!has(kept, key)) kept.push_back(key);
    if (kept.size() == before.size()) return;
    const auto show = [this] {
        const auto* now = checkpoint_store_.find(selected_checkpoint_id_);
        if (now) for (auto& item : review_changes_) item.kept = has(now->kept, item.key);
        refresh_review_files();
        Rwindow_request_redraw(window_);
    };
    checkpoint_store_.set_kept(checkpoint->id, kept);
    show();
    celebrate_review();
    set_status("Every change is kept");
    offer_undo("Undo keep", [this, before, show, checkpoint_id = selected_checkpoint_id_] {
        if (!checkpoint_store_.find(checkpoint_id)) return;
        checkpoint_store_.set_kept(checkpoint_id, before);
        show();
        set_status("Back to what you had kept");
    });
}

// Keep everything is the main button until nothing is left to keep.
void App::refresh_keep_all() {
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    size_t open = 0, all = 0;
    if (checkpoint) for (const auto& [path, keys] : review_keys_) for (const auto& key : keys) { ++all; open += has(checkpoint->kept, key) ? 0 : 1; }
    const auto button = id("review.keep.all");
    Rwidget_set_visibility(button, all > 0 ? R_VISIBLE : R_COLLAPSED);
    Rbutton_set_text(button, open > 0 ? "Keep everything" : "Everything kept");
    Rwidget_set_enabled(button, open > 0 ? R_TRUE : R_FALSE);
}

// The file on disk changed under the editor and the lists that show it.
void App::reload_after_review(const std::string& path) {
    const auto file = workspace_.root() / path;
    if (!current_code_path_.empty() && current_code_path_ == file) {
        if (std::filesystem::is_regular_file(file)) {
            loading_code_ = true;
            Rtext_editor_set_text(id("code.editor"), read_file(file).c_str());
            loading_code_ = false;
        } else {
            current_code_path_.clear();
            current_code_modified_ = code_autosave_pending_ = false;
            Rtext_editor_set_text(id("code.editor"), "");
            show_code_editor(false);
        }
    }
    refresh_composer_index();
}

void App::undo_review_change() {
    if (lead_process_->running()) return set_status("Finish the active run before undoing its changes");
    const int change = review_bar_change_ >= 0 ? review_bar_change_ : review_change_;
    if (change < 0 || change >= static_cast<int>(review_changes_.size()) || !can_discard_code() || !flush_autosave()) return;
    const auto path = review_file_;
    const auto checkpoint = selected_checkpoint_id_;
    try {
        checkpoint_store_.undo_change(checkpoint, path, review_changes_[static_cast<size_t>(change)].span);
    } catch (const std::exception& error) {
        return set_status(error.what());
    }
    reload_after_review(path);
    review_change_ = change;
    open_checkpoint(checkpoint);
    Rwidget_focus(id("review.diff"));
    set_status("Change undone in " + path + " · put it back", "review.redo");
}

void App::redo_review_change() {
    const auto checkpoint = selected_checkpoint_id_;
    if (!checkpoint_store_.can_redo_change(checkpoint)) return set_status("Nothing to put back");
    bool done = false;
    try {
        done = flush_autosave() && checkpoint_store_.redo_change();
    } catch (const std::exception& error) {
        return set_status(error.what());
    }
    if (done) reload_after_review(review_file_);
    open_checkpoint(checkpoint);
    Rwidget_focus(id("review.diff"));
    set_status(done ? "The change is back" : "Cannot put it back: the file changed since");
}

void App::open_checkpoint_file() {
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    if (!checkpoint || review_file_.empty()) return;
    if (!std::filesystem::is_regular_file(workspace_.root() / review_file_)) {
        set_status("This file was deleted by the task · undo the change to have it back");
        return;
    }
    const bool at = review_change_ >= 0 && review_change_ < static_cast<int>(review_changes_.size());
    open_code_file(workspace_.root() / review_file_, at ? std::max(1, review_changes_[static_cast<size_t>(review_change_)].span.right_line) : 1);
}

// ---- Comments

void App::open_review_note(bool before, int line) {
    if (line <= 0) return;
    review_note_before_ = before;
    review_note_line_ = line;
    const auto code = one_line(line_at(before ? review_texts_.before : review_texts_.after, line));
    Rlabel_set_text(id("review.note.where"), ((before ? "old line " : "line ") + std::to_string(line) + (code.empty() ? "" : "  " + code)).c_str());
    Rtext_editor_set_text(id("review.note.text"), "");
    // Under the line, or over it when the view ends there.
    const auto diff = id("review.diff");
    float x, y, w, h, sx, sy, sw, sh;
    Rwidget_get_rect(id("review.stage"), &sx, &sy, &sw, &sh);
    for (int row = 0; row < Rdiff_view_get_row_count(diff); ++row) {
        int left = 0, right = 0;
        const auto kind = Rdiff_view_get_row(diff, row, &left, &right);
        if (kind == R_DIFF_ROW_NOTE || kind == R_DIFF_ROW_FOLD || (before ? left : right) != line) continue;
        Rdiff_view_get_row_rect(diff, row, &x, &y, &w, &h);
        constexpr float kHeight = 162.0f;
        const float below = y - sy + h + 4.0f;
        const float left_side = !before && Rdiff_view_get_mode(diff) == R_DIFF_VIEW_SPLIT ? w * 0.5f : 0.0f;
        Rslot_set_padding(id("review.note"), std::clamp(left_side + 48.0f, 8.0f, std::max(8.0f, sw - 452.0f)),
                          std::max(4.0f, below + kHeight <= sh ? below : y - sy - kHeight - 4.0f), 0.0f, 0.0f);
        break;
    }
    Rwidget_set_visibility(id("review.note"), R_VISIBLE);
    Rwidget_focus(id("review.note.text"));
}

void App::close_review_note(bool add) {
    const auto note = id("review.note");
    if (Rwidget_get_visibility(note) != R_VISIBLE) return;
    const std::string text = Rtext_editor_get_text(id("review.note.text"));
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    if (add && one_line(text).empty()) return set_status("Write what should change, or press Escape");
    Rwidget_set_visibility(note, R_COLLAPSED);
    if (add && checkpoint) {
        auto comments = checkpoint->comments;
        comments.push_back({review_file_, review_note_before_, review_note_line_,
                            one_line(line_at(review_note_before_ ? review_texts_.before : review_texts_.after, review_note_line_)), text});
        checkpoint_store_.set_comments(checkpoint->id, std::move(comments));
        annotate_review();
        refresh_review_files();
        refresh_review_comments();
    }
    if (active_view(id("center.tabs")) == kReviewTab) Rwidget_focus(id("review.diff"));
}

void App::refresh_review_comments() {
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    const size_t count = checkpoint ? checkpoint->comments.size() : 0;
    Rwidget_set_visibility(id("review.comments"), count > 0 ? R_VISIBLE : R_COLLAPSED);
    const auto rows = id("review.comments.rows");
    Rwidget_clear_children(rows);
    if (count == 0) return;
    Rlabel_set_text(id("review.comments.title"), (std::to_string(count) + (count == 1 ? " comment" : " comments")).c_str());
    Rwidget_set_size(id("review.comments.scroll"), -1.0f, std::min(170.0f, 34.0f * static_cast<float>(count)));
    for (size_t i = 0; i < count; ++i) {
        const auto& comment = checkpoint->comments[i];
        const auto holder = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_HBOX));
        const auto place = std::filesystem::path(comment.path).filename().string() + ":" + std::to_string(comment.line);
        const auto row = Rwidget_add_child(holder, controls::list_row(window_, one_line(comment.text), "", false));
        Rslot_set_fill(row, 1);
        Rwidget_set_tooltip(row, (place + " · " + one_line(comment.text)).c_str());
        Rwidget_set_user_handle(row, reinterpret_cast<void*>(static_cast<std::uintptr_t>(i)));
        Rbutton_set_clicked_callback(row, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            app.encore_pending_.push_back([&app, at] {
                const auto* checkpoint = app.checkpoint_store_.find(app.selected_checkpoint_id_);
                if (!checkpoint || at >= checkpoint->comments.size()) return;
                const auto comment = checkpoint->comments[at];
                if (comment.path != app.review_file_) app.show_review_file(comment.path);
                for (int row = 0; row < Rdiff_view_get_row_count(app.id("review.diff")); ++row) {
                    int left = 0, right = 0;
                    if (Rdiff_view_get_row(app.id("review.diff"), row, &left, &right) != R_DIFF_ROW_NOTE && (comment.before ? left : right) == comment.line) {
                        Rdiff_view_scroll_to_row(app.id("review.diff"), std::max(0, row - 4));
                        break;
                    }
                }
            });
        }, this);
        const auto remove = Rwidget_add_child(holder, controls::icon_button(icon_texture("close"), "Remove this comment", controls::Button::Glyph));
        Rslot_set_valign(remove, R_VALIGN_CENTER);
        const auto button = Rwidget_get_child(remove, 0);
        Rwidget_set_tooltip(button, "Remove this comment");
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(static_cast<std::uintptr_t>(i)));
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender)));
            app.encore_pending_.push_back([&app, at] {
                const auto* checkpoint = app.checkpoint_store_.find(app.selected_checkpoint_id_);
                if (!checkpoint || at >= checkpoint->comments.size()) return;
                auto comments = checkpoint->comments;
                comments.erase(comments.begin() + static_cast<std::ptrdiff_t>(at));
                app.checkpoint_store_.set_comments(checkpoint->id, std::move(comments));
                app.annotate_review();
                app.refresh_review_files();
                app.refresh_review_comments();
            });
        }, this);
    }
}

std::string App::review_thread(const std::string& checkpoint) const {
    const auto ran = [&](const std::vector<ThreadMessage>& messages) {
        return std::any_of(messages.begin(), messages.end(), [&](const auto& message) { return message.has_close && message.close.checkpoint_id == checkpoint; });
    };
    if (ran(thread_messages_)) return current_thread_id_;
    for (const auto& thread : thread_store_.threads()) {
        if (!thread.archived && (thread.last_run_close.checkpoint_id == checkpoint || ran(thread.messages))) return thread.id;
    }
    return {};
}

// Sends a request of Stellar's own in the chat on screen, and gives back what was being written there.
bool App::send_words(const std::string& prompt) {
    const auto composer = id("composer");
    const std::string draft = Rtext_editor_get_text(composer);
    set_active_view(id("center.tabs"), 0);
    Rtext_editor_set_text(composer, prompt.c_str());
    start_run();
    if (*Rtext_editor_get_text(composer) != '\0') return false;
    Rtext_editor_set_text(composer, draft.c_str());
    return true;
}

// "Fix it": the check that failed, its words, and the request to run it again.
void App::fix_failed_check(const std::string& checkpoint_id) {
    const auto* checkpoint = checkpoint_store_.find(checkpoint_id);
    if (!checkpoint) return;
    if (run_mode_ != RunMode::Build) return set_status("Switch the run setup to Build: the lead changes files to fix this");
    const auto proof = prove(checkpoint->checks);
    if (proof.failing < 0) return;
    const auto& check = checkpoint->checks[static_cast<size_t>(proof.failing)];
    auto output = check.output;
    if (output.size() > 3000) {
        output = output.substr(output.size() - 3000);
        output = "…" + output.substr(std::min(output.size(), output.find('\n')));
    }
    while (!output.empty() && (output.back() == '\n' || output.back() == ' ')) output.pop_back();
    const auto fence = output.find("```") == std::string::npos ? std::string("```") : std::string("````");
    if (const auto thread = review_thread(checkpoint_id); !thread.empty() && thread != current_thread_id_ && !switch_chat(thread)) return;
    send_words("This failed after your changes. Find the cause, fix it, and run it again.\n\n" + fence + "\n$ " + check.command + "\n" + output + "\n" + fence);
}

void App::send_review_comments() {
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    if (!checkpoint || checkpoint->comments.empty()) return set_status("Comment on a line first");
    if (run_mode_ != RunMode::Build) return set_status("Switch the run setup to Build: the lead changes files to answer comments");
    std::string prompt = checkpoint->comments.size() == 1 ? "Address this review comment on your changes" : "Address these review comments on your changes";
    prompt += ". Change only what " + std::string(checkpoint->comments.size() == 1 ? "it asks" : "they ask") + " for.\n";
    int number = 0;
    for (const auto& comment : checkpoint->comments) {
        const auto file = comment.path.find_first_of(" \t") == std::string::npos ? "@" + comment.path : "@\"" + comment.path + "\"";
        prompt += "\n" + std::to_string(++number) + ". " + file + (comment.before ? " old line " : " line ") + std::to_string(comment.line);
        if (!comment.code.empty() && comment.code.size() <= 160 && comment.code.find('`') == std::string::npos) prompt += " `" + comment.code + "`";
        prompt += ": " + one_line(comment.text);
    }
    const auto id_of_task = checkpoint->id;
    // Where the work was done, so the lead has it in mind.
    if (const auto thread = review_thread(id_of_task); !thread.empty() && thread != current_thread_id_ && !switch_chat(thread)) return;
    if (!send_words(prompt)) return;   // refused: the words stay in the composer, and the comments here
    checkpoint_store_.set_comments(id_of_task, {});
    annotate_review();
    refresh_review_files();
    refresh_review_comments();
}

// ---- The bar of a change, the keys, the actions

// Once a frame: the bar sits at the right end of the first row in view of the change under the
// pointer, or of the current one.
void App::refresh_review_bar() {
    const auto bar = id("review.change"), diff = id("review.diff"), stage = id("review.stage");
    const bool shown = Rwidget_get_visibility(bar) == R_VISIBLE;
    const auto hide = [&] { if (shown) Rwidget_set_visibility(bar, R_COLLAPSED); };
    if (active_view(id("center.tabs")) != kReviewTab || active_view(id("review.tabs")) != 0 || active_view(id("checkpoint.content.tabs")) != 0 ||
        review_changes_.empty() || Rwidget_get_visibility(diff) != R_VISIBLE || Rwidget_get_visibility(id("review.note")) == R_VISIBLE) return hide();

    const int rows = Rdiff_view_get_row_count(diff);
    if (static_cast<int>(review_rows_.size()) != rows) {
        // Which change each row belongs to; folds opened and notes added move them.
        review_rows_.assign(static_cast<size_t>(rows), -1);
        for (auto& change : review_changes_) change.row = -1;
        size_t at = 0;
        const auto inside = [](int line, int first, int count) { return line > 0 && count > 0 && line >= first && line < first + count; };
        for (int row = 0; row < rows; ++row) {
            int left = 0, right = 0;
            const auto kind = Rdiff_view_get_row(diff, row, &left, &right);
            if (kind == R_DIFF_ROW_NOTE) {
                if (row > 0) review_rows_[static_cast<size_t>(row)] = review_rows_[static_cast<size_t>(row - 1)];
                continue;
            }
            if (kind != R_DIFF_ROW_ADDED && kind != R_DIFF_ROW_REMOVED && kind != R_DIFF_ROW_CHANGED) continue;
            while (at < review_changes_.size()) {
                const auto& span = review_changes_[at].span;
                if ((kind != R_DIFF_ROW_ADDED && inside(left, span.left_line, span.left_count)) ||
                    (kind != R_DIFF_ROW_REMOVED && inside(right, span.right_line, span.right_count))) break;
                ++at;
            }
            if (at == review_changes_.size()) break;
            review_rows_[static_cast<size_t>(row)] = static_cast<int>(at);
            if (review_changes_[at].row < 0) review_changes_[at].row = row;
        }
    }

    float mx = 0.0f, my = 0.0f, bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f, sx, sy, sw, sh;
    Rwindow_get_mouse_position(window_, &mx, &my);
    Rwidget_get_rect(bar, &bx, &by, &bw, &bh);
    Rwidget_get_rect(stage, &sx, &sy, &sw, &sh);
    const bool on_bar = shown && mx >= bx - 6.0f && my >= by - 6.0f && mx < bx + bw + 6.0f && my < by + bh + 6.0f;
    if (!on_bar) {
        const int hovered = review_row_change(Rdiff_view_get_row_at(diff, mx, my));
        review_bar_change_ = hovered >= 0 ? hovered : review_change_;
    }
    if (review_bar_change_ < 0 || review_bar_change_ >= static_cast<int>(review_changes_.size())) return hide();
    const auto& change = review_changes_[static_cast<size_t>(review_bar_change_)];

    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    int row = change.row;
    while (review_row_change(row) == review_bar_change_ && !Rdiff_view_get_row_rect(diff, row, &x, &y, &w, &h)) ++row;
    if (review_row_change(row) != review_bar_change_) return hide();
    const float width = bw > 1.0f ? bw : 200.0f, height = bh > 1.0f ? bh : 34.0f;
    const float left = std::round(x - sx + w - width - 8.0f);
    const float top = std::round(std::clamp(y - sy + h * 0.5f - height * 0.5f, 4.0f, std::max(4.0f, sh - height - 4.0f)));
    if (!shown || std::abs(left - (bx - sx)) > 0.5f || std::abs(top - (by - sy)) > 0.5f) Rslot_set_padding(bar, left, top, 0.0f, 0.0f);
    if (!shown) Rwidget_set_visibility(bar, R_VISIBLE);
    const char* word = change.kept ? "✓ Kept" : "Keep";
    if (send_paint_["review.keep"] != word) {
        send_paint_["review.keep"] = word;
        Rbutton_set_text(id("review.keep"), word);
    }
    const auto position = review_change_ < 0 ? std::string() : "Change " + std::to_string(review_change_ + 1) + " of " + std::to_string(review_changes_.size());
    if (position != Rlabel_get_text(id("review.position"))) Rlabel_set_text(id("review.position"), position.c_str());
}

bool App::review_key(const REvent* event) {
    if (event->type != R_EVENT_KEY_DOWN || (event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER))) return false;
    switch (event->key) {
    case R_KEY_J: case R_KEY_N: step_review(1); return true;
    case R_KEY_K: case R_KEY_P: step_review(-1); return true;
    case R_KEY_Y:
        if (event->modifiers & R_MOD_SHIFT) { keep_everything(); return true; }
        review_bar_change_ = review_change_; keep_review_change(); return true;
    case R_KEY_U: review_bar_change_ = review_change_; undo_review_change(); return true;
    case R_KEY_C:
        // After this key's own text event, which would be the comment's first letter.
        review_bar_change_ = review_change_;
        encore_pending_.push_back([this] { review_action("review.comment"); });
        return true;
    case R_KEY_Z: redo_review_change(); return true;
    default: return false;
    }
}

bool App::review_action(const std::string& name) {
    if (name == "review.mode.split" || name == "review.mode.unified") {
        set_review_mode(name == "review.mode.split");
        go_to_review_change(std::max(0, review_change_));
        save_profile();
    } else if (name == "review.previous") step_review(-1);
    else if (name == "review.next") step_review(1);
    else if (name == "review.keep") keep_review_change();
    else if (name == "review.keep.all") keep_everything();
    else if (name == "review.undo") undo_review_change();
    else if (name == "review.redo") redo_review_change();
    else if (name == "review.comment") {
        const int change = review_bar_change_ >= 0 ? review_bar_change_ : review_change_;
        if (change < 0 || change >= static_cast<int>(review_changes_.size())) return true;
        const auto& span = review_changes_[static_cast<size_t>(change)].span;
        open_review_note(span.right_count == 0, span.right_count == 0 ? span.left_line : span.right_line);
    } else if (name == "review.note.cancel") close_review_note(false);
    else if (name == "review.note.add") close_review_note(true);
    else if (name == "review.comments.send") send_review_comments();
    else if (name == "review.comments.clear") {
        const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
        if (!checkpoint || checkpoint->comments.empty()) return true;
        const auto show = [this] {
            annotate_review();
            refresh_review_files();
            refresh_review_comments();
        };
        const auto dropped = checkpoint->comments;
        checkpoint_store_.set_comments(selected_checkpoint_id_, {});
        show();
        set_status("Comments discarded");
        offer_undo("Undo discard", [this, dropped, show, checkpoint_id = selected_checkpoint_id_] {
            const auto* now = checkpoint_store_.find(checkpoint_id);
            if (!now) return;
            auto all = dropped;   // any written since stay, after them
            all.insert(all.end(), now->comments.begin(), now->comments.end());
            checkpoint_store_.set_comments(checkpoint_id, all);
            show();
            set_status("Your comments are back");
        });
    } else return false;
    return true;
}

// ---- Proof: what the run's own builds and tests say, on its turn

std::string App::close_checkpoint(size_t index) const {
    return index < thread_messages_.size() ? thread_messages_[index].close.checkpoint_id
        : stored_run_close_ ? stored_run_close_->checkpoint_id : std::string{};
}

void App::add_proof(Rid turn, const ThreadRunClose& close, size_t index, bool latest, bool inert) {
    const auto* checkpoint = checkpoint_store_.find(close.checkpoint_id);
    if (!checkpoint) return;
    const auto proof = prove(checkpoint->checks);
    const bool unproven = !proof.any() && !close.files.empty();
    // Code nobody built is worth a word on the turn that just ended, not on every old one.
    if (!proof.any() && (!unproven || !latest || inert)) return;
    // One strip as wide as the card of changes under it: the verdicts, what is worth knowing beside
    // them, and at its end what to do about it. Only a failure tints the whole strip.
    const auto content = Rwindow_get_content(window_);
    float ground[4], edge[4], danger[4];
    Rwidget_get_color(content, R_COLOR_CONTROL, &ground[0], &ground[1], &ground[2], &ground[3]);
    Rwidget_get_color(content, R_COLOR_BORDER, &edge[0], &edge[1], &edge[2], &edge[3]);
    Rwidget_get_color(content, R_COLOR_DANGER, &danger[0], &danger[1], &danger[2], &danger[3]);
    const auto strip = Rwidget_add_child(turn, Rwidget_create(R_WIDGET_BORDER));
    if (proof.ok()) {
        Rborder_set_background(strip, ground[0], ground[1], ground[2], ground[3] * 0.45f);
        Rborder_set_outline(strip, 1, edge[0], edge[1], edge[2], edge[3]);
    } else {
        Rborder_set_background(strip, danger[0], danger[1], danger[2], 0.08f);
        Rborder_set_outline(strip, 1, danger[0], danger[1], danger[2], 0.30f);
    }
    Rborder_set_corner_radius(strip, 10, 10, 10, 10);
    Rborder_set_padding(strip, 12, 0, 5, 0);
    Rwidget_set_size(strip, -1.0f, 38.0f);
    const auto row = Rwidget_add_child(strip, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(row, 6);
    Rslot_set_valign(row, R_VALIGN_CENTER);
    Rwidget_set_accessible_name(row, "Checks of this run");
    const bool landing = latest && !inert && !rendering_thread_;
    float delay = 0.15f;
    const auto verdict = [&](const std::string& words, bool ok) {
        if (words.empty()) return static_cast<Rid>(R_INVALID_ID);
        const auto line = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(line, 8);
        Rslot_set_valign(line, R_VALIGN_CENTER);
        Rslot_set_padding(line, 0, 0, 10, 0);
        // The sign draws itself when the run lands, one after the other, as they were earned.
        const auto sign = Rwidget_add_child(line, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(sign, 16.0f, 16.0f);
        Rwidget_set_hit_testable(sign, R_FALSE);
        Rwidget_set_accessible_hidden(sign, R_TRUE);
        Rslot_set_valign(sign, R_VALIGN_CENTER);
        auto drawn = std::make_unique<ProofSign>();
        drawn->ok = ok;
        drawn->from = std::chrono::steady_clock::now() + std::chrono::milliseconds(landing ? static_cast<int>(delay * 1000.0f) : -10'000);
        delay += 0.22f;
        Rcustom_set_paint_callback(sign, [](Rid widget, RPainter* painter, float width, float height, void* user) {
            const auto& sign = *static_cast<ProofSign*>(user);
            float c[4];
            Rwidget_get_color(widget, sign.ok ? R_COLOR_SUCCESS : R_COLOR_DANGER, &c[0], &c[1], &c[2], &c[3]);
            const float t = Raccessibility_get_reduce_motion() ? 1.0f
                : std::clamp(std::chrono::duration<float>(std::chrono::steady_clock::now() - sign.from).count() / 0.45f, 0.0f, 1.0f);
            const float eased = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
            (sign.ok ? paint_check : paint_cross)(painter, width * 0.5f, height * 0.5f, 17.0f, eased, c, 1.0f);
            if (t < 1.0f) Rwindow_request_redraw(Rwidget_get_window(widget));
        }, drawn.get());
        proof_signs_.emplace_back(sign, std::move(drawn));
        text_label(line, words, 13, nullptr);
        return line;
    };
    std::erase_if(proof_signs_, [](const auto& sign) { return !Rwidget_is_valid(sign.first); });
    const auto build = verdict(build_words(proof), proof.build_ok);
    verdict(test_words(proof), proof.tests_ok);
    if (unproven) text_label(row, "Nothing was built or tested", 13, "muted");
    // The detail takes the room that is left, and gives it up first.
    const auto detail = text_label(row, proof_detail(proof), 12, "muted");
    Rlabel_set_ellipsis(detail, R_TRUE);
    Rslot_set_fill(detail, 1.0f);
    Rwidget_set_tooltip(detail, proof_detail(proof).c_str());
    if (inert) return;

    const auto handle = reinterpret_cast<void*>(static_cast<std::uintptr_t>(index));
    const auto act = [&](const char* words, const char* tooltip, controls::Button kind, void (*clicked)(Rid, void*)) {
        const auto button = Rwidget_add_child(row, controls::button(words, kind));
        Rwidget_set_size(button, -1.0f, 28.0f);   // every action of the strip is as tall as the next
        Rwidget_set_tooltip(button, tooltip);
        Rslot_set_valign(button, R_VALIGN_CENTER);
        Rwidget_set_user_handle(button, handle);
        Rbutton_set_clicked_callback(button, clicked, this);
        return button;
    };
    Rid output = R_INVALID_ID;
    if (unproven) {
        act("Build and test it", "Ask the lead to build the project and run its tests", controls::Button::Secondary, [](Rid, void* user) {
            auto& app = *static_cast<App*>(user);
            app.encore_pending_.push_back([&app] {
                if (app.run_mode_ != RunMode::Build) return app.set_status("Switch the run setup to Build first");
                app.send_words("Build the project and run its tests to check your changes. If something fails, fix it and run it again.");
            });
        });
    } else {
        output = act("See output", "Open the checks and what they printed, in Review", controls::Button::Secondary, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto checkpoint = app.close_checkpoint(static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
            app.encore_pending_.push_back([&app, checkpoint] {
                const auto* found = app.checkpoint_store_.find(checkpoint);
                if (!found) return;
                app.run_close_checkpoint_id_ = checkpoint;
                Raction_fire("checkpoint.review", app.id("review.diff"));
                const auto failing = prove(found->checks).failing;
                app.open_verification(failing >= 0 ? failing : static_cast<int>(found->checks.size()) - 1);
            });
        });
    }
    if (!proof.ok() && latest) {
        act("Fix it", "Send the failure to the lead, to fix and run again", controls::Button::Primary, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto checkpoint = app.close_checkpoint(static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
            app.encore_pending_.push_back([&app, checkpoint] { app.fix_failed_check(checkpoint); });
        });
    }
    // In a narrow chat a build that passed goes first, then See output: Fix it always fits.
    std::vector<std::vector<Rid>> levels;
    if (proof.tested && proof.build_ok && Rwidget_is_valid(build)) levels.push_back({build});
    if (!proof.ok() && latest) levels.push_back({output});
    if (!levels.empty()) fit_row(row, std::move(levels));
}

} // namespace stellar
