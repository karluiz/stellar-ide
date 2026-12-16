#include "empty_signs.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

// The scenes of the empty pages. Each acts out what will happen there, in the orbital line work of
// the rest of Stellar: the text's grey for what exists, the accent for what is new. A scene is a
// function of its own time, loops, and starts over each time its page is opened.

namespace stellar {
namespace {

constexpr float kPi = 3.14159265f, kTau = 2.0f * kPi;
constexpr float kWide = 360.0f, kTall = 190.0f;   // the stage every scene is drawn on

struct Ink { float r, g, b, a; };
Ink fade(Ink c, float a) { return {c.r, c.g, c.b, c.a * std::clamp(a, 0.0f, 1.0f)}; }
Ink mix(Ink a, Ink b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t}; }

float unit(float v) { return std::clamp(v, 0.0f, 1.0f); }
float span(float t, float from, float to) { return unit((t - from) / (to - from)); }
float smooth(float v) { v = unit(v); return v * v * (3.0f - 2.0f * v); }
float out_quint(float v) { v = 1.0f - unit(v); return 1.0f - v * v * v * v * v; }
float in_out(float v) { v = unit(v); return v < 0.5f ? 4.0f * v * v * v : 1.0f - std::pow(-2.0f * v + 2.0f, 3.0f) * 0.5f; }
float turn(float t, float period) { return std::fmod(t, period) / period; }
// Up, held, and down again: how present a loop is, so it leaves and returns without a cut.
float presence(float t, float length, float in, float out) { return smooth(t / in) * smooth((length - t) / out); }
float hash(int n) {
    unsigned h = static_cast<unsigned>(n) * 2654435761u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
    return static_cast<float>(h % 100000u) / 100000.0f;
}

struct Point { float x = 0.0f, y = 0.0f, z = 0.0f; };
Point blend(Point a, Point b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; }
Point bezier(Point a, Point b, Point c, Point d, float t) {
    const float u = 1.0f - t, k0 = u * u * u, k1 = 3 * u * u * t, k2 = 3 * u * t * t, k3 = t * t * t;
    return {a.x * k0 + b.x * k1 + c.x * k2 + d.x * k3, a.y * k0 + b.y * k1 + c.y * k2 + d.y * k3, 0.0f};
}

struct Stage {
    RPainter* painter;
    float s, ox, oy;
    Ink accent, text, ground;
    float yaw, pitch;    // where the pointer leans the view
    bool light;

