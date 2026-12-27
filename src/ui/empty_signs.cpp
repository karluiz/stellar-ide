#include "empty_signs.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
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
    float bold = 1.0f;   // a scene drawn small keeps lines that can be seen

    float x(float v) const { return ox + v * s; }
    float y(float v) const { return oy + v * s; }
    void line(Point a, Point b, float w, Ink c) const {
        if (c.a > 0.004f) Rdraw_line(painter, x(a.x), y(a.y), x(b.x), y(b.y), w * s * bold, c.r, c.g, c.b, c.a);
    }
    void dot(Point p, float radius, Ink c) const {
        // (a line's round end: Raven sets shapes on whole pixels, and a slow one would tremble)
        if (c.a > 0.004f && radius > 0.05f) Rdraw_line(painter, x(p.x) - 0.01f, y(p.y), x(p.x) + 0.01f, y(p.y), radius * 2.0f * s * bold, c.r, c.g, c.b, c.a);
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

// ---- Review: a task leaves its changes, and each is decided in its turn: one is kept, one is put back as it
// was, one gets a comment that goes to its author and comes back written again; what is kept becomes one commit.
void review_scene(const Stage& g, float time) {
    constexpr float T = 13.2f, kLeft = 104.0f, kMark = 93.0f;
    const float t = std::fmod(time, T), here = presence(t, T, 0.7f, 0.9f);
    const Point ship{44, 95}, home{322, 95};
    const float white = g.light ? 0.1f : 1.0f;
    const Ink other = mix(g.text, {white, white, white, 1.0f}, 0.5f);
    enum Fate { Keep, Undo, Comment };
    struct Change { float y, length; Fate fate; float reached, decided, left; };
    static const Change changes[] = {
        {39, 96, Keep, 3.0f, 3.4f, 3.7f}, {67, 70, Undo, 4.0f, 4.4f, 4.75f}, {95, 110, Comment, 5.2f, 8.3f, 8.6f},
        {123, 58, Keep, 8.9f, 9.1f, 9.35f}, {151, 84, Keep, 9.6f, 9.8f, 10.05f},
    };
    constexpr int kChanges = 5;

    // Where what is kept will land, waiting as an open ring; the margin the changes hang from.
    const float landed = span(t, 11.3f, 12.6f);
    if (t < 11.3f) g.ring(home, 6.0f, 1.0f, fade(g.text, 0.45f * here), time * 0.5f, time * 0.5f + kTau * 0.8f);
    const float margin = smooth(span(t, 0.9f, 1.6f)) * (1.0f - smooth(span(t, 10.2f, 11.0f)));
    for (int i = 0; i < 34; ++i) g.dot({kMark - 9.0f, 27.0f + 136.0f * i / 33.0f}, 0.6f, fade(g.text, 0.36f * margin * here));

    // The task arrives and stays where its author can be asked.
    const float arrive = span(t, 0.2f, 1.0f);
    const Point task{-10.0f + (ship.x + 10.0f) * out_quint(arrive), ship.y};
    if (arrive > 0.0f && arrive < 1.0f) g.trail([&](float ago) { return Point{task.x - ago * 34.0f, ship.y}; }, 1.0f, 14, 2.6f, fade(g.accent, here));
    const float asked = span(t, 6.55f, 7.3f);
    if (asked > 0.0f && asked < 1.0f) g.ring(ship, 8.0f + 20.0f * out_quint(asked), 1.3f, fade(g.accent, (1.0f - asked) * 0.85f * here));
    if (arrive > 0.0f) g.star(task, 7.5f * (1.0f + 0.08f * std::sin(time * 2.2f) + 0.3f * std::sin(asked * kPi)), fade(mix(other, g.accent, 0.55f), here), 0.6f);

    // The comment: said beside its line, carried to the author along a dotted way, answered by a spark coming back.
    const float said = out_quint(span(t, 5.6f, 5.95f)) * (1.0f - smooth(span(t, 8.0f, 8.3f)));
    const float going = span(t, 5.9f, 6.6f), coming = span(t, 6.9f, 7.4f), way = smooth(span(t, 5.8f, 6.1f)) * (1.0f - smooth(span(t, 7.4f, 7.9f)));
    for (int i = 0; i < 9; ++i) {
        const float x = kMark - 14.0f - (kMark - 14.0f - ship.x - 12.0f) * i / 8.0f;
        const float lit = unit(1.0f - std::abs(going * 10.0f - 1.0f - i) / 1.6f) * (going < 1.0f ? 1.0f : 0.0f);
        g.dot({x, 95}, 0.8f + 0.9f * lit, fade(mix(g.text, g.accent, lit), (0.4f + 0.6f * lit) * way * here));
    }
    if (coming > 0.0f && coming < 1.0f) {
        const auto at = [&](float v) { return Point{ship.x + 10.0f + (kLeft - ship.x - 10.0f) * in_out(unit(v)), 95}; };
        g.trail([&](float ago) { return at(coming - ago); }, 0.3f, 12, 2.2f, fade(g.accent, here));
        g.star(at(coming), 5.0f, fade(g.accent, here), 0.8f);
    }
    if (said > 0.0f) {
        const Point bubble{232, 80};
        g.glow(bubble, 22.0f, g.accent, 0.22f * said * here);
        g.ring(bubble, 8.5f * said, 1.4f, fade(g.accent, said * here));
        g.line({bubble.x - 5.5f * said, bubble.y + 6.5f * said}, {bubble.x - 9.0f * said, bubble.y + 12.0f * said}, 1.4f, fade(g.accent, said * here));
        for (int i = 0; i < 3; ++i) g.dot({bubble.x - 3.6f + 3.6f * i, bubble.y}, 1.0f * said * (1.0f + 0.35f * std::sin(time * 5.0f - i * 0.9f)), fade(g.accent, said * here));
    }

    // The lens goes down the changes, one at a time.
    float lens_y = changes[0].y;
    for (int i = 0; i + 1 < kChanges; ++i) if (t > changes[i].left) lens_y = changes[i].y + (changes[i + 1].y - changes[i].y) * in_out(span(t, changes[i].left, changes[i + 1].reached));
    const float lens = smooth(span(t, 2.5f, 3.0f)) * (1.0f - smooth(span(t, 10.0f, 10.4f)));
    if (lens > 0.0f) {
        g.glow({kMark, lens_y}, 20.0f, g.accent, 0.3f * lens * here);
        g.ring({kMark, lens_y}, 7.5f, 1.5f, fade(g.accent, lens * here));
        g.line({kMark + 5.4f, lens_y + 5.4f}, {kMark + 10.0f, lens_y + 10.0f}, 1.6f, fade(g.accent, lens * here));
    }

    // The changes: handed over by the task, drawn as lines, then each to its fate.
    for (int i = 0; i < kChanges; ++i) {
        const auto& change = changes[i];
        const float handed = span(t, 0.95f + 0.22f * i, 1.3f + 0.22f * i), drawn = smooth(span(t, 1.25f + 0.22f * i, 1.95f + 0.22f * i));
        const Point start{kLeft, change.y};
        if (handed > 0.0f && handed < 1.0f) g.dot(bezier(ship, {ship.x + 30, ship.y}, {kLeft - 34, change.y}, start, in_out(handed)), 1.6f, fade(g.accent, here));
        if (drawn <= 0.0f) continue;
        float length = change.length * drawn, alive = here;
        const float decided = smooth(span(t, change.decided, change.decided + 0.35f));
        if (change.fate == Comment) {   // written again: the old line goes, a shorter one comes
            length = t < 7.4f ? length : t < 7.75f ? 110.0f - 82.0f * smooth(span(t, 7.4f, 7.75f)) : 28.0f + 50.0f * smooth(span(t, 7.75f, 8.2f));
            const float again = span(t, 7.4f, 8.2f);
            if (again > 0.0f && again < 1.0f) g.glow({kLeft + length, change.y}, 14.0f, g.accent, 0.5f * here);
        }
        if (change.fate == Undo) {      // put back: it draws itself in again, and what it was falls away as dust
            length *= 1.0f - decided;
            const float falling = span(t, change.decided, change.decided + 1.1f);
            if (falling > 0.0f && falling < 1.0f) {
                g.ring({kMark, change.y}, 7.5f + 12.0f * out_quint(falling), 1.1f, fade(other, (1.0f - falling) * 0.6f * here));
                for (int k = 0; k < 14; ++k) g.dot({kLeft + change.length * hash(k + 5) - 16.0f * falling, change.y + 22.0f * falling * falling * (0.4f + hash(k + 19))}, 0.9f, fade(other, std::sin(falling * kPi) * 0.7f * here));
            }
        }
        const bool kept = change.fate != Undo;
        // What is kept gathers into the next commit.
        const float gather = kept ? in_out(span(t, 10.2f + 0.09f * i, 11.2f + 0.09f * i)) : 0.0f;
        if (gather >= 1.0f) continue;
        const Point from = gather > 0.0f ? bezier(start, {start.x + 96, change.y}, {home.x - 70, home.y}, home, gather) : start;
        length *= 1.0f - gather;
        const Ink ink = kept ? mix(other, g.accent, decided) : other;
        const float looked = unit(1.0f - std::abs(lens_y - change.y) / 9.0f) * lens;
        if (gather <= 0.0f) g.dot({kMark, change.y}, 1.7f + 0.6f * looked, fade(mix(ink, g.accent, looked), alive * (change.fate == Undo ? (1.0f - 0.6f * decided) * (1.0f - smooth(span(t, 10.2f, 11.0f))) : 1.0f)));
        if (length > 0.4f) g.line(from, {from.x + length, from.y}, 2.4f + 0.5f * decided * (kept ? 1.0f : 0.0f), fade(ink, (0.72f + 0.28f * decided) * alive));
        if (gather > 0.0f) g.glow(from, 14.0f, g.accent, 0.5f * std::sin(gather * kPi) * here);
        // Kept: a tick after it, and the lens answers once.
        if (kept && decided > 0.0f && gather <= 0.0f) {
            const float first = smooth(span(decided, 0.0f, 0.5f)), second = smooth(span(decided, 0.4f, 1.0f));
            const Point at{kLeft + length + 12.0f, change.y};
            const Point a{at.x - 3.6f, at.y + 0.3f}, b{at.x - 1.0f, at.y + 2.9f}, c{at.x + 4.0f, at.y - 3.0f};
            g.line(a, blend(a, b, first), 1.6f, fade(g.accent, alive));
            if (second > 0.0f) g.line(b, blend(b, c, second), 1.6f, fade(g.accent, alive));
            const float wave = span(t, change.decided, change.decided + 0.7f);
            if (wave > 0.0f && wave < 1.0f) g.ring({kMark, change.y}, 7.5f + 14.0f * out_quint(wave), 1.2f, fade(g.accent, (1.0f - wave) * 0.8f * here));
        }
    }

    // The commit: a ring closes round it and a tick is drawn.
    if (landed > 0.0f) {
        const float wave = out_quint(span(landed, 0.0f, 0.7f));
        g.glow(home, 34.0f + 20.0f * wave, g.accent, (0.55f - 0.25f * landed) * here);
        g.ring(home, 10.0f + 30.0f * wave, 1.4f, fade(g.accent, (1.0f - wave) * 0.8f * here));
        g.ring(home, 10.5f, 1.8f, fade(g.accent, here), -kPi * 0.5f, -kPi * 0.5f + kTau * smooth(span(landed, 0.0f, 0.45f)));
        const float first = smooth(span(landed, 0.35f, 0.5f)), second = smooth(span(landed, 0.48f, 0.7f));
        const Point a{home.x - 5.0f, home.y + 0.4f}, b{home.x - 1.3f, home.y + 4.0f}, c{home.x + 5.6f, home.y - 4.2f};
        if (first > 0.0f) g.line(a, blend(a, b, first), 2.0f, fade(g.accent, here));
        if (second > 0.0f) g.line(b, blend(b, c, second), 2.0f, fade(g.accent, here));
    } else if (t > 10.2f) {
        g.glow(home, 26.0f, g.accent, 0.4f * smooth(span(t, 10.6f, 11.3f)) * here);
    }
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

// ---- Compare: one task, two ships, the same commit. The task arrives at a commit of the main line
// and parts in two; each ship flies its own lane and leaves its commits along it, one quicker than
// the other. Then both are read side by side, commit against commit; the better lane lights, the
// other falls to dust, and the one kept comes home to the main line as its next commit.
void compare_scene(const Stage& g, float time) {
    constexpr float T = 12.5f, kMain = 95.0f, kTop = 42.0f, kLow = 148.0f, kOut = 150.0f, kEnd = 240.0f;
    const float t = std::fmod(time, T), here = presence(t, T, 0.7f, 0.9f);
    const Point from{52, kMain}, home{318, kMain};
    const Ink line = fade(g.text, 0.7f * here), faint = fade(g.text, 0.3f * here);
    const Ink other = mix(g.text, {g.light ? 0.1f : 1.0f, g.light ? 0.1f : 1.0f, g.light ? 0.1f : 1.0f, 1.0f}, 0.5f);
    const auto lane = [&](float level, float u) -> Point {
        u = unit(u);
        if (u < 0.4f) return bezier(from, {from.x + 52, kMain}, {kOut - 54, level}, {kOut, level}, u / 0.4f);
        return {kOut + (kEnd - kOut) * (u - 0.4f) / 0.6f, level};
    };
    const auto back = [&](float v) { return bezier({kEnd, kTop}, {kEnd + 44, kTop}, {home.x - 44, kMain}, home, unit(v)); };
    struct Side { float level, from, to; int commits; float at[4]; bool kept; };
    static const Side sides[] = {{kTop, 1.0f, 4.3f, 4, {0.50f, 0.64f, 0.80f, 0.94f}, true}, {kLow, 1.0f, 5.1f, 3, {0.54f, 0.74f, 0.92f, 0.0f}, false}};

    const float read = in_out(span(t, 5.4f, 7.2f)), reading = presence(t - 5.3f, 2.3f, 0.3f, 0.4f) * (t > 5.3f && t < 7.6f ? 1.0f : 0.0f);
    const float chosen = smooth(span(t, 7.4f, 8.0f)), lost = smooth(span(t, 7.6f, 9.2f));
    const float coming = in_out(span(t, 8.0f, 10.0f)), landed = span(t, 10.0f, 11.6f);

    // The main line and what was there before; where the kept one will land waits as an empty ring.
    g.line({6, kMain}, {354, kMain}, 1.4f, faint);
    for (const float x : {14.0f, 32.0f}) g.dot({x, kMain}, 2.4f, fade(g.text, 0.5f * here));
    if (landed > 0.0f) g.line(from, blend(from, home, smooth(landed * 2.0f)), 1.6f, fade(g.accent, 0.55f * here * (1.0f - 0.5f * smooth(span(landed, 0.5f, 1.0f)))));
    if (t < 10.0f) g.ring(home, 6.0f, 1.0f, fade(g.text, 0.45f * here), time * 0.5f, time * 0.5f + kTau * 0.8f);
    // The lanes as they are planned: a dotted way out for each, and the way home for the one that is kept.
    for (const auto& side : sides) for (int i = 1; i < 44; ++i) g.dot(lane(side.level, i / 44.0f), 0.7f, fade(g.text, 0.34f * here * (side.kept ? 1.0f : 1.0f - lost)));
    for (int i = 1; i < 22; ++i) g.dot(back(i / 22.0f), 0.7f, fade(g.text, 0.30f * here * chosen));

    // The task comes down the main line and parts in two at the commit.
    const float arrive = span(t, 0.2f, 1.0f);
    if (arrive > 0.0f && arrive < 1.0f) {
        const Point task{6.0f + (from.x - 6.0f) * out_quint(arrive), kMain};
        g.trail([&](float ago) { return Point{task.x - ago * 34.0f, kMain}; }, 1.0f, 14, 2.6f, fade(g.accent, here));
        g.star(task, 6.0f, fade(g.accent, here), 0.8f);
    }
    const float parted = span(t, 1.0f, 2.2f);
    if (parted > 0.0f && parted < 1.0f) g.ring(from, 5.0f + 24.0f * out_quint(parted), 1.3f, fade(g.accent, (1.0f - parted) * 0.8f * here));
    g.glow(from, 22.0f, g.accent, 0.25f * here);
    g.dot(from, 3.6f, fade(mix(g.text, g.accent, 0.6f), here));

    // Reading them side by side: a line goes along both lanes, and each commit is tied to the other lane as it is passed.
    const float read_x = kOut + (kEnd - kOut) * read;
    for (const auto& side : sides) for (int i = 0; i < side.commits; ++i) {
        const float x = lane(side.level, side.at[i]).x;
        const float tied = unit((read_x - x) / 6.0f) * (t > 5.4f ? 1.0f : 0.0f) * (1.0f - chosen);
        if (tied <= 0.0f) continue;
        for (int k = 0; k < 13; ++k) g.dot({x, kTop + (kLow - kTop) * (k + 0.5f) / 13.0f}, 0.6f, fade(g.text, 0.42f * tied * here));
    }
    if (reading > 0.0f) {
        g.line({read_x, kTop - 9}, {read_x, kLow + 9}, 1.2f, fade(g.accent, 0.75f * reading * here));
        g.glow({read_x, kMain}, 30.0f, g.accent, 0.16f * reading * here);
        for (const float y : {kTop - 9.0f, kLow + 9.0f}) g.dot({read_x, y}, 1.8f, fade(g.accent, reading * here));
    }

    // Each ship: its lane as it is flown, its commits as it leaves them, itself.
    for (const auto& side : sides) {
        const float u = (0.35f * span(t, side.from, side.to) + 0.65f * in_out(span(t, side.from, side.to))) * (t >= side.from ? 1.0f : 0.0f);
        const float alive = here * (side.kept ? 1.0f : 1.0f - lost);
        const Ink ink = side.kept ? mix(other, g.accent, 0.35f + 0.65f * chosen) : other;
        if (u > 0.0f) {
            Point last = lane(side.level, 0.0f);
            for (int i = 1; i <= 40; ++i) {
                const Point next = lane(side.level, u * i / 40.0f);
                g.line(last, next, side.kept ? 1.4f + 0.6f * chosen : 1.4f, fade(ink, 0.8f * alive));
                last = next;
            }
        }
        for (int i = 0; i < side.commits; ++i) {
            const float made = unit((u - side.at[i]) * 14.0f);
            if (made <= 0.0f) continue;
            Point at = lane(side.level, side.at[i]);
            if (!side.kept) { at.y += 34.0f * lost * lost * (0.6f + hash(i + 3)); at.x += (hash(i + 11) - 0.5f) * 26.0f * lost; }
            const float passed = unit(1.0f - std::abs(read_x - at.x) / 9.0f) * reading;
            g.dot(at, (2.6f + 1.2f * std::sin(made * kPi)) * (1.0f + 0.5f * passed), fade(mix(ink, g.accent, passed), alive));
            if (made < 1.0f) g.ring(at, 3.0f + 9.0f * made, 1.0f, fade(ink, (1.0f - made) * 0.7f * alive));
            if (side.kept && chosen > 0.0f) g.ring(at, 5.2f, 1.0f, fade(g.accent, 0.55f * chosen * here));
        }
        // Dust, where the one not kept was.
        if (!side.kept && lost > 0.0f && lost < 1.0f) for (int i = 0; i < 16; ++i) {
            const Point p = lane(side.level, 0.45f + 0.55f * hash(i + 20));
            g.dot({p.x + (hash(i + 31) - 0.5f) * 30.0f * lost, p.y + 40.0f * lost * (0.3f + hash(i + 47))}, 0.9f, fade(other, std::sin(lost * kPi) * 0.7f * here));
        }
        if (u <= 0.0f) continue;
        const bool goes_home = side.kept && t >= 8.0f;
        const Point ship = goes_home ? back(coming) : lane(side.level, u);
        if (goes_home && coming >= 1.0f) continue;   // (it is the new commit now)
        if (goes_home) g.trail([&](float ago) { return back(coming - ago); }, 0.30f, 26, 3.0f, fade(g.accent, here));
        else if (u < 1.0f) g.trail([&](float ago) { return lane(side.level, u - ago); }, 0.16f, 22, 3.0f, fade(ink, alive));
        const float idle = u >= 1.0f && !goes_home ? 1.0f + 0.10f * std::sin(time * 2.4f + side.level) : 1.0f;
        g.star(ship, 7.5f * idle * (side.kept ? 1.0f + 0.25f * chosen : 1.0f), fade(ink, alive), side.kept ? 0.6f + 0.4f * chosen : 0.5f * (1.0f - lost));
    }
    // The better one is chosen: its ship answers.
    if (chosen > 0.0f && t < 8.4f) {
        const float wave = span(t, 7.4f, 8.4f);
        g.ring({kEnd, kTop}, 8.0f + 22.0f * out_quint(wave), 1.4f, fade(g.accent, (1.0f - wave) * 0.85f * here));
    }
    // Home: it becomes the main line's next commit.
    if (landed > 0.0f) {
        const float wave = out_quint(span(landed, 0.0f, 0.7f));
        g.glow(home, 34.0f + 20.0f * wave, g.accent, (0.55f - 0.25f * landed) * here);
        g.ring(home, 9.0f + 30.0f * wave, 1.4f, fade(g.accent, (1.0f - wave) * 0.8f * here));
        g.ring(home, 9.5f, 1.8f, fade(g.accent, here), -kPi * 0.5f, -kPi * 0.5f + kTau * smooth(span(landed, 0.0f, 0.45f)));
        const float first = smooth(span(landed, 0.35f, 0.5f)), second = smooth(span(landed, 0.48f, 0.7f));
        const Point a{home.x - 4.6f, home.y + 0.4f}, b{home.x - 1.2f, home.y + 3.6f}, c{home.x + 5.0f, home.y - 3.8f};
        if (first > 0.0f) g.line(a, blend(a, b, first), 2.0f, fade(g.accent, here));
        if (second > 0.0f) g.line(b, blend(b, c, second), 2.0f, fade(g.accent, here));
    }
    static_cast<void>(line);
}

// ---- Remote: a dish follows a satellite across the sky and takes the signal.
void remote_scene(const Stage& g, float time) {
    // Two worlds: this computer and the other. The other sends its link across the dark, this one answers,
    // a way is drawn from both ends and locked where they meet, and then work goes over and comes back.
    constexpr float T = 13.0f, kR = 27.0f;
    const float t = std::fmod(time, T), here = presence(t, T, 0.7f, 0.9f);
    const Point near_world{58, 112}, far_world{302, 112};
    const Point from{near_world.x + 21, near_world.y - 17}, to{far_world.x - 21, far_world.y - 17};
    const auto way = [&](float u) { return bezier(from, {from.x + 52, 22}, {to.x - 52, 22}, to, unit(u)); };
    const float paired = smooth(span(t, 6.3f, 7.0f)), awake = 0.32f + 0.68f * smooth(span(t, 6.6f, 8.4f));

    // The worlds. The far one sleeps until it is reached.
    g.globe(near_world, kR, time * 0.10f, fade(g.text, 0.9f * here));
    g.globe(far_world, kR, -time * 0.08f, fade(mix(g.text, g.accent, 0.55f * paired), awake * here));
    g.dot({near_world.x, near_world.y + kR + 9}, 1.2f, fade(g.text, 0.5f * here));
    for (int i = -1; i <= 1; ++i) g.dot({far_world.x + 5.0f * i, far_world.y + kR + 9}, 1.0f, fade(g.text, 0.35f * awake * here));

    // The far world shows where it is: a beacon, three times.
    const float beacon = span(t, 1.0f, 2.6f);
    if (beacon > 0.0f && beacon < 1.0f) {
        const float beat = std::fmod(beacon * 3.0f, 1.0f);
        g.ring(to, 3.0f + 16.0f * out_quint(beat), 1.3f, fade(g.accent, (1.0f - beat) * 0.85f * here));
        g.dot(to, 2.2f, fade(g.accent, here));
    }
    // Its link crosses over.
    const float link = span(t, 2.3f, 4.0f);
    if (link > 0.0f && link < 1.0f) {
        const auto at = [&](float v) { return way(1.0f - in_out(unit(v))); };
        g.trail([&](float ago) { return at(link - ago); }, 0.22f, 22, 2.6f, fade(g.accent, here));
        g.star(at(link), 6.5f, fade(g.accent, here), 0.8f);
    }
    // This one takes it and answers.
    const float taken = span(t, 4.0f, 5.0f);
    if (taken > 0.0f && taken < 1.0f) g.ring(from, 4.0f + 22.0f * out_quint(taken), 1.4f, fade(g.accent, (1.0f - taken) * 0.85f * here));

    // The way: dotted from both ends until the two meet, then one line.
    const float reach = in_out(span(t, 4.4f, 6.2f)) * 0.5f;
    if (reach > 0.0f) {
        for (int i = 0; i <= 60; ++i) {
            const float u = i / 60.0f, side = std::min(u, 1.0f - u);
            if (side > reach) continue;
            g.dot(way(u), 0.9f, fade(mix(g.text, g.accent, 0.5f), 0.75f * (1.0f - paired) * here));
        }
        for (const float u : {reach, 1.0f - reach}) if (reach < 0.5f) g.dot(way(u), 2.0f, fade(g.accent, here));
    }
    if (paired > 0.0f) {
        Point last = way(0.0f);
        for (int i = 1; i <= 60; ++i) {
            const Point next = way(i / 60.0f);
            g.line(last, next, 1.7f, fade(g.accent, 0.8f * paired * here));
            last = next;
        }
        for (const Point end : {from, to}) g.dot(end, 2.6f, fade(g.accent, paired * here));
    }
    // Where they meet: a ring closes round the join and a tick is drawn in it.
    const Point join = way(0.5f);
    const float met = span(t, 6.1f, 7.4f);
    if (met > 0.0f) {
        const float wave = out_quint(span(met, 0.0f, 0.7f));
        g.glow(join, 26.0f + 14.0f * wave, g.accent, (0.5f - 0.2f * met) * here);
        g.dot(join, 8.6f, {g.ground.r, g.ground.g, g.ground.b, here});
        if (met < 1.0f) g.ring(join, 9.0f + 24.0f * wave, 1.3f, fade(g.accent, (1.0f - wave) * 0.8f * here));
        g.ring(join, 8.6f, 1.7f, fade(g.accent, here), -kPi * 0.5f, -kPi * 0.5f + kTau * smooth(span(met, 0.0f, 0.45f)));
        const float first = smooth(span(met, 0.35f, 0.5f)), second = smooth(span(met, 0.48f, 0.72f));
        const Point a{join.x - 4.0f, join.y + 0.3f}, b{join.x - 1.1f, join.y + 3.2f}, c{join.x + 4.4f, join.y - 3.3f};
        if (first > 0.0f) g.line(a, blend(a, b, first), 1.8f, fade(g.accent, here));
        if (second > 0.0f) g.line(b, blend(b, c, second), 1.8f, fade(g.accent, here));
    }
    // Work goes over; what it made comes back; the far world answers each arrival.
    for (int i = 0; i < 3; ++i) {
        const float out = span(t, 7.5f + 1.2f * i, 8.8f + 1.2f * i), back = span(t, 8.9f + 1.2f * i, 10.2f + 1.2f * i);
        if (out > 0.0f && out < 1.0f) {
            const auto at = [&](float v) { return way(in_out(unit(v))); };
            g.trail([&](float ago) { return at(out - ago); }, 0.2f, 16, 2.2f, fade(g.accent, here));
            g.dot(at(out), 2.6f, fade(g.accent, here));
        }
        const float arrived = span(t, 8.8f + 1.2f * i, 9.6f + 1.2f * i);
        if (arrived > 0.0f && arrived < 1.0f) g.ring(far_world, kR + 3.0f + 14.0f * out_quint(arrived), 1.2f, fade(g.accent, (1.0f - arrived) * 0.7f * here));
        if (back > 0.0f && back < 1.0f) {
            const auto at = [&](float v) { return way(1.0f - in_out(unit(v))); };
            g.trail([&](float ago) { return at(back - ago); }, 0.2f, 16, 2.0f, fade(g.text, 0.9f * here));
            g.star(at(back), 4.6f, fade(mix(g.text, g.accent, 0.3f), here), 0.6f);
        }
        // (and what was made there stays, as a light on it)
        const float made = smooth(span(t, 8.8f + 1.2f * i, 9.3f + 1.2f * i));
        if (made > 0.0f) g.star({far_world.x - 11.0f + 11.0f * i, far_world.y - 6.0f + 7.0f * (i % 2)}, 4.2f * made, fade(g.accent, here), 0.7f);
    }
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

// ---- Alerts: a light on a small world looks round the dark; whatever it finds sends word home.
void alerts_scene(const Stage& g, float time) {
    const Point lamp{180, 58}, world{180, 144};
    constexpr float kSpeed = 0.80f, kGlobe = 35.0f, kTravel = 1.5f;
    const float turned = time * kSpeed - 0.9f;
    // The plane the light turns in, seen a little from above and leaning with the pointer.
    const float depth = 46.0f * (1.0f + g.pitch * 1.6f);
    const auto out = [&](float angle, float far) -> Point {
        const float z = std::sin(angle), near = 1.0f - 0.16f * z;
        return {lamp.x + far * std::cos(angle) * near, lamp.y - depth * (far / 150.0f) * z * near, z};
    };
    const auto since = [&](float angle) { const float a = std::fmod(turned - angle, kTau); return (a < 0.0f ? a + kTau : a) / kSpeed; };

    // The sky, brighter where the light has just been.
    for (int i = 0; i < 46; ++i) {
        const float angle = hash(i * 5 + 1) * kTau, far = 46.0f + 118.0f * hash(i * 5 + 2);
        auto p = out(angle, far);
        p.y += (hash(i * 5 + 3) - 0.5f) * 34.0f;
        if (std::hypot(p.x - world.x, p.y - world.y) < kGlobe + 5.0f) continue;
        const float seen = std::exp(-since(angle) * 1.5f), size = 0.6f + 0.9f * hash(i * 5 + 4);
        g.dot(p, size * (1.0f + 0.5f * seen), fade(mix(g.text, g.accent, seen), 0.30f + 0.65f * seen));
    }
    for (int i = 0; i < 120; i += 2) {
        const auto a = out(kTau * i / 120.0f, 138.0f), b = out(kTau * (i + 0.9f) / 120.0f, 138.0f);
        if (a.y < world.y - kGlobe || std::abs(a.x - world.x) > kGlobe) g.line(a, b, 1.0f, fade(g.text, a.z < 0.0f ? 0.42f : 0.22f));
    }

    // The beam: thin sheets of light laid over one another, so it fades out and has soft sides.
    const auto beam = [&](float angle, float strength) {
        const auto end = out(angle, 164.0f);
        const float dx = end.x - lamp.x, dy = end.y - lamp.y, length = std::hypot(dx, dy);
        if (length < 1.0f) return;
        const float wide = (15.0f + 5.0f * std::max(0.0f, -end.z)) * length / 150.0f + 2.0f, side = smooth(span(length, 30.0f, 110.0f));
        constexpr int kSheets = 26;
        for (int i = 1; i <= kSheets; ++i) {
            const float share = static_cast<float>(i) / kSheets, open = wide * share * (0.45f + 0.55f * hash(i + 60));
            const float x = lamp.x + dx * share, y = lamp.y + dy * share, nx = -dy / length * open, ny = dx / length * open;
            const float alpha = g.accent.a * strength * (0.35f + 0.65f * side) * 0.058f * (1.04f - share) * (g.light ? 1.5f : 1.0f);
            Rdraw_triangle(g.painter, g.x(lamp.x), g.y(lamp.y), g.x(x + nx), g.y(y + ny), g.x(x - nx), g.y(y - ny), g.accent.r, g.accent.g, g.accent.b, alpha);
        }
    };
    const bool ahead = std::sin(turned) < 0.0f;   // the beam that looks this way is drawn over the tower
    beam(ahead ? turned + kPi : turned, ahead ? 0.45f : 1.0f);

    // The world, and the tower on it.
    g.globe(world, kGlobe, time * 0.22f, g.text);
    const float foot = world.y - kGlobe + 1.5f, top = lamp.y + 8.0f;
    const float facing = std::cos(turned);
    for (float y = top; y < foot; y += 0.8f) {
        const float down = (y - top) / (foot - top), half = 3.6f + 3.4f * down * (0.6f + 0.4f * down);
        g.line({180 - half, y}, {180 + half, y}, 1.0f, {g.ground.r, g.ground.g, g.ground.b, 1.0f});
        const bool band = std::fmod(down * 2.5f, 1.0f) < 0.5f;
        g.line({180 - half, y}, {180 + half, y}, 1.0f, fade(g.text, band ? 0.86f : 0.26f));
        g.line({180 + half * 0.25f, y}, {180 + half, y}, 1.0f, {g.ground.r, g.ground.g, g.ground.b, 0.30f});
    }
    g.line({174.6f, top}, {185.4f, top}, 1.8f, fade(g.text, 0.95f));
    for (const float x : {175.2f, 184.8f}) g.line({x, top}, {x, top - 3.2f}, 0.9f, fade(g.text, 0.7f));
    for (const float x : {176.6f, 183.4f}) g.line({x, top - 1}, {x, lamp.y - 5}, 1.0f, fade(g.text, 0.8f));
    for (int i = 0; i < 6; ++i) g.line({180 - 5.2f + 0.95f * i, lamp.y - 5.6f - 0.9f * i}, {180 + 5.2f - 0.95f * i, lamp.y - 5.6f - 0.9f * i}, 1.2f, fade(g.text, 0.95f));
    g.line({180, lamp.y - 10}, {180, lamp.y - 14.5f}, 1.0f, fade(g.text, 0.8f));

    // Those out there: each is found as the light passes, answers, and its word comes home.
    struct Away { float angle, far; };
    static constexpr Away kAway[] = {{0.42f, 138.0f}, {2.62f, 138.0f}, {3.78f, 138.0f}, {5.62f, 138.0f}};
    float arrived = 0.0f;
    for (int i = 0; i < 4; ++i) {
        const auto& one = kAway[i];
        auto p = out(one.angle, one.far);
        p.y += 1.6f * std::sin(time * 0.9f + i * 1.7f);
        const float age = since(one.angle), lit = smooth(age / 0.12f) * std::exp(-std::max(0.0f, age - 1.2f) * 0.8f);
        const Ink body = mix(fade(g.text, 0.85f), g.accent, lit);
        g.glow(p, 20.0f, g.accent, 0.75f * lit);
        for (const float side : {-1.0f, 1.0f}) g.line({p.x + side * 4.6f, p.y - 2.2f}, {p.x + side * 4.6f, p.y + 2.2f}, 3.0f, fade(body, 0.7f));
        g.line({p.x - 4, p.y}, {p.x + 4, p.y}, 1.1f, body);
        g.dot(p, 2.5f, body);
        const float wave = span(age, 0.0f, 1.3f);
        if (wave < 1.0f) g.ring(p, 5 + 17 * out_quint(wave), 1.3f, fade(g.accent, (1.0f - wave) * 0.9f));
        // (over the top, the way a thing thrown comes down)
        const Point lift{(p.x + lamp.x) * 0.5f, std::min(p.y, lamp.y) - 34.0f};
        const auto way = [&](float at) { return bezier(p, blend(p, lift, 0.8f), blend(lamp, lift, 0.8f), lamp, unit(at)); };
        const float at = (age - 0.35f) / kTravel;
        if (at > 0.0f && at < 1.0f) {
            const float u = in_out(at);
            g.trail([&](float ago) { return way(u - ago); }, 0.30f, 22, 2.2f, fade(g.accent, 0.9f));
            g.star(way(u), 5.5f * smooth(at / 0.15f), g.accent, 0.9f);
        }
        const float home = age - 0.35f - kTravel;
        if (home > 0.0f) arrived = std::max(arrived, std::exp(-home * 2.4f));
        if (home > 0.0f && home < 1.2f) g.ring(lamp, 6 + 20 * out_quint(home / 1.2f), 1.3f, fade(g.accent, (1.0f - home / 1.2f) * 0.8f));
    }

    // The lamp: it flares as it looks at you, and when word comes in.
    beam(ahead ? turned : turned + kPi, ahead ? 1.0f : 0.45f);
    const float eye = std::pow(std::max(0.0f, -std::sin(turned)), 10.0f) * (1.0f - std::abs(facing));
    g.glow(lamp, 24.0f + 22.0f * eye, g.accent, 0.55f + 0.45f * std::max(eye, arrived));
    g.star(lamp, 7.5f + 11.0f * eye + 5.0f * arrived, g.accent, 0.5f);
    g.dot(lamp, 2.6f + 0.8f * arrived, mix(g.accent, {1, 1, 1, g.accent.a}, g.light ? 0.0f : 0.55f));
}

// ---- A page that does not answer: its moons still go round, and look for the world that was there.
void lost_scene(const Stage& g, float time) {
    const Point centre{180, 95};
    g.orbit_line(centre, 128, 0.34f, -0.16f, 1.1f, fade(g.text, 0.42f), false);
    g.orbit_line(centre, 82, 0.34f, -0.16f, 1.1f, fade(g.text, 0.34f), false);
    // Where it was: an outline in pieces, turning slowly, that now and then is almost there again.
    const float near = std::pow(0.5f + 0.5f * std::sin(time * 0.9f - 1.2f), 4.0f);
    g.glow(centre, 58.0f, g.accent, 0.06f + 0.16f * near);
    for (int i = 0; i < 18; ++i) {
        const float a = kTau * i / 18.0f + time * 0.10f;
        g.ring(centre, 33, 1.5f, fade(mix(g.text, g.accent, near), 0.45f + 0.35f * near), a, a + 0.19f);
    }
    for (int i = 0; i < 14; ++i) {
        const float drift = std::fmod(time * 0.05f + hash(i + 7), 1.0f), a = hash(i) * kTau + time * 0.12f, r = 6.0f + 24.0f * drift;
        g.dot({centre.x + r * std::cos(a), centre.y + r * std::sin(a)}, 0.7f + 0.6f * hash(i + 31), fade(g.text, 0.6f * std::sin(drift * kPi)));
    }
    struct Moon { float radius, speed, start, size; bool mine; };
    static const Moon moons[] = {{128, 0.50f, 2.4f, 4.6f, true}, {82, -0.72f, 0.6f, 3.0f, false}};
    for (const auto& m : moons) {
        const auto place = [&](float ago) { return g.orbit(centre, m.radius, m.start + m.speed * (time - ago), 0.34f, -0.16f); };
        const Ink c = m.mine ? g.accent : fade(g.text, 0.95f);
        g.trail(place, 1.5f, 26, m.size * 0.6f, fade(c, 0.7f));
        const auto p = place(0.0f);
        g.glow(p, m.size * 4.0f, c, m.mine ? 0.7f : 0.2f);
        g.dot(p, m.size * unit(1.0f - p.z * 0.0015f), c);
        // It calls towards the middle, and nothing comes back.
        if (!m.mine) continue;
        const float call = turn(time, 2.6f), toward = std::atan2(centre.y - p.y, centre.x - p.x);
        g.ring(p, 8 + 46 * call, 1.2f, fade(g.accent, 0.55f * std::sin(call * kPi)), toward - 0.34f, toward + 0.34f);
    }
    g.orbit_line(centre, 128, 0.34f, -0.16f, 1.2f, fade(g.text, 0.5f), true);
    g.orbit_line(centre, 82, 0.34f, -0.16f, 1.2f, fade(g.text, 0.42f), true);
}

// ---- Automata: a heart of stars. They come out of the dark and gather into it, are joined, and it
// beats: two strokes and a rest. With each beat the star at its middle flares, its works turn a notch,
// and a light runs out along every line to the stars at its edge. Asleep it beats half as fast, dimly.
constexpr int kRim = 16, kInner = 8;
constexpr int kHeartStars = kRim + 2 * kInner + 2 + 4;
struct Heart {
    std::array<Point, kHeartStars> stars{};
    struct Join { int a, b, level; };
    std::vector<Join> joins;
};
const Heart& heart_shape() {
    static const Heart heart = [] {
        Heart h;
        const auto curve = [](float t) {
            const float sn = std::sin(t);
            return Point{16.0f * sn * sn * sn, -(13.0f * std::cos(t) - 5.0f * std::cos(2 * t) - 2.0f * std::cos(3 * t) - std::cos(4 * t)) - 2.5f, 0.0f};
        };
        constexpr float k = 4.3f;
        for (int i = 0; i < kRim; ++i) { const auto p = curve(kTau * (i + 0.5f) / kRim); h.stars[static_cast<size_t>(i)] = {p.x * k, p.y * k, 0.0f}; }
        for (int side = 0; side < 2; ++side) for (int i = 0; i < kInner; ++i) {
            const auto p = curve(kTau * (i + 0.5f) / kInner);
            h.stars[static_cast<size_t>(kRim + side * kInner + i)] = {p.x * k * 0.56f, p.y * k * 0.56f - 3.0f, side == 0 ? -30.0f : 30.0f};
        }
        const int front = kRim + 2 * kInner, back = front + 1, vessel = back + 1;
        h.stars[static_cast<size_t>(front)] = {0.0f, -4.0f, -44.0f};
        h.stars[static_cast<size_t>(back)] = {0.0f, -4.0f, 44.0f};
        // the great vessel: up from its crown and over
        const Point arch[4] = {{6.0f, -52.0f, -6.0f}, {12.0f, -78.0f, -4.0f}, {34.0f, -86.0f, 4.0f}, {50.0f, -70.0f, 10.0f}};
        for (int i = 0; i < 4; ++i) h.stars[static_cast<size_t>(vessel + i)] = arch[i];
        for (int side = 0; side < 2; ++side) {
            const int ring = kRim + side * kInner, middle = side == 0 ? front : back;
            for (int i = 0; i < kInner; ++i) {
                h.joins.push_back({middle, ring + i, 0});
                h.joins.push_back({ring + i, ring + (i + 1) % kInner, 1});
                h.joins.push_back({ring + i, 2 * i, 1});
                h.joins.push_back({ring + i, 2 * i + 1, 1});
            }
        }
        for (int i = 0; i < kRim; ++i) h.joins.push_back({i, (i + 1) % kRim, 2});
        h.joins.push_back({kRim, vessel, 1});
        for (int i = 0; i < 3; ++i) h.joins.push_back({vessel + i, vessel + i + 1, 2});
        return h;
    }();
    return heart;
}

void heart_scene(const Stage& g, float time, bool awake) {
    const auto& heart = heart_shape();
    const Point centre{180, 104};
    const float life = awake ? 1.0f : 0.55f;
    const float phase = std::fmod(time * (awake ? 0.72f : 0.34f), 1.0f);
    const auto stroke = [](float p, float at, float wide) { const float d = (p - at) / wide; return std::exp(-d * d); };
    const float gathered = smooth(span(time, 1.6f, 2.6f));
    const float pulse = (stroke(phase, 0.08f, 0.045f) + 0.6f * stroke(phase, 0.26f, 0.055f)) * gathered;
    const float size = 1.0f + 0.075f * pulse * life;
    const float yaw = 0.55f * std::sin(time * 0.33f) + 0.25f;
    std::array<Point, kHeartStars> at{};
    for (int i = 0; i < kHeartStars; ++i) {
        const float go = in_out(span(time, hash(i) * 0.8f, 1.6f + hash(i) * 0.8f));
        const Point from{(hash(i + 7) - 0.5f) * 460, (hash(i + 31) - 0.5f) * 240, (hash(i + 57) - 0.5f) * 260};
        Point p = blend(from, heart.stars[static_cast<size_t>(i)], go);
        p.y += std::sin(go * kPi) * 22.0f * (hash(i + 90) - 0.5f);
        at[static_cast<size_t>(i)] = g.see({(p.x * std::cos(yaw) + p.z * std::sin(yaw)) * size, p.y * size, (-p.x * std::sin(yaw) + p.z * std::cos(yaw)) * size}, centre);
    }
    // Its lines, the far ones fainter; and the beat's light going out along them.
    const float count = static_cast<float>(heart.joins.size());
    for (size_t i = 0; i < heart.joins.size(); ++i) {
        const auto& join = heart.joins[i];
        const float drawn = smooth(span(time, 1.5f + 1.3f * static_cast<float>(i) / count, 2.0f + 1.3f * static_cast<float>(i) / count));
        if (drawn <= 0.0f) continue;
        const auto &a = at[static_cast<size_t>(join.a)], &b = at[static_cast<size_t>(join.b)];
        const float near = unit(0.62f - (a.z + b.z) * 0.0045f);
        g.line(a, blend(a, b, drawn), 1.1f, fade(g.text, (0.30f + 0.30f * near) * (0.75f + 0.25f * life)));
        const float run = (phase - 0.08f) * 4.2f - static_cast<float>(join.level) * 0.8f;
        if (drawn > 0.99f && run > 0.0f && run < 1.0f) {
            g.line(blend(a, b, std::max(0.0f, run - 0.35f)), blend(a, b, run), 1.5f, fade(g.accent, std::sin(run * kPi) * 0.8f * life * near));
            g.dot(blend(a, b, run), 1.6f, fade(g.accent, std::sin(run * kPi) * life));
        }
    }
    // Its works, at the middle: two rings of teeth that turn against one another, a notch a beat.
    const Point core = g.see({0.0f, -4.0f * size, 0.0f}, centre);
    const float notch = (std::floor(time * (awake ? 0.72f : 0.34f)) + smooth(span(phase, 0.05f, 0.30f))) * kTau / 12.0f;
    for (int ring = 0; ring < 2; ++ring) {
        const float radius = (ring == 0 ? 17.0f : 26.0f) * size, way = ring == 0 ? 1.0f : -0.6f;
        const int teeth = ring == 0 ? 12 : 18;
        g.ring(core, radius, 1.0f, fade(g.text, 0.42f * gathered));
        for (int i = 0; i < teeth; ++i) {
            const float a = notch * way + kTau * static_cast<float>(i) / teeth;
            g.line({core.x + radius * std::cos(a), core.y + radius * std::sin(a)}, {core.x + (radius + 3.2f) * std::cos(a), core.y + (radius + 3.2f) * std::sin(a)}, 1.2f, fade(g.text, 0.5f * gathered));
        }
    }
    // What each beat says into the quiet.
    for (int i = 0; i < 2; ++i) {
        const float gone = std::fmod(phase - 0.08f - 0.18f * static_cast<float>(i) + 1.0f, 1.0f);
        if (gone < 0.6f) g.ring(core, (10.0f + 150.0f * gone) * (i == 0 ? 1.0f : 0.8f), 1.0f, fade(g.accent, (1.0f - gone / 0.6f) * (1.0f - gone / 0.6f) * 0.45f * life * gathered));
    }
    for (int i = 0; i < kHeartStars; ++i) {
        const auto& p = at[static_cast<size_t>(i)];
        const float near = unit(0.68f - p.z * 0.005f), twinkle = 0.85f + 0.15f * std::sin(time * 1.9f + i * 1.3f);
        const bool mine = i % 7 == 3;
        g.star(p, (mine ? 5.6f : 3.8f) * (0.55f + 0.7f * near) * twinkle * (1.0f + 0.25f * pulse), fade(mine ? g.accent : mix(g.text, g.accent, 0.35f * pulse * life), (0.35f + 0.65f * near) * smooth(time / 0.8f)), mine ? 0.6f : 0.22f);
    }
    // The star at its middle: itself.
    g.glow(core, 46.0f + 26.0f * pulse, g.accent, (0.30f + 0.45f * pulse) * life * smooth(time / 1.2f));
    g.star(core, (10.0f + 5.5f * pulse) * (0.6f + 0.4f * gathered), fade(g.accent, smooth(time / 1.0f) * (0.7f + 0.3f * life)), 0.9f);
}
void automata_scene(const Stage& g, float time) { heart_scene(g, time, true); }
void automata_asleep_scene(const Stage& g, float time) { heart_scene(g, time, false); }

struct Scene { const char* kind; void (*paint)(const Stage&, float); float still; };
// `still`: the moment that says it best, for those who asked for less motion.
constexpr Scene kScenes[] = {
    {"review", review_scene, 6.3f}, {"mission", mission_scene, 4.3f}, {"worktrees", worktrees_scene, 7.5f},
    {"knowledge", knowledge_scene, 4.9f}, {"proposal", proposal_scene, 6.4f}, {"notes", notes_scene, 7.9f},
    {"compare", compare_scene, 6.5f}, {"remote", remote_scene, 9.4f}, {"files", files_scene, 0.6f},
    {"runs", runs_scene, 4.6f}, {"automata", automata_scene, 3.63f}, {"automata.asleep", automata_asleep_scene, 3.63f}, {"alerts", alerts_scene, 2.45f}, {"lost", lost_scene, 1.6f}, {"orbit", orbit_scene, 2.0f},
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

void paint_heart_mark(Rid widget, RPainter* painter, float width, float height, const SceneView& view, bool awake) {
    auto stage = stage_for(widget, painter, view);
    stage.s = std::min(width, height) / 168.0f;
    stage.ox = width * 0.5f - 180.0f * stage.s;
    stage.oy = height * 0.5f - 104.0f * stage.s;
    stage.bold = 1.9f;
    stage.yaw = stage.pitch = 0.0f;
    heart_scene(stage, view.still ? 3.63f : view.time + 6.0f, awake);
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
        Rdraw_line(painter, x - 0.01f, y, x + 0.01f, y, 0.9f + size * 1.7f, text.r, text.g, text.b, text.a * alpha * wave);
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

// ---- A new project, born.
namespace {

// Moving along the tilted disc everything of a project turns in. `radius` is a share of the scene's
// size; z is under zero on the near half.
struct Disc {
    Point centre;
    float size;
    Point at(float radius, float angle) const {
        constexpr float kTilt = -0.24f;
        const float a = std::cos(angle) * radius * size, b = std::sin(angle) * radius * (0.50f + (radius - 0.20f) * 0.43f) * size;
        return {centre.x + a * std::cos(kTilt) - b * std::sin(kTilt), centre.y + a * std::sin(kTilt) + b * std::cos(kTilt), -std::sin(angle)};
    }
};
constexpr float kRings[] = {0.21f, 0.32f, 0.43f}, kPlaces[] = {3.58f, -0.66f, 2.06f};

// A tail in one piece: joined corner to corner, since lines with round ends show a bead at every joint.
template <class At>
void ribbon(const Stage& g, At at, float length, int pieces, float w, Ink c) {
    if (c.a <= 0.004f) return;
    Point left{}, right{};
    for (int i = 0; i <= pieces; ++i) {
        const float share = static_cast<float>(i) / pieces;
        const Point here = at(length * share), ahead = at(length * (share + 1.0f / pieces));
        float dx = ahead.x - here.x, dy = ahead.y - here.y;
        const float far = std::hypot(dx, dy);
        if (far < 0.01f) return;
        dx /= far;
        dy /= far;
        const float half = w * 0.5f * (1.0f - 0.85f * share);
        const Point l{here.x - dy * half, here.y + dx * half}, r{here.x + dy * half, here.y - dx * half};
        if (i > 0) {
            const Ink k = fade(c, (1.0f - share) * (1.0f - share));
            Rdraw_triangle(g.painter, g.x(left.x), g.y(left.y), g.x(right.x), g.y(right.y), g.x(l.x), g.y(l.y), k.r, k.g, k.b, k.a);
            Rdraw_triangle(g.painter, g.x(right.x), g.y(right.y), g.x(r.x), g.y(r.y), g.x(l.x), g.y(l.y), k.r, k.g, k.b, k.a);
        }
        left = l;
        right = r;
    }
}

// A world still on paper: its outline, and the lines of its globe turning.
void blueprint(const Stage& g, Point p, float radius, float spin, Ink c, float strength) {
    const float w = radius > 24.0f ? 1.1f : 0.9f;
    const int steps = radius > 24.0f ? 18 : 9;
    for (int k = 0; k < 6; ++k) {
        const float longitude = std::fmod(spin + kPi * k / 6.0f, kPi) - kPi * 0.5f, wide = std::sin(longitude), facing = std::cos(longitude);
        Point last{p.x, p.y - radius};
        for (int i = 1; i <= steps; ++i) {
            const float latitude = -kPi * 0.5f + kPi * static_cast<float>(i) / steps;
            const Point next{p.x + radius * std::cos(latitude) * wide, p.y + radius * std::sin(latitude)};
            g.line(last, next, w, fade(c, strength * 0.55f * facing));
            last = next;
        }
    }
    for (const float at : {-0.5f, 0.0f, 0.5f}) {
        const float half = radius * std::sqrt(1.0f - at * at), sag = radius * 0.16f;
        Point last{p.x - half, p.y + at * radius};
        for (int i = 1; i <= steps; ++i) {
            const float a = kPi - kPi * static_cast<float>(i) / steps;
            const Point next{p.x + half * std::cos(a), p.y + at * radius + sag * std::sin(a)};
            g.line(last, next, w, fade(c, strength * 0.34f));
            last = next;
        }
    }
    g.ring(p, radius, radius > 24.0f ? 1.6f : 1.5f, fade(c, strength));
}

// A world that is there, lit from the middle of its system.
void lit_world(const Stage& g, Point p, float radius, Point sun, Ink c, float strength) {
    const float dx = sun.x - p.x, dy = sun.y - p.y, far = std::max(1.0f, std::hypot(dx, dy));
    g.glow(p, radius * 4.2f, c, 0.75f * strength);
    const Ink shade = mix(g.ground, c, 0.42f), bright = mix(c, g.light ? c : Ink{1.0f, 1.0f, 1.0f, 1.0f}, 0.45f);
    g.dot(p, radius, fade({shade.r, shade.g, shade.b, 1.0f}, strength));
    for (int i = 1; i <= 6; ++i) {
        const float t = static_cast<float>(i) / 6.0f;
        g.dot({p.x + dx / far * radius * 0.46f * t, p.y + dy / far * radius * 0.46f * t}, radius * (1.0f - 0.54f * t), fade(mix(shade, bright, t), strength * 0.5f));
    }
    g.ring(p, radius, 1.2f, fade(c, strength));
}

} // namespace

void paint_project_scene(Rid widget, RPainter* painter, float width, float height, const ProjectScene& scene, const SceneView& view, ProjectSky& sky) {
    using Moment = ProjectScene::Moment;
    auto g = stage_for(widget, painter, view);
    g.ox = g.oy = 0.0f;
    const Ink words = role(widget, R_COLOR_TEXT), grey = g.text, light = g.accent;
    const bool drafting = scene.moment == Moment::Drafting, stopped = scene.moment == Moment::Stopped, working = scene.moment == Moment::Making;

    // Its own clock: a view that opens anew goes on from where the last one was.
    const float tick = view.time >= sky.seen ? std::min(view.time - sky.seen, 0.1f) : 0.0f;
    sky.seen = view.time;
    sky.clock += tick;
    const float now = sky.clock;
    const auto since = [&](float moment) { return view.still ? 99.0f : moment < 0.0f ? -1.0f : now - moment; };
    if (drafting) {
        sky.formed = sky.ready = -1.0f;
        for (auto& came : sky.came) came = -1.0f;
        for (auto& name : sky.names) name.clear();
    } else if (sky.formed < 0.0f) sky.formed = now;
    if (!drafting) for (size_t i = 0; i < 3; ++i) {
        const auto name = i < scene.parts.size() ? scene.parts[i] : std::string();
        if (name == sky.names[i]) continue;
        // All of them arrive one after the other; a part an answer changed arrives alone.
        sky.came[i] = std::max(now, sky.formed + 0.7f + 0.45f * static_cast<float>(i));
        sky.names[i] = name;
    }
    if (scene.moment == Moment::Ready) { if (sky.ready < 0.0f) sky.ready = now + (sky.built < 0.9f ? 2.2f : 0.0f); }
    else sky.ready = -1.0f;
    if (sky.deeds < 0 || scene.deeds < sky.deeds) sky.deeds = scene.deeds;
    if (!view.still && sky.deeds < scene.deeds && now - sky.lights[(sky.next_light + 5) % 6] > 0.28f && since(sky.formed) > 3.6f) {
        sky.lights[sky.next_light] = now;
        sky.next_light = (sky.next_light + 1) % 6;
        ++sky.deeds;
        if (scene.deeds - sky.deeds > 6) sky.deeds = scene.deeds - 6;
    }
    const float wanted = drafting ? 0.0f : scene.built;
    if (view.still) sky.built = wanted;
    else if (since(sky.formed) > 2.4f || wanted < sky.built) sky.built += (wanted - sky.built) * (1.0f - std::exp(-tick * 0.9f));

    const float size = std::min(width * 1.04f, height * (drafting ? 1.75f : 1.42f)), born = drafting ? 0.0f : since(sky.formed);
    const bool large = size > 420.0f;
    const Disc disc{{width * 0.5f, height * 0.47f}, size};
    const Point core = disc.centre;
    const float form = drafting ? 0.0f : in_out(born / 2.4f), radius = size * (large ? 0.066f : 0.072f);
    const float quiet = stopped ? 0.45f : 1.0f;

    g.glow(core, size * 0.36f, light, (g.light ? 0.10f : 0.13f) * quiet);

    // Where the names stand: what is behind them keeps out of the way, so they need no patch.
    struct Room { float x0, y0, x1, y1; } rooms[4];
    int taken = 0;
    const auto reserve = [&](const std::string& said, Rid face, float points, float x, float y) {
        if (said.empty()) return;
        float w = 0.0f, h = 0.0f;
        Rfont_measure_text(face, points, said.c_str(), &w, &h);
        x = std::clamp(x - w * 0.5f, 4.0f, std::max(4.0f, width - w - 4.0f));
        rooms[taken++] = {x - 5.0f, y, x + w + 5.0f, y + h};
    };
    const auto world_radius = [&](int i) { return (large ? 12.5f : 8.5f) + static_cast<float>((i + 1) % 3) * (large ? 2.0f : 0.9f); };
    if (!drafting && born > 1.9f) reserve(scene.name, scene.font, large ? 25.0f : 19.0f, core.x, core.y + radius + 8.0f);
    for (int i = 0; i < 3; ++i) if (!sky.names[i].empty() && since(sky.came[i]) > 1.7f) {
        const auto p = disc.at(kRings[i], kPlaces[i]);
        reserve(sky.names[i], R_INVALID_ID, 13.0f, p.x, p.y + world_radius(i) + 6.0f);
    }
    const auto covered = [&](Point p) {
        for (int i = 0; i < taken; ++i) if (p.x > rooms[i].x0 && p.x < rooms[i].x1 && p.y > rooms[i].y0 && p.y < rooms[i].y1) return true;
        return false;
    };

    // The orbits: each drawn by a light that goes once round it.
    float drawn[3];
    for (int ring = 0; ring < 3; ++ring) drawn[ring] = drafting ? 0.0f : in_out(span(born, 0.5f + 0.28f * ring, 2.3f + 0.28f * ring));
    const auto orbits = [&](bool front) {
        const int kSteps = large ? 144 : 96;
        for (int ring = 0; ring < 3; ++ring) {
            const int upto = static_cast<int>(drawn[ring] * static_cast<float>(kSteps));
            const float from = kPlaces[ring];
            for (int i = 0; i < upto; ++i) {
                const auto a = disc.at(kRings[ring], from + kTau * static_cast<float>(i) / static_cast<float>(kSteps)), b = disc.at(kRings[ring], from + kTau * static_cast<float>(i + 1) / static_cast<float>(kSteps));
                if ((a.z + b.z < 0.0f) == front && !covered(a) && !covered(b)) g.line(a, b, 1.1f, fade(light, (front ? 0.46f : 0.20f) * quiet));
            }
        }
    };
    orbits(false);

    // Dust. Drafting, it runs down two arms into the star; then every grain finds an orbit, and keeps
    // to it, the inner ones faster.
    const int grains = large || drafting ? 210 : 120;
    const float spun = drafting || sky.formed < 0.0f ? now : std::min(now, sky.formed), loose = view.still ? 3.0f : spun, held = view.still ? 0.0f : now - spun;
    const auto grain = [&](int i, float ago, float& shown) -> Point {
        const float h = hash(i), k = hash(i + 300), m = hash(i + 700);
        const float fall = std::fmod(h + (loose - ago * (1.0f - form)) * (0.035f + 0.03f * k), 1.0f);
        const float out = 0.055f + 0.42f * std::pow(1.0f - fall, 1.25f);
        const float arm = (i % 2) * kPi + (m - 0.5f) * (0.5f + 1.5f * fall) - 2.5f * std::log(out / 0.1f) + (loose - ago * (1.0f - form)) * 0.42f;
        const float home = kRings[i % 3] + (k - 0.5f) * (i % 4 == 0 ? 0.085f : 0.018f);
        const float pace = 0.30f * std::pow(0.21f / home, 1.5f) * quiet;
        shown = (1.0f - form) * std::sin(fall * kPi) * (0.45f + 0.55f * m) + form * (0.16f + 0.40f * m * m);
        return disc.at(out + (home - out) * form, arm + pace * (held - ago * form));
    };
    const auto dust = [&](bool front) {
        for (int i = 0; i < grains; ++i) {
            float shown = 0.0f, then = 0.0f;
            const auto p = grain(i, 0.0f, shown);
            if ((p.z < 0.0f) != front || covered(p)) continue;
            const auto tail = grain(i, 0.10f + 0.12f * hash(i + 41), then);
            const bool warm = i % 5 < 2;
            g.line(tail, p, (large ? 1.0f : 0.9f) + 1.1f * hash(i + 90) * (front ? 1.0f : 0.6f), fade(warm ? light : grey, shown * (front ? 1.0f : 0.6f)));
        }
    };
    dust(false);

    // A young star, until there is a world to see.
    const float star = drafting ? 1.0f : 1.0f - smooth(span(born, 1.0f, 1.7f));
    if (star > 0.0f) {
        const float breath = view.still ? 0.5f : 0.5f + 0.5f * std::sin(now * 1.9f), grown = view.still ? 1.0f : out_quint(now / 1.6f);
        const float swell = drafting ? 1.0f : 1.0f + 0.35f * std::sin(kPi * span(born, 0.2f, 1.9f));
        g.glow(core, radius * (2.9f + 0.4f * breath) * swell, light, 0.45f * star * grown);
        g.star(core, radius * (1.05f + 0.16f * breath) * swell * grown, fade(light, star), 0.6f);
        g.ring(core, radius * (0.62f + 0.05f * breath) * grown, 1.0f, fade(light, 0.35f * star));
        g.dot(core, radius * (0.30f + 0.04f * breath) * swell * grown, fade(mix(light, {1.0f, 1.0f, 1.0f, 1.0f}, g.light ? 0.25f : 0.75f), star));
        // While it looks for a shape, an orbit is tried, and let go.
        if (drafting && !view.still) {
            constexpr float kTry = 3.4f;
            const int which = static_cast<int>(now / kTry);
            const float t = std::fmod(now, kTry), head = in_out(t / 2.2f), gone = smooth((kTry - t) / 1.1f);
            const float r = 0.17f + 0.27f * hash(which + 17), from = hash(which + 5) * kTau;
            for (int i = 0; i < static_cast<int>(head * 72.0f); ++i)
                g.line(disc.at(r, from + kTau * i / 72.0f), disc.at(r, from + kTau * (i + 1) / 72.0f), 1.0f, fade(light, 0.34f * gone));
            if (head < 0.995f) g.star(disc.at(r, from + kTau * head), large ? 7.0f : 5.0f, fade(light, smooth(t / 0.3f)), 0.8f);
        }
    }
    // It becomes one: a wave goes out through the dust.
    for (int i = 0; i < 2 && !drafting && !view.still; ++i) {
        const float wave = span(born, 1.1f + 0.22f * i, 2.8f + 0.22f * i);
        if (wave <= 0.0f || wave >= 1.0f) continue;
        for (int k = 0; k < 72; ++k) g.line(disc.at(0.5f * out_quint(wave), kTau * k / 72.0f), disc.at(0.5f * out_quint(wave), kTau * (k + 1) / 72.0f), 1.6f, fade(light, (1.0f - wave) * 0.7f));
    }

    // The world in the middle: lines on paper above, made below, and the light of the work between.
    const float globe = drafting ? 0.0f : smooth(span(born, 1.1f, 2.0f)) * (1.0f + 0.12f * std::sin(kPi * span(born, 1.1f, 2.4f)));
    if (globe > 0.0f) {
        const float r = radius * globe, made = std::clamp(sky.built, 0.0f, 1.0f), level = core.y + r - 2.0f * r * made, turning = view.still ? 0.4f : now * 0.32f;
        g.dot(core, r, {g.ground.r, g.ground.g, g.ground.b, 0.88f * unit(globe)});
        g.dot(core, r, fade(light, 0.10f));
        if (made < 0.995f) blueprint(g, core, r, turning, fade(light, quiet), smooth(globe));
        if (made > 0.004f && scene.world) {
            const bool part = made < 0.995f;
            if (part) Rdraw_push_clip_rect(painter, core.x - r * 1.4f, level, r * 2.8f, r * 2.8f);
            scene.world(core.x, core.y, r, turning * 2.0f);
            if (part) Rdraw_pop_clip_rect(painter);
            if (part && !stopped) {
                const float half = std::sqrt(std::max(0.0f, r * r - (level - core.y) * (level - core.y)));
                const float hum = working && !view.still ? 0.75f + 0.25f * std::sin(now * 3.1f) : 0.6f;
                g.line({core.x - half - 3.0f, level}, {core.x + half + 3.0f, level}, 5.0f, fade(light, 0.16f * hum));
                g.line({core.x - half, level}, {core.x + half, level}, 1.5f, fade(mix(light, {1.0f, 1.0f, 1.0f, 1.0f}, g.light ? 0.0f : 0.4f), hum));
                // Sparks where it is being made.
                if (working && !view.still) for (int i = 0; i < 14; ++i) {
                    const float life = std::fmod(now * (0.45f + 0.35f * hash(i + 8)) + hash(i), 1.0f), at = hash(i * 7 + static_cast<int>(now * 0.45f + hash(i))) * 2.0f - 1.0f;
                    g.dot({core.x + at * half * 0.94f, level - life * r * 0.55f}, 1.3f * (1.0f - life), fade(light, 0.9f * std::sin(life * kPi)));
                }
            }
        }
    }
    orbits(true);
    dust(true);
    for (int ring = 0; ring < 3; ++ring) if (drawn[ring] > 0.0f && drawn[ring] < 0.995f) g.star(disc.at(kRings[ring], kPlaces[ring] + kTau * drawn[ring]), large ? 8.0f : 5.5f, light, 0.8f);

    // What it is made of. A world comes in from outside, round its orbit and slower and slower, and
    // keeps its place: its name never moves, since text that follows a slow movement steps.
    const auto write = [&](const std::string& said, Rid face, float points, float x, float y, float strength) {
        if (said.empty() || strength <= 0.01f) return;
        float w = 0.0f, h = 0.0f;
        Rfont_measure_text(face, points, said.c_str(), &w, &h);
        Rdraw_text(painter, face, points, std::round(std::clamp(x - w * 0.5f, 4.0f, std::max(4.0f, width - w - 4.0f))), std::round(y), said.c_str(), words.r, words.g, words.b, words.a * strength);
    };
    const float lit_for = scene.moment == Moment::Ready ? since(sky.ready) : -1.0f;
    const Point first = disc.at(kRings[0], kPlaces[0]);
    for (int i = 0; i < 3; ++i) {
        if (sky.names[i].empty()) continue;
        const float age = since(sky.came[i]);
        if (age <= 0.0f) continue;
        const float r = world_radius(i);
        const auto way = [&](float at) {
            const float left = 1.0f - out_quint(std::max(0.0f, at) / 2.6f);
            return disc.at(kRings[i] * (1.0f + 0.55f * left), kPlaces[i] - 4.4f * left);
        };
        const Point p = way(age);
        const float here = smooth(age / 0.5f);
        if (age < 2.4f) ribbon(g, [&](float ago) { return way(age - ago); }, std::min(0.42f, age * 0.9f), 34, r * 0.9f, fade(light, 0.7f * here * (1.0f - smooth(span(age, 1.5f, 2.4f)))));
        const float lit = i == 0 && lit_for > 0.0f ? smooth(lit_for / 0.5f) : 0.0f;
        const bool next = i == 0 && working;
        g.glow(p, r * 2.6f, light, (next ? 0.40f : 0.18f) * here * quiet);
        if (lit < 1.0f) {
            g.dot(p, r, {g.ground.r, g.ground.g, g.ground.b, here * 0.92f});
            g.dot(p, r, fade(light, 0.14f * here));
            blueprint(g, p, r, view.still ? 0.5f : now * (0.5f - 0.11f * i) + i, fade(light, quiet), here * (1.0f - lit));
        }
        if (lit > 0.0f) lit_world(g, p, r * (1.0f + 0.5f * std::sin(kPi * span(lit_for, 0.0f, 0.9f))), core, light, lit);
        const float landed = span(age, 1.45f, 2.5f);
        if (landed > 0.0f && landed < 1.0f) g.ring(p, r + r * 1.7f * out_quint(landed), 1.3f, fade(light, (1.0f - landed) * 0.8f));
        // The one being worked on next is measured all the time.
        if (next && !view.still && age > 2.5f) g.ring(p, r + 5.0f, 1.5f, fade(light, 0.75f * smooth((age - 2.5f) / 0.6f)), now * 1.1f, now * 1.1f + 1.5f);
        write(sky.names[i], R_INVALID_ID, 13.0f, disc.at(kRings[i], kPlaces[i]).x, disc.at(kRings[i], kPlaces[i]).y + r + 6.0f, smooth(span(age, 1.5f, 2.1f)) * (stopped ? 0.7f : 0.95f));
    }

    // What the agent does: a light for each thing, from outside into the world it is making.
    for (int i = 0; i < 6 && !view.still; ++i) {
        const float age = now - sky.lights[i];
        if (age < 0.0f || age > 2.1f) continue;
        const float from = hash(i * 13 + static_cast<int>(sky.lights[i] * 7.0f)) * kTau, go = in_out(age / 1.3f);
        const auto way = [&](float share) { share = unit(share); return disc.at(0.50f * (1.0f - share) + 0.02f * share, from + 2.3f * share); };
        if (age < 1.3f) {
            ribbon(g, [&](float ago) { return way(go - ago); }, std::min(0.26f, go * 0.95f), 22, 3.2f, fade(light, smooth(age / 0.3f)));
            g.star(way(go), large ? 8.0f : 5.5f, fade(light, smooth(age / 0.3f)), 0.9f);
        } else {
            const float hit = (age - 1.3f) / 0.8f;
            g.ring(core, radius * (1.0f + 0.55f * out_quint(hit)), 1.6f, fade(light, (1.0f - hit) * 0.8f));
        }
    }

    // Something to see: the first part takes fire, and from then on light goes out to it.
    if (lit_for > 0.0f && !view.still) {
        for (int i = 0; i < 3; ++i) {
            const float wave = span(lit_for, 0.05f + 0.24f * i, 1.9f + 0.24f * i);
            if (wave > 0.0f && wave < 1.0f) g.ring(first, 14.0f + (large ? 92.0f : 44.0f) * out_quint(wave), 1.8f, fade(light, (1.0f - wave) * 0.85f));
        }
        const float burst = span(lit_for, 0.0f, 1.5f);
        if (burst < 1.0f) for (int i = 0; i < 26; ++i) {
            const float a = kTau * hash(i + 60), far = (large ? 84.0f : 40.0f) * (0.35f + 0.65f * hash(i + 160)) * out_quint(burst);
            const Point tip{first.x + far * std::cos(a), first.y + far * std::sin(a)}, root{first.x + far * 0.82f * std::cos(a), first.y + far * 0.82f * std::sin(a)};
            g.line(root, tip, 1.6f, fade(light, (1.0f - burst) * 0.9f));
        }
        const float beat = std::fmod(std::max(0.0f, lit_for - 2.0f), 4.5f);
        if (lit_for > 2.0f && beat < 1.4f) {
            const auto way = [&](float share) { share = unit(share); return blend(core, first, share); };
            const float start = radius / std::max(1.0f, std::hypot(first.x - core.x, first.y - core.y)), go = start + (1.0f - start) * in_out(beat / 1.4f);
            ribbon(g, [&](float ago) { return way(go - ago); }, std::min(0.35f, (go - start) * 0.95f), 14, 2.8f, fade(light, std::sin(kPi * unit(beat / 1.4f))));
        }
    }
    write(scene.name, scene.font, large ? 25.0f : 19.0f, core.x, core.y + radius + 8.0f, smooth(span(born, 1.6f, 2.3f)));
}

void paint_launch_week(Rid widget, RPainter* painter, float width, float height, const LaunchWeek& week, const SceneView& view, RSpring& lit) {
    auto g = stage_for(widget, painter, view);
    g.ox = g.oy = 0.0f;
    const Ink words = role(widget, R_COLOR_TEXT);
    const float day = width / 7.0f, y = 20.0f;
    const float on = view.still ? (week.on ? 1.0f : 0.0f) : Rdraw_spring(painter, &lit, week.on ? 1.0f : 0.0f, R_MOTION_SMOOTH);
    const auto at = [&](float days) { return days * day; };
    // Each lights a little after the one before it.
    const auto glow = [&](float days) { return smooth(on * 1.7f - days * 0.10f); };
    for (int i = 0; i <= 7; ++i) {
        const float x = std::clamp(at(static_cast<float>(i)), 0.5f, width - 0.5f);
        g.line({x, y - 8.0f}, {x, y + 8.0f}, 1.0f, fade(g.text, 0.28f));
        if (i < 7) for (int quarter = 1; quarter < 4; ++quarter) g.line({at(i + quarter * 0.25f), y - 2.5f}, {at(i + quarter * 0.25f), y + 2.5f}, 1.0f, fade(g.text, 0.22f));
    }
    const float now = at(std::clamp(week.now, 0.0f, 7.0f)), next = week.launches.empty() ? -1.0f : at(week.launches.front());
    g.line({0.0f, y}, {now, y}, 1.0f, fade(g.text, 0.18f));
    g.line({now, y}, {width, y}, 1.2f, fade(g.text, 0.45f));
    if (next > now) g.line({now, y}, {now + (next - now) * smooth(on), y}, 2.0f, fade(g.accent, 0.85f * smooth(on)));
    const bool many = week.launches.size() > 14;
    float said_to = -100.0f;
    for (size_t i = 0; i < week.launches.size(); ++i) {
        const Point p{std::clamp(at(week.launches[i]), 4.0f, width - 4.0f), y};
        const float there = glow(week.launches[i]);
        if (many && i > 0) {
            g.line({p.x, y - 4.5f}, {p.x, y + 4.5f}, 1.6f, mix(fade(g.text, 0.6f), g.accent, there));
            continue;
        }
        const float r = 4.6f;
        if (i == 0) g.glow(p, 18.0f, g.accent, 0.75f * there);
        g.dot(p, r + 1.6f, {g.ground.r, g.ground.g, g.ground.b, 1.0f});
        g.ring(p, r, 1.4f, mix(fade(g.text, 0.9f), g.accent, there));
        g.dot(p, r * there, g.accent);
        if (i == 0 && !view.still && there > 0.5f) {
            const float wave = std::fmod(view.time, 3.2f) / 1.5f;
            if (wave < 1.0f) g.ring(p, r + 9.0f * out_quint(wave), 1.1f, fade(g.accent, (1.0f - wave) * 0.7f * there));
        }
        if (many || i >= week.times.size()) continue;
        float w = 0.0f, h = 0.0f;
        Rfont_measure_text(R_INVALID_ID, 12.0f, week.times[i].c_str(), &w, &h);
        const float x = std::round(std::clamp(p.x - w * 0.5f, 0.0f, width - w));
        if (x < said_to) continue;
        said_to = x + w + 8.0f;
        const Ink ink = mix(g.text, i == 0 ? words : g.text, there);
        Rdraw_text(painter, R_INVALID_ID, 12.0f, x, std::round(y + 12.0f), week.times[i].c_str(), ink.r, ink.g, ink.b, ink.a);
    }
    // Now, and from it the light that goes to the next launch.
    g.dot({now, y}, 2.6f, words);
    if (next - now > 24.0f && on > 0.9f && !view.still) {
        const float t = std::fmod(view.time, 4.8f) / 1.8f;
        if (t < 1.0f) {
            const float go = in_out(t);
            const auto way = [&](float share) -> Point { return {now + (next - now) * unit(share), y}; };
            ribbon(g, [&](float ago) { return way(go - ago); }, std::min(0.3f, go * 0.95f), 14, 4.0f, fade(g.accent, std::sin(kPi * t)));
            g.star(way(go), 6.0f, fade(g.accent, std::sin(kPi * t)), 0.8f);
        }
    }
}

void paint_step_sign(Rid widget, RPainter* painter, float width, float height, StepSign sign, float age, const SceneView& view) {
    auto g = stage_for(widget, painter, view);
    g.ox = width * 0.5f;
    g.oy = height * 0.5f;
    if (view.still) age = 9.0f;
    const Ink done = role(widget, R_COLOR_SUCCESS);
    if (sign == StepSign::Ahead) return g.ring({}, 4.6f, 1.2f, fade(g.text, 0.7f));
    if (sign == StepSign::Stopped) {
        const Ink danger = role(widget, R_COLOR_DANGER);
        g.line({0.0f, -5.0f}, {0.0f, 1.2f}, 1.9f, danger);
        return g.dot({0.0f, 5.0f}, 1.2f, danger);
    }
    if (sign == StepSign::Here) {
        const float turned = view.still ? 0.0f : view.time * 2.6f;
        g.glow({}, 12.0f, g.accent, 0.45f);
        g.ring({}, 6.0f, 1.1f, fade(g.accent, 0.30f));
        for (int i = 0; i < 14; ++i) {
            const float a = turned - i * 0.13f, b = a - 0.13f;
            g.line({6.0f * std::cos(a), 6.0f * std::sin(a)}, {6.0f * std::cos(b), 6.0f * std::sin(b)}, 1.8f, fade(g.accent, 1.0f - i / 14.0f));
        }
        return g.dot({}, 2.6f, g.accent);
    }
    const Point a{-5.0f, 0.4f}, b{-1.6f, 3.8f}, c{5.2f, -4.0f};
    const float one = smooth(age / 0.16f), two = out_quint((age - 0.14f) / 0.4f), wave = span(age, 0.1f, 0.9f);
    if (wave > 0.0f && wave < 1.0f) g.ring({}, 4.0f + 6.0f * out_quint(wave), 1.2f, fade(done, 1.0f - wave));
    g.line(a, blend(a, b, one), 1.9f, done);
    if (two > 0.0f) g.line(b, blend(b, c, two), 1.9f, done);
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
