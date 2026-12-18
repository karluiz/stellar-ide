// Nebula's door for a new game, step by step (studio.hpp has what each step means): after the idea,
// a genre, a core verb, the crew and the feel; then the Captain draws the plan from all of it. Every
// step is in the Captain's panel, reached with the arrows and Enter as its other rows are, and
// every picture is drawn here in the theme's colours (the feel's preview in the game's own palette).
#include "app.hpp"
#include "controls.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <string>

namespace stellar {
namespace {

using Colour = std::array<float, 4>;

Rid label(Rid parent, const std::string& text, const char* style = nullptr, float size = 0.0f, bool wrap = false) {
    const auto item = Rwidget_add_child(parent, Rlabel_create(text.c_str()));
    if (style) Rwidget_set_class(item, style);
    if (size > 0.0f) Rlabel_set_text_size(item, size);
    if (wrap) Rlabel_set_wrap(item, R_TRUE);
    Rslot_set_valign(item, R_VALIGN_CENTER);
    return item;
}

Rid box(Rid parent, bool vertical, float spacing) {
    const auto item = Rwidget_add_child(parent, Rwidget_create(vertical ? R_WIDGET_VBOX : R_WIDGET_HBOX));
    Rpanel_set_spacing(item, spacing);
    return item;
}

// A card on the field's ground with the theme's border.
Rid card(Rid parent, float pad = 16.0f) {
    const auto item = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_BORDER));
    Rborder_set_padding(item, pad, pad, pad, pad);
    Rborder_set_corner_radius(item, 14, 14, 14, 14);
    Rwidget_set_color_role(item, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
    Rborder_set_outline_role(item, 1, R_COLOR_BORDER, 1.0f);
    return item;
}

// The window's content, whose colours are the theme's (set when the steps are drawn).
Rid g_content = R_INVALID_ID;

Colour role(RColorRole which) {
    Colour out{};
    // (read at paint time, so a picture follows the theme)
    Rwidget_get_color(g_content, which, &out[0], &out[1], &out[2], &out[3]);
    return out;
}

Colour mix(const Colour& a, const Colour& b, float t) { return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t, 1.0f}; }

Colour hex(const char* text) {
    if (!text || text[0] != '#') return {0, 0, 0, 1};
    const auto value = std::stoul(text + 1, nullptr, 16);
    return {((value >> 16) & 255) / 255.0f, ((value >> 8) & 255) / 255.0f, (value & 255) / 255.0f, 1.0f};
}

// The colours a picture is drawn in: the theme's, or a game's palette.
struct Ink { Colour sky, far, ground, top, hero, visor, light, accent, line; };

Ink theme_ink(RColorRole accent) {
    const auto window = role(R_COLOR_WINDOW), text = role(R_COLOR_TEXT), tint = role(accent);
    return {mix(window, tint, 0.08f), mix(window, tint, 0.18f), mix(window, tint, 0.38f), tint, text, role(R_COLOR_ACCENT), role(R_COLOR_WARNING), tint, mix(window, text, 0.25f)};
}

Ink palette_ink(const StudioPalette& palette) {
    const auto a = hex(palette.hex[0]), b = hex(palette.hex[1]), c = hex(palette.hex[2]), d = hex(palette.hex[3]), e = hex(palette.hex[4]);
    return {a, mix(a, b, 0.5f), b, c, e, c, d, c, mix(a, e, 0.3f)};
}

// Time for the pictures that move: seconds since the first one was drawn. Still under reduced
// motion (a set moment of each loop, chosen to read well).
float scene_time() {
    static const auto start = std::chrono::steady_clock::now();
    if (Raccessibility_get_reduce_motion()) return 1.3f;
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
}
// A moving picture asks for the next frame while it is drawn: only what is on screen moves.
void keep_moving(Rid widget) {
    if (!Raccessibility_get_reduce_motion()) Rwindow_request_redraw(Rwidget_get_window(widget));
}

void glow(RPainter* painter, float x, float y, float r, const Colour& c, float strength = 1.0f) {
    Rdraw_circle(painter, x, y, r * 3.2f, c[0], c[1], c[2], 0.05f * strength);
    Rdraw_circle(painter, x, y, r * 2.1f, c[0], c[1], c[2], 0.09f * strength);
    Rdraw_circle(painter, x, y, r * 1.4f, c[0], c[1], c[2], 0.16f * strength);
    Rdraw_circle(painter, x, y, r, c[0], c[1], c[2], 1.0f);
}

// A sky that darkens towards its top: thin bands from one colour to the next.
void sky(RPainter* painter, float width, float height, const Colour& top, const Colour& bottom, float until = 1.0f) {
    const int bands = 18;
    for (int k = 0; k < bands; ++k) {
        const auto c = mix(top, bottom, static_cast<float>(k) / (bands - 1));
        const float y0 = height * until * k / bands, y1 = height * until * (k + 1) / bands;
        Rdraw_rect(painter, 0, y0, width, y1 - y0 + 1.0f, 0.0f, c[0], c[1], c[2], 1.0f);
    }
}

// A mountain range: peaks joined by triangles down to the floor, so any shape fills.
void ridge(RPainter* painter, float width, float floor, float s, float shift, const float* peaks, int count, const Colour& c, float alpha = 1.0f) {
    const float step = width / (count - 1);
    for (int k = 0; k + 1 < count; ++k) {
        const float x0 = k * step - shift, x1 = (k + 1) * step - shift;
        const float y0 = floor - peaks[k] * s, y1 = floor - peaks[k + 1] * s;
        Rdraw_triangle(painter, x0, y0, x1, y1, x0, floor, c[0], c[1], c[2], alpha);
        Rdraw_triangle(painter, x1, y1, x1, floor, x0, floor, c[0], c[1], c[2], alpha);
    }
}

void stars(RPainter* painter, float width, float height, float time, const Colour& c, int count = 26) {
    for (int k = 0; k < count; ++k) {
        const float x = std::fmod(k * 97.31f, 1.0f * 977) / 977.0f * width, y = std::fmod(k * 53.7f, 1.0f * 331) / 331.0f * height * 0.55f;
        const float twinkle = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(time * (1.3f + (k % 5) * 0.4f) + k));
        Rdraw_circle(painter, x, y, 0.6f + (k % 3) * 0.35f, c[0], c[1], c[2], twinkle * 0.8f);
    }
}

// The hero: a rounded body with a visor, a shadow under it, squashed on landing and stretched in the air.
void figure(RPainter* painter, float x, float y, float s, const Ink& ink, float stretch = 0.0f, float step = 0.0f) {
    const float sx = 1.0f - stretch * 0.18f, sy = 1.0f + stretch * 0.22f;
    Rdraw_circle(painter, x, y + 6 * s, 8 * s * sx, 0, 0, 0, 0.0f);
    Rdraw_rect(painter, x - 10 * s * sx, y + 3 * s, 20 * s * sx, 3 * s, 1.5f * s, 0, 0, 0, 0.22f);
    Rdraw_rect(painter, x - 9 * s * sx, y - 26 * s * sy, 18 * s * sx, 24 * s * sy, 6 * s, ink.hero[0], ink.hero[1], ink.hero[2], 1.0f);
    Rdraw_rect(painter, x - 6 * s * sx, y - 21 * s * sy, 12 * s * sx, 7 * s, 3 * s, ink.visor[0], ink.visor[1], ink.visor[2], 1.0f);
    Rdraw_rect(painter, x - 3 * s * sx, y - 20 * s * sy, 4 * s, 2 * s, 1 * s, 1, 1, 1, 0.55f);
    const float lift = std::sin(step) * 2.2f * s;
    Rdraw_rect(painter, x - 7 * s, y - 3 * s - std::max(0.0f, lift), 5 * s, 8 * s, 2 * s, ink.line[0], ink.line[1], ink.line[2], 1.0f);
    Rdraw_rect(painter, x + 2 * s, y - 3 * s - std::max(0.0f, -lift), 5 * s, 8 * s, 2 * s, ink.line[0], ink.line[1], ink.line[2], 1.0f);
}