    float x(float v) const { return ox + v * s; }
    float y(float v) const { return oy + v * s; }
    void line(Point a, Point b, float w, Ink c) const {
        if (c.a > 0.004f) Rdraw_line(painter, x(a.x), y(a.y), x(b.x), y(b.y), w * s, c.r, c.g, c.b, c.a);
    }
    void dot(Point p, float radius, Ink c) const {
        if (c.a > 0.004f && radius > 0.05f) Rdraw_circle(painter, x(p.x), y(p.y), radius * s, c.r, c.g, c.b, c.a);
    }
    void glow(Point p, float radius, Ink c, float strength) const {
        const float a = c.a * strength * (light ? 0.55f : 1.0f);
        if (a > 0.004f) Rdraw_shadow(painter, x(p.x - radius * 0.25f), y(p.y - radius * 0.25f), radius * 0.5f * s, radius * 0.5f * s, radius * 0.25f * s, radius * s, c.r, c.g, c.b, a);
    }
    void ring(Point p, float radius, float w, Ink c, float from = 0.0f, float to = kTau) const {
        const int steps = std::max(8, static_cast<int>(std::abs(to - from) * (6.0f + radius * 0.35f)));
        for (int i = 0; i < steps; ++i) {
            const float a = from + (to - from) * static_cast<float>(i) / steps, b = from + (to - from) * static_cast<float>(i + 1) / steps;
            line({p.x + radius * std::cos(a), p.y + radius * std::sin(a)}, {p.x + radius * std::cos(b), p.y + radius * std::sin(b)}, w, c);
        }
    }
    // Four thin points and a bright heart, with light around it.
    void star(Point p, float radius, Ink c, float light_around = 0.5f) const {
        if (c.a <= 0.004f || radius < 0.3f) return;
        glow(p, radius * 2.4f, c, light_around);
        const float k = radius * 0.2f;
        const float px = x(p.x), py = y(p.y), R = radius * s, K = k * s;
        Rdraw_triangle(painter, px, py - R, px + K, py, px - K, py, c.r, c.g, c.b, c.a);
        Rdraw_triangle(painter, px, py + R, px + K, py, px - K, py, c.r, c.g, c.b, c.a);
        Rdraw_triangle(painter, px - R, py, px, py - K, px, py + K, c.r, c.g, c.b, c.a);
        Rdraw_triangle(painter, px + R, py, px, py - K, px, py + K, c.r, c.g, c.b, c.a);
        dot(p, k * 1.5f, c);
    }
    // What a mover leaves behind: `at` gives its place `ago` units of its own time earlier.
    template <class At>
    void trail(At at, float length, int pieces, float w, Ink c) const {
        Point last = at(0.0f);
        for (int i = 1; i <= pieces; ++i) {
            const float share = static_cast<float>(i) / pieces;
            const Point next = at(length * share);
            line(last, next, w * (1.0f - 0.75f * share), fade(c, (1.0f - share) * (1.0f - share)));
            last = next;
        }
    }
    // A point of space seen through the leaning view; z grows away from the eye.
    Point see(Point p, Point centre) const {
        const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
        const float x1 = p.x * cy + p.z * sy, z1 = -p.x * sy + p.z * cy;
        const float y2 = p.y * cp - z1 * sp, z2 = p.y * sp + z1 * cp;
        const float f = 1.0f / (1.0f + z2 * 0.0022f);
        return {centre.x + x1 * f, centre.y + y2 * f, z2};
    }
    // A place on a tilted orbit.
    Point orbit(Point centre, float radius, float angle, float tilt, float roll) const {
        const float px = radius * std::cos(angle), pz = radius * std::sin(angle) * std::cos(tilt), py = radius * std::sin(angle) * std::sin(tilt);
        return see({px * std::cos(roll) - py * std::sin(roll), px * std::sin(roll) + py * std::cos(roll), pz}, centre);
    }
    void orbit_line(Point centre, float radius, float tilt, float roll, float w, Ink c, bool front) const {
        constexpr int kSteps = 96;
        for (int i = 0; i < kSteps; ++i) {
            const auto a = orbit(centre, radius, kTau * static_cast<float>(i) / kSteps, tilt, roll), b = orbit(centre, radius, kTau * static_cast<float>(i + 1) / kSteps, tilt, roll);
            const bool near = a.z + b.z < 0.0f;
            if (near == front) line(a, b, w, fade(c, near ? 1.0f : 0.45f));
        }
    }
    // A globe lit from the upper left, turning: shaded row by row, its marks crossing with the spin.
    void globe(Point p, float radius, float spin, Ink lit) const {
        glow(p, radius * 2.0f, accent, 0.16f);
        dot(p, radius, {ground.r, ground.g, ground.b, 1.0f});
        const float step = std::max(0.9f, 1.1f / s);
        for (float row = -radius + step * 0.5f; row < radius; row += step) {
            const float half = std::sqrt(std::max(0.0f, radius * radius - row * row));
            const float lean = 0.32f + 0.30f * row / radius;   // the terminator leans with the light
            const float share = 0.5f + 0.5f * (-row / radius);
            line({p.x - half + 0.6f, p.y + row}, {p.x - half * (lean - 0.35f), p.y + row}, step * 1.25f, fade(lit, 0.13f + 0.12f * share));
            line({p.x - half + 0.6f, p.y + row}, {p.x - half * (lean + 0.25f), p.y + row}, step * 1.25f, fade(lit, 0.10f + 0.16f * share));
        }
        for (int i = 0; i < 22; ++i) {
            const float latitude = (hash(i * 3 + 1) - 0.5f) * 2.4f, longitude = hash(i * 3 + 2) * kTau + spin;
            const float z = std::cos(latitude) * std::cos(longitude);
            if (z < 0.05f) continue;
            const float px = std::cos(latitude) * std::sin(longitude);
            dot({p.x + px * radius * 0.94f, p.y + std::sin(latitude) * radius * 0.94f}, (0.5f + hash(i * 3) * 1.9f) * (0.4f + 0.6f * z), fade(lit, 0.34f * z * (px < 0.2f ? 1.0f : 0.45f)));
        }
        ring(p, radius, 1.2f, fade(lit, 0.75f));
    }
};

// ---- Review: a module comes in, docks, and is inspected all around.
void review_scene(const Stage& g, float time) {
    constexpr float T = 10.0f;
    const float t = std::fmod(time, T), here = presence(t, T, 0.7f, 0.8f);
    const Point hub{214, 95};
    const Ink line = fade(g.text, 0.75f), faint = fade(g.text, 0.34f);
    const float docked = 5.0f;
    const float flash = t > docked ? std::exp(-(t - docked) * 2.2f) : 0.0f;

    // The station: an outer ring turning one way, its spokes the other.
    g.glow(hub, 70.0f, g.accent, 0.10f + 0.35f * flash);
    g.ring(hub, 52, 1.2f, faint);
    for (int i = 0; i < 48; ++i) {
        const float a = kTau * i / 48.0f + time * 0.06f, inner = i % 4 == 0 ? 46.0f : 49.0f;
        g.line({hub.x + inner * std::cos(a), hub.y + inner * std::sin(a)}, {hub.x + 52 * std::cos(a), hub.y + 52 * std::sin(a)}, 1.0f, i % 4 == 0 ? line : faint);
    }
    g.ring(hub, 36, 1.6f, line);
    for (int i = 0; i < 3; ++i) {
        const float a = -time * 0.10f + kTau * i / 3.0f;
        g.line({hub.x + 12 * std::cos(a), hub.y + 12 * std::sin(a)}, {hub.x + 36 * std::cos(a), hub.y + 36 * std::sin(a)}, 1.2f, faint);
    }
    // The way in: lights running towards the port.
    for (int i = 0; i < 9; ++i) {
        const float x = 28.0f + 14.0f * i, beat = std::fmod(time * 1.5f - i * 0.13f + 10.0f, 1.0f);
        const float on = t < docked ? std::exp(-beat * 5.0f) : 0.0f;
        for (const float side : {-13.0f, 13.0f}) g.dot({x, hub.y + side}, 0.9f + 0.7f * on, mix(faint, g.accent, on));
    }

    // The module: fast, then slower and slower, with small corrections.
    const float way = out_quint(span(t, 0.2f, docked));
    const float x = -18.0f + (hub.x - 52.0f - 19.0f + 18.0f) * way;
    const float sway = std::sin(t * 2.1f) * 5.0f * std::pow(1.0f - span(t, 0.2f, 4.2f), 2.0f);
    const Point ship{x, hub.y + sway};
    const Ink hull = fade(g.accent, here);
    for (int i = 0; i < 26; ++i) {
        const float life = std::fmod(t * 1.2f + hash(i) * 1.0f, 1.0f), push = (1.0f - way) + (t > 4.1f && t < docked ? 0.25f : 0.0f);
        g.dot({ship.x - 17.0f - life * 34.0f * push, ship.y + (hash(i + 40) - 0.5f) * (3.0f + 9.0f * life)}, 1.5f * (1.0f - life), fade(g.accent, here * push * (1.0f - life) * 0.8f));
    }
    g.glow(ship, 26.0f, g.accent, 0.30f * here);
    Rdraw_rect(g.painter, g.x(ship.x - 15), g.y(ship.y - 8), 26 * g.s, 16 * g.s, 4 * g.s, hull.r, hull.g, hull.b, hull.a);
    Rdraw_rect(g.painter, g.x(ship.x + 11), g.y(ship.y - 4.5f), 6 * g.s, 9 * g.s, 1.5f * g.s, hull.r, hull.g, hull.b, hull.a * 0.75f);
    for (int i = 0; i < 3; ++i) g.dot({ship.x - 9.0f + 6.5f * i, ship.y}, 1.5f, {g.ground.r, g.ground.g, g.ground.b, here * (0.6f + 0.4f * std::sin(time * 3.0f + i))});

    // Docked: the ring answers, and the inspection goes round.
    if (t > docked) {
        const float wave = span(t, docked, docked + 1.6f);
        g.ring(hub, 52 + 26 * out_quint(wave), 1.6f, fade(g.accent, (1.0f - wave) * 0.8f));
        const float sweep = in_out(span(t, docked + 0.3f, docked + 2.5f));
        g.ring(hub, 36, 2.6f, fade(g.accent, here), kPi, kPi + kTau * sweep);
        if (sweep < 1.0f && sweep > 0.0f) g.star({hub.x + 36 * std::cos(kPi + kTau * sweep), hub.y + 36 * std::sin(kPi + kTau * sweep)}, 6.0f, g.accent, 0.8f);
        const float first = smooth(span(t, docked + 2.5f, docked + 2.75f)), second = smooth(span(t, docked + 2.7f, docked + 3.05f));
        const Point a{hub.x - 8, hub.y + 0.5f}, b{hub.x - 2.4f, hub.y + 6}, c{hub.x + 8.5f, hub.y - 6.5f};
        if (first > 0) g.line(a, blend(a, b, first), 2.8f, fade(g.accent, here));
        if (second > 0) g.line(b, blend(b, c, second), 2.8f, fade(g.accent, here));
        if (second > 0) g.glow(hub, 30.0f, g.accent, 0.35f * second * here);
    }
    if (t < docked + 2.4f) g.dot(hub, 3.0f + 0.6f * std::sin(time * 2.0f), fade(line, 1.0f - span(t, docked + 2.0f, docked + 2.4f)));
}

// ---- Isolated tasks: a ship leaves the main line, works apart, and its commits come home.
void mission_scene(const Stage& g, float time) {
    constexpr float T = 11.0f, kMain = 140.0f, kApart = 52.0f;
    const float t = std::fmod(time, T), here = presence(t, T, 0.6f, 0.9f);
    const Ink line = fade(g.text, 0.7f), faint = fade(g.text, 0.3f);
    const auto path = [&](float u) -> Point {
        if (u < 0.0f) return {70.0f + u * 420.0f, kMain};
        if (u < 0.32f) return bezier({70, kMain}, {104, kMain}, {100, kApart}, {138, kApart}, u / 0.32f);
        if (u < 0.68f) return {138.0f + (222.0f - 138.0f) * (u - 0.32f) / 0.36f, kApart};
        if (u < 1.0f) return bezier({222, kApart}, {260, kApart}, {256, kMain}, {290, kMain}, (u - 0.68f) / 0.32f);
        return {290.0f + (u - 1.0f) * 420.0f, kMain};
    };
    // The main line never stops: work goes on along it.
    g.line({6, kMain}, {354, kMain}, 1.5f, faint);
    for (int i = 0; i < 8; ++i) {
        const float u = std::fmod(time * 0.05f + i / 8.0f, 1.0f);
        g.dot({6 + 348 * u, kMain}, 1.5f, fade(line, std::sin(u * kPi)));
    }
    g.dot({70, kMain}, 3.0f, line);
    g.ring({290, kMain}, 4.6f, 1.4f, line);

    // The lane apart, drawn as the ship opens it.
    const float u = 1.02f * in_out(span(t, 0.5f, 6.4f)) + (t > 6.4f ? (t - 6.4f) * 0.06f : 0.0f);
    Point last = path(0.0f);
    for (int i = 1; i <= 80; ++i) {
        const float at = i / 80.0f;
        if (at > u) break;
        const Point next = path(at);
        if (i % 3 != 0) g.line(last, next, 1.2f, fade(line, 0.75f * here));
        last = next;
    }
    // Its commits: born on the lane, kept there for review, then set down on the main line.
    const float land = 7.1f;
    for (int i = 0; i < 4; ++i) {
        const float at = 0.36f + 0.095f * i;
        const Point born = path(at);
        const float since = u > at ? std::min(1.0f, (u - at) * 16.0f) : 0.0f;
        if (since <= 0.0f) continue;
        const float fall = in_out(span(t, land + i * 0.22f, land + 0.85f + i * 0.22f));
        const Point home{born.x, kMain};
        const Point p = blend(born, home, fall);
        if (fall > 0.0f && fall < 1.0f) g.line({p.x, p.y - 22.0f * std::sin(fall * kPi)}, p, 1.6f, fade(g.accent, 0.45f));
        g.dot(p, 3.4f * (since + 0.45f * std::sin(since * kPi)), fade(g.accent, here));
        const float hit = span(t, land + 0.85f + i * 0.22f, land + 1.75f + i * 0.22f);
        if (hit > 0.0f && hit < 1.0f) g.ring(home, 4 + 13 * out_quint(hit), 1.3f, fade(g.accent, (1.0f - hit) * 0.9f));
    }
    // With all of them home, the line carries them on.
    const float carry = span(t, 8.6f, 10.2f);
    if (carry > 0.0f && carry < 1.0f) {
        const float head = 146 + 208 * in_out(carry);
        for (int i = 0; i < 24; ++i) {
            const float back = static_cast<float>(i) / 24.0f;
            g.line({std::max(146.0f, head - 70 * back), kMain}, {std::max(146.0f, head - 70 * (back + 0.045f)), kMain}, 2.6f, fade(g.accent, (1.0f - back) * here));
        }
        g.star({head, kMain}, 7.0f, fade(g.accent, here), 0.8f);
    }
    // The ship.
    const float alive = here * (1.0f - span(t, 6.2f, 6.7f));
    const Point ship = path(u);
    g.trail([&](float ago) { return path(u - ago); }, 0.16f, 22, 3.0f, fade(g.accent, alive));
    g.star(ship, 8.0f, fade(g.accent, alive), 0.9f);
    const float met = span(t, 6.2f, 7.2f);
    if (met > 0.0f && met < 1.0f) g.ring({290, kMain}, 5 + 16 * out_quint(met), 1.5f, fade(g.accent, 1.0f - met));
}

// ---- Worktrees without Git: branches grow from one root and bloom.
void worktrees_scene(const Stage& g, float time) {
    constexpr float T = 12.0f;
    const float t = std::fmod(time, T), here = presence(t, T, 0.4f, 1.2f);
    struct Branch { Point a, b, c, d; float from, to; bool mine; };
    static const Branch branches[] = {
        {{180, 182}, {180, 160}, {180, 146}, {180, 126}, 0.2f, 1.6f, true},
        {{180, 140}, {180, 112}, {146, 112}, {132, 88}, 1.2f, 2.9f, false},
        {{180, 126}, {180, 100}, {196, 84}, {190, 58}, 1.5f, 3.3f, true},
        {{180, 146}, {184, 122}, {222, 124}, {238, 98}, 1.3f, 3.1f, false},
        {{144, 102}, {134, 90}, {104, 92}, {88, 70}, 2.5f, 4.1f, false},
        {{136, 94}, {130, 78}, {144, 60}, {134, 36}, 2.6f, 4.3f, false},
        {{188, 78}, {186, 58}, {170, 44}, {176, 22}, 2.9f, 4.6f, true},
        {{226, 112}, {240, 96}, {230, 72}, {244, 46}, 2.7f, 4.5f, false},
        {{232, 106}, {250, 92}, {274, 98}, {288, 74}, 2.8f, 4.6f, false},
    };
    const float breeze = std::sin(time * 0.7f) * 2.2f;
    const auto sway = [&](Point p) -> Point { const float high = (182.0f - p.y) / 160.0f; return {p.x + breeze * high * high + g.yaw * 26.0f * high, p.y}; };
    g.line({120, 182}, {240, 182}, 1.2f, fade(g.text, 0.3f));
    for (const auto& branch : branches) {
        const float grown = out_quint(span(t, branch.from, branch.to));
        if (grown <= 0.0f) continue;
        const Ink c = branch.mine ? g.accent : fade(g.text, 0.75f);
        constexpr int kPieces = 26;
        Point last = sway(branch.a);
        for (int i = 1; i <= kPieces; ++i) {
            const Point next = sway(bezier(branch.a, branch.b, branch.c, branch.d, grown * i / kPieces));
            g.line(last, next, 2.2f - 1.1f * (182.0f - next.y) / 160.0f, fade(c, here * (branch.mine ? 0.95f : 0.8f)));
            last = next;
        }
        if (grown < 0.995f) g.dot(last, 2.4f, fade(g.accent, here));
        // Life running up it.
        const float run = std::fmod(time * 0.33f + branch.from * 0.37f, 1.0f);
        if (t > branch.to) g.dot(sway(bezier(branch.a, branch.b, branch.c, branch.d, run)), 1.7f, fade(g.accent, here * std::sin(run * kPi)));
    }
    static const Point tips[] = {{88, 70}, {134, 36}, {176, 22}, {244, 46}, {288, 74}};
    for (int i = 0; i < 5; ++i) {
        const float open = span(t, 4.2f + i * 0.17f, 5.1f + i * 0.17f);
        if (open <= 0.0f) continue;
        const float size = 9.0f * (smooth(open) + 0.35f * std::sin(open * kPi)) * (1.0f + 0.08f * std::sin(time * 2.0f + i * 1.7f));
        g.star(sway(tips[i]), size, fade(i == 2 ? g.accent : mix(g.text, g.accent, 0.25f), here), i == 2 ? 0.8f : 0.35f);
        if (open < 1.0f) g.ring(sway(tips[i]), 4 + 14 * open, 1.0f, fade(g.accent, (1.0f - open) * 0.8f));
    }
}

// ---- Knowledge: stars that gather into one shape, then another, joined as they settle.
constexpr int kStars = 18;
using Shape = std::array<Point, kStars>;
const Shape& shape(int which) {
    static const std::array<Shape, 3> shapes = [] {
        std::array<Shape, 3> all{};
        for (int i = 0; i < kStars; ++i) {
            const float share = (i + 0.5f) / kStars;
            // a globe of what is known
            const float latitude = std::asin(1.0f - 2.0f * share), longitude = i * 2.39996f;
            all[0][static_cast<size_t>(i)] = {66 * std::cos(latitude) * std::cos(longitude), 62 * std::sin(latitude), 66 * std::cos(latitude) * std::sin(longitude)};
            // two strands around one another
            const float along = (i / 2) / 8.0f, turned = along * kTau * 1.1f + (i % 2) * kPi;
            all[1][static_cast<size_t>(i)] = {-112 + 224 * along, 30 * std::sin(turned), 30 * std::cos(turned)};
            // Stellar's own star, in a ring
            const float angle = kTau * i / 18.0f;
            const float radius = i < 12 ? 74.0f : (i % 2 ? 16.0f : 42.0f);
            const float a = i < 12 ? kTau * i / 12.0f : kTau * (i - 12) / 6.0f + 0.2f;
            all[2][static_cast<size_t>(i)] = {radius * std::cos(a), radius * std::sin(a) * (i < 12 ? 0.42f : 1.0f), i < 12 ? radius * std::sin(a) * 0.9f : 0.0f};
            static_cast<void>(angle);
        }
        return all;
    }();
    return shapes[static_cast<size_t>(which % 3)];
}
const std::vector<std::pair<int, int>>& joins(int which) {
    static const std::array<std::vector<std::pair<int, int>>, 3> all = [] {
        std::array<std::vector<std::pair<int, int>>, 3> out;
        for (int k = 0; k < 3; ++k) {
            const auto& stars = shape(k);
            for (int i = 0; i < kStars; ++i) {
                std::vector<std::pair<float, int>> near;
                for (int j = 0; j < kStars; ++j) {
                    if (j == i) continue;
                    const auto &a = stars[static_cast<size_t>(i)], &b = stars[static_cast<size_t>(j)];
                    near.emplace_back((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z), j);
                }
                std::sort(near.begin(), near.end());
                for (int n = 0; n < 2; ++n) {
                    const auto pair = std::minmax(i, near[static_cast<size_t>(n)].second);
                    if (std::find(out[static_cast<size_t>(k)].begin(), out[static_cast<size_t>(k)].end(), std::pair<int, int>(pair)) == out[static_cast<size_t>(k)].end()) out[static_cast<size_t>(k)].emplace_back(pair);
                }
            }
        }
        return out;
    }();
    return all[static_cast<size_t>(which % 3)];
}

Point constellation_star(const Stage& g, int i, float time, Point centre, float size, bool gather) {
    constexpr float kHold = 7.0f;
    const int which = gather ? static_cast<int>(time / kHold) : 0;
    const float t = gather ? std::fmod(time, kHold) : kHold;
    const float go = in_out(span(t, 0.0f + hash(i) * 0.7f, 1.7f + hash(i) * 0.7f));
    Point from = shape(which + 2)[static_cast<size_t>(i)];
    if (which == 0) from = {(hash(i + 7) - 0.5f) * 460, (hash(i + 31) - 0.5f) * 240, (hash(i + 57) - 0.5f) * 260};   // out of the dark
    Point p = blend(from, shape(which)[static_cast<size_t>(i)], gather ? go : 1.0f);
    const float bow = gather ? std::sin(go * kPi) * 26.0f * (hash(i + 90) - 0.5f) : 0.0f;
    p.y += bow;
    const float a = time * 0.28f;
    const Point spun{(p.x * std::cos(a) + p.z * std::sin(a)) * size, p.y * size, (-p.x * std::sin(a) + p.z * std::cos(a)) * size};
    return g.see(spun, centre);
}

void constellation(const Stage& g, float time, Point centre, float size, bool gather) {
    constexpr float kHold = 7.0f;
    const int which = gather ? static_cast<int>(time / kHold) : 0;
    const float t = gather ? std::fmod(time, kHold) : 3.0f + std::fmod(time, 3.0f);
    std::array<Point, kStars> at{};
    for (int i = 0; i < kStars; ++i) at[static_cast<size_t>(i)] = constellation_star(g, i, time, centre, size, gather);
    const auto& links = joins(which);
    const float count = static_cast<float>(links.size());
    for (size_t i = 0; i < links.size(); ++i) {
        const float order = static_cast<float>(i) / count;
        const float drawn = gather ? smooth(span(t, 2.0f + order * 1.5f, 2.5f + order * 1.5f)) * (1.0f - smooth(span(t, 6.3f, 6.9f))) : 1.0f;
        if (drawn <= 0.0f) continue;
        const auto &a = at[static_cast<size_t>(links[i].first)], &b = at[static_cast<size_t>(links[i].second)];
        const float near = unit(0.62f - (a.z + b.z) * 0.0045f);
        g.line(a, blend(a, b, drawn), 1.1f, fade(g.text, 0.55f * near));
        // A thought passing along some of them.
        const float run = std::fmod(time * 0.55f + hash(static_cast<int>(i)) * 4.0f, 4.0f);
        if (drawn > 0.99f && run < 1.0f) g.dot(blend(a, b, run), 1.7f, fade(g.accent, std::sin(run * kPi)));
    }
    for (int i = 0; i < kStars; ++i) {
        const auto& p = at[static_cast<size_t>(i)];
        const float near = unit(0.68f - p.z * 0.005f), twinkle = 0.8f + 0.2f * std::sin(time * 1.9f + i * 1.3f);
        const bool mine = i % 6 == 1;
        g.star(p, (mine ? 6.6f : 4.2f) * (0.55f + 0.7f * near) * twinkle, fade(mine ? g.accent : g.text, (0.35f + 0.65f * near) * smooth(time / 0.8f)), mine ? 0.7f : 0.25f);
    }
}

void knowledge_scene(const Stage& g, float time) { constellation(g, time, {180, 95}, 1.0f, true); }

// ---- A proposal: the same sky, and a newcomer circling it, reaching for its place.
void proposal_scene(const Stage& g, float time) {
    const Point centre{180, 95};
    const float angle = time * 0.62f;
    const auto comet = [&](float ago) { return g.orbit(centre, 128.0f + 6.0f * std::sin((time - ago) * 0.8f), angle - ago, 0.36f, -0.22f); };
    const Point p = comet(0.0f);
    const bool behind = p.z > 0.0f;
    const auto draw = [&] {
        g.trail(comet, 1.5f, 34, 3.2f, g.accent);
        g.star(p, 9.0f, g.accent, 1.0f);
        const float beat = turn(time, 2.2f);
        g.ring(p, 7 + 13 * out_quint(beat), 1.2f, fade(g.accent, (1.0f - beat) * 0.75f));
    };
    g.orbit_line(centre, 128, 0.36f, -0.22f, 1.0f, fade(g.text, 0.22f), false);
    if (behind) draw();
    constellation(g, time, centre, 0.78f, false);
    // The link it asks for, to the nearest star.
    Point nearest;
    float best = 1e9f;
    for (int i = 0; i < kStars; ++i) {
        const auto star = constellation_star(g, i, time, centre, 0.78f, false);
        const float far = (star.x - p.x) * (star.x - p.x) + (star.y - p.y) * (star.y - p.y);
        if (far < best) { best = far; nearest = star; }
    }
    const float reach = unit(1.25f - std::sqrt(best) / 90.0f);
    for (int i = 0; i < 12; ++i) {
        const float a = (i + std::fmod(time * 1.6f, 1.0f)) / 12.0f;
        if (a < 1.0f) g.line(blend(p, nearest, a), blend(p, nearest, std::min(1.0f, a + 0.04f)), 1.3f, fade(g.accent, 0.8f * reach));
    }
    g.orbit_line(centre, 128, 0.36f, -0.22f, 1.0f, fade(g.text, 0.22f), true);
    if (!behind) draw();
}

// ---- Notes: a comet writes, line after line.
void notes_scene(const Stage& g, float time) {
    constexpr float T = 11.0f;
    const float t = std::fmod(time, T), here = presence(t, T, 0.4f, 1.1f);
    struct Row { float y, from, to, start, end; int seed; };
    static const Row rows[] = {{58, 74, 286, 0.5f, 3.2f, 3}, {98, 74, 262, 3.8f, 6.2f, 11}, {138, 74, 206, 6.8f, 8.7f, 23}};
    const auto hand = [](const Row& row, float u) -> Point {
        const float along = u * (row.to - row.from);
        // words: loops that rise and fall, with a lift between them
        const float word = std::fmod(along, 46.0f) / 46.0f;
        const float ink = std::sin(unit(word / 0.86f) * kPi);
        const float tall = 4.5f + 6.5f * std::pow(std::abs(std::sin(along * 0.083f + row.seed)), 3.0f);
        return {row.from + along + 3.2f * std::cos(along * 0.62f) * ink, row.y - tall * ink * (0.5f + 0.5f * std::sin(along * 0.62f)) + 2.0f * ink};
    };
    Point pen{30, 30};
    bool writing = false;
    for (const auto& row : rows) {
        const float u = span(t, row.start, row.end);
        g.line({row.from - 10, row.y + 7}, {302, row.y + 7}, 0.9f, fade(g.text, 0.16f));
        if (u <= 0.0f) continue;
        const int pieces = static_cast<int>((row.to - row.from) * 1.1f);
        Point last = hand(row, 0.0f);
        for (int i = 1; i <= pieces; ++i) {
            const float at = static_cast<float>(i) / pieces;
            if (at > u) break;
            const Point next = hand(row, at);
            const bool lift = std::fmod(at * (row.to - row.from), 46.0f) / 46.0f > 0.88f;
            const float fresh = u < 1.0f ? unit(1.0f - (u - at) * 5.0f) : unit(1.0f - (t - row.end) * 1.4f) * unit(1.0f - (1.0f - at) * 5.0f);
            if (!lift) g.line(last, next, 1.5f + 0.7f * fresh, fade(mix(fade(g.text, 0.8f), g.accent, fresh), here));
            last = next;
        }
        if (u < 1.0f) { pen = hand(row, u); writing = true; }
    }
    if (!writing) {
        // Between lines it swings round.
        const auto swing = [&](Point a, Point b, float from, float to) { return bezier(a, {a.x + 42, a.y - 26}, {b.x - 52, b.y - 34}, b, in_out(span(t, from, to))); };
        if (t < rows[0].start) pen = swing({-14, 20}, hand(rows[0], 0), 0.0f, rows[0].start);
        else if (t < rows[1].start) pen = swing(hand(rows[0], 1), hand(rows[1], 0), rows[0].end, rows[1].start);
        else if (t < rows[2].start) pen = swing(hand(rows[1], 1), hand(rows[2], 0), rows[1].end, rows[2].start);
        else pen = swing(hand(rows[2], 1), {384, 30}, rows[2].end, rows[2].end + 1.3f);
    }
    for (int i = 0; i < 18; ++i) {
        const float life = std::fmod(time * 0.9f + hash(i), 1.0f);
        g.dot({pen.x - 4.0f - life * 26.0f * (0.4f + hash(i + 9)), pen.y - 2.0f - life * 16.0f * hash(i + 19)}, 1.3f * (1.0f - life), fade(g.accent, (1.0f - life) * 0.7f));
    }
    g.star(pen, 8.5f, g.accent, 1.0f);
}

// ---- Compare: two ships, one star, the same flight.
void compare_scene(const Stage& g, float time) {
    const Point sun{180, 95};
    struct Racer { float tilt, roll, speed, start; bool mine; };
    static const Racer racers[] = {{0.40f, -0.36f, 1.00f, 0.0f, true}, {0.40f, 0.36f, 0.94f, kPi, false}};
    constexpr float kRadius = 128.0f;
    const Ink other = mix(g.text, {g.light ? 0.1f : 1.0f, g.light ? 0.1f : 1.0f, g.light ? 0.1f : 1.0f, 1.0f}, 0.45f);
    const auto place = [&](const Racer& r, float ago) {
        // they lean into it: quicker near the star's front
        const float a = r.start + (time * r.speed * 0.9f) - ago;
        return g.orbit(sun, kRadius, a + 0.16f * std::sin(a), r.tilt, r.roll);
    };
    const auto draw = [&](const Racer& r) {
        const Ink c = r.mine ? g.accent : other;
        g.trail([&](float ago) { return place(r, ago); }, 1.35f, 40, 3.4f, c);
        const auto p = place(r, 0.0f);
        const float near = unit(0.75f - p.z * 0.003f);
        g.star(p, 8.5f * (0.65f + 0.5f * near), c, 0.9f);
    };
    for (const auto& r : racers) g.orbit_line(sun, kRadius, r.tilt, r.roll, 1.1f, fade(g.text, 0.34f), false);
    for (const auto& r : racers) if (place(r, 0.0f).z > 0.0f) draw(r);
    // The star: it breathes, and flares as either passes before it.
    float flare = 0.0f;
    for (const auto& r : racers) {
        const auto p = place(r, 0.0f);
        if (p.z < 0.0f) flare = std::max(flare, unit(1.0f - std::abs(p.x - sun.x) / 46.0f));
    }
    const float breath = 1.0f + 0.05f * std::sin(time * 1.6f);
    g.glow(sun, 62.0f, g.accent, 0.28f + 0.3f * flare);
    for (int i = 0; i < 12; ++i) {
        const float a = kTau * i / 12.0f + time * 0.15f, reach = (i % 2 ? 23.0f : 30.0f) * breath + 8.0f * flare;
        g.line({sun.x + 17 * std::cos(a), sun.y + 17 * std::sin(a)}, {sun.x + reach * std::cos(a), sun.y + reach * std::sin(a)}, 1.3f, fade(g.accent, 0.35f + 0.5f * flare));
    }
    g.dot(sun, 12.5f * breath, g.accent);
    g.dot({sun.x - 3.4f, sun.y - 3.4f}, 5.5f, fade({1, 1, 1, 1}, 0.28f));
    for (const auto& r : racers) g.orbit_line(sun, kRadius, r.tilt, r.roll, 1.3f, fade(g.text, 0.5f), true);
    for (const auto& r : racers) if (place(r, 0.0f).z <= 0.0f) draw(r);
}

// ---- Remote: a dish follows a satellite across the sky and takes the signal.
void remote_scene(const Stage& g, float time) {
    constexpr float T = 10.0f;
    const float t = std::fmod(time, T);
    const Ink line = fade(g.text, 0.8f), faint = fade(g.text, 0.32f);
    const Point dish{170, 141};
    const auto sky = [&](float at) -> Point { const float a = kPi * (1.04f - 1.08f * at); return {180 + 196 * std::cos(a), 150 - 122 * std::sin(a)}; };
    const float way = t / T;
    const Point satellite = sky(way);
    const float lock = smooth(span(t, 2.6f, 3.4f)) * (1.0f - smooth(span(t, 7.0f, 7.8f)));

    // The ground: the limb of a world, lit from where the satellite is.
    for (int i = 0; i < 72; ++i) {
        const float a = -kPi / 2 + (i - 36) * 0.0125f, b = a + 0.0125f;
        const Point p{180 + 420 * std::cos(a), 578 + 420 * std::sin(a)}, q{180 + 420 * std::cos(b), 578 + 420 * std::sin(b)};
        const float lit = std::exp(-std::pow((p.x - satellite.x) / 80.0f, 2.0f));
        g.line(p, q, 1.5f, fade(mix(line, g.accent, lit * 0.8f), std::sin(kPi * (i + 0.5f) / 72.0f)));
    }
    for (int i = 0; i < 60; i += 2) g.line(sky(i / 60.0f), sky((i + 0.9f) / 60.0f), 0.9f, fade(faint, 0.8f));

    // The dish turns to it a little late, as a heavy thing does.
    const Point aim = sky(std::max(0.0f, way - 0.015f));
    const float a = std::atan2(aim.y - dish.y, aim.x - dish.x);
    const float ux = std::cos(a), uy = std::sin(a);
    const auto local = [&](float along, float across) -> Point { return {dish.x + ux * along - uy * across, dish.y + uy * along + ux * across}; };
    g.line({dish.x, dish.y + 2}, {dish.x - 11, 160}, 1.8f, line);
    g.line({dish.x, dish.y + 2}, {dish.x + 11, 160}, 1.8f, line);
    g.line({dish.x - 7, 152}, {dish.x + 7, 152}, 1.2f, faint);
    Point last = local(13, -23);
    for (int i = 1; i <= 20; ++i) {
        const float across = -23 + 46.0f * i / 20.0f;
        const Point next = local(13.0f * (across / 23.0f) * (across / 23.0f), across);
        g.line(last, next, 2.2f, line);
        last = next;
    }
    g.line(local(13, -23), local(13, 23), 1.0f, faint);
    g.line(local(13, -23), local(24, 0), 1.0f, faint);
    g.line(local(13, 23), local(24, 0), 1.0f, faint);
    g.dot(local(24, 0), 2.4f + 1.2f * lock, mix(line, g.accent, lock));
    g.glow(local(24, 0), 16.0f, g.accent, 0.6f * lock);

    // The signal: waves coming down the line of sight, closing on the horn.
    const Point horn = local(24, 0);
    const float far = std::hypot(satellite.x - horn.x, satellite.y - horn.y);
    for (int i = 0; i < 5; ++i) {
        const float down = std::fmod(time * 0.7f + i / 5.0f, 1.0f);
        const Point centre = satellite;
        const float radius = 10 + (far - 12) * down, open = 0.34f * (1.0f - down * 0.72f);
        const float toward = std::atan2(horn.y - satellite.y, horn.x - satellite.x);
        g.ring(centre, radius, 1.7f, fade(g.accent, lock * std::sin(down * kPi) * 0.9f), toward - open, toward + open);
    }
    if (lock > 0.0f) {
        const float beat = turn(time, 1.43f);
        g.ring(horn, 4 + 15 * out_quint(beat), 1.2f, fade(g.accent, lock * (1.0f - beat) * 0.8f));
    }

    // The satellite: wings level with its path.
    const Point ahead = sky(way + 0.01f);
    const float b = std::atan2(ahead.y - satellite.y, ahead.x - satellite.x), cx = std::cos(b), cy = std::sin(b);
    const auto part = [&](float along, float across) -> Point { return {satellite.x + cx * along - cy * across, satellite.y + cy * along + cx * across}; };
    const float seen = presence(t, T, 0.6f, 0.6f);
    const Ink body = fade(mix(g.text, g.accent, lock), seen);
    g.glow(satellite, 20.0f, g.accent, (0.12f + 0.5f * lock) * seen);
    for (const float side : {-1.0f, 1.0f}) {
        for (int i = 0; i < 4; ++i) g.line(part(side * (7.0f + 3.6f * i), -4.4f), part(side * (7.0f + 3.6f * i), 4.4f), 2.7f, fade(body, 0.75f));
        g.line(part(side * 3, 0), part(side * 7, 0), 1.4f, body);
    }
    for (int i = -2; i <= 2; ++i) g.line(part(i * 1.5f, -4), part(i * 1.5f, 4), 1.8f, body);
    g.dot(part(0, 6.6f), 1.6f, fade(g.accent, seen * (std::fmod(time, 1.1f) < 0.18f ? 1.0f : 0.25f)));
}

// ---- Files: sheets turning in orbit; the one before you is the one to open.
void files_scene(const Stage& g, float time) {
    const Point centre{180, 92};
    constexpr int kSheets = 7;
    struct Sheet { Point p; float angle; int i; };
    std::vector<Sheet> sheets;
    // It turns by steps, with a rest for each sheet that comes to the front.
    const float beat = time / 2.6f, step = std::floor(beat) + in_out(span(std::fmod(beat, 1.0f), 0.42f, 1.0f));
    for (int i = 0; i < kSheets; ++i) {
        const float a = -kPi / 2 + kTau * (i - step) / kSheets + g.yaw * 0.9f;
        sheets.push_back({{centre.x + 122 * std::cos(a), centre.y - 12 * std::sin(a) * (1.0f + g.pitch * 4.0f), 122 * std::sin(a)}, a, i});
    }
    std::sort(sheets.begin(), sheets.end(), [](const auto& a, const auto& b) { return a.p.z > b.p.z; });
    for (int i = 0; i < 90; ++i) {
        const float a = kTau * i / 90.0f;
        if (i % 2 == 0) g.line({centre.x + 122 * std::cos(a), centre.y + 48 - 14 * std::sin(a)}, {centre.x + 122 * std::cos(a + 0.05f), centre.y + 48 - 14 * std::sin(a + 0.05f)}, 1.0f, fade(g.text, 0.22f - 0.12f * std::sin(a)));
    }
    for (const auto& sheet : sheets) {
        const float near = unit(0.5f - sheet.p.z / 244.0f), front = smooth((near - 0.86f) / 0.14f);
        const float scale = 0.46f + 0.62f * near * near, facing = 0.35f + 0.65f * std::abs(std::sin(sheet.angle));
        const float w = 54 * scale * facing, h = 72 * scale;
        const float x = sheet.p.x - w / 2, y = sheet.p.y - h / 2 - 3.0f * front + 1.5f * std::sin(time * 1.1f + sheet.i);
        const Ink edge = mix(fade(g.text, 0.3f + 0.55f * near), g.accent, front);
        if (front > 0.0f) Rdraw_shadow(g.painter, g.x(x), g.y(y), w * g.s, h * g.s, 6 * g.s, 26 * g.s, g.accent.r, g.accent.g, g.accent.b, 0.30f * front * (g.light ? 0.6f : 1.0f));
        Rdraw_rect(g.painter, g.x(x), g.y(y), w * g.s, h * g.s, 5 * scale * g.s, g.ground.r, g.ground.g, g.ground.b, 1.0f);
        Rdraw_rect(g.painter, g.x(x), g.y(y), w * g.s, h * g.s, 5 * scale * g.s, g.text.r, g.text.g, g.text.b, 0.05f + 0.05f * near);
        Rdraw_rect_outline(g.painter, g.x(x), g.y(y), w * g.s, h * g.s, 5 * scale * g.s, std::max(1.0f, 1.5f * scale * g.s), edge.r, edge.g, edge.b, edge.a);
        // Its code: lines of words, written out when it comes to the front.
        const float rest = std::fmod(beat, 1.0f), written = front > 0.5f ? (rest < 0.42f ? 1.0f : unit(1.0f - (rest - 0.42f) * 3.0f)) : 0.0f;
        for (int row = 0; row < 7; ++row) {
            const float indent = (row == 0 || row == 6 ? 0.0f : row % 3 == 2 ? 12.0f : 6.0f) * scale * facing;
            const float length = (16 + 20 * hash(sheet.i * 11 + row)) * scale * facing;
            const float ly = y + (14 + row * 7.6f) * scale, lx = x + 8 * scale * facing + indent;
            const float grown = mix({0, 0, 0, 0}, {0, 0, 0, 1}, 1.0f).a;
            const bool word = hash(sheet.i * 7 + row * 3) > 0.62f;
            g.line({lx, ly}, {std::min(x + w - 6 * scale * facing, lx + length * grown), ly}, 1.9f * scale, fade(word ? mix(g.text, g.accent, front) : g.text, (0.18f + 0.45f * near) * (0.7f + 0.3f * written)));
        }
    }
}

// ---- Mission runs: a launch, a stage let go, a new star.
void runs_scene(const Stage& g, float time) {
    constexpr float T = 10.0f;
    const float t = std::fmod(time, T), here = presence(t, T, 0.4f, 1.0f);
    const Ink line = fade(g.text, 0.7f), faint = fade(g.text, 0.3f);
    const Point pad{72, 166};
    const auto flight = [&](float u) { return bezier(pad, {72, 88}, {150, 40}, {292, 44}, u); };
    // A held breath, then slow, then fast.
    const float lift = 1.5f;
    const auto progress = [&](float at) { const float v = span(at, lift, lift + 4.6f); return v * v * (1.6f - 0.6f * v); };
    const float u = progress(t);

    g.line({18, 174}, {342, 174}, 1.2f, faint);
    g.line({56, 174}, {88, 174}, 2.2f, line);
    g.line({54, 174}, {54, 138}, 1.4f, line);
    for (int i = 0; i < 4; ++i) g.line({54, 142.0f + 8 * i}, {54 + (t < lift ? 12.0f : 12.0f - 8.0f * span(t, lift, lift + 0.5f)), 142.0f + 8 * i}, 1.0f, faint);
    for (int i = 0; i < 40; ++i) {
        const float at = i / 40.0f;
        if (i % 2 == 0) g.line(flight(at), flight(at + 0.014f), 1.0f, fade(faint, 0.8f));
    }
    // Fire and smoke: what the engine left along the way, spreading.
    for (int i = 0; i < 110; ++i) {
        const float born = lift - 0.55f + hash(i) * 4.4f;
        const float age = t - born;
        if (age < 0.0f || age > 1.7f) continue;
        const Point p = flight(progress(born));
        const float life = age / 1.7f, low = born < lift + 0.8f ? 1.0f : 0.35f;
        const float side = (hash(i + 200) - 0.5f) * 2.0f;
        const Point q{p.x + side * (3 + 34 * life * low), std::min(172.0f, p.y + 6 + 10 * life * low)};
        g.dot(q, (1.2f + 4.2f * life) * (0.6f + 0.6f * hash(i + 300)), fade(mix(g.accent, g.text, unit(life * 2.6f)), here * 0.40f * (1.0f - life)));
    }
    const float aloft = 1.0f - span(t, lift + 4.5f, lift + 4.9f);
    const Point ship = flight(u), ahead = flight(std::min(1.0f, u + 0.012f));
    const float heading = u < 0.004f ? -kPi / 2 : std::atan2(ahead.y - ship.y + 1e-4f, ahead.x - ship.x + 1e-4f);
    const float hx = std::cos(heading), hy = std::sin(heading), shake = t < lift && t > lift - 0.6f ? std::sin(t * 90.0f) * 0.5f : 0.0f;
    const auto part = [&](float along, float across) -> Point { return {ship.x + hx * along - hy * across + shake, ship.y + hy * along + hx * across}; };
    if (aloft > 0.0f) {
        const float burn = smooth(span(t, lift - 0.6f, lift + 0.1f));
        g.trail([&](float ago) { return flight(std::max(0.0f, u - ago)); }, 0.22f * burn, 26, 4.4f, fade(g.accent, aloft * burn * 0.9f));
        g.glow(part(-9, 0), 26.0f * burn, g.accent, 0.8f * burn * aloft);
        const Ink hull = fade(mix(g.text, {1, 1, 1, 1}, g.light ? 0.0f : 0.35f), aloft * here);
        const bool split = u > 0.5f;
        for (int i = 0; i < 14; ++i) {
            const float along = (split ? 2.0f : -8.0f) + i * (split ? 0.75f : 1.45f), nose = unit((12.4f - along) / 8.0f);
            g.line(part(along, -3.0f * std::sqrt(nose)), part(along, 3.0f * std::sqrt(nose)), 1.7f, hull);
        }
        if (!split) for (const float side : {-1.0f, 1.0f}) g.line(part(-7, side * 3), part(-10, side * 6), 1.8f, hull);
        g.dot(part(4.5f, 0), 1.3f, g.accent);
        g.line(part(split ? 1.0f : -9.0f, 0), part((split ? -5.0f : -17.0f) - 5.0f * hash(static_cast<int>(time * 30)), 0), 2.6f, fade(g.accent, burn * aloft));
    }
    // The spent stage tumbles back.
    float parted = 0.0f;
    for (float at = lift; at < lift + 4.6f; at += 0.05f) if (progress(at) > 0.5f) { parted = at; break; }
    const float fell = t - parted;
    if (fell > 0.0f && fell < 2.6f) {
        const Point from = flight(0.5f);
        const Point p{from.x + 17 * fell, from.y + 3 + 15 * fell * fell};
        const float spin = fell * 3.4f;
        g.line({p.x - 5 * std::cos(spin), p.y - 5 * std::sin(spin)}, {p.x + 5 * std::cos(spin), p.y + 5 * std::sin(spin)}, 4.0f, fade(g.text, 0.75f * (1.0f - fell / 2.6f)));
        if (fell < 0.9f) g.ring(from, 4 + 14 * out_quint(fell / 0.9f), 1.2f, fade(g.accent, 1.0f - fell / 0.9f));
    }
    // It arrives, and stays as a star.
    const float lit = span(t, lift + 4.5f, lift + 5.5f);
    if (lit > 0.0f) {
        const Point end = flight(1.0f);
        g.star(end, 15.0f * (out_quint(lit) + 0.5f * std::sin(lit * kPi)) * (1.0f + 0.06f * std::sin(time * 2.4f)), fade(g.accent, here), 1.0f);
        for (int i = 0; i < 2; ++i) {
            const float wave = span(t, lift + 4.5f + i * 0.35f, lift + 6.1f + i * 0.35f);
            if (wave > 0.0f && wave < 1.0f) g.ring(end, 8 + 34 * out_quint(wave), 1.4f, fade(g.accent, (1.0f - wave) * 0.8f));
        }
    }
}

// ---- Activity: a world, and the moons that will work around it.
void orbit_scene(const Stage& g, float time) {
    const Point world{180, 95};
    struct Moon { float radius, tilt, roll, speed, start, size; bool mine; };
    static const Moon moons[] = {{66, 0.42f, -0.34f, 0.9f, 0.4f, 4.4f, true}, {98, 0.36f, 0.20f, 0.58f, 2.6f, 3.4f, false}, {134, 0.32f, -0.10f, 0.38f, 4.4f, 5.0f, false}};
    const auto place = [&](const Moon& m, float ago) { return g.orbit(world, m.radius, m.start + time * m.speed - ago, m.tilt, m.roll); };
    const auto draw = [&](const Moon& m) {
        const Ink c = m.mine ? g.accent : fade(g.text, 0.95f);
        g.trail([&](float ago) { return place(m, ago); }, 0.95f, 28, m.size * 0.6f, fade(c, 0.75f));
        const auto p = place(m, 0.0f);
        const float near = unit(0.75f - p.z * 0.0035f);
        g.glow(p, m.size * 4.0f, c, m.mine ? 0.7f : 0.2f);
        g.dot(p, m.size * (0.7f + 0.4f * near), c);
    };
    for (const auto& m : moons) g.orbit_line(world, m.radius, m.tilt, m.roll, 1.1f, fade(g.text, 0.4f), false);
    for (const auto& m : moons) if (place(m, 0.0f).z > 0.0f) draw(m);
    g.globe(world, 34, time * 0.35f, g.text);
    for (const auto& m : moons) g.orbit_line(world, m.radius, m.tilt, m.roll, 1.2f, fade(g.text, 0.5f), true);
    for (const auto& m : moons) if (place(m, 0.0f).z <= 0.0f) draw(m);
}

struct Scene { const char* kind; void (*paint)(const Stage&, float); float still; };
// `still`: the moment that says it best, for those who asked for less motion.
constexpr Scene kScenes[] = {
    {"review", review_scene, 8.6f}, {"mission", mission_scene, 4.3f}, {"worktrees", worktrees_scene, 7.5f},
    {"knowledge", knowledge_scene, 4.9f}, {"proposal", proposal_scene, 6.4f}, {"notes", notes_scene, 7.9f},
    {"compare", compare_scene, 1.3f}, {"remote", remote_scene, 4.4f}, {"files", files_scene, 0.6f},
    {"runs", runs_scene, 4.6f}, {"orbit", orbit_scene, 2.0f},
};

Ink role(Rid widget, RColorRole which) {
    Ink c{};
    Rwidget_get_color(widget, which, &c.r, &c.g, &c.b, &c.a);
    return c;
}

} // namespace

