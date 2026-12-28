#include "controls.hpp"

#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

namespace stellar::controls {

float height(Button kind) {
    return kind == Button::Chrome ? 28.0f : kind == Button::Inline ? 26.0f : kind == Button::Glyph ? 20.0f : 32.0f;
}

void style(Rid button, Button kind) {
    switch (kind) {
    case Button::Primary: Rbutton_set_style(button, R_BUTTON_PRIMARY); break;
    case Button::Secondary:
    case Button::Quiet:
    case Button::Destroy:
    case Button::Danger: Rbutton_set_style(button, R_BUTTON_DEFAULT); break;
    default: Rbutton_set_style(button, R_BUTTON_FLAT); break;
    }
    if (kind == Button::Danger) Rwidget_set_class(button, "danger");
    if (kind == Button::Destroy) Rwidget_set_class(button, "destroy");
    if (kind == Button::Quiet) Rwidget_set_class(button, "quiet");
    Rwidget_set_size(button, -1.0f, height(kind));
    if (kind == Button::Glyph) {
        Rwidget_set_size(button, 20.0f, 20.0f);
        Rwidget_set_metric(button, R_METRIC_PADDING_X, 0.0f);
        Rwidget_set_metric(button, R_METRIC_PADDING_Y, 0.0f);
    }
}

void set_segment(Rid button, bool chosen) {
    if (!Rwidget_is_valid(button)) return;
    Rbutton_set_style(button, chosen ? R_BUTTON_DEFAULT : R_BUTTON_FLAT);
    Rwidget_set_class(button, chosen ? "segment-chosen" : "segment");
    Rwidget_set_accessible_role(button, R_ROLE_RADIO_BUTTON);
    Rwidget_set_accessible_checked(button, chosen ? 1 : 0);
}

namespace {
struct Rest {
    std::string words;
    bool primary = false;
};
std::map<Rid, Rest>& busy_words() {
    static std::map<Rid, Rest> rests;   // what each busy button said and wore before
    return rests;
}
} // namespace

void busy(Rid button, const char* words, bool primary) {
    if (!Rwidget_is_valid(button)) return;
    auto& said = busy_words();
    if (!said.count(button)) {
        const auto label = Rwidget_get_child(button, 0);
        const char* text = Rwidget_is_valid(label) && Rwidget_get_type(label) == R_WIDGET_LABEL ? Rlabel_get_text(label) : nullptr;
        said[button] = {text ? text : "", primary};
        float x = 0, y = 0, width = 0, height = 0;
        Rwidget_get_rect(button, &x, &y, &width, &height);
        if (width > 0.0f) Rwidget_set_min_size(button, width, -1.0f);
    }
    // A button that is only a sign keeps it: words put on it would take the sign's place, and it would come back as an
    // empty disc. It is only put out of reach while it works.
    if (const auto face = Rwidget_get_child(button, 0); Rwidget_is_valid(face) && Rwidget_get_type(face) != R_WIDGET_LABEL) {
        Rwidget_set_enabled(button, R_FALSE);
        return;
    }
    // (not a dimmed accent, whose words could not be read)
    if (primary) Rbutton_set_style(button, R_BUTTON_DEFAULT);
    Rbutton_set_text(button, words);
    Rwidget_set_enabled(button, R_FALSE);
}

void rested(Rid button) {
    auto& said = busy_words();
    const auto found = said.find(button);
    if (found == said.end()) return;
    const auto rest = found->second;
    said.erase(found);
    if (!Rwidget_is_valid(button)) return;
    if (const auto face = Rwidget_get_child(button, 0); Rwidget_is_valid(face) && Rwidget_get_type(face) != R_WIDGET_LABEL) {
        Rwidget_set_min_size(button, 0.0f, -1.0f);
        Rwidget_set_enabled(button, R_TRUE);
        return;
    }
    if (rest.primary) Rbutton_set_style(button, R_BUTTON_PRIMARY);
    Rbutton_set_text(button, rest.words.c_str());
    Rwidget_set_min_size(button, 0.0f, -1.0f);
    Rwidget_set_enabled(button, R_TRUE);
}

void quiet_glyph(Rid button, Rid glyph) {
    Rwidget_set_opacity(glyph, 0.62f);
    Rwidget_set_event_callback(button, [](Rid, const REvent* event, void* user) -> int {
        const auto image = static_cast<Rid>(reinterpret_cast<std::uintptr_t>(user));
        if (!Rwidget_is_valid(image)) return R_FALSE;
        if (event->type == R_EVENT_MOUSE_ENTER || event->type == R_EVENT_FOCUS_GAINED) Rwidget_set_opacity(image, 1.0f);
        else if (event->type == R_EVENT_MOUSE_LEAVE || event->type == R_EVENT_FOCUS_LOST) Rwidget_set_opacity(image, 0.62f);
        return R_FALSE;
    }, reinterpret_cast<void*>(static_cast<std::uintptr_t>(glyph)));
}

Rid button(const char* text, Button kind) {
    const auto created = Rbutton_create(text);
    style(created, kind);
    return created;
}

Rid icon_button(Rid texture, const char* accessible_name, Button kind) {
    const float side = height(kind);
    const auto overlay = Rwidget_create(R_WIDGET_OVERLAY);
    Rwidget_set_size(overlay, side, side);
    const auto created = Rwidget_add_child(overlay, button("", kind));
    Rwidget_set_size(created, side, side);
    Rwidget_set_metric(created, R_METRIC_PADDING_X, 0.0f);
    Rwidget_set_accessible_name(created, accessible_name);
    const float glyph = kind == Button::Inline || kind == Button::Glyph ? 14.0f : 16.0f;
    const auto image = Rwidget_add_child(overlay, Rwidget_create(R_WIDGET_IMAGE));
    if (texture != R_INVALID_ID) Rimage_set_texture(image, texture);
    Rwidget_set_size(image, glyph, glyph);
    Rimage_set_tint_text(image, R_TRUE);
    Rwidget_set_hit_testable(image, R_FALSE);
    Rwidget_set_accessible_hidden(image, R_TRUE);
    Rslot_set_halign(image, R_HALIGN_CENTER);
    Rslot_set_valign(image, R_VALIGN_CENTER);
    return overlay;
}

void choose_row(Rid row, bool chosen) {
    Rbutton_set_style(row, chosen ? R_BUTTON_DEFAULT : R_BUTTON_FLAT);
    Rwidget_set_class(row, chosen ? "row-chosen" : "row");
}

namespace { bool scrim_bare = false; }
void scrim_without_tint(bool bare) { scrim_bare = bare; }

void paint_scrim(Rid widget, RPainter* painter, float width, float height, void*) {
    float c[4];
    Rwidget_get_color(widget, R_COLOR_WINDOW, &c[0], &c[1], &c[2], &c[3]);
    const bool light = c[0] + c[1] + c[2] > 1.5f;
    Rdraw_glass(painter, 0, 0, width, height, 0, light ? c[0] * 0.55f : c[0] * 0.25f, light ? c[1] * 0.55f : c[1] * 0.25f, light ? c[2] * 0.58f : c[2] * 0.25f, scrim_bare ? 0.04f : light ? 0.22f : 0.30f);
}

void primary_live(Rid button, bool live) {
    if (!Rwidget_is_valid(button)) return;
    Rwidget_set_enabled(button, live ? R_TRUE : R_FALSE);
    Rbutton_set_style(button, live ? R_BUTTON_PRIMARY : R_BUTTON_FLAT);
    Rwidget_set_metric(button, R_METRIC_BORDER_WIDTH, live ? 0.0f : 1.0f);
    Rwidget_set_color_role(button, R_COLOR_CONTROL_BORDER, R_COLOR_BORDER, live ? 0.0f : 1.0f);
    // (quiet, and still read: the placeholder's ink, not the disabled one over a tint)
    if (live) Rwidget_set_color_role(button, R_COLOR_TEXT_DISABLED, R_COLOR_TEXT_DISABLED, 1.0f);
    else Rwidget_set_color_role(button, R_COLOR_TEXT_DISABLED, R_COLOR_TEXT_PLACEHOLDER, 1.0f);
}

void danger(Rid button) {
    if (!Rwidget_is_valid(button)) return;
    Rwidget_set_color_role(button, R_COLOR_TEXT, R_COLOR_DANGER, 1.0f);
    Rwidget_set_color_role(button, R_COLOR_CONTROL, R_COLOR_DANGER, 0.0f);
    Rwidget_set_color_role(button, R_COLOR_CONTROL_HOVERED, R_COLOR_DANGER, 0.14f);
    Rwidget_set_color_role(button, R_COLOR_CONTROL_PRESSED, R_COLOR_DANGER, 0.24f);
    Rwidget_set_color_role(button, R_COLOR_CONTROL_BORDER, R_COLOR_DANGER, 0.45f);
    Rwidget_set_metric(button, R_METRIC_BORDER_WIDTH, 1.0f);
}

Rid row_button(float height, float padding, bool chosen) {
    const auto row = Rbutton_create("");
    choose_row(row, chosen);
    Rwidget_set_tooltip_beside(row, R_TRUE);   // under the pointer it would cover the next row
    Rwidget_set_metric(row, R_METRIC_BORDER_WIDTH, 0.0f);
    Rslot_set_halign(row, R_HALIGN_FILL);
    Rwidget_set_size(row, -1.0f, height);
    Rwidget_set_metric(row, R_METRIC_PADDING_X, padding);
    Rwidget_set_metric(row, R_METRIC_CORNER_RADIUS, 10.0f);
    return row;
}

Rid list_row(Rid window, const std::string& title, const std::string& detail, bool selected) {
    const auto row = row_button(32.0f, 8.0f, selected);
    const auto line = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(line, 8);
    Rwidget_set_hit_testable(line, R_FALSE);
    Rslot_set_halign(line, R_HALIGN_FILL);
    Rslot_set_valign(line, R_VALIGN_CENTER);
    const auto label = Rwidget_add_child(line, Rlabel_create(title.c_str()));
    Rlabel_set_ellipsis(label, R_TRUE);
    Rslot_set_fill(label, 1);
    Rwidget_set_hit_testable(label, R_FALSE);
    if (!detail.empty()) {
        const auto muted = Rwidget_add_child(line, Rlabel_create(detail.c_str()));
        Rlabel_set_text_size(muted, 12);
        Rwidget_set_class(muted, "muted");
        Rwidget_set_hit_testable(muted, R_FALSE);
        Rslot_set_valign(muted, R_VALIGN_CENTER);
    }
    Rwidget_set_tooltip(row, title.c_str());
    Rwidget_set_accessible_name(row, (detail.empty() ? title : title + ", " + detail).c_str());
    return row;
}

Rid status_dot(Rid window, const std::string& state) {
    const auto dot = Rlabel_create("\xE2\x97\x8F");
    Rlabel_set_text_size(dot, 12);
    Rslot_set_valign(dot, R_VALIGN_CENTER);
    Rwidget_set_hit_testable(dot, R_FALSE);
    Rwidget_set_accessible_hidden(dot, R_TRUE);
    RColorRole role;
    if (state == "failed" || state == "stopped" || state == "error") role = R_COLOR_DANGER;
    else if (state == "running" || state == "waiting" || state == "flying") role = R_COLOR_ACCENT;
    else if (state == "succeeded" || state == "complete" || state == "landed") role = R_COLOR_SUCCESS;
    else {
        Rwidget_set_class(dot, "muted");
        return dot;
    }
    Rwidget_set_color_role(dot, R_COLOR_TEXT, role, 1.0f);
    return dot;
}

Rid keycaps(Rid window, const std::string& combination) {
    const auto row = Rwidget_create(R_WIDGET_HBOX);
    Rpanel_set_spacing(row, 3.0f);
    Rwidget_set_hit_testable(row, R_FALSE);
    Rwidget_set_accessible_hidden(row, R_TRUE);  // the row's own name says the shortcut
    const auto word = [&](const char* text) {
        const auto label = Rwidget_add_child(row, Rlabel_create(text));
        Rlabel_set_text_size(label, 11);
        Rwidget_set_class(label, "muted");
        Rslot_set_valign(label, R_VALIGN_CENTER);
        Rslot_set_padding(label, 2, 0, 2, 0);
    };
    const auto cap = [&](const std::string& key) {
        const auto border = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_padding(border, 6, 1, 6, 2);
        Rborder_set_corner_radius(border, 4, 4, 4, 4);
        Rwidget_set_color_role(border, R_COLOR_PANEL, R_COLOR_CONTROL, 1.0f);
        Rborder_set_outline_role(border, 1, R_COLOR_SEPARATOR, 1.0f);
        Rwidget_set_min_size(border, 20.0f, 0.0f);
        Rslot_set_valign(border, R_VALIGN_CENTER);
        const auto label = Rwidget_add_child(border, Rlabel_create(key.c_str()));
        Rlabel_set_text_size(label, 11);
        Rlabel_set_text_align(label, R_TEXT_ALIGN_CENTER);
        Rwidget_set_class(label, "muted");
        Rslot_set_halign(label, R_HALIGN_CENTER);
    };
    // One chord: its keys joined by "+" ("Ctrl++" names the plus key itself).
    const auto chord = [&](const std::string& text) {
        size_t start = 0;
        while (start <= text.size()) {
            auto end = text.find('+', start);
            if (end == start && end != std::string::npos) end = text.find('+', end + 1);
            const auto key = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
            if (!key.empty()) cap(key);
            if (end == std::string::npos) break;
            start = end + 1;
        }
    };
    // Several chords: "Esc, then Tab" (one after the other), "Left, Right" (either).
    size_t start = 0;
    bool first = true;
    while (start < combination.size()) {
        auto end = combination.find(", ", start);
        auto part = combination.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!first) {
            if (part.rfind("then ", 0) == 0) { word("then"); part = part.substr(5); }
            else word("or");
        }
        chord(part);
        first = false;
        if (end == std::string::npos) break;
        start = end + 2;
    }
    return row;
}

