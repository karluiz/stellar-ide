// Each workspace keeps its own place: the page that was on screen, the file and how far down it was,
// the chat, the task under review. Coming back to a workspace is coming back there, also after a
// restart; a workspace seen for the first time opens on its chat.
#include "app.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>

namespace stellar {
namespace {

std::string from_root(const std::filesystem::path& path, const std::filesystem::path& root) {
    if (path.empty()) return {};
    const auto relative = path.lexically_relative(root);
    return relative.empty() || *relative.begin() == ".." ? std::string() : relative.generic_string();
}

float offset_of(Rid scroll) {
    float x = 0.0f, y = 0.0f;
    Rscroll_box_get_offset(scroll, &x, &y);
    return y;
}

} // namespace

void App::remember_place() {
    // A task's worktree is a visit, not a workspace of its own.
    if (!active_mission_id_.empty() || splash_.active() || !Rwidget_is_valid(id("center.tabs"))) return;
    const auto root = workspace_.root();
    WorkspacePlace place;
    const auto views = nav_place();
    place.center = views.center;
    place.more = views.more;
    place.agents = views.agents;
    place.endurance = views.endurance;
    place.knowledge = views.knowledge;
    place.review = views.review;
    place.thread = current_thread_id_;
    // What was not looked at yet since the last switch is still where it was then.
    if (place_settling_.chat && place_settling_.place.thread == place.thread) place.thread_offset = place_settling_.place.thread_offset;
    else place.thread_offset = transcript_following_ ? -1.0f : offset_of(id("transcript.scroll"));
    place.file = from_root(current_code_path_, root);
    if (!place.file.empty()) {
        const auto editor = id("code.editor");
        place.preview = code_preview_ && code_kind_ != CodeKind::Image;
        Rtext_editor_get_cursor(editor, &place.line, &place.column);
        if (place_settling_.code && place_settling_.place.file == place.file) {
            place.page_offset = place_settling_.place.page_offset;
            place.top_line = place_settling_.place.top_line;
        } else {
            place.page_offset = offset_of(id("code.preview.scroll"));
            place.top_line = Rtext_editor_get_top_line(editor);
        }
    }
    for (const auto& node : file_tree_nodes_) {
        if (node.directory && Rtree_item_is_valid(node.item) && Rtree_item_is_expanded(node.item)) place.folders.push_back(from_root(node.path, root));
    }
    if (current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size())) place.agent = from_root(agents_[static_cast<size_t>(current_agent_)].path, root);
    if (current_note_ >= 0 && current_note_ < static_cast<int>(notes_.size())) place.note = from_root(notes_[static_cast<size_t>(current_note_)].path, root);
    place.checkpoint = selected_checkpoint_id_;
    place.review_file = review_file_;
    place.review_change = std::max(0, review_change_);
    place.review_part = active_view(id("checkpoint.content.tabs"));
    places_[root.string()] = {place, nav_history_, nav_cursor_};
    try {
        save_place(root, place);
    } catch (const std::exception&) {
        // (a folder that cannot be written: remembered until Stellar closes)
    }
}