// One scene a genre, drawn in a 320×150 world scaled to the box, moving with time. `fall` is how
// much heavier the fall is than the rise (the feel's preview jumps with it).
void paint_scene(RPainter* painter, float width, float height, int genre, const Ink& ink, float fall = 1.4f) {
    const float time = scene_time();
    Rdraw_push_clip_rect(painter, 0, 0, width, height);
    const float sx = width / 320.0f, sy = height / 150.0f, s = std::min(sx, sy);
    const auto X = [&](float x) { return x * sx; };
    const auto Y = [&](float y) { return y * sy; };
    const auto rect = [&](float x, float y, float w, float h, float r, const Colour& c, float a = 1.0f) { Rdraw_rect(painter, X(x), Y(y), w * sx, h * sy, r * s, c[0], c[1], c[2], a); };
    const auto line = [&](float x0, float y0, float x1, float y1, float t, const Colour& c, float a = 1.0f) { Rdraw_line(painter, X(x0), Y(y0), X(x1), Y(y1), t * s, c[0], c[1], c[2], a); };
    const auto deep = mix(ink.sky, Colour{0, 0, 0, 1}, 0.45f);
    switch (genre) {
    case 0: {   // a platformer: a dusk sky, three layers of hills drifting, platforms, a hero who runs and jumps
        sky(painter, width, height, deep, mix(ink.sky, ink.far, 0.6f));
        stars(painter, width, height, time, ink.hero);
        glow(painter, X(250), Y(40), 7 * s, ink.light, 0.9f + 0.1f * std::sin(time * 2.0f));
        static const float far[] = {20, 46, 30, 58, 34, 50, 26, 44, 22};
        static const float mid[] = {14, 30, 22, 36, 18, 28, 16, 32, 20};
        ridge(painter, width * 1.3f, Y(150), sy, std::fmod(time * 3.0f * s, width * 0.3f), far, 9, mix(ink.far, ink.sky, 0.35f));
        ridge(painter, width * 1.3f, Y(150), sy, std::fmod(time * 7.0f * s, width * 0.3f), mid, 9, ink.far);
        const float bob = std::sin(time * 1.6f) * 3.0f;
        const std::array<std::array<float, 3>, 4> plats{{{6, 112, 86}, {124, 94, 58}, {206, 78 + bob, 56}, {284, 104, 40}}};
        for (const auto& [x, y, w] : plats) {
            rect(x, y + 3, w, 14, 4, mix(ink.ground, Colour{0, 0, 0, 1}, 0.35f));
            rect(x, y, w, 10, 4, ink.ground);
            rect(x, y, w, 3, 1.5f, ink.top);
            for (float k = x + 6; k < x + w - 4; k += 9) rect(k, y + 5, 3, 1.5f, 0.7f, mix(ink.ground, ink.top, 0.35f), 0.8f);
        }
        // the hero: runs the first platform, jumps the gap (heavier on the way down), lands, again
        const float loop = 2.6f, t = std::fmod(time, loop) / loop;
        float hx, hy, stretch = 0.0f;
        const float rise = 1.0f / (1.0f + fall);
        if (t < 0.32f) { hx = 26 + t / 0.32f * 56; hy = 112; }
        else if (t < 0.72f) {
            const float u = (t - 0.32f) / 0.40f;
            hx = 82 + u * 72;
            const float arc = u < rise ? 1.0f - std::pow(1.0f - u / rise, 2.0f) : 1.0f - std::pow((u - rise) / (1.0f - rise), 2.0f);
            hy = 112 + (94 - 112) * u - 46 * arc;
            stretch = u < rise ? 0.6f : 0.8f;
        } else { hx = 154 + (t - 0.72f) / 0.28f * 20; hy = 94; stretch = t < 0.78f ? -0.8f : 0.0f; }
        if (t > 0.32f && t < 0.72f) for (int k = 1; k <= 5; ++k) Rdraw_circle(painter, X(hx - k * 6), Y(hy - 10 + k * 1.5f), 1.2f * s, ink.top[0], ink.top[1], ink.top[2], 0.5f - k * 0.08f);
        figure(painter, X(hx), Y(hy), s, ink, stretch, t < 0.32f || t > 0.72f ? time * 14.0f : 0.0f);
        for (int k = 0; k < 3; ++k) glow(painter, X(222 + k * 14), Y(62 + bob + std::sin(time * 3 + k) * 2), 2.2f * s, ink.light, 0.8f);
        break;
    }
    case 1: {   // a puzzle: a bevelled board; a lit marker walks a path, the tiles it leaves stay lit
        sky(painter, width, height, deep, ink.sky);
        rect(60, 14, 200, 122, 12, mix(ink.sky, Colour{0, 0, 0, 1}, 0.4f));
        static const int path[][2] = {{0, 0}, {1, 0}, {1, 1}, {2, 1}, {3, 1}, {3, 2}, {4, 2}};
        const int steps = 7;
        const float pos = std::fmod(time * 1.6f, static_cast<float>(steps + 2));
        for (int i = 0; i < 5; ++i) for (int j = 0; j < 3; ++j) {
            int visited = -1;
            for (int k = 0; k < steps; ++k) if (path[k][0] == i && path[k][1] == j) visited = k;
            const bool lit = visited >= 0 && visited < pos;
            const float x = 70 + i * 37, y = 22 + j * 37;
            rect(x, y + 2, 31, 31, 6, Colour{0, 0, 0, 1}, 0.35f);
            rect(x, y, 31, 31, 6, lit ? mix(ink.far, ink.accent, 0.75f) : ink.far);
            rect(x + 2, y + 2, 27, 4, 2, ink.hero, lit ? 0.35f : 0.08f);
        }
        const int at = std::min(steps - 1, static_cast<int>(pos));
        const float frac = std::min(1.0f, pos - at);
        const int next = std::min(steps - 1, at + 1);
        const float mx = 70 + (path[at][0] + (path[next][0] - path[at][0]) * frac) * 37 + 15.5f;
        const float my = 22 + (path[at][1] + (path[next][1] - path[at][1]) * frac) * 37 + 15.5f;
        glow(painter, X(mx), Y(my), 4.5f * s, ink.hero);
        Rdraw_circle(painter, X(mx), Y(my), (9 + 2 * std::sin(time * 6)) * s, ink.accent[0], ink.accent[1], ink.accent[2], 0.25f);
        break;
    }
    case 2: {   // a shooter: two layers of stars falling, a ship that sways with its flame, shots and a wave
        sky(painter, width, height, deep, ink.sky);
        for (int layer = 0; layer < 2; ++layer) for (int k = 0; k < 22; ++k) {
            const float x = std::fmod(k * 61.3f + layer * 17, 320.0f);
            const float y = std::fmod(k * 37.1f + time * (layer ? 46.0f : 18.0f), 150.0f);
            Rdraw_circle(painter, X(x), Y(y), (layer ? 1.1f : 0.7f) * s, ink.line[0], ink.line[1], ink.line[2], layer ? 0.9f : 0.5f);
        }
        const float sway = std::sin(time * 1.4f) * 30;
        for (int k = 0; k < 5; ++k) {
            const float ex = 110 + k * 26 + std::sin(time * 1.1f + k) * 8, ey = 30 + (k % 2) * 12;
            glow(painter, X(ex), Y(ey), 4.5f * s, ink.accent, 0.8f);
        }
        const float sx0 = 160 + sway;
        for (int k = 0; k < 4; ++k) {
            const float by = 118 - std::fmod(time * 120.0f + k * 30, 100.0f);
            if (by > 30) line(sx0, by, sx0, by - 8, 2.2f, ink.light);
        }
        const float flame = 6 + std::sin(time * 30) * 2;
        Rdraw_triangle(painter, X(sx0 - 4), Y(132), X(sx0 + 4), Y(132), X(sx0), Y(132 + flame), ink.light[0], ink.light[1], ink.light[2], 0.9f);
        Rdraw_triangle(painter, X(sx0 - 12), Y(132), X(sx0), Y(104), X(sx0 + 12), Y(132), ink.hero[0], ink.hero[1], ink.hero[2], 1.0f);
        Rdraw_circle(painter, X(sx0), Y(120), 3 * s, ink.visor[0], ink.visor[1], ink.visor[2], 1.0f);
        const float boom = std::fmod(time, 1.6f) / 1.6f;
        Rdraw_circle(painter, X(162 + std::sin(time) * 8), Y(36), (4 + boom * 16) * s, ink.light[0], ink.light[1], ink.light[2], 0.4f * (1.0f - boom));
        break;
    }
    case 3: {   // a runner: a sunset, a road rushing to the horizon, posts flying past, a runner bobbing
        sky(painter, width, height, mix(ink.sky, ink.accent, 0.25f), mix(ink.sky, ink.light, 0.35f), 0.42f);
        glow(painter, X(160), Y(56), 12 * s, ink.light, 0.9f);
        rect(0, 62, 320, 88, 0, ink.far);
        Rdraw_triangle(painter, X(146), Y(62), X(174), Y(62), X(330), Y(150), ink.ground[0], ink.ground[1], ink.ground[2], 1.0f);
        Rdraw_triangle(painter, X(146), Y(62), X(330), Y(150), X(-10), Y(150), ink.ground[0], ink.ground[1], ink.ground[2], 1.0f);
        for (int k = 0; k < 6; ++k) {
            const float d = std::fmod(k / 6.0f + time * 0.55f, 1.0f), z = d * d;
            const float y = 62 + z * 88, half = 1 + z * 5;
            rect(160 - half / 2, y, half, 2 + z * 8, 1, ink.top, 0.85f);
            for (int side : {-1, 1}) rect(160 + side * (14 + z * 150), y - 4 - z * 18, 2 + z * 3, 4 + z * 18, 1, ink.hero, 0.55f);
        }
        const float bob = std::abs(std::sin(time * 9.0f)) * 4;
        figure(painter, X(160), Y(134 - bob), 1.15f * s, ink, 0.0f, time * 18.0f);
        for (int k = 0; k < 3; ++k) line(120 - k * 12, 112 + k * 7, 104 - k * 12, 112 + k * 7, 1, ink.accent, 0.6f);
        break;
    }
    case 4: {   // cozy: a warm evening, a breathing sun, smoke from the chimney, trees in the wind, fireflies
        sky(painter, width, height, mix(ink.sky, ink.light, 0.15f), mix(ink.sky, ink.light, 0.45f), 0.8f);
        glow(painter, X(250), Y(40), (12 + std::sin(time) * 1.0f) * s, ink.light, 0.9f);
        static const float hills[] = {10, 22, 16, 26, 14, 20, 12};
        ridge(painter, width, Y(150), sy * 1.4f, 0, hills, 7, ink.far);
        rect(0, 120, 320, 30, 0, mix(ink.far, Colour{0, 0, 0, 1}, 0.2f));
        rect(110, 86, 60, 34, 3, ink.ground);
        Rdraw_triangle(painter, X(102), Y(88), X(140), Y(60), X(178), Y(88), mix(ink.ground, Colour{0, 0, 0, 1}, 0.25f)[0], mix(ink.ground, Colour{0, 0, 0, 1}, 0.25f)[1], mix(ink.ground, Colour{0, 0, 0, 1}, 0.25f)[2], 1.0f);
        rect(152, 62, 9, 18, 1, ink.ground);
        for (int k = 0; k < 5; ++k) {
            const float u = std::fmod(time * 0.35f + k * 0.2f, 1.0f);
            Rdraw_circle(painter, X(156 + u * 14 + std::sin(u * 6 + k) * 4), Y(58 - u * 40), (3 + u * 6) * s, ink.hero[0], ink.hero[1], ink.hero[2], 0.25f * (1.0f - u));
        }
        const float flicker = 0.75f + 0.25f * std::sin(time * 7.0f) * std::sin(time * 3.1f);
        glow(painter, X(140), Y(102), 5 * s, ink.light, flicker);
        rect(133, 96, 14, 12, 2, ink.light, flicker);
        for (const auto& [x, y, r] : {std::array<float, 3>{56, 104, 14}, {80, 110, 10}, {212, 108, 12}, {234, 112, 9}}) {
            const float lean = std::sin(time * 1.3f + x) * 2.0f;
            rect(x - 1.5f, y, 3, 16, 1, mix(ink.ground, Colour{0, 0, 0, 1}, 0.4f));
            Rdraw_circle(painter, X(x + lean), Y(y), r * s, ink.top[0], ink.top[1], ink.top[2], 0.85f);
            Rdraw_circle(painter, X(x + lean - r * 0.3f), Y(y - r * 0.3f), r * 0.45f * s, ink.hero[0], ink.hero[1], ink.hero[2], 0.12f);
        }
        for (int k = 0; k < 6; ++k) glow(painter, X(40 + k * 48 + std::sin(time * 0.9f + k) * 10), Y(90 + std::cos(time * 1.2f + k * 2) * 12), 1.3f * s, ink.light, 0.5f + 0.5f * std::sin(time * 3 + k));
        break;
    }
    case 5: {   // a roguelike: rooms in the dark, a torch walking the corridors, the rooms it saw stay dimly lit
        sky(painter, width, height, Colour{0, 0, 0, 1}, deep);
        const std::array<std::array<float, 4>, 6> rooms{{{30, 18, 62, 40}, {126, 14, 54, 34}, {214, 26, 72, 48}, {50, 88, 72, 46}, {150, 84, 54, 50}, {236, 96, 56, 40}}};
        static const int route[] = {0, 1, 2, 5, 4, 3, 0};
        const float pos = std::fmod(time * 0.6f, 6.0f);
        const int at = static_cast<int>(pos);
        const float frac = pos - at;
        for (const auto& [a, b] : {std::pair{0, 1}, {1, 2}, {0, 3}, {3, 4}, {4, 5}, {2, 5}})
            line(rooms[a][0] + rooms[a][2] / 2, rooms[a][1] + rooms[a][3] / 2, rooms[b][0] + rooms[b][2] / 2, rooms[b][1] + rooms[b][3] / 2, 4, ink.far);
        for (size_t i = 0; i < rooms.size(); ++i) {
            bool seen = false;
            for (int k = 0; k <= at; ++k) if (route[k] == static_cast<int>(i)) seen = true;
            rect(rooms[i][0], rooms[i][1], rooms[i][2], rooms[i][3], 6, seen ? mix(ink.ground, ink.accent, 0.3f) : mix(ink.far, Colour{0, 0, 0, 1}, 0.3f));
            rect(rooms[i][0] + 3, rooms[i][1] + 3, rooms[i][2] - 6, 3, 1.5f, ink.hero, seen ? 0.18f : 0.04f);
        }
        const auto& from = rooms[route[at]];
        const auto& to = rooms[route[at + 1]];
        const float tx = from[0] + from[2] / 2 + (to[0] + to[2] / 2 - from[0] - from[2] / 2) * frac;
        const float ty = from[1] + from[3] / 2 + (to[1] + to[3] / 2 - from[1] - from[3] / 2) * frac;
        Rdraw_circle(painter, X(tx), Y(ty), 30 * s, ink.light[0], ink.light[1], ink.light[2], 0.08f);
        glow(painter, X(tx), Y(ty), (3 + std::sin(time * 12) * 0.5f) * s, ink.light);
        break;
    }
    case 6: {   // rhythm: lanes, notes falling to the line, a flash where each is hit, bars dancing
        sky(painter, width, height, deep, ink.sky);
        for (int k = 0; k < 4; ++k) rect(70 + k * 48.0f, 0, 40, 150, 4, mix(ink.far, Colour{0, 0, 0, 1}, k % 2 ? 0.1f : 0.25f));
        rect(62, 116, 196, 3, 1.5f, ink.top);
        for (int n = 0; n < 8; ++n) {
            const int lane = (n * 3 + 1) % 4;
            const float y = std::fmod(time * 70.0f + n * 37.0f, 150.0f) - 20;
            if (y < 116) rect(74 + lane * 48, y, 32, 9, 4.5f, y > 96 ? ink.top : ink.ground);
            else if (y < 132) {
                const float u = (y - 116) / 16;
                Rdraw_circle(painter, X(90 + lane * 48), Y(117), (8 + u * 14) * s, ink.top[0], ink.top[1], ink.top[2], 0.45f * (1 - u));
            }
        }
        for (int k = 0; k < 16; ++k) {
            const float h = 4 + std::abs(std::sin(time * (3 + k % 4) + k)) * 12;
            rect(64 + k * 12.2f, 148 - h, 8, h, 1, ink.accent, 0.5f);
        }
        break;
    }
    default: {   // your own: a constellation drawing itself, stars breathing, a shooting star
        sky(painter, width, height, Colour{0, 0, 0, 1}, deep);
        stars(painter, width, height * 1.6f, time, ink.line, 40);
        const std::array<std::array<float, 2>, 6> points{{{50, 104}, {100, 54}, {160, 82}, {210, 34}, {262, 92}, {292, 58}}};
        const float drawn = std::fmod(time * 0.8f, 7.0f);
        for (size_t i = 1; i < points.size(); ++i) {
            const float u = std::clamp(drawn - static_cast<float>(i - 1), 0.0f, 1.0f);
            if (u <= 0) break;
            line(points[i - 1][0], points[i - 1][1], points[i - 1][0] + (points[i][0] - points[i - 1][0]) * u, points[i - 1][1] + (points[i][1] - points[i - 1][1]) * u, 1.2f, ink.hero, 0.6f);
        }
        for (size_t i = 0; i < points.size(); ++i) glow(painter, X(points[i][0]), Y(points[i][1]), (2.6f + std::sin(time * 2 + i) * 0.6f) * s, ink.hero, 0.8f);
        const float shoot = std::fmod(time, 4.0f);
        if (shoot < 0.8f) {
            const float u = shoot / 0.8f;
            line(20 + u * 160, 20 + u * 40, 10 + u * 160, 16 + u * 40, 1.6f, ink.hero, 1.0f - u);
        }
        break;
    }
    }
    // a soft vignette: the edges a little darker, the eye to the middle
    for (int k = 0; k < 6; ++k) Rdraw_rect_outline(painter, 0, 0, width, height, 10.0f, (6 - k) * 2.0f * s, 0, 0, 0, 0.05f);
    Rdraw_pop_clip_rect(painter);
}

