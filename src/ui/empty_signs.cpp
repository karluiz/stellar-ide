#include "empty_signs.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace stellar {
namespace {

constexpr float kPi = 3.14159265f;

struct Ink {
    float r, g, b, a;
};

struct Pen {
    RPainter* painter;
    float s;  // scale: signs are drawn on a 72-unit square
    float ox, oy;
    float x(float v) const { return ox + v * s; }
    float y(float v) const { return oy + v * s; }

    void line(float x0, float y0, float x1, float y1, float w, Ink c) const {
        Rdraw_line(painter, x(x0), y(y0), x(x1), y(y1), w * 1.2f * s, c.r, c.g, c.b, c.a);
    }
    void dot(float cx, float cy, float radius, Ink c) const {
        Rdraw_circle(painter, x(cx), y(cy), radius * s, c.r, c.g, c.b, c.a);
    }
    // An ellipse (or an arc of it), turned by `tilt` radians; `dash` leaves every other segment out.
    void ellipse(float cx, float cy, float rx, float ry, float tilt, float w, Ink c,
                 float from = 0.0f, float to = 2.0f * kPi, bool dash = false) const {
        const int steps = 72;
        const float ct = std::cos(tilt), st = std::sin(tilt);
        auto at = [&](float t, float& px, float& py) {
            const float ex = rx * std::cos(t), ey = ry * std::sin(t);
            px = cx + ex * ct - ey * st;
            py = cy + ex * st + ey * ct;
        };
        float px, py;
        at(from, px, py);
        for (int i = 1; i <= steps; ++i) {
            const float t = from + (to - from) * static_cast<float>(i) / steps;
            float nx, ny;
            at(t, nx, ny);
            if (!dash || (i / 3) % 2 == 0) line(px, py, nx, ny, w, c);
            px = nx;
            py = ny;
        }
    }
    // A four-point star: two thin crossed diamonds and a bright core.
    void star(float cx, float cy, float radius, Ink c) const {
        const float k = radius * 0.22f;
        Rdraw_triangle(painter, x(cx), y(cy - radius), x(cx + k), y(cy), x(cx - k), y(cy), c.r, c.g, c.b, c.a);
        Rdraw_triangle(painter, x(cx), y(cy + radius), x(cx + k), y(cy), x(cx - k), y(cy), c.r, c.g, c.b, c.a);
        Rdraw_triangle(painter, x(cx - radius), y(cy), x(cx), y(cy - k), x(cx), y(cy + k), c.r, c.g, c.b, c.a);
        Rdraw_triangle(painter, x(cx + radius), y(cy), x(cx), y(cy - k), x(cx), y(cy + k), c.r, c.g, c.b, c.a);
        dot(cx, cy, k * 1.2f, c);
    }
};

Ink with_alpha(Ink c, float a) { return {c.r, c.g, c.b, c.a * a}; }

} // namespace