namespace {

// The concave foot of a folder tab: the corner at (x, y) filled outside a quarter circle whose
// centre sits radius away, to the left (side -1) or the right (side +1).
void tab_foot(RPainter* painter, float x, float y, float radius, float side, const float* c) {
    constexpr int kSteps = 10;
    const float cx = x + side * radius, cy = y - radius;
    float px = x, py = cy;
    for (int i = 1; i <= kSteps; ++i) {
        const float angle = 1.5707963f * static_cast<float>(i) / kSteps;
        const float qx = cx - side * radius * std::cos(angle), qy = cy + radius * std::sin(angle);
        Rdraw_triangle(painter, x, y, px, py, qx, qy, c[0], c[1], c[2], c[3]);
        px = qx;
        py = qy;
    }
}

} // namespace

void folder_tab(RPainter* painter, float left, float right, float top, float bottom, float radius, const float* colour) {
    Rdraw_rect(painter, left, top, right - left, bottom - top + radius + 2.0f, radius, colour[0], colour[1], colour[2], colour[3]);
    tab_foot(painter, left, bottom, radius, -1.0f, colour);
    tab_foot(painter, right, bottom, radius, 1.0f, colour);
}

void folder_tab_edge(RPainter* painter, float l, float r, float top, float bottom, float radius, float thickness, const float* c,
                     bool left_foot, bool right_foot) {
    constexpr float kArc = 0.5523f;  // a quarter circle as a cubic
    const float R = radius, k = kArc * radius, t = thickness;
    const auto curve = [&](float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3) {
        Rdraw_curve(painter, x0, y0, x1, y1, x2, y2, x3, y3, t, c[0], c[1], c[2], c[3]);
    };
    const auto line = [&](float x0, float y0, float x1, float y1) { Rdraw_line(painter, x0, y0, x1, y1, t, c[0], c[1], c[2], c[3]); };
    if (left_foot) curve(l - R, bottom, l - R + k, bottom, l, bottom - R + k, l, bottom - R);
    line(l, left_foot ? bottom - R : bottom + 0.5f, l, top + R);
    curve(l, top + R, l, top + R - k, l + R - k, top, l + R, top);
    line(l + R, top, r - R, top);
    curve(r - R, top, r - R + k, top, r, top + R - k, r, top + R);
    line(r, top + R, r, right_foot ? bottom - R : bottom + 0.5f);
    if (right_foot) curve(r, bottom - R, r, bottom - R + k, r + R - k, bottom, r + R, bottom);
}

