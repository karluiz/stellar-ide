// The later rooms of the studio (Nebula): Levels, Story and Ship share one view, so each has the
// shape Sprites and Sound have: the list on the left, the thing in the middle, its checks beside
// it, and a line under it for the crew member whose craft it is. This file is what they share; each
// room fills the view in its own file (app_levels.cpp, app_story.cpp, app_ship.cpp).
#include "app.hpp"
#include "controls.hpp"

namespace stellar {

namespace {
constexpr int kRoomView = 10;   // in center.tabs, after Sound
}

bool App::room_shown() const { return active_view(id("center.tabs")) == kRoomView; }

void App::setup_rooms() {
    Rwidget_set_color_role(id("place.rail"), R_COLOR_PANEL, R_COLOR_CONTROL, 0.18f);
    Rwidget_set_color_role(id("place.side"), R_COLOR_PANEL, R_COLOR_CONTROL, 0.18f);
    const auto canvas = id("place.canvas");
    Rwidget_set_focusable(canvas, R_TRUE);
    Rcustom_set_paint_callback(canvas, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_room(widget, painter, width, height);
    }, this);
    Rwidget_set_event_callback(canvas, [](Rid widget, const REvent* event, void* user) -> int {
        return static_cast<App*>(user)->room_event(widget, event);
    }, this);
    // Enter sends the line under the room, as in every composer; Shift+Enter is a new line, and Enter
    // accepts an open suggestion first.
    Rwidget_set_event_callback(id("place.prompt"), [](Rid editor, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type != R_EVENT_KEY_DOWN || (event->key != R_KEY_ENTER && event->key != R_KEY_KP_ENTER) || (event->modifiers & R_MOD_SHIFT)) return R_FALSE;
        if (Rwindow_has_popup(app.window_)) return R_FALSE;
        const char* typed = Rtext_editor_get_text(editor);
        if (!typed || std::string_view(typed).find_first_not_of(" \t\r\n") == std::string_view::npos) return R_TRUE;   // (Enter never stops a run)
        app.room_send();
        return R_TRUE;
    }, this);
}

void App::show_room(Room room) {
    if (!project_store_.game) return;
    room_ = room;
    set_active_view(id("center.tabs"), kRoomView);
    room_painted_.clear();
    room_checked_ = {};
    levels_signature_.clear();
    story_signature_.clear();
    refresh_navigation();
    refresh_room();
}

void App::refresh_room() {
    if (!project_store_.game) return;
    // (Story is offered only when the game has words: asked a few seconds apart, wherever the person is)
    const auto now = std::chrono::steady_clock::now();
    if (now - room_checked_ >= std::chrono::milliseconds(1000)) {
        room_checked_ = now;
        static int turn = 0;
        if (turn++ % 5 == 0) {
            const bool words = game_has_words(workspace_.root(), project_store_.name);
            if (words != story_words_) story_words_ = words, Rwidget_set_visibility(id("nav.story"), words ? R_VISIBLE : R_COLLAPSED);
        }
        if (room_shown()) {
            if (room_ == Room::Levels) load_levels();
            else if (room_ == Room::Story) load_story();
            else read_game_facts(), room_painted_.clear();
        }
    }
    if (!room_shown()) return;
    const bool busy = lead_process_ && lead_process_->running();
    {
        const char* typed = Rtext_editor_get_text(id("place.prompt"));
        const bool written = typed && std::string_view(typed).find_first_not_of(" \t\r\n") != std::string_view::npos;
        paint_send("place", written ? (busy ? 2 : 1) : (busy ? 3 : 0), busy ? "Queue for the crew (Enter)" : "Send to the crew (Enter)", "Stop the run");
    }
    if (room_ == Room::Levels) fill_levels();
    else if (room_ == Room::Story) fill_story();
    else fill_ship();
}

// The line under the room goes to the crew as the room's own command, with what is open, and the
// room stays on screen.
void App::room_send() {
    const char* typed = Rtext_editor_get_text(id("place.prompt"));
    std::string said = typed ? typed : "";
    const auto first = said.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return;
    said = said.substr(first);
    Rtext_editor_set_text(id("place.prompt"), "");
    if (said.front() != '/') said = (room_ == Room::Levels ? "/level " : room_ == Room::Story ? "/story " : "") + said;
    const auto room = room_;
    Rtext_editor_set_text(id("composer"), said.c_str());
    composer_changed();
    start_run();   // (reads level_context() or story_context() while the room is still on screen)
    place_run_ = room == Room::Levels ? "level" : room == Room::Story ? "story" : "ship";
    show_room(room);
    set_status(room == Room::Levels ? "Sent to the level designer · the level shows here as it is written, the conversation in Chat"
               : room == Room::Story ? "Sent to the narrative designer · the scenes show here as they are written, the conversation in Chat"
                                     : "Sent to the crew · the conversation is in Chat");
}

