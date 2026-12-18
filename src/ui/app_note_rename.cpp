// Renaming a note from the list in Knowledge › Notes. Pointed at, a row shows a pencil at its right
// end; the pencil (or F2 on the list) turns the row's name into a field: Enter or leaving the field
// keeps the new name, Esc the old one. The note's file, its heading and every [[link]] to it follow
// (Workspace::rename_note).
#include "app.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace stellar {

void App::setup_note_actions() {
    Rbutton_set_clicked_callback(id("wiki.rename"), [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        app.encore_pending_.push_back([&app] { app.start_note_rename(app.note_action_row_); });
    }, this);
    Rwidget_set_event_callback(id("wiki"), [](Rid list, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type == R_EVENT_KEY_DOWN && event->key == R_KEY_F2 && !(event->modifiers & (R_MOD_CTRL | R_MOD_ALT))) {
            const int row = Rlist_view_get_selected(list);
            app.encore_pending_.push_back([&app, row] { app.start_note_rename(row); });
            return R_TRUE;
        }
        return R_FALSE;
    }, this);
    const auto field = id("wiki.rename.field");
    Rtext_input_set_committed_callback(field, [](Rid, const char* text, void* user) {
        auto& app = *static_cast<App*>(user);
        const std::string name = text ? text : "";
        app.encore_pending_.push_back([&app, name] { app.finish_note_rename(name, true); });
    }, this);
    Rwidget_set_event_callback(field, [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type == R_EVENT_KEY_DOWN && event->key == R_KEY_ESCAPE) {
            app.encore_pending_.push_back([&app] { app.finish_note_rename({}, false); });
            return R_TRUE;
        }
        return R_FALSE;
    }, this);
}

void App::start_note_rename(int row) {
    if (row < 0 || row >= static_cast<int>(note_rows_.size())) return;
    const auto& note = notes_[static_cast<size_t>(note_rows_[static_cast<size_t>(row)])];
    note_renaming_ = row;
    note_rename_focused_ = false;
    const auto field = id("wiki.rename.field");
    Rtext_input_set_text(field, note.title.c_str());
    Rwidget_set_visibility(field, R_VISIBLE);
    Rwidget_set_visibility(id("wiki.rename.box"), R_COLLAPSED);
    note_action_place_ = {};
    update_note_actions();
    Rwidget_focus(field);
    Rtext_input_select_all(field);
}

void App::finish_note_rename(const std::string& name, bool keep) {
    if (note_renaming_ < 0) return;
    const int row = std::exchange(note_renaming_, -1);
    Rwidget_set_visibility(id("wiki.rename.field"), R_COLLAPSED);
    Rwidget_focus(id("wiki"));
    if (!keep || row >= static_cast<int>(note_rows_.size())) return;
    const auto index = note_rows_[static_cast<size_t>(row)];
    const auto note = notes_[static_cast<size_t>(index)];
    if (name == note.title || name.empty()) return;
    // What is unsaved in the open note goes to its file first: the links in it may be renamed.
    if (current_note_modified_ && !save_note(true)) return;
    const auto open = current_note_ >= 0 && current_note_ < static_cast<int>(notes_.size()) ? notes_[static_cast<size_t>(current_note_)].path : std::filesystem::path{};
    try {
        const auto renamed = workspace_.rename_note(note, name);
        notes_ = workspace_.wiki_notes();
        current_note_ = -1;
        refresh_lists();
        const auto reopen = open == note.path ? renamed.path : open;
        const auto found = std::find_if(notes_.begin(), notes_.end(), [&](const auto& item) { return item.path == reopen; });
        if (found != notes_.end()) open_note(static_cast<int>(found - notes_.begin()));
        set_status("Renamed to " + renamed.title + " · the links to it follow");
    } catch (const std::exception& error) {
        set_status(error.what());
    }
}

// Once a frame: the pencil sits on the row under the pointer (and stays while the pointer is on the
// pencil itself); the field sits on the row being renamed.
void App::update_note_actions() {
    const auto list = id("wiki"), button = id("wiki.rename.box"), field = id("wiki.rename.field"), stage = id("wiki.stage");
    if (!Rwidget_is_valid(stage)) return;
    float ox = 0.0f, oy = 0.0f, ow = 0.0f, oh = 0.0f;
    Rwidget_get_rect(stage, &ox, &oy, &ow, &oh);
    const bool shown = ow > 0.0f && Rwidget_get_visibility(id("notes.body")) == R_VISIBLE;
    const auto place = [&](Rid widget, float left, float top, float right, float width) {
        const std::array<float, 4> at{std::round(left), std::round(top), std::round(right), std::round(width)};
        if (widget == field ? at == note_field_place_ : at == note_action_place_) return;
        (widget == field ? note_field_place_ : note_action_place_) = at;
        Rslot_set_padding(widget, at[0], at[1], at[2], 0.0f);
        if (widget == field) Rwidget_set_size(widget, at[3], -1.0f);
    };
    float rx = 0.0f, ry = 0.0f, rw = 0.0f, rh = 0.0f;
    if (note_renaming_ >= 0) {
        if (Rwidget_get_visibility(button) == R_VISIBLE) Rwidget_set_visibility(button, R_COLLAPSED);
        if (!shown || !Rlist_view_get_item_rect(list, note_renaming_, &rx, &ry, &rw, &rh)) return;
        place(field, rx - ox + 4.0f, ry - oy + (rh - 32.0f) * 0.5f, 0.0f, rw - 8.0f);
        // Leaving the field keeps what was written, as Enter does.
        const bool focused = Rwidget_is_focused(field) != 0;
        if (focused) note_rename_focused_ = true;
        else if (note_rename_focused_) {
            const char* text = Rtext_input_get_text(field);
            encore_pending_.push_back([this, name = std::string(text ? text : "")] { finish_note_rename(name, true); });
            note_rename_focused_ = false;
        }
        return;
    }
    int row = shown ? Rlist_view_get_hovered(list) : -1;
    if (row < 0 && shown && Rwidget_is_hovered(id("wiki.rename"))) row = note_action_row_;
    note_action_row_ = row;
    const bool here = row >= 0 && Rlist_view_get_item_rect(list, row, &rx, &ry, &rw, &rh);
    if ((Rwidget_get_visibility(button) == R_VISIBLE) != here) Rwidget_set_visibility(button, here ? R_VISIBLE : R_COLLAPSED);
    if (here) place(button, 0.0f, ry - oy + (rh - 28.0f) * 0.5f, (ox + ow) - (rx + rw) + 8.0f, 0.0f);
}

} // namespace stellar