void App::restore_place() {
    const auto root = workspace_.root();
    nav_history_.clear();
    nav_cursor_ = 0;
    place_settling_ = {};
    WorkspacePlace place;
    if (const auto known = places_.find(root.string()); known != places_.end()) {
        place = known->second.place;
        nav_history_ = known->second.history;
        nav_cursor_ = known->second.cursor;
    } else if (const auto saved = load_place(root)) {
        place = *saved;
    } else {
        place.center = 0;
        place.thread = current_thread_id_;
    }

    for (const auto& folder : place.folders) file_tree_expanded_.insert(root / folder);
    file_tree_nodes_.clear();   // (they would tell the next build that these are closed)
    rebuild_file_tree();

    if (const auto agent = std::find_if(agents_.begin(), agents_.end(), [&](const auto& item) { return from_root(item.path, root) == place.agent; });
        !place.agent.empty() && agent != agents_.end()) open_agent(static_cast<int>(agent - agents_.begin()));
    if (const auto note = std::find_if(notes_.begin(), notes_.end(), [&](const auto& item) { return from_root(item.path, root) == place.note; });
        !place.note.empty() && note != notes_.end()) open_note(static_cast<int>(note - notes_.begin()));
    if (!place.checkpoint.empty() && checkpoint_store_.find(place.checkpoint)) {
        if (selected_checkpoint_id_ != place.checkpoint) open_checkpoint(place.checkpoint);
        if (review_keys_.count(place.review_file)) show_review_file(place.review_file, place.review_change);
        show_review_part(place.review_part == 1 ? 1 : 0);
    }

    NavPlace views;
    views.center = place.center;
    views.more = place.more;
    views.agents = place.agents;
    views.endurance = place.endurance;
    views.knowledge = place.knowledge;
    views.review = place.review;
    // A run that goes on here keeps its own chat on screen.
    if (!lead_process_->running() && !wiki_process_->running()) views.thread = place.thread;
    std::error_code error;
    const auto file = root / place.file;
    const bool there = !place.file.empty() && std::filesystem::is_regular_file(file, error) && std::filesystem::file_size(file, error) <= 2 * 1024 * 1024;
    if (there) views.file = file.string();
    go_to_place(views);

    if (there && current_code_path_ == std::filesystem::weakly_canonical(file, error)) {
        if (code_kind_ != CodeKind::Image && code_kind_ != CodeKind::Text && code_preview_ != place.preview) set_code_preview(place.preview);
        Rtext_editor_set_cursor(id("code.editor"), place.line, place.column);
        place_settling_.code = true;
    }
    place_settling_.chat = !views.thread.empty() && current_thread_id_ == place.thread && place.thread_offset >= 0.0f;
    place_settling_.place = place;
    // The page of the one that was left has its focus; the keyboard starts where the eyes are.
    if (place.center == 1 && there) {
        const auto page = code_kind_ == CodeKind::Html ? web_view_ : id("code.preview.scroll");
        const auto wanted = code_kind_ == CodeKind::Image || (code_kind_ == CodeKind::Svg && code_preview_) ? id("workspace.files") : code_preview_ ? page : id("code.editor");
        if (Rwidget_is_valid(wanted)) Rwidget_focus(wanted);
    }
}

// Once a frame: a page can be scrolled only when it is laid out, which is after it is on screen and
// as tall as it will be. Until then, or for most of a second, it is put back where it was.
void App::settle_place() {
    auto& settling = place_settling_;
    if (!settling.chat && !settling.code) return;
    const auto now = std::chrono::steady_clock::now();
    const int center = active_view(id("center.tabs"));
    const auto put = [&](Rid scroll, float offset) {
        Rscroll_box_set_offset(scroll, 0.0f, offset);
        Rscroll_box_skip_motion(scroll);
        return std::abs(offset_of(scroll) - offset) < 1.0f;
    };
    if (center == 0 ? settling.chat : center == 1 && settling.code) {
        if (settling.since == std::chrono::steady_clock::time_point{}) settling.since = now;
    } else {
        settling.since = {};
        return;
    }
    const bool over = now - settling.since > std::chrono::milliseconds(900);
    bool done = false;
    if (center == 0) {
        if (current_thread_id_ != settling.place.thread) done = true;
        else {
            transcript_following_ = false;
            transcript_follow_frames_ = 0;
            transcript_settle_until_ = now;
            done = put(id("transcript.scroll"), settling.place.thread_offset);
        }
        if (++settling.frames < 3) done = false;   // (the first frames are laid out at another width)
        if (done || over) settling.chat = false;
    } else {
        const auto editor = id("code.editor");
        if (current_code_path_ != workspace_.root() / settling.place.file) done = true;
        else if (Rwidget_get_visibility(id("code.preview.scroll")) == R_VISIBLE) done = put(id("code.preview.scroll"), settling.place.page_offset);
        else {
            float h = 0.0f;
            Rwidget_get_rect(editor, nullptr, nullptr, nullptr, &h);
            if (h > 1.0f) Rtext_editor_set_top_line(editor, settling.place.top_line);
            done = h > 1.0f;
        }
        if (++settling.frames < 3) done = false;
        if (done || over) settling.code = false;
    }
    if (done || over) {
        settling.since = {};
        settling.frames = 0;
    }
    Rwindow_request_redraw(window_);
}

} // namespace stellar