static Stage stage_for(Rid widget, RPainter* painter, const SceneView& view) {
    Stage stage{};
    stage.painter = painter;
    stage.s = 1.0f;
    stage.accent = role(widget, R_COLOR_ACCENT);
    stage.text = role(widget, R_COLOR_TEXT_DISABLED);
    stage.ground = role(widget, R_COLOR_WINDOW);
    if (stage.ground.a < 0.5f) stage.ground = {view.ground[0], view.ground[1], view.ground[2], 1.0f};
    stage.light = stage.ground.r * 0.3f + stage.ground.g * 0.59f + stage.ground.b * 0.11f > 0.5f;
    stage.yaw = view.still ? 0.0f : view.lean_x * 0.30f;
    stage.pitch = view.still ? 0.0f : view.lean_y * 0.22f;
    return stage;
}

void paint_moon(Rid widget, RPainter* painter, float x, float y, float world, const SceneView& view, bool front) {
    const auto stage = stage_for(widget, painter, view);
    const float time = view.still ? 2.1f : view.time, radius = world * 2.1f;
    const Point centre{x, y};
    const auto place = [&](float ago) { return stage.orbit(centre, radius, 0.9f + time * 0.55f - ago, 0.30f, -0.26f); };
    stage.orbit_line(centre, radius, 0.30f, -0.26f, 1.0f, fade(stage.text, 0.42f), front);
    const auto moon = place(0.0f);
    if ((moon.z <= 0.0f) != front) return;
    stage.trail(place, 0.9f, 26, 2.2f, fade(stage.accent, 0.8f));
    stage.glow(moon, 13.0f, stage.accent, 0.6f);
    stage.dot(moon, 3.0f * (1.0f - moon.z * 0.0022f), stage.accent);
}