void paint_empty_sign(const char* kind, Rid widget, RPainter* painter, float width, float height, float twinkle) {
    Ink accent{}, text{};
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent.r, &accent.g, &accent.b, &accent.a);
    Rwidget_get_color(widget, R_COLOR_TEXT_DISABLED, &text.r, &text.g, &text.b, &text.a);
    const float side = std::fmin(width, height);
    const Pen pen{painter, side / 72.0f, (width - side) * 0.5f, (height - side) * 0.5f};
    const Ink ring = with_alpha(text, 0.75f), faint = with_alpha(text, 0.4f);
    const auto is = [&](const char* name) { return std::strcmp(kind, name) == 0; };

    if (is("review")) {
        // A docking ring with a module easing into its open port.
        pen.ellipse(36, 36, 22, 22, 0, 1.6f, ring, 0.35f, 2.0f * kPi - 0.35f);
        pen.ellipse(36, 36, 15, 15, 0, 1.0f, faint);
        pen.line(52, 31, 60, 31, 1.4f, ring);
        pen.line(52, 41, 60, 41, 1.4f, ring);
        Rdraw_rect(painter, pen.x(58), pen.y(30), 9 * pen.s, 12 * pen.s, 2.5f * pen.s, accent.r, accent.g, accent.b, accent.a);
        pen.dot(36, 36, 3.2f, accent);
    } else if (is("knowledge") || is("proposal")) {
        // A constellation: stars joined by faint lines; one waits to be joined when proposals wait.
        const float stars[][2] = {{14, 46}, {26, 26}, {40, 34}, {52, 18}, {60, 42}, {38, 54}};
        const int links[][2] = {{0, 1}, {1, 2}, {2, 3}, {2, 5}, {5, 4}};
        for (const auto& link : links)
            pen.line(stars[link[0]][0], stars[link[0]][1], stars[link[1]][0], stars[link[1]][1], 1.0f, faint);
        for (int i = 0; i < 6; ++i) {
            const bool bright = i == 2;
            const float glow = 0.75f + 0.25f * std::sin(twinkle * 1.7f + static_cast<float>(i) * 1.3f);
            pen.star(stars[i][0], stars[i][1], bright ? 6.5f : 3.6f, bright ? accent : with_alpha(ring, glow));
        }
        if (is("proposal")) {
            pen.line(60, 42, 64, 60, 1.0f, with_alpha(accent, 0.6f));
            pen.ellipse(64, 60, 3.2f, 3.2f, 0, 1.2f, accent);
        }
    } else if (is("compare")) {
        // One star, two orbits: the same task flown twice.
        pen.ellipse(36, 36, 28, 11, -0.45f, 1.3f, ring);
        pen.ellipse(36, 36, 28, 11, 0.45f, 1.3f, ring);
        pen.star(36, 36, 7, accent);
        pen.dot(36 + 28 * std::cos(-0.45f), 36 + 28 * std::sin(-0.45f), 3.2f, ring);
        pen.dot(36 - 28 * std::cos(0.45f), 36 - 28 * std::sin(0.45f), 3.2f, accent);
    } else if (is("worktrees")) {
        // One trajectory splitting into three from a common point.
        Ink c = ring;
        Rdraw_curve(painter, pen.x(10), pen.y(56), pen.x(22), pen.y(56), pen.x(26), pen.y(40), pen.x(36), pen.y(36), 1.5f * pen.s, c.r, c.g, c.b, c.a);
        Rdraw_curve(painter, pen.x(36), pen.y(36), pen.x(46), pen.y(32), pen.x(52), pen.y(16), pen.x(62), pen.y(14), 1.3f * pen.s, c.r, c.g, c.b, c.a);
        Rdraw_curve(painter, pen.x(36), pen.y(36), pen.x(48), pen.y(36), pen.x(54), pen.y(36), pen.x(62), pen.y(36), 1.3f * pen.s, accent.r, accent.g, accent.b, accent.a);
        Rdraw_curve(painter, pen.x(36), pen.y(36), pen.x(46), pen.y(42), pen.x(52), pen.y(58), pen.x(62), pen.y(58), 1.3f * pen.s, c.r, c.g, c.b, c.a);
        pen.dot(10, 56, 2.6f, ring);
        pen.dot(36, 36, 3.4f, accent);
        pen.dot(62, 14, 2.6f, ring);
        pen.dot(62, 36, 3.0f, accent);
        pen.dot(62, 58, 2.6f, ring);
    } else if (is("mission")) {
        // A flight plan: three waypoints on a dashed leg.
        pen.line(12, 50, 36, 30, 1.3f, ring);
        pen.line(36, 30, 60, 46, 1.3f, faint);
        pen.ellipse(12, 50, 5, 5, 0, 1.4f, ring);
        pen.ellipse(36, 30, 7, 7, 0, 1.6f, accent);
        pen.dot(36, 30, 2.6f, accent);
        pen.ellipse(60, 46, 5, 5, 0, 1.4f, faint, 0, 2.0f * kPi, true);
    } else if (is("runs")) {
        // A launch arc leaving a pad.
        Rdraw_curve(painter, pen.x(14), pen.y(58), pen.x(20), pen.y(30), pen.x(40), pen.y(14), pen.x(62), pen.y(16), 1.4f * pen.s, ring.r, ring.g, ring.b, ring.a);
        pen.line(8, 60, 22, 60, 1.6f, ring);
        pen.star(62, 16, 5.5f, accent);
    } else if (is("remote")) {
        // A relay dish listening to a faraway star.
        pen.ellipse(28, 42, 16, 16, 0, 1.6f, ring, 0.6f, 0.6f + kPi);
        pen.line(28 + 16 * std::cos(0.6f), 42 + 16 * std::sin(0.6f), 28 - 16 * std::cos(0.6f), 42 - 16 * std::sin(0.6f), 1.2f, ring);
        pen.line(28, 42, 22, 60, 1.4f, ring);
        pen.line(16, 60, 30, 60, 1.4f, ring);
        pen.ellipse(28, 42, 24, 24, 0, 1.0f, faint, -1.25f, -0.55f);
        pen.ellipse(28, 42, 31, 31, 0, 1.0f, faint, -1.2f, -0.6f);
        pen.star(58, 14, 5.0f, accent);
    } else if (is("notes")) {
        // A comet whose tail writes a line.
        pen.line(10, 54, 50, 26, 1.2f, faint);
        pen.line(20, 54, 54, 30, 1.0f, with_alpha(faint, 0.7f));
        pen.line(10, 60, 46, 60, 1.4f, ring);
        pen.star(56, 22, 6.0f, accent);
    } else if (is("files")) {
        // A sheet in orbit.
        pen.ellipse(36, 38, 30, 10, -0.25f, 1.2f, faint);
        Rdraw_rect_outline(painter, pen.x(25), pen.y(16), 22 * pen.s, 30 * pen.s, 3 * pen.s, 1.5f * pen.s, ring.r, ring.g, ring.b, ring.a);
        pen.line(30, 26, 42, 26, 1.2f, faint);
        pen.line(30, 32, 42, 32, 1.2f, faint);
        pen.line(30, 38, 38, 38, 1.2f, faint);
        pen.dot(64, 31, 3.0f, accent);
    } else {
        // A quiet orbit: one moon riding a ring around a dim planet.
        pen.ellipse(36, 36, 26, 9, -0.3f, 1.2f, ring);
        pen.dot(36, 36, 9, with_alpha(text, 0.35f));
        pen.ellipse(36, 36, 9, 9, 0, 1.2f, ring);
        pen.dot(36 + 26 * std::cos(-0.3f), 36 + 26 * std::sin(-0.3f), 3.2f, accent);
    }
}