// One diagram a verb: how it moves, in a 220×110 world, with a body moving through it.
void paint_verb(RPainter* painter, float width, float height, int verb, const Colour& tint) {
    const float time = scene_time();
    const auto ground = role(R_COLOR_WINDOW), line_colour = role(R_COLOR_BORDER), muted = role(R_COLOR_TEXT_DISABLED), text = role(R_COLOR_TEXT);
    Rdraw_rect(painter, 0, 0, width, height, 10.0f, ground[0], ground[1], ground[2], 1.0f);
    const float sx = width / 220.0f, sy = height / 110.0f, s = std::min(sx, sy);
    const auto X = [&](float x) { return x * sx; };
    const auto Y = [&](float y) { return y * sy; };
    Rdraw_line(painter, X(16), Y(92), X(204), Y(92), 1.0f, line_colour[0], line_colour[1], line_colour[2], 1.0f);
    const auto words = [&](float x, float y, const char* what) { Rdraw_text(painter, R_INVALID_ID, 10.0f, X(x), Y(y), what, muted[0], muted[1], muted[2], 1.0f); };
    const auto body = [&](float x, float y, float r = 4.0f) {
        Rdraw_circle(painter, X(x), Y(y), r * 2.2f * s, tint[0], tint[1], tint[2], 0.15f);
        Rdraw_circle(painter, X(x), Y(y), r * s, tint[0], tint[1], tint[2], 1.0f);
    };
    const float t = std::fmod(time, 2.0f) / 2.0f;
    switch (verb) {
    case 0: {
        Rdraw_curve(painter, X(30), Y(92), X(70), Y(4), X(130), Y(4), X(190), Y(92), 1.6f * s, tint[0], tint[1], tint[2], 0.45f);
        words(114, 16, "apex");
        words(158, 52, "fall x1.4");
        // along the curve (a cubic), the fall a little faster
        const float u = t < 0.55f ? t / 0.55f * 0.5f : 0.5f + (t - 0.55f) / 0.45f * 0.5f;
        const float a = 1 - u, b0 = a * a * a, b1 = 3 * a * a * u, b2 = 3 * a * u * u, b3 = u * u * u;
        body(30 * b0 + 70 * b1 + 130 * b2 + 190 * b3, 92 * b0 + 4 * b1 + 4 * b2 + 92 * b3 - 4);
        break;
    }
    case 1: {
        Rdraw_line(painter, X(30), Y(64), X(180), Y(64), 1.4f * s, tint[0], tint[1], tint[2], 0.35f);
        const float u = t < 0.25f ? 1.0f - std::pow(1.0f - t / 0.25f, 3.0f) : 1.0f;
        const float x = 30 + u * 150;
        for (int k = 1; k <= 6; ++k) if (t < 0.35f) Rdraw_line(painter, X(x - k * 10), Y(58 + (k % 2) * 12), X(x - k * 10 + 8), Y(58 + (k % 2) * 12), 1.0f, tint[0], tint[1], tint[2], 0.5f - k * 0.07f);
        body(x, 64);
        words(120, 44, "burst, then ease");
        break;
    }
    case 2: {
        Rdraw_circle(painter, X(110), Y(14), 3.0f * s, muted[0], muted[1], muted[2], 1.0f);
        const float angle = std::sin(time * 2.4f) * 0.9f;
        const float bx = 110 + std::sin(angle) * 72, by = 14 + std::cos(angle) * 72;
        Rdraw_curve(painter, X(40), Y(62), X(80), Y(110), X(140), Y(110), X(180), Y(62), 1.2f * s, tint[0], tint[1], tint[2], 0.3f);
        Rdraw_line(painter, X(110), Y(14), X(bx), Y(by), 1.2f, muted[0], muted[1], muted[2], 1.0f);
        body(bx, by);
        break;
    }
    case 3: {
        Rdraw_circle(painter, X(40), Y(74), 5.0f * s, text[0], text[1], text[2], 1.0f);
        Rdraw_triangle(painter, X(45), Y(72), X(200), Y(24), X(200), Y(64), tint[0], tint[1], tint[2], 0.12f);
        Rdraw_line(painter, X(45), Y(73), X(200), Y(44), 1.2f * s, tint[0], tint[1], tint[2], 0.5f);
        for (int k = 0; k < 3; ++k) {
            const float u = std::fmod(t + k / 3.0f, 1.0f);
            const float x = 45 + u * 155, y = 73 + (44 - 73) * u;
            Rdraw_line(painter, X(x), Y(y), X(x + 10), Y(y - 2), 2.2f * s, tint[0], tint[1], tint[2], 1.0f - u * 0.6f);
        }
        break;
    }
    default: {
        const float u = 0.5f - 0.5f * std::cos(t * 6.2832f);
        const float ax = 60 + 100 * u, bx = 160 - 100 * u, lift = std::sin(u * 3.1416f) * 22;
        Rdraw_curve(painter, X(78), Y(48), X(100), Y(28), X(120), Y(28), X(142), Y(48), 1.0f, muted[0], muted[1], muted[2], 0.6f);
        Rdraw_curve(painter, X(142), Y(64), X(120), Y(84), X(100), Y(84), X(78), Y(64), 1.0f, muted[0], muted[1], muted[2], 0.6f);
        Rdraw_circle(painter, X(ax), Y(56 - lift), 12.0f * s, tint[0], tint[1], tint[2], 0.25f);
        Rdraw_circle(painter, X(bx), Y(56 + lift), 12.0f * s, tint[0], tint[1], tint[2], 0.85f);
        break;
    }
    }
}