bool App::room_action(const std::string& name) {
    if (name == "nav.levels") show_room(Room::Levels);
    else if (name == "nav.story") show_room(Room::Story);
    else if (name == "nav.ship") show_room(Room::Ship);
    else if (name == "place.send") {
        const char* typed = Rtext_editor_get_text(id("place.prompt"));
        const bool written = typed && std::string_view(typed).find_first_not_of(" \t\r\n") != std::string_view::npos;
        if (!written && lead_process_ && lead_process_->running()) stop_run();
        else room_send();
    } else return false;
    return true;
}

// ---- What the rooms build with ---------------------------------------------------------------------

Rid App::room_button(Rid parent, const std::string& text, std::function<void()> press, const std::string& tip, int kind) {
    const auto button = Rwidget_add_child(parent, controls::button(text.c_str(), kind == 1 ? controls::Button::Primary : kind == 2 ? controls::Button::Flat : controls::Button::Secondary));
    Rwidget_set_size(button, -1.0f, 32.0f);
    Rslot_set_valign(button, R_VALIGN_CENTER);
    if (!tip.empty()) Rwidget_set_tooltip(button, tip.c_str());
    // Every button with words carries its sign (DESIGN.md, Buttons): the rooms' verbs have these.
    static const std::pair<const char*, const char*> signs[] = {
        {"Text", "code"}, {"Pack", "archive"}, {"New level", "plus"}, {"New scene", "plus"}, {"Bring in from Tiled", "import"},
        {"Write the words", "write"}, {"Take the three latest builds' photographs", "space-picture"}, {"Show the folder", "files"},
        {"Read it", "read"}, {"Make the trailer", "play"}, {"Make it my call", "scales"}, {"Delete", "trash"}};
    for (const auto& [words, sign] : signs) if (text == words) Rbutton_set_icon(button, icon_texture(sign), 0.0f);
    Rwidget_set_accessible_name(button, text.c_str());
    room_words_[button] = text;   // (a narrow window takes a header button's word and gives it back: App::fit_studio)
    room_presses_.push_back(std::move(press));
    Rwidget_set_user_handle(button, reinterpret_cast<void*>(room_presses_.size()));
    Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
        // (run once the click is over: most of them rebuild the room)
        if (at > 0 && at <= app.room_presses_.size()) app.encore_pending_.push_back(app.room_presses_[at - 1]);
    }, this);
    return button;
}

Rid App::room_words(Rid parent, const std::string& text, const char* style, float size, bool wrap) {
    const auto label = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_LABEL));
    Rlabel_set_text(label, text.c_str());
    if (style) Rwidget_set_class(label, style);
    Rlabel_set_text_size(label, size);
    if (wrap) Rlabel_set_wrap(label, R_TRUE);
    return label;
}

// A line of a list: its name, a few words at its end, a press.
Rid App::room_row(Rid parent, const std::string& name, const std::string& value, bool chosen, bool warn, std::function<void()> press, const std::string& tip) {
    const auto button = Rwidget_add_child(parent, controls::row_button(34.0f, 8.0f, chosen));
    if (!tip.empty()) Rwidget_set_tooltip(button, tip.c_str());
    Rwidget_set_accessible_name(button, (name + (value.empty() ? "" : ", " + value)).c_str());
    const auto line = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(line, 8);
    Rwidget_set_hit_testable(line, R_FALSE);
    const auto words = room_words(line, name, nullptr, 13.0f);
    Rslot_set_fill(words, 1.0f);
    Rlabel_set_ellipsis(words, R_TRUE);
    if (!value.empty()) {
        const auto said = room_words(line, value, warn ? nullptr : "muted", warn ? 12.0f : 11.0f);
        if (warn) Rwidget_set_color_role(said, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
    }
    room_presses_.push_back(std::move(press));
    Rwidget_set_user_handle(button, reinterpret_cast<void*>(room_presses_.size()));
    Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
        if (at > 0 && at <= app.room_presses_.size()) app.encore_pending_.push_back(app.room_presses_[at - 1]);
    }, this);
    return button;
}

