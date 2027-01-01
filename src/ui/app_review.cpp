// Review: a task's files on the left, the diff of one on the right, and for each change what a
// reviewer does with it: keep it, undo it, or comment on it. Comments wait in a tray and go to the
// lead as one request, in the chat that did the task.
#include "app.hpp"
#include "controls.hpp"
#include "living_light.hpp"
#include "review.hpp"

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
// An addition longer than this is read and decided a part at a time (cut at its blank lines).
constexpr int kReviewSplit = 24;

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

// A run's action, as the answer's own are: its sign in the accent and its word, flat, the soft
// fill only under the pointer. `icon` is a file in ui/icons, or "#terminal" (drawn here).
Rid App::run_action(Rid parent, const char* icon, const char* words, const char* tooltip, float height) {
    const auto button = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_BUTTON));
    Rbutton_set_text(button, "");
    Rwidget_set_class(button, "header-action");
    Rwidget_set_size(button, -1.0f, height);
    Rwidget_set_metric(button, R_METRIC_PADDING_X, 9.0f);
    Rwidget_set_tooltip(button, tooltip);
    Rwidget_set_accessible_name(button, words);
    Rslot_set_valign(button, R_VALIGN_CENTER);
    const auto row = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
    Rwidget_set_hit_testable(row, R_FALSE);
    Rpanel_set_spacing(row, 7.0f);
    Rslot_set_valign(row, R_VALIGN_CENTER);
    Rid texture = R_INVALID_ID;
    if (std::string(icon) == "#terminal") {
        if (const auto found = icon_textures_.find(icon); found != icon_textures_.end()) texture = found->second;
        else {
            static const char svg[] = R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#FFFFFF" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><rect x="3" y="4.5" width="18" height="15" rx="3"/><path d="M7.2 9.6l2.8 2.4-2.8 2.4"/><path d="M12.4 14.6h4.4"/></svg>)";
            texture = icon_textures_[icon] = Rtexture_create_from_svg(svg, sizeof(svg) - 1, 2.0f);
        }
    } else texture = icon_texture(icon);
    const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(sign, 15.0f, 15.0f);
    Rimage_set_texture(sign, texture);
    Rimage_set_tint_role(sign, R_COLOR_ACCENT, 1.0f);
    Rwidget_set_hit_testable(sign, R_FALSE);
    Rslot_set_valign(sign, R_VALIGN_CENTER);
    text_label(row, words, 13, nullptr);
    return button;
}

