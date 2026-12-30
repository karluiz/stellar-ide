// Rows that fit a narrow window. Raven's boxes lay their children out at the size each asks for,
// so a row with more than its width runs past its edge or under its neighbour. A fitted row names
// what it can do without, in order: each frame it is measured, and while its content runs past
// its edge the next of those is set aside; once the row is wider again, everything comes back
// (and is set aside again only if it still does not fit).
#include "app.hpp"

#include "controls.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <cmath>

namespace stellar {
namespace {

struct Box {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
};

Box rect_of(Rid widget) {
    Box box;
    Rwidget_get_rect(widget, &box.x, &box.y, &box.w, &box.h);
    return box;
}

bool shown(Rid widget) {
    return Rwidget_is_valid(widget) && Rwidget_get_visibility(widget) == R_VISIBLE;
}

} // namespace

// `frame` is what tells that the window grew (the row itself by default): a row inside another
// grows when what it sets aside is beside it, and must not take that for more room.
void App::fit_row(Rid row, std::vector<std::vector<Rid>> levels, Rid frame, Rid stand_in, int stand_in_at) {
    if (!Rwidget_is_valid(row)) return;
    if (stand_in_at < 0) stand_in_at = static_cast<int>(levels.size());
    for (auto& fitted : fit_rows_) {
        if (fitted.row == row) {
            fitted.levels = std::move(levels);
            fitted.frame = Rwidget_is_valid(frame) ? frame : row;
            fitted.stand_in = stand_in;
            fitted.stand_in_at = stand_in_at;
            return;
        }
    }
    FitRow fitted;
    fitted.row = row;
    fitted.frame = Rwidget_is_valid(frame) ? frame : row;
    fitted.levels = std::move(levels);
    fitted.stand_in = stand_in;
    fitted.stand_in_at = stand_in_at;
    fit_rows_.push_back(std::move(fitted));
}

bool App::set_aside(Rid widget) const {
    // (also what was not showing yet when its level went: a figure with no number so far)
    for (const auto& fitted : fit_rows_)
        for (int level = 0; level < fitted.level && level < static_cast<int>(fitted.levels.size()); ++level)
            if (const auto& gone = fitted.levels[static_cast<size_t>(level)]; std::find(gone.begin(), gone.end(), widget) != gone.end()) return true;
    return false;
}

// The content of a row runs past its right edge: its last visible child ends beyond it.
bool App::row_overflows(Rid row) const {
    const auto box = rect_of(row);
    // (a filling row left no room at all has width 0: whatever it shows runs past it)
    float right = box.x;
    for (int i = 0; i < Rwidget_get_child_count(row); ++i) {
        const auto child = Rwidget_get_child(row, i);
        if (!shown(child)) continue;
        const auto part = rect_of(child);
        right = std::max(right, part.x + part.w);
        // A row inside it that takes the room left over is given less than it shows when there is none:
        // its own content then runs under what stands after it (a run's checks under "Play back").
        if (Rwidget_get_type(child) != R_WIDGET_HBOX) continue;
        for (int j = 0; j < Rwidget_get_child_count(child); ++j) {
            const auto inner = Rwidget_get_child(child, j);
            if (!shown(inner)) continue;
            const auto piece = rect_of(inner);
            if (piece.w > 0.0f && piece.x + piece.w > part.x + part.w + 0.5f) return true;
        }
    }
    return right > box.x + box.w + 0.5f;
}

// The header: what is said on the left (the chat, its state, its clock) reaches the actions on
// the right.
bool App::header_overflows() const {
    float left = 0.0f, right = 1e9f;
    for (const char* name : {"workspace.add", "mission.name", "run.title", "run.state", "run.timing"}) {
        const auto widget = id(name);
        if (!shown(widget)) continue;
        const auto box = rect_of(widget);
        if (box.w > 0.0f) left = std::max(left, box.x + box.w);
    }
    for (const char* name : {"mission.header.review", "mission.header.return", "run.retry", "run.stop", "captain.button", "encore.toggle"}) {
        const auto widget = id(name);
        if (!shown(widget)) continue;
        const auto box = rect_of(widget);
        if (box.w > 0.0f) right = std::min(right, box.x);
    }
    return left + 12.0f > right;
}

// Canvas pages (DESIGN.md): what is written for the canvas sits in a dock at the foot of it, centred,
// as wide as every composer (860 at most) and as tall as its content. Returns the dock's height, 0 before the first layout.
float App::place_canvas_dock(Rid shell, std::array<float, 3>& placed) {
    const auto content = Rwidget_get_child(shell, 0);
    if (!Rwidget_is_valid(content)) return 0.0f;
    const auto canvas = rect_of(Rwidget_get_parent(shell));
    float width = 0.0f, height = 0.0f;
    Rwidget_get_desired_size(content, &width, &height);
    if (canvas.w <= 1.0f || height <= 0.0f) return 0.0f;
    const float target = std::ceil(height + 24.0f);  // 12px padding on each side, the border inside it: Chat's measure
    const std::array<float, 3> place{canvas.w, canvas.h, target};
    if (place != placed) {
        placed = place;
        Rslot_set_size(shell, std::max(120.0f, std::min(860.0f, canvas.w - 32.0f)), target);
        Rslot_set_position(shell, 0.0f, -target - 16.0f);
        Rwindow_request_redraw(window_);
    }
    return target;
}

// Missions: the flight plan's tools share a line with its tabs, from the right. When the two would
// meet, the count of steps is the first to go, then the zoom (Fit stays); each is back when there
// is room for it again. The brief is docked at the foot of the plan and the zoom reads the plan's.
void App::refresh_mission_tools() {
    const auto tools = id("endurance.graph.tools");
    const auto summary = id("endurance.summary");
    if (!shown(tools)) return;
    place_canvas_dock(id("endurance.composer.shell"), mission_dock_place_);
    float x = 0.0f, y = 0.0f, zoom = 1.0f;
    Rnode_graph_get_view(id("endurance.graph"), &x, &y, &zoom);
    if (const int percent = static_cast<int>(std::lround(zoom * 100.0f)); percent != mission_zoom_shown_) {
        mission_zoom_shown_ = percent;
        const auto text = std::to_string(percent) + "%";
        Rbutton_set_text(id("endurance.graph.zoom"), text.c_str());
        Rwidget_set_accessible_name(id("endurance.graph.zoom"), ("Zoom to 100%, currently " + text).c_str());
    }
    const auto line = rect_of(Rwidget_get_parent(tools));
    const auto box = rect_of(tools);
    if (line.w <= 1.0f || box.w <= 0.0f) return;
    static float summary_width = 0.0f;
    const float tabs = 256.0f;        // Flight plan · YAML · Flights, and the margin after them
    const float zoom_width = 120.0f;  // minus, the value, plus
    const Rid zoom_parts[] = {id("endurance.graph.zoom.out.box"), id("endurance.graph.zoom"), id("endurance.graph.zoom.in.box")};
    const float room = line.w - box.w;
    const auto show = [](Rid widget, bool on) { Rwidget_set_visibility(widget, on ? R_VISIBLE : R_COLLAPSED); };
    if (shown(summary)) {
        const auto words = rect_of(summary);
        if (words.w > 0.0f) summary_width = words.w + 12.0f;
        if (room < tabs) show(summary, false);
    } else if (shown(zoom_parts[1])) {
        if (room < tabs) for (const auto part : zoom_parts) show(part, false);
        else if (room - summary_width >= tabs + 24.0f) show(summary, true);
    } else if (room - zoom_width >= tabs + 24.0f) {
        for (const auto part : zoom_parts) show(part, true);
    }
}

void App::refresh_fit_rows() {
    refresh_mission_tools();
    fit_rows_.erase(std::remove_if(fit_rows_.begin(), fit_rows_.end(), [](const FitRow& fitted) {
        return !Rwidget_is_valid(fitted.row);
    }), fit_rows_.end());
    bool restored = false;
    for (auto& fitted : fit_rows_) {
        const auto box = rect_of(Rwidget_is_valid(fitted.frame) ? fitted.frame : fitted.row);
        if (!shown(fitted.row)) continue;
        const bool header = fitted.row == id("app.header");
        const bool over = header ? header_overflows() : row_overflows(fitted.row);
        if (over && fitted.level < static_cast<int>(fitted.levels.size())) {
            for (const auto widget : fitted.levels[static_cast<size_t>(fitted.level)]) {
                if (!shown(widget)) continue;
                Rwidget_set_visibility(widget, R_COLLAPSED);
                fitted.hidden.push_back(widget);
            }
            ++fitted.level;
            fitted.width_at_step = box.w;
            // with every level gone, one button stands in for them (an answer's More)
            if (fitted.level == fitted.stand_in_at && Rwidget_is_valid(fitted.stand_in))
                Rwidget_set_visibility(fitted.stand_in, R_VISIBLE);
        } else if (!over && fitted.level > 0 && box.w > fitted.width_at_step + 24.0f) {
            for (const auto widget : fitted.hidden)
                if (Rwidget_is_valid(widget)) Rwidget_set_visibility(widget, R_VISIBLE);
            fitted.hidden.clear();
            if (Rwidget_is_valid(fitted.stand_in)) Rwidget_set_visibility(fitted.stand_in, R_COLLAPSED);
            fitted.level = 0;
            fitted.width_at_step = 0.0f;
            restored = true;
        }
    }
    // (a figure kept back while its level was aside is due again: the run's line writes its figures anew)
    if (restored) update_run_close_figures();
}

namespace {
constexpr const char* kColumns[] = {"files.column", "agents.column"};
constexpr float kColumnWidth = 250.0f;
} // namespace

void App::size_column(int which, float width) {
    columns_[which].width = std::round(std::clamp(width, 180.0f, std::max(180.0f, std::min(520.0f, column_room(which)))));
    refresh_columns();
}

// What a list may take of its page: the editor beside it keeps 420.
float App::column_room(int which) const {
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
    Rwidget_get_rect(Rwidget_get_parent(id(kColumns[which])), &x, &y, &width, &height);
    return width > 1.0f ? width - 420.0f : 520.0f;
}

// Each frame: a list dragged wide gives way in a narrow window, down to 180, and is back at
// the width it was given when there is room again.
void App::refresh_columns() {
    for (int which = 0; which < 2; ++which) {
        auto& column = columns_[which];
        float shown = std::min(column.width, std::round(std::max(180.0f, column_room(which))));   // (down to what a drag allows)
        // (a page too narrow for the list and anything beside it: the list keeps two fifths, so
        // what is open, or the words that say nothing is, still has lines to stand on)
        float x = 0.0f, y = 0.0f, page = 0.0f, height = 0.0f;
        Rwidget_get_rect(Rwidget_get_parent(id(kColumns[which])), &x, &y, &page, &height);
        if (page > 1.0f && page < 500.0f) shown = std::min(shown, std::round(std::max(120.0f, page * 0.4f)));
        if (shown == column.shown) continue;
        column.shown = shown;
        Rwidget_set_size(id(kColumns[which]), shown, -1.0f);
    }
}

int App::column_event(int which, const REvent* event) {
    auto& column = columns_[which];
    const auto edge = id((std::string(kColumns[which]) + ".edge").c_str());
    switch (event->type) {
    case R_EVENT_MOUSE_ENTER: column.hovered = true; break;
    case R_EVENT_MOUSE_LEAVE: column.hovered = false; break;
    case R_EVENT_MOUSE_DOWN:
        if (event->button != R_MOUSE_LEFT) return R_FALSE;
        if (event->clicks >= 2) {
            column.dragged = false;
            size_column(which, kColumnWidth);
            save_profile();
        } else {
            column.dragged = true;
            column.grabbed_at = event->x;
            column.grabbed_width = column.shown;
        }
        break;
    default: return R_FALSE;
    }
    Rwidget_invalidate(edge);
    return event->type != R_EVENT_MOUSE_ENTER && event->type != R_EVENT_MOUSE_LEAVE;
}

// The drag itself, from the window: the pointer leaves the line at once, and the line has no hold on it.
bool App::drag_column(const REvent* event) {
    for (int which = 0; which < 2; ++which) {
        auto& column = columns_[which];
        if (!column.dragged) continue;
        if (event->type == R_EVENT_MOUSE_MOVE) {
            size_column(which, column.grabbed_width + event->x - column.grabbed_at);
            Rwidget_set_cursor(Rwindow_get_content(window_), R_CURSOR_RESIZE_H);
        } else if (event->type == R_EVENT_MOUSE_UP) {
            column.dragged = false;
            Rwidget_set_cursor(Rwindow_get_content(window_), R_CURSOR_ARROW);
            if (column.width != column.grabbed_width) save_profile();
        } else {
            continue;
        }
        Rwidget_invalidate(id((std::string(kColumns[which]) + ".edge").c_str()));
        return true;
    }
    return false;
}

// The line between a list and its editor: a hairline that fades out at both ends, so it parts the
// two without closing a box; the accent while it is pointed at or dragged.
void App::setup_columns() {
    const auto setup = [&](const char* name, RWidgetEventCallback events) {
        const auto edge = id(name);
        Rwidget_set_hit_testable(edge, R_TRUE);
        Rwidget_set_cursor(edge, R_CURSOR_RESIZE_H);
        Rwidget_set_event_callback(edge, events, this);
        Rcustom_set_paint_callback(edge, [](Rid widget, RPainter* painter, float width, float height, void* user) {
            const auto& app = *static_cast<App*>(user);
            const auto& column = app.columns_[widget == app.id("files.column.edge") ? 0 : 1];
            const bool lit = column.hovered || column.dragged;
            float c[4];
            Rwidget_get_color(widget, lit ? R_COLOR_ACCENT : R_COLOR_BORDER, &c[0], &c[1], &c[2], &c[3]);
            const float thick = lit ? 2.0f : 1.0f, x = std::round(width * 0.6f), fade = std::min(96.0f, height * 0.25f);
            constexpr int kSteps = 24;
            const float step = fade / kSteps;
            for (int i = 0; i < kSteps; ++i) {
                const float t = (static_cast<float>(i) + 0.5f) / kSteps, alpha = c[3] * t * t * (3.0f - 2.0f * t);
                Rdraw_rect(painter, x, static_cast<float>(i) * step, thick, step, 0.0f, c[0], c[1], c[2], alpha);
                Rdraw_rect(painter, x, height - static_cast<float>(i + 1) * step, thick, step, 0.0f, c[0], c[1], c[2], alpha);
            }
            Rdraw_rect(painter, x, fade, thick, height - 2.0f * fade, 0.0f, c[0], c[1], c[2], c[3]);
        }, this);
    };
    // Worktrees' list and the one chosen, and Knowledge's notes and the one open, are parted by the same line; it is not dragged.
    for (const char* line : {"mission.column.edge", "notes.column.edge", "proposal.column.edge"})
    Rcustom_set_paint_callback(id(line), [](Rid widget, RPainter* painter, float width, float height, void*) {
        float c[4];
        Rwidget_get_color(widget, R_COLOR_BORDER, &c[0], &c[1], &c[2], &c[3]);
        const float x = std::round(width * 0.5f), fade = std::min(96.0f, height * 0.25f);
        constexpr int kSteps = 24;
        const float step = fade / kSteps;
        for (int i = 0; i < kSteps; ++i) {
            const float t = (static_cast<float>(i) + 0.5f) / kSteps, alpha = c[3] * t * t * (3.0f - 2.0f * t);
            Rdraw_rect(painter, x, static_cast<float>(i) * step, 1.0f, step, 0.0f, c[0], c[1], c[2], alpha);
            Rdraw_rect(painter, x, height - static_cast<float>(i + 1) * step, 1.0f, step, 0.0f, c[0], c[1], c[2], alpha);
        }
        Rdraw_rect(painter, x, fade, 1.0f, height - 2.0f * fade, 0.0f, c[0], c[1], c[2], c[3]);
    }, this);
    setup("files.column.edge", [](Rid, const REvent* event, void* user) -> int { return static_cast<App*>(user)->column_event(0, event); });
    setup("agents.column.edge", [](Rid, const REvent* event, void* user) -> int { return static_cast<App*>(user)->column_event(1, event); });
}

// ---- The studio in a narrow window ----------------------------------------------------------------
// A studio page is a list, the work and a column beside it (the next move, the checks). Their widths
// are fixed, so in a laptop's window the work was left a strip and drew over itself. Under 1000 of
// page the column beside folds away and a button in the page's header brings it back in the list's
// place; under 700 the list keeps 184 and the button its sign. Each frame, after the pages have said what they show.
void App::fit_studio() {
    struct Page { bool here; Rid row, rail, rail_line, side, side_line, fold; float rail_wide, side_wide; };
    const Page pages[] = {
        {stage_shown(), id("stage.row"), R_INVALID_ID, R_INVALID_ID, id("stage.side"), id("stage.side.line"), id("stage.fold"), 0.0f, 320.0f},
        {sprites_shown(), Rwidget_get_parent(id("sprites.rail")), id("sprites.rail"), id("sprites.rail.line"), id("sprites.side"), id("sprites.side.line"), id("sprites.fold"), 212.0f, 300.0f},
        {music_shown(), Rwidget_get_parent(id("music.rail")), id("music.rail"), id("music.rail.line"), id("music.side"), id("music.side.line"), id("music.fold"), 232.0f, 300.0f},
        {room_shown(), Rwidget_get_parent(id("place.rail")), id("place.rail"), id("place.rail.line"), id("place.side"), id("place.side.line"), id("place.fold"), 232.0f, 320.0f},
    };
    for (size_t i = 0; i < std::size(pages); ++i) {
        const auto& page = pages[i];
        auto& fit = studio_fit_[i];
        if (!page.here) continue;
        const float wide = rect_of(page.row).w;
        if (wide <= 0.0f) continue;
        if (!fit.narrow && wide < 1000.0f) fit.narrow = true;
        else if (fit.narrow && wide > 1040.0f) fit.narrow = false, studio_side_open_ = false;
        const bool want_side = !fit.narrow || studio_side_open_;
        if (!want_side && shown(page.side)) {
            Rwidget_set_visibility(page.side, R_COLLAPSED), Rwidget_set_visibility(page.side_line, R_COLLAPSED);
            fit.side_folded = true;
        } else if (want_side && fit.side_folded) {
            fit.side_folded = false;
            // (the Stage shows its own each frame; a place only when it has something in it)
            const bool has = i == 3 ? Rwidget_get_child_count(id("place.side.box")) > 0 || shown(id("place.crew")) : true;
            if (i != 0 && has) Rwidget_set_visibility(page.side, R_VISIBLE), Rwidget_set_visibility(page.side_line, R_VISIBLE);
        }
        const bool fold = Rwidget_is_valid(page.fold);
        if (fold) {
            const auto wanted = fit.narrow && (fit.side_folded || shown(page.side)) ? R_VISIBLE : R_COLLAPSED;
            if (Rwidget_get_visibility(page.fold) != wanted) Rwidget_set_visibility(page.fold, wanted);
            controls::set_segment(page.fold, fit.narrow && studio_side_open_);
        }
        // Under 700 there is no room for the work and the column: opened, the column takes the work's place.
        const bool slim = wide < 700.0f;
        const bool over = slim && fit.narrow && studio_side_open_;
        if (over != fit.over) {
            fit.over = over;
            Rid work = R_INVALID_ID;
            for (int k = 0; k < Rwidget_get_child_count(page.row) && !Rwidget_is_valid(work); ++k) {
                const auto child = Rwidget_get_child(page.row, k);
                if (child != page.rail && child != page.rail_line && child != page.side && child != page.side_line) work = child;
            }
            if (Rwidget_is_valid(work)) Rwidget_set_visibility(work, over ? R_COLLAPSED : R_VISIBLE);
            Rwidget_set_size(page.side, over ? -1.0f : page.side_wide, -1.0f);
            Rslot_set_fill(page.side, over ? 1.0f : 0.0f);
            // (the button that opened it is in the work's header: the same one stands over the column)
            static constexpr const char* kBack[] = {"stage.back", "sprites.back", "music.back", "place.back"};
            Rwidget_set_visibility(id(kBack[i]), over ? R_VISIBLE : R_COLLAPSED);
        }
        if (!Rwidget_is_valid(page.rail)) continue;
        // The column beside takes the list's place while it is open in a narrow window.
        const bool want_rail = !(fit.narrow && studio_side_open_) || slim;
        if (!want_rail && shown(page.rail)) {
            Rwidget_set_visibility(page.rail, R_COLLAPSED), Rwidget_set_visibility(page.rail_line, R_COLLAPSED);
            fit.rail_folded = true;
        } else if (want_rail && fit.rail_folded) {
            fit.rail_folded = false;
            Rwidget_set_visibility(page.rail, R_VISIBLE), Rwidget_set_visibility(page.rail_line, R_VISIBLE);
        }
        if (slim != fit.slim) {
            fit.slim = slim;
            Rwidget_set_size(page.rail, slim ? 184.0f : page.rail_wide, -1.0f);
            // (its button keeps its sign and its tooltip)
            if (fold) Rbutton_set_text(page.fold, slim ? "" : i == 0 ? "Studio" : "Checks");
        }
    }
    // The work side at 900 pixels. Missions: the count of steps lay under the tabs, so it goes before
    // Fit and Auto layout do. Review: the three actions keep a short word, and the run's line is not
    // drawn under them.
    {
        const auto tools = id("endurance.graph.tools");
        const float room = rect_of(Rwidget_get_parent(tools)).w;
        if (room > 0.0f) {
            const auto wanted = room < 760.0f ? R_COLLAPSED : R_VISIBLE;
            if (Rwidget_get_visibility(id("endurance.summary")) != wanted) Rwidget_set_visibility(id("endurance.summary"), wanted);
            // The mission's name is not cut for a word: Schedule keeps its sign.
            const bool tight = room < 700.0f;
            if (tight != missions_tight_) {
                missions_tight_ = tight;
            }
        }
        const float head = rect_of(id("checkpoint.header")).w;
        if (head > 0.0f) {
            const bool tight = review_tight_ ? head < 800.0f : head < 760.0f;
            if (tight != review_tight_) {
                review_tight_ = tight;
                Rbutton_set_text(id("checkpoint.restore"), tight ? "Undo all" : "Undo everything");
                Rbutton_set_text(id("review.prove"), tight ? "Build" : "Build and test it");
                Rbutton_set_text(id("review.keep.all"), tight ? "Keep all" : "Keep everything");
            }
        }
    }
    // Agents: Card and Markdown keep their signs when the row over the definition cannot hold their words.
    {
        const float room = rect_of(Rwidget_get_parent(id("agent.docs.toggle"))).w;
        if (room > 0.0f) {
            const bool tight = agent_mode_tight_ ? room < 420.0f : room < 390.0f;
            if (tight != agent_mode_tight_) {
                agent_mode_tight_ = tight;
                Rbutton_set_text(id("agent.mode.card"), tight ? "" : "Card");
                Rbutton_set_text(id("agent.mode.source"), tight ? "" : "Markdown");
            }
        }
    }
    // The sprite editor's line of keys lay over the tools when the canvas is shorter than they are.
    if (sprites_shown()) {
        const float tall = rect_of(id("sprites.canvas")).h;
        if (tall > 0.0f) {
            const bool is_short = sprites_short_ ? tall < 300.0f : tall < 270.0f;
            if (is_short != sprites_short_) {
                sprites_short_ = is_short;
                Rwidget_set_visibility(id("sprites.keys"), sprites_keys_wanted_ && !is_short ? R_VISIBLE : R_COLLAPSED);
            }
        }
    }
    // Levels, Story and Ship make their header's buttons themselves: in a very narrow window they keep
    // their signs and give their words back when there is room.
    if (room_shown()) {
        for (auto it = room_words_.begin(); it != room_words_.end();) it = Rwidget_is_valid(it->first) ? std::next(it) : room_words_.erase(it);
        const bool slim = studio_fit_[3].slim;
        const auto bar = id("place.bar");
        const int count = Rwidget_get_child_count(bar);
        if (slim != room_slim_ || count != room_bar_count_) {
            room_slim_ = slim, room_bar_count_ = count;
            for (int k = 0; k < count; ++k) {
                const auto button = Rwidget_get_child(bar, k);
                const auto found = room_words_.find(button);
                if (found != room_words_.end()) Rbutton_set_text(button, slim ? "" : found->second.c_str());
            }
            Rwidget_set_visibility(id("place.meta"), slim ? R_COLLAPSED : R_VISIBLE);
        }
    }
    // The line under a page's title wraps when it does not fit; pointed at, it also says all of itself.
    {
        static constexpr const char* kLines[] = {"stage.build.what", "sprites.sheet", "music.line", "place.line"};
        for (size_t i = 0; i < std::size(kLines); ++i) {
            const auto label = id(kLines[i]);
            const char* said = Rlabel_get_text(label);
            if (!said || studio_line_tips_[i] == said) continue;
            studio_line_tips_[i] = said;
            Rwidget_set_hit_testable(label, R_TRUE);
            Rwidget_set_tooltip(label, said);
        }
    }
    // The Stage at rest in a short window: the drawing goes, the words and the button stay.
    if (stage_shown()) {
        const float tall = rect_of(id("stage.frame")).h;
        const auto art = id("stage.empty.art");
        if (tall > 0.0f && tall < 430.0f && shown(art)) Rwidget_set_visibility(art, R_COLLAPSED);
        else if (tall > 470.0f && Rwidget_get_visibility(art) == R_COLLAPSED) Rwidget_set_visibility(art, R_VISIBLE);
    }
}

} // namespace stellar
