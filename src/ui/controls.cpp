#include "controls.hpp"

namespace stellar::controls {

float height(Button kind) {
    return kind == Button::Chrome ? 28.0f : kind == Button::Inline ? 26.0f : kind == Button::Glyph ? 20.0f : 30.0f;
}

void style(Rid button, Button kind) {
    switch (kind) {
    case Button::Primary: Rbutton_set_style(button, R_BUTTON_PRIMARY); break;
    case Button::Secondary:
    case Button::Danger: Rbutton_set_style(button, R_BUTTON_DEFAULT); break;
    default: Rbutton_set_style(button, R_BUTTON_FLAT); break;
    }
    if (kind == Button::Danger) Rwidget_set_class(button, "danger");
    Rwidget_set_size(button, -1.0f, height(kind));
    if (kind == Button::Glyph) {
        Rwidget_set_size(button, 20.0f, 20.0f);
        Rwidget_set_metric(button, R_METRIC_PADDING_X, 0.0f);
        Rwidget_set_metric(button, R_METRIC_PADDING_Y, 0.0f);
    }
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

Rid list_row(Rid window, const std::string& title, const std::string& detail, bool selected) {
    const auto row = Rbutton_create("");
    Rbutton_set_style(row, R_BUTTON_FLAT);
    if (selected) {
        float fill[4];
        Rwidget_get_color(Rwindow_get_content(window), R_COLOR_ROW_HOVERED, &fill[0], &fill[1], &fill[2], &fill[3]);
        Rwidget_set_color(row, R_COLOR_CONTROL, fill[0], fill[1], fill[2], fill[3]);
        Rwidget_set_color(row, R_COLOR_CONTROL_HOVERED, fill[0], fill[1], fill[2], fill[3]);
    }
    Rslot_set_halign(row, R_HALIGN_FILL);
    Rwidget_set_metric(row, R_METRIC_PADDING_X, 8.0f);
    Rwidget_set_metric(row, R_METRIC_CORNER_RADIUS, 10.0f);
    Rwidget_set_size(row, -1.0f, 32.0f);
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
        Rlabel_set_text_size(muted, 11);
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
    Rlabel_set_text_size(dot, 10);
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
    float c[4];
    Rwidget_get_color(Rwindow_get_content(window), role, &c[0], &c[1], &c[2], &c[3]);
    Rlabel_set_color(dot, c[0], c[1], c[2], c[3]);
    return dot;
}

} // namespace stellar::controls
