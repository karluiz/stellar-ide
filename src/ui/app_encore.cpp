// Encore: up to four chats of a workspace on screen at once (see DESIGN.md, Encore).
//
// The focused place shows the live chat: the ordinary transcript and composer, moved into that
// place's cell of encore.grid. Every other place is a preview built here from the chat's saved
// messages, or, while its agent works, from the events of its run in the background
// (encore_runs_). Focusing a place moves the live run, if any, to the background and brings the
// chosen chat's run, if any, back on screen: the same detach / attach that workspace tabs use.
#include "app.hpp"
#include "controls.hpp"
#include "living_light.hpp"
#include "review.hpp"
#include "run_digest.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <cstdio>
#include <cstring>

namespace stellar {

namespace {

constexpr const char* kChatDrag = "stellar/chat";

// At most `length` characters, never splitting a UTF-8 sequence, preferring a word boundary.
std::string shortened(const std::string& value, size_t length);

// A place's band beside others has little room, and the chat's name comes first: the state says its
// first word only ("! Landed" and not "! Landed · not built"; the tooltip says the rest).
float text_width(const std::string& text, float size) {
    float width = 0.0f, height = 0.0f;
    Rfont_measure_text(Rfont_get_default(), size, text.c_str(), &width, &height);
    return width;
}

// The most of a name that fits in `room` units, ending in "…" when it is cut.
std::string fitted(const std::string& text, float size, float room) {
    if (text_width(text, size) <= room) return text;
    size_t characters = 0;
    for (const char byte : text) characters += (static_cast<unsigned char>(byte) & 0xC0) == 0x80 ? 0 : 1;
    for (size_t keep = characters; keep > 1; --keep) {
        // (cut at the character, not at the last space: a band has no room to give away)
        size_t cut = 0, seen = 0;
        for (; cut < text.size(); ++cut) if ((static_cast<unsigned char>(text[cut]) & 0xC0) != 0x80 && seen++ == keep - 1) break;
        auto shown = text.substr(0, cut);
        while (!shown.empty() && shown.back() == ' ') shown.pop_back();
        shown += "…";
        if (text_width(shown, size) <= room) return shown;
    }
    return "…";
}

std::string brief_state(const std::string& text, size_t places) {
    if (places < 2) return text;
    const auto cut = text.find(" · ");
    return cut == std::string::npos ? text : text.substr(0, cut);
}

std::string shortened(const std::string& value, size_t length) {
    const auto continuation = [](char byte) { return (static_cast<unsigned char>(byte) & 0xC0) == 0x80; };
    size_t characters = 0;
    for (const char byte : value) characters += continuation(byte) ? 0 : 1;
    if (characters <= length || length == 0) return value;
    size_t cut = 0;
    for (size_t seen = 0; cut < value.size(); ++cut) {
        if (continuation(value[cut])) continue;
        if (seen++ == length - 1) break;
    }
    const auto space = value.rfind(' ', cut);
    if (space != std::string::npos && space > cut / 2) cut = space;
    return value.substr(0, cut) + "…";
}

std::string counted(size_t count, const char* noun) {
    return std::to_string(count) + " " + noun + (count == 1 ? "" : "s");
}

std::string clock_label(int seconds) {
    char text[16];
    std::snprintf(text, sizeof text, "%02d:%02d", seconds / 60, seconds % 60);
    return text;
}

std::string trimmed_text(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::uintptr_t pack(int slot, int index = 0) {
    return static_cast<std::uintptr_t>(slot) << 8 | static_cast<std::uintptr_t>(index & 0xff);
}

int slot_of_handle(Rid widget) {
    return static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget)) >> 8);
}

int index_of_handle(Rid widget) {
    return static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget)) & 0xff);
}

} // namespace

bool asks_question(const std::string& answer) {
    auto text = answer;
    split_team_note(text);
    text = trimmed_text(text);
    while (!text.empty() && (text.back() == '*' || text.back() == '_' || text.back() == ')')) text.pop_back();
    return !text.empty() && text.back() == '?';
}

void App::setup_encore() {
    Rcustom_set_paint_callback(id("header.ground"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_workspace_glue(widget, painter, width, height);
    }, this);
    Rcustom_set_paint_callback(id("encore.header.glue"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_encore_glue(widget, painter, width, height);
    }, this);
    // Dropping a chat on the live chat stacks it there; with Encore off it opens beside it.
    Rwidget_set_drop_callback(id("chat.frame"), [](Rid, const RDropEvent* event, void* user) -> int {
        if (!event->drag_type || std::strcmp(event->drag_type, kChatDrag) != 0) return R_FALSE;
        auto& app = *static_cast<App*>(user);
        if (event->phase == R_DROP_DROPPED && event->text) {
            const std::string thread = event->text;
            app.encore_pending_.push_back([&app, thread] {
                const auto* group = app.encore_.active_group();
                if (!app.encore_.on || !group) app.encore_drop(thread, -1);
                else app.encore_drop(thread, group->focus);
            });
        }
        return R_TRUE;
    }, this);
    Rwidget_set_event_callback(id("chat.frame"), [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type == R_EVENT_MOUSE_DOWN && app.encore_.on) app.encore_header_dirty_ = true;
        return R_FALSE;
    }, this);
}

void App::load_encore() {
    if (!encore_ready_) {
        encore_ready_ = true;
        setup_encore();
    }
    load_solo();
    encore_ = EncoreStore(workspace_.root());
    try {
        encore_.load();
    } catch (const std::exception&) {
        encore_ = EncoreStore(workspace_.root());
    }
    // Groups still carrying a default name from when the mode was called Encore, then Endurance, take the
    // one a person reads now.
    for (auto& group : encore_.groups) {
        for (const std::string old : {"Encore", "Endurance"}) {
            if (group.name == old || group.name.rfind(old + " ", 0) == 0) group.name = "Side by side" + group.name.substr(old.size());
        }
    }
    // Places whose chats were deleted or archived since are dropped.
    for (auto& group : encore_.groups) {
        std::vector<std::string> gone;
        for (const auto& slot : group.slots) {
            for (const auto& thread : slot.threads) {
                const auto* saved = thread_store_.find(thread);
                if ((saved && saved->archived) || (!saved && thread != current_thread_id_)) gone.push_back(thread);
            }
        }
        for (const auto& thread : gone) encore_remove(group, thread);
    }
    encore_thread_selection_.clear();
    if (encore_.on) {
        if (auto* group = encore_.active_group(); group && !group->slots.empty()) {
            // The chat restored on screen is the focused one when it belongs to the group.
            if (!encore_show(*group, current_thread_id_)) {
                const auto focused = encore_focused_thread(*group);
                if (!focused.empty() && thread_store_.find(focused)) open_thread(focused);
            }
        } else {
            encore_.on = false;
        }
    }
    encore_layout();
    refresh_encore_sidebar();
}

void App::save_encore() {
    try {
        encore_.save();
    } catch (const std::exception& error) {
        set_status(std::string("The side-by-side view could not be saved · ") + error.what());
    }
}

// A chat with no messages yet has no id; Encore needs one to hold its place.
std::string App::ensure_current_thread() {
    if (current_thread_id_.empty()) {
        static int sequence = 0;
        current_thread_id_ = "thread-" + std::to_string(std::time(nullptr)) + "-e" + std::to_string(++sequence);
    }
    return current_thread_id_;
}

void App::toggle_encore() {
    // (the shortcut too: Automata is one page with its pane)
    if (!encore_.on && lead_agent_ == "automata" && active_view(id("center.tabs")) == 0) {
        set_status("Side by side is for chats · Automata is one page with its pane");
        return;
    }
    if (encore_.on) leave_encore();
    else enter_encore();
}

// Endurance is a space of its own: its chats live in its places, and the chats outside it stay in
// Chat. Entering keeps the chat you were in outside and shows Endurance's places (an empty
// Endurance starts with a new chat); leaving brings that chat back.
bool App::in_endurance(const std::string& thread) const {
    if (thread.empty()) return false;
    for (const auto& group : encore_.groups)
        if (encore_slot_of(group, thread) >= 0) return true;
    return false;
}

void App::enter_encore() {
    if (!in_endurance(current_thread_id_)) encore_outside_thread_ = current_thread_id_;
    auto* group = encore_.active_group();
    if (!group) group = &encore_.create_group("");
    if (group->slots.empty()) {
        // An empty chat you were in becomes the first place; otherwise a new chat does.
        std::string thread;
        if (thread_messages_.empty() && !lead_process_->running()) {
            thread = ensure_current_thread();
            encore_outside_thread_.clear();
        } else {
            static int sequence = 0;
            thread = "thread-" + std::to_string(std::time(nullptr)) + "-n" + std::to_string(++sequence);
        }
        encore_open(*group, thread);
    }
    encore_.on = true;
    save_encore();
    set_active_view(id("center.tabs"), 0);
    encore_focus(group->focus, -1);
    threads_dirty_ = true;
    set_status("Side by side · its own chats · drag chats from Recent chats into it");
}

void App::leave_encore() {
    // Back to the chat you were in before Endurance; failing that, the newest chat outside it.
    std::string back = encore_outside_thread_;
    if (back.empty() || in_endurance(back) || !thread_store_.find(back)) {
        back.clear();
        for (const auto& thread : thread_store_.threads()) {
            if (!thread.archived && !in_endurance(thread.id) && !automaton_talk(thread)) { back = thread.id; break; }
        }
    }
    encore_.on = false;
    save_encore();
    if (!back.empty()) {
        if (!switch_chat(back)) {
            encore_.on = true;
            save_encore();
            return;
        }
    } else if (in_endurance(current_thread_id_)) {
        if (lead_process_->running() || wiki_process_->running()) detach_run(true);
        new_thread();
    }
    encore_layout();
    refresh_encore_sidebar();
    threads_dirty_ = true;
    set_status("Side by side closed · its chats keep working there; reopen it with Ctrl+Alt+E");
}

// Recent chats' New: a chat outside Endurance. With Endurance on, it is left first (its chats keep
// working there), then the new chat opens in Chat.
void App::new_outside_chat() {
    if (encore_.on) {
        encore_outside_thread_.clear();
        encore_.on = false;
        save_encore();
        if (lead_process_->running() || wiki_process_->running()) {
            if (!active_mission_id_.empty()) {
                encore_.on = true;
                save_encore();
                set_status("This chat is working in a worktree · finish it before starting a chat outside the side-by-side view");
                return;
            }
            save_thread();
            detach_run(true);
        }
        new_thread();
        encore_layout();
        refresh_encore_sidebar();
    } else {
        new_thread();
    }
    threads_dirty_ = true;
    set_status("New chat outside the side-by-side view · its chats keep working");
}

App::DetachedRun* App::encore_run(const std::string& thread) {
    const auto found = std::find_if(encore_runs_.begin(), encore_runs_.end(), [&](const auto& run) {
        return run->root == workspace_.root() && run->thread_id == thread;
    });
    return found == encore_runs_.end() ? nullptr : found->get();
}

// Puts another chat of this workspace on screen. A run in the chat being left keeps working in
// the background; a run of the chat being opened comes back with everything it did meanwhile.
bool App::switch_chat(const std::string& thread) {
    if (thread.empty() || thread == current_thread_id_) return true;
    if (lead_process_->running() || wiki_process_->running()) {
        if (!active_mission_id_.empty()) {
            set_status("This chat is working in a worktree · finish it before switching chats");
            return false;
        }
        save_thread();
        detach_run(true);
    } else {
        save_thread();
    }
    const auto found = std::find_if(encore_runs_.begin(), encore_runs_.end(), [&](const auto& run) {
        return run->root == workspace_.root() && run->thread_id == thread;
    });
    if (found != encore_runs_.end()) {
        auto run = std::move(*found);
        encore_runs_.erase(found);
        attach_run(*run);
    } else if (thread_store_.find(thread)) {
        open_thread(thread);
    } else {
        // A place for a chat that has no message yet.
        new_thread();
        current_thread_id_ = thread;
    }
    threads_dirty_ = true;
    return current_thread_id_ == thread;
}

void App::encore_focus(int slot, int index) {
    auto* group = encore_.active_group();
    if (!group || slot < 0 || slot >= static_cast<int>(group->slots.size())) return;
    // One move at a time: a click during a move takes effect when it ends.
    if (encore_switch_.stage != 0) {
        encore_switch_.next_slot = slot;
        encore_switch_.next_index = index;
        return;
    }
    auto& place = group->slots[static_cast<size_t>(slot)];
    const int was = place.top;
    if (index >= 0 && index < static_cast<int>(place.threads.size())) place.top = index;
    const int from_slot = encore_slot_of(*group, current_thread_id_);
    group->focus = slot;
    const auto thread = place.shown();
    save_encore();
    // Where every place is scrolled now, the live chat included, before anything moves.
    for (const auto& preview : encore_previews_) {
        if (Rwidget_is_valid(preview.scroll) && preview.settle == 0) encore_scroll_memory_[preview.thread] = encore_scroll_state(preview.scroll);
    }
    if (thread == current_thread_id_ || !encore_.on || from_slot < 0) {
        if (thread != current_thread_id_) {
            if (!current_thread_id_.empty()) encore_scroll_memory_[current_thread_id_] = encore_scroll_state(id("transcript.scroll"));
            if (!switch_chat(thread)) encore_show(*group, current_thread_id_);
            // Another chat of the same place glides in from the side of its tab, following the
            // tab's glue, rather than replacing the conversation in one frame.
            else if (!Raccessibility_get_reduce_motion()) Rwidget_play_transition(id("transcript.overlay"), index > was ? R_TRANSITION_SLIDE_LEFT : R_TRANSITION_SLIDE_RIGHT, 0.0f);
            save_encore();
        }
        encore_layout();
        refresh_encore_sidebar();
        Rwidget_focus(id("composer"));
        return;
    }
    // The move happens in three steps so no place is ever empty or seen scrolling:
    // 1. the chat leaving gets its place drawn over the live chat, hidden until it sits right;
    // 2. the live chat moves under the place of the chat arriving and is rebuilt there, unseen;
    // 3. that place is removed, showing the live chat exactly where the place was.
    encore_scroll_memory_[current_thread_id_] = encore_scroll_state(id("transcript.scroll"));
    save_thread();
    encore_switch_ = {};
    encore_switch_.stage = 1;
    encore_switch_.began = std::chrono::steady_clock::now();
    encore_switch_.from = current_thread_id_;
    encore_switch_.to = thread;
    encore_switch_.from_slot = from_slot;
    if (from_slot == slot && index != was) encore_switch_.slide = index > was ? 1 : -1;
    encore_layout();
    refresh_encore_sidebar();
}