// The jump this feel gives, against a plain arc: the fall heavier as the feel grows tense.
void paint_curve(RPainter* painter, float width, float height, const StudioChoices& choices) {
    const auto ground = role(R_COLOR_WINDOW), line_colour = role(R_COLOR_BORDER), muted = role(R_COLOR_TEXT_DISABLED), tint = role(R_COLOR_ACCENT);
    Rdraw_rect(painter, 0, 0, width, height, 10.0f, ground[0], ground[1], ground[2], 1.0f);
    const float left = 20.0f, right = width - 20.0f, floor = height - 18.0f, top = 18.0f;
    Rdraw_line(painter, left, floor, right, floor, 1.0f, line_colour[0], line_colour[1], line_colour[2], 1.0f);
    const auto values = studio_feel_values(choices);
    const float fall = static_cast<float>(values[1].value), rise = static_cast<float>(values[0].value) / 600.0f;
    // A plain arc, dashed by short pieces.
    for (int i = 0; i < 40; i += 2) {
        const auto at = [&](int k) { const float t = k / 40.0f; return std::pair{left + t * (right - left), floor - 4.0f * t * (1.0f - t) * (floor - top) * 0.85f}; };
        const auto [x0, y0] = at(i);
        const auto [x1, y1] = at(i + 1);
        Rdraw_line(painter, x0, y0, x1, y1, 1.0f, muted[0], muted[1], muted[2], 0.8f);
    }
    // This feel's: up at its speed, down faster by the fall's weight.
    const float apex = std::clamp(rise, 0.6f, 1.0f) * (floor - top), up = 1.0f / (1.0f + 1.0f / fall);
    float last_x = left, last_y = floor;
    for (int k = 1; k <= 60; ++k) {
        const float t = k / 60.0f;
        const float y = t < up ? floor - apex * (1.0f - std::pow(1.0f - t / up, 2.0f)) : floor - apex * (1.0f - std::pow((t - up) / (1.0f - up), 2.0f));
        const float x = left + t * (right - left) * 0.82f;
        Rdraw_line(painter, last_x, last_y, x, y, 2.0f, tint[0], tint[1], tint[2], 1.0f);
        last_x = x, last_y = y;
    }
    Rdraw_text(painter, R_INVALID_ID, 10.0f, left, 4.0f, "dashed: a plain arc", muted[0], muted[1], muted[2], 1.0f);
}

