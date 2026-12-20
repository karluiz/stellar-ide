// Rows that fit a narrow window. Raven's boxes lay their children out at the size each asks for,
// so a row with more than its width runs past its edge or under its neighbour. A fitted row names
// what it can do without, in order: each frame it is measured, and while its content runs past
// its edge the next of those is set aside; once the row is wider again, everything comes back
// (and is set aside again only if it still does not fit).
#include "app.hpp"

#include <algorithm>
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

void App::refresh_fit_rows() {
    fit_rows_.erase(std::remove_if(fit_rows_.begin(), fit_rows_.end(), [](const FitRow& fitted) {
        return !Rwidget_is_valid(fitted.row);
    }), fit_rows_.end());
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
        }
    }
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

// Each frame: a list dragged wide gives way in a narrow window, down to its own 250, and is back at
// the width it was given when there is room again.
void App::refresh_columns() {
    for (int which = 0; which < 2; ++which) {
        auto& column = columns_[which];
        const float shown = std::min(column.width, std::round(std::max(kColumnWidth, column_room(which))));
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
    setup("files.column.edge", [](Rid, const REvent* event, void* user) -> int { return static_cast<App*>(user)->column_event(0, event); });
    setup("agents.column.edge", [](Rid, const REvent* event, void* user) -> int { return static_cast<App*>(user)->column_event(1, event); });
}

} // namespace stellar
