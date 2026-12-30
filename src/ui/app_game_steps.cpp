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
#include <set>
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

float lightness(const Colour& c) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; }

Ink theme_ink(RColorRole accent) {
    const auto window = role(R_COLOR_WINDOW), text = role(R_COLOR_TEXT), tint = role(accent);
    if (lightness(window) > 0.5f) {
        // A light theme's own picture: a pale sky in the accent, hills that deepen towards the ground, a hero
        // in a deep tint of the accent with a pale visor, and a sun that stays warm instead of going brown.
        const auto deep = mix(tint, text, 0.35f);
        return {mix(window, tint, 0.12f), mix(window, tint, 0.26f), mix(window, tint, 0.46f), tint, deep, window,
                mix(role(R_COLOR_WARNING), Colour{1.0f, 0.82f, 0.36f, 1.0f}, 0.55f), tint, mix(window, text, 0.32f)};
    }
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
    // (the sky darkens towards its top on a dark theme; on a light one it deepens into the accent instead of going grey)
    const auto deep = lightness(ink.sky) > 0.5f ? mix(ink.sky, ink.far, 0.7f) : mix(ink.sky, Colour{0, 0, 0, 1}, 0.45f);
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
    case 8: {   // a visual novel: a room at dusk, a character who breathes and blinks, a line typing itself, two choices, a heart
        sky(painter, width, height, mix(ink.sky, ink.accent, 0.18f), mix(ink.sky, ink.light, 0.25f));
        rect(206, 16, 92, 62, 4, mix(ink.sky, ink.light, 0.35f));
        rect(206, 16, 92, 62, 4, ink.hero, 0.06f);
        line(252, 16, 252, 78, 2, ink.far);
        line(206, 46, 298, 46, 2, ink.far);
        glow(painter, X(282), Y(30), 4 * s, ink.light, 0.8f);
        const float breathe = std::sin(time * 1.6f) * 1.2f;
        const float sway = std::sin(time * 1.1f) * 2.0f;
        const auto hair = mix(ink.accent, ink.far, 0.25f);
        rect(108, 98 + breathe, 84, 60, 26, mix(ink.ground, ink.accent, 0.3f));                       // shoulders
        rect(141, 82 + breathe, 18, 20, 6, ink.hero, 0.95f);                                           // neck
        Rdraw_circle(painter, X(150 + sway * 0.2f), Y(58 + breathe), 30 * s, hair[0], hair[1], hair[2], 1.0f);   // hair behind
        rect(118 + sway, 56 + breathe, 12, 52, 6, hair);
        rect(170 + sway, 56 + breathe, 12, 52, 6, hair);
        Rdraw_circle(painter, X(150), Y(62 + breathe), 22 * s, ink.hero[0], ink.hero[1], ink.hero[2], 1.0f);        // face
        Rdraw_circle(painter, X(150 + sway * 0.3f), Y(46 + breathe), 22 * s, hair[0], hair[1], hair[2], 1.0f);      // fringe
        const bool blink = std::fmod(time, 3.6f) < 0.14f;
        for (float ex : {141.0f, 159.0f}) {
            if (blink) line(ex - 4, 64 + breathe, ex + 4, 64 + breathe, 1.6f, ink.far);
            else {
                rect(ex - 3.5f, 59 + breathe, 7, 9, 3.5f, ink.far);
                rect(ex - 1.5f, 60 + breathe, 2.5f, 2.5f, 1.2f, ink.hero, 0.9f);
            }
        }
        rect(136, 70 + breathe, 6, 3, 1.5f, ink.accent, 0.35f);
        rect(158, 70 + breathe, 6, 3, 1.5f, ink.accent, 0.35f);
        // the dialogue box: a name, a line writing itself, two choices
        rect(16, 108, 288, 38, 8, mix(ink.sky, Colour{0, 0, 0, 1}, 0.35f), 0.92f);
        rect(16, 108, 288, 38, 8, ink.hero, 0.05f);
        rect(24, 101, 46, 12, 6, ink.accent);
        const float typed = std::fmod(time * 0.5f, 1.4f);
        rect(26, 118, std::min(1.0f, typed) * 180, 3, 1.5f, ink.hero, 0.8f);
        if (typed > 0.6f) rect(26, 126, std::min(1.0f, (typed - 0.6f) / 0.6f) * 120, 3, 1.5f, ink.hero, 0.8f);
        if (typed > 1.1f) for (int k = 0; k < 2; ++k) rect(216, 116 + k * 12, 80, 9, 4.5f, k == 0 ? ink.accent : ink.far, k == 0 ? 0.9f : 0.8f);
        const float beat = 1.0f + 0.18f * std::max(0.0f, std::sin(time * 5.0f));
        const float hx = 62, hy = 34;
        Rdraw_circle(painter, X(hx - 4 * beat), Y(hy), 5 * beat * s, ink.accent[0], ink.accent[1], ink.accent[2], 0.9f);
        Rdraw_circle(painter, X(hx + 4 * beat), Y(hy), 5 * beat * s, ink.accent[0], ink.accent[1], ink.accent[2], 0.9f);
        Rdraw_triangle(painter, X(hx - 9 * beat), Y(hy + 1.5f), X(hx + 9 * beat), Y(hy + 1.5f), X(hx), Y(hy + 11 * beat), ink.accent[0], ink.accent[1], ink.accent[2], 0.9f);
        rect(48, 50, 30, 4, 2, ink.hero, 0.2f);
        rect(48, 50, 30 * (0.4f + 0.3f * (0.5f + 0.5f * std::sin(time * 0.7f))), 4, 2, ink.accent);
        break;
    }
    case 9: {   // a life sim: a room, a window whose sky turns from day to night, someone walking between bed and plant
        const float day = 0.5f + 0.5f * std::sin(time * 0.35f);
        sky(painter, width, height, mix(ink.sky, ink.light, 0.15f * day), mix(ink.sky, ink.far, 0.5f));
        rect(0, 112, 320, 38, 0, mix(ink.ground, Colour{0, 0, 0, 1}, 0.25f));
        rect(130, 20, 70, 50, 4, mix(deep, mix(ink.sky, ink.light, 0.6f), day));
        if (day > 0.5f) glow(painter, X(184), Y(34), 5 * s, ink.light, day);
        else for (int k = 0; k < 6; ++k) Rdraw_circle(painter, X(136 + k * 11), Y(26 + (k % 3) * 8), 0.9f * s, ink.hero[0], ink.hero[1], ink.hero[2], 0.8f);
        rect(30, 90, 70, 24, 5, ink.ground);
        rect(30, 84, 22, 12, 4, ink.hero, 0.8f);
        rect(250, 82, 18, 32, 3, mix(ink.ground, Colour{0, 0, 0, 1}, 0.3f));
        for (int k = 0; k < 4; ++k) Rdraw_circle(painter, X(255 + k * 3 + std::sin(time + k) * 1.5f), Y(72 - k * 6), (8 - k) * s, ink.top[0], ink.top[1], ink.top[2], 0.85f);
        const float walk = 0.5f + 0.5f * std::sin(time * 0.6f);
        figure(painter, X(110 + walk * 120), Y(116), s, ink, 0.0f, time * 10.0f);
        glow(painter, X(110 + walk * 120 + 10), Y(76), 2.5f * s, ink.accent, 0.7f + 0.3f * std::sin(time * 3));
        break;
    }
    case 10: {   // an RPG: a castle on the far hill, a road, a hero with a blade, a quest mark bobbing
        sky(painter, width, height, deep, mix(ink.sky, ink.light, 0.2f), 0.7f);
        stars(painter, width, height * 0.6f, time, ink.hero, 14);
        static const float far[] = {12, 30, 22, 40, 26, 34, 18};
        ridge(painter, width, Y(110), sy, 0, far, 7, mix(ink.far, ink.sky, 0.3f));
        const auto stone = mix(ink.far, ink.hero, 0.15f);
        rect(222, 46, 50, 40, 2, stone);
        for (int k = 0; k < 3; ++k) rect(222 + k * 20, 32, 10, 18, 2, stone);
        Rdraw_triangle(painter, X(222), Y(32), X(232), Y(32), X(227), Y(20), ink.accent[0], ink.accent[1], ink.accent[2], 0.9f);
        rect(244, 70, 8, 16, 4, ink.light, 0.7f + 0.3f * std::sin(time * 4));
        rect(0, 108, 320, 42, 0, ink.ground);
        Rdraw_triangle(painter, X(120), Y(150), X(200), Y(150), X(240), Y(108), mix(ink.ground, ink.hero, 0.15f)[0], mix(ink.ground, ink.hero, 0.15f)[1], mix(ink.ground, ink.hero, 0.15f)[2], 1.0f);
        figure(painter, X(96), Y(128), 1.2f * s, ink, 0.0f, 0.0f);
        const float swing = std::sin(time * 2.0f) * 0.4f;
        line(104, 112, 104 + std::cos(-0.9f + swing) * 26, 112 + std::sin(-0.9f + swing) * 26, 2.2f, ink.hero);
        const float bob = std::sin(time * 3.0f) * 3;
        rect(244, 4 + bob, 6, 12, 2, ink.light);
        rect(244, 18 + bob, 6, 5, 2, ink.light);
        break;
    }
    case 11: {   // strategy: a board of hexes, two armies, units moving, ground changing hands
        sky(painter, width, height, deep, ink.sky);
        const float r = 14;
        const float pulse = std::fmod(time * 0.5f, 1.0f);
        for (int q = 0; q < 9; ++q) for (int row = 0; row < 4; ++row) {
            const float cx = 40 + q * r * 1.75f, cy = 30 + row * r * 2.0f + (q % 2) * r;
            const bool ours = q < 3 + static_cast<int>(pulse * 3) && row != 3;
            const bool theirs = q > 6;
            const auto c = ours ? mix(ink.far, ink.accent, 0.55f) : theirs ? mix(ink.far, ink.light, 0.45f) : ink.far;
            for (int k = 0; k < 6; ++k) {
                const float a0 = k * 1.0472f, a1 = (k + 1) * 1.0472f;
                Rdraw_triangle(painter, X(cx), Y(cy), X(cx + std::cos(a0) * (r - 1.5f)), Y(cy + std::sin(a0) * (r - 1.5f)), X(cx + std::cos(a1) * (r - 1.5f)), Y(cy + std::sin(a1) * (r - 1.5f)), c[0], c[1], c[2], 1.0f);
            }
        }
        const float u = 0.5f - 0.5f * std::cos(time * 1.2f);
        glow(painter, X(70 + u * 60), Y(58), 4 * s, ink.accent);
        glow(painter, X(250 - u * 30), Y(72), 4 * s, ink.light);
        line(70, 58, 130, 58, 1.2f, ink.accent, 0.4f);
        break;
    }
    case 12: {   // management: a town growing block by block, coins rising, the chart going up
        sky(painter, width, height, mix(ink.sky, ink.light, 0.1f), mix(ink.sky, ink.far, 0.4f));
        rect(0, 124, 320, 26, 0, ink.ground);
        for (int k = 0; k < 9; ++k) {
            const float grow = std::clamp(std::fmod(time * 0.4f, 1.6f) * 9 - k * 0.6f, 0.0f, 1.0f);
            const float h = (24 + (k * 37 % 5) * 12) * grow;
            const float x = 24 + k * 31;
            rect(x, 124 - h, 24, h, 2, mix(ink.far, ink.accent, 0.25f + 0.08f * (k % 3)));
            for (float wy = 124 - h + 6; wy < 118; wy += 9) rect(x + 5, wy, 4, 4, 1, ink.light, 0.6f);
        }
        for (int k = 0; k < 5; ++k) {
            const float u = std::fmod(time * 0.5f + k * 0.2f, 1.0f);
            glow(painter, X(60 + k * 50), Y(110 - u * 70), 2.5f * s, ink.light, 1.0f - u);
        }
        float lx = 210, ly = 46;
        for (int k = 1; k <= 8; ++k) {
            const float nx = 210 + k * 11, ny = 46 - k * 3 - std::sin(k + time) * 3;
            line(lx, ly, nx, ny, 1.6f, ink.top);
            lx = nx, ly = ny;
        }
        break;
    }
    case 13: {   // survival: night in the woods, a fire with its sparks, a tent, eyes in the trees
        sky(painter, width, height, Colour{0, 0, 0, 1}, deep);
        stars(painter, width, height, time, ink.hero, 20);
        rect(0, 118, 320, 32, 0, mix(ink.ground, Colour{0, 0, 0, 1}, 0.45f));
        for (int k = 0; k < 7; ++k) {
            const float x = 10 + k * 48 + (k % 2) * 10, h = 60 + (k % 3) * 18;
            Rdraw_triangle(painter, X(x - 18), Y(118), X(x + 18), Y(118), X(x), Y(118 - h), deep[0] * 0.6f, deep[1] * 0.9f, deep[2] * 0.7f, 1.0f);
        }
        Rdraw_triangle(painter, X(200), Y(120), X(250), Y(120), X(225), Y(88), ink.far[0], ink.far[1], ink.far[2], 1.0f);
        const float flicker = 0.8f + 0.2f * std::sin(time * 13) * std::sin(time * 7.3f);
        Rdraw_circle(painter, X(150), Y(116), 60 * s, ink.light[0], ink.light[1], ink.light[2], 0.06f * flicker);
        Rdraw_triangle(painter, X(140), Y(120), X(160), Y(120), X(150 + std::sin(time * 9) * 2), Y(96 - flicker * 6), ink.light[0], ink.light[1], ink.light[2], 0.95f);
        Rdraw_triangle(painter, X(144), Y(120), X(156), Y(120), X(150), Y(104), ink.accent[0], ink.accent[1], ink.accent[2], 0.9f);
        for (int k = 0; k < 7; ++k) {
            const float u = std::fmod(time * 0.7f + k * 0.14f, 1.0f);
            Rdraw_circle(painter, X(150 + std::sin(u * 9 + k) * 8), Y(96 - u * 50), 1.1f * s, ink.light[0], ink.light[1], ink.light[2], 1.0f - u);
        }
        if (std::fmod(time, 5.0f) > 0.2f) for (float ex : {58.0f, 64.0f}) Rdraw_circle(painter, X(ex), Y(84), 1.2f * s, ink.light[0], ink.light[1], ink.light[2], 0.9f);
        break;
    }
    case 14: {   // a card game: a hand fanned out, one card lifting and turning over, its glow
        sky(painter, width, height, deep, mix(ink.sky, ink.accent, 0.12f));
        rect(40, 20, 240, 110, 18, ink.far, 0.35f);
        for (int k = 0; k < 5; ++k) {
            const float angle = (k - 2) * 0.16f;
            const bool lifted = k == 2;
            const float lift = lifted ? 14 + std::sin(time * 1.5f) * 4 : 0;
            const float cx = 160 + (k - 2) * 34, cy = 92 - lift - std::abs(k - 2) * -4.0f;
            const float turn = lifted ? std::abs(std::cos(time * 0.8f)) : 1.0f;
            const float w = 38 * turn, h = 56;
            const float ox = std::sin(angle) * 20;
            rect(cx - w / 2 + ox, cy - h / 2 + 3, w, h, 5, Colour{0, 0, 0, 1}, 0.3f);
            rect(cx - w / 2 + ox, cy - h / 2, w, h, 5, lifted ? mix(ink.ground, ink.accent, 0.4f) : ink.ground);
            rect(cx - w / 2 + ox + 3, cy - h / 2 + 3, std::max(0.0f, w - 6), h - 6, 4, ink.hero, 0.08f);
            if (w > 14) Rdraw_circle(painter, X(cx + ox), Y(cy), 7 * s * turn, (lifted ? ink.light : ink.top)[0], (lifted ? ink.light : ink.top)[1], (lifted ? ink.light : ink.top)[2], 0.9f);
        }
        glow(painter, X(160), Y(60), 3 * s, ink.light, 0.5f + 0.5f * std::sin(time * 2));
        break;
    }
    case 15: {   // horror: a corridor into the dark, a torch beam sweeping, eyes that blink and are gone
        sky(painter, width, height, Colour{0, 0, 0, 1}, deep);
        const auto wall = mix(deep, ink.far, 0.4f);
        Rdraw_triangle(painter, X(0), Y(0), X(130), Y(55), X(0), Y(150), wall[0], wall[1], wall[2], 1.0f);
        Rdraw_triangle(painter, X(320), Y(0), X(190), Y(55), X(320), Y(150), wall[0], wall[1], wall[2], 1.0f);
        rect(130, 55, 60, 45, 0, Colour{0, 0, 0, 1});
        const float aim = std::sin(time * 0.8f) * 50;
        for (int k = 0; k < 4; ++k) Rdraw_triangle(painter, X(160), Y(150), X(130 + aim - 30 - k * 8), Y(30), X(190 + aim + 30 + k * 8), Y(30), ink.light[0], ink.light[1], ink.light[2], 0.035f);
        const float open = std::fmod(time, 4.0f);
        if (open > 1.0f && open < 2.6f && std::fmod(time, 1.1f) > 0.12f) for (float ex : {152.0f, 168.0f}) glow(painter, X(ex), Y(76), 1.4f * s, ink.accent, 0.9f);
        break;
    }
    case 16: {   // racing: a track around a field, two cars chasing each other along it, speed in the lines
        sky(painter, width, height, mix(ink.sky, ink.light, 0.15f), mix(ink.sky, ink.far, 0.5f), 0.35f);
        rect(0, 52, 320, 98, 0, ink.far);
        const float cx = 160, cy = 100, rx = 120, ry = 36;
        for (int k = 0; k < 64; ++k) {
            const float a0 = k * 0.0982f, a1 = (k + 1) * 0.0982f;
            line(cx + std::cos(a0) * rx, cy + std::sin(a0) * ry, cx + std::cos(a1) * rx, cy + std::sin(a1) * ry, 18, ink.ground);
            if (k % 4 < 2) line(cx + std::cos(a0) * rx, cy + std::sin(a0) * ry, cx + std::cos(a1) * rx, cy + std::sin(a1) * ry, 1.2f, ink.hero, 0.5f);
        }
        for (int car = 0; car < 2; ++car) {
            const float a = time * 0.9f - car * 0.35f;
            const float x = cx + std::cos(a) * rx, y = cy + std::sin(a) * ry;
            const auto paint = car ? ink.light : ink.accent;
            rect(x - 9, y - 5, 18, 10, 4, paint);
            rect(x - 4, y - 4, 7, 8, 2, ink.hero, 0.6f);
            for (int t = 1; t <= 3; ++t) line(x - std::cos(a + 1.57f) * 0 - std::sin(a) * 0 - t * 7 * -std::sin(a), y + t * 7 * std::cos(a) * -0.3f, x + t * 7 * std::sin(a), y - t * 2.0f * std::cos(a), 1.0f, paint, 0.4f - t * 0.1f);
        }
        break;
    }
    case 17: {   // fighting: two fighters on a stage, a strike and its spark, two health bars
        sky(painter, width, height, mix(deep, ink.accent, 0.15f), ink.sky);
        rect(0, 120, 320, 30, 0, ink.ground);
        rect(20, 12, 120, 8, 3, ink.far);
        rect(180, 12, 120, 8, 3, ink.far);
        const float hit = std::fmod(time, 1.4f);
        rect(20, 12, 120 * (0.8f), 8, 3, ink.top);
        rect(180 + 120 * (0.45f + (hit > 0.5f ? 0.05f : 0.0f)), 12, 120 * (0.55f - (hit > 0.5f ? 0.05f : 0.0f)), 8, 3, ink.light);
        const float lunge = hit < 0.5f ? std::sin(hit / 0.5f * 3.1416f) * 22 : 0;
        figure(painter, X(130 + lunge), Y(122), 1.5f * s, ink, 0.0f, 0.0f);
        Ink other = ink;
        other.hero = ink.light;
        figure(painter, X(200 + (hit > 0.25f && hit < 0.6f ? 6 : 0)), Y(122), 1.5f * s, other, 0.0f, 0.0f);
        line(140 + lunge, 96, 158 + lunge, 96, 4, ink.hero);
        if (hit > 0.22f && hit < 0.45f) {
            const float u = (hit - 0.22f) / 0.23f;
            for (int k = 0; k < 8; ++k) {
                const float a = k * 0.785f;
                line(184 + std::cos(a) * 4, 94 + std::sin(a) * 4, 184 + std::cos(a) * (8 + u * 12), 94 + std::sin(a) * (8 + u * 12), 2, ink.light, 1.0f - u);
            }
        }
        break;
    }
    case 18: {   // sports: a pitch with its lines, a ball arcing between two players, the goal
        sky(painter, width, height, mix(ink.sky, ink.light, 0.15f), mix(ink.sky, ink.far, 0.5f), 0.3f);
        rect(0, 44, 320, 106, 0, mix(ink.top, ink.far, 0.55f));
        for (int k = 0; k < 6; ++k) rect(k * 54, 44, 27, 106, 0, ink.hero, 0.03f);
        line(160, 44, 160, 150, 1.2f, ink.hero, 0.6f);
        Rdraw_circle(painter, X(160), Y(98), 20 * s, 0, 0, 0, 0.0f);
        for (int k = 0; k < 40; ++k) {
            const float a0 = k * 0.157f, a1 = (k + 1) * 0.157f;
            line(160 + std::cos(a0) * 20, 98 + std::sin(a0) * 14, 160 + std::cos(a1) * 20, 98 + std::sin(a1) * 14, 1.2f, ink.hero, 0.6f);
        }
        rect(296, 78, 18, 40, 2, ink.hero, 0.25f);
        line(296, 78, 296, 118, 2, ink.hero, 0.8f);
        const float u = std::fmod(time * 0.6f, 1.0f);
        figure(painter, X(80), Y(122), 1.1f * s, ink, 0.0f, time * 8);
        figure(painter, X(230), Y(110), 1.1f * s, ink, 0.0f, time * 8 + 1);
        const float bx = 90 + u * 200, by = 118 - std::sin(u * 3.1416f) * 50 - u * 8;
        Rdraw_circle(painter, X(bx), Y(124), 3 * s * (1 - std::sin(u * 3.1416f) * 0.5f), 0, 0, 0, 0.25f);
        glow(painter, X(bx), Y(by), 3.2f * s, ink.hero, 0.6f);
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
    // a soft vignette: the edges a little darker, the eye to the middle. Four blurred shadows stand
    // just outside the edges and only their fall-off reaches in, so it shades without steps or a frame.
    const float blur = std::max(10.0f, 22.0f * s), out = blur * 2.0f;
    Rdraw_shadow(painter, -out, -out, out, height + 2 * out, 0, blur, 0, 0, 0, 0.30f);
    Rdraw_shadow(painter, width, -out, out, height + 2 * out, 0, blur, 0, 0, 0, 0.30f);
    Rdraw_shadow(painter, -out, -out, width + 2 * out, out, 0, blur, 0, 0, 0, 0.30f);
    Rdraw_shadow(painter, -out, height, width + 2 * out, out, 0, blur, 0, 0, 0, 0.30f);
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
    case 5: {   // talk: two voices, one after the other
        for (int k = 0; k < 2; ++k) {
            const bool speaking = std::fmod(time, 2.4f) < 1.2f ? k == 0 : k == 1;
            const float x = k ? 132 : 40, y = k ? 50 : 26;
            Rdraw_rect(painter, X(x), Y(y), 54 * sx, 24 * sy, 10 * s, tint[0], tint[1], tint[2], speaking ? 0.85f : 0.2f);
            if (speaking) for (int d = 0; d < 3; ++d) Rdraw_circle(painter, X(x + 16 + d * 11), Y(y + 12 - std::max(0.0f, std::sin(time * 8 - d)) * 3), 2.2f * s, ground[0], ground[1], ground[2], 1.0f);
        }
        break;
    }
    case 6: {   // choose: a path that forks, the lit branch changing
        Rdraw_line(painter, X(26), Y(60), X(100), Y(60), 2.0f * s, muted[0], muted[1], muted[2], 1.0f);
        const bool up = std::fmod(time, 2.4f) < 1.2f;
        Rdraw_curve(painter, X(100), Y(60), X(130), Y(60), X(150), Y(28), X(196), Y(28), 2.0f * s, tint[0], tint[1], tint[2], up ? 1.0f : 0.25f);
        Rdraw_curve(painter, X(100), Y(60), X(130), Y(60), X(150), Y(88), X(196), Y(88), 2.0f * s, tint[0], tint[1], tint[2], up ? 0.25f : 1.0f);
        body(up ? 196 : 196, up ? 28 : 88);
        words(84, 76, "a choice");
        break;
    }
    case 7: {   // build: blocks stacking, one falling into place
        const int placed = static_cast<int>(std::fmod(time * 1.5f, 7.0f));
        for (int k = 0; k < 6; ++k) {
            const int row = k < 3 ? 0 : k < 5 ? 1 : 2;
            const int col = k < 3 ? k : k < 5 ? k - 3 : 0;
            const float x = 80 + col * 22 + row * 11, y = 74 - row * 18;
            if (k < placed) Rdraw_rect(painter, X(x), Y(y), 20 * sx, 16 * sy, 3 * s, tint[0], tint[1], tint[2], 0.5f + 0.1f * row);
            else if (k == placed) {
                const float fallen = std::fmod(time * 1.5f, 1.0f);
                Rdraw_rect(painter, X(x), Y(y - 40 * (1 - fallen)), 20 * sx, 16 * sy, 3 * s, tint[0], tint[1], tint[2], 1.0f);
            }
        }
        break;
    }
    case 8: {   // explore: fog lifting around a walker on a winding path
        Rdraw_rect(painter, 0, 0, width, height, 10.0f, 0, 0, 0, 0.35f);
        const float u = t;
        const float x = 26 + u * 168, y = 60 + std::sin(u * 9) * 18;
        Rdraw_circle(painter, X(x), Y(y), 34 * s, ground[0], ground[1], ground[2], 1.0f);
        for (int k = 0; k < 40; ++k) {
            const float a = k / 40.0f, b = (k + 1) / 40.0f;
            if (a > u + 0.15f) break;
            Rdraw_line(painter, X(26 + a * 168), Y(60 + std::sin(a * 9) * 18), X(26 + b * 168), Y(60 + std::sin(b * 9) * 18), 1.4f, tint[0], tint[1], tint[2], 0.5f);
        }
        body(x, y);
        break;
    }
    case 9: {   // fight: two bodies meet, a spark where they do
        const float u = std::fmod(time * 1.2f, 1.0f);
        const float close = std::sin(u * 3.1416f);
        Rdraw_circle(painter, X(70 + close * 30), Y(64), 10 * s, text[0], text[1], text[2], 1.0f);
        body(150 - close * 30, 64, 10);
        if (close > 0.85f) for (int k = 0; k < 8; ++k) {
            const float a = k * 0.785f;
            Rdraw_line(painter, X(110 + std::cos(a) * 6), Y(64 + std::sin(a) * 6), X(110 + std::cos(a) * 16), Y(64 + std::sin(a) * 16), 2.0f, tint[0], tint[1], tint[2], 1.0f);
        }
        break;
    }
    case 10: {   // collect: things drifting into a bag
        Rdraw_rect(painter, X(150), Y(50), 44 * sx, 38 * sy, 10 * s, tint[0], tint[1], tint[2], 0.3f);
        for (int k = 0; k < 4; ++k) {
            const float u = std::fmod(time * 0.6f + k * 0.25f, 1.0f);
            const float x = 30 + k * 18 + u * (172 - 30 - k * 18), y = 30 + k * 8 + u * (66 - 30 - k * 8) - std::sin(u * 3.1416f) * 20;
            body(x, y, 3.5f);
        }
        break;
    }
    case 11: {   // manage: bars that must be kept level
        for (int k = 0; k < 5; ++k) {
            const float h = 24 + 26 * (0.5f + 0.5f * std::sin(time * (0.8f + k * 0.3f) + k));
            Rdraw_rect(painter, X(46 + k * 28), Y(92 - h), 18 * sx, h * sy, 3 * s, tint[0], tint[1], tint[2], h > 44 ? 1.0f : 0.5f);
        }
        Rdraw_line(painter, X(40), Y(48), X(186), Y(48), 1.0f, muted[0], muted[1], muted[2], 0.8f);
        words(150, 38, "balance");
        break;
    }
    case 12: {   // craft: two pieces meet and become a third
        const float u = std::fmod(time * 0.7f, 1.0f);
        const float meet = std::min(1.0f, u / 0.6f);
        if (u < 0.6f) {
            Rdraw_rect(painter, X(50 + meet * 45), Y(52), 16 * sx, 16 * sy, 3 * s, text[0], text[1], text[2], 0.8f);
            Rdraw_circle(painter, X(170 - meet * 45), Y(60), 8 * s, tint[0], tint[1], tint[2], 0.8f);
        } else {
            const float grow = (u - 0.6f) / 0.4f;
            for (int k = 0; k < 4; ++k) {
                const float a = k * 1.5708f + time;
                Rdraw_triangle(painter, X(110), Y(60), X(110 + std::cos(a) * 18 * grow), Y(60 + std::sin(a) * 18 * grow), X(110 + std::cos(a + 0.6f) * 7), Y(60 + std::sin(a + 0.6f) * 7), tint[0], tint[1], tint[2], 1.0f);
            }
        }
        break;
    }
    case 13: {   // tap: pulses on the beat, each answered
        for (int k = 0; k < 4; ++k) {
            const float beat = std::fmod(time * 2.0f + k * 0.25f, 1.0f);
            const float x = 50 + k * 40;
            Rdraw_circle(painter, X(x), Y(60), (6 + beat * 14) * s, tint[0], tint[1], tint[2], 0.5f * (1 - beat));
            Rdraw_circle(painter, X(x), Y(60), 5 * s, tint[0], tint[1], tint[2], beat < 0.15f ? 1.0f : 0.4f);
        }
        break;
    }
    case 14: {   // steer: a road that bends, held by the line it follows
        for (int k = 0; k < 40; ++k) {
            const float a = k / 40.0f, b = (k + 1) / 40.0f;
            const auto at = [&](float v) { return std::pair{20 + v * 180, 60 + std::sin(v * 6.2832f + time) * 22}; };
            const auto [x0, y0] = at(a);
            const auto [x1, y1] = at(b);
            Rdraw_line(painter, X(x0), Y(y0), X(x1), Y(y1), 10.0f * s, line_colour[0], line_colour[1], line_colour[2], 1.0f);
            if (k % 3 == 0) Rdraw_line(painter, X(x0), Y(y0), X(x1), Y(y1), 1.2f, text[0], text[1], text[2], 0.4f);
        }
        body(110, 60 + std::sin(0.5f * 6.2832f + time) * 22);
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

// ---- The scope step's pictures --------------------------------------------------------------------
// A size and a point of view are shown, not described: the same small farm at four sizes and from
// six sides. They are a game's own world, so their colours are the picture's, not the theme's.

struct Easel {
    RPainter* p; float sx, sy, s;
    void rect(float x, float y, float w, float h, float r, const Colour& c, float a = 1.0f) const { Rdraw_rect(p, x * sx, y * sy, w * sx, h * sy, r * s, c[0], c[1], c[2], a); }
    void frame(float x, float y, float w, float h, float r, const Colour& c, float a = 1.0f) const { Rdraw_rect_outline(p, x * sx, y * sy, w * sx, h * sy, r * s, std::max(1.0f, 1.4f * s), c[0], c[1], c[2], a); }
    void circle(float x, float y, float r, const Colour& c, float a = 1.0f) const { Rdraw_circle(p, x * sx, y * sy, r * s, c[0], c[1], c[2], a); }
    void oval(float x, float y, float rx, float ry, const Colour& c, float a = 1.0f) const { Rdraw_rect(p, (x - rx) * sx, (y - ry) * sy, 2 * rx * sx, 2 * ry * sy, std::min(rx * sx, ry * sy), c[0], c[1], c[2], a); }
    void tri(float x0, float y0, float x1, float y1, float x2, float y2, const Colour& c, float a = 1.0f) const { Rdraw_triangle(p, x0 * sx, y0 * sy, x1 * sx, y1 * sy, x2 * sx, y2 * sy, c[0], c[1], c[2], a); }
    void quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, const Colour& c, float a = 1.0f) const { tri(x0, y0, x1, y1, x2, y2, c, a); tri(x0, y0, x2, y2, x3, y3, c, a); }
    void line(float x0, float y0, float x1, float y1, float t, const Colour& c, float a = 1.0f) const { Rdraw_line(p, x0 * sx, y0 * sy, x1 * sx, y1 * sy, t * s, c[0], c[1], c[2], a); }
    void dashes(float x0, float y0, float x1, float y1, float t, const Colour& c, float a = 1.0f) const {
        const float length = std::hypot((x1 - x0) * sx, (y1 - y0) * sy), step = 9.0f * s;
        for (float at = 0; at < length; at += step) {
            const float u = at / length, v = std::min(1.0f, (at + step * 0.5f) / length);
            Rdraw_line(p, (x0 + (x1 - x0) * u) * sx, (y0 + (y1 - y0) * u) * sy, (x0 + (x1 - x0) * v) * sx, (y0 + (y1 - y0) * v) * sy, t * s, c[0], c[1], c[2], a);
        }
    }
};
Easel easel(RPainter* painter, float width, float height, float world_w, float world_h) { return {painter, width / world_w, height / world_h, std::min(width / world_w, height / world_h)}; }

namespace farm {
const Colour dusk = hex("#F0A36B"), sun = hex("#FDE2A6"), hills = hex("#B5674E"), grass = hex("#5E8C4A"), meadow = hex("#7DB868"), lawn = hex("#6FA85A"),
             soil = hex("#7A4E2A"), sprout = hex("#9BD06A"), cream = hex("#F3EAD8"), roof = hex("#C9604A"), skin = hex("#F6D2B4"), hair = hex("#5A3050"),
             teal = hex("#7FB7A4"), wood = hex("#6B4A2A"), leaf = hex("#3F8A56"), leaf2 = hex("#4FA068"), water = hex("#4FA8CC"), path = hex("#E9D9A8"),
             night = hex("#1B2C44"), night2 = hex("#22364E"), field = hex("#2B4A3A"), ink = hex("#3A2230"), rose = hex("#E58A8A"), stone = hex("#B4C2CC");
// (feet at x, y)
void girl(const Easel& e, float x, float y, float k, bool face = false) {
    e.circle(x, y - 31 * k, 10.5f * k, hair);
    e.rect(x - 11.5f * k, y - 33 * k, 5 * k, 22 * k, 2.5f * k, hair);
    e.rect(x + 6.5f * k, y - 33 * k, 5 * k, 22 * k, 2.5f * k, hair);
    e.tri(x - 9 * k, y, x + 9 * k, y, x, y - 20 * k, cream);
    e.rect(x - 6 * k, y - 22 * k, 12 * k, 12 * k, 3 * k, cream);
    e.rect(x - 7 * k, y - 13 * k, 14 * k, 5 * k, 1.5f * k, teal);
    e.circle(x, y - 29 * k, 8.5f * k, skin);
    e.rect(x - 8.5f * k, y - 39 * k, 17 * k, 6 * k, 3 * k, hair);
    if (face) e.circle(x - 3 * k, y - 28 * k, 1.3f * k, ink), e.circle(x + 3.5f * k, y - 28 * k, 1.3f * k, ink);
}
// (the middle of its foot at x, y)
void house(const Easel& e, float x, float y, float k) {
    e.rect(x - 22 * k, y - 30 * k, 44 * k, 30 * k, 0, cream);
    e.tri(x - 28 * k, y - 28 * k, x + 28 * k, y - 28 * k, x, y - 52 * k, roof);
    e.rect(x - 6 * k, y - 18 * k, 12 * k, 18 * k, 2 * k, soil);
    e.rect(x + 10 * k, y - 22 * k, 8 * k, 8 * k, 0, sun);
}
void plot(const Easel& e, float x, float y, float w, bool grown = true) {
    e.rect(x, y, w, 14, 4, soil);
    if (grown) for (float at = x + 7; at < x + w - 4; at += 10) e.oval(at, y - 5, 2.6f, 8, sprout);
}
void tree(const Easel& e, float x, float y, float k) {
    e.rect(x - 2 * k, y - 8 * k, 4 * k, 8 * k, 0, wood);
    e.circle(x, y - 14 * k, 9 * k, leaf);
    e.circle(x - 5 * k, y - 10 * k, 6 * k, leaf2);
}
void dusk_sky(const Easel& e, float w, float h, float floor) {
    e.rect(0, 0, w, h, 0, dusk);
    e.tri(0, floor, w * 0.22f, floor - 22, w * 0.47f, floor, hills);
    e.tri(w * 0.3f, floor, w * 0.62f, floor - 26, w * 0.9f, floor, hills);
    e.tri(w * 0.7f, floor, w, floor - 18, w, floor, hills);
    e.rect(0, floor, w, h - floor, 0, grass);
}
} // namespace farm

// How much game it is: one screen, a small island of places, a whole land, a world other people are in.
void paint_scope(RPainter* painter, float width, float height, int scope) {
    using namespace farm;
    const float time = scene_time();
    Rdraw_push_clip_rect(painter, 0, 0, width, height);
    const auto e = easel(painter, width, height, 320, 190);
    switch (scope) {
    case 0:
        dusk_sky(e, 320, 190, 128);
        e.circle(250, 62, 26, sun);
        plot(e, 60, 150, 70); plot(e, 150, 150, 70, false);
        girl(e, 246, 160, 1.5f);
        e.rect(14, 14, 110, 10, 5, ink); e.rect(14, 14, 70, 10, 5, sun);
        break;
    case 1: {
        e.rect(0, 0, 320, 190, 0, hex("#2C6E8F"));
        e.oval(156, 98, 134, 74, lawn); e.oval(156, 96, 120, 62, meadow);
        const float road[][2] = {{84, 122}, {128, 104}, {160, 104}, {200, 94}, {238, 86}};
        for (int k = 0; k + 1 < 5; ++k) e.line(road[k][0], road[k][1], road[k + 1][0], road[k + 1][1], 6, path);
        e.line(160, 104, 180, 128, 6, path); e.line(180, 128, 206, 140, 6, path);
        house(e, 84, 120, 0.8f);
        plot(e, 108, 62, 40); plot(e, 108, 82, 40);
        e.oval(216, 146, 26, 13, water); e.oval(210, 143, 10, 4, hex("#9FD6EA"));
        e.rect(224, 68, 32, 16, 0, cream); e.rect(220, 60, 40, 9, 2, rose); e.rect(230, 74, 6, 6, 0, sun); e.rect(242, 74, 6, 6, 0, sprout);
        tree(e, 180, 66, 1.0f); tree(e, 196, 58, 1.1f); tree(e, 60, 84, 0.9f); tree(e, 256, 122, 0.9f);
        girl(e, 150, 112, 0.6f);
        break;
    }
    case 2: {
        e.rect(0, 0, 320, 190, 0, hex("#17355A"));
        e.oval(112, 96, 100, 70, lawn); e.oval(204, 92, 104, 68, lawn); e.oval(160, 132, 96, 40, lawn);
        e.oval(256, 68, 44, 36, hex("#E3C98A")); e.oval(72, 134, 38, 28, hex("#3F7A4A"));
        const float peaks[][3] = {{96, 78, 0.8f}, {120, 70, 1.0f}, {146, 62, 1.3f}, {172, 72, 1.0f}};
        for (const auto& m : peaks) {
            e.tri(m[0] - 16 * m[2], m[1] + 14, m[0] + 16 * m[2], m[1] + 14, m[0], m[1] - 18 * m[2], hex("#7C8798"));
            e.tri(m[0] - 5 * m[2], m[1] - 7 * m[2], m[0] + 5 * m[2], m[1] - 7 * m[2], m[0], m[1] - 18 * m[2], hex("#EDF2F6"));
        }
        const float woods[][2] = {{52, 122}, {66, 130}, {78, 120}, {60, 142}, {88, 138}};
        for (const auto& w : woods) tree(e, w[0], w[1], 0.7f);
        const float route[][2] = {{48, 96}, {90, 106}, {132, 100}, {166, 118}, {206, 122}, {240, 100}, {270, 84}};
        for (int k = 0; k + 1 < 7; ++k) e.dashes(route[k][0], route[k][1], route[k + 1][0], route[k + 1][1], 2.5f, sun);
        e.rect(194, 112, 24, 18, 0, stone); e.rect(190, 104, 8, 26, 0, hex("#8797A3")); e.rect(214, 104, 8, 26, 0, hex("#8797A3"));
        e.tri(190, 104, 198, 104, 194, 96, roof); e.tri(214, 104, 222, 104, 218, 96, roof);
        const float towns[][2] = {{48, 96}, {132, 100}, {270, 84}, {238, 56}, {166, 142}};
        for (const auto& t : towns) e.circle(t[0], t[1], 6.5f, cream), e.circle(t[0], t[1], 4.5f, roof);
        e.circle(290, 162, 14, hex("#0F2238")); e.tri(286, 162, 294, 162, 290, 150, sun); e.tri(286, 162, 294, 162, 290, 174, stone);
        break;
    }
    default: {
        e.rect(0, 0, 320, 190, 0, hex("#1A1030"));
        stars(painter, width, height * 1.8f, time, hex("#B4C2CC"), 30);
        const float isles[][3] = {{70, 122, 56}, {178, 72, 44}, {262, 130, 46}};
        e.line(70, 100, 178, 52, 1.4f, rose, 0.45f); e.line(178, 52, 262, 108, 1.4f, rose, 0.45f); e.line(70, 100, 262, 108, 1.4f, rose, 0.3f);
        static const char* crowd[] = {"#7FC7DE", "#E8C36A", "#B79CF0", "#EDF2F6", "#E58A8A", "#7FD1A2"};
        for (int k = 0; k < 3; ++k) {
            const float x = isles[k][0], y = isles[k][1], w = isles[k][2];
            e.tri(x - w, y, x + w, y, x, y + w * 0.9f, hex("#4A3550"));
            e.oval(x, y, w, w * 0.28f, lawn);
            house(e, x - w * 0.36f, y - 2, 0.5f); tree(e, x + w * 0.42f, y - 2, 0.7f);
            e.rect(x - 3, y - 34, 6, 32, 0, stone);
            // (the beacon calls: a ring widens and fades)
            const float beat = std::fmod(time * 0.6f + k * 0.33f, 1.0f);
            e.circle(x, y - 38, 6 + beat * 12, rose, 0.35f * (1.0f - beat));
            e.circle(x, y - 38, 5, rose);
            for (int j = 0; j < 7; ++j) e.circle(x - w * 0.7f + j * w * 0.22f, y + (j % 2 ? 5.0f : 0.0f), 3, hex(crowd[(j + k) % 6]));
        }
        keep_moving(g_content);
    }
    }
    Rdraw_pop_clip_rect(painter);
}

// The same farm from each side a game can be seen from.
void paint_view(RPainter* painter, float width, float height, int view) {
    using namespace farm;
    Rdraw_push_clip_rect(painter, 0, 0, width, height);
    const auto e = easel(painter, width, height, 160, 100);
    switch (view) {
    case 0:
        dusk_sky(e, 160, 100, 70);
        e.circle(126, 30, 12, sun);
        house(e, 40, 72, 0.7f); plot(e, 70, 80, 34); girl(e, 130, 90, 0.8f);
        break;
    case 1:
        e.rect(0, 0, 160, 100, 0, meadow);
        e.rect(0, 55, 160, 10, 0, path);
        e.rect(18, 12, 40, 34, 2, roof); e.line(18, 29, 58, 29, 2, hex("#A84A38"));
        for (const float x : {80.0f, 112.0f}) for (const float y : {14.0f, 30.0f}) { e.rect(x, y, 26, 10, 3, soil); e.circle(x + 7, y + 5, 3, sprout); e.circle(x + 18, y + 5, 3, sprout); }
        e.circle(96, 76, 9, hair); e.circle(96, 78, 5, skin);
        e.circle(138, 84, 10, leaf); e.circle(30, 82, 9, leaf);
        break;
    case 2: {
        e.rect(0, 0, 160, 100, 0, hex("#20405E"));
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) {
            const float x = 80.0f + (c - r) * 24.0f, y = 34.0f + (c + r) * 12.0f;
            e.quad(x, y - 12, x + 24, y, x, y + 12, x - 24, y, ((r == 1 || r == 2) && c == 1) ? soil : ((r + c) % 2 ? lawn : meadow));
        }
        e.quad(80, 22, 104, 34, 104, 52, 80, 40, hex("#D9CDB6")); e.quad(80, 22, 56, 34, 56, 52, 80, 40, cream);
        e.quad(80, 8, 108, 32, 80, 24, 52, 32, roof);
        girl(e, 112, 76, 0.65f);
        break;
    }
    case 3:
        e.rect(0, 0, 160, 100, 0, dusk);
        e.circle(110, 28, 12, sun);
        e.rect(0, 46, 160, 10, 0, hills);
        e.quad(60, 52, 100, 52, 160, 100, 0, 100, grass);
        e.quad(68, 56, 78, 56, 64, 100, 40, 100, soil); e.quad(84, 56, 94, 56, 122, 100, 96, 100, soil);
        house(e, 80, 56, 0.45f);
        e.oval(134, 92, 12, 16, skin); e.rect(134, 60, 5, 26, 2, wood);
        break;
    case 4: {
        e.rect(0, 0, 160, 100, 0, hex("#20405E"));
        const float xs[] = {34, 80, 126}, lift[] = {6, 0, 6};
        for (int k = 0; k < 3; ++k) {
            const float x = xs[k], y = 22 + lift[k];
            e.rect(x - 19, y, 38, 56, 5, cream); e.rect(x - 15, y + 4, 30, 30, 3, hex("#DCE7EE"));
            if (k == 0) e.oval(x, y + 19, 4, 11, sprout);
            else if (k == 1) { e.circle(x - 5, y + 16, 6, rose); e.circle(x + 5, y + 16, 6, rose); e.tri(x - 11, y + 18, x + 11, y + 18, x, y + 30, rose); }
            else e.circle(x, y + 19, 9, hex("#E8C36A"));
            e.rect(x - 12, y + 40, 24, 3, 1.5f, hex("#8797A3")); e.rect(x - 12, y + 47, 16, 3, 1.5f, stone);
        }
        break;
    }
    default:
        e.rect(0, 0, 160, 100, 0, dusk); e.rect(0, 52, 160, 48, 0, grass);
        girl(e, 52, 104, 2.1f, true);
        e.rect(8, 70, 144, 24, 6, hex("#0C1422"), 0.92f);
        e.rect(16, 77, 36, 3, 1.5f, rose); e.rect(16, 85, 96, 3, 1.5f, hex("#EDF2F6"));
    }
    Rdraw_pop_clip_rect(painter);
}

// The game so far, at the scope step: where it is seen from is known, the things in it are not, so
// they are outlines. A point of view other than the side shows its own picture, held back.
void paint_so_far(RPainter* painter, float width, float height, int view) {
    using namespace farm;
    if (view > 0) {
        paint_view(painter, width, height, view);
        Rdraw_rect(painter, 0, 0, width, height, 0, night[0], night[1], night[2], 0.62f);
        return;
    }
    Rdraw_push_clip_rect(painter, 0, 0, width, height);
    const auto e = easel(painter, width, height, 280, 170);
    const auto line = hex("#B4C2CC");
    e.rect(0, 0, 280, 170, 0, night);
    e.tri(0, 118, 70, 86, 150, 118, night2); e.tri(110, 118, 200, 82, 280, 104, night2); e.tri(110, 118, 280, 104, 280, 118, night2);
    e.rect(0, 118, 280, 52, 0, field);
    e.frame(40, 126, 40, 16, 4, line, 0.8f); e.frame(92, 126, 40, 16, 4, line, 0.8f);
    e.dashes(206, 118, 206, 86, 1.5f, line); e.dashes(206, 86, 232, 66, 1.5f, line); e.dashes(232, 66, 258, 86, 1.5f, line); e.dashes(258, 86, 258, 118, 1.5f, line);
    e.frame(159, 79, 18, 18, 9, line, 0.8f);
    e.dashes(160, 118, 163, 98, 1.5f, line); e.dashes(163, 98, 173, 98, 1.5f, line); e.dashes(173, 98, 176, 118, 1.5f, line);
    Rdraw_pop_clip_rect(painter);
}

constexpr RColorRole kTints[] = {R_COLOR_ACCENT, R_COLOR_SUCCESS, R_COLOR_WARNING, R_COLOR_DANGER};
} // namespace