void App::setup_review() {
    const auto diff = id("review.diff");
    Rdiff_view_set_split_changes(diff, kReviewSplit);
    Rdiff_view_set_line_clicked_callback(diff, [](Rid, RDiffSide side, int line, int in_gutter, void* user) {
        auto& app = *static_cast<App*>(user);
        // The numbers are the handle for a comment; a click in the code only puts the reader there.
        if (in_gutter) return app.open_review_note(side == R_DIFF_LEFT, line);
        float x = 0.0f, y = 0.0f;
        Rwindow_get_mouse_position(app.window_, &x, &y);
        const int change = app.review_row_change(Rdiff_view_get_row_at(app.id("review.diff"), x, y));
        if (change >= 0) app.review_change_ = change;
        // A comment is being written: the words go on there.
        if (Rwidget_get_visibility(app.id("review.note")) == R_VISIBLE) app.encore_pending_.push_back([&app] { Rwidget_focus(app.id("review.note.text")); });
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
    fit_row(id("review.file.row"), {{id("review.position")}, {id("checkpoint.open")}});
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
    // (a file made or deleted has one side only; so has one that lines were only added to: its left
    // half would be the same lines again and nothing facing the new ones)
    const auto counts = review_counts_.find(review_file_);
    const bool both = !review_texts_.before.empty() && !review_texts_.after.empty() && (counts == review_counts_.end() || counts->second.second > 0);
    Rdiff_view_set_mode(id("review.diff"), split && both ? R_DIFF_VIEW_SPLIT : R_DIFF_VIEW_UNIFIED);
    Rwidget_set_enabled(id("review.mode.split"), both || review_file_.empty() ? R_TRUE : R_FALSE);
    // (a choice of one is no choice: the two buttons leave the row)
    Rwidget_set_visibility(id("review.mode"), both ? R_VISIBLE : R_COLLAPSED);   // (nor with no file at all)
    if (!both && !review_file_.empty()) {
        controls::set_segment(id("review.mode.split"), false);
        controls::set_segment(id("review.mode.unified"), true);
    }
    review_rows_.clear();
    Rwindow_request_redraw(window_);
}

// Until the person chooses, side by side is shown where the changed lines fit in half the room, and
// one column where more than one in five would be cut.
void App::pick_review_mode() {
    const auto diff = id("review.diff");
    float width = 0.0f;
    Rwidget_get_rect(diff, nullptr, nullptr, &width, nullptr);
    if (review_narrow_ || !review_view_.empty() || width < 8.0f || std::abs(width - review_fit_width_) < 1.0f || review_texts_.before.empty() || review_texts_.after.empty()) return;
    review_fit_width_ = width;
    // (measured whole: wrapped, every line fits)
    Rdiff_view_set_wrap(diff, R_FALSE);
    Rdiff_view_set_mode(diff, R_DIFF_VIEW_SPLIT);
    int lines = 0, cut = 0;
    for (int row = 0; row < Rdiff_view_get_row_count(diff); ++row) {
        const auto kind = Rdiff_view_get_row(diff, row, nullptr, nullptr);
        if (kind != R_DIFF_ROW_ADDED && kind != R_DIFF_ROW_REMOVED && kind != R_DIFF_ROW_CHANGED) continue;
        for (const auto side : {R_DIFF_LEFT, R_DIFF_RIGHT}) {
            float text = 0.0f, room = 0.0f;
            if (!Rdiff_view_get_row_text_span(diff, row, side, nullptr, &text, &room)) continue;
            ++lines;
            cut += text > room ? 1 : 0;
        }
    }
    Rdiff_view_set_wrap(diff, R_TRUE);
    set_review_mode(cut * 5 <= lines);
    if (review_change_ >= 0) Rdiff_view_go_to_change(diff, review_change_);
}

void App::open_review(const std::string& checkpoint_id) {
    close_review_note(false);
    review_keys_.clear();
    review_counts_.clear();
    review_bar_change_ = -1;
    review_commit_dirty_ = true;
    const auto* checkpoint = checkpoint_store_.find(checkpoint_id);
    const bool same = review_checkpoint_ == checkpoint_id;
    review_checkpoint_ = checkpoint ? checkpoint_id : std::string();
    review_messages_ = 0;
    review_answer_ = checkpoint ? review_answer(checkpoint_id) : std::string();
    if (checkpoint) {
        // What each file changes, without showing it: the list says how much of it is reviewed.
        const auto counter = Rdiff_view_create();
        Rdiff_view_set_split_changes(counter, kReviewSplit);   // (the parts the diff on screen is read in)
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
    // Where the reader was; in a task just opened, the first change nobody has decided on.
    std::string file = same && checkpoint && review_keys_.count(review_file_) ? review_file_ : std::string();
    int at = std::max(0, review_change_);
    if (file.empty() && checkpoint && !checkpoint->changes.empty()) {
        const auto files = review_order(checkpoint->changes);
        file = files.front().path;
        at = 0;
        for (const auto& change : files) {
            const auto& keys = review_keys_[change.path];
            const auto open = std::find_if(keys.begin(), keys.end(), [&](const auto& key) { return !has(checkpoint->kept, key); });
            if (open == keys.end()) continue;
            file = change.path;
            at = static_cast<int>(open - keys.begin());
            break;
        }
    }
    show_review_file(file, at);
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
    std::string message, title;
    bool ran = false;
    if (!checkpoint) {
    } else if (checkpoint->changes.empty()) {
        const bool undone = checkpoint->status == "restored";
        ran = !undone && !check_rows_.empty();
        title = undone ? "Everything was undone" : "No files changed";
        message = undone ? "Every change of this task has been put back as it was."
            : ran ? "This task changed no files. What it built and tested is under Checks." : "This task changed no files and ran no build or test.";
    } else {
        review_texts_ = checkpoint_store_.texts(checkpoint->id, path);
        if (review_texts_.binary) { title = "No diff for this file"; message = "This file is not text, so there is no diff to show. Undo everything puts it back."; }
    }
    Rlabel_set_text(id("review.message.title"), title.c_str());
    Rwidget_set_visibility(id("review.message.checks"), ran ? R_VISIBLE : R_COLLAPSED);
    // With no file there is nothing to step through, to lay out in two ways or to open: those leave too.
    const bool files = checkpoint && !checkpoint->changes.empty();
    for (const char* name : {"review.previous.box", "review.next.box", "checkpoint.open", "review.position", "review.keys"})
        Rwidget_set_visibility(id(name), files ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("review.mode"), files && !review_narrow_ ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("review.message"), message.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(diff, message.empty() ? R_VISIBLE : R_COLLAPSED);
    Rlabel_set_text(id("review.message.text"), message.c_str());
    Rlabel_set_text(id("review.file.path"), (review_narrow_ ? std::filesystem::path(path).filename().string() : path).c_str());
    Rwidget_set_tooltip(id("review.file.path"), path.c_str());
    const auto icon = path.empty() ? R_INVALID_ID : file_type_icon(path, false);
    Rwidget_set_visibility(id("review.file.icon"), Rtexture_is_valid(icon) ? R_VISIBLE : R_COLLAPSED);
    if (Rtexture_is_valid(icon)) Rimage_set_texture(id("review.file.icon"), icon);
    for (const char* name : {"review.previous", "review.next"}) Rwidget_set_enabled(id(name), message.empty() && checkpoint ? R_TRUE : R_FALSE);
    const bool there = checkpoint && !path.empty() && std::filesystem::is_regular_file(workspace_.root() / path);
    Rwidget_set_enabled(id("checkpoint.open"), there ? R_TRUE : R_FALSE);
    Rwidget_set_tooltip(id("checkpoint.open"), there ? "Open this file in Files, at the change" : "This file is not in the workspace: undo the change to have it back");
    show_review_reason();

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
    settle_review_changes();
    set_review_mode(review_split_);
    review_fit_width_ = -1.0f;
    pick_review_mode();
    refresh_review_files();
    go_to_review_change(std::clamp(change, 0, std::max(0, static_cast<int>(review_changes_.size()) - 1)));
}

// Why the lead changed the file on screen, in its own words. (A run that just ended closes its turn in
// the chat after its changes are ready here: the answer is looked for until there is one.)
void App::show_review_reason() {
    if (review_answer_.empty() && !review_checkpoint_.empty()) review_answer_ = review_answer(review_checkpoint_);
    const auto reason = review_reason(review_answer_, review_file_);
    Rwidget_set_visibility(id("review.reason"), reason.empty() ? R_COLLAPSED : R_VISIBLE);
    Rlabel_set_text(id("review.reason"), ("The lead: " + reason).c_str());
    Rwidget_set_tooltip(id("review.reason"), reason.c_str());
}

// What is decided rests: its lines fade back, with a tick on the first.
void App::settle_review_changes() {
    for (size_t i = 0; i < review_changes_.size(); ++i) Rdiff_view_set_change_settled(id("review.diff"), static_cast<int>(i), review_changes_[i].kept ? R_TRUE : R_FALSE);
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
    const auto files = review_order(checkpoint->changes);
    // Several kinds in a long list are named; a short one explains itself.
    const bool grouped = files.size() > 5 && review_group(files.front()) != review_group(files.back());
    int group = -1;
    for (const auto& change : files) {
        if (const int kind = static_cast<int>(review_group(change)); grouped && kind != group) {
            const auto caption = text_label(list, review_group_name(review_group(change)), 12, "muted");
            Rslot_set_padding(caption, 8, group < 0 ? 0 : 8, 0, 2);
            group = kind;
        }
        const std::filesystem::path path(change.path);
        const auto& keys = review_keys_[change.path];
        const auto kept = static_cast<size_t>(std::count_if(keys.begin(), keys.end(), [&](const auto& key) { return has(checkpoint->kept, key); }));
        const bool done = !keys.empty() && kept == keys.size();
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
        // A name of usual length is whole, and the folder takes what is left; a long one takes it all.
        const bool whole = path.filename().string().size() <= (review_narrow_ ? 14 : 24);
        Rlabel_set_ellipsis(name, whole ? R_FALSE : R_TRUE);
        if (whole) Rslot_set_auto(name);
        if (whole) {
            const auto folder = text_label(line, path.parent_path().generic_string(), 12, "muted");
            Rlabel_set_ellipsis(folder, R_TRUE);
            Rslot_set_fill(folder, 1);
        }
        const auto [added, removed] = review_counts_[change.path];
        // What it changes until the reading begins; then how far the reading is.
        if (kept == 0) {
            if (change.kind == CheckpointChangeKind::Added) text_label(line, "new", 12, "muted");
            if (added > 0 && change.kind != CheckpointChangeKind::Deleted) colour_label(text_label(line, "+" + std::to_string(added), 12, nullptr), R_COLOR_SUCCESS);
            if (removed > 0) colour_label(text_label(line, "−" + std::to_string(removed), 12, nullptr), R_COLOR_DANGER);
        } else if (!done) text_label(line, std::to_string(kept) + " of " + std::to_string(keys.size()), 12, "muted");
        const auto comments = std::count_if(checkpoint->comments.begin(), checkpoint->comments.end(), [&](const auto& comment) { return comment.path == change.path; });
        if (comments > 0) colour_label(text_label(line, "● " + std::to_string(comments), 12, nullptr), R_COLOR_WARNING);
        if (done) colour_label(text_label(line, "✓", 12, nullptr), R_COLOR_ACCENT);
        const char* kind = change.kind == CheckpointChangeKind::Added ? "added" : change.kind == CheckpointChangeKind::Deleted ? "deleted" : "changed";
        Rwidget_set_tooltip(row, (change.path + " · " + kind + " · +" + std::to_string(added) + " −" + std::to_string(removed) + (done ? " · reviewed" : "")).c_str());
        Rwidget_set_accessible_name(row, (change.path + ", " + kind + ", " + std::to_string(added) + " added, " + std::to_string(removed) + " removed, " + std::to_string(kept) + " of " + std::to_string(keys.size()) + " reviewed").c_str());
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

// Nothing is left to decide on a task whose changes are gone from the files.
bool App::review_undone() const {
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    return checkpoint && checkpoint->status == "restored";
}

void App::keep_review_change() {
    if (review_undone()) return set_status("This task was undone");
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    const int change = review_bar_change_ >= 0 ? review_bar_change_ : review_change_;
    if (!checkpoint || change < 0 || change >= static_cast<int>(review_changes_.size())) return;
    auto& item = review_changes_[static_cast<size_t>(change)];
    auto kept = checkpoint->kept;
    item.kept = !item.kept;
    if (item.kept) kept.push_back(item.key);
    else kept.erase(std::remove(kept.begin(), kept.end(), item.key), kept.end());
    checkpoint_store_.set_kept(checkpoint->id, kept);
    settle_review_changes();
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
    const bool failing = prove(checkpoint->checks).failing >= 0;
    set_status(std::string("Every change is reviewed") + (failing ? " · a check still fails" : "") + (checkpoint->comments.empty() ? "" : " · your comments are waiting to be sent"));
}

void App::keep_everything() {
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    if (!checkpoint || review_undone()) return;
    const auto before = checkpoint->kept;
    auto kept = before;
    for (const auto& [path, keys] : review_keys_) for (const auto& key : keys) if (!has(kept, key)) kept.push_back(key);
    if (kept.size() == before.size()) return;
    const auto show = [this] {
        const auto* now = checkpoint_store_.find(selected_checkpoint_id_);
        if (now) for (auto& item : review_changes_) item.kept = has(now->kept, item.key);
        settle_review_changes();
        refresh_review_files();
        Rwindow_request_redraw(window_);
    };
    checkpoint_store_.set_kept(checkpoint->id, kept);
    show();
    celebrate_review();
    set_status(prove(checkpoint->checks).failing >= 0 ? "Every change is kept · a check still fails" : "Every change is kept");
    offer_undo("Undo keep", [this, before, show, checkpoint_id = selected_checkpoint_id_] {
        if (!checkpoint_store_.find(checkpoint_id)) return;
        checkpoint_store_.set_kept(checkpoint_id, before);
        show();
        set_status("Back to what you had kept");
    });
}

// How much is left to decide. What the buttons say of it is the head's (refresh_review_head).
void App::refresh_keep_all() {
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    review_left_ = review_all_ = 0;
    if (checkpoint) for (const auto& [path, keys] : review_keys_) for (const auto& key : keys) { ++review_all_; review_left_ += has(checkpoint->kept, key) ? 0 : 1; }
    if (review_left_ == 0) review_commit_dirty_ = true;
}

// Once a frame: the line of the page and the line of the task. A check that fails is said first, in
// its colour, and Fix it takes the place of the main button; with everything decided the main button
// is the commit.
void App::refresh_review_head() {
    if (active_view(id("center.tabs")) != kReviewTab) return;
    const int page = active_view(id("review.tabs")), part = active_view(id("checkpoint.content.tabs"));
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    if (active_view(id("review.list")) != part) set_active_view(id("review.list"), part);
    if (active_view(id("review.top.tabs")) != part) set_active_view(id("review.top.tabs"), part);
    // One file and no comment waiting: a list of one row says nothing the line over the diff does not, so the
    // diff takes its width. Checks always have their list.
    // A task that ran no check has no list either.
    const bool alone = checkpoint && (part == 0 ? checkpoint->changes.size() <= 1 && Rwidget_get_visibility(id("review.comments")) != R_VISIBLE : check_rows_.empty());
    if ((Rwidget_get_visibility(id("review.side")) != R_VISIBLE) != alone) {
        Rwidget_set_visibility(id("review.side"), alone ? R_COLLAPSED : R_VISIBLE);
        review_rows_.clear();   // (the diff has another width: its lines wrap elsewhere)
    }
    // (the page's sentence is for a page with nothing open yet: with a task or a proposal to read it would
    // only push them down, and the tabs would jump between the two)
    const bool bare = !checkpoint && !(proposal_ && proposal_->edits.size() + proposal_->graph.size() > 0);
    if (const auto subtitle = id("review.subtitle"); (Rwidget_get_visibility(subtitle) == R_VISIBLE) != bare)
        Rwidget_set_visibility(subtitle, bare ? R_VISIBLE : R_COLLAPSED);
    float room = 0.0f;
    Rwidget_get_rect(id("checkpoint.body"), nullptr, nullptr, &room, nullptr);
    const float side = room > 8.0f && room < 860.0f ? 232.0f : 300.0f;
    float now = 0.0f;
    Rwidget_get_rect(id("review.side"), nullptr, nullptr, &now, nullptr);
    if (std::abs(now - side) > 0.5f) Rwidget_set_size(id("review.side"), side, -1.0f);
    // (Changes or Checks stands over the list; with no list it takes only its own width)
    float part_room = 0.0f, part_own = 0.0f;
    Rwidget_get_rect(id("review.part.box"), nullptr, nullptr, &part_room, nullptr);
    Rwidget_get_rect(id("review.part"), nullptr, nullptr, &part_own, nullptr);
    if (const float want = alone ? part_own : side; want > 8.0f && std::abs(part_room - want) > 0.5f) Rwidget_set_size(id("review.part.box"), want, -1.0f);
    if (const bool narrow = side < 300.0f; room > 8.0f && narrow != review_narrow_) {
        review_narrow_ = narrow;
        refresh_review_files();
        // No half of this room holds a line of code: one column, and its name in place of the choice.
        Rwidget_set_visibility(id("review.mode"), narrow || !checkpoint || checkpoint->changes.empty() ? R_COLLAPSED : R_VISIBLE);
        Rlabel_set_text(id("review.file.path"), (narrow ? std::filesystem::path(review_file_).filename().string() : review_file_).c_str());
        set_review_mode(!narrow && review_view_ != "unified");
        review_fit_width_ = -1.0f;
    }
    if (page == 0 && part == 0) pick_review_mode();

    // The turn of a run that ends while its review is on screen closes after it: its answer and its
    // chat are known when the chat has grown.
    if (checkpoint && review_answer_.empty() && review_messages_ != thread_messages_.size()) {
        review_messages_ = thread_messages_.size();
        show_review_reason();
        review_head_.clear();
    }

    const size_t knowledge = proposal_ ? proposal_->edits.size() + proposal_->graph.size() : 0;
    const auto proof = checkpoint ? prove(checkpoint->checks) : Proof{};
    const auto failed = checkpoint ? std::count_if(checkpoint->checks.begin(), checkpoint->checks.end(), [](const auto& check) { return check.status == VerificationStatus::Failed; }) : 0;
    const bool undone = checkpoint && checkpoint->status == "restored", failing = proof.failing >= 0 && !undone;
    const bool decided = checkpoint && review_all_ > 0 && review_left_ == 0 && !undone;
    if (decided && review_commit_dirty_) {
        review_commit_dirty_ = false;
        std::vector<std::string> paths;
        for (const auto& change : checkpoint->changes) paths.push_back(change.path);
        review_uncommitted_ = uncommitted(workspace_.root(), paths);
    }
    const bool commit = decided && !review_uncommitted_.empty();

    std::string verdict, summary;
    bool unproven = false;
    if (checkpoint) {
        if (failing) {
            verdict = !proof.build_ok ? build_words(proof) : !proof.tests_ok ? test_words(proof) : std::string("A check failed");
            verdict = "✕ " + verdict;
        } else if (proof.any() && !undone) {
            const auto built = build_words(proof), tested = test_words(proof);
            verdict = "✓ " + built + (built.empty() || tested.empty() ? "" : " · ") + tested;
        }
        const auto add = [&](const std::string& words) { if (!words.empty()) summary += (summary.empty() ? "" : " · ") + words; };
        if (undone) add("Undone: the files are as they were before it");
        else if (verdict.empty() && (!project_store_.known() || project_store_.builds()) && review_needs_proof(checkpoint->changes)) unproven = true;
        if (undone) {}
        else if (review_all_ > 0) add(review_left_ == 0 ? "all " + std::to_string(review_all_) + (review_all_ == 1 ? " change" : " changes") + " reviewed"
                                                        : std::to_string(review_left_) + (review_left_ == 1 ? " change" : " changes") + " to decide");
        add(checkpoint->changes.empty() ? std::string("no files changed") : std::to_string(checkpoint->changes.size()) + (checkpoint->changes.size() == 1 ? " file" : " files"));
        if (checkpoint->status == "partially-restored") add("partly undone");
        else if (checkpoint->status == "stopped") add("the run was stopped");
        else if (checkpoint->status == "error" || checkpoint->status == "start-error") add("the run ended with an error");
        if (checkpoint->partial) add("some large files were left out");
        add(time_ago(checkpoint->finished_at > 0 ? checkpoint->finished_at : checkpoint->created_at));
    }
    const auto state = std::to_string(page) + std::to_string(part) + "|" + std::to_string(knowledge) + "|" + std::to_string(review_left_) + "/" + std::to_string(review_all_) + "|" +
        std::to_string(failed) + (failing ? "f" : "") + (undone ? "u" : "") + (commit ? "c" : "") + (verification_rerun_running_ ? "r" : "") + (unproven ? "n" : "") + "|" + verdict + "|" + summary + "|" + selected_checkpoint_id_ +
        "|" + std::to_string(profile_store_.data.theme);
    if (state == review_head_) return;
    review_head_ = state;

    const auto segment = [&](const char* name, bool chosen, const std::string& words) {
        controls::set_segment(id(name), chosen);
        Rbutton_set_text(id(name), words.c_str());
    };
    // the page's two tabs say what is left to decide in each
    set_tab_title("review.tabs", 0, (checkpoint && review_left_ > 0 && !undone ? "Code changes · " + std::to_string(checkpoint->changes.size()) + (checkpoint->changes.size() == 1 ? " file" : " files") : std::string("Code changes")).c_str());
    set_tab_title("review.tabs", 1, knowledge > 0 ? "Proposals · " + std::to_string(knowledge) : std::string("Proposals"));
    segment("review.part.changes", part == 0, "Changes");
    segment("review.part.checks", part == 1, failed > 0 && !undone ? "Checks · " + std::to_string(failed) + " failed" : "Checks");
    if (!checkpoint) return;
    Rlabel_set_text(id("review.verdict"), verdict.c_str());
    colour_label(id("review.verdict"), failing ? R_COLOR_DANGER : R_COLOR_SUCCESS);
    Rwidget_set_visibility(id("review.verdict"), verdict.empty() ? R_COLLAPSED : R_VISIBLE);
    // (a warning chip: the sign and the words in the warning colour, on a faint ground of it)
    Rwidget_set_color_role(id("review.unproven"), R_COLOR_PANEL, R_COLOR_WARNING, 0.12f);
    Rimage_set_tint_role(id("review.unproven.sign"), R_COLOR_WARNING, 1.0f);
    colour_label(id("review.unproven.words"), R_COLOR_WARNING);
    Rwidget_set_visibility(id("review.unproven"), unproven ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("review.prove"), unproven ? R_VISIBLE : R_COLLAPSED);
    Rlabel_set_text(id("checkpoint.current.summary"), summary.c_str());
    Rwidget_set_tooltip(id("checkpoint.current.summary"), summary.c_str());
    Rwidget_set_visibility(id("review.chat.box"), review_thread(selected_checkpoint_id_).empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("review.fix"), failing ? R_VISIBLE : R_COLLAPSED);
    const auto keep = id("review.keep.all");
    const bool live = review_left_ > 0 || commit;
    Rwidget_set_visibility(keep, review_all_ > 0 && !undone ? R_VISIBLE : R_COLLAPSED);
    Rbutton_set_text(keep, review_left_ > 0 ? (review_tight_ ? "Keep all" : "Keep everything") : commit ? "Commit…" : "Everything kept");
    Rwidget_set_tooltip(keep, review_left_ > 0 ? "Mark every change of this task as reviewed (Shift+Y)" : commit ? "Commit this task's files, and nothing else" : "Nothing is left to decide or to commit");
    // Nothing proved it yet: proving it is the first thing to do, keeping it the second.
    Rbutton_set_style(keep, live && !failing && !unproven ? R_BUTTON_PRIMARY : R_BUTTON_DEFAULT);
    Rbutton_set_style(id("review.prove"), unproven && review_left_ > 0 ? R_BUTTON_PRIMARY : R_BUTTON_DEFAULT);
    Rwidget_set_enabled(keep, live ? R_TRUE : R_FALSE);
    Rwidget_set_visibility(id("checkpoint.restore"), !checkpoint->changes.empty() && !undone ? R_VISIBLE : R_COLLAPSED);
}

void App::show_review_part(int part) {
    if (part != 0) close_review_note(false);
    set_active_view(id("review.list"), part);
    set_active_view(id("checkpoint.content.tabs"), part);
}

// The keyboard goes where the work is: J, K and Y answer as soon as the page opens.
void App::focus_review() {
    if (active_view(id("review.tabs")) == 1) {
        return Rwidget_focus(id(Rwidget_get_visibility(id("proposal.empty")) == R_VISIBLE ? "proposal.empty.start" : "proposal.preview.scroll"));
    }
    if (Rwidget_get_visibility(id("checkpoint.empty")) == R_VISIBLE) return Rwidget_focus(id("checkpoint.empty.start"));
    show_review_reason();
    review_head_.clear();   // (its chat is known by now too)
    if (active_view(id("checkpoint.content.tabs")) == 1) {
        return Rwidget_focus(current_verification_ >= 0 ? check_rows_[static_cast<size_t>(current_verification_)] : id("review.part.checks"));
    }
    Rwidget_focus(id(Rwidget_get_visibility(id("review.diff")) == R_VISIBLE ? "review.diff" : "review.part.changes"));
}

// What the lead said in the answer that closed the task: the words between the request and the end.
std::string App::review_answer(const std::string& checkpoint) const {
    const auto said = [&](const std::vector<ThreadMessage>& messages) {
        std::string text;
        const auto close = std::find_if(messages.begin(), messages.end(), [&](const auto& message) { return message.has_close && message.close.checkpoint_id == checkpoint; });
        if (close == messages.end()) return text;
        auto from = close;
        while (from != messages.begin() && !(from - 1)->user) --from;
        for (; from != close; ++from) if (!from->has_close && from->role != "THINKING") text += from->text + "\n";
        return text;
    };
    if (auto text = said(thread_messages_); !text.empty()) return text;
    for (const auto& thread : thread_store_.threads()) if (auto text = said(thread.messages); !text.empty()) return text;
    return {};
}

void App::open_review_chat() {
    const auto thread = review_thread(selected_checkpoint_id_);
    if (thread.empty()) return set_status("The chat of this task is no longer here");
    if (thread != current_thread_id_ && !switch_chat(thread)) return;
    set_active_view(id("center.tabs"), 0);
    Rwidget_focus(id("composer"));
}

// The task's files as they stand now, after its name. Only what this task touched goes in.
void App::commit_review() {
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    if (!checkpoint || review_uncommitted_.empty()) return;
    if (lead_process_->running()) return set_status("Finish the active run before committing");
    if (!flush_autosave()) return;
    const auto files = review_uncommitted_;
    auto title = one_line(checkpoint->title);
    if (title.empty()) title = "Changes from Stellar";
    const auto count = std::to_string(files.size()) + (files.size() == 1 ? " file" : " files");
    const bool failing = prove(checkpoint->checks).failing >= 0;
    if (!confirm("Commit " + count + "?", "“" + title + "”\n\n" + (failing ? "A check of this task still fails. " : "") + "Only this task's files go in, as they are now. Nothing is pushed.", "Commit", false)) return;
    work_on("review.keep.all", "Committing…", [this, files, title] {
        review_commit_dirty_ = true;
        review_head_.clear();
        try {
            set_status("Committed " + commit_paths(workspace_.root(), files, title) + " · " + title);
        } catch (const std::exception& error) {
            set_status(one_line(error.what()));
        }
    }, true);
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
    if (review_undone()) return set_status("This task was undone already");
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

std::string App::review_draft_key(bool before, int line) const {
    return selected_checkpoint_id_ + "\n" + review_file_ + (before ? "\n-" : "\n+") + std::to_string(line);
}

void App::open_review_note(bool before, int line) {
    if (line <= 0) return;
    close_review_note(false);   // what was being written on another line waits there
    review_note_before_ = before;
    review_note_line_ = line;
    const auto code = one_line(line_at(before ? review_texts_.before : review_texts_.after, line));
    Rlabel_set_text(id("review.note.where"), ((before ? "old line " : "line ") + std::to_string(line) + (code.empty() ? "" : "  " + code)).c_str());
    const auto draft = review_drafts_.find(review_draft_key(before, line));
    Rtext_editor_set_text(id("review.note.text"), draft == review_drafts_.end() ? "" : draft->second.c_str());
    if (const auto editor = id("review.note.text"); draft != review_drafts_.end()) {
        const int last = std::max(0, Rtext_editor_get_line_count(editor) - 1);
        const char* words = Rtext_editor_get_line(editor, last);
        Rtext_editor_set_cursor(editor, last, words ? static_cast<int>(std::strlen(words)) : 0);
    }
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
    const auto key = review_draft_key(review_note_before_, review_note_line_);
    if (add || one_line(text).empty()) review_drafts_.erase(key);
    else {
        review_drafts_[key] = text;
        set_status("Your comment waits on line " + std::to_string(review_note_line_) + ", unfinished");
    }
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
    const auto position = review_change_ < 0 ? std::string() : "Change " + std::to_string(review_change_ + 1) + " of " + std::to_string(review_changes_.size()) + " in " + std::filesystem::path(review_file_).filename().string();
    if (position != Rlabel_get_text(id("review.position"))) Rlabel_set_text(id("review.position"), position.c_str());
    if (active_view(id("center.tabs")) != kReviewTab || active_view(id("review.tabs")) != 0 || active_view(id("checkpoint.content.tabs")) != 0 ||
        review_changes_.empty() || review_undone() || Rwidget_get_visibility(diff) != R_VISIBLE || Rwidget_get_visibility(id("review.note")) == R_VISIBLE) return hide();

    const int rows = Rdiff_view_get_row_count(diff);
    float room = 0.0f;
    Rwidget_get_rect(diff, nullptr, nullptr, &room, nullptr);
    if (static_cast<int>(review_rows_.size()) != rows || room != review_rows_width_) {
        review_rows_width_ = room;   // (at another width the lines wrap elsewhere)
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
    // Beside the first lines of the change where no code is under it; else over the line above them.
    const auto covered = [&](float from, int around) {
        float hidden = 0.0f, ry = 0.0f, rh = 0.0f;
        for (int at = std::max(0, around - 3); at < rows && at < around + 8; ++at) {
            if (!Rdiff_view_get_row_rect(diff, at, nullptr, &ry, nullptr, &rh) || ry - sy + rh <= from + 2.0f || ry - sy >= from + height - 2.0f) continue;
            for (const auto side : {R_DIFF_LEFT, R_DIFF_RIGHT}) {
                float tx = 0.0f, tw = 0.0f;
                if (!Rdiff_view_get_row_text_span(diff, at, side, &tx, &tw, nullptr) || tw <= 0.0f) continue;
                const bool last = side == R_DIFF_RIGHT || Rdiff_view_get_mode(diff) == R_DIFF_VIEW_UNIFIED;
                if (last && tx + tw > left + sx - 6.0f) hidden += review_row_change(at) == review_bar_change_ ? 3.0f : 1.0f;
            }
        }
        return hidden;
    };
    const float lowest = std::max(4.0f, sh - height - 4.0f), beside = std::clamp(y - sy + h * 0.5f - height * 0.5f, 4.0f, lowest);
    float top = beside, least = covered(beside, row);
    int end = row;
    while (review_row_change(end + 1) == review_bar_change_) ++end;
    for (const float place : {y - sy - height, y - sy + h * static_cast<float>(end - row + 1), y - sy + h * 1.5f - height * 0.5f, y - sy + h * 2.5f - height * 0.5f}) {
        if (least <= 0.0f) break;
        if (place < 4.0f || place > lowest) continue;
        if (const float hidden = covered(place, row); hidden < least) { least = hidden; top = place; }
    }
    // Every place near its first line is over words (long lines, wrapped to the edge): the nearest row of
    // the change on screen that leaves the bar's corner free takes it, a blank line or a short one.
    for (int at = row + 1; least > 0.0f && at <= end && at < row + 60; ++at) {
        float ry = 0.0f, rh = 0.0f;
        if (!Rdiff_view_get_row_rect(diff, at, nullptr, &ry, nullptr, &rh)) continue;
        const float place = ry - sy + rh * 0.5f - height * 0.5f;
        if (place < 4.0f) continue;
        if (place > lowest) break;
        if (const float hidden = covered(place, at); hidden < least) { least = hidden; top = place; }
    }
    top = std::round(top);
    if (!shown || std::abs(left - (bx - sx)) > 0.5f || std::abs(top - (by - sy)) > 0.5f) Rslot_set_padding(bar, left, top, 0.0f, 0.0f);
    if (!shown) Rwidget_set_visibility(bar, R_VISIBLE);
    const char* word = change.kept ? "✓ Kept" : "Keep";
    if (send_paint_["review.keep"] != word) {
        send_paint_["review.keep"] = word;
        Rbutton_set_text(id("review.keep"), word);
    }
}

bool App::review_key(const REvent* event) {
    if (Rwidget_get_visibility(id("review.note")) == R_VISIBLE && !(event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER))) {
        // No letter is a shortcut while a comment is open: it belongs to the comment.
        if (event->type == R_EVENT_KEY_DOWN && event->key == R_KEY_ESCAPE) { close_review_note(false); return true; }
        if (event->type == R_EVENT_TEXT) {
            char letter[5] = {};
            const Ruint c = event->codepoint;
            if (c < 0x80) letter[0] = static_cast<char>(c);
            else if (c < 0x800) { letter[0] = static_cast<char>(0xC0 | (c >> 6)); letter[1] = static_cast<char>(0x80 | (c & 0x3F)); }
            else if (c < 0x10000) { letter[0] = static_cast<char>(0xE0 | (c >> 12)); letter[1] = static_cast<char>(0x80 | ((c >> 6) & 0x3F)); letter[2] = static_cast<char>(0x80 | (c & 0x3F)); }
            else { letter[0] = static_cast<char>(0xF0 | (c >> 18)); letter[1] = static_cast<char>(0x80 | ((c >> 12) & 0x3F)); letter[2] = static_cast<char>(0x80 | ((c >> 6) & 0x3F)); letter[3] = static_cast<char>(0x80 | (c & 0x3F)); }
            Rtext_editor_insert_text(id("review.note.text"), letter);
            encore_pending_.push_back([this] { Rwidget_focus(id("review.note.text")); });
            return true;
        }
        if (event->type == R_EVENT_KEY_DOWN) return true;
    }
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
        review_view_ = name == "review.mode.split" ? "split" : "unified";
        set_review_mode(name == "review.mode.split");
        go_to_review_change(std::max(0, review_change_));
        save_profile();
    } else if (name == "review.previous") step_review(-1);
    else if (name == "review.next") step_review(1);
    else if (name == "review.keep") keep_review_change();
    else if (name == "review.keep.all") review_left_ > 0 ? keep_everything() : commit_review();
    else if (name == "review.chat") open_review_chat();
    else if (name == "review.prove") {
        // The same ask as the chat's Build and test it, in the chat that did the task.
        if (run_mode_ != RunMode::Build) return set_status("Switch the run setup to Build first"), true;
        if (lead_process_->running()) return set_status("Wait for the active run to finish, then build and test it"), true;
        if (!review_thread(selected_checkpoint_id_).empty()) open_review_chat();
        else set_active_view(id("center.tabs"), 0);
        send_words("Build the project and run its tests to check your changes. If something fails, fix it and run it again.");
    }
    else if (name == "review.page.changed") close_review_note(false);
    else if (name == "review.page.code" || name == "review.page.knowledge") {
        close_review_note(false);
        set_active_view(id("review.tabs"), name == "review.page.code" ? 0 : 1);
    } else if (name == "review.part.changes" || name == "review.part.checks") show_review_part(name == "review.part.changes" ? 0 : 1);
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

void App::add_proof(Rid turn, const ThreadRunClose& close, size_t index, bool latest, bool inert, Rid head, Rid spacer) {
    const auto* checkpoint = checkpoint_store_.find(close.checkpoint_id);
    if (!checkpoint) return;
    const auto proof = prove(checkpoint->checks);
    // (a space without code has nothing to build: not said there)
    // (nor a turn that left only documents and pictures, as Review's own verdict has it: review_needs_proof)
    const bool code = std::any_of(close.files.begin(), close.files.end(), [](const TurnFile& file) { return path_needs_proof(file.path); });
    const bool unproven = !proof.any() && code && (!project_store_.known() || project_store_.builds());
    // Code nobody built is worth a word on the turn that just ended, not on every old one.
    if (!proof.any() && (!unproven || !latest || inert)) return;
    // One strip as wide as the card of changes under it: the verdicts, what is worth knowing beside
    // them, and at its end what to do about it. Only a failure tints the whole strip.
    const auto content = Rwindow_get_content(window_);
    // A line of the run's debrief, under its first: no ground of its own, the danger's tint only when
    // something failed.
    // Checks that passed say it on the debrief's first line, after "Finished in…", where the chat is wide
    // enough for both: one line for a run that went well. A failure, or code nobody built, keeps a line
    // of its own.
    float tx = 0, ty = 0, room = 0, th = 0;
    Rwidget_get_rect(id("transcript"), &tx, &ty, &room, &th);
    const bool beside = Rwidget_is_valid(head) && proof.any() && proof.ok() && !unproven && room >= 720.0f;
    Rid row = R_INVALID_ID;
    if (beside) {
        if (Rwidget_is_valid(spacer)) Rwidget_set_visibility(spacer, R_COLLAPSED);
        row = Rwidget_add_child(head, Rwidget_create(R_WIDGET_HBOX));
        Rslot_set_fill(row, 1.0f);
        Rslot_set_padding(row, 12, 0, 0, 0);
    } else {
        const auto strip = Rwidget_add_child(turn, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_color_role(strip, R_COLOR_PANEL, proof.ok() ? R_COLOR_WINDOW : R_COLOR_DANGER, proof.ok() ? 0.0f : 0.08f);
        Rborder_set_corner_radius(strip, 10, 10, 10, 10);
        Rborder_set_padding(strip, proof.ok() ? 2 : 12, 0, proof.ok() ? 0 : 6, 0);
        Rwidget_set_size(strip, -1.0f, 36.0f);
        row = Rwidget_add_child(strip, Rwidget_create(R_WIDGET_HBOX));
    }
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
    if (unproven) {
        // Not a passing remark: the warning sign and colour, so it reads before the detail does.
        const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(sign, 14.0f, 14.0f);
        Rimage_set_texture(sign, icon_texture("alert"));
        Rimage_set_tint_role(sign, R_COLOR_WARNING, 1.0f);
        Rwidget_set_hit_testable(sign, R_FALSE);
        Rwidget_set_accessible_hidden(sign, R_TRUE);
        Rslot_set_valign(sign, R_VALIGN_CENTER);
        colour_label(text_label(row, "Nothing was built or tested", 13, nullptr), R_COLOR_WARNING);
    }
    // The detail takes the room that is left, and gives it up first.
    const auto detail = text_label(row, proof_detail(proof), 12, "muted");
    Rlabel_set_ellipsis(detail, R_TRUE);
    Rslot_set_fill(detail, 1.0f);
    Rwidget_set_tooltip(detail, proof_detail(proof).c_str());
    if (inert) return;

    const auto handle = reinterpret_cast<void*>(static_cast<std::uintptr_t>(index));
    const auto act = [&](const char* words, const char* tooltip, controls::Button kind, void (*clicked)(Rid, void*)) {
        // (every action of the strip is as tall as the next and wears its sign; the one that must be done, Fix it, stays filled)
        const std::string said = words;
        const char* sign = said == "Build and test it" ? "tool" : said == "See output" ? "#terminal" : "check";
        Rid button = R_INVALID_ID;
        if (kind == controls::Button::Primary) {
            button = Rwidget_add_child(row, controls::button(words, kind));
            Rwidget_set_size(button, -1.0f, 28.0f);
            Rwidget_set_tooltip(button, tooltip);
            Rslot_set_valign(button, R_VALIGN_CENTER);
        } else button = run_action(row, sign, words, tooltip, 28.0f);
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