void paint_star_field(Rid widget, RPainter* painter, float width, float height) {
    Ink text{};
    Rwidget_get_color(widget, R_COLOR_TEXT_DISABLED, &text.r, &text.g, &text.b, &text.a);
    // One star per ~9,000 square units, placed by a fixed hash so the sky never shifts on resize.
    const int count = static_cast<int>(std::fmin(220.0f, width * height / 9000.0f));
    unsigned state = 2166136261u;
    auto next = [&] {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state % 100000) / 100000.0f;
    };
    for (int i = 0; i < count; ++i) {
        const float x = next() * width, y = next() * height;
        const float size = next(), alpha = 0.10f + 0.22f * next();
        Rdraw_circle(painter, x, y, 0.45f + size * 0.75f, text.r, text.g, text.b, text.a * alpha);
    }
}

void paint_knowledge_sky(Rid widget, RPainter* painter, float width, float height, int records) {
    if (records <= 0) return;
    Ink accent{}, text{};
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent.r, &accent.g, &accent.b, &accent.a);
    Rwidget_get_color(widget, R_COLOR_TEXT_DISABLED, &text.r, &text.g, &text.b, &text.a);
    const int count = std::min(records, 24);
    float xs[24], ys[24];
    for (int i = 0; i < count; ++i) {
        unsigned h = 2166136261u ^ static_cast<unsigned>(i * 2654435761u);
        h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
        // left to right as records grow, scattered up and down
        xs[i] = 8.0f + (width - 16.0f) * (static_cast<float>(i) + 0.15f + 0.7f * (h % 1000) / 1000.0f) / 24.0f * (24.0f / std::max(count, 6));
        ys[i] = 8.0f + (height - 16.0f) * static_cast<float>((h / 1000) % 1000) / 1000.0f;
    }
    for (int i = 1; i < count; ++i)
        Rdraw_line(painter, xs[i - 1], ys[i - 1], xs[i], ys[i], 1.0f, text.r, text.g, text.b, text.a * 0.35f);
    for (int i = 0; i < count; ++i) {
        const bool newest = i == count - 1;
        const float r = newest ? 3.2f : 1.6f + 0.6f * static_cast<float>(i % 3);
        const Ink c = newest ? accent : text;
        Rdraw_circle(painter, xs[i], ys[i], r + 2.5f, c.r, c.g, c.b, c.a * 0.12f);
        Rdraw_circle(painter, xs[i], ys[i], r, c.r, c.g, c.b, c.a * (newest ? 1.0f : 0.8f));
    }
}

} // namespace stellar