void paint_game_scene(RPainter* painter, float width, float height, int genre, Rid content) {
    g_content = content;
    paint_scene(painter, width, height, genre, theme_ink(kTints[genre % 4]));
    keep_moving(content);
}

// ---- What I understand ----------------------------------------------------------------------------
// While the sentence is typed on the game's door, what Stellar reads of it builds itself: a chip for
// each thing understood (its dimension, its value, the words it came from in the tooltip), the new
// ones arriving with a small pop, the rules that fired in a line, and what is still open as questions.

void App::show_understanding(const std::string& words) {
    if (!Rwidget_is_valid(begin_understood_)) return;
    const bool game = nebula_chosen();
    const auto profile = studio_understand(words);
    const std::string summary = game && words.find_first_not_of(" \t\n") != std::string::npos ? profile.summary() + "|" + std::to_string(profile.scope) + "|" + std::to_string(profile.open.size()) : std::string();
    if (summary == understood_shown_) return;
    understood_shown_ = profile.genre >= 0 || profile.theme.known() || profile.tone.known() || !profile.like.empty() ? summary : std::string();
    const auto box_ = begin_understood_;
    while (Rwidget_get_child_count(box_) > 0) Rwidget_destroy(Rwidget_get_child(box_, 0));
    Rwidget_set_visibility(box_, game && !understood_shown_.empty() ? R_VISIBLE : R_COLLAPSED);
    if (understood_shown_.empty()) { understood_keys_.clear(); return; }
    const auto head = box(box_, false, 10.0f);
    const auto sign = Rwidget_add_child(head, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(sign, 15.0f, 15.0f);
    Rimage_set_texture(sign, icon_texture("compass"));
    Rimage_set_tint_role(sign, R_COLOR_ACCENT, 1.0f);
    Rslot_set_valign(sign, R_VALIGN_CENTER);
    Rwidget_set_color_role(label(head, "What I understand", nullptr, 13.0f), R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    const char* sure = profile.confidence >= 0.75 ? "sure" : profile.confidence >= 0.5 ? "likely" : profile.genre >= 0 ? "a first guess" : "still listening";
    label(head, sure, "muted", 12.0f);
    const auto chips = Rwidget_add_child(box_, Rwidget_create(R_WIDGET_WRAP_BOX));
    Rpanel_set_spacing(chips, 6.0f);
    std::set<std::string> keys;
    const auto chip = [&](const char* dimension, const std::string& value, const std::vector<std::string>& because, bool strong) {
        if (value.empty()) return;
        const std::string key = std::string(dimension) + ":" + value;
        keys.insert(key);
        const auto frame = Rwidget_add_child(chips, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_padding(frame, 10, 5, 11, 5);
        Rborder_set_corner_radius(frame, 10, 10, 10, 10);
        Rwidget_set_color_role(frame, R_COLOR_PANEL, strong ? R_COLOR_ACCENT : R_COLOR_CONTROL, strong ? 0.16f : 0.7f);
        if (strong) Rborder_set_outline_role(frame, 1, R_COLOR_ACCENT, 0.45f);
        std::string from;
        for (const auto& word : because) if (from.size() < 60) from += (from.empty() ? "“" : "”, “") + word;
        if (!from.empty()) from += "”";
        Rwidget_set_tooltip(frame, from.empty() ? dimension : (std::string("From ") + from).c_str());
        Rwidget_set_accessible_name(frame, (std::string(dimension) + ": " + value + (from.empty() ? "" : ", from " + from)).c_str());
        const auto row = box(frame, false, 6.0f);
        label(row, dimension, "muted", 12.0f);
        label(row, value, nullptr, 13.0f);
        // (what was not there before arrives with a pop; the rest stays still)
        if (!understood_keys_.count(key) && !Raccessibility_get_reduce_motion()) Rwidget_set_transition(frame, R_TRANSITION_POP, 0.0f);
    };
    if (!profile.like.empty()) chip("Like", profile.like, {profile.reference}, false);
    if (profile.subgenre.known()) chip("Game", profile.subgenre.name, profile.subgenre.because.empty() ? profile.genre_pick.because : profile.subgenre.because, true);
    if (profile.genre_pick.known()) chip(profile.subgenre.known() ? "Genre" : "Game", profile.genre_pick.name, profile.genre_pick.because, !profile.subgenre.known());
    if (profile.scope >= 0) chip("Scope", studio_scopes()[static_cast<size_t>(profile.scope)].name, {}, false);
    if (profile.verb >= 0 && profile.genre >= 0) chip("Verb", studio_verbs()[static_cast<size_t>(profile.verb)].name, {}, false);
    chip("World", profile.theme.name, profile.theme.because, false);
    chip("Feeling", profile.tone.name, profile.tone.because, false);
    chip("Seen", profile.perspective.name, profile.perspective.because, false);
    chip("Players", profile.players.name, profile.players.because, false);
    chip("Plays on", profile.platform.name, profile.platform.because, false);
    chip("For", profile.audience.name, profile.audience.because, false);
    for (size_t k = 0; k < profile.mechanics.size() && k < 3; ++k) chip("Mechanic", profile.mechanics[k].name, profile.mechanics[k].because, false);
    understood_keys_ = keys;
    for (const auto& why : profile.rules) {
        const auto line = label(box_, "↳ " + why, "muted", 12.0f, true);
        Rwidget_set_color_role(line, R_COLOR_TEXT, R_COLOR_ACCENT, 0.85f);
    }
    if (!profile.open.empty()) {
        std::string open;
        for (size_t k = 0; k < profile.open.size() && k < 3; ++k) open += (open.empty() ? "" : " · ") + profile.open[k];
        label(box_, "Still open: " + open + " The next step asks, or say it in the sentence.", "muted", 12.0f, true);
    }
}

namespace {
bool plain_has(const std::string& text, const char* word) {
    std::string lowered = text;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lowered.find(word) != std::string::npos;
}
} // namespace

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
    // The sentence is read first: its genre, verb, scope and the crew member it needs come chosen.
    if (made.read_of != made.idea) {
        made.read_of = made.idea;
        made.read = studio_read(made.idea);
        const auto profile = studio_understand(made.idea);
        auto& studio = made.studio;
        studio.understood = profile.summary();
        // How it should feel, and for whom, set the dials' start.
        const auto& tone = profile.tone.id;
        studio.feeling = tone == "cozy" ? 0.1f : tone == "romantic" ? 0.2f : tone == "comedic" ? 0.35f : tone == "tense" || tone == "dark" || tone == "competitive" ? 0.75f : tone == "epic" || tone == "dramatic" ? 0.6f : 0.4f;
        studio.difficulty = profile.audience.id == "kids" || tone == "cozy" ? 0.15f : tone == "tense" || profile.subgenre.id == "soulslike" || profile.subgenre.id == "precision-platformer" ? 0.8f : 0.45f;
        if (profile.perspective.id == "side" && plain_has(made.idea, "pixel")) studio.look = 0;
        // A game named as a reference says the look its kind is known by ("like Golden Sun" is pixel art, not vectors).
        if (profile.look >= 0) studio.look = profile.look;
        // What the sentence said of who plays, where and from which side comes chosen; the rest is asked in Scope.
        {
            const auto& questions = studio_open_questions();
            const std::string* said[] = {&profile.players.id, &profile.platform.id, &profile.perspective.id};
            int* into[] = {&studio.players, &studio.platform, &studio.view};
            for (size_t q = 0; q < std::size(into); ++q) {   // (what it is written in is the person's to say)
                *into[q] = -1;
                for (size_t k = 0; k < questions[q].answers.size(); ++k) if (*said[q] == questions[q].answers[k].first) *into[q] = static_cast<int>(k);
            }
            if (profile.players.id == "mmo") studio.players = 2;
            if (profile.perspective.id == "third") studio.view = 3;
        }
        const auto& genres = studio_genres();
        studio.genre = made.read.genre >= 0 ? made.read.genre : 7;
        studio.verb = made.read.verb >= 0 ? made.read.verb : genres[static_cast<size_t>(studio.genre)].verbs.front();
        studio.own_verb.clear();
        studio.scope = made.read.scope >= 0 ? made.read.scope : 1;
        studio.crew.clear();
        const std::string lead = genres[static_cast<size_t>(studio.genre)].lead_role;
        const auto& core = studio_core_crew();
        if (std::find(core.begin(), core.end(), lead) == core.end()) studio.crew.push_back(lead);
    }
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

// What the sentence said, over a step: the words that chose for the person, so they see why.
void App::render_game_read(Rid body, const std::string& said) {
    const auto& read = new_project_.read;
    if (read.genres.empty() && read.scope < 0) return;
    const auto row = box(body, false, 8.0f);
    const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(sign, 15.0f, 15.0f);
    Rimage_set_texture(sign, icon_texture("compass"));
    Rimage_set_tint_role(sign, R_COLOR_ACCENT, 1.0f);
    Rslot_set_valign(sign, R_VALIGN_CENTER);
    const auto words = label(row, "From your words" + (read.why.empty() ? std::string() : ", “" + read.why + "”") + ": " + said, nullptr, 13.0f, true);
    Rwidget_set_color_role(words, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    Rslot_set_fill(words, 1.0f);
}

// ---- 2 · Scope ------------------------------------------------------------------------------------
// A jam and an online world are not the same work made bigger: the scope decides the studio (a crew
// or departments), the plan (milestones or phases with gates) and how content is made.

void App::render_game_scope(Rid body) {
    auto& made = new_project_;
    const auto& scopes = studio_scopes();
    const auto& questions = studio_open_questions();
    const auto columns = box(body, false, 24.0f);
    const auto left = box(columns, true, 14.0f);
    Rslot_set_fill(left, 1.0f);
    const auto head = box(left, false, 14.0f);
    Rlabel_set_font(label(head, "How big is it?", "title display", 26.0f), display_font());
    label(head, "It decides the crew, the plan and the engine. You can grow it later.", "muted", 14.0f);
    if (made.read.scope >= 0) render_game_read(left, std::string(scopes[static_cast<size_t>(made.read.scope)].name) + " fits it best");
    // A picture in a tile: what is drawn is chosen by the number kept in the widget.
    const auto picture = [this](Rid parent, float height, size_t at, RPaintCallback paint) {
        const auto art = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(art, -1.0f, height);
        Rslot_set_halign(art, R_HALIGN_FILL);
        Rwidget_set_hit_testable(art, R_FALSE);
        Rwidget_set_accessible_hidden(art, R_TRUE);
        Rwidget_set_user_handle(art, reinterpret_cast<void*>(at + 1));
        Rcustom_set_paint_callback(art, paint, this);
        return art;
    };
    const auto grid = Rwidget_add_child(left, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(grid, 4);
    Rpanel_set_spacing(grid, 12.0f);
    for (size_t i = 0; i < scopes.size(); ++i) {
        const auto& scope = scopes[i];
        const bool chosen = made.studio.scope == static_cast<int>(i);
        const auto pick = [this, i] { new_project_.studio.scope = static_cast<int>(i); render_captain(); };
        const auto tile = captain_button("", chosen ? controls::Button::Secondary : controls::Button::Quiet, pick);
        Rwidget_add_child(grid, tile);
        if (chosen) Rwidget_set_class(tile, "row-chosen");
        Rwidget_set_metric(tile, R_METRIC_CORNER_RADIUS, 12.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_X, 8.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_Y, 8.0f);
        Rwidget_set_size(tile, -1.0f, 250.0f);
        Rslot_set_halign(tile, R_HALIGN_FILL);
        Rwidget_set_accessible_name(tile, (std::string(scope.name) + ", " + scope.sub + ". " + scope.team + ", " + scope.plan).c_str());
        Rwidget_set_accessible_role(tile, R_ROLE_RADIO_BUTTON);
        Rwidget_set_accessible_checked(tile, chosen ? 1 : 0);
        const auto inner = box(tile, true, 7.0f);
        Rwidget_set_hit_testable(inner, R_FALSE);
        Rslot_set_halign(inner, R_HALIGN_FILL);
        Rslot_set_valign(inner, R_VALIGN_TOP);
        picture(inner, 96.0f, i, [](Rid widget, RPainter* painter, float width, float height, void*) {
            paint_scope(painter, width, height, static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget))) - 1);
        });
        const auto words = box(inner, true, 6.0f);
        Rslot_set_padding(words, 6, 2, 6, 0);
        const auto top = box(words, false, 8.0f);
        const auto name = label(top, scope.name, nullptr, 19.0f);
        Rlabel_set_font(name, display_font());
        Rslot_set_fill(name, 1.0f);
        if (made.read.scope == static_cast<int>(i)) Rwidget_set_color_role(label(top, "Fits your idea", nullptr, 12.0f), R_COLOR_TEXT, kTints[i % 4], 1.0f);
        label(words, scope.sub, "muted", 12.0f, true);
        label(words, scope.content, nullptr, 13.0f, true);   // (the crew, the plan and the engine are in the panel beside)
        Rwidget_set_color_role(label(words, scope.adds, nullptr, 12.0f, true), R_COLOR_TEXT, kTints[i % 4], 1.0f);
        captain_rows_.push_back({tile, pick, false});
    }
    // What the sentence left open is asked here; none is required. Who plays and where are a few words
    // each; how the world is seen is six pictures, since that is a thing to look at.
    {
        int* into[] = {&made.studio.players, &made.studio.platform, &made.studio.view, &made.studio.engine};
        const auto asks = card(left, 14.0f);
        Rslot_set_halign(asks, R_HALIGN_FILL);
        const auto rows = box(asks, true, 10.0f);
        for (size_t q = 0; q < questions.size(); ++q) {
            const bool drawn = q == 2;
            const auto row = box(rows, drawn, drawn ? 8.0f : 8.0f);
            const auto ask = label(row, questions[q].ask, nullptr, 14.0f);
            if (!drawn) Rwidget_set_min_size(ask, 230.0f, -1.0f);
            Rid answers = R_INVALID_ID;
            if (drawn) {
                answers = Rwidget_add_child(row, Rwidget_create(R_WIDGET_UNIFORM_GRID));
                Runiform_grid_set_columns(answers, static_cast<int>(questions[q].answers.size()));
                Rpanel_set_spacing(answers, 8.0f);
                Rslot_set_halign(answers, R_HALIGN_FILL);
            } else {
                answers = Rwidget_add_child(row, Rwidget_create(R_WIDGET_WRAP_BOX));
                Rpanel_set_spacing(answers, 6.0f);
                Rslot_set_fill(answers, 1.0f);
            }
            Rwidget_set_accessible_name(answers, questions[q].ask);
            for (size_t k = 0; k < questions[q].answers.size(); ++k) {
                const bool chosen = *into[q] == static_cast<int>(k);
                const auto pick = [this, q, k] {
                    auto& studio = new_project_.studio;
                    int* value[] = {&studio.players, &studio.platform, &studio.view, &studio.engine};
                    *value[q] = *value[q] == static_cast<int>(k) ? -1 : static_cast<int>(k);
                    render_captain();
                };
                const auto chip = captain_button(drawn ? "" : questions[q].answers[k].second, chosen ? controls::Button::Secondary : controls::Button::Quiet, pick);
                Rwidget_add_child(answers, chip);
                if (chosen) Rwidget_set_class(chip, "row-chosen");
                Rwidget_set_accessible_role(chip, R_ROLE_RADIO_BUTTON);
                Rwidget_set_accessible_checked(chip, chosen ? 1 : 0);
                if (!drawn) {
                    Rwidget_set_size(chip, -1.0f, 30.0f);
                    Rwidget_set_metric(chip, R_METRIC_CORNER_RADIUS, 15.0f);
                    continue;
                }
                Rwidget_set_accessible_name(chip, questions[q].answers[k].second);
                Rwidget_set_metric(chip, R_METRIC_CORNER_RADIUS, 10.0f);
                Rwidget_set_metric(chip, R_METRIC_PADDING_X, 6.0f);
                Rwidget_set_metric(chip, R_METRIC_PADDING_Y, 6.0f);
                Rwidget_set_size(chip, -1.0f, 104.0f);
                Rslot_set_halign(chip, R_HALIGN_FILL);
                const auto inner = box(chip, true, 5.0f);
                Rwidget_set_hit_testable(inner, R_FALSE);
                Rslot_set_halign(inner, R_HALIGN_FILL);
                Rslot_set_valign(inner, R_VALIGN_TOP);
                picture(inner, 56.0f, k, [](Rid widget, RPainter* painter, float width, float height, void*) {
                    paint_view(painter, width, height, static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget))) - 1);
                });
                const auto name = label(inner, questions[q].answers[k].second, chosen ? nullptr : "muted", 12.0f, true);
                Rlabel_set_text_align(name, R_TEXT_ALIGN_CENTER);
                Rslot_set_halign(name, R_HALIGN_FILL);
            }
        }
    }
    if (made.studio.scope >= kStudioScopeRpg) {
        const auto note = card(left, 14.0f);
        Rslot_set_halign(note, R_HALIGN_FILL);
        label(note, "A large game proves itself in a vertical slice first: one zone, one quest line, combat and a boss, fun in twenty minutes. The plan starts in pre-production, with the content schema the studio fills and Stellar checks.", "muted", 13.0f, true);
    }

    // Your game so far: what the answers on this page add up to, with a picture that waits for the rest.
    const size_t at = static_cast<size_t>(std::clamp(made.studio.scope, 0, static_cast<int>(scopes.size()) - 1));
    const auto& scope = scopes[at];
    const auto side = card(columns, 18.0f);
    Rwidget_set_size(side, 290.0f, -1.0f);
    Rslot_set_valign(side, R_VALIGN_TOP);
    const auto inner = box(side, true, 12.0f);
    label(inner, "Your game so far", "muted", 12.0f);
    picture(inner, 154.0f, static_cast<size_t>(std::max(0, made.studio.view)), [](Rid widget, RPainter* painter, float width, float height, void*) {
        paint_so_far(painter, width, height, static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget))) - 1);
    });
    label(inner, "Outlines until the genre and the verb are chosen", "muted", 12.0f, true);
    std::string title = scope.name;
    const int said[] = {made.studio.players, made.studio.view};
    const size_t which[] = {0, 2};
    for (int k = 0; k < 2; ++k) {
        if (said[k] < 0 || said[k] >= static_cast<int>(questions[which[k]].answers.size())) continue;
        std::string words = questions[which[k]].answers[static_cast<size_t>(said[k])].second;
        words[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(words[0])));
        title += ", " + words;
    }
    Rlabel_set_font(label(inner, title, nullptr, 20.0f, true), display_font());
    static const char* about[] = {
        "One mechanic, proven in a weekend. The fastest way to find out whether the idea is fun.",
        "A whole small game you can finish: big enough to change over days of play, small enough for one crew to hold all of it.",
        "A world with quests, items and a story. It starts as one zone that is fun in twenty minutes.",
        "A world that keeps running: servers, seasons and other players. The longest road of the four."};
    label(inner, about[at % 4], "muted", 13.0f, true);
    static const int work[] = {1, 2, 4, 5}, art[] = {2, 3, 4, 5}, balance[] = {1, 3, 4, 5};
    const auto meter = [&](const char* name, int value, RColorRole tint) {
        const auto block = box(inner, true, 5.0f);
        const auto row = box(block, false, 6.0f);
        Rslot_set_fill(label(row, name, "muted", 12.0f), 1.0f);
        label(row, std::to_string(value) + "/5", "muted", 12.0f);
        const auto cells = box(block, false, 4.0f);
        Rslot_set_halign(cells, R_HALIGN_FILL);
        for (int k = 0; k < 5; ++k) {
            const auto cell = Rwidget_add_child(cells, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_size(cell, -1.0f, 4.0f);
            Rslot_set_fill(cell, 1.0f);
            Rborder_set_corner_radius(cell, 2, 2, 2, 2);
            Rwidget_set_color_role(cell, R_COLOR_PANEL, k < value ? tint : R_COLOR_BORDER, 1.0f);
        }
        Rwidget_set_accessible_name(block, (std::string(name) + ": " + std::to_string(value) + " of 5").c_str());
    };
    meter("Work to make it", work[at % 4], R_COLOR_SUCCESS);
    meter("Art to make", art[at % 4], R_COLOR_ACCENT);
    meter("Things to balance", balance[at % 4], R_COLOR_WARNING);
    Rwidget_set_accessible_hidden(Rwidget_add_child(inner, Rwidget_create(R_WIDGET_SEPARATOR)), R_TRUE);
    for (const auto& [name, value] : {std::pair{"Crew", scope.team}, {"Plan", scope.plan}, {"Engine", studio_in_blood(made.studio) ? "Blood, in the browser" : scope.engine}, {"Systems", scope.systems}}) {
        const auto row = box(inner, false, 8.0f);
        Rslot_set_valign(label(row, name, "muted", 13.0f), R_VALIGN_TOP);
        const auto told = label(row, value, nullptr, 13.0f, true);
        Rslot_set_fill(told, 1.0f);
        Rlabel_set_text_align(told, R_TEXT_ALIGN_RIGHT);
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
    if (!made.read.genres.empty()) render_game_read(left, std::string(genres[static_cast<size_t>(made.read.genres.front())].name) +
                                                          (made.read.genres.size() > 1 ? ", or " + std::string(genres[static_cast<size_t>(made.read.genres[1])].name) : std::string()));
    const auto grid = Rwidget_add_child(left, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(grid, 4);
    Rpanel_set_spacing(grid, 10.0f);
    for (const int order : studio_genre_order(made.read)) {
        const size_t i = static_cast<size_t>(order);
        const bool chosen = made.studio.genre == static_cast<int>(i);
        const bool fits = std::find(made.read.genres.begin(), made.read.genres.end(), order) != made.read.genres.end();
        const auto pick = [this, i] {
            auto& studio = new_project_.studio;
            if (studio.genre != static_cast<int>(i)) studio.verb = studio_genres()[i].verbs.front(), studio.own_verb.clear();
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
        {
            const auto title = box(inner, false, 8.0f);
            Rslot_set_padding(title, 4, 2, 4, 0);
            const auto name = label(title, genres[i].name, nullptr, 15.0f);
            Rlabel_set_ellipsis(name, R_TRUE);
            Rslot_set_fill(name, 1.0f);
            if (fits) Rwidget_set_color_role(label(title, "For your idea", nullptr, 12.0f), R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
        }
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
        label(head, std::to_string(value) + "/5", "muted", 12.0f);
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
    std::string verbs;
    for (const int v : genre.verbs) verbs += (verbs.empty() ? "" : ", ") + std::string(studio_verbs()[static_cast<size_t>(v)].name);
    fact("Its verbs", verbs);
    fact("Leads the crew", genre.lead);
    label(inner, studio_in_blood(new_project_.studio) ? "Blood, in the browser" : genre.engine, "muted", 12.0f, true);
}

// ---- 3 · Core verb --------------------------------------------------------------------------------

void App::render_game_verb(Rid body) {
    auto& made = new_project_;
    const auto& verbs = studio_verbs();
    const auto head = box(body, false, 14.0f);
    Rlabel_set_font(label(head, "The core verb", "title display", 26.0f), display_font());
    label(head, "What the player does most. Everything else serves it.", "muted", 14.0f);
    // The genre's own verbs first, marked; the rest after them.
    const auto& genre = studio_genres()[static_cast<size_t>(std::clamp(made.studio.genre, 0, static_cast<int>(studio_genres().size()) - 1))];
    std::vector<int> order(genre.verbs.begin(), genre.verbs.end());
    for (int v = 0; v < static_cast<int>(verbs.size()); ++v) if (std::find(order.begin(), order.end(), v) == order.end()) order.push_back(v);
    render_game_read(body, std::string(verbs[static_cast<size_t>(made.studio.verb)].name) + ", for " + genre.name);
    const auto grid = Rwidget_add_child(body, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(grid, 5);
    Rpanel_set_spacing(grid, 10.0f);
    for (const int index : order) {
        const size_t i = static_cast<size_t>(index);
        const bool fits = std::find(genre.verbs.begin(), genre.verbs.end(), index) != genre.verbs.end();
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
        {
            const auto title = box(inner, false, 8.0f);
            const auto name = label(title, verbs[i].name, nullptr, 17.0f);
            Rlabel_set_font(name, display_font());
            Rslot_set_fill(name, 1.0f);
            if (fits) Rwidget_set_color_role(label(title, "Fits", nullptr, 12.0f), R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
        }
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
                if (k == 0) label(row, "lead", "muted", 12.0f);
            }
            ++tint;
        }
        const auto note = card(body, 14.0f);
        Rslot_set_halign(note, R_HALIGN_FILL);
        label(note, "Every department's missions run side by side; notes/production.md keeps the phases and their gates.", "muted", 13.0f, true);
        return;
    }
    const auto head = box(body, false, 14.0f);
    Rlabel_set_font(label(head, "Your crew", "title display", 26.0f), display_font());
    label(head, "Five come to every game. Add up to two more for this one.", "muted", 14.0f);
    const auto section = [&](const std::string& words) { Rslot_set_padding(label(body, words, "section", 12.0f), 0, 4, 0, 0); };
    // Every game has its artists as well as the three who always come (install_studio_artists).
    const auto always = [](const std::string& name) {
        const auto& core = studio_core_crew();
        return std::find(core.begin(), core.end(), name) != core.end() || name == "art-director" || name == "asset-smith";
    };
    // The roles this idea asks for: the one its genre is led by, and what its words say (a story, a world of systems, sound).
    std::vector<std::string> fits;
    {
        const auto& genres = studio_genres();
        const auto& genre = genres[static_cast<size_t>(std::clamp(new_project_.studio.genre, 0, static_cast<int>(genres.size()) - 1))];
        fits.push_back(genre.lead_role);
        if (genre.kind == 1) fits.push_back("narrative-designer");
        if (genre.kind == 2) fits.push_back("systems-designer");
        if (genre.kind == 0) fits.push_back("level-designer");
    }
    const auto member = [&](Rid grid, const StudioRole& role, int tint, int state) {   // 1 always, 2 added, 0 on call
        const std::string name = role.name;
        const auto toggle = [this, name, always] {
            auto& crew = new_project_.studio.crew;
            if (const auto found = std::find(crew.begin(), crew.end(), name); found != crew.end()) crew.erase(found);
            else if (std::count_if(crew.begin(), crew.end(), [&](const std::string& one) { return !always(one); }) < 2) crew.push_back(name);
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
        const bool fit = state == 0 && std::find(fits.begin(), fits.end(), name) != fits.end();
        const auto tag = label(row, state == 1 ? "Always" : state == 2 ? "Added" : fit ? "For your idea · Add" : "Add", state || fit ? nullptr : "muted", 12.0f);
        if (state || fit) Rwidget_set_color_role(tag, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    };
    std::erase_if(added, [&](const std::string& name) { return always(name); });
    section("In the crew · " + std::to_string(5 + added.size()) + " of 7");
    const auto in = Rwidget_add_child(body, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(in, 3);
    Rpanel_set_spacing(in, 10.0f);
    int tint = 0;
    for (const auto& name : studio_core_crew()) member(in, *studio_role(name), tint++, 1);
    for (const char* name : {"art-director", "asset-smith"}) if (const auto* role = studio_role(name)) member(in, *role, tint++, 1);
    for (const auto& name : added) if (const auto* role = studio_role(name)) member(in, *role, tint++, 2);
    section("On call");
    const auto call = Rwidget_add_child(body, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(call, 3);
    Rpanel_set_spacing(call, 10.0f);
    for (const auto& role : studio_crew()) {
        const std::string name = role.name;
        const auto& core = studio_core_crew();
        if (std::find(core.begin(), core.end(), name) != core.end() || always(name) || std::find(added.begin(), added.end(), name) != added.end()) continue;
        // (a small game's call list leaves out the roles a studio of departments needs)
        if (name == "producer" || name == "tools-engineer" || name == "network-engineer" || name == "backend-engineer" || name == "live-ops") continue;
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
            // Said as the play they make, for someone who has never tuned a game; the names stay in tuning.json.
            words = studio_feel_sentence(new_project_.studio);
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
    // (a jump's curve says nothing of a story or a city: only action games show it)
    if (studio_genres()[static_cast<size_t>(std::clamp(studio.genre, 0, static_cast<int>(studio_genres().size()) - 1))].kind != 0) Rwidget_set_visibility(game_curve_, R_COLLAPSED);
    Rslot_set_halign(game_curve_, R_HALIGN_FILL);
    Rwidget_set_accessible_name(game_curve_, "The jump this feel gives, against a plain arc");
    Rcustom_set_paint_callback(game_curve_, [](Rid, RPainter* painter, float width, float height, void* user) {
        paint_curve(painter, width, height, static_cast<App*>(user)->new_project_.studio);
    }, this);
    game_numbers_ = label(right, "", nullptr, 14.0f, true);
    refresh();
    label(right, "These become the first numbers of the feel dial, in tuning.json, and the palette the first style lock. You turn them later while you play.", "muted", 13.0f, true);
}

} // namespace stellar