// Steps 2 and 3 of a focus move, once a frame while one is under way.
void App::advance_encore_switch() {
    auto& move = encore_switch_;
    // A step waits for a frame that may never come (its place went while it moved): past this, the
    // move goes on without it rather than leave the chat half moved, deaf to clicks and to Ctrl+N.
    const bool late = std::chrono::steady_clock::now() - move.began > std::chrono::milliseconds(1500);
    if (move.stage == 1) {
        const auto leaving = std::find_if(encore_previews_.begin(), encore_previews_.end(), [&](const auto& preview) {
            return preview.thread == move.from;
        });
        if (leaving != encore_previews_.end() && leaving->settle > 0 && Rwidget_is_valid(leaving->scroll) && !late) return;
        const auto remembered = encore_scroll_memory_.find(move.to);
        const float offset = remembered == encore_scroll_memory_.end() ? -1.0f : remembered->second;
        Rwidget_set_opacity(id("chat.frame"), 0.004f);  // not 0: a widget at 0 is not drawn, and its text comes back faint for a frame
        if (!switch_chat(move.to)) {
            // The switch was refused (a task in a worktree): the live chat stays where it was.
            Rwidget_set_opacity(id("chat.frame"), 1.0f);
            if (auto* group = encore_.active_group()) encore_show(*group, current_thread_id_);
            save_encore();
            move = {};
            encore_layout(true);
            refresh_encore_sidebar();
            return;
        }
        move.stage = 2;
        move.began = std::chrono::steady_clock::now();
        transcript_follow_frames_ = 0;
        encore_live_offset_ = offset;
        encore_live_frames_ = 8;
        encore_layout();
        return;
    }
    if (move.stage == 2) {
        if (encore_live_frames_ > 0 && !late) return;
        if (late) {
            encore_live_frames_ = 0;
            encore_live_offset_ = -1.0f;
            Rwidget_set_opacity(id("transcript.scroll"), 1.0f);
        }
        // The live chat appears in the same frame the place over it goes: they are drawn alike,
        // so the swap shows nothing.
        Rwidget_set_opacity(id("chat.frame"), 1.0f);
        // Another chat of the same place glides in from the side of its tab, as the tab's glue
        // goes there, instead of replacing the conversation in one frame.
        if (move.slide != 0 && !Raccessibility_get_reduce_motion()) {
            Rwidget_play_transition(id("transcript.overlay"), move.slide > 0 ? R_TRANSITION_SLIDE_LEFT : R_TRANSITION_SLIDE_RIGHT, 0.0f);
        }
        const auto arriving = std::find_if(encore_previews_.begin(), encore_previews_.end(), [&](const auto& preview) {
            return preview.thread == move.to;
        });
        if (arriving != encore_previews_.end()) {
            if (Rwidget_is_valid(arriving->frame)) Rwidget_destroy(arriving->frame);
            encore_previews_.erase(arriving);
        }
        const int next_slot = move.next_slot, next_index = move.next_index;
        move = {};
        refresh_encore_sidebar();
        threads_dirty_ = true;
        Rwidget_focus(id("composer"));
        if (next_slot >= 0) encore_focus(next_slot, next_index);
    }
}

// -1 while the reader is at the end (the place keeps following it), else the offset from the top.
float App::encore_scroll_state(Rid scroll) const {
    if (!Rwidget_is_valid(scroll) || Rwidget_get_child_count(scroll) == 0) return -1.0f;
    float x = 0.0f, y = 0.0f, rx = 0.0f, ry = 0.0f, width = 0.0f, height = 0.0f, content_w = 0.0f, content_h = 0.0f;
    Rscroll_box_get_offset(scroll, &x, &y);
    Rwidget_get_rect(scroll, &rx, &ry, &width, &height);
    Rwidget_get_rect(Rwidget_get_child(scroll, 0), &x, &ry, &content_w, &content_h);
    const float range = content_h - height;
    if (range <= 0.0f || y >= range - 24.0f) return -1.0f;
    // The offset from the top, in pixels: a place and the live chat draw the same messages with
    // the same pieces, so the same offset is the same line. (A share of the range drifted by a
    // few pixels whenever the two totals differed below what was being read.)
    return std::max(0.0f, y);
}

void App::encore_scroll_to(Rid scroll, float share) {  // share: the offset from encore_scroll_state, or -1 for the end
    if (!Rwidget_is_valid(scroll)) return;
    // A chat put back where it was read is not a scroll to watch: it is drawn there at once.
    if (share < 0.0f) {
        Rscroll_box_scroll_to_end(scroll);
        Rscroll_box_skip_motion(scroll);
        return;
    }
    if (Rwidget_get_child_count(scroll) == 0) return;
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f, content_w = 0.0f, content_h = 0.0f;
    Rwidget_get_rect(scroll, &x, &y, &width, &height);
    Rwidget_get_rect(Rwidget_get_child(scroll, 0), &x, &y, &content_w, &content_h);
    Rscroll_box_set_offset(scroll, 0.0f, std::clamp(share, 0.0f, std::max(0.0f, content_h - height)));
    Rscroll_box_skip_motion(scroll);
}

// Opens a dropped chat: on a place (stacked there) or, with slot -1, in a place of its own.
void App::encore_drop(const std::string& thread, int slot) {
    if (thread.empty()) return;
    if (!encore_.on) {
        auto* group = encore_.active_group();
        if (!group) group = &encore_.create_group("");
        if (!encore_show(*group, ensure_current_thread())) encore_open(*group, current_thread_id_);
        encore_.on = true;
        set_active_view(id("center.tabs"), 0);
    }
    auto& group = *encore_.active_group();
    // Dropped back on the place it is in: it is shown there, nothing moves.
    if (slot >= 0 && encore_slot_of(group, thread) == slot) {
        const auto& threads = group.slots[static_cast<size_t>(slot)].threads;
        encore_focus(slot, static_cast<int>(std::find(threads.begin(), threads.end(), thread) - threads.begin()));
        return;
    }
    if (slot < 0) encore_open(group, thread);
    else encore_stack(group, slot, thread);
    save_encore();
    encore_focus(group.focus, -1);
}

void App::encore_close(int slot) {
    auto* group = encore_.active_group();
    if (!group || slot < 0 || slot >= static_cast<int>(group->slots.size())) return;
    encore_take_out(group->slots[static_cast<size_t>(slot)].shown());
}

void App::encore_take_out(const std::string& chat) {
    // (a copy: the name given is often the place's own, which goes with the chat)
    const std::string thread = chat;
    auto* group = encore_.active_group();
    if (!group || encore_slot_of(*group, thread) < 0) return;
    encore_remove(*group, thread);
    save_encore();
    if (group->slots.empty()) {
        leave_encore();
        return;
    }
    // Closing the live chat puts the next focused one on screen; its run, if any, keeps going.
    if (thread == current_thread_id_) encore_focus(group->focus, -1);
    else {
        encore_layout();
        refresh_encore_sidebar();
    }
    set_status("Taken out of the side-by-side view · the chat stays in Recent chats");
}

// Fills the screen with one chat: Encore closes on it, the others keep their places for later.
void App::encore_maximize(int slot) {
    auto* group = encore_.active_group();
    if (!group || slot < 0 || slot >= static_cast<int>(group->slots.size())) return;
    if (slot != group->focus) encore_focus(slot, -1);
    leave_encore();
}

void App::encore_open_selection(bool stack) {
    if (encore_thread_selection_.empty()) return;
    const auto selection = std::exchange(encore_thread_selection_, {});
    if (!encore_.on) {
        auto* group = encore_.active_group();
        if (!group) group = &encore_.create_group("");
        if (!encore_show(*group, ensure_current_thread())) encore_open(*group, current_thread_id_);
        encore_.on = true;
        set_active_view(id("center.tabs"), 0);
    }
    auto& group = *encore_.active_group();
    const int target = group.focus;
    for (const auto& thread : selection) {
        if (stack) encore_stack(group, target, thread);
        else encore_open(group, thread);
    }
    save_encore();
    encore_focus(group.focus, -1);
    refresh_thread_selection();
    threads_dirty_ = true;
}

void App::encore_activate_group(const std::string& group_id) {
    if (encore_.active == group_id && encore_.on) return;
    encore_.active = group_id;
    auto* group = encore_.active_group();
    if (!group) return;
    if (group->slots.empty()) encore_open(*group, ensure_current_thread());
    encore_.on = true;
    save_encore();
    set_active_view(id("center.tabs"), 0);
    encore_focus(group->focus, -1);
}

void App::encore_new_group() {
    auto& group = encore_.create_group("");
    // A new group starts with a new chat, so the current group keeps its places.
    save_thread();
    if (lead_process_->running() || wiki_process_->running()) {
        if (!active_mission_id_.empty()) {
            set_status("This chat is working in a worktree · finish it before starting a group");
            encore_.remove_group(group.id);
            return;
        }
        detach_run(true);
    }
    new_thread();
    encore_open(group, ensure_current_thread());
    encore_.on = true;
    save_encore();
    set_active_view(id("center.tabs"), 0);
    encore_layout();
    refresh_encore_sidebar();
    set_status(group.name + " · drag chats here from Recent chats");
}

// New chat in Encore opens a place of its own beside the others, which keep their chats. With all
// four places taken it is stacked on the focused place, where the chat it covers stays a tab away.
void App::encore_new_chat() {
    auto* group = encore_.active_group();
    if (!encore_.on || !group || group->slots.empty()) {
        new_thread();
        return;
    }
    // In a Solo session a new chat first says where it works.
    if (solo_.solo) return solo_new_chat(false);
    encore_add_chat(false);
}

// A new chat on the wall: in a place of its own while there is room (or stacked on the one in
// focus when asked, or when the four places are taken). Returns the chat, or "" when it was refused.
std::string App::encore_add_chat(bool stack) {
    auto* group = encore_.active_group();
    if (!encore_.on || !group || group->slots.empty() || encore_switch_.stage != 0) return {};
    const bool running = lead_process_->running() || wiki_process_->running();
    // Even beside an empty chat: asking for another place means wanting one.
    if (running && !active_mission_id_.empty()) {
        set_status("This chat is working in a worktree · finish it before starting a chat beside it");
        return {};
    }
    static int sequence = 0;
    const auto thread = "thread-" + std::to_string(std::time(nullptr)) + "-n" + std::to_string(++sequence);
    if (solo_.solo && !solo_next_folder_.empty()) {
        solo_.set_folder(thread, solo_next_folder_);
        try {
            solo_.save();
        } catch (const std::exception&) {
        }
    }
    const bool full = static_cast<int>(group->slots.size()) >= kEncoreMaxSlots;
    if (full || stack) encore_stack(*group, group->focus, thread);
    else encore_open(*group, thread);
    save_encore();
    encore_focus(group->focus, -1);
    return thread;
}

void App::encore_delete_group(const std::string& group_id) {
    encore_.remove_group(group_id);
    save_encore();
    encore_layout();
    refresh_encore_sidebar();
    set_status("Group removed · its chats stay in Recent chats");
}

// What a chat is doing, for its place and its sidebar dot: the text and a colour role.
App::EncoreState App::encore_state(const std::string& thread) const {
    EncoreState state;
    // A chat whose harness is open in its terminal stands as the harness says it does.
    if (const auto found = thread.empty() ? harness_shells_.end() : harness_shells_.find(harness_place(thread)); found != harness_shells_.end()) {
        const auto& one = found->second;
        if (one.state == "running") return {"Running", R_COLOR_ACCENT, true};
        if (one.state == "waiting") return {"● Needs you", R_COLOR_WARNING, false};
        if (one.state == "done") return {"● Landed · unread", R_COLOR_SUCCESS, false};
        if (one.shown && thread == current_thread_id_) return {"In its terminal", R_COLOR_TEXT_PLACEHOLDER, false, true};
    }
    if (thread == current_thread_id_) {
        if (lead_process_->running()) {
            const auto seconds = static_cast<int>(std::chrono::duration<double>(std::chrono::steady_clock::now() - run_started_).count());
            return {"Running · " + clock_label(seconds), R_COLOR_ACCENT, true};
        }
        if (wiki_process_->running()) return {"Reviewing knowledge", R_COLOR_ACCENT, true};
        if (last_run_failed_) return {"● Lost signal", R_COLOR_DANGER, false};
        for (auto it = thread_messages_.rbegin(); it != thread_messages_.rend(); ++it) {
            if (it->user) break;
            if (it->has_close || it->role != "ORCHESTRATOR") continue;
            if (asks_question(it->text)) return {"● Needs you", R_COLOR_WARNING, false};
            break;
        }
        return thread_messages_.empty() ? EncoreState{"New", R_COLOR_TEXT_PLACEHOLDER, false} : landed_state(thread_messages_);
    }
    const auto run = std::find_if(encore_runs_.begin(), encore_runs_.end(), [&](const auto& item) {
        return item->root == workspace_.root() && item->thread_id == thread;
    });
    if (run != encore_runs_.end()) {
        const auto& background = **run;
        if (!background.finished) {
            const auto seconds = static_cast<int>(std::chrono::duration<double>(std::chrono::steady_clock::now() - background.started).count());
            return {(background.curating ? "Reviewing · " : "Running · ") + clock_label(seconds), R_COLOR_ACCENT, true};
        }
        if (background.failed) return {"● Lost signal", R_COLOR_DANGER, false};
        const auto digest = digest_run(background.events);
        if (!digest.messages.empty() && asks_question(digest.messages.back().text)) return {"● Needs you", R_COLOR_WARNING, false};
        return {"● Landed · unread", R_COLOR_SUCCESS, false};
    }
    const auto* saved = thread_store_.find(thread);
    if (!saved || saved->messages.empty()) return {"New", R_COLOR_TEXT_PLACEHOLDER, false};
    if (saved->failed) return {"● Lost signal", R_COLOR_DANGER, false};
    for (auto it = saved->messages.rbegin(); it != saved->messages.rend(); ++it) {
        if (it->user) break;
        if (it->has_close || it->role != "ORCHESTRATOR") continue;
        if (asks_question(it->text)) return {"● Needs you", R_COLOR_WARNING, false};
        break;
    }
    return landed_state(saved->messages);
}

// "Landed" says a run finished, not what came of it: its last run's checks put a sign before the
// word, as the Stage's health rows do. A run that changed nothing keeps the plain dot.
App::EncoreState App::landed_state(const std::vector<ThreadMessage>& messages) const {
    const ThreadRunClose* close = nullptr;
    for (auto it = messages.rbegin(); it != messages.rend() && !close; ++it) if (it->has_close) close = &it->close;
    const auto* checkpoint = close && !close->checkpoint_id.empty() ? checkpoint_store_.find(close->checkpoint_id) : nullptr;
    // Only what a build can prove asks for one: a picture, a document or a note that a run left is simply landed.
    const bool named = (close && !close->files.empty()) || (checkpoint && !checkpoint->changes.empty());
    const bool code = (close && std::any_of(close->files.begin(), close->files.end(), [](const TurnFile& file) { return path_needs_proof(file.path); })) ||
                      (checkpoint && std::any_of(checkpoint->changes.begin(), checkpoint->changes.end(), [](const auto& change) { return path_needs_proof(change.path); }));
    const bool changed = named ? code : (close && close->changed_files > 0);
    if (checkpoint && checkpoint->status != "restored") {
        const auto proof = prove(checkpoint->checks);
        if (proof.failing >= 0) return {"✕ Landed · a check failed", R_COLOR_DANGER, false, true};
        if (proof.any()) return {"✓ Landed · checked", R_COLOR_SUCCESS, false, true};
    }
    if (changed && (!project_store_.known() || project_store_.builds())) return {"! Landed · not built", R_COLOR_WARNING, false, true};
    return {"● Landed", R_COLOR_SUCCESS, false, true};
}

std::string App::encore_title(const std::string& thread) const {
    if (thread == current_thread_id_ && !run_title_.empty()) return run_title_;
    if (const auto* saved = thread_store_.find(thread); saved && !saved->title.empty()) return saved->title;
    for (const auto& run : encore_runs_) if (run->thread_id == thread && !run->title.empty()) return run->title;
    return "New chat";
}

void App::colour_label(Rid label, int role) {
    Rwidget_set_color_role(label, R_COLOR_TEXT, static_cast<RColorRole>(role), 1.0f);
}