std::string initials(const std::string& name) {
    std::string out;
    bool start = true;
    for (const char c : name) {
        if (c == ' ' || c == '&' || c == '-') { start = true; continue; }
        if (start && out.size() < 2) out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        start = false;
    }
    return out;
}

constexpr RColorRole kTints[] = {R_COLOR_ACCENT, R_COLOR_SUCCESS, R_COLOR_WARNING, R_COLOR_DANGER};
} // namespace

void paint_game_scene(RPainter* painter, float width, float height, int genre, Rid content) {
    g_content = content;
    paint_scene(painter, width, height, genre, theme_ink(kTints[genre % 4]));
    keep_moving(content);
}

// ---- Into the steps, and between them ------------------------------------------------------------

void App::begin_game_steps() {
    auto& made = new_project_;
    if (captain_view_ == CaptainView::Begin) made.idea = Rtext_input_get_text(id("captain.ask"));
    if (made.idea.find_first_not_of(" \t\n") == std::string::npos) {
        made.error = "Say the game first: a few words are enough.";
        render_captain();
        return Rwidget_focus(id("captain.ask"));
    }
    made.error.clear();
    made.kind = "game";
    made.stepped = true;
    made.game_step = 1;
    captain_view_ = CaptainView::Game;
    captain_selected_ = -1;
    Rscroll_box_set_offset(id("captain.scroll"), 0.0f, 0.0f);
    render_captain();
}

void App::game_step_to(int step) {
    auto& made = new_project_;
    made.idea = Rtext_input_get_text(id("captain.ask"));
    if (step < 1) return project_go(CaptainView::Begin);
    if (step > 5) return draw_project({});
    made.game_step = step;
    captain_selected_ = -1;
    Rscroll_box_set_offset(id("captain.scroll"), 0.0f, 0.0f);
    render_captain();
}

// Idea, Genre, Core verb, Crew, Feel, Plan: what is done is checked, the step on screen is lit.
Rid App::render_game_stepper(Rid parent, int step) {
    const auto row = box(parent, false, 10.0f);
    Rslot_set_halign(row, R_HALIGN_CENTER);
    Rslot_set_padding(row, 0, 0, 0, 6);
    Rwidget_set_accessible_name(row, ("Step " + std::to_string(step + 1) + " of 7").c_str());
    const char* names[] = {"Idea", "Scope", "Genre", "Core verb", "Crew", "Feel", "Plan"};
    for (int i = 0; i < 7; ++i) {
        const bool done = i < step, here = i == step;
        const auto dot = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(dot, 22.0f, 22.0f);
        Rborder_set_corner_radius(dot, 11, 11, 11, 11);
        Rslot_set_valign(dot, R_VALIGN_CENTER);
        if (here) Rwidget_set_color_role(dot, R_COLOR_PANEL, R_COLOR_ACCENT, 1.0f);
        else if (done) Rwidget_set_color_role(dot, R_COLOR_PANEL, R_COLOR_ACCENT, 0.22f);
        else Rborder_set_outline_role(dot, 1, R_COLOR_BORDER, 1.0f);
        const auto number = label(dot, done ? "✓" : std::to_string(i + 1), nullptr, 11.0f);
        Rslot_set_halign(number, R_HALIGN_CENTER);
        Rwidget_set_color_role(number, R_COLOR_TEXT, here ? R_COLOR_WINDOW : done ? R_COLOR_ACCENT : R_COLOR_TEXT_DISABLED, 1.0f);
        const auto name = label(row, names[i], here ? nullptr : "muted", 13.0f);
        Rwidget_set_accessible_hidden(name, R_TRUE);
        if (i < 6) {
            const auto line = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_size(line, 26.0f, 1.0f);
            Rslot_set_valign(line, R_VALIGN_CENTER);
            Rwidget_set_color_role(line, R_COLOR_PANEL, R_COLOR_BORDER, 1.0f);
        }
    }
    return row;
}

void App::render_game_steps(Rid body) {
    auto& made = new_project_;
    g_content = Rwindow_get_content(window_);
    render_game_stepper(body, made.game_step);
    switch (made.game_step) {
    case 1: render_game_scope(body); break;
    case 2: render_game_genre(body); break;
    case 3: render_game_verb(body); break;
    case 4: render_game_crew(body); break;
    default: render_game_feel(body); break;
    }
}

// ---- 2 · Scope ------------------------------------------------------------------------------------
// A jam and an online world are not the same work made bigger: the scope decides the studio (a crew
// or departments), the plan (milestones or phases with gates) and how content is made.