// A titled group in the side column; returns the box its lines go in.
Rid App::room_section(const std::string& title, const std::string& count) {
    const auto group = Rwidget_add_child(id("place.side.box"), Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(group, 6);
    Rslot_set_halign(group, R_HALIGN_FILL);
    const auto head = Rwidget_add_child(group, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(head, 8);
    Rslot_set_fill(room_words(head, title, nullptr, 14.0f), 1.0f);
    if (!count.empty()) room_words(head, count, "muted", 12.0f);
    const auto lines = Rwidget_add_child(group, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(lines, 0);
    Rslot_set_halign(lines, R_HALIGN_FILL);
    return lines;
}

// A check's mark, the same on every studio page: a check when it passes, a warning triangle when it
// fails, a hollow ring when it has not been measured. The shape tells them apart; the colour is the
// second way.
Rid App::check_mark(Rid line, bool passes, bool unknown) {
    if (unknown) {
        const auto ring = Rwidget_add_child(line, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(ring, 10, 10);
        Rwidget_set_metric(ring, R_METRIC_CORNER_RADIUS, 5.0f);
        Rborder_set_outline_role(ring, 1, R_COLOR_TEXT_PLACEHOLDER, 1.0f);
        Rwidget_set_hit_testable(ring, R_FALSE);
        Rslot_set_valign(ring, R_VALIGN_TOP);
        Rslot_set_padding(ring, 2, 4, 2, 0);
        return ring;
    }
    const auto sign = Rwidget_add_child(line, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(sign, 14, 14);
    Rimage_set_texture(sign, icon_texture(passes ? "check" : "alert"));
    Rimage_set_tint_role(sign, passes ? R_COLOR_SUCCESS : R_COLOR_WARNING, 1.0f);
    Rwidget_set_hit_testable(sign, R_FALSE);
    Rwidget_set_accessible_hidden(sign, R_TRUE);
    Rslot_set_valign(sign, R_VALIGN_TOP);
    Rslot_set_padding(sign, 0, 2, 0, 0);
    return sign;
}

// One check: its mark (also said in words to a screen reader), its title
// and what it found. A failing one can be pressed.
void App::room_check(Rid box, bool passes, const std::string& title, const std::string& words, std::function<void()> press, bool unknown) {
    const auto button = Rwidget_add_child(box, controls::row_button(-1.0f, 8.0f));
    Rwidget_set_tooltip(button, passes ? "It passes" : unknown ? "Stellar has not measured this yet" : "Write its fix in the line below");
    Rwidget_set_accessible_name(button, (title + (passes ? ", passes. " : unknown ? ", not measured yet. " : ", fails. ") + words).c_str());
    const auto line = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(line, 10);
    Rwidget_set_hit_testable(line, R_FALSE);
    Rslot_set_padding(line, 0, 7, 0, 7);
    check_mark(line, passes, unknown);
    const auto column = Rwidget_add_child(line, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(column, 1);
    Rslot_set_fill(column, 1.0f);
    room_words(column, title, nullptr, 13.0f);
    room_words(column, words, "muted", 12.0f, true);
    room_presses_.push_back(passes ? std::function<void()>([] {}) : std::move(press));
    Rwidget_set_user_handle(button, reinterpret_cast<void*>(room_presses_.size()));
    Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
        if (at > 0 && at <= app.room_presses_.size()) app.encore_pending_.push_back(app.room_presses_[at - 1]);
    }, this);
}

// Nothing to show yet: the middle says what the room is for and offers the first step (the caller
// adds the buttons to place.empty.bar).
void App::room_empty(const std::string& title, const std::string& words) {
    Rlabel_set_text(id("place.empty.title"), title.c_str());
    Rlabel_set_text(id("place.empty.words"), words.c_str());
    Rwidget_set_visibility(id("place.empty"), R_VISIBLE);
    Rwidget_set_visibility(id("place.canvas"), R_COLLAPSED);
    Rwidget_set_visibility(id("place.scroll"), R_COLLAPSED);
}

void App::paint_room(Rid widget, RPainter* painter, float width, float height) {
    if (room_ == Room::Levels) level_open_ == "#zones" ? paint_zones(widget, painter, width, height) : paint_level(widget, painter, width, height);
    else if (room_ == Room::Story) paint_story_map(widget, painter, width, height);
}

int App::room_event(Rid widget, const REvent* event) {
    if (room_ == Room::Levels) return level_event(widget, event);
    if (room_ == Room::Story && event->type == R_EVENT_MOUSE_DOWN && event->button == R_MOUSE_LEFT) {
        for (const auto& hit : story_hits_)
            if (event->local_x >= hit.x && event->local_x <= hit.x + hit.w && event->local_y >= hit.y && event->local_y <= hit.y + hit.h) {
                story_open_ = hit.scene;
                room_painted_.clear();
                return R_TRUE;
            }
    }
    return R_FALSE;
}

} // namespace stellar
