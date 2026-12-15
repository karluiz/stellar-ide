// Rows that fit a narrow window. Raven's boxes lay their children out at the size each asks for,
// so a row with more than its width runs past its edge or under its neighbour. A fitted row names
// what it can do without, in order: each frame it is measured, and while its content runs past
// its edge the next of those is set aside; once the row is wider again, everything comes back
// (and is set aside again only if it still does not fit).
#include "app.hpp"

#include <algorithm>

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
void App::fit_row(Rid row, std::vector<std::vector<Rid>> levels, Rid frame) {
    if (!Rwidget_is_valid(row)) return;
    for (auto& fitted : fit_rows_) {
        if (fitted.row == row) {
            fitted.levels = std::move(levels);
            fitted.frame = Rwidget_is_valid(frame) ? frame : row;
            return;
        }
    }
    FitRow fitted;
    fitted.row = row;
    fitted.frame = Rwidget_is_valid(frame) ? frame : row;
    fitted.levels = std::move(levels);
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
        } else if (!over && fitted.level > 0 && box.w > fitted.width_at_step + 24.0f) {
            for (const auto widget : fitted.hidden)
                if (Rwidget_is_valid(widget)) Rwidget_set_visibility(widget, R_VISIBLE);
            fitted.hidden.clear();
            fitted.level = 0;
            fitted.width_at_step = 0.0f;
        }
    }
}

} // namespace stellar