void strip_around_tab(RPainter* painter, float width, float height, float l, float r, float top, float R, float corner, const float* c,
                      bool left_foot, bool right_foot) {
    const auto band = [&](float x, float y, float w, float h) {
        if (w <= 0.0f || h <= 0.0f) return;
        Rdraw_push_clip_rect(painter, x, y, w, h);
        Rdraw_rect(painter, 0.0f, 0.0f, width, height + corner + 4.0f, corner, c[0], c[1], c[2], c[3]);
        Rdraw_pop_clip_rect(painter);
    };
    constexpr float kOverlap = 1.0f;
    band(0.0f, 0.0f, width, top + kOverlap);                                   // above the tab
    const float left_end = left_foot ? l - R : l, right_start = right_foot ? r + R : r;
    band(0.0f, top, left_end + kOverlap, height - top);                                  // to its left
    band(right_start - kOverlap, top, width - right_start + kOverlap, height - top);      // to its right
    // Beside the tab and around its rounded top: a ring whose inner edge is the tab's outline.
    Rdraw_push_clip_rect(painter, l - R, top, r - l + 2.0f * R, height - R - top + kOverlap);
    // Thick enough that its outer curve clears the clip: the inner one, radius R, is the tab's.
    Rdraw_rect_outline(painter, l - 2.0f * R, top - 2.0f * R, r - l + 4.0f * R, height + 4.0f * R, 3.0f * R, 2.0f * R, c[0], c[1], c[2], c[3]);
    Rdraw_pop_clip_rect(painter);
    // Under the curve of each foot: a quarter of a disc.
    if (left_foot) {
        Rdraw_push_clip_rect(painter, l - R, height - R, R, R);
        Rdraw_circle(painter, l - R, height - R, R, c[0], c[1], c[2], c[3]);
        Rdraw_pop_clip_rect(painter);
    }
    if (right_foot) {
        Rdraw_push_clip_rect(painter, r, height - R, R, R);
        Rdraw_circle(painter, r + R, height - R, R, c[0], c[1], c[2], c[3]);
        Rdraw_pop_clip_rect(painter);
    }
}

} // namespace stellar::controls