void App::render_game_scope(Rid body) {
    auto& made = new_project_;
    const auto head = box(body, false, 14.0f);
    Rlabel_set_font(label(head, "How big is it?", "title display", 26.0f), display_font());
    label(head, "The scope decides the studio, the plan and the engine. You can grow it later.", "muted", 14.0f);
    const auto grid = Rwidget_add_child(body, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(grid, 4);
    Rpanel_set_spacing(grid, 12.0f);
    const auto& scopes = studio_scopes();
    for (size_t i = 0; i < scopes.size(); ++i) {
        const auto& scope = scopes[i];
        const bool chosen = made.studio.scope == static_cast<int>(i);
        const auto pick = [this, i] { new_project_.studio.scope = static_cast<int>(i); render_captain(); };
        const auto tile = captain_button("", chosen ? controls::Button::Secondary : controls::Button::Quiet, pick);
        Rwidget_add_child(grid, tile);
        if (chosen) Rwidget_set_class(tile, "row-chosen");
        Rwidget_set_metric(tile, R_METRIC_CORNER_RADIUS, 12.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_X, 16.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_Y, 14.0f);
        Rwidget_set_size(tile, -1.0f, 330.0f);
        Rslot_set_halign(tile, R_HALIGN_FILL);
        Rwidget_set_accessible_name(tile, (std::string(scope.name) + ", " + scope.sub + ". " + scope.team + ", " + scope.plan).c_str());
        Rwidget_set_accessible_role(tile, R_ROLE_RADIO_BUTTON);
        Rwidget_set_accessible_checked(tile, chosen ? 1 : 0);
        const auto inner = box(tile, true, 8.0f);
        Rwidget_set_hit_testable(inner, R_FALSE);
        Rslot_set_halign(inner, R_HALIGN_FILL);
        Rslot_set_valign(inner, R_VALIGN_TOP);
        const auto top = box(inner, false, 10.0f);
        const auto dot = Rwidget_add_child(top, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(dot, 10.0f, 10.0f);
        Rborder_set_corner_radius(dot, 5, 5, 5, 5);
        Rslot_set_valign(dot, R_VALIGN_CENTER);
        Rwidget_set_color_role(dot, R_COLOR_PANEL, kTints[i % 4], 1.0f);
        Rlabel_set_font(label(top, scope.name, nullptr, 20.0f), display_font());
        label(inner, scope.sub, "muted", 13.0f, true);
        Rwidget_set_accessible_hidden(Rwidget_add_child(inner, Rwidget_create(R_WIDGET_SEPARATOR)), R_TRUE);
        for (const auto& [name, value] : {std::pair{"TEAM", scope.team}, {"PLAN", scope.plan}, {"ENGINE", scope.engine}, {"SYSTEMS", scope.systems}, {"CONTENT", scope.content}}) {
            const auto fact = box(inner, true, 1.0f);
            label(fact, name, "muted", 10.0f);
            label(fact, value, nullptr, 13.0f, true);
        }
        const auto adds = label(inner, scope.adds, nullptr, 12.0f, true);
        Rwidget_set_color_role(adds, R_COLOR_TEXT, kTints[i % 4], 1.0f);
        captain_rows_.push_back({tile, pick, false});
    }
    if (made.studio.scope >= kStudioScopeRpg) {
        const auto note = card(body, 14.0f);
        Rslot_set_halign(note, R_HALIGN_FILL);
        label(note, "A large game proves itself in a vertical slice first: one zone, one quest line, combat and a boss, fun in twenty minutes. The plan starts in pre-production, with the content schema the studio fills and Stellar checks.", "muted", 13.0f, true);
    }
}

// ---- 3 · Genre ------------------------------------------------------------------------------------

void App::render_game_genre(Rid body) {
    auto& made = new_project_;
    const auto& genres = studio_genres();
    const auto columns = box(body, false, 24.0f);
    const auto left = box(columns, true, 14.0f);
    Rslot_set_fill(left, 1.0f);
    Rlabel_set_font(label(left, "Choose a genre", "title display", 26.0f), display_font());
    const auto grid = Rwidget_add_child(left, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(grid, 4);
    Rpanel_set_spacing(grid, 10.0f);
    for (size_t i = 0; i < genres.size(); ++i) {
        const bool chosen = made.studio.genre == static_cast<int>(i);
        const auto pick = [this, i] {
            auto& studio = new_project_.studio;
            if (studio.genre != static_cast<int>(i)) studio.verb = studio_genres()[i].verb, studio.own_verb.clear();
            studio.genre = static_cast<int>(i);
            render_captain();
        };
        const auto tile = captain_button("", chosen ? controls::Button::Secondary : controls::Button::Quiet, pick);
        Rwidget_add_child(grid, tile);
        if (chosen) Rwidget_set_class(tile, "row-chosen");
        Rwidget_set_metric(tile, R_METRIC_CORNER_RADIUS, 12.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_X, 8.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_Y, 8.0f);
        Rwidget_set_size(tile, -1.0f, 168.0f);
        Rslot_set_halign(tile, R_HALIGN_FILL);
        Rwidget_set_accessible_name(tile, (std::string(genres[i].name) + ", " + genres[i].detail).c_str());
        Rwidget_set_accessible_role(tile, R_ROLE_RADIO_BUTTON);
        Rwidget_set_accessible_checked(tile, chosen ? 1 : 0);
        const auto inner = box(tile, true, 6.0f);
        Rwidget_set_hit_testable(inner, R_FALSE);
        Rslot_set_halign(inner, R_HALIGN_FILL);
        Rslot_set_valign(inner, R_VALIGN_TOP);
        const auto art = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(art, -1.0f, 92.0f);
        Rslot_set_halign(art, R_HALIGN_FILL);
        Rwidget_set_hit_testable(art, R_FALSE);
        Rwidget_set_accessible_hidden(art, R_TRUE);
        Rwidget_set_user_handle(art, reinterpret_cast<void*>(i + 1));
        Rcustom_set_paint_callback(art, [](Rid widget, RPainter* painter, float width, float height, void*) {
            const auto at = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget))) - 1;
            paint_scene(painter, width, height, at, theme_ink(kTints[at % 4]));
            keep_moving(widget);
        }, this);
        Rslot_set_padding(label(inner, genres[i].name, nullptr, 15.0f), 4, 2, 4, 0);
        Rslot_set_padding(Rwidget_add_child(inner, Rlabel_create(genres[i].detail)), 4, 0, 4, 0);
        Rwidget_set_class(Rwidget_get_child(inner, 2), "muted");
        Rlabel_set_text_size(Rwidget_get_child(inner, 2), 12.0f);
        Rlabel_set_ellipsis(Rwidget_get_child(inner, 2), R_TRUE);
        captain_rows_.push_back({tile, pick, false});
    }
    // What the chosen one asks of you.
    const auto& genre = genres[static_cast<size_t>(std::clamp(made.studio.genre, 0, static_cast<int>(genres.size()) - 1))];
    const auto side = card(columns, 20.0f);
    Rwidget_set_size(side, 280.0f, -1.0f);
    Rslot_set_valign(side, R_VALIGN_TOP);
    const auto inner = box(side, true, 12.0f);
    Rlabel_set_font(label(inner, genre.name, nullptr, 21.0f), display_font());
    label(inner, genre.about, "muted", 13.0f, true);
    const auto meter = [&](const char* name, int value) {
        const auto block = box(inner, true, 5.0f);
        const auto head = box(block, false, 6.0f);
        Rslot_set_fill(label(head, name, "muted", 12.0f), 1.0f);
        label(head, std::to_string(value) + "/5", "muted", 11.0f);
        const auto cells = box(block, false, 4.0f);
        Rslot_set_halign(cells, R_HALIGN_FILL);
        for (int k = 0; k < 5; ++k) {
            const auto cell = Rwidget_add_child(cells, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_size(cell, -1.0f, 4.0f);
            Rslot_set_fill(cell, 1.0f);
            Rborder_set_corner_radius(cell, 2, 2, 2, 2);
            Rwidget_set_color_role(cell, R_COLOR_PANEL, k < value ? R_COLOR_ACCENT : R_COLOR_BORDER, 1.0f);
        }
        Rwidget_set_accessible_name(block, (std::string(name) + ": " + std::to_string(value) + " of 5").c_str());
    };
    meter("Easy to make", genre.easy);
    meter("Feel to tune", genre.feel);
    meter("Art to make", genre.art);
    meter("Levels to make", genre.levels);
    const auto rule = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_SEPARATOR));
    Rwidget_set_accessible_hidden(rule, R_TRUE);
    const auto fact = [&](const char* name, const std::string& value) {
        const auto row = box(inner, false, 8.0f);
        Rslot_set_fill(label(row, name, "muted", 13.0f), 1.0f);
        label(row, value, nullptr, 13.0f);
    };
    fact("Core verb", studio_verbs()[static_cast<size_t>(genre.verb)].name);
    fact("Leads the crew", genre.lead);
    label(inner, genre.engine, "muted", 12.0f, true);
}

// ---- 3 · Core verb --------------------------------------------------------------------------------

void App::render_game_verb(Rid body) {
    auto& made = new_project_;
    const auto& verbs = studio_verbs();
    const auto head = box(body, false, 14.0f);
    Rlabel_set_font(label(head, "The core verb", "title display", 26.0f), display_font());
    label(head, "What the player does most. Everything else serves it.", "muted", 14.0f);
    const auto grid = Rwidget_add_child(body, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(grid, 5);
    Rpanel_set_spacing(grid, 10.0f);
    for (size_t i = 0; i < verbs.size(); ++i) {
        const bool chosen = made.studio.own_verb.empty() && made.studio.verb == static_cast<int>(i);
        const auto pick = [this, i] {
            new_project_.studio.verb = static_cast<int>(i);
            new_project_.studio.own_verb.clear();
            render_captain();
        };
        const auto tile = captain_button("", chosen ? controls::Button::Secondary : controls::Button::Quiet, pick);
        Rwidget_add_child(grid, tile);
        if (chosen) Rwidget_set_class(tile, "row-chosen");
        Rwidget_set_metric(tile, R_METRIC_CORNER_RADIUS, 12.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_X, 8.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_Y, 8.0f);
        Rwidget_set_size(tile, -1.0f, 172.0f);
        Rslot_set_halign(tile, R_HALIGN_FILL);
        Rwidget_set_accessible_name(tile, (std::string(verbs[i].name) + ", " + verbs[i].detail).c_str());
        Rwidget_set_accessible_role(tile, R_ROLE_RADIO_BUTTON);
        Rwidget_set_accessible_checked(tile, chosen ? 1 : 0);
        const auto inner = box(tile, true, 6.0f);
        Rwidget_set_hit_testable(inner, R_FALSE);
        Rslot_set_halign(inner, R_HALIGN_FILL);
        Rslot_set_valign(inner, R_VALIGN_TOP);
        const auto art = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(art, -1.0f, 100.0f);
        Rslot_set_halign(art, R_HALIGN_FILL);
        Rwidget_set_hit_testable(art, R_FALSE);
        Rwidget_set_accessible_hidden(art, R_TRUE);
        Rwidget_set_user_handle(art, reinterpret_cast<void*>(i + 1));
        Rcustom_set_paint_callback(art, [](Rid widget, RPainter* painter, float width, float height, void*) {
            const auto at = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget))) - 1;
            paint_verb(painter, width, height, at, role(kTints[at % 4]));
            keep_moving(widget);
        }, this);
        Rlabel_set_font(label(inner, verbs[i].name, nullptr, 17.0f), display_font());
        Rlabel_set_ellipsis(label(inner, verbs[i].detail, "muted", 12.0f), R_TRUE);
        captain_rows_.push_back({tile, pick, false});
    }
    const auto note = card(body, 16.0f);
    Rslot_set_halign(note, R_HALIGN_FILL);
    const auto row = box(note, false, 14.0f);
    const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(sign, 22.0f, 22.0f);
    Rimage_set_texture(sign, icon_texture("compass"));
    Rimage_set_tint_role(sign, R_COLOR_ACCENT, 1.0f);
    Rslot_set_valign(sign, R_VALIGN_TOP);
    const auto words = box(row, true, 4.0f);
    Rslot_set_fill(words, 1.0f);
    label(words, "Captain · creative director", "muted", 12.0f);
    label(words, "One verb, done so well it is fun with nothing around it. The first playable is just that: a body that does it, something that asks for it, a goal. The rest comes once it feels right.", nullptr, 0.0f, true);
    label(words, "Design idea: the core verb · MDA", "muted", 12.0f);
    const auto own = box(body, false, 12.0f);
    label(own, "Or say one", "muted", 13.0f);
    const auto field = Rwidget_add_child(own, Rwidget_create(R_WIDGET_TEXT_INPUT));
    Rslot_set_fill(field, 1.0f);
    Rtext_input_set_placeholder(field, "bounce off walls, plant seeds, rewind time…");
    Rtext_input_set_text(field, made.studio.own_verb.c_str());
    Rwidget_set_accessible_name(field, "The core verb, in your own words");
    Rtext_input_set_changed_callback(field, [](Rid input, const char* text, void* user) {
        auto& app = *static_cast<App*>(user);
        app.new_project_.studio.own_verb = text ? text : "";
        // (the tiles say no verb is chosen while one is written; no rebuild under the cursor)
        for (const auto& row : app.captain_rows_) controls::set_segment(row.row, false);
        (void)input;
    }, this);
}