void paint_empty_sign(const char* kind, Rid widget, RPainter* painter, float width, float height, const SceneView& view) {
    const auto scene = std::find_if(std::begin(kScenes), std::end(kScenes), [&](const auto& item) { return std::strcmp(item.kind, kind) == 0; });
    const auto& chosen = scene == std::end(kScenes) ? kScenes[std::size(kScenes) - 1] : *scene;
    auto stage = stage_for(widget, painter, view);
    stage.s = std::min(width / kWide, height / kTall);
    stage.ox = (width - kWide * stage.s) * 0.5f;
    stage.oy = (height - kTall * stage.s) * 0.5f;
    chosen.paint(stage, view.still ? chosen.still : view.time);
}

void paint_star_field(Rid widget, RPainter* painter, float width, float height, const SceneView& view) {
    const Ink text = role(widget, R_COLOR_TEXT_DISABLED), accent = role(widget, R_COLOR_ACCENT);
    // One star per ~9,000 square units, placed by a fixed hash so the sky never shifts on resize; the
    // nearer ones are larger, and slide a little further as the pointer leans the view.
    const int count = static_cast<int>(std::fmin(220.0f, width * height / 9000.0f));
    unsigned state = 2166136261u;
    auto next = [&] {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state % 100000) / 100000.0f;
    };
    const float time = view.still ? 0.0f : view.time;
    for (int i = 0; i < count; ++i) {
        const float sx = next() * width, sy = next() * height, size = next(), alpha = 0.10f + 0.22f * next();
        const float depth = 0.25f + size * size, wave = view.still ? 1.0f : 0.72f + 0.28f * std::sin(time * (0.5f + size) + i * 2.1f);
        float x = sx - time * 0.9f * depth - (view.still ? 0.0f : view.lean_x * 16.0f * depth);
        x = std::fmod(std::fmod(x, width) + width, width);
        const float y = sy - (view.still ? 0.0f : view.lean_y * 11.0f * depth);
        Rdraw_circle(painter, x, y, 0.45f + size * 0.85f, text.r, text.g, text.b, text.a * alpha * wave);
    }
    if (view.still) return;
    // Now and then, one falls.
    constexpr float kEvery = 9.0f;
    const int which = static_cast<int>(time / kEvery);
    const float t = std::fmod(time, kEvery) - 3.0f;
    if (which % 4 == 3 || t < 0.0f || t > 1.1f) return;
    const float go = t / 1.1f, from_x = width * (0.1f + 0.6f * hash(which + 5)), from_y = height * (0.04f + 0.3f * hash(which + 15));
    const float long_way = std::min(420.0f, width * 0.45f), ax = 0.91f, ay = 0.41f;
    const float head = long_way * out_quint(go), tail = 110.0f * std::sin(go * kPi);
    for (int i = 0; i < 20; ++i) {
        const float a = i / 20.0f, b = (i + 1) / 20.0f;
        Rdraw_line(painter, from_x + ax * (head - tail * a), from_y + ay * (head - tail * a), from_x + ax * (head - tail * b), from_y + ay * (head - tail * b),
                   1.8f * (1.0f - a * 0.8f), accent.r, accent.g, accent.b, (1.0f - a) * (1.0f - go) * 0.85f);
    }
}

