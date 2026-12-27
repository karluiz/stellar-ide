// The sidebar's icons and those of an open file's actions, drawn. Pointed at (or reached with the keyboard), an icon makes one move that
// says what its section does, in the accent, holds it, and goes back when left. No loops: a pose is
// a function of one number, 0 at rest and 1 posed, on a spring, so a move cut short turns back.
// At rest they are the drawings of ui/icons/nav-*.svg.
#include "app.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <vector>

namespace stellar {
namespace {

constexpr float kPi = 3.14159265f;

struct Dot { float x = 0.0f, y = 0.0f; };
struct Ink { float c[4]; };
Ink mix(const Ink& a, const Ink& b, float t) {
    Ink out{};
    for (int i = 0; i < 4; ++i) out.c[i] = a.c[i] + (b.c[i] - a.c[i]) * t;
    return out;
}

Dot turned(Dot p, Dot about, float degrees) {
    const float a = degrees * kPi / 180.0f, c = std::cos(a), s = std::sin(a), x = p.x - about.x, y = p.y - about.y;
    return {about.x + x * c - y * s, about.y + x * s + y * c};
}

using Line = std::vector<Dot>;

// An elliptical arc from `from` to `to`, as SVG writes it.
void arc(Line& line, Dot from, float rx, float ry, float degrees, bool large, bool sweep, Dot to) {
    const float a = degrees * kPi / 180.0f, c = std::cos(a), s = std::sin(a);
    const float hx = (from.x - to.x) * 0.5f, hy = (from.y - to.y) * 0.5f;
    const float px = c * hx + s * hy, py = -s * hx + c * hy;
    const float grow = std::sqrt(std::max(1.0f, px * px / (rx * rx) + py * py / (ry * ry)));
    rx *= grow; ry *= grow;
    const float below = rx * rx * py * py + ry * ry * px * px;
    float k = below <= 0.0f ? 0.0f : std::sqrt(std::max(0.0f, (rx * rx * ry * ry - below) / below));
    if (large == sweep) k = -k;
    const float qx = k * rx * py / ry, qy = -k * ry * px / rx;
    const float cx = c * qx - s * qy + (from.x + to.x) * 0.5f, cy = s * qx + c * qy + (from.y + to.y) * 0.5f;
    const float begin = std::atan2((py - qy) / ry, (px - qx) / rx);
    float span = std::atan2((-py - qy) / ry, (-px - qx) / rx) - begin;
    if (sweep && span < 0.0f) span += 2.0f * kPi;
    if (!sweep && span > 0.0f) span -= 2.0f * kPi;
    const int steps = std::max(4, static_cast<int>(std::abs(span) * 6.0f));
    for (int i = 1; i <= steps; ++i) {
        const float at = begin + span * static_cast<float>(i) / static_cast<float>(steps), x = rx * std::cos(at), y = ry * std::sin(at);
        line.push_back({cx + c * x - s * y, cy + s * x + c * y});
    }
}

// The path data the icons use (M L H V C A Z, upper and lower case) as lines of points.
std::vector<Line> read_path(const char* text) {
    std::vector<Line> lines;
    Dot at;
    char verb = 'M';
    const auto more = [&] { while (*text == ' ' || *text == ',') ++text; return *text != '\0' && !std::isalpha(static_cast<unsigned char>(*text)); };
    const auto number = [&] {
        more();
        // (".8.8" is two numbers, and so is "-2-1.5")
        char* end = nullptr;
        const float value = std::strtof(text, &end);
        text = end == text ? text + 1 : end;
        return value;
    };
    while (true) {
        more();
        if (!*text) break;
        if (std::isalpha(static_cast<unsigned char>(*text))) verb = *text++;
        const bool near = std::islower(static_cast<unsigned char>(verb)) != 0;
        const auto place = [&] { const float x = number(), y = number(); return near ? Dot{at.x + x, at.y + y} : Dot{x, y}; };
        switch (std::toupper(static_cast<unsigned char>(verb))) {
        case 'M': at = place(); lines.push_back({at}); verb = near ? 'l' : 'L'; break;
        case 'L': at = place(); lines.back().push_back(at); break;
        case 'H': at.x = number() + (near ? at.x : 0.0f); lines.back().push_back(at); break;
        case 'V': at.y = number() + (near ? at.y : 0.0f); lines.back().push_back(at); break;
        case 'C': {
            const Dot a = at, b = place(), c = place(), d = place();
            for (int i = 1; i <= 14; ++i) {
                const float t = static_cast<float>(i) / 14.0f, u = 1.0f - t;
                const float k0 = u * u * u, k1 = 3 * u * u * t, k2 = 3 * u * t * t, k3 = t * t * t;
                lines.back().push_back({a.x * k0 + b.x * k1 + c.x * k2 + d.x * k3, a.y * k0 + b.y * k1 + c.y * k2 + d.y * k3});
            }
            at = d;
            break;
        }
        case 'A': {
            const float rx = number(), ry = number(), degrees = number();
            const bool large = number() != 0.0f, sweep = number() != 0.0f;
            const Dot to = place();
            arc(lines.back(), at, rx, ry, degrees, large, sweep, to);
            at = to;
            break;
        }
        case 'Z': at = lines.back().front(); lines.back().push_back(at); break;
        default: return lines;
        }
    }
    return lines;
}

const std::vector<Line>& path(const char* text) {
    static std::map<const char*, std::vector<Line>> read;
    const auto found = read.find(text);
    return found != read.end() ? found->second : read.emplace(text, read_path(text)).first->second;
}

// Where a point stands after `share` of a line.
Dot along(const Line& line, float share) {
    float length = 0.0f;
    for (size_t i = 1; i < line.size(); ++i) length += std::hypot(line[i].x - line[i - 1].x, line[i].y - line[i - 1].y);
    float left = length * std::clamp(share, 0.0f, 1.0f);
    for (size_t i = 1; i < line.size(); ++i) {
        const float piece = std::hypot(line[i].x - line[i - 1].x, line[i].y - line[i - 1].y);
        if (piece >= left && piece > 0.0f) {
            const float k = left / piece;
            return {line[i - 1].x + (line[i].x - line[i - 1].x) * k, line[i - 1].y + (line[i].y - line[i - 1].y) * k};
        }
        left -= piece;
    }
    return line.back();
}

struct Pen {
    RPainter* painter;
    float scale;
    Ink ink, lit;        // the outline's colour, and the moving part's
    Dot pivot[2];        // up to two turns, the inner first
    float angle[2] = {0.0f, 0.0f};
    Dot shift;           // a slide, before the turns