Rid App::encore_icon_button(Rid parent, const char* icon, const char* tooltip, int slot, void (*clicked)(Rid, void*)) {
    const auto button = Rwidget_add_child(parent, controls::button("", controls::Button::Chrome));
    Rwidget_set_size(button, 28.0f, 28.0f);
    Rwidget_set_metric(button, R_METRIC_PADDING_X, 0.0f);
    Rwidget_set_metric(button, R_METRIC_PADDING_Y, 0.0f);
    Rwidget_set_tooltip(button, tooltip);
    Rwidget_set_accessible_name(button, tooltip);
    Rslot_set_valign(button, R_VALIGN_CENTER);
    Rslot_set_padding(button, 0, 6, 0, 0);
    const auto glyph = Rwidget_add_child(button, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(glyph, 13.0f, 13.0f);
    Rwidget_set_hit_testable(glyph, R_FALSE);
    Rwidget_set_accessible_hidden(glyph, R_TRUE);
    Rimage_set_tint_text(glyph, R_TRUE);
    controls::quiet_glyph(button, glyph);
    Rslot_set_halign(glyph, R_HALIGN_CENTER);
    Rslot_set_valign(glyph, R_VALIGN_CENTER);
    if (const auto texture = icon_texture(icon); Rtexture_is_valid(texture)) Rimage_set_texture(glyph, texture);
    Rwidget_set_user_handle(button, reinterpret_cast<void*>(pack(slot)));
    Rbutton_set_clicked_callback(button, clicked, this);
    return button;
}

// The header of a place: its key, the chats stacked there (the shown one first in weight), what
// the shown chat is doing, and Fill / Close. Shared by the live place and the previews.
Rid App::build_encore_header(Rid header, int slot, bool live) {
    Rwidget_clear_children(header);
    const auto* group = encore_.active_group();
    if (!group || slot >= static_cast<int>(group->slots.size())) return R_INVALID_ID;
    const auto& place = group->slots[static_cast<size_t>(slot)];
    encore_glue_[static_cast<size_t>(slot)].others.clear();
    // (The place's key used to stand here on a keycap; the outline says which place is live, and Alt+1…4 still go to them.)
    // Room for the folder tab's left foot.
    const auto lead = Rwidget_add_child(header, Rwidget_create(R_WIDGET_OVERLAY));   // (nothing is drawn: a Border here showed as a line)
    Rwidget_set_size(lead, 2.0f, 1.0f);
    Rwidget_set_hit_testable(lead, R_FALSE);
    Rwidget_set_accessible_hidden(lead, R_TRUE);
    // What the band has room for. Its buttons and its state are said whole; the folder takes a third
    // at most when it does not all fit, and the chats' names share what is left, each cut with "…"
    // (a name used to be cut mid-letter under the folder, and the buttons ran over the state).
    float band_x = 0.0f, band_y = 0.0f, band_width = 0.0f, band_height = 0.0f;
    Rwidget_get_rect(header, &band_x, &band_y, &band_width, &band_height);
    if (band_width < 120.0f) band_width = 520.0f;   // (not laid out yet: pump_encore builds it again at its real width)
    encore_band_widths_[header] = band_width;
    const auto band_state = brief_state(encore_state(place.shown()).text, group->slots.size());
    const bool band_changes = solo_.solo && solo_where(place.shown()).find(" · ") != std::string::npos && solo_.folders.count(place.shown());
    std::string band_where = solo_.solo ? solo_where(place.shown()) : std::string();
    float band_left = band_width - 2.0f - (text_width(band_state, 12) + 12.0f) - 68.0f - 8.0f * (solo_.solo ? (band_changes ? 7.0f : 6.0f) : 4.0f) - 12.0f;
    if (solo_.solo) band_left -= 61.0f + 28.0f + (band_changes ? 28.0f : 0.0f);
    float names_wide = 0.0f;
    for (const auto& thread : place.threads) names_wide += text_width(shortened(encore_title(thread), place.threads.size() > 1 ? 22 : 40), 13) + 30.0f;
    if (solo_.solo && names_wide + text_width(band_where, 12) > band_left) {
        const float most = std::max(64.0f, band_left * 0.34f);
        if (const auto dot = band_where.find(" · "); dot != std::string::npos && text_width(band_where, 12) > most) {
            // The folder first, then as much of the branch as there is room for.
            const auto folder = fitted(band_where.substr(0, dot), 12, most * 0.6f), branch = band_where.substr(dot + std::string(" · ").size());
            const float rest = most - text_width(folder + " · ", 12);
            band_where = rest >= 40.0f ? folder + " · " + fitted(branch, 12, rest) : fitted(band_where.substr(0, dot), 12, most);
        } else band_where = fitted(band_where, 12, most);
    }
    const float name_room = std::max(36.0f, (band_left - (solo_.solo ? text_width(band_where, 12) : 0.0f)) / static_cast<float>(std::max<size_t>(1, place.threads.size())) - 30.0f);
    const auto tabs = Rwidget_add_child(header, Rwidget_create(R_WIDGET_HBOX));
    // Room for the folder tab's feet (9 each side, paint_encore_glue) between neighbours.
    Rpanel_set_spacing(tabs, 10);
    Rslot_set_fill(tabs, 1);
    // A narrow place cuts its chats' names at the state rather than writing over it.
    Rwidget_set_clipping(tabs, R_TRUE);
    Rslot_set_valign(tabs, R_VALIGN_CENTER);
    Rwidget_set_accessible_name(tabs, "Chats in this place");
    for (size_t i = 0; i < place.threads.size(); ++i) {
        const auto& thread = place.threads[i];
        const bool shown = static_cast<int>(i) == place.top;
        if (encore_renaming_ == thread) {
            const auto input = Rwidget_add_child(tabs, Rwidget_create(R_WIDGET_TEXT_INPUT));
            Rwidget_set_size(input, 240.0f, 32.0f);
            encore_glue_[static_cast<size_t>(slot)].cell = input;
            Rtext_input_set_text(input, encore_title(thread).c_str());
            Rtext_input_select_all(input);
            Rwidget_set_accessible_name(input, "Name of this chat");
            Rwidget_set_tooltip(input, "Enter saves the name · Esc keeps the old one");
            Rtext_input_set_committed_callback(input, [](Rid, const char* text, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string name = text ? text : "";
                const auto thread = std::exchange(app.encore_renaming_, {});
                app.encore_pending_.push_back([&app, thread, name] {
                    app.rename_thread(thread, name);
                    for (auto& run : app.encore_runs_) if (run->thread_id == thread) run->title = name;
                    app.encore_header_dirty_ = true;
                    // A place other than the live one draws its own header.
                    if (thread != app.current_thread_id_) app.encore_layout();
                    app.refresh_encore_sidebar();
                });
            }, this);
            Rwidget_set_event_callback(input, [](Rid, const REvent* event, void* user) -> int {
                auto& app = *static_cast<App*>(user);
                if (event->type == R_EVENT_KEY_DOWN && event->key == R_KEY_ESCAPE) {
                    const auto thread = std::exchange(app.encore_renaming_, {});
                    app.encore_header_dirty_ = true;
                    if (thread != app.current_thread_id_) app.encore_pending_.push_back([&app] { app.encore_layout(); });
                    return R_TRUE;
                }
                return R_FALSE;
            }, this);
            Rwidget_focus(input);
            continue;
        }
        // A tab is its name on the band. The shown one sits on a folder tab joined to the chat
        // below (paint_encore_glue); the others are muted, with a dot when they have news
        // (working, waiting on you, landed unread, lost).
        const bool stacked = place.threads.size() > 1;
        const auto cell = Rwidget_add_child(tabs, Rwidget_create(R_WIDGET_OVERLAY));
        Rwidget_set_size(cell, -1.0f, 32.0f);
        Rslot_set_valign(cell, R_VALIGN_CENTER);
        if (shown) encore_glue_[static_cast<size_t>(slot)].cell = cell;
        const auto tab = Rwidget_add_child(cell, controls::button("", controls::Button::Flat));
        Rwidget_set_metric(tab, R_METRIC_PADDING_X, 10.0f);
        Rwidget_set_metric(tab, R_METRIC_CORNER_RADIUS, 9.0f);
        Rwidget_set_size(tab, -1.0f, 27.0f);
        Rslot_set_valign(tab, R_VALIGN_BOTTOM);
        // No hover ground of its own: the band paints a folder tab under it (paint_encore_glue).
        Rwidget_set_color(tab, R_COLOR_CONTROL_HOVERED, 0.0f, 0.0f, 0.0f, 0.0f);
        Rwidget_set_color(tab, R_COLOR_CONTROL_PRESSED, 0.0f, 0.0f, 0.0f, 0.0f);
        if (!shown) encore_glue_[static_cast<size_t>(slot)].others.emplace_back(cell, tab);
        const auto face = Rwidget_add_child(tab, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(face, 7);
        Rwidget_set_hit_testable(face, R_FALSE);
        Rslot_set_valign(face, R_VALIGN_CENTER);
        if (!shown) {
            const auto news = encore_state(thread);
            if (news.role != R_COLOR_TEXT_PLACEHOLDER && !news.read) {
                const auto dot = Rwidget_add_child(face, Rwidget_create(R_WIDGET_BORDER));
                Rwidget_set_size(dot, 6.0f, 6.0f);
                Rborder_set_corner_radius(dot, 3, 3, 3, 3);
                Rwidget_set_hit_testable(dot, R_FALSE);
                Rwidget_set_accessible_hidden(dot, R_TRUE);
                Rslot_set_valign(dot, R_VALIGN_CENTER);
                Rwidget_set_color_role(dot, R_COLOR_PANEL, static_cast<RColorRole>(news.role), 1.0f);
            }
        }
        const auto name = Rwidget_add_child(face, Rlabel_create(fitted(shortened(encore_title(thread), stacked ? 22 : 40), 13, name_room).c_str()));
        Rlabel_set_text_size(name, 13);
        Rwidget_set_hit_testable(name, R_FALSE);
        Rslot_set_valign(name, R_VALIGN_CENTER);
        if (!shown) Rwidget_set_class(name, "muted");
        Rwidget_set_tooltip(tab, live && shown ? "Click to rename (F2) · right-click for more" : "Show this chat here · right-click for more");
        Rwidget_set_event_callback(tab, [](Rid button, const REvent* event, void* user) -> int {
            auto& app = *static_cast<App*>(user);
            if (event->type != R_EVENT_MOUSE_DOWN || event->button != R_MOUSE_RIGHT) return app.encore_chat_drag(button, event);
            app.encore_chat_menu_at(slot_of_handle(button), index_of_handle(button), event->x, event->y);
            return R_TRUE;
        }, this);
        Rwidget_set_accessible_name(tab, encore_title(thread).c_str());
        Rwidget_set_user_handle(tab, reinterpret_cast<void*>(pack(slot, static_cast<int>(i))));
        if (live && shown) {
            Rbutton_set_clicked_callback(tab, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                app.encore_renaming_ = app.current_thread_id_;
                app.encore_header_dirty_ = true;
                static_cast<void>(button);
            }, this);
        } else {
            Rbutton_set_clicked_callback(tab, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const int slot = slot_of_handle(button), index = index_of_handle(button);
                app.encore_pending_.push_back([&app, slot, index] { app.encore_focus(slot, index); });
            }, this);
        }
    }
    // In a Solo session each chat says where it works; the one in focus, before its first word, can be given another folder.
    if (solo_.solo) {
        const auto where = Rwidget_add_child(header, controls::button("", controls::Button::Flat));
        Rwidget_set_size(where, -1.0f, 24.0f);
        Rslot_set_valign(where, R_VALIGN_CENTER);
        Rslot_set_padding(where, 4, 4, 0, 0);
        // Its mark and its words by hand, at the size and on the line of the state beside it.
        const auto face = Rwidget_add_child(where, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(face, 6.0f);
        Rwidget_set_hit_testable(face, R_FALSE);
        Rslot_set_halign(face, R_HALIGN_CENTER);
        Rslot_set_valign(face, R_VALIGN_CENTER);
        Rslot_set_padding(face, 8, 0, 8, 0);
        const auto mark = Rwidget_add_child(face, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(mark, 15.0f, 15.0f);
        Rslot_set_valign(mark, R_VALIGN_CENTER);
        const bool in_folder = solo_.folders.count(place.shown()) != 0;
        const auto key = "solo.where." + std::to_string(slot);
        bind_moving_icon(mark, where, key, in_folder ? "files" : "scratch");
        moving_icons_[key].accent = !in_folder;
        // (cut to the band's room above; the tooltip says the whole folder and its branch)
        std::string branch;
        if (const auto whole = solo_where(place.shown()); whole.find(" · ") != std::string::npos) branch = whole.substr(whole.find(" · ") + std::string(" · ").size());
        const auto words = Rwidget_add_child(face, Rlabel_create(band_where.c_str()));
        Rlabel_set_text_size(words, 12);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        Rwidget_set_tooltip(where, ("Works in " + solo_.folder(place.shown()).string() + (branch.empty() ? "" : " · on " + branch)).c_str());
        Rwidget_set_accessible_name(where, ("Works in " + solo_where(place.shown())).c_str());
        Rwidget_set_user_handle(where, reinterpret_cast<void*>(pack(slot, place.top)));
        Rbutton_set_clicked_callback(where, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const int slot = slot_of_handle(button);
            app.encore_pending_.push_back([&app, slot] {
                const auto* group = app.encore_.active_group();
                if (!group || slot >= static_cast<int>(group->slots.size())) return;
                app.open_solo_picker(group->slots[static_cast<size_t>(slot)].shown(), false);
            });
        }, this);
    }
    // In solo, the chat's harness itself in the place of the talk (the screens and commands a composer cannot show).
    if (solo_.solo) {
        const auto open = Rwidget_add_child(header, controls::button("", controls::Button::Flat));
        Rwidget_set_size(open, 28.0f, 24.0f);
        Rwidget_set_metric(open, R_METRIC_PADDING_X, 0.0f);
        Rslot_set_valign(open, R_VALIGN_CENTER);
        Rslot_set_padding(open, 0, 4, 0, 0);
        const auto mark = Rwidget_add_child(open, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(mark, 15.0f, 15.0f);
        Rwidget_set_hit_testable(mark, R_FALSE);
        Rslot_set_halign(mark, R_HALIGN_CENTER);
        Rslot_set_valign(mark, R_VALIGN_CENTER);
        bind_moving_icon(mark, open, "solo.harness." + std::to_string(slot), "terminal");
        Rwidget_set_tooltip(open, "This chat's harness itself, here in the place of the talk, and back (Alt+T)");
        Rwidget_set_accessible_name(open, "This chat's harness, or its talk");
        Rwidget_set_user_handle(open, reinterpret_cast<void*>(pack(slot, place.top)));
        Rbutton_set_clicked_callback(open, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const int slot = slot_of_handle(button);
            app.encore_pending_.push_back([&app, slot] {
                const auto* group = app.encore_.active_group();
                if (!group || slot >= static_cast<int>(group->slots.size())) return;
                const auto& place = group->slots[static_cast<size_t>(slot)];
                const auto thread = place.shown();
                // (the terminal is in the pane of the chat in focus: a chat beside comes into focus first)
                if (thread != app.current_thread_id_) app.encore_focus(slot, place.top);
                app.encore_pending_.push_back([&app, thread] { if (thread == app.current_thread_id_) app.solo_open_harness(thread); });
            });
        }, this);
    }
    // In solo, a chat in a repository shows what that folder has changed since its last commit.
    if (solo_.solo && solo_where(place.shown()).find(" · ") != std::string::npos && solo_.folders.count(place.shown())) {
        const auto changes = Rwidget_add_child(header, controls::button("", controls::Button::Flat));
        Rwidget_set_size(changes, 28.0f, 24.0f);
        Rwidget_set_metric(changes, R_METRIC_PADDING_X, 0.0f);
        Rslot_set_valign(changes, R_VALIGN_CENTER);
        Rslot_set_padding(changes, 0, 4, 0, 0);
        const auto mark = Rwidget_add_child(changes, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(mark, 15.0f, 15.0f);
        Rwidget_set_hit_testable(mark, R_FALSE);
        Rslot_set_halign(mark, R_HALIGN_CENTER);
        Rslot_set_valign(mark, R_VALIGN_CENTER);
        bind_moving_icon(mark, changes, "solo.changes." + std::to_string(slot), "review");
        Rwidget_set_tooltip(changes, "What this folder has changed since its last commit");
        Rwidget_set_accessible_name(changes, ("Changes in " + solo_where(place.shown())).c_str());
        Rwidget_set_user_handle(changes, reinterpret_cast<void*>(pack(slot, place.top)));
        Rbutton_set_clicked_callback(changes, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const int slot = slot_of_handle(button);
            app.encore_pending_.push_back([&app, slot] {
                const auto* group = app.encore_.active_group();
                if (!group || slot >= static_cast<int>(group->slots.size())) return;
                app.solo_show_changes(group->slots[static_cast<size_t>(slot)].shown());
            });
        }, this);
    }
    const auto state = encore_state(place.shown());
    const auto label = Rwidget_add_child(header, Rlabel_create(brief_state(state.text, group->slots.size()).c_str()));
    Rwidget_set_tooltip(label, state.text.c_str());
    Rlabel_set_text_size(label, 12);
    Rslot_set_valign(label, R_VALIGN_CENTER);
    Rslot_set_padding(label, 8, 6, 4, 0);
    colour_label(label, state.role);
    encore_icon_button(header, "panels", "Fill the screen with this chat", slot, [](Rid button, void* user) {
        auto& app = *static_cast<App*>(user);
        const int slot = slot_of_handle(button);
        app.encore_pending_.push_back([&app, slot] { app.encore_maximize(slot); });
    });
    encore_icon_button(header, "close", "Take this chat out of the side-by-side view", slot, [](Rid button, void* user) {
        auto& app = *static_cast<App*>(user);
        const int slot = slot_of_handle(button);
        app.encore_pending_.push_back([&app, slot] { app.encore_close(slot); });
    });
    return label;
}

void App::style_encore_frame(Rid frame, bool focused) {
    const auto content = Rwindow_get_content(window_);
    // (at most 0.62, whatever the theme gives its panels: read here, so encore_layout styles it again with a new one)
    float fill[4];
    Rwidget_get_color(content, R_COLOR_PANEL, &fill[0], &fill[1], &fill[2], &fill[3]);
    Rborder_set_background(frame, fill[0], fill[1], fill[2], std::min(fill[3], 0.62f));
    Rborder_set_outline_role(frame, 1, focused ? R_COLOR_ACCENT : R_COLOR_BORDER, focused ? 0.7f : 1.0f);
    Rborder_set_corner_radius(frame, 8, 8, 8, 8);
}

// A place's header band is painted by paint_encore_glue: a recessed strip with the shown chat's
// folder tab rising out of the chat below it.
void App::style_encore_band(Rid band, bool live) {
    static_cast<void>(live);
    Rborder_set_background(band, 0.0f, 0.0f, 0.0f, 0.0f);
    Rborder_set_corner_radius(band, 8, 8, 0, 0);
}

// The painter behind a band's tabs; band holds an Overlay whose first child this is.
Rid App::add_encore_glue(Rid stage, int slot) {
    const auto glue = Rwidget_add_child(stage, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_hit_testable(glue, R_FALSE);
    Rwidget_set_accessible_hidden(glue, R_TRUE);
    Rslot_set_halign(glue, R_HALIGN_FILL);
    Rslot_set_valign(glue, R_VALIGN_FILL);
    Rwidget_set_user_handle(glue, reinterpret_cast<void*>(pack(slot)));
    Rcustom_set_paint_callback(glue, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_encore_glue(widget, painter, width, height);
    }, this);
    return glue;
}

namespace {

// One colour laid over another, as the eye sees it: (a over b), opaque.
void blend_over(const float* a, const float* b, float alpha, float* out) {
    for (int i = 0; i < 3; ++i) out[i] = a[i] * alpha + b[i] * (1.0f - alpha);
    out[3] = 1.0f;
}

} // namespace

void App::paint_encore_glue(Rid widget, RPainter* painter, float width, float height) {
    const int slot = slot_of_handle(widget);
    if (slot < 0 || slot >= static_cast<int>(encore_glue_.size())) return;
    auto& glue = encore_glue_[static_cast<size_t>(slot)];
    const auto content = Rwindow_get_content(window_);
    float panel[4], ground[4], edge[4];
    Rwidget_get_color(content, R_COLOR_PANEL, &panel[0], &panel[1], &panel[2], &panel[3]);
    Rwidget_get_color(content, R_COLOR_WINDOW, &ground[0], &ground[1], &ground[2], &ground[3]);
    Rwidget_get_color(content, R_COLOR_BORDER, &edge[0], &edge[1], &edge[2], &edge[3]);
    // The chat's own surface, as style_encore_frame lays it over the window, and the strip a shade
    // deeper so the tab reads as the near side of the place.
    float body[4], strip[4];
    blend_over(panel, ground, std::min(panel[3], 0.62f), body);
    const float light = 0.2126f * body[0] + 0.7152f * body[1] + 0.0722f * body[2];
    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    blend_over(black, body, light > 0.5f ? 0.06f : 0.30f, strip);

    constexpr float kRadius = 9.0f, kTop = 6.0f;
    // The place's outline as style_encore_frame draws it: the accent on the focused (live) place.
    const bool focused = widget == id("encore.header.glue");
    float outline[4];
    Rwidget_get_color(content, focused ? R_COLOR_ACCENT : R_COLOR_BORDER, &outline[0], &outline[1], &outline[2], &outline[3]);
    if (focused) outline[3] = 0.7f;
    const auto encore_outline = [&] {
        Rdraw_rect_outline(painter, 0.0f, 0.0f, width, height + 12.0f, 8.0f, 1.0f, outline[0], outline[1], outline[2], outline[3]);
    };
    Rdraw_push_clip_rect(painter, 0.0f, 0.0f, width, height);
    // Edge to edge, as the place's own corner; its outline is drawn again over it at the end
    // (encore_outline), so the corner is one curve at any scale.
    constexpr float kInset = 0.0f;

    // Where the tab should be: the shown chat's cell, as the band sees it.
    bool known = glue.left.started != 0;
    if (Rwidget_is_valid(glue.cell)) {
        float wx, wy, ww, wh, cx, cy, cw, ch;
        Rwidget_get_rect(widget, &wx, &wy, &ww, &wh);
        Rwidget_get_rect(glue.cell, &cx, &cy, &cw, &ch);
        if (cw > 1.0f) {
            const float left = cx - wx, right = left + cw;
            if (std::abs(left - glue.target_left) > 0.5f) {
                glue.rightward = left > glue.target_left;
                glue.target_left = left;
            }
            if (Raccessibility_get_reduce_motion()) {
                Rspring_set(&glue.left, left);
                Rspring_set(&glue.right, right);
            }
            // The edge in the direction of travel leaps ahead with a little give; the other one
            // follows smoothly, so the tab stretches across and then gathers itself in.
            Rdraw_spring(painter, &glue.left, left, glue.rightward ? R_MOTION_SMOOTH : R_MOTION_BOUNCY);
            Rdraw_spring(painter, &glue.right, right, glue.rightward ? R_MOTION_BOUNCY : R_MOTION_SMOOTH);
            known = true;
        }
    }
    if (!known) {
        Rdraw_rect(painter, 0.0f, 0.0f, width, height + 12.0f, 8.0f, strip[0], strip[1], strip[2], strip[3]);
        Rdraw_line(painter, kInset, height - 0.5f, (kInset) + width - 2.0f * kInset, height - 0.5f, 1.0f, edge[0], edge[1], edge[2], edge[3]);
        encore_outline();
        Rdraw_pop_clip_rect(painter);
        return;
    }
    const float left = glue.left.value, right = std::max(glue.right.value, left + 2.0f * kRadius);
    // The strip is laid around the shown chat's tab, never under it: the tab is the place's own
    // surface showing through, so it is seamless with the chat below on any theme, glass too.
    controls::strip_around_tab(painter, width, height, left, right, kTop, kRadius, 8.0f, strip);
    // The strip's lower edge, broken where the tab opens into the chat.
    Rdraw_line(painter, kInset, height - 0.5f, (kInset) + std::max(0.0f, left - kRadius - kInset), height - 0.5f, 1.0f, edge[0], edge[1], edge[2], edge[3]);
    Rdraw_line(painter, right + kRadius, height - 0.5f, (right + kRadius) + std::max(0.0f, width - kInset - right - kRadius), height - 0.5f, 1.0f, edge[0], edge[1], edge[2], edge[3]);
    // A hovered tab rises as the same folder tab, part of the way to the chat's surface, and the
    // edge under it fades as it does.
    float wx, wy, ww, wh;
    Rwidget_get_rect(widget, &wx, &wy, &ww, &wh);
    for (size_t i = 0; i < glue.others.size() && i < glue.hover.size(); ++i) {
        const auto [cell, button] = glue.others[i];
        if (!Rwidget_is_valid(cell) || !Rwidget_is_valid(button)) continue;
        const float lift = Rdraw_spring(painter, &glue.hover[i], Rwidget_is_hovered(button) ? 1.0f : 0.0f, R_MOTION_SNAPPY);
        if (lift < 0.02f) continue;
        float cx, cy, cw, ch;
        Rwidget_get_rect(cell, &cx, &cy, &cw, &ch);
        const float l = cx - wx, r = l + cw;
        float ghost[4];
        blend_over(body, strip, 0.6f * std::min(lift, 1.0f), ghost);
        // It rises from the band's foot: the last few units of the lift raise its top.
        const float sink = (1.0f - std::min(lift, 1.0f)) * 6.0f;
        // Never over the shown tab or its feet: a ghost beside it stops where they start.
        const float ghost_from = l < left ? 0.0f : right + kRadius, ghost_to = l < left ? left - kRadius : width;
        Rdraw_push_clip_rect(painter, ghost_from, 0.0f, std::max(0.0f, ghost_to - ghost_from), height);
        controls::folder_tab(painter, l, r, kTop + sink, height, kRadius, ghost);
        Rdraw_pop_clip_rect(painter);
        const float fade = 1.0f - std::min(lift, 1.0f);
        if (fade > 0.01f) Rdraw_line(painter, l - kRadius, height - 0.5f, (l - kRadius) + r - l + 2.0f * kRadius, height - 0.5f, 1.0f, edge[0], edge[1], edge[2], edge[3] * fade);
    }
    // The tab: rounded above, flaring into the chat below.
    controls::folder_tab_edge(painter, left, right, kTop + 0.5f, height - 0.5f, kRadius, 1.0f, edge);
    encore_outline();
    Rdraw_pop_clip_rect(painter);
}

// In a place the composer is docked at its foot under a line: flat, no card, the place's width.
void App::dock_composer(Rid shell, Rid line, bool docked) {
    Rwidget_set_class(shell, docked ? "composer composer-docked" : "composer");
    Rwidget_set_attribute(shell, "BorderWidth", docked ? "0" : "1");
    if (Rwidget_is_valid(line)) Rwidget_set_visibility(line, docked ? R_VISIBLE : R_COLLAPSED);
}

// A place that is not focused shows its whole conversation, as the live chat would: the same
// message cards, the closing line of each run, and, while its agent works in the background, the
// answer as it is written. Only the outline and the keyboard tell the focused place apart.
void App::build_encore_preview(int slot, int column, int row, Rid replaces) {
    const auto& place = encore_.active_group()->slots[static_cast<size_t>(slot)];
    const auto thread = place.shown();
    const auto frame = Rwidget_add_child(id("encore.grid"), Rwidget_create(R_WIDGET_BORDER));
    encore_set_cell(frame, column, row);
    style_encore_frame(frame, false);
    Rwidget_set_accessible_name(frame, encore_title(thread).c_str());
    Rwidget_set_user_handle(frame, reinterpret_cast<void*>(pack(slot)));
    EncorePreview preview;
    preview.frame = frame;
    preview.thread = thread;
    preview.slot = slot;
    preview.replaces = replaces;
    const auto box = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_VBOX));
    const auto band = Rwidget_add_child(box, Rwidget_create(R_WIDGET_BORDER));
    style_encore_band(band, false);
    const auto stage = Rwidget_add_child(band, Rwidget_create(R_WIDGET_OVERLAY));
    add_encore_glue(stage, slot);
    const auto header = Rwidget_add_child(stage, Rwidget_create(R_WIDGET_HBOX));
    Rwidget_set_size(header, -1.0f, 32.0f);
    Rpanel_set_spacing(header, 8);
    Rslot_set_padding(header, 6, 0, 4, 0);
    preview.header = header;
    preview.state = build_encore_header(header, slot, false);
    // The conversation scrolls under the band's edge (paint_encore_glue), never under the header.
    // The same nesting and measures as transcript.scroll / transcript.row / transcript in main.xml.
    const auto scroll = Rwidget_add_child(box, Rwidget_create(R_WIDGET_SCROLL_BOX));
    Rslot_set_fill(scroll, 1);
    const auto row_box = Rwidget_add_child(scroll, Rwidget_create(R_WIDGET_HBOX));
    Rslot_set_padding(row_box, 16, 24, 16, 24);
    const auto list = Rwidget_add_child(row_box, Rwidget_create(R_WIDGET_VBOX));
    Rwidget_set_max_size(list, 860, -1);
    Rslot_set_fill(list, 1);
    Rpanel_set_spacing(list, 16);
    preview.scroll = scroll;
    preview.row = row_box;
    // Hidden until it sits at its scroll position, so it never shows a jump.
    Rwidget_set_opacity(frame, 0.0f);
    preview.settle = 6;

    // The conversation: the live chat's own messages, saved ones, or those of a run working in the
    // background with its answers so far.
    std::vector<ThreadMessage> messages;
    std::string agent = "orchestrator";
    Harness harness = Harness::ClaudeCode;
    const DetachedRun* run = encore_run(thread);
    if (thread == current_thread_id_) {
        messages = thread_messages_;
        if (saw_delta_ && !reaction_open_ && !current_text_.empty()) messages.push_back({"ORCHESTRATOR", current_text_, false});
        agent = lead_agent_;
        harness = harness_;
    } else if (run) {
        messages = run->messages;
        auto digest = digest_run(run->events);
        if (!digest.reaction.empty()) {
            for (auto it = messages.rbegin(); it != messages.rend(); ++it) {
                if (it->user) { it->reaction = digest.reaction; break; }
            }
        }
        for (auto& message : digest.messages) {
            split_team_note(message.text);
            messages.push_back(std::move(message));
        }
        if (!run->agent.empty()) agent = run->agent;
        harness = run->harness;
    } else if (const auto* saved = thread_store_.find(thread)) {
        messages = saved->messages;
        if (!saved->agent.empty()) agent = saved->agent;
        harness = saved->harness;
    }
    // Cards as add_message draws them, and each run's close as render_run_close draws it.
    std::string previous_role;
    for (size_t i = 0; i < messages.size(); ++i) {
        const auto& message = messages[i];
        if (message.has_close) {
            render_run_close(message.close, i, false, list);
            previous_role.clear();
            continue;
        }
        const bool user = message.user;
        const auto card = Rwidget_add_child(list, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_user_handle(card, reinterpret_cast<void*>(user ? 1 : 0));
        Rborder_set_padding(card, user ? 12 : 4, user ? 12 : 0, user ? 12 : 4, user ? 12 : 0);
        const auto inner = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(inner, 8);
        const auto heading = add_message_heading(inner, message.role, thread_agent(thread));
        Rwidget_set_visibility(heading, user || previous_role == message.role ? R_COLLAPSED : R_VISIBLE);
        const auto body = Rwidget_add_child(inner, Rlabel_create(message.text.c_str()));
        Rlabel_set_text_size(body, 14);
        Rlabel_set_markdown(body, R_TRUE);
        Rlabel_set_wrap(body, R_TRUE);
        Rlabel_set_hug(body, user ? R_TRUE : R_FALSE);
        Rlabel_set_code_copy(body, R_TRUE);
        give_code_header(body);
        // The lead's answer carries Copy under it unless its run's close follows (it moves there).
        bool closed = false;
        for (size_t next = i + 1; next < messages.size(); ++next) {
            if (messages[next].user) break;
            if (messages[next].has_close) { closed = true; break; }
            if (messages[next].role == message.role) break;
        }
        if (!user && message.role == "ORCHESTRATOR" && !closed) {
            const auto copy = Rwidget_add_child(inner, controls::button("", controls::Button::Inline));
            Rwidget_set_size(copy, 26.0f, 26.0f);
            Rwidget_set_metric(copy, R_METRIC_PADDING_X, 0.0f);
            Rwidget_set_metric(copy, R_METRIC_PADDING_Y, 0.0f);
            Rwidget_set_hit_testable(copy, R_FALSE);
            Rslot_set_halign(copy, R_HALIGN_LEFT);
            Rslot_set_padding(copy, -6, 0, 0, 0);
            const auto glyph = Rwidget_add_child(copy, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(glyph, 15.0f, 15.0f);
            Rimage_set_tint_text(glyph, R_TRUE);
            Rwidget_set_opacity(glyph, 0.62f);
            Rslot_set_halign(glyph, R_HALIGN_CENTER);
            Rslot_set_valign(glyph, R_VALIGN_CENTER);
            if (Rtexture_is_valid(copy_icon_)) Rimage_set_texture(glyph, copy_icon_);
        }
        apply_message_style(card, user);
        if (user) {
            // The live chat's row under your message (add_user_message_footer) without its actions:
            // 28 tall, pulled 12 up. Without it the text moves when the place goes live.
            const auto row = Rwidget_add_child(list, Rwidget_create(R_WIDGET_HBOX));
            Rwidget_set_size(row, -1.0f, 28.0f);
            Rslot_set_halign(row, R_HALIGN_RIGHT);
            Rslot_set_padding(row, 0, -12, 0, 0);
            const auto mark = add_receipt(row, message.at);
            if (!message.reaction.empty()) make_reaction_mark(mark, message.reaction, thread_agent(thread), false);
        }
        previous_role = user ? std::string() : message.role;
        if (!user) preview.answer = body;
    }
    if (messages.empty()) {
        const auto empty = Rwidget_add_child(list, Rlabel_create("No messages yet · click to write the first one"));
        Rwidget_set_class(empty, "muted");
        Rlabel_set_wrap(empty, R_TRUE);
        Rlabel_set_text_size(empty, 14);
    }
    if (run && !run->finished && thread != current_thread_id_) {
        const auto steps = std::count_if(run->events.begin(), run->events.end(), [](const auto& event) {
            return event.kind == EventKind::ToolStarted && event.parent_tool_id.empty();
        });
        preview.figures = Rwidget_add_child(list, Rlabel_create(("Working · " + counted(static_cast<size_t>(steps), "step")).c_str()));
        Rlabel_set_text_size(preview.figures, 12);
        Rwidget_set_class(preview.figures, "muted");
        Rslot_set_padding(preview.figures, 4, 0, 4, 0);
        // Its last steps under the count, as the live chat shows them: losing the focus hides nothing.
        preview.steps = Rwidget_add_child(list, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(preview.steps, 2);
        Rslot_set_padding(preview.steps, 4, -8, 4, 0);
        fill_encore_steps(preview, *run);
    }
    preview.messages = messages.size();
    preview.finished = !run || run->finished || thread == current_thread_id_;
    // The place keeps the reader's position: the end while they were at it, else the same offset.
    const auto remembered = encore_scroll_memory_.find(thread);
    preview.offset = remembered == encore_scroll_memory_.end() ? -1.0f : remembered->second;

    // The composer as it looks in the live chat; one click and the place is live, its composer focused.
    // The composer, drawn to the live one's measures (composer.row and composer.shell in main.xml:
    // 12 inside, a 40 text line, 4, a 30 row of controls), so focusing a place moves nothing.
    // composer.row: below the queue row's 8, centred in the same 860 column as the transcript, 16
    // above the place's bottom edge. queue.row keeps 8 under it even while its bar is hidden, so
    // this one does too, or the conversation above would be 8 taller here and jump on focus.
    // The same floating composer as every other place (Chat, Missions, Compare…), not a docked one.
    const auto queue_gap = Rwidget_add_child(box, Rwidget_create(R_WIDGET_SPACER));
    Rwidget_set_size(queue_gap, -1.0f, 8.0f);
    const auto composer_row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
    Rslot_set_padding(composer_row, 24, 0, 24, 16);
    preview.composer_row = composer_row;
    const auto composer = Rwidget_add_child(composer_row, Rwidget_create(R_WIDGET_BORDER));
    Rslot_set_fill(composer, 1);
    Rwidget_set_max_size(composer, 860.0f, -1.0f);
    Rborder_set_padding(composer, 12, 12, 12, 12);
    dock_composer(composer, R_INVALID_ID, false);
    const bool glass = (theme_index_ >= 14 && theme_index_ <= 18) || theme_index_ == 21;
    Rwidget_set_opacity(composer, glass ? 0.82f : 1.0f);
    Rwidget_set_tooltip(composer, ("Write here (Alt+" + std::to_string(slot + 1) + ")").c_str());
    // The same widgets as composer.shell in main.xml, inert: a click goes to the place instead.
    const auto lines = Rwidget_add_child(composer, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(lines, 4);
    const auto editor = Rwidget_add_child(lines, Rwidget_create(R_WIDGET_TEXT_EDITOR));
    Rwidget_set_class(editor, "composer-input");
    // As tall as the live composer's editor (44 at rest), so a place does not move when it goes live.
    Rwidget_set_size(editor, -1.0f, 44.0f);
    Rtext_editor_set_read_only(editor, R_TRUE);
    // A place shows what was being written in its chat when the focus left it.
    if (const auto draft = composer_draft_for(thread); !draft.empty()) Rtext_editor_set_text(editor, draft.c_str());
    preview.editor = editor;
    Rtext_editor_set_placeholder(editor, run && !run->finished && thread != current_thread_id_
        ? "Steer the run · Enter sends it now · Alt+Enter queues it"
        : !harness_plain(harness) ? "Describe a task · @ files · / skills · paste an image" : "Describe a task · @ files · paste an image");
    Rwidget_set_hit_testable(editor, R_FALSE);
    const auto controls = Rwidget_add_child(lines, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(controls, 2);
    preview.harness = harness;
    const auto chip = [&](const std::string& text, bool quiet, bool mark) {
        const auto button = Rwidget_add_child(controls, controls::button("", controls::Button::Flat));
        Rwidget_set_class(button, "header-action");
        Rslot_set_valign(button, R_VALIGN_CENTER);
        Rwidget_set_hit_testable(button, R_FALSE);
        const auto label = make_chip(button, quiet);
        Rlabel_set_text(label, text.c_str());
        // The run setup chip leads with the harness's mark, as refresh_run_setup_summary draws it.
        if (!mark) return;
        preview.setup = label;
        const auto image = Rwidget_create(R_WIDGET_IMAGE);
        Rwidget_set_size(image, 14.0f, 14.0f);
        Rwidget_set_hit_testable(image, R_FALSE);
        Rwidget_set_accessible_hidden(image, R_TRUE);
        Rslot_set_valign(image, R_VALIGN_CENTER);
        Rwidget_insert_child(Rwidget_get_parent(label), image, 0);
        if (const auto texture = harness_mark(harness); Rtexture_is_valid(texture)) {
            Rimage_set_texture(image, texture);
            Rimage_set_tint_text(image, harness_mark_tinted(harness) ? R_TRUE : R_FALSE);
        }
    };
    chip(agent.empty() ? std::string("orchestrator") : agent, false, false);
    chip(run_setup_summary(harness), true, true);
    const auto gap = Rwidget_add_child(controls, Rwidget_create(R_WIDGET_SPACER));
    Rslot_set_fill(gap, 1);
    const auto icon_button = [&](const char* icon, const char* style, float right, float size) -> Rid {
        const auto holder = Rwidget_add_child(controls, Rwidget_create(R_WIDGET_OVERLAY));
        Rwidget_set_size(holder, 32.0f, 32.0f);
        Rslot_set_padding(holder, 0, 0, right, 0);
        Rslot_set_valign(holder, R_VALIGN_CENTER);
        const auto button = Rwidget_add_child(holder, controls::button("", style ? controls::Button::Secondary : controls::Button::Flat));
        Rwidget_set_size(button, 32.0f, 32.0f);
        if (style) Rwidget_set_class(button, style);
        Rwidget_set_hit_testable(button, R_FALSE);
        // Send is disabled while the composer is empty, as refresh_send_button leaves the real one.
        if (style) Rwidget_set_enabled(button, R_FALSE);
        const auto image = Rwidget_add_child(holder, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(image, size, size);
        Rimage_set_tint_text(image, R_TRUE);
        Rwidget_set_hit_testable(image, R_FALSE);
        Rslot_set_halign(image, R_HALIGN_CENTER);
        Rslot_set_valign(image, R_VALIGN_CENTER);
        if (const auto texture = icon_texture(icon); Rtexture_is_valid(texture)) Rimage_set_texture(image, texture);
        return holder;
    };
    const auto recall = icon_button("recall", nullptr, 4.0f, 17.0f);
    // As narrow as the live composer, and fitted the same way.
    fit_row(controls, {{preview.setup}, {recall}});
    icon_button("send", "send-button", 0.0f, 16.0f);
    // A click anywhere in the place focuses it; a chat dropped on it is stacked there.
    Rwidget_set_event_callback(frame, [](Rid widget, const REvent* event, void* user) -> int {
        if (event->type != R_EVENT_MOUSE_DOWN || event->button != R_MOUSE_LEFT) return R_FALSE;
        auto& app = *static_cast<App*>(user);
        const int slot = slot_of_handle(widget);
        app.encore_pending_.push_back([&app, slot] {
            if (const auto* group = app.encore_.active_group(); group && group->focus != slot) app.encore_focus(slot, -1);
        });
        return R_FALSE;
    }, this);
    Rwidget_set_drop_callback(frame, [](Rid widget, const RDropEvent* event, void* user) -> int {
        if (!event->drag_type || std::strcmp(event->drag_type, kChatDrag) != 0) return R_FALSE;
        auto& app = *static_cast<App*>(user);
        if (event->phase == R_DROP_DROPPED && event->text) {
            const std::string thread = event->text;
            const int slot = slot_of_handle(widget);
            app.encore_pending_.push_back([&app, thread, slot] { app.encore_drop(thread, slot); });
        }
        return R_TRUE;
    }, this);
    encore_previews_.push_back(preview);
}

// An empty place shown while a chat is dragged and there is room: dropping opens it there.
void App::build_encore_ghost(int column, int row, bool beside) {
    const auto frame = Rwidget_add_child(id("encore.grid"), Rwidget_create(R_WIDGET_BORDER));
    encore_set_cell(frame, column, row);
    Rborder_set_outline_role(frame, 2, R_COLOR_ACCENT, 0.55f);
    Rborder_set_corner_radius(frame, 14, 14, 14, 14);
    const auto box = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(box, 8);
    Rslot_set_halign(box, R_HALIGN_CENTER);
    Rslot_set_valign(box, R_VALIGN_CENTER);
    const auto* group = encore_.active_group();
    const int next = group && encore_.on ? static_cast<int>(group->slots.size()) + 1 : 2;
    const auto title = Rwidget_add_child(box, Rlabel_create(beside ? "Drop to open it beside this chat"
        : ("Drop to open it as chat " + std::to_string(next)).c_str()));
    Rlabel_set_text_size(title, 14);
    Rslot_set_halign(title, R_HALIGN_CENTER);
    const auto detail = Rwidget_add_child(box, Rlabel_create("Side by side holds four places · drop on a chat to stack it there"));
    Rlabel_set_text_size(detail, 12);
    Rwidget_set_class(detail, "muted");
    Rslot_set_halign(detail, R_HALIGN_CENTER);
    Rwidget_set_drop_callback(frame, [](Rid, const RDropEvent* event, void* user) -> int {
        if (!event->drag_type || std::strcmp(event->drag_type, kChatDrag) != 0) return R_FALSE;
        auto& app = *static_cast<App*>(user);
        if (event->phase == R_DROP_DROPPED && event->text) {
            const std::string thread = event->text;
            app.encore_pending_.push_back([&app, thread] { app.encore_drop(thread, -1); });
        }
        return R_TRUE;
    }, this);
    encore_ghost_ = frame;
}

// Puts a place in its cell. The third of three places covers both lower quarters.
void App::encore_set_cell(Rid widget, int column, int row) {
    Rslot_set_grid(widget, column, row);
    Rslot_set_grid_span(widget, encore_cells_ == 3 && row == 1 ? 2 : 1, 1);
}

// Places the live chat and the previews in the grid: one place fills it, two sit side by
// side, three or four make two rows. While a chat is dragged an empty place joins them when there is room.
void App::encore_layout(bool rebuild) {
    if (encore_switch_.stage == 0) encore_layout_deferred_ = false;
    const auto grid = id("encore.grid");
    const auto frame = id("chat.frame");
    auto* group = encore_.active_group();
    const bool on = encore_.on && group && !group->slots.empty();
    const int slots = on ? static_cast<int>(group->slots.size()) : 1;
    const bool ghost = encore_dragging_ && slots < kEncoreMaxSlots;
    const int cells = slots + (ghost ? 1 : 0);
    if (on) group->focus = std::clamp(group->focus, 0, slots - 1);
    // Where the live chat sits: its old place until a move has rebuilt it in the new one.
    const auto& move = encore_switch_;
    const int live_slot = !on ? 0 : move.stage == 1 ? std::clamp(move.from_slot, 0, slots - 1) : group->focus;
    // encore.grid is a UniformGrid: its cells share the space equally, whatever their content.
    // Two places sit side by side; three or four use the four quarters, and a third place takes the
    // whole lower half (encore_set_cell), so no quarter is left empty and none is a thin column.
    encore_cells_ = cells;
    const auto cell = [&](int index, int& column, int& row) {
        // In a tall window (taller than wide) two places stack, one above the other.
        column = cells >= 3 ? index % 2 : encore_portrait_ ? 0 : index;
        row = cells >= 3 ? index / 2 : encore_portrait_ ? index : 0;
    };

    // Places that still show the same chat are kept as they are and only moved; a place that must be
    // drawn again is drawn over the old one, which goes once the new one sits right. Nothing is
    // ever left empty or seen scrolling.
    std::vector<EncorePreview> previous = std::move(encore_previews_);
    encore_previews_.clear();
    std::vector<EncorePreview> kept;
    std::map<std::string, Rid> replace;
    for (auto& preview : previous) {
        if (!Rwidget_is_valid(preview.frame)) continue;
        if (Rwidget_is_valid(preview.scroll) && preview.settle == 0) encore_scroll_memory_[preview.thread] = encore_scroll_state(preview.scroll);
        const int slot = on ? encore_slot_of(*group, preview.thread) : -1;
        const bool shown = slot >= 0 && group->slots[static_cast<size_t>(slot)].shown() == preview.thread;
        const bool wanted = shown && (slot != live_slot || (move.stage == 1 && preview.thread == move.from) ||
                                      (move.stage == 2 && preview.thread == move.to));
        if (!wanted) {
            if (Rwidget_is_valid(preview.replaces)) Rwidget_destroy(preview.replaces);
            Rwidget_destroy(preview.frame);
        } else if (rebuild || preview.stale) {
            if (Rwidget_is_valid(preview.replaces)) Rwidget_destroy(preview.replaces);
            replace[preview.thread] = preview.frame;
        } else {
            kept.push_back(preview);
        }
    }
    if (Rwidget_is_valid(encore_ghost_)) Rwidget_destroy(encore_ghost_);
    encore_ghost_ = R_INVALID_ID;
    encore_focus_state_ = R_INVALID_ID;
    // Places tile the room, as in a multiplexer: 6 around and between them; the air is inside.
    Rslot_set_padding(grid, on || ghost ? 6 : 0, on || ghost ? 6 : 0, on || ghost ? 6 : 0, on || ghost ? 6 : 0);
    Rwidget_set_visibility(id("encore.header.band"), on ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("encore.header.line"), R_COLLAPSED);
    // Places keep the floating composer every other view has (it was docked flat under a line).
    dock_composer(id("composer.shell"), id("composer.dock.line"), false);
    reading_pane_width_ = 0.0f;  // the live chat's margins follow at the next frame
    if (!on) {
        for (auto& [thread, old] : replace) if (Rwidget_is_valid(old)) Rwidget_destroy(old);
        for (auto& preview : kept) Rwidget_destroy(preview.frame);
        set_turn_compact(false);
        encore_set_cell(frame, 0, 0);
        if (ghost) {
            style_encore_frame(frame, true);
            if (encore_portrait_) build_encore_ghost(0, 1, true);
            else build_encore_ghost(1, 0, true);
        } else {
            Rborder_set_background(frame, 0, 0, 0, 0);
            Rborder_set_outline(frame, 0, 0, 0, 0, 0);
        }
        Rwidget_invalidate(id("encore.toggle.icon"));
        Rwidget_set_accessible_name(id("encore.toggle"), "Side by side");
        set_keyed_tooltip(id("encore.toggle"), "Show up to four chats side by side (Ctrl+Alt+E)");
        return;
    }
    // A quarter is as wide as half the grid, so turns keep their full footer.
    set_turn_compact(false);
    const auto place_preview = [&](int slot, int column, int row) {
        const auto& thread = group->slots[static_cast<size_t>(slot)].shown();
        const auto found = std::find_if(kept.begin(), kept.end(), [&](const auto& preview) { return preview.thread == thread; });
        if (found == kept.end()) {
            const auto old = replace.find(thread);
            const Rid replaces = old == replace.end() ? R_INVALID_ID : old->second;
            if (Rwidget_is_valid(replaces)) encore_set_cell(replaces, column, row);
            build_encore_preview(slot, column, row, replaces);
            if (old != replace.end()) replace.erase(old);
            return;
        }
        auto preview = *found;
        kept.erase(found);
        preview.slot = slot;
        // A kept place may change size (two places become three): it settles again so it keeps
        // its margins and stays at the passage, or the end, it showed.
        const auto remembered = encore_scroll_memory_.find(preview.thread);
        preview.offset = remembered == encore_scroll_memory_.end() ? -1.0f : remembered->second;
        preview.settle = std::max(preview.settle, 3);
        encore_set_cell(preview.frame, column, row);
        Rwidget_set_user_handle(preview.frame, reinterpret_cast<void*>(pack(slot)));
        preview.state = build_encore_header(preview.header, slot, false);
        encore_previews_.push_back(preview);
    };
    for (int slot = 0; slot < slots; ++slot) {
        int column = 0, row = 0;
        cell(slot, column, row);
        if (slot == live_slot) {
            encore_set_cell(frame, column, row);
            style_encore_frame(frame, true);
            // During a move the live place is covered by the place of the chat leaving (step 1) or
            // arriving (step 2) until the live chat is ready under it.
            if (move.stage != 0) place_preview(slot, column, row);
        } else {
            place_preview(slot, column, row);
        }
    }
    for (auto& [thread, old] : replace) if (Rwidget_is_valid(old)) Rwidget_destroy(old);
    for (auto& preview : kept) if (Rwidget_is_valid(preview.frame)) Rwidget_destroy(preview.frame);
    if (ghost) {
        int column = 0, row = 0;
        cell(slots, column, row);
        build_encore_ghost(column, row, false);
    }
    // The live chat's header names the place it sits in, which during a move is still the old one.
    Rwidget_set_user_handle(id("encore.header.glue"), reinterpret_cast<void*>(pack(live_slot)));
    encore_focus_state_ = build_encore_header(id("encore.header"), live_slot, true);
    style_encore_band(id("encore.header.band"), true);
    encore_header_dirty_ = false;
    Rwidget_invalidate(id("encore.toggle.icon"));
    Rwidget_set_accessible_name(id("encore.toggle"), "Leave side by side");
    Rwidget_set_tooltip(id("encore.toggle"), "Leave side by side: back to one chat, and every chat keeps its place (Ctrl+Alt+E)");
}

// Once a frame: actions queued by callbacks, the drag in progress, and the live figures.
void App::pump_encore() {
    auto pending = std::exchange(encore_pending_, {});
    for (auto& run : pending) run();
    const char* type = Rdrag_is_active(window_) ? Rdrag_get_type(window_) : nullptr;
    const bool dragging = type && std::strcmp(type, kChatDrag) == 0;
    if (dragging != encore_dragging_) {
        encore_dragging_ = dragging;
        encore_layout();
    }
    // A band whose width changed (the window, the sidebar, another place beside it) is said again to fit.
    if (encore_.on) {
        const auto changed = [&](Rid header) {
            float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
            if (!Rwidget_is_valid(header)) return false;
            Rwidget_get_rect(header, &x, &y, &width, &height);
            const auto built = encore_band_widths_.find(header);
            return width >= 120.0f && built != encore_band_widths_.end() && std::abs(built->second - width) > 6.0f;
        };
        if (encore_renaming_.empty() && changed(id("encore.header"))) encore_header_dirty_ = true;
        for (auto& preview : encore_previews_) if (changed(preview.header)) preview.state = build_encore_header(preview.header, preview.slot, false);
        if (encore_band_widths_.size() > 64) encore_band_widths_.clear();
    }
    if (encore_header_dirty_ && encore_.on) {
        encore_header_dirty_ = false;
        const auto* group = encore_.active_group();
        const int live = group ? std::max(0, encore_slot_of(*group, current_thread_id_)) : 0;
        Rwidget_set_user_handle(id("encore.header.glue"), reinterpret_cast<void*>(pack(live)));
        encore_focus_state_ = build_encore_header(id("encore.header"), live, true);
        style_encore_band(id("encore.header.band"), true);
    }
    for (auto& preview : encore_previews_) {
        if (!Rwidget_is_valid(preview.scroll)) continue;
        if (preview.settle > 0) {
            // A new place matches the live chat's side margins, then takes its scroll position.
            float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
            Rwidget_get_rect(preview.scroll, &x, &y, &width, &height);
            if (width > 0.0f) {
                const float side = std::max(24.0f, (width - 860.0f) / 2.0f);
                Rslot_set_padding(preview.row, side, 24.0f, side, 24.0f);
                Rslot_set_padding(preview.composer_row, side, 0.0f, side, 16.0f);
            }
            encore_scroll_to(preview.scroll, preview.offset);
            if (--preview.settle == 0) {
                Rwidget_set_opacity(preview.frame, 1.0f);
                if (Rwidget_is_valid(preview.replaces)) Rwidget_destroy(preview.replaces);
                preview.replaces = R_INVALID_ID;
            }
            Rwindow_request_redraw(window_);
        } else if (encore_scroll_frames_ > 0 && preview.offset < 0.0f) {
            Rscroll_box_scroll_to_end(preview.scroll);
            Rscroll_box_skip_motion(preview.scroll);
        }
    }
    if (encore_scroll_frames_ > 0) --encore_scroll_frames_;
    if (encore_live_frames_ > 0) {
        --encore_live_frames_;
        transcript_follow_frames_ = 0;
        encore_scroll_to(id("transcript.scroll"), encore_live_offset_);
        // A chat opened mid-passage is not following its end; one opened at the end is.
        transcript_following_ = encore_live_offset_ < 0.0f;
        float x = 0.0f;
        Rscroll_box_get_offset(id("transcript.scroll"), &x, &transcript_followed_offset_);
        Rwindow_request_redraw(window_);
        if (encore_live_frames_ == 0) {
            encore_live_offset_ = -1.0f;
            Rwidget_set_opacity(id("transcript.scroll"), 1.0f);
        }
    }
    if (encore_switch_.stage != 0) {
        advance_encore_switch();
        Rwindow_request_redraw(window_);
        return;
    }
    if (encore_layout_deferred_) encore_layout();
    if (!encore_.on) return;
    const int second = static_cast<int>(std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
    if (second == encore_shown_second_) return;
    encore_shown_second_ = second;
    // Each second: the states and timers, and the preview of a chat working in the background.
    if (Rwidget_is_valid(encore_focus_state_)) {
        const auto state = encore_state(current_thread_id_);
        const auto* group = encore_.active_group();
        Rlabel_set_text(encore_focus_state_, brief_state(state.text, group ? group->slots.size() : 1).c_str());
        Rwidget_set_tooltip(encore_focus_state_, state.text.c_str());
        colour_label(encore_focus_state_, state.role);
    }
    // The sidebar's dots follow the states; it is rebuilt only when one of them changes.
    std::string signature;
    if (const auto* group = encore_.active_group()) {
        for (const auto& slot : group->slots) for (const auto& thread : slot.threads) signature += std::to_string(encore_state(thread).role) + ",";
    }
    bool rebuild = false;
    if (signature != encore_state_signature_) {
        encore_state_signature_ = signature;
        refresh_encore_sidebar();
    }
    for (auto& preview : encore_previews_) {
        const auto state = encore_state(preview.thread);
        if (Rwidget_is_valid(preview.state)) {
            const auto* group = encore_.active_group();
            Rlabel_set_text(preview.state, brief_state(state.text, group ? group->slots.size() : 1).c_str());
            Rwidget_set_tooltip(preview.state, state.text.c_str());
            colour_label(preview.state, state.role);
        }
        const auto* run = encore_run(preview.thread);
        if (!run) continue;
        const auto digest = digest_run(run->events);
        // A new message, or the end of the run, redraws the place; text being written updates in place.
        if (run->messages.size() + digest.messages.size() != preview.messages || run->finished != preview.finished) {
            preview.stale = true;
            rebuild = true;
            continue;
        }
        if (!digest.messages.empty() && Rwidget_is_valid(preview.answer)) {
            auto text = digest.messages.back().text;
            split_team_note(text);
            Rlabel_set_text(preview.answer, text.c_str());
            if (encore_scroll_state(preview.scroll) < 0.0f) {
                preview.offset = -1.0f;
                encore_scroll_frames_ = std::max(encore_scroll_frames_, 2);
            }
        }
        if (Rwidget_is_valid(preview.figures)) {
            const auto steps = std::count_if(run->events.begin(), run->events.end(), [](const auto& event) {
                return event.kind == EventKind::ToolStarted && event.parent_tool_id.empty();
            });
            Rlabel_set_text(preview.figures, ("Working · " + counted(static_cast<size_t>(steps), "step")).c_str());
        }
        if (Rwidget_is_valid(preview.steps) && run->events.size() != preview.steps_events) {
            const bool following = encore_scroll_state(preview.scroll) < 0.0f;
            fill_encore_steps(preview, *run);
            if (following) {
                preview.offset = -1.0f;
                encore_scroll_frames_ = std::max(encore_scroll_frames_, 2);
            }
        }
    }
    if (rebuild) {
        encore_layout();
        refresh_encore_sidebar();
    }
}

// The last steps of a run working in a place that is not the focused one: the rows the live chat draws
// (add_tool_activity), read from the run's events. The step under way says so; one that failed says that.
void App::fill_encore_steps(EncorePreview& preview, const DetachedRun& run) {
    constexpr size_t kShown = 3;   // as many as the live chat keeps open (kLiveSteps)
    struct Step { const ClaudeEvent* event; std::string detail; bool done, failed; };
    std::vector<Step> steps;
    const auto find = [&](const std::string& tool) {
        return tool.empty() ? steps.end() : std::find_if(steps.begin(), steps.end(), [&](const Step& step) { return step.event->tool_id == tool; });
    };
    for (const auto& event : run.events) {
        if (event.kind == EventKind::ToolStarted || event.kind == EventKind::SubagentStarted) {
            if (!event.parent_tool_id.empty()) continue;
            // (a step is said again once its input is known: the same row, with its detail)
            if (const auto known = find(event.tool_id); known != steps.end()) {
                if (!event.detail.empty()) known->detail = event.detail;
            } else steps.push_back({&event, event.detail, false, false});
        } else if (event.kind == EventKind::ToolFinished || event.kind == EventKind::SubagentFinished) {
            if (const auto known = find(event.tool_id); known != steps.end()) known->done = true, known->failed = event.is_error;
        }
    }
    preview.steps_events = run.events.size();
    Rwidget_clear_children(preview.steps);
    const auto root = run.root.string();
    for (size_t index = steps.size() > kShown ? steps.size() - kShown : 0; index < steps.size(); ++index) {
        const auto& step = steps[index];
        auto detail = step.detail;
        if (!root.empty() && detail.rfind(root + "/", 0) == 0) detail.erase(0, root.size() + 1);
        std::replace(detail.begin(), detail.end(), '\n', ' ');
        const auto action = step_action(*step.event);
        const auto row = Rwidget_add_child(preview.steps, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 8);
        Rslot_set_padding(row, 0, 4, 0, 4);
        const auto icon = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(icon, 15, 15);
        Rslot_set_valign(icon, R_VALIGN_CENTER);
        Rwidget_set_accessible_hidden(icon, R_TRUE);
        Rimage_set_texture(icon, Rtexture_create_from_file(step_icon(*step.event).c_str()));
        Rimage_set_tint_text(icon, R_TRUE);
        Rwidget_set_opacity(icon, 0.7f);
        const auto label = Rwidget_add_child(row, Rlabel_create(action.c_str()));
        Rlabel_set_text_size(label, 12);
        Rwidget_set_class(label, "muted");
        Rwidget_set_min_size(label, action.size() > 12 ? -1.0f : 84.0f, 0);
        Rslot_set_valign(label, R_VALIGN_CENTER);
        const auto target = Rwidget_add_child(row, Rlabel_create(detail.empty() ? "Preparing tool input…" : shortened(detail, 180).c_str()));
        Rslot_set_fill(target, 1);
        Rlabel_set_text_size(target, 12);
        Rlabel_set_wrap(target, R_TRUE);
        Rslot_set_valign(target, R_VALIGN_CENTER);
        const auto status = Rwidget_add_child(row, Rlabel_create(step.failed ? "failed" : step.done ? "" : "running"));
        Rlabel_set_text_size(status, 12);
        Rwidget_set_min_size(status, 52, 0);
        Rlabel_set_text_align(status, R_TEXT_ALIGN_RIGHT);
        Rslot_set_valign(status, R_VALIGN_CENTER);
        Rwidget_set_color_role(status, R_COLOR_TEXT, step.failed ? R_COLOR_DANGER : R_COLOR_ACCENT, 1.0f);
    }
}

// Frames are needed while places settle, actions wait, or a chat works out of sight.
bool App::encore_busy() const {
    return !encore_pending_.empty() || encore_live_frames_ > 0 || encore_scroll_frames_ > 0 || encore_switch_.stage != 0 ||
        std::any_of(encore_previews_.begin(), encore_previews_.end(), [](const auto& preview) { return preview.settle > 0; }) ||
        std::any_of(encore_runs_.begin(), encore_runs_.end(), [](const auto& run) { return !run->finished; });
}

// The Encore section of the sidebar: each group, the active one opened on its places.
void App::refresh_encore_sidebar() {
    threads_dirty_ = true;   // Recent chats leaves out the chats Endurance holds
    const auto section = id("encore.groups");
    const auto rows = id("encore.groups.rows");
    if (!Rwidget_is_valid(rows)) return;
    Rwidget_clear_children(rows);
    Rwidget_set_visibility(section, encore_.groups.empty() ? R_COLLAPSED : R_VISIBLE);
    const auto content = Rwindow_get_content(window_);
    for (size_t index = 0; index < encore_.groups.size(); ++index) {
        const auto& group = encore_.groups[index];
        const bool active = encore_.on && group.id == encore_.active;
        size_t chats = 0;
        int role = -1;
        for (const auto& slot : group.slots) {
            chats += slot.threads.size();
            for (const auto& thread : slot.threads) {
                const auto state = encore_state(thread);
                if (state.role == R_COLOR_WARNING || state.role == R_COLOR_DANGER) role = state.role;
                else if (state.running && role < 0) role = R_COLOR_ACCENT;
            }
        }
        const auto row = Rwidget_add_child(rows, controls::row_button(32.0f, 8.0f, active));
        const auto line = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(line, 8);
        Rwidget_set_hit_testable(line, R_FALSE);
        Rslot_set_halign(line, R_HALIGN_FILL);
        Rslot_set_valign(line, R_VALIGN_CENTER);
        const auto glyph = Rwidget_add_child(line, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(glyph, 14.0f, 14.0f);
        Rimage_set_tint_text(glyph, R_TRUE);
        Rwidget_set_opacity(glyph, active ? 0.9f : 0.55f);
        Rslot_set_valign(glyph, R_VALIGN_CENTER);
        if (const auto texture = icon_texture("encore"); Rtexture_is_valid(texture)) Rimage_set_texture(glyph, texture);
        const auto name = Rwidget_add_child(line, Rlabel_create(shortened(group.name, 24).c_str()));
        Rslot_set_fill(name, 1);
        Rslot_set_valign(name, R_VALIGN_CENTER);
        if (role >= 0) {
            const auto dot = Rwidget_add_child(line, Rlabel_create("●"));
            Rlabel_set_text_size(dot, 12);
            Rslot_set_valign(dot, R_VALIGN_CENTER);
            colour_label(dot, role);
        }
        const auto count = Rwidget_add_child(line, Rlabel_create(std::to_string(chats).c_str()));
        Rlabel_set_font(count, Rfont_get_monospace());
        Rlabel_set_text_size(count, 12);
        Rwidget_set_class(count, "muted");
        Rslot_set_valign(count, R_VALIGN_CENTER);
        Rwidget_set_tooltip(row, active ? "Right-click to rename or remove this group"
            : ("Show " + group.name + " · " + counted(chats, "chat")).c_str());
        Rwidget_set_accessible_name(row, (group.name + ", " + counted(chats, "chat")).c_str());
        Rwidget_set_user_handle(row, reinterpret_cast<void*>(static_cast<std::uintptr_t>(index)));
        Rbutton_set_clicked_callback(row, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            if (at >= app.encore_.groups.size()) return;
            const auto group = app.encore_.groups[at].id;
            app.encore_pending_.push_back([&app, group] { app.encore_activate_group(group); });
        }, this);
        Rwidget_set_event_callback(row, [](Rid button, const REvent* event, void* user) -> int {
            if (event->type != R_EVENT_MOUSE_DOWN || event->button != R_MOUSE_RIGHT) return R_FALSE;
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            if (at >= app.encore_.groups.size()) return R_TRUE;
            const auto group = app.encore_.groups[at].id;
            const float x = event->x, y = event->y;
            app.encore_pending_.push_back([&app, group, x, y] { app.open_encore_group_menu(group, x, y); });
            return R_TRUE;
        }, this);
        if (encore_renaming_group_ == group.id) {
            Rwidget_set_visibility(row, R_COLLAPSED);
            const auto input = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_TEXT_INPUT));
            Rwidget_set_size(input, -1.0f, 32.0f);
            Rslot_set_halign(input, R_HALIGN_FILL);
            Rtext_input_set_text(input, group.name.c_str());
            Rtext_input_select_all(input);
            Rwidget_set_accessible_name(input, "Name of this group");
            Rwidget_set_tooltip(input, "Enter saves the name · Esc keeps the old one");
            Rtext_input_set_committed_callback(input, [](Rid, const char* text, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string name = trimmed_text(text ? text : "");
                const auto id = std::exchange(app.encore_renaming_group_, {});
                app.encore_pending_.push_back([&app, id, name] {
                    for (auto& group : app.encore_.groups) if (group.id == id && !name.empty()) group.name = name.substr(0, 60);
                    app.save_encore();
                    app.refresh_encore_sidebar();
                });
            }, this);
            Rwidget_set_event_callback(input, [](Rid, const REvent* event, void* user) -> int {
                auto& app = *static_cast<App*>(user);
                if (event->type == R_EVENT_KEY_DOWN && event->key == R_KEY_ESCAPE) {
                    app.encore_renaming_group_.clear();
                    app.encore_pending_.push_back([&app] { app.refresh_encore_sidebar(); });
                    return R_TRUE;
                }
                return R_FALSE;
            }, this);
            Rwidget_focus(input);
        }
        if (!active) continue;
        // The places of the group on screen: key, shown chat and its state; stacked chats under it.
        // In solo the places are listed by what needs the person: the chats that wait, then the ones
        // at work, then the ones that are done, then the ones not started. Elsewhere, in the order of the wall.
        std::vector<size_t> places(group.slots.size());
        for (size_t s = 0; s < places.size(); ++s) places[s] = s;
        const auto weight = [&](size_t s) {
            const auto state = encore_state(group.slots[s].shown());
            return state.running ? 1 : state.role == R_COLOR_WARNING || state.role == R_COLOR_DANGER ? 0 : state.text == "New" ? 3 : 2;
        };
        if (solo_.solo) std::stable_sort(places.begin(), places.end(), [&](size_t a, size_t b) { return weight(a) < weight(b); });
        int heading = -1;
        for (const size_t s : places) {
            const auto& slot = group.slots[s];
            // (one word only, over the ones that wait: the dots say the rest, and the list stays short)
            if (solo_.solo && places.size() > 1 && weight(s) == 0 && heading != 0) {
                heading = 0;
                const auto word = Rwidget_add_child(rows, Rlabel_create("Waits for you"));
                Rlabel_set_text_size(word, 12);
                colour_label(word, R_COLOR_WARNING);
                Rslot_set_padding(word, 14, 6, 0, 2);
            } else if (solo_.solo && heading == 0 && weight(s) != 0) {
                // Where the ones that wait end, the rest say so: without it they all read as waiting.
                heading = 1;
                const auto word = Rwidget_add_child(rows, Rlabel_create("Nothing asked of you"));
                Rlabel_set_text_size(word, 12);
                Rwidget_set_class(word, "muted");
                Rslot_set_padding(word, 14, 8, 0, 2);
            }
            // The shown chat first, with its key; the chats stacked under it follow.
            std::vector<size_t> order{static_cast<size_t>(slot.top)};
            for (size_t t = 0; t < slot.threads.size(); ++t) if (static_cast<int>(t) != slot.top) order.push_back(t);
            for (const size_t t : order) {
                const bool shown = static_cast<int>(t) == slot.top;
                const bool placed = shown && solo_.solo;   // in solo the row says where the chat works, under its title
                const auto member = Rwidget_add_child(rows, controls::row_button(placed ? 42.0f : shown ? 28.0f : 24.0f, 8.0f));
                Rwidget_set_metric(member, R_METRIC_CORNER_RADIUS, 8.0f);
                const auto text = Rwidget_add_child(member, Rwidget_create(R_WIDGET_HBOX));
                Rpanel_set_spacing(text, 8);
                Rwidget_set_hit_testable(text, R_FALSE);
                Rslot_set_halign(text, R_HALIGN_FILL);
                Rslot_set_valign(text, R_VALIGN_CENTER);
                Rslot_set_padding(text, shown ? 14 : 34, 0, 0, 0);
                if (shown) {
                    const auto key = Rwidget_add_child(text, Rlabel_create(std::to_string(s + 1).c_str()));
                    Rlabel_set_font(key, Rfont_get_monospace());
                    Rlabel_set_text_size(key, 12);
                    Rwidget_set_class(key, "muted");
                    Rslot_set_valign(key, R_VALIGN_CENTER);
                }
                Rid words = text;
                if (placed) {
                    words = Rwidget_add_child(text, Rwidget_create(R_WIDGET_VBOX));
                    Rpanel_set_spacing(words, 1.0f);
                    Rwidget_set_hit_testable(words, R_FALSE);
                    Rslot_set_fill(words, 1);
                    Rslot_set_valign(words, R_VALIGN_CENTER);
                }
                const auto title = Rwidget_add_child(words, Rlabel_create(((shown ? "" : "↳ ") + shortened(encore_title(slot.threads[t]), shown ? 24 : 22)).c_str()));
                Rlabel_set_text_size(title, shown ? 12.5f : 12.0f);
                if (!shown) Rwidget_set_class(title, "muted");
                if (placed) {
                    const auto where = Rwidget_add_child(words, Rlabel_create(shortened(solo_where(slot.threads[t]), 30).c_str()));
                    Rlabel_set_font(where, Rfont_get_monospace());
                    Rlabel_set_text_size(where, 12);
                    Rwidget_set_class(where, "muted");
                } else {
                    Rslot_set_fill(title, 1);
                    Rslot_set_valign(title, R_VALIGN_CENTER);
                }
                if (shown) {
                    const auto state = encore_state(slot.threads[t]);
                    const auto dot = Rwidget_add_child(text, Rlabel_create("●"));
                    Rlabel_set_text_size(dot, 12);
                    Rslot_set_valign(dot, R_VALIGN_CENTER);
                    colour_label(dot, state.role);
                    Rwidget_set_tooltip(member, (encore_title(slot.threads[t]) + " · " + trimmed_text(state.text)).c_str());
                } else {
                    Rwidget_set_tooltip(member, (encore_title(slot.threads[t]) + " · stacked in place " + std::to_string(s + 1) + " · right-click to unstack").c_str());
                }
                Rwidget_set_event_callback(member, [](Rid button, const REvent* event, void* user) -> int {
                    auto& app = *static_cast<App*>(user);
                    if (event->type != R_EVENT_MOUSE_DOWN || event->button != R_MOUSE_RIGHT) return app.encore_chat_drag(button, event);
                    app.encore_chat_menu_at(slot_of_handle(button), index_of_handle(button), event->x, event->y);
                    return R_TRUE;
                }, this);
                Rwidget_set_user_handle(member, reinterpret_cast<void*>(pack(static_cast<int>(s), static_cast<int>(t))));
                Rbutton_set_clicked_callback(member, [](Rid button, void* user) {
                    auto& app = *static_cast<App*>(user);
                    const int slot = slot_of_handle(button), index = index_of_handle(button);
                    app.encore_pending_.push_back([&app, slot, index] { app.encore_focus(slot, index); });
                }, this);
            }
        }
    }
}

void App::open_encore_group_menu(const std::string& group_id, float x, float y) {
    if (Rwidget_is_valid(encore_group_menu_)) Rwidget_destroy(encore_group_menu_);
    encore_group_menu_ = Rwidget_create(R_WIDGET_MENU);
    encore_menu_group_ = group_id;
    Rwidget_set_metric(encore_group_menu_, R_METRIC_ROW_HEIGHT, 28.0f);
    const auto rename = Rmenu_add_item(encore_group_menu_, "Rename");
    if (const auto texture = icon_texture("edit"); Rtexture_is_valid(texture)) Rmenu_item_set_icon(rename, texture, 0, 0, 1, 1, R_TRUE);
    Rmenu_item_set_clicked_callback(rename, [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        app.encore_renaming_group_ = app.encore_menu_group_;
        app.encore_pending_.push_back([&app] { app.refresh_encore_sidebar(); });
    }, this);
    const auto remove = Rmenu_add_item(encore_group_menu_, "Remove group");
    if (const auto texture = icon_texture("close"); Rtexture_is_valid(texture)) Rmenu_item_set_icon(remove, texture, 0, 0, 1, 1, R_TRUE);
    Rmenu_item_set_clicked_callback(remove, [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto group = app.encore_menu_group_;
        app.encore_pending_.push_back([&app, group] { app.encore_delete_group(group); });
    }, this);
    Rmenu_open(encore_group_menu_, window_, x, y);
}

namespace {
enum EncoreChatAction { kShowHere, kRename, kOwnPlace, kUnstack, kStackOn, kTakeOut };
}

// Right-click on a chat of Endurance: its tab in a place, or its row in the sidebar.
void App::encore_chat_menu_at(int slot, int index, float x, float y) {
    const auto* group = encore_.active_group();
    if (!group || slot < 0 || slot >= static_cast<int>(group->slots.size())) return;
    const auto& place = group->slots[static_cast<size_t>(slot)];
    if (index < 0 || index >= static_cast<int>(place.threads.size())) return;
    const auto thread = place.threads[static_cast<size_t>(index)];
    encore_pending_.push_back([this, thread, x, y] { open_encore_chat_menu(thread, x, y); });
}

// What can be done to one chat of Endurance where it is: show it, rename it, give it a place of its
// own, unstack its place, stack it on another place, or take it out of Endurance.
void App::open_encore_chat_menu(const std::string& thread, float x, float y) {
    const auto* group = encore_.active_group();
    if (!group) return;
    const int slot = encore_slot_of(*group, thread);
    if (slot < 0) return;
    const auto& place = group->slots[static_cast<size_t>(slot)];
    const bool stacked = place.threads.size() > 1;
    if (Rwidget_is_valid(encore_chat_menu_)) Rwidget_destroy(encore_chat_menu_);
    encore_chat_menu_ = Rwidget_create(R_WIDGET_MENU);
    encore_menu_thread_ = thread;
    encore_menu_items_.clear();
    Rwidget_set_metric(encore_chat_menu_, R_METRIC_ROW_HEIGHT, 28.0f);
    // The whole name: a tab in a crowded place shows only its first words.
    Rmenu_add_header(encore_chat_menu_, shortened(encore_title(thread), 40).c_str());
    const auto add = [&](const std::string& text, const char* icon, int action, int target = -1) {
        const auto item = Rmenu_add_item(encore_chat_menu_, text.c_str());
        if (const auto texture = icon_texture(icon); Rtexture_is_valid(texture)) Rmenu_item_set_icon(item, texture, 0, 0, 1, 1, R_TRUE);
        encore_menu_items_.push_back({item, action, target});
        Rmenu_item_set_clicked_callback(item, [](Rid item, void* user) {
            auto& app = *static_cast<App*>(user);
            for (const auto& entry : app.encore_menu_items_) {
                if (entry.item != item) continue;
                const auto thread = app.encore_menu_thread_;
                const int action = entry.action, target = entry.target;
                app.encore_pending_.push_back([&app, thread, action, target] { app.encore_chat_action(thread, action, target); });
                return;
            }
        }, this);
    };
    if (place.shown() != thread) add("Show here", "chevron-right", kShowHere);
    add("Rename", "edit", kRename);
    if (stacked || group->slots.size() > 1) Rmenu_add_separator(encore_chat_menu_);
    if (stacked) {
        add("Move to its own place", "panels", kOwnPlace);
        add("Unstack place " + std::to_string(slot + 1), "encore", kUnstack);
    }
    for (size_t other = 0; other < group->slots.size(); ++other) {
        if (static_cast<int>(other) == slot) continue;
        add("Stack on place " + std::to_string(other + 1), "group-new", kStackOn, static_cast<int>(other));
    }
    Rmenu_add_separator(encore_chat_menu_);
    add("Take out of side by side", "close", kTakeOut);
    Rmenu_open(encore_chat_menu_, window_, x, y);
}

void App::encore_chat_action(const std::string& thread, int action, int target) {
    auto* group = encore_.active_group();
    if (!group) return;
    const int slot = encore_slot_of(*group, thread);
    if (slot < 0) return;
    if (encore_switch_.stage != 0) {
        set_status("A chat is moving · try again in a moment");
        return;
    }
    const auto title = shortened(encore_title(thread), 32);
    switch (action) {
    case kShowHere: {
        const auto& threads = group->slots[static_cast<size_t>(slot)].threads;
        encore_focus(slot, static_cast<int>(std::find(threads.begin(), threads.end(), thread) - threads.begin()));
        return;
    }
    case kRename:
        encore_renaming_ = thread;
        encore_header_dirty_ = true;
        if (thread != current_thread_id_) encore_layout();
        return;
    case kTakeOut:
        encore_take_out(thread);
        return;
    case kOwnPlace:
        if (static_cast<int>(group->slots.size()) >= kEncoreMaxSlots) {
            set_status("Side by side holds four places · take a chat out or stack it on another place first");
            return;
        }
        encore_open(*group, thread);
        set_status(title + " · in a place of its own");
        break;
    case kUnstack: {
        const auto& place = group->slots[static_cast<size_t>(slot)];
        const auto shown = place.shown();
        const auto threads = place.threads;
        int left = 0;
        for (const auto& other : threads) {
            if (other == shown) continue;
            if (static_cast<int>(group->slots.size()) < kEncoreMaxSlots) encore_open(*group, other);
            else ++left;
        }
        set_status(left == 0 ? "Place " + std::to_string(slot + 1) + " unstacked · each chat in a place of its own"
            : "Unstacked while there was room · " + counted(left, "chat") + " still stacked: side by side holds four places");
        break;
    }
    case kStackOn:
        if (target < 0 || target >= static_cast<int>(group->slots.size())) return;
        encore_stack(*group, target, thread);
        set_status(title + " · stacked on place " + std::to_string(encore_slot_of(*group, thread) + 1));
        break;
    default:
        return;
    }
    // The live chat stays live: its place keeps the focus and shows it.
    if (const int live = encore_slot_of(*group, current_thread_id_); live >= 0) {
        auto& place = group->slots[static_cast<size_t>(live)];
        place.top = static_cast<int>(std::find(place.threads.begin(), place.threads.end(), current_thread_id_) - place.threads.begin());
        group->focus = live;
    }
    save_encore();
    encore_layout();
    refresh_encore_sidebar();
    threads_dirty_ = true;
}

// Ctrl+click on chats in the sidebar selects them, for Open in Encore or Stack.
void App::toggle_thread_selection(const std::string& thread) {
    const auto found = std::find(encore_thread_selection_.begin(), encore_thread_selection_.end(), thread);
    if (found == encore_thread_selection_.end()) encore_thread_selection_.push_back(thread);
    else encore_thread_selection_.erase(found);
    refresh_thread_selection();
    threads_dirty_ = true;
}

void App::refresh_thread_selection() {
    const auto count = encore_thread_selection_.size();
    Rwidget_set_visibility(id("threads.selection"), count > 0 ? R_VISIBLE : R_COLLAPSED);
    Rlabel_set_text(id("threads.selection.count"), (std::to_string(count) + (count == 1 ? " chat selected" : " chats selected")).c_str());
}

bool App::thread_selected(const std::string& thread) const {
    return std::find(encore_thread_selection_.begin(), encore_thread_selection_.end(), thread) != encore_thread_selection_.end();
}

// A chat of Endurance (a place's tab or its row in the sidebar) is dragged like a Recent chats row:
// onto another place it is stacked there, onto the empty place it gets a place of its own.
int App::encore_chat_drag(Rid button, const REvent* event) {
    const auto* group = encore_.active_group();
    const int slot = slot_of_handle(button), index = index_of_handle(button);
    if (!group || slot < 0 || slot >= static_cast<int>(group->slots.size())) return R_FALSE;
    const auto& place = group->slots[static_cast<size_t>(slot)];
    if (index < 0 || index >= static_cast<int>(place.threads.size())) return R_FALSE;
    const auto thread = place.threads[static_cast<size_t>(index)];
    // Ctrl+click is the sidebar's selection, for Recent chats only.
    if (event->type == R_EVENT_MOUSE_DOWN && (event->modifiers & R_MOD_CTRL)) return R_FALSE;
    return thread_row_drag(button, event, thread, encore_title(thread));
}

// A chat row starts a drag once the pointer has moved a few units with the button held.
int App::thread_row_drag(Rid button, const REvent* event, const std::string& thread, const std::string& title) {
    switch (event->type) {
    case R_EVENT_MOUSE_DOWN:
        if (event->button != R_MOUSE_LEFT) return R_FALSE;
        if (event->modifiers & R_MOD_CTRL) {
            encore_pending_.push_back([this, thread] { toggle_thread_selection(thread); });
            return R_TRUE;
        }
        encore_drag_thread_ = thread;
        encore_drag_x_ = event->x;
        encore_drag_y_ = event->y;
        return R_FALSE;
    case R_EVENT_MOUSE_MOVE:
        if (encore_drag_thread_ != thread) return R_FALSE;
        if (std::abs(event->x - encore_drag_x_) + std::abs(event->y - encore_drag_y_) < 8.0f) return R_FALSE;
        encore_drag_thread_.clear();
        Rdrag_begin(button, kChatDrag, thread.c_str(), shortened(title, 32).c_str());
        return R_TRUE;
    case R_EVENT_MOUSE_UP:
        encore_drag_thread_.clear();
        return R_FALSE;
    default:
        return R_FALSE;
    }
}

// Re-applies every turn's figures when the place gets narrow or wide again.
void App::set_turn_compact(bool compact) {
    if (compact == turn_compact_) return;
    turn_compact_ = compact;
    for (const auto& [index, widgets] : turn_widgets_) {
        if (index < thread_messages_.size() && thread_messages_[index].has_close) apply_turn_figures(widgets, thread_messages_[index].close);
    }
    if (Rwidget_is_valid(run_close_figures_)) update_run_close_figures();
}

void App::finalize_encore_runs(const std::filesystem::path& root) {
    for (auto it = encore_runs_.begin(); it != encore_runs_.end();) {
        if (root.empty() || (*it)->root == root) {
            finalize_detached_run(**it);
            it = encore_runs_.erase(it);
        } else {
            ++it;
        }
    }
}

// The header's ground and lower line, painted under the bar: laid around the active workspace's
// folder tab, which is a hole showing what lies below it. Over the navigation the hole wears the
// navigation's own surface (its translucency too); over the page it stays open, as the page is.
// A hovered tab rises part of the way; a switch stretches the tab across like glue.
void App::paint_workspace_glue(Rid widget, RPainter* painter, float width, float height) {
    auto& glue = workspace_glue_;
    const auto content = Rwindow_get_content(window_);
    float wx, wy, ww, wh;
    Rwidget_get_rect(widget, &wx, &wy, &ww, &wh);
    const float* fill = header_fill_;
    const float* line = header_line_;
    constexpr float kRadius = 9.0f, kTop = 8.0f;

    // Where the tab should be.
    bool known = glue.left.started != 0;
    if (Rwidget_is_valid(glue.cell)) {
        float cx, cy, cw, ch;
        Rwidget_get_rect(glue.cell, &cx, &cy, &cw, &ch);
        if (cw > 1.0f) {
            const float left = std::round(cx - wx), right = std::round(cx - wx + cw);
            if (std::abs(left - glue.target_left) > 0.5f) {
                glue.rightward = left > glue.target_left;
                glue.target_left = left;
            }
            // A tab being dragged, or sliding into its place, carries its shape with it.
            const bool carried = glue.cell == workspace_first_.pill && std::exchange(workspace_first_.moved, false);
            if (carried || Raccessibility_get_reduce_motion() || workspace_slides_.count(glue.cell) != 0) {
                Rspring_set(&glue.left, left);
                Rspring_set(&glue.right, right);
            }
            Rdraw_spring(painter, &glue.left, left, glue.rightward ? R_MOTION_SMOOTH : R_MOTION_BOUNCY);
            Rdraw_spring(painter, &glue.right, right, glue.rightward ? R_MOTION_BOUNCY : R_MOTION_SMOOTH);
            known = true;
        }
    }
    if (!known) {
        Rdraw_rect(painter, 0.0f, 0.0f, width, height, 0.0f, fill[0], fill[1], fill[2], fill[3]);
        Rdraw_line(painter, 0.0f, height - 0.5f, (0.0f) + width, height - 0.5f, 1.0f, line[0], line[1], line[2], line[3]);
        return;
    }
    // Whole units, so the hole's straight sides meet the pieces around it without a seam; a side
    // near the divider stands on it (workspace_tab_span).
    const auto span = workspace_tab_span(wx);
    const float l = span.left, r = span.right;
    controls::strip_around_tab(painter, width, height, l, r, kTop, kRadius, 0.0f, fill, span.left_foot, span.right_foot);

    float window[4];
    Rwidget_get_color(content, R_COLOR_WINDOW, &window[0], &window[1], &window[2], &window[3]);
    float surface[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    if (const auto side = id("left.sidebar"); Rwidget_is_valid(side)) Rwidget_get_color(side, R_COLOR_PANEL, &surface[0], &surface[1], &surface[2], &surface[3]);
    // One surface for the whole tab, the one under its middle (header.patch, place_header_patch).
    // Where a foot still reaches over the other pane, the bar's line closes the tab there.
    const float left_end = span.left_foot ? l - kRadius : l, right_end = span.right_foot ? r + kRadius : r;
    if (span.divider > left_end && span.divider < right_end) {
        const float from = span.on_side ? span.divider : left_end, to = span.on_side ? right_end : span.divider;
        Rdraw_line(painter, from, height - 0.5f, to, height - 0.5f, 1.0f, line[0], line[1], line[2], line[3]);
    }

    // The bar's lower line, out from the tab on both sides, and up around the tab.
    Rdraw_line(painter, 0.0f, height - 0.5f, std::max(0.0f, left_end), height - 0.5f, 1.0f, line[0], line[1], line[2], line[3]);
    Rdraw_line(painter, right_end, height - 0.5f, std::max(right_end, width), height - 0.5f, 1.0f, line[0], line[1], line[2], line[3]);

    // Hovered tabs rise from the ground as faint folder tabs, short of the line.
    float body[4];
    blend_over(surface, window, surface[3], body);
    for (size_t i = 0; i < glue.others.size() && i < glue.hover.size(); ++i) {
        const auto [cell, button] = glue.others[i];
        if (!Rwidget_is_valid(cell) || !Rwidget_is_valid(button)) continue;
        const float lift = std::min(1.0f, Rdraw_spring(painter, &glue.hover[i], Rwidget_is_hovered(button) ? 1.0f : 0.0f, R_MOTION_SNAPPY));
        if (lift < 0.02f) continue;
        float cx, cy, cw, ch;
        Rwidget_get_rect(cell, &cx, &cy, &cw, &ch);
        float ghost[4];
        blend_over(body, fill, 0.55f * lift, ghost);
        // Never over the active tab or its feet: a ghost beside it stops where they start.
        const bool before = cx - wx < l;
        const float ghost_from = before ? 0.0f : right_end, ghost_to = before ? left_end : width;
        Rdraw_push_clip_rect(painter, ghost_from, 0.0f, std::max(0.0f, ghost_to - ghost_from), height - 1.0f);
        controls::folder_tab(painter, cx - wx, cx - wx + cw, kTop + (1.0f - lift) * 6.0f, height - 1.0f, kRadius, ghost);
        Rdraw_pop_clip_rect(painter);
    }
    controls::folder_tab_edge(painter, l, r, kTop + 0.5f, height - 0.5f, kRadius, 1.0f, line, span.left_foot, span.right_foot);
}

float App::sidebar_divider() const {
    const auto side = id("left.sidebar"), page = id("center.workspace");
    if (!Rwidget_is_valid(side) || Rwidget_get_visibility(side) != R_VISIBLE || !Rwidget_is_valid(page)) return -1.0f;
    float sx, sy, sw, sh, px, py, pw, ph;
    Rwidget_get_rect(side, &sx, &sy, &sw, &sh);
    Rwidget_get_rect(page, &px, &py, &pw, &ph);
    if (sw <= 1.0f) return -1.0f;
    // The splitter draws its divider as one unit in the middle of the handle between the panes.
    return sx + sw + std::floor(std::max(0.0f, px - (sx + sw)) * 0.5f) + 0.5f;
}

// The first tab is as wide as its words, as every tab is: it no longer reaches out to the sidebar's
// divider (that made it wider than the work wanted). Once a frame, it only undoes a width left from before.
void App::fit_first_tab() {
    auto& first = workspace_first_;
    if (!Rwidget_is_valid(first.pill) || first.width == 0.0f) return;
    first.width = 0.0f;
    first.moved = false;
    Rlabel_set_text(first.name, first.brief.c_str());
    Rlabel_set_ellipsis(first.name, R_FALSE);
    for (const auto part : {first.name, first.tab}) Rslot_set_auto(part);
    Rwidget_set_size(first.pill, -1.0f, 36.0f);
    Rwindow_request_redraw(window_);
}

App::TabSpan App::workspace_tab_span(float ground_x) const {
    constexpr float kRadius = 9.0f;
    const auto& glue = workspace_glue_;
    TabSpan span;
    span.left = std::round(glue.left.value);
    span.right = std::max(std::round(glue.right.value), span.left + 2.0f * kRadius);
    const float divider = sidebar_divider();
    if (divider < 0.0f) return span;
    span.divider = divider - ground_x;
    span.on_side = (span.left + span.right) * 0.5f < span.divider;
    // The tab keeps both feet wherever it stands: a side near the divider no longer stands on it,
    // which made that side one long rule down into the pane. Where a foot reaches over the other
    // pane the bar's line closes the tab there (paint_workspace_glue).
    return span;
}

// The piece of surface under the active workspace's tab: as wide as the tab with its feet, styled
// as the pane its middle stands over (the navigation's "surface", or the page's "workspace"), so
// Raven draws it exactly as it draws that pane, glass and all. Once a frame, after the glue moved.
void App::place_header_patch() {
    const auto patch = id("header.patch"), ground = id("header.ground");
    if (!Rwidget_is_valid(patch) || !Rwidget_is_valid(ground)) return;
    const auto& glue = workspace_glue_;
    if (!Rwidget_is_valid(glue.cell) || !glue.left.started) {
        if (Rwidget_get_visibility(patch) != R_COLLAPSED) Rwidget_set_visibility(patch, R_COLLAPSED);
        return;
    }
    constexpr float kRadius = 9.0f;
    float gx, gy, gw, gh;
    Rwidget_get_rect(ground, &gx, &gy, &gw, &gh);
    const auto span = workspace_tab_span(gx);
    const float l = span.left, r = span.right;
    const std::string kind = span.on_side ? "surface" : "workspace";
    if (kind != header_patch_class_) {
        header_patch_class_ = kind;
        Rwidget_set_class(patch, kind.c_str());
    }
    const float x = std::max(0.0f, span.left_foot ? l - kRadius : l - 1.0f), w = (span.right_foot ? r + kRadius : r + 1.0f) - x;
    float px, py, pw, ph;
    Rwidget_get_rect(patch, &px, &py, &pw, &ph);
    if (std::abs((px - gx) - x) > 0.25f || std::abs(pw - w) > 0.25f || Rwidget_get_visibility(patch) != R_VISIBLE) {
        Rslot_set_padding(patch, x, 0, 0, 0);
        Rwidget_set_size(patch, w, -1.0f);
        Rwidget_set_visibility(patch, R_VISIBLE);
    }
}

} // namespace stellar

