// Where the code came from: lines a task wrote carry a mark in the editor's margin, and the mark says
// which request they answer. Files of the newest task still to be reviewed carry a dot in the tree.
#include "app.hpp"
#include "controls.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <string>
#include <vector>

namespace stellar {
namespace {

struct Span { int left = 0, left_count = 0, right = 0, right_count = 0; };

std::vector<Span> compare(const std::string& left, const std::string& right) {
    const auto diff = Rdiff_view_create();
    Rdiff_view_set_texts(diff, left.c_str(), right.c_str());
    std::vector<Span> spans(static_cast<size_t>(std::max(0, Rdiff_view_get_change_count(diff))));
    for (size_t i = 0; i < spans.size(); ++i) Rdiff_view_get_change(diff, static_cast<int>(i), &spans[i].left, &spans[i].left_count, &spans[i].right, &spans[i].right_count);
    Rwidget_destroy(diff);
    return spans;
}

// The line of `right` an unchanged line of `left` became; 0 when it changed.
int follow(const std::vector<Span>& spans, int line) {
    int shift = 0;
    for (const auto& span : spans) {
        const int first = span.left_count > 0 ? span.left : span.left + 1;   // of what comes after the change
        if (span.left_count > 0 && line >= span.left && line < span.left + span.left_count) return 0;
        if (line < first) break;
        shift += span.right_count - span.left_count;
    }
    return line + shift;
}

std::string ago(std::int64_t when) {
    const auto seconds = std::max<std::int64_t>(0, std::time(nullptr) - when);
    if (seconds < 90) return "just now";
    if (seconds < 5400) return std::to_string((seconds + 30) / 60) + " min ago";
    if (seconds < 129600) return std::to_string((seconds + 1800) / 3600) + " h ago";
    return std::to_string((seconds + 43200) / 86400) + " days ago";
}

} // namespace

// Who wrote each line of the open file: the newest task whose change still stands there.
void App::find_code_origins() {
    const auto editor = id("code.editor");
    code_origins_.clear();
    code_tasks_.clear();
    Rtext_editor_clear_line_marks(editor);
    if (current_code_path_.empty() || Rtext_editor_get_length(editor) > 1024 * 1024) return;
    const auto relative = std::filesystem::relative(current_code_path_, workspace_.root()).generic_string();
    const std::string now = Rtext_editor_get_text(editor);
    const int lines = Rtext_editor_get_line_count(editor);
    code_origins_.assign(static_cast<size_t>(lines), -1);
    int read = 0;
    for (const auto& checkpoint : checkpoint_store_.checkpoints()) {
        if (checkpoint.status == "restored" || checkpoint.title.rfind("Back to step ", 0) == 0) continue;
        if (std::none_of(checkpoint.changes.begin(), checkpoint.changes.end(), [&](const auto& change) { return change.path == relative && change.kind != CheckpointChangeKind::Deleted; })) continue;
        if (++read > 40) break;
        const auto texts = checkpoint_store_.texts(checkpoint.id, relative);
        if (texts.binary) continue;
        const auto since = compare(texts.after, now);
        int task = -1;
        for (const auto& span : compare(texts.before, texts.after)) {
            for (int line = span.right; line < span.right + span.right_count; ++line) {
                const int here = follow(since, line);
                if (here <= 0 || here > lines || code_origins_[static_cast<size_t>(here - 1)] >= 0) continue;
                if (task < 0) {
                    task = static_cast<int>(code_tasks_.size());
                    code_tasks_.push_back(checkpoint.id);
                }
                code_origins_[static_cast<size_t>(here - 1)] = task;
            }
        }
    }
    float c[4];
    Rwidget_get_color(Rwindow_get_content(window_), R_COLOR_ACCENT, &c[0], &c[1], &c[2], &c[3]);
    // The newest task in full, the earlier ones quieter.
    for (int line = 0; line < lines;) {
        const int task = code_origins_[static_cast<size_t>(line)];
        int end = line + 1;
        while (end < lines && code_origins_[static_cast<size_t>(end)] == task) ++end;
        if (task >= 0) Rtext_editor_add_line_mark(editor, line, end - line, c[0], c[1], c[2], task == 0 ? 0.95f : 0.38f);
        line = end;
    }
}

void App::refresh_tree_dots() {
    float c[4];
    Rwidget_get_color(Rwindow_get_content(window_), R_COLOR_ACCENT, &c[0], &c[1], &c[2], &c[3]);
    std::vector<std::filesystem::path> fresh;
    const auto& checkpoints = checkpoint_store_.checkpoints();
    const auto newest = std::find_if(checkpoints.begin(), checkpoints.end(), [](const auto& item) { return !item.changes.empty() && item.title.rfind("Back to step ", 0) != 0; });
    if (newest != checkpoints.end() && newest->status != "restored") {
        // Reviewed as a whole when every change Review counted is kept.
        for (const auto& change : newest->changes) {
            const auto keys = newest->id == selected_checkpoint_id_ ? review_keys_.find(change.path) : review_keys_.end();
            const bool done = keys != review_keys_.end() && !keys->second.empty() &&
                std::all_of(keys->second.begin(), keys->second.end(), [&](const auto& key) { return std::find(newest->kept.begin(), newest->kept.end(), key) != newest->kept.end(); });
            if (!done) fresh.push_back((workspace_.root() / change.path).lexically_normal());
        }
    }
    for (const auto& node : file_tree_nodes_) {
        if (!Rtree_item_is_valid(node.item)) continue;
        const auto path = node.path.lexically_normal();
        const bool marked = std::any_of(fresh.begin(), fresh.end(), [&](const auto& file) {
            return node.directory ? std::mismatch(path.begin(), path.end(), file.begin(), file.end()).first == path.end() : file == path;
        });
        Rtree_item_set_dot(node.item, c[0], c[1], c[2], marked ? node.directory ? 0.45f : 1.0f : 0.0f);
    }
}

// The request a task answered: what was said last in its chat before it ended.
std::string App::task_request(const std::string& checkpoint) const {
    const auto asked = [&](const std::vector<ThreadMessage>& messages) -> std::string {
        const auto close = std::find_if(messages.begin(), messages.end(), [&](const auto& message) { return message.has_close && message.close.checkpoint_id == checkpoint; });
        if (close == messages.end()) return {};
        for (auto it = std::make_reverse_iterator(close); it != messages.rend(); ++it) if (it->user) return it->text;
        return {};
    };
    if (auto text = asked(thread_messages_); !text.empty()) return text;
    for (const auto& thread : thread_store_.threads()) if (auto text = asked(thread.messages); !text.empty()) return text;
    return {};
}

// Once a frame: the marks when something changed, and the card of the mark under the pointer.
void App::refresh_code_origins() {
    const auto editor = id("code.editor"), card = id("code.origin");
    const auto now = std::chrono::steady_clock::now();
    const bool files = active_view(id("center.tabs")) == 1;
    if (code_origins_dirty_ && files && now >= code_origins_due_) {
        code_origins_dirty_ = false;
        try { find_code_origins(); } catch (const std::exception&) {}
    } else if (code_origins_dirty_ && files) Rwindow_request_redraw(window_);
    if (tree_dots_dirty_ && files) {
        tree_dots_dirty_ = false;
        refresh_tree_dots();
    }

    const bool shown = Rwidget_get_visibility(card) == R_VISIBLE;
    const auto hide = [&] { if (shown) Rwidget_set_visibility(card, R_COLLAPSED); code_origin_line_ = -1; };
    if (!files || Rwidget_get_visibility(editor) != R_VISIBLE || code_tasks_.empty()) return hide();
    float mx = 0.0f, my = 0.0f, x, y, w, h;
    Rwindow_get_mouse_position(window_, &mx, &my);
    if (shown) {
        Rwidget_get_rect(card, &x, &y, &w, &h);
        if (mx >= x - 14.0f && my >= y - 8.0f && mx < x + w + 6.0f && my < y + h + 8.0f) return;   // on the card, or on the way to it
    }
    int margin = 0;
    const int line = Rtext_editor_get_line_at(editor, mx, my, &margin);
    const int task = line >= 0 && margin && line < static_cast<int>(code_origins_.size()) ? code_origins_[static_cast<size_t>(line)] : -1;
    if (task < 0 || Rwindow_is_mouse_button_down(window_, R_MOUSE_LEFT)) return hide();
    if (line != code_origin_line_) {
        code_origin_line_ = line;
        code_origin_at_ = now;
    }
    if (shown && code_origin_task_ == code_tasks_[static_cast<size_t>(task)]) return;
    if (!shown && now - code_origin_at_ < std::chrono::milliseconds(180)) return Rwindow_request_redraw(window_);
    code_origin_task_ = code_tasks_[static_cast<size_t>(task)];
    const auto* checkpoint = checkpoint_store_.find(code_origin_task_);
    if (!checkpoint) return hide();
    auto request = task_request(code_origin_task_);
    std::replace(request.begin(), request.end(), '\n', ' ');
    if (request.size() > 220) request = request.substr(0, 220) + "…";
    Rlabel_set_text(id("code.origin.request"), request.empty() ? checkpoint->title.c_str() : request.c_str());
    const auto thread = review_thread(code_origin_task_);
    Rlabel_set_text(id("code.origin.where"), ((request.empty() ? std::string() : checkpoint->title + " · ") + ago(checkpoint->finished_at)).c_str());
    Rwidget_set_visibility(id("code.origin.chat"), thread.empty() ? R_COLLAPSED : R_VISIBLE);
    float lx, ly, lh, ex, ey, ew, eh;
    Rtext_editor_get_position_rect(editor, line, 0, &lx, &ly, nullptr, &lh);
    Rwidget_get_rect(editor, &ex, &ey, &ew, &eh);
    const bool below = ly + lh + 170.0f < ey + eh;
    Rslot_set_padding(card, std::round(lx), std::round(below ? ly + lh * 0.5f - 18.0f : ly - 120.0f), 0.0f, 0.0f);
    Rwidget_set_visibility(card, R_VISIBLE);
}

void App::code_origin_action(bool chat) {
    Rwidget_set_visibility(id("code.origin"), R_COLLAPSED);
    const auto task = code_origin_task_;
    if (chat) {
        const auto thread = review_thread(task);
        if (thread.empty() || !switch_chat(thread)) return;
        set_active_view(id("center.tabs"), 0);
        return;
    }
    const auto path = current_code_path_.empty() ? std::string() : std::filesystem::relative(current_code_path_, workspace_.root()).generic_string();
    const int line = code_origin_line_;
    run_close_checkpoint_id_ = task;
    Raction_fire("checkpoint.review", id("code.editor"));
    if (review_keys_.count(path) == 0) return;
    show_review_file(path);
    for (size_t i = 0; i < review_changes_.size(); ++i) {
        const auto& span = review_changes_[i].span;
        if (line + 1 >= span.right_line && line + 1 < span.right_line + std::max(1, span.right_count)) go_to_review_change(static_cast<int>(i));
    }
}

} // namespace stellar