void paint_knowledge_sky(Rid widget, RPainter* painter, float width, float height, int records, const SceneView& view, SkyGrowth& growth) {
    if (records <= 0) return;
    Ink accent{}, text{};
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent.r, &accent.g, &accent.b, &accent.a);
    Rwidget_get_color(widget, R_COLOR_TEXT_DISABLED, &text.r, &text.g, &text.b, &text.a);
    const int count = std::min(records, 24);
    const float t = view.time;
    // The line is drawn from the first star when the page opens, or on from where it ended when a
    // record joins while it is being looked at.
    if (t < growth.time || growth.count == 0) growth = {0, 0.15f, t};
    else if (count > growth.count && growth.count > 0) growth = {growth.count - 1, t, t, count};
    if (count != growth.count) growth.count = count;
    growth.time = t;
    const float legs = static_cast<float>(count - 1 - std::min(growth.from, count - 1));
    const float length = 0.45f + 0.12f * legs;
    const float head = view.still ? static_cast<float>(count) : static_cast<float>(growth.from) + (legs + 0.999f) * smooth((t - growth.since) / length);
    const float settled = view.still ? 0.0f : smooth((t - growth.since - length) / 1.2f);   // what floats begins once it is drawn

    float xs[24], ys[24];
    for (int i = 0; i < count; ++i) {
        unsigned h = 2166136261u ^ static_cast<unsigned>(i * 2654435761u);
        h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
        // left to right as records grow, scattered up and down
        xs[i] = 8.0f + (width - 16.0f) * (static_cast<float>(i) + 0.15f + 0.7f * (h % 1000) / 1000.0f) / 24.0f * (24.0f / std::max(count, 6));
        ys[i] = 8.0f + (height - 16.0f) * static_cast<float>((h / 1000) % 1000) / 1000.0f;
        // Each star drifts on a slow path of its own; the nearer ones follow the pointer a little more.
        const float own = kTau * hash(i + 71), near = 0.5f + 0.5f * static_cast<float>(i % 3);
        xs[i] += settled * (1.1f * std::sin(t * 0.43f + own) + view.lean_x * near);
        ys[i] += settled * (2.2f * std::sin(t * 0.61f + own * 1.7f) + view.lean_y * near * 0.8f);
    }
    // Now and then a light runs along the line to the newest record, and rings when it arrives.
    constexpr float kEvery = 7.0f;
    const float run = 0.9f + 0.09f * static_cast<float>(count);
    const float since = t - growth.since - length - 1.6f;
    const float beat = since > 0.0f ? std::fmod(since, kEvery) : -1.0f;
    const float light = !view.still && beat >= 0.0f && beat < run && count > 1 ? in_out(beat / run) * static_cast<float>(count - 1) : -1.0f;

    for (int i = 1; i < count; ++i) {
        const float drawn = unit(head - static_cast<float>(i - 1));
        if (drawn <= 0.0f) break;
        const float x1 = xs[i - 1] + (xs[i] - xs[i - 1]) * drawn, y1 = ys[i - 1] + (ys[i] - ys[i - 1]) * drawn;
        Rdraw_line(painter, xs[i - 1], ys[i - 1], x1, y1, 1.0f, text.r, text.g, text.b, text.a * 0.35f);
        if (light < 0.0f || light < static_cast<float>(i - 1) - 0.01f) continue;
        // The light's wake: the part of the leg just behind it, fading.
        constexpr float kWake = 0.9f;
        const float to = unit(light - static_cast<float>(i - 1)), from = unit(light - kWake - static_cast<float>(i - 1));
        if (to <= from) continue;
        for (int part = 0; part < 6; ++part) {
            const float a = from + (to - from) * part / 6.0f, b = from + (to - from) * (part + 1) / 6.0f;
            const float behind = light - (static_cast<float>(i - 1) + b);
            const Ink c = fade(accent, 0.85f * (1.0f - unit(behind / kWake)));
            Rdraw_line(painter, xs[i - 1] + (xs[i] - xs[i - 1]) * a, ys[i - 1] + (ys[i] - ys[i - 1]) * a,
                       xs[i - 1] + (xs[i] - xs[i - 1]) * b, ys[i - 1] + (ys[i] - ys[i - 1]) * b, 1.6f, c.r, c.g, c.b, c.a);
        }
    }
    for (int i = 0; i < count; ++i) {
        // A star opens as the line reaches it, a touch past its size and back.
        const float age = head - static_cast<float>(i) + 0.15f;
        if (age <= 0.0f) break;
        const float grown = view.still ? 1.0f : smooth(age / 0.7f) * (1.0f + 0.35f * std::sin(kPi * unit(age / 1.6f)));
        const bool newest = i == count - 1;
        const float lit = light < 0.0f ? 0.0f : smooth(1.0f - std::abs(light - static_cast<float>(i)) / 0.8f);
        const float twinkle = 1.0f - settled * 0.22f * (0.5f + 0.5f * std::sin(t * (0.8f + 0.5f * hash(i + 11)) + kTau * hash(i + 37)));
        const float r = (newest ? 3.2f : 1.6f + 0.6f * static_cast<float>(i % 3)) * grown * (1.0f + 0.3f * lit);
        const Ink c = newest ? accent : mix(text, accent, lit);
        Rdraw_circle(painter, xs[i], ys[i], r + 2.5f * grown, c.r, c.g, c.b, c.a * (0.12f + 0.14f * lit));
        Rdraw_circle(painter, xs[i], ys[i], r, c.r, c.g, c.b, c.a * (newest ? 1.0f : 0.8f * twinkle + 0.2f * lit));
    }
    if (view.still) return;
    const auto ring = [&](float age) {
        if (age <= 0.0f || age >= 1.3f) return;
        const float out = out_quint(age / 1.3f), radius = 4.0f + 9.0f * out;
        const Ink c = fade(accent, 0.6f * (1.0f - age / 1.3f));
        Rdraw_rect_outline(painter, xs[count - 1] - radius, ys[count - 1] - radius, radius * 2.0f, radius * 2.0f, radius, 1.2f, c.r, c.g, c.b, c.a);
    };
    ring(t - growth.since - length + 0.15f);
    if (beat >= 0.0f) ring(beat - run + 0.12f);
}

} // namespace stellar