    Dot at(Dot p) const {
        p = {p.x + shift.x, p.y + shift.y};
        for (int i = 0; i < 2; ++i) if (angle[i] != 0.0f) p = turned(p, pivot[i], angle[i]);
        return {p.x * scale, p.y * scale};
    }
    void line(Dot a, Dot b, const Ink& c, float width = 1.8f) const {
        const auto p = at(a), q = at(b);
        Rdraw_line(painter, p.x, p.y, q.x, q.y, width * scale, c.c[0], c.c[1], c.c[2], c.c[3]);
    }
    // Circles are drawn with the line's round end: Raven sets shapes on whole pixels, which at this
    // size makes a dot oblong and a moving one tremble.
    void dot(Dot p, float radius, const Ink& c) const {
        if (c.c[3] > 0.004f && radius > 0.05f) line({p.x - 0.02f, p.y}, {p.x + 0.02f, p.y}, c, radius * 2.0f);
    }
    // A stroke; `clear` is a circle it stops at, as it does at the rim of an open dot.
    void stroke(const char* text, const Ink& c, Dot hole = {}, float clear = 0.0f) const {
        for (const auto& points : path(text)) for (size_t i = 1; i < points.size(); ++i) {
            const Dot middle{(points[i].x + points[i - 1].x) * 0.5f, (points[i].y + points[i - 1].y) * 0.5f};
            if (clear > 0.0f && std::hypot(middle.x - hole.x, middle.y - hole.y) < clear) continue;
            line(points[i - 1], points[i], c);
        }
    }
    void ring(Dot p, float radius, const Ink& c) const {
        constexpr int kSteps = 28;
        Dot last{p.x + radius, p.y};
        for (int i = 1; i <= kSteps; ++i) {
            const float a = 2.0f * kPi * static_cast<float>(i) / kSteps;
            const Dot next{p.x + radius * std::cos(a), p.y + radius * std::sin(a)};
            line(last, next, c);
            last = next;
        }
    }
    // A filled shape with soft edges: its inside, and its outline in the same colour.
    void solid(const std::vector<Dot>& corners, Dot centre, float edge, const Ink& c) const {
        const auto m = at(centre);
        for (size_t i = 0; i < corners.size(); ++i) {
            const auto p = at(corners[i]), q = at(corners[(i + 1) % corners.size()]);
            Rdraw_triangle(painter, m.x, m.y, p.x, p.y, q.x, q.y, c.c[0], c.c[1], c.c[2], c.c[3]);
            line(corners[i], corners[(i + 1) % corners.size()], c, edge);
        }
    }
};

void chat(Pen& pen, float t, float) {
    pen.stroke("M15.63 5.89A7.8 7.8 0 0 0 4.43 15.8L3.6 21.4 8.45 19.68A7.8 7.8 0 0 0 18.11 8.37", pen.ink);
    pen.dot({17.02f - 5.6f * t, 6.98f + 6.0f * t}, 2.2f, pen.lit);   // a message lands in the bubble
}

void canvas(Pen& pen, float t, float) {
    pen.stroke("M5.5 3H18.5A2.5 2.5 0 0 1 21 5.5V18.5A2.5 2.5 0 0 1 18.5 21H5.5A2.5 2.5 0 0 1 3 18.5V5.5A2.5 2.5 0 0 1 5.5 3Z", pen.ink);
    auto faint = pen.ink;
    faint.c[3] *= 1.0f - 0.75f * t;
    pen.stroke("M4.6 4.6l3.2 3.2M19.4 4.6l-3.2 3.2M4.6 19.4l3.2-3.2M19.4 19.4l-3.2-3.2", faint);
    // The cube turns and its near face comes forward.
    const float half = 2.6f * (1.0f + 0.5f * t);
    auto face = pen;
    face.pivot[0] = {12.0f, 12.0f};
    face.angle[0] = 90.0f * t;
    face.solid({{12 - half, 12 - half}, {12 + half, 12 - half}, {12 + half, 12 + half}, {12 - half, 12 + half}}, {12.0f, 12.0f}, 1.6f, pen.lit);
}

void missions(Pen& pen, float t, float) {
    const auto ship = along(path("M3.6 5.8L5.4 5.6C11.8 5 16 8.2 16 13.2C16 16.8 17.8 18.8 20.4 19").front(), 0.97f * t);
    pen.dot({9.6f, 14.4f}, 3.0f, pen.lit);
    pen.stroke("M5.4 5.6c6.4-.6 10.6 2.6 10.6 7.6 0 3.6 1.8 5.6 4.4 5.8", pen.ink, ship, 1.7f);
    auto hull = pen.lit;
    hull.c[3] *= t;
    pen.dot(ship, 1.2f, hull);
    pen.ring(ship, 1.7f, pen.ink);   // it flies its route
}

void compare(Pen& pen, float t, float) {
    pen.ring({6.2f, 13.4f - 3.0f * t}, 3.6f, pen.ink);
    pen.dot({17.8f, 10.6f + 3.0f * t}, 3.6f, pen.lit);
    auto beam = pen;
    beam.pivot[0] = {12.0f, 12.0f};
    beam.angle[0] = -17.0f * t;      // the scale tips
    beam.line({13.4f, 2.8f}, {10.6f, 21.2f}, pen.ink);
}

void files(Pen& pen, float t, float) {
    pen.stroke("M3 7.2V18a2 2 0 0 0 2 2h14a2 2 0 0 0 2-2v-7.8a2 2 0 0 0-2-2h-7.2L9.6 5.6H5a2 2 0 0 0-2 2Z", pen.ink);
    pen.dot({15.6f - 7.2f * t, 14.4f}, 2.4f, pen.lit);
}

void agents(Pen& pen, float t, float) {
    pen.ring({12.0f, 9.6f}, 6.6f, pen.ink);
    pen.stroke("M4.8 21.4c.8-2.6 3.8-4.4 7.2-4.4s", pen.ink);
    pen.stroke("M19.2 21.4C18.4 18.8 15.4 17 12 17", pen.ink);
    auto visor = pen;                // the visor looks your way
    const Dot eye{12.0f + 1.7f * t, 9.4f - 0.5f * t};
    visor.pivot[0] = eye;
    visor.angle[0] = -20.0f;
    visor.line({eye.x - 1.85f, eye.y}, {eye.x + 1.85f, eye.y}, pen.lit, 4.7f);
}

void review(Pen& pen, float t, float u) {
    auto tube = pen;                 // the telescope rises to its star
    tube.pivot[0] = {9.5f, 10.0f};
    tube.angle[0] = -28.0f;
    tube.pivot[1] = {9.4f, 13.4f};
    tube.angle[1] = -9.0f * t;
    tube.stroke("M5 7.8H14A1.4 1.4 0 0 1 15.4 9.2V10.8A1.4 1.4 0 0 1 14 12.2H5A1.4 1.4 0 0 1 3.6 10.8V9.2A1.4 1.4 0 0 1 5 7.8Z", pen.ink);
    tube.stroke("M15.4 8.6h2.2v2.8h-2.2", pen.ink);
    pen.stroke("M9.4 13.4 6.6 21M9.4 13.4l2.8 7.6", pen.ink);
    const Dot star{19.4f, 5.0f};
    const float reach = 2.8f * (1.0f + 0.4f * u), waist = reach * 0.21f;
    std::vector<Dot> points;
    for (int i = 0; i < 8; ++i) {
        const float a = static_cast<float>(i) * kPi / 4.0f, r = i % 2 == 0 ? reach : waist * 1.414f;
        points.push_back({star.x + r * std::sin(a), star.y - r * std::cos(a)});
    }
    auto shine = pen;
    shine.pivot[0] = star;
    shine.angle[0] = 90.0f * u;
    shine.solid(points, star, 0.9f, pen.lit);
}

void knowledge(Pen& pen, float t, float) {
    auto orbit = pen;
    orbit.pivot[0] = {12.0f, 12.0f};
    orbit.angle[0] = -20.0f;
    orbit.stroke("M2.8 12a9.2 3.6 0 0 0 18.4 0", pen.ink);
    orbit.stroke("M2.8 12A9.2 3.6 0 0 1 7.8 8.8M16.2 8.8A9.2 3.6 0 0 1 21.2 12", pen.ink);
    pen.dot({12.0f, 12.0f}, 3.6f, pen.lit);
    orbit.dot(along(path("M16.6 15.1A9.2 3.6 0 0 1 7.4 15.1").front(), t), 1.7f, pen.lit);   // the moon crosses its planet
}

void worktrees(Pen& pen, float t, float u) {
    pen.dot({5.6f, 12.0f}, 2.6f * (1.0f + 0.14f * t), pen.lit);
    pen.stroke("M8.4 10.6C11.6 7 14.6 5.6 18.2 5.6M8.4 13.4c3.2 3.6 6.2 5 9.8 5", pen.ink);
    const float light[] = {t, u};    // one branch lights up, then the other
    for (int i = 0; i < 2; ++i) {
        const Dot tip{20.0f, i == 0 ? 5.6f : 18.4f};
        auto leaf = pen.lit;
        leaf.c[3] *= light[i];
        pen.ring(tip, 1.8f, mix(pen.ink, pen.lit, light[i]));
        pen.dot(tip, 2.2f, leaf);
    }
}

// Automata: a loop that goes round by itself, and the step it is on.
void automata(Pen& pen, float t, float u) {
    pen.stroke("M19.4 9.2A8 8 0 1 0 20 12", pen.ink);
    pen.stroke("M20.4 4.6v4.8h-4.8", pen.ink);
    auto step = pen.lit;
    step.c[3] *= std::max(t, u) * 0.6f + 0.4f;
    pen.dot({12.0f, 12.0f}, 2.4f * (1.0f + 0.14f * t), step);
}

void remote(Pen& pen, float, float u) {
    pen.dot({6.4f, 17.4f}, 3.4f, pen.lit);
    pen.stroke("M4.2 12.6A10.4 5.2 -20 0 1 16.4 4.6", pen.ink);
    auto answer = pen.lit;           // the far side answers
    answer.c[3] *= u;
    pen.ring({18.6f, 5.6f}, 2.2f, mix(pen.ink, pen.lit, u));
    pen.dot({18.6f, 5.6f}, 2.6f, answer);
}

void settings(Pen& pen, float t, float) {
    const float knob[] = {12.5f + 4.5f * t, 9.5f + 5.0f * t, 15.5f - 7.0f * t};
    for (int i = 0; i < 3; ++i) {
        const float y = 6.0f * static_cast<float>(i + 1);
        if (knob[i] - 2.3f > 3.0f) pen.line({3.0f, y}, {knob[i] - 2.3f, y}, pen.ink);
        if (knob[i] + 2.3f < 21.0f) pen.line({knob[i] + 2.3f, y}, {21.0f, y}, pen.ink);
        if (i == 1) pen.dot({knob[i], y}, 2.5f, pen.lit);
        else pen.ring({knob[i], y}, 2.3f, pen.ink);
    }
}

// The actions on an open file.
void annotate(Pen& pen, float t, float) {
    auto nib = pen;                  // the pen writes its line
    nib.shift = {4.2f * t, 0.0f};
    nib.stroke("M4.6 16.4L5.9 11.8L14 3.7A2.3 2.3 0 0 1 17.3 7L9.2 15.1Z", pen.ink);
    pen.line({4.6f, 20.6f}, {13.2f + 2.2f * t, 20.6f}, pen.ink);
    pen.dot({18.0f + 1.8f * t, 20.0f}, 2.2f, pen.lit);
}

void full_screen(Pen& pen, float t, float) {
    auto corner = pen;               // the corners open and the planet fills the room
    corner.shift = {0.9f * t, -0.9f * t};
    corner.stroke("M12.6 3.2H18A2.8 2.8 0 0 1 20.8 6V11.4", pen.ink);
    corner.shift = {-0.9f * t, 0.9f * t};
    corner.stroke("M11.4 20.8H6A2.8 2.8 0 0 1 3.2 18V12.6", pen.ink);
    pen.dot({12.0f, 12.0f}, 3.6f + 1.6f * t, pen.lit);
}

void open_out(Pen& pen, float t, float) {
    pen.stroke("M11 4.6H6.4A2.8 2.8 0 0 0 3.6 7.4V17.6A2.8 2.8 0 0 0 6.4 20.4H16.6A2.8 2.8 0 0 0 19.4 17.6V13", pen.ink);
    pen.dot({9.4f, 14.6f}, 2.4f, pen.lit);
    auto way = pen;                  // the way out leaves its window
    way.shift = {1.5f * t, -1.5f * t};
    way.stroke("M14 10 20.6 3.4M15.8 3.4H20.6V8.2", pen.ink);
}

void attach(Pen& pen, float t, float) {
    auto clip = pen;
    clip.pivot[0] = {12.0f, 12.0f};
    clip.angle[0] = 40.0f;
    clip.stroke("M6.4 9V15.8A5.5 5.5 0 0 0 17.4 15.8V6A3.7 3.7 0 0 0 10 6V10.4", pen.ink);
    clip.dot({11.9f + 1.8f * t, 15.6f - 9.0f * t}, 2.3f - 0.4f * t, pen.lit);   // what is attached slides under the clip
}

// The header's actions.
void new_chat(Pen& pen, float t, float u) {
    pen.stroke("M18.24 11.06A7.5 7.5 0 0 1 8.07 19.9L4 21.5l.2-5.33A7.5 7.5 0 0 1 12.94 5.76", pen.ink);
    // The spark turns and grows, and someone begins to write.
    const Dot spark{18.5f, 5.5f};
    const float reach = 3.3f * (1.0f + 0.25f * t), waist = reach * 0.2f;
    std::vector<Dot> points;
    for (int i = 0; i < 8; ++i) {
        const float a = static_cast<float>(i) * kPi / 4.0f, r = i % 2 == 0 ? reach : waist * 1.414f;
        points.push_back({spark.x + r * std::sin(a), spark.y - r * std::cos(a)});
    }
    auto star = pen;
    star.pivot[0] = spark;
    star.angle[0] = 90.0f * t;
    star.solid(points, spark, 0.8f, pen.lit);
    for (int i = 0; i < 3; ++i) {     // and someone begins to write in the empty bubble
        auto dot = pen.lit;
        dot.c[3] *= std::clamp(u * 3.0f - static_cast<float>(i), 0.0f, 1.0f);
        pen.dot({8.4f + 3.0f * static_cast<float>(i), 13.8f}, 1.15f, dot);
    }
}

void activity(Pen& pen, float t, float) {
    auto disc = pen;                 // the pulsar turns its beam towards you
    disc.pivot[0] = {12.0f, 12.0f};
    disc.angle[0] = -20.0f + 40.0f * t;
    disc.stroke("M2.6 12.2a9.4 3.6 0 0 0 18.8 0", pen.ink);
    const float jet = 1.0f + 0.25f * t;
    auto beam = mix(pen.ink, pen.lit, t);
    disc.line({12.0f, 7.4f}, {12.0f, 7.4f - 5.6f * jet}, beam);
    disc.line({12.0f, 17.6f}, {12.0f, 17.6f + 4.6f * jet}, beam);
    pen.dot({12.0f, 11.6f}, 3.2f * (1.0f + 0.12f * t), pen.lit);
}

// A game's studio (Nebula).
void gamepad(Pen& pen, float t, float u) {
    auto pad = pen;                  // the pad tilts as a hand takes it, and its buttons are pressed in turn
    pad.pivot[0] = {12.0f, 13.0f};
    pad.angle[0] = -9.0f * t;
    pad.stroke("M7.5 7.5h9c2.6 0 4.2 2 4.6 5.2l.4 3.1c.2 1.7-1.6 2.7-2.9 1.6L16.2 15H7.8l-2.4 2.4c-1.3 1.1-3.1.1-2.9-1.6l.4-3.1C3.3 9.5 4.9 7.5 7.5 7.5z", pen.ink);
    pad.stroke("M7.5 10v3M6 11.5h3", pen.ink);
    pad.dot({15.6f, 10.6f}, 1.05f * (1.0f + 0.35f * t), mix(pen.ink, pen.lit, t));
    pad.dot({17.4f, 12.6f}, 1.05f * (1.0f + 0.35f * u), mix(pen.ink, pen.lit, u));
}

void sprite(Pen& pen, float t, float u) {
    const float hop = std::sin(std::min(1.0f, t) * kPi * 0.5f) * 2.2f - 0.6f * u;   // up, and a little back down: it lands
    auto body = pen;
    body.shift = {0.0f, -hop};
    body.stroke("M9 4h6v3h3v6h-3v3h3v4h-4v-4h-4v4H6v-4h3v-3H6V7h3z", pen.ink);
    body.dot({10.5f, 10.5f}, 0.95f, pen.lit);
    body.dot({13.5f, 10.5f}, 0.95f, pen.lit);
    auto shadow = pen.ink;           // its shadow stays on the ground, smaller while it is up
    shadow.c[3] *= 0.45f * t;
    pen.line({12.0f - 4.0f + 1.6f * hop / 2.2f, 22.4f}, {12.0f + 4.0f - 1.6f * hop / 2.2f, 22.4f}, shadow, 1.2f);
}

void music(Pen& pen, float t, float u) {
    auto note = pen;                 // the note sways on the beat and sounds
    note.pivot[0] = {12.0f, 18.0f};
    note.angle[0] = -8.0f * t;
    note.stroke("M9 17.5V6l10-2v11.5", pen.ink);
    note.ring({6.5f, 17.5f}, 2.5f, pen.ink);
    note.ring({16.5f, 15.5f}, 2.5f, pen.ink);
    note.dot({6.5f, 17.5f}, 1.4f * t, pen.lit);
    note.dot({16.5f, 15.5f}, 1.4f * t, pen.lit);
    for (int i = 0; i < 2; ++i) {     // two waves leave it, one after the other
        auto wave = pen.lit;
        wave.c[3] *= std::clamp(u * 2.0f - static_cast<float>(i), 0.0f, 1.0f);
        if (wave.c[3] <= 0.0f) continue;
        Line arc_line;
        const float r = 2.2f + 2.0f * static_cast<float>(i);
        for (int k = 0; k <= 8; ++k) {
            const float a = -0.75f + 1.5f * static_cast<float>(k) / 8.0f;
            arc_line.push_back({20.4f + r * std::cos(a) - 2.0f, 9.0f + r * std::sin(a)});
        }
        for (size_t k = 1; k < arc_line.size(); ++k) pen.line(arc_line[k - 1], arc_line[k], wave, 1.4f);
    }
}

struct Icon { const char* row; void (*draw)(Pen&, float, float); };
constexpr Icon kIcons[] = {{"nav.chat", chat}, {"nav.canvas", canvas}, {"nav.workflows", missions}, {"nav.compare", compare}, {"nav.files", files},
    {"nav.agents", agents}, {"nav.review", review}, {"nav.knowledge", knowledge}, {"nav.worktrees", worktrees}, {"nav.remote", remote}, {"nav.automata", automata}, {"nav.settings", settings},
    {"code.annotate", annotate}, {"code.full", full_screen}, {"code.browser", open_out}, {"code.attach", attach},
    {"header.new", new_chat}, {"header.activity", activity},
    {"header.ghosts", gamepad}, {"nav.stage", gamepad}, {"nav.sprites", sprite}, {"nav.music", music}};

} // namespace

void App::setup_nav_icons() {
    static_assert(std::size(kIcons) == std::tuple_size_v<decltype(nav_icons_)>);
    for (size_t i = 0; i < std::size(kIcons); ++i) {
        nav_icons_[i].row = id(kIcons[i].row);
        nav_icons_[i].which = static_cast<int>(i);
        Rcustom_set_paint_callback(id((std::string(kIcons[i].row) + ".icon").c_str()), [](Rid widget, RPainter* painter, float width, float, void* user) {
            auto& icon = *static_cast<NavIcon*>(user);
            // The keyboard poses the row it stands on; a click leaves nothing posed.
            const bool wanted = Rwidget_is_hovered(icon.row) || Rwidget_is_focus_visible(icon.row);
            const float t = std::clamp(Rdraw_spring(painter, &icon.spring, wanted ? 1.0f : 0.0f, R_MOTION_SMOOTH), 0.0f, 1.0f);
            Pen pen{painter, width / 24.0f, {}, {}, {}};
            Ink accent{};
            Rwidget_get_color(icon.row, R_COLOR_TEXT, &pen.ink.c[0], &pen.ink.c[1], &pen.ink.c[2], &pen.ink.c[3]);
            Rwidget_get_color(icon.row, R_COLOR_ACCENT, &accent.c[0], &accent.c[1], &accent.c[2], &accent.c[3]);
            // (on a filled button both are the colour that reads on the accent)
            if (icon.filled) Rwidget_get_color(icon.row, R_COLOR_ACCENT_TEXT, &pen.ink.c[0], &pen.ink.c[1], &pen.ink.c[2], &pen.ink.c[3]);
            pen.lit = icon.filled ? pen.ink : mix(pen.ink, accent, t);
            // Without motion only the colour answers.
            const float pose = Raccessibility_get_reduce_motion() ? 0.0f : t;
            kIcons[icon.which].draw(pen, pose, std::clamp((pose - 0.35f) / 0.65f, 0.0f, 1.0f));
        }, &nav_icons_[i]);
    }
}

// Endurance's icon in the header: the ship. Off, its ring lies tilted, unlit. Turning it on is the
// docking: a light flies in and docks at the hub, the ring spins up, opens to face you and stops with
// a module at each corner, the whole ship lit. Turning it off lets the light go and the ring
// coasts down onto its side. Every part goes from where it is, so a change of mind half way
// turns into the other move; between changes nothing is drawn.
void App::ShipTrack::go(float target, float after, float lasts) {
    if (target == to) return;
    from = value; to = target; at = 0.0f; delay = after; duration = lasts;
}

bool App::ShipTrack::step(float seconds, bool still) {
    if (value == to) return false;
    at += seconds;
    const float share = still ? 1.0f : std::clamp((at - delay) / duration, 0.0f, 1.0f);
    const float eased = share < 0.5f ? 4.0f * share * share * share : 1.0f - std::pow(-2.0f * share + 2.0f, 3.0f) * 0.5f;
    value = share >= 1.0f ? to : from + (to - from) * eased;
    return value != to;
}

void App::setup_endurance_icon() {
    Rcustom_set_paint_callback(id("encore.toggle.icon"), [](Rid, RPainter* painter, float width, float, void* user) {
        static_cast<App*>(user)->paint_endurance_icon(painter, width);
    }, this);
}

void App::paint_endurance_icon(RPainter* painter, float width) {
    auto& ship = ship_;
    const auto row = id("encore.toggle");
    const bool on = encore_.on, still = Raccessibility_get_reduce_motion() || !ship.drawn;
    const bool turned_now = on != ship.on;
    if (turned_now) {
        ship.on = on;
        ship.hold = true;            // the pointer that pressed it asks for nothing more until it leaves
        // Spin goes on the way it was going: to the corners when on, to rest when off.
        const float turns = std::floor(ship.spin.value / 360.0f);
        if (on) {
            ship.dock.go(1.0f, 0.0f, 0.55f);
            ship.spin.go((turns + 1.0f) * 360.0f + 45.0f, 0.15f, 1.25f);
            ship.open.go(1.0f, 0.5f, 0.75f);
        } else {
            ship.dock.go(0.0f, 0.2f, 0.6f);
            ship.spin.go((turns + 1.0f) * 360.0f, 0.0f, 1.2f);
            ship.open.go(0.0f, 0.3f, 0.8f);
        }
    }
    for (int i = 0; i < 4; ++i) {
        const float lit = on ? 1.0f : 0.0f;
        const float after = !turned_now ? 0.0f : on ? 0.75f + 0.13f * static_cast<float>(i) : 0.07f * static_cast<float>(3 - i);
        ship.light[static_cast<size_t>(i)].go(lit, after, 0.28f);
    }
    // Opening the places takes a long frame: time here goes on by short steps, so none of the move is lost.
    const auto now = std::chrono::steady_clock::now();
    const float seconds = ship.moving ? std::clamp(std::chrono::duration<float>(now - ship.last).count(), 0.0f, 1.0f / 30.0f) : 0.0f;
    ship.last = now;
    ship.drawn = true;
    const float before = ship.spin.value;
    bool moving = ship.dock.step(seconds, still);
    moving = ship.spin.step(seconds, still) || moving;
    moving = ship.open.step(seconds, still) || moving;
    for (auto& light : ship.light) moving = light.step(seconds, still) || moving;
    ship.moving = moving;
    if (!moving) ship.spin.value = ship.spin.from = ship.spin.to = ship.spin.to - 360.0f * std::floor(ship.spin.to / 360.0f);
    const float speed = seconds > 0.0f && moving ? std::clamp((ship.spin.value - before) / seconds / 600.0f, 0.0f, 1.0f) : 0.0f;

    const bool pointed = Rwidget_is_hovered(row);
    if (!pointed) ship.hold = false;
    const bool wanted = !ship.hold && (pointed || Rwidget_is_focus_visible(row));
    const float t = std::clamp(Rdraw_spring(painter, &ship.hover, wanted ? 1.0f : 0.0f, R_MOTION_SMOOTH), 0.0f, 1.0f);
    const float pose = Raccessibility_get_reduce_motion() ? 0.0f : t;

    Pen pen{painter, width / 24.0f, {}, {}, {}};
    Ink accent{};
    Rwidget_get_color(row, R_COLOR_TEXT, &pen.ink.c[0], &pen.ink.c[1], &pen.ink.c[2], &pen.ink.c[3]);
    Rwidget_get_color(row, R_COLOR_ACCENT, &accent.c[0], &accent.c[1], &accent.c[2], &accent.c[3]);
    // Pointed at, it begins the move a press would make: the ring lifts and turns, or leans back.
    const float open = ship.open.value + pose * (0.35f - 0.7f * ship.open.value);
    const float spin = ship.spin.value + pose * 90.0f * (1.0f - ship.open.value);
    const float wide = 8.6f - 0.4f * open, tall = 5.6f + 2.6f * open;
    pen.pivot[0] = {12.0f, 12.0f};
    pen.angle[0] = -20.0f * (1.0f - open);
    const auto on_ring = [&](float degrees) {
        const float a = degrees * kPi / 180.0f;
        return Dot{12.0f + wide * std::cos(a), 12.0f + tall * std::sin(a)};
    };
    // On, the whole ship is in the accent: nothing else in the header says which state this is.
    const auto hull = mix(pen.ink, accent, ship.open.value);
    constexpr int kSteps = 40;
    for (int i = 0; i < kSteps; ++i) pen.line(on_ring(360.0f * static_cast<float>(i) / kSteps), on_ring(360.0f * static_cast<float>(i + 1) / kSteps), hull, 1.45f);
    constexpr float kBase[] = {180.0f, 270.0f, 90.0f, 0.0f};   // they light in this order
    for (size_t i = 0; i < 4; ++i) {
        const float angle = kBase[i] + spin, lit = ship.light[i].value;
        const auto ink = mix(pen.ink, accent, std::max(lit, t * (1.0f - ship.open.value)));
        if (speed > 0.02f) for (int k = 5; k > 0; --k) {       // what a module leaves behind at speed
            auto trail = accent;
            trail.c[3] *= speed * 0.75f * (1.0f - static_cast<float>(k) / 6.0f);
            pen.line(on_ring(angle - 11.0f * static_cast<float>(k)), on_ring(angle - 11.0f * static_cast<float>(k - 1)), trail, 2.4f);
        }
        // The near side of a tilted ring is larger while it turns.
        const float near = 1.0f + 0.22f * speed * (1.0f - open) * std::sin(angle * kPi / 180.0f);
        pen.dot(on_ring(angle), (2.5f + 0.3f * lit) * near, ink);
    }
    // The light that docks: in from the upper right on a curve, and out the same way.
    const float dock = ship.dock.value * (1.0f - 0.22f * pose * ship.open.value);
    if (dock > 0.0f) {
        auto sky = pen;
        sky.angle[0] = 0.0f;
        const auto way = [](float share) {
            const float k = std::clamp(share, 0.0f, 1.0f), u = 1.0f - k;
            return Dot{22.8f * u * u + 2.0f * 17.5f * u * k + 12.0f * k * k, 1.6f * u * u + 2.0f * 11.0f * u * k + 12.0f * k * k};
        };
        if (ship.dock.value < 1.0f) for (int k = 4; k > 0; --k) {
            auto trail = accent;
            trail.c[3] *= 0.6f * (1.0f - static_cast<float>(k) / 5.0f) * std::min(1.0f, dock * 5.0f);
            const float back = (on ? -0.07f : 0.07f) * static_cast<float>(k);
            sky.line(way(dock + back), way(dock + back * static_cast<float>(k - 1) / static_cast<float>(k)), trail, 1.8f);
        }
        auto light = accent;
        light.c[3] *= std::min(1.0f, dock * 6.0f);
        sky.dot(way(dock), 1.9f, light);
    }
    if (moving) Rwindow_request_redraw(window_);
}

// The mark: a star crossed by its orbit. Every half minute a light flies along the front of the orbit
// and the star answers as it passes. Only in the window being used, never with reduced motion, and
// nothing is drawn between two flybys.
namespace {
constexpr double kFlybyEvery = 30.0;
constexpr float kFlight = 1.5f, kAnswerAt = 0.55f, kAnswer = 1.3f;

// The front half of the orbit, from its left end (0) to its right one (1).
Dot orbit_front(float share) {
    const float a = std::clamp(share, 0.0f, 1.0f) * kPi;
    return turned({12.0f - 10.2f * std::cos(a), 12.0f + 3.5f * std::sin(a)}, {12.0f, 12.0f}, -24.0f);
}
} // namespace

void App::setup_mark() {
    const char* names[] = {"mark-far", "mark-star", "mark-near"};
    for (size_t i = 0; i < std::size(names); ++i) {
        mark_layers_[i] = icon_texture(names[i]);
        if (Rtexture_is_valid(mark_layers_[i])) Rtexture_set_filter(mark_layers_[i], R_FILTER_MIPMAP);   // as soft as the picture it was
    }
    Rcustom_set_paint_callback(id("header.mark"), [](Rid widget, RPainter* painter, float width, float, void* user) {
        static_cast<App*>(user)->paint_mark(widget, painter, width);
    }, this);
    // Pointed at, it answers as the other icons do: the flyby, at once (not again while one is under way).
    Rwidget_set_event_callback(id("header.mark"), [](Rid widget, const REvent* event, void* user) -> int {
        if (event->type != R_EVENT_MOUSE_ENTER) return R_FALSE;
        auto& app = *static_cast<App*>(user);
        const auto now = std::chrono::steady_clock::now();
        if (app.mark_flyby_at_ != std::chrono::steady_clock::time_point{} &&
            std::chrono::duration<float>(now - app.mark_flyby_at_).count() < kAnswerAt + kAnswer) return R_FALSE;
        app.mark_flyby_at_ = now;
        Rwidget_invalidate(widget);
        return R_FALSE;
    }, this);
    double every = kFlybyEvery;
    if (const char* asked = std::getenv("STELLAR_IDE_FLYBY_SECONDS")) every = std::max(0.5, std::atof(asked));   // for captures
    Rtimer_create(every, R_TRUE, [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        if (!Rwindow_is_active(app.window_) || Rwindow_is_minimized(app.window_) || app.splash_.active() || Raccessibility_get_reduce_motion()) return;
        app.mark_flyby_at_ = std::chrono::steady_clock::now();
        Rwidget_invalidate(app.id("header.mark"));
    }, this);
}

void App::paint_mark(Rid widget, RPainter* painter, float size) {
    Ink ink{}, accent{};
    Rwidget_get_color(widget, R_COLOR_TEXT, &ink.c[0], &ink.c[1], &ink.c[2], &ink.c[3]);
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent.c[0], &accent.c[1], &accent.c[2], &accent.c[3]);
    const bool still = Raccessibility_get_reduce_motion() || mark_flyby_at_ == std::chrono::steady_clock::time_point{};
    const float t = still ? 100.0f : std::chrono::duration<float>(std::chrono::steady_clock::now() - mark_flyby_at_).count();
    const auto smooth = [](float v) { v = std::clamp(v, 0.0f, 1.0f); return v * v * (3.0f - 2.0f * v); };
    const float middle = size * 0.5f, u = size / 24.0f;
    const auto layer = [&](int which, float grow, const Ink& c) {
        const float side = size * grow;
        if (Rtexture_is_valid(mark_layers_[which])) Rdraw_image(painter, mark_layers_[which], middle - side * 0.5f, middle - side * 0.5f, side, side, c.c[0], c.c[1], c.c[2], c.c[3]);
    };
    // The star's answer: up in a third of its time, down in the rest.
    const float heard = (t - kAnswerAt) / kAnswer;
    const float answer = heard <= 0.0f || heard >= 1.0f ? 0.0f : heard < 0.38f ? smooth(heard / 0.38f) : 1.0f - smooth((heard - 0.38f) / 0.62f);
    layer(0, 1.0f, ink);
    if (answer > 0.0f) Rdraw_shadow(painter, middle - 2.5f * u, middle - 2.5f * u, 5.0f * u, 5.0f * u, 2.5f * u, 9.0f * u, accent.c[0], accent.c[1], accent.c[2], accent.c[3] * 0.55f * answer);
    layer(1, 1.0f + 0.22f * answer, mix(ink, accent, answer));
    layer(2, 1.0f, ink);
    if (t < kFlight) {
        const float along = smooth(t / kFlight), shown = smooth(t / 0.22f) * smooth((kFlight - t) / 0.27f);
        const auto stroke = [&](Dot a, Dot b, float width, const Ink& c, float alpha) {
            Rdraw_line(painter, a.x * u, a.y * u, b.x * u, b.y * u, width * u, c.c[0], c.c[1], c.c[2], c.c[3] * alpha);
        };
        constexpr int kTail = 10;
        for (int i = kTail; i > 0; --i) {
            const float back = 0.30f * static_cast<float>(i) / kTail, next = 0.30f * static_cast<float>(i - 1) / kTail;
            if (along - next <= 0.0f) continue;
            stroke(orbit_front(along - back), orbit_front(along - next), 2.0f, accent, shown * (1.0f - static_cast<float>(i) / (kTail + 1.0f)));
        }
        // (brighter than the accent on a dark ground, stronger than it on a light one)
        const float light = ink.c[0] + ink.c[1] + ink.c[2] > 1.5f ? 1.0f : 0.0f;
        const Ink spark = mix(accent, Ink{{light, light, light, 1.0f}}, light > 0.5f ? 0.85f : 0.25f);
        const auto head = orbit_front(along);
        stroke({head.x - 0.02f, head.y}, {head.x + 0.02f, head.y}, 5.2f, accent, shown * 0.35f);
        stroke({head.x - 0.02f, head.y}, {head.x + 0.02f, head.y}, 3.4f, spark, shown);
    }
    if (t < kAnswerAt + kAnswer) Rwindow_request_redraw(Rwidget_get_window(widget));
}

} // namespace stellar