// ---- 4 · Crew -------------------------------------------------------------------------------------

void App::render_game_crew(Rid body) {
    auto& made = new_project_;
    auto& added = made.studio.crew;
    // A large game brings its whole studio: departments, each with its lead, under the Captain and a producer.
    if (made.studio.scope >= kStudioScopeRpg) {
        const auto departments = studio_departments(made.studio.scope);
        const auto head = box(body, false, 14.0f);
        Rlabel_set_font(label(head, "Your studio", "title display", 26.0f), display_font());
        label(head, std::to_string(departments.size()) + " departments, each with a lead who plans its work. They answer to the Captain (the vision) and the producer (the scope).", "muted", 14.0f, true);
        const auto grid = Rwidget_add_child(body, Rwidget_create(R_WIDGET_UNIFORM_GRID));
        Runiform_grid_set_columns(grid, 4);
        Rpanel_set_spacing(grid, 10.0f);
        int tint = 0;
        for (const auto& department : departments) {
            const auto frame = card(grid, 14.0f);
            Rslot_set_halign(frame, R_HALIGN_FILL);
            Rslot_set_valign(frame, R_VALIGN_TOP);
            std::string people;
            for (const char* name : department.roles) if (const auto* role = studio_role(name)) people += (people.empty() ? "" : ", ") + std::string(role->title);
            Rwidget_set_accessible_name(frame, (std::string(department.name) + ": " + people).c_str());
            const auto inner = box(frame, true, 8.0f);
            Rlabel_set_font(label(inner, department.name, nullptr, 16.0f), display_font());
            label(inner, department.does, "muted", 12.0f, true);
            for (size_t k = 0; k < department.roles.size(); ++k) {
                const auto* role = studio_role(department.roles[k]);
                if (!role) continue;
                const auto row = box(inner, false, 8.0f);
                const auto avatar = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
                Rwidget_set_size(avatar, 26.0f, 26.0f);
                Rborder_set_corner_radius(avatar, 13, 13, 13, 13);
                Rslot_set_valign(avatar, R_VALIGN_CENTER);
                Rwidget_set_color_role(avatar, R_COLOR_PANEL, R_COLOR_WINDOW, 1.0f);
                Rborder_set_outline_role(avatar, 1, kTints[tint % 4], 1.0f);
                const auto letters = label(avatar, initials(role->title), nullptr, 10.0f);
                Rslot_set_halign(letters, R_HALIGN_CENTER);
                Rwidget_set_color_role(letters, R_COLOR_TEXT, kTints[tint % 4], 1.0f);
                const auto name = label(row, role->title, k == 0 ? nullptr : "muted", 13.0f);
                Rlabel_set_ellipsis(name, R_TRUE);
                Rslot_set_fill(name, 1.0f);
                Rslot_set_halign(row, R_HALIGN_FILL);
                Rwidget_set_tooltip(row, (std::string(role->does) + " · " + role->craft).c_str());
                if (k == 0) label(row, "lead", "muted", 11.0f);
            }
            ++tint;
        }
        const auto note = card(body, 14.0f);
        Rslot_set_halign(note, R_HALIGN_FILL);
        label(note, "Every department's missions run in Endurance side by side; notes/production.md keeps the phases and their gates.", "muted", 13.0f, true);
        return;
    }
    const auto head = box(body, false, 14.0f);
    Rlabel_set_font(label(head, "Your crew", "title display", 26.0f), display_font());
    label(head, "Three always come. Add up to two for this game.", "muted", 14.0f);
    const auto section = [&](const std::string& words) { Rslot_set_padding(label(body, words, "section", 12.0f), 0, 4, 0, 0); };
    const auto member = [&](Rid grid, const StudioRole& role, int tint, int state) {   // 1 always, 2 added, 0 on call
        const std::string name = role.name;
        const auto toggle = [this, name] {
            auto& crew = new_project_.studio.crew;
            if (const auto found = std::find(crew.begin(), crew.end(), name); found != crew.end()) crew.erase(found);
            else if (crew.size() < 2) crew.push_back(name);
            else return set_status("Two are added already: take one out first");
            render_captain();
        };
        const auto tile = state == 1 ? Rwidget_create(R_WIDGET_BORDER) : captain_button("", state == 2 ? controls::Button::Secondary : controls::Button::Quiet, toggle);
        Rwidget_add_child(grid, tile);
        Rslot_set_halign(tile, R_HALIGN_FILL);
        Rwidget_set_size(tile, -1.0f, 64.0f);
        if (state == 1) {
            Rborder_set_padding(tile, 12, 10, 12, 10);
            Rborder_set_corner_radius(tile, 12, 12, 12, 12);
            Rwidget_set_color_role(tile, R_COLOR_PANEL, R_COLOR_CONTROL, 0.8f);
        } else {
            Rwidget_set_metric(tile, R_METRIC_CORNER_RADIUS, 12.0f);
            Rwidget_set_metric(tile, R_METRIC_PADDING_X, 12.0f);
            Rwidget_set_accessible_role(tile, R_ROLE_CHECKBOX);
            Rwidget_set_accessible_checked(tile, state == 2 ? 1 : 0);
            if (state == 2) Rwidget_set_class(tile, "row-chosen");
            captain_rows_.push_back({tile, toggle, false});
        }
        Rwidget_set_tooltip(tile, role.does);
        Rwidget_set_accessible_name(tile, (std::string(role.title) + ", " + role.craft + (state == 1 ? ", always in the crew" : state == 2 ? ", added" : "")).c_str());
        const auto row = box(tile, false, 12.0f);
        Rwidget_set_hit_testable(row, R_FALSE);
        Rslot_set_halign(row, R_HALIGN_FILL);
        Rslot_set_valign(row, R_VALIGN_CENTER);
        const auto avatar = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(avatar, 40.0f, 40.0f);
        Rborder_set_corner_radius(avatar, 20, 20, 20, 20);
        Rslot_set_valign(avatar, R_VALIGN_CENTER);
        Rwidget_set_color_role(avatar, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
        Rborder_set_outline_role(avatar, 1, kTints[tint % 4], 1.0f);
        const auto letters = label(avatar, initials(role.title), nullptr, 14.0f);
        Rlabel_set_font(letters, display_font());
        Rslot_set_halign(letters, R_HALIGN_CENTER);
        Rwidget_set_color_role(letters, R_COLOR_TEXT, kTints[tint % 4], 1.0f);
        const auto words = box(row, true, 2.0f);
        Rslot_set_fill(words, 1.0f);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        Rlabel_set_ellipsis(label(words, role.title, nullptr, 14.0f), R_TRUE);
        Rlabel_set_ellipsis(label(words, role.craft, "muted", 12.0f), R_TRUE);
        const auto tag = label(row, state == 1 ? "Always" : state == 2 ? "Added" : "Add", state ? nullptr : "muted", 12.0f);
        if (state) Rwidget_set_color_role(tag, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    };
    section("In the crew · " + std::to_string(3 + added.size()) + " of 5");
    const auto in = Rwidget_add_child(body, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(in, 3);
    Rpanel_set_spacing(in, 10.0f);
    int tint = 0;
    for (const auto& name : studio_core_crew()) member(in, *studio_role(name), tint++, 1);
    for (const auto& name : added) if (const auto* role = studio_role(name)) member(in, *role, tint++, 2);
    section("On call");
    const auto call = Rwidget_add_child(body, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(call, 3);
    Rpanel_set_spacing(call, 10.0f);
    for (const auto& role : studio_crew()) {
        const std::string name = role.name;
        const auto& core = studio_core_crew();
        if (std::find(core.begin(), core.end(), name) != core.end() || std::find(added.begin(), added.end(), name) != added.end()) continue;
        member(call, role, tint++, 0);
    }
}

// ---- 5 · Feel -------------------------------------------------------------------------------------

void App::render_game_feel(Rid body) {
    auto& made = new_project_;
    auto& studio = made.studio;
    const auto columns = box(body, false, 24.0f);
    const auto left = box(columns, true, 12.0f);
    Rslot_set_fill(left, 1.0f);
    Rlabel_set_font(label(left, "The feel", "title display", 26.0f), display_font());
    // The preview, its curve and its numbers follow a slider without a rebuild.
    const auto refresh = [this] {
        if (Rwidget_is_valid(game_preview_)) Rwidget_invalidate(game_preview_);
        if (Rwidget_is_valid(game_curve_)) Rwidget_invalidate(game_curve_);
        if (Rwidget_is_valid(game_numbers_)) {
            std::string words;
            for (const auto& value : studio_feel_values(new_project_.studio)) {
                if (value.name == "jump_buffer_ms" || value.name == "enemy_speed") continue;
                words += (words.empty() ? "" : "   ") + value.name + " " + tuning_words(value, value.value);
            }
            Rlabel_set_text(game_numbers_, words.c_str());
        }
    };
    const auto dial = [&](const char* name, const char* note, const char* low, const char* high, float value, int which) {
        const auto block = card(left, 14.0f);
        Rslot_set_halign(block, R_HALIGN_FILL);
        const auto inner = box(block, true, 6.0f);
        const auto head = box(inner, false, 10.0f);
        label(head, name, nullptr, 15.0f);
        const auto said = label(head, which == 0 ? studio_feeling_words(value) : studio_difficulty_words(value), "muted", 13.0f);
        Rslot_set_fill(said, 1.0f);
        label(head, note, "muted", 12.0f);
        const auto slider = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_SLIDER));
        Rslot_set_halign(slider, R_HALIGN_FILL);
        Rslider_set_range(slider, 0.0f, 1.0f);
        Rslider_set_step(slider, 0.05f);
        Rslider_set_value(slider, value);
        Rwidget_set_accessible_name(slider, name);
        Rwidget_set_user_handle(slider, reinterpret_cast<void*>(static_cast<std::uintptr_t>(which + 1)));
        Rwidget_set_user_handle(said, reinterpret_cast<void*>(static_cast<std::uintptr_t>(slider)));
        game_feel_words_[which] = said;
        Rslider_set_changed_callback(slider, [](Rid sender, float value, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto which = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender))) - 1;
            auto& studio = app.new_project_.studio;
            (which == 0 ? studio.feeling : studio.difficulty) = value;
            if (Rwidget_is_valid(app.game_feel_words_[which])) Rlabel_set_text(app.game_feel_words_[which], (which == 0 ? studio_feeling_words(value) : studio_difficulty_words(value)).c_str());
            if (app.game_feel_refresh_) app.game_feel_refresh_();
        }, this);
        const auto ends = box(inner, false, 0.0f);
        Rslot_set_halign(ends, R_HALIGN_FILL);
        Rslot_set_fill(label(ends, low, "muted", 12.0f), 1.0f);
        label(ends, high, "muted", 12.0f);
    };
    game_feel_refresh_ = refresh;
    dial("Feeling", "what it should feel like", "Calm", "Tense", studio.feeling, 0);
    dial("Difficulty", "how a try ends, and how soon", "Gentle", "Demanding", studio.difficulty, 1);
    const auto choose = [&](const char* name, const char* note, const char* const* items, int count, int& value) {
        const auto block = card(left, 14.0f);
        Rslot_set_halign(block, R_HALIGN_FILL);
        const auto inner = box(block, true, 8.0f);
        const auto head = box(inner, false, 10.0f);
        label(head, name, nullptr, 15.0f);
        if (note) label(head, note, "muted", 12.0f);
        const auto row = box(inner, false, 4.0f);
        Rwidget_set_accessible_name(row, name);
        for (int i = 0; i < count; ++i) {
            int* target = &value;
            const auto button = captain_button(items[i], controls::Button::Flat, [this, target, i] { *target = i; render_captain(); });
            Rwidget_add_child(row, button);
            controls::set_segment(button, value == i);
        }
        return inner;
    };
    choose("Session", "one sitting", kStudioSessions, 4, studio.session);
    const auto look = choose("Look", "seeds the style lock", kStudioLooks, 4, studio.look);
    const auto palettes = Rwidget_add_child(look, Rwidget_create(R_WIDGET_WRAP_BOX));
    Rpanel_set_spacing(palettes, 8.0f);
    Rwidget_set_accessible_name(palettes, "Palette");
    for (size_t p = 0; p < studio_palettes().size(); ++p) {
        const auto& palette = studio_palettes()[p];
        const auto button = captain_button("", p == static_cast<size_t>(studio.palette) ? controls::Button::Secondary : controls::Button::Quiet, [this, p] {
            new_project_.studio.palette = static_cast<int>(p);
            render_captain();
        }, palette.name);
        Rwidget_add_child(palettes, button);
        Rwidget_set_accessible_name(button, (std::string("Palette ") + palette.name).c_str());
        if (p == static_cast<size_t>(studio.palette)) Rwidget_set_class(button, "row-chosen");
        const auto row = box(button, false, 3.0f);
        Rwidget_set_hit_testable(row, R_FALSE);
        for (const char* colour : palette.hex) {
            const auto swatch = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_size(swatch, 16.0f, 16.0f);
            Rborder_set_corner_radius(swatch, 4, 4, 4, 4);
            Rslot_set_valign(swatch, R_VALIGN_CENTER);
            // (the game's own colours, from its palette: not the theme's, so no role)
            const auto [red, green, blue, alpha] = hex(colour);
            Rwidget_set_color(swatch, R_COLOR_PANEL, red, green, blue, alpha);
        }
        Rslot_set_padding(label(row, palette.name, nullptr, 12.0f), 6, 0, 0, 0);
    }

    // The preview: the genre in the chosen palette, the jump this feel gives, its first numbers.
    const auto right = box(columns, true, 10.0f);
    Rwidget_set_size(right, 380.0f, -1.0f);
    game_preview_ = Rwidget_add_child(right, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(game_preview_, -1.0f, 200.0f);
    Rslot_set_halign(game_preview_, R_HALIGN_FILL);
    Rwidget_set_accessible_name(game_preview_, "A preview of the game, in its palette");
    Rcustom_set_paint_callback(game_preview_, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        const auto& studio = static_cast<App*>(user)->new_project_.studio;
        // (the hero jumps with this feel's fall)
        paint_scene(painter, width, height, studio.genre, palette_ink(studio_palettes()[static_cast<size_t>(std::clamp(studio.palette, 0, 3))]),
                    static_cast<float>(studio_feel_values(studio)[1].value));
        keep_moving(widget);
    }, this);
    game_curve_ = Rwidget_add_child(right, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(game_curve_, -1.0f, 120.0f);
    Rslot_set_halign(game_curve_, R_HALIGN_FILL);
    Rwidget_set_accessible_name(game_curve_, "The jump this feel gives, against a plain arc");
    Rcustom_set_paint_callback(game_curve_, [](Rid, RPainter* painter, float width, float height, void* user) {
        paint_curve(painter, width, height, static_cast<App*>(user)->new_project_.studio);
    }, this);
    game_numbers_ = label(right, "", "data", 12.0f, true);
    Rlabel_set_font(game_numbers_, Rfont_get_monospace());
    refresh();
    label(right, "These become the first numbers of the feel dial, in tuning.json, and the palette the first style lock. You turn them later while you play.", "muted", 13.0f, true);
}

} // namespace stellar
