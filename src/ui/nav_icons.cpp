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
    Dot origin{0.0f, 0.0f};   // where the icon's corner is in its widget, in pixels

    Dot at(Dot p) const {
        p = {p.x + shift.x, p.y + shift.y};
        for (int i = 0; i < 2; ++i) if (angle[i] != 0.0f) p = turned(p, pivot[i], angle[i]);
        return {p.x * scale + origin.x, p.y * scale + origin.y};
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

// The heartbeat asked for now: a mechanical heart. It swells once as it is pointed at, and the cog in it turns and stays lit.
void beat(Pen& pen, float t, float) {
    const float swell = 0.10f * std::sin(kPi * t);
    auto heart = pen;
    heart.scale = pen.scale * (1.0f + swell);
    heart.shift = {12.0f / (1.0f + swell) - 12.0f, 12.0f / (1.0f + swell) - 12.0f};
    heart.stroke("M12 7.9A4.4 4.4 0 0 0 3.7 10.4L12 20L20.3 10.4A4.4 4.4 0 0 0 12 7.9", pen.ink);
    // The cog: a ring and six teeth, a sixth of a turn at a time.
    const Dot hub{12.0f, 12.3f};
    heart.ring(hub, 1.7f, pen.lit);
    for (int i = 0; i < 6; ++i) {
        const float a = (static_cast<float>(i) / 6.0f + t / 6.0f) * 2.0f * kPi;
        heart.line({hub.x + 2.3f * std::cos(a), hub.y + 2.3f * std::sin(a)}, {hub.x + 3.3f * std::cos(a), hub.y + 3.3f * std::sin(a)}, pen.lit, 1.5f);
    }
}

// A pull request: the branch that turns back reaches the line it came from, and the commit there lights.
void pull_request(Pen& pen, float t, float u) {
    pen.ring({6.4f, 5.8f}, 2.4f, pen.ink);
    pen.ring({6.4f, 18.2f}, 2.4f, pen.ink);
    pen.stroke("M6.4 8.2V15.8", pen.ink);
    pen.dot({17.6f, 18.2f}, 2.4f, pen.lit);
    pen.stroke("M17.6 15.2V8.8A3 3 0 0 0 14.6 5.8", pen.ink);
    pen.line({14.6f, 5.8f}, {12.0f - 1.6f * t, 5.8f}, pen.ink);
    auto head = pen;
    head.shift = {-1.6f * t, 0.0f};
    head.stroke("M14.2 3.2 11.6 5.8 14.2 8.4", pen.ink);
    pen.dot({6.4f, 5.8f}, 1.3f * u, pen.lit);
}

// The terminal: the prompt steps forward and the line is typed again.
void terminal(Pen& pen, float t, float u) {
    pen.stroke("M6 4.5H18A3 3 0 0 1 21 7.5V16.5A3 3 0 0 1 18 19.5H6A3 3 0 0 1 3 16.5V7.5A3 3 0 0 1 6 4.5", pen.ink);
    auto prompt = pen;
    prompt.shift = {1.2f * t, 0.0f};
    prompt.stroke("M7.4 9.6 10.4 12.2 7.4 14.8", pen.lit);
    const float typed = 4.0f * std::clamp(1.0f - t * 2.2f, 0.0f, 1.0f) + 4.0f * u;
    if (typed > 0.05f) pen.line({12.6f + 1.2f * t, 15.0f}, {12.6f + 1.2f * t + std::min(typed, 4.0f), 15.0f}, pen.ink);
}

struct Icon { const char* row; void (*draw)(Pen&, float, float); };
constexpr Icon kIcons[] = {{"nav.chat", chat}, {"nav.canvas", canvas}, {"nav.workflows", missions}, {"nav.compare", compare}, {"nav.files", files},
    {"nav.agents", agents}, {"nav.review", review}, {"nav.knowledge", knowledge}, {"nav.worktrees", worktrees}, {"nav.remote", remote}, {"nav.automata", automata}, {"nav.settings", settings},
    {"code.annotate", annotate}, {"code.full", full_screen}, {"code.browser", open_out}, {"code.attach", attach},
    {"header.new", new_chat}, {"header.activity", activity},
    {"header.ghosts", gamepad}, {"nav.stage", gamepad}, {"nav.sprites", sprite}, {"nav.music", music}};

// ---- The library's plain actions (DESIGN.md, "The icon button"): each makes one move under the pointer.
void sleep_icon(Pen& pen, float t, float u) {
    auto moon = pen;                 // the moon lies back, and its sleep rises from it
    moon.pivot[0] = {12.0f, 12.0f};
    moon.angle[0] = -14.0f * t;
    moon.stroke("M18.6 14.4A7.6 7.6 0 1 1 9.4 5.2A6.2 6.2 0 0 0 18.6 14.4Z", pen.ink);
    auto z = pen;
    z.shift = {0.6f * t, -1.4f * t};
    z.stroke("M15.2 3.8H19L15.2 8H19", pen.lit);
    if (u > 0.05f) pen.dot({20.6f, 2.6f - 0.8f * u}, 0.9f * u, pen.lit);
}

void wake_icon(Pen& pen, float t, float) {
    pen.ring({12.0f, 12.0f}, 3.7f, pen.ink);   // the sun's rays reach out and turn a step
    pen.dot({12.0f, 12.0f}, 1.2f + 1.3f * t, pen.lit);
    for (int i = 0; i < 8; ++i) {
        const float a = (45.0f * i + 22.5f * t) * kPi / 180.0f, from = 6.4f, to = 8.2f + 1.3f * t;
        pen.line({12.0f + from * std::cos(a), 12.0f + from * std::sin(a)}, {12.0f + to * std::cos(a), 12.0f + to * std::sin(a)}, i % 2 == 0 ? pen.lit : pen.ink);
    }
}

void plus_icon(Pen& pen, float t, float) {
    auto cross = pen;                // the cross makes a quarter turn round what is being made
    cross.pivot[0] = {12.0f, 12.0f};
    cross.angle[0] = 90.0f * t;
    const float gap = 2.6f * t;
    for (const float side : {-1.0f, 1.0f}) {
        cross.line({12.0f, 12.0f + side * (gap + 0.01f)}, {12.0f, 12.0f + side * 7.4f}, pen.ink, 2.0f);
        cross.line({12.0f + side * (gap + 0.01f), 12.0f}, {12.0f + side * 7.4f, 12.0f}, pen.ink, 2.0f);
    }
    pen.dot({12.0f, 12.0f}, 1.9f * t, pen.lit);
}

void expand_icon(Pen& pen, float t, float) {
    pen.dot({12.0f, 12.0f}, 1.4f + 0.8f * t, pen.lit);   // what is opened, between them
    for (const float side : {-1.0f, 1.0f}) {             // the two corners part
        auto corner = pen;
        corner.shift = {side * 1.7f * t, -side * 1.7f * t};
        if (side > 0.0f) corner.stroke("M13.6 4.6H19.4V10.4M19.4 4.6 14.2 9.8", pen.ink);
        else corner.stroke("M10.4 19.4H4.6V13.6M4.6 19.4 9.8 14.2", pen.ink);
    }
}

// Another group: the three places it has make room, and the one to come turns and lights.
void group_new_icon(Pen& pen, float t, float u) {
    const Dot places[] = {{7.0f, 7.0f}, {17.0f, 7.0f}, {7.0f, 17.0f}};
    for (const auto& place : places) {
        auto one = pen;
        const float out = 0.14f * (t - 0.5f * u);
        one.shift = {place.x + (place.x - 12.0f) * out, place.y + (place.y - 12.0f) * out};
        one.stroke("M-2.2 -3.2h4.4a1 1 0 0 1 1 1v4.4a1 1 0 0 1-1 1h-4.4a1 1 0 0 1-1-1v-4.4a1 1 0 0 1 1-1z", pen.ink);
    }
    auto plus = pen;
    plus.pivot[0] = {17.0f, 17.0f};
    plus.angle[0] = 90.0f * t;
    const float arm = 3.4f + 0.7f * t - 0.4f * u;
    plus.line({17.0f - arm, 17.0f}, {17.0f + arm, 17.0f}, pen.lit, 1.9f);
    plus.line({17.0f, 17.0f - arm}, {17.0f, 17.0f + arm}, pen.lit, 1.9f);
}

// Put away: the lid lifts and what is kept goes in.
void archive_icon(Pen& pen, float t, float u) {
    pen.stroke("M5 10v8a1.6 1.6 0 0 0 1.6 1.6h10.8A1.6 1.6 0 0 0 19 18v-8", pen.ink);
    auto lid = pen;
    lid.pivot[0] = {4.0f, 8.5f};
    lid.angle[0] = -9.0f * (t - 0.4f * u);
    lid.shift = {0.0f, -1.6f * (t - 0.4f * u)};
    lid.stroke("M4.6 5h14.8a1 1 0 0 1 1 1v2.4a1 1 0 0 1-1 1H4.6a1 1 0 0 1-1-1V6a1 1 0 0 1 1-1z", pen.ink);
    auto kept = pen;
    kept.shift = {0.0f, -1.4f * t + 2.2f * u};
    kept.line({9.8f, 14.0f}, {14.2f, 14.0f}, pen.lit, 1.9f);
}

void retry_icon(Pen& pen, float t, float) {
    auto arc = pen;                  // it goes round once more
    arc.pivot[0] = {12.0f, 12.0f};
    arc.angle[0] = 180.0f * t;
    arc.stroke("M19.5 12A7.5 7.5 0 1 1 17.3 6.7M17.6 2.6V6.9H13.3", pen.ink);
    pen.dot({12.0f, 12.0f}, 2.0f, pen.lit);
}

void watch_icon(Pen& pen, float t, float) {
    pen.stroke("M2.8 12A10.6 10.6 0 0 1 21.2 12A10.6 10.6 0 0 1 2.8 12Z", pen.ink);
    pen.dot({12.0f - 2.4f + 4.8f * t, 12.0f}, 2.6f, pen.lit);   // the eye looks across
}

void undo_icon(Pen& pen, float t, float) {
    auto back = pen;                 // it goes back a step
    back.shift = {-1.6f * t, 0.0f};
    back.stroke("M8.6 5.4L4 10L8.6 14.6M4 10H14A5.2 5.2 0 0 1 14 20.4H10.4", pen.ink);
    pen.dot({17.6f - 1.6f * t, 15.2f}, 1.6f * t, pen.lit);
}

void keep_icon(Pen& pen, float t, float) {
    pen.line({4.6f, 12.6f}, {9.6f, 17.6f}, pen.lit, 2.0f);   // the tick is drawn through
    const float far = 0.62f + 0.38f * t;
    pen.line({9.6f, 17.6f}, {9.6f + 10.0f * far, 17.6f - 11.2f * far}, pen.lit, 2.0f);
    if (t > 0.05f) pen.dot({19.6f, 6.4f}, 1.3f * t, pen.lit);
}

void trash_icon(Pen& pen, float t, float) {
    pen.stroke("M6.4 8.8L7.3 18.8A2 2 0 0 0 9.3 20.6H14.7A2 2 0 0 0 16.7 18.8L17.6 8.8", pen.ink);
    auto lid = pen;                  // the lid lifts
    lid.pivot[0] = {19.6f, 6.4f};
    lid.angle[0] = 20.0f * t;
    lid.stroke("M4.4 6.4H19.6M9.4 6.4V4.2H14.6V6.4", pen.ink);
    pen.dot({12.0f, 14.4f}, 1.7f, pen.lit);
}

void copy_icon(Pen& pen, float t, float) {
    pen.stroke("M15.2 9.2H19.4V19.4H9.2V15.2", pen.ink);
    auto front = pen;                // the copy comes off the first
    front.shift = {-0.9f * t, -0.9f * t};
    front.stroke("M4.8 4.8H14.8V14.8H4.8Z", pen.ink);
    front.dot({9.8f, 9.8f}, 1.8f, pen.lit);
}

void close_icon(Pen& pen, float t, float) {
    auto cross = pen;
    cross.pivot[0] = {12.0f, 12.0f};
    cross.angle[0] = 90.0f * t;
    cross.line({6.2f, 6.2f}, {17.8f, 17.8f}, pen.ink, 2.0f);
    cross.line({17.8f, 6.2f}, {6.2f, 17.8f}, pen.ink, 2.0f);
    pen.dot({12.0f, 12.0f}, 1.6f * t, pen.lit);
}

void search_icon(Pen& pen, float t, float) {
    auto lens = pen;                 // the lens goes over what it looks for
    lens.shift = {1.6f * t, 1.0f * t};
    lens.ring({10.4f, 10.4f}, 5.9f, pen.ink);
    lens.line({14.8f, 14.8f}, {19.6f, 19.6f}, pen.ink, 2.0f);
    pen.dot({12.0f, 11.4f}, 1.8f, pen.lit);
}

// ---- The signs an agent can wear (agent_icons(), src/core/workspace.cpp): the picture of ui/icons of the same
// name, drawn, with one move. What is filled in the picture is the part in the accent here.
std::vector<Dot> oval(Dot c, float rx, float ry, int steps = 20) {
    std::vector<Dot> out;
    for (int i = 0; i < steps; ++i) { const float a = 2.0f * kPi * i / steps; out.push_back({c.x + rx * std::cos(a), c.y + ry * std::sin(a)}); }
    return out;
}
std::vector<Dot> box(Dot c, float w, float h) { return {{c.x - w / 2, c.y - h / 2}, {c.x + w / 2, c.y - h / 2}, {c.x + w / 2, c.y + h / 2}, {c.x - w / 2, c.y + h / 2}}; }
Ink faded(Ink c, float a) { c.c[3] *= std::clamp(a, 0.0f, 1.0f); return c; }

void sign_team(Pen& pen, float t, float) {
    auto other = pen;                // the one behind steps out
    other.shift = {1.7f * t, -0.4f * t};
    other.stroke("M13.5 4.78A4.2 4.2 0 1 1 15.83 12.18M18.6 14.6C20.2 15.2 21.3 16.4 21.6 18", pen.ink);
    pen.ring({9.2f, 10.6f}, 5.0f, pen.ink);
    pen.line({7.0f, 11.2f}, {11.4f, 9.6f}, pen.lit, 3.2f);
    pen.stroke("M2.6 21.4C3.2 19 5.8 17.4 9.2 17.4C12.6 17.4 15.2 19 15.8 21.4", pen.ink);
}

void sign_compass(Pen& pen, float t, float) {
    pen.ring({12.0f, 12.0f}, 7.0f, pen.ink);
    pen.stroke("M12 2.2V4.2M12 19.8V21.8M2.2 12H4.2M19.8 12H21.8", pen.ink);
    auto needle = pen;               // the needle swings and settles
    needle.pivot[0] = {12.0f, 12.0f};
    needle.angle[0] = 45.0f * t;
    needle.solid({{12, 7.6f}, {13.2f, 10.8f}, {16.4f, 12}, {13.2f, 13.2f}, {12, 16.4f}, {10.8f, 13.2f}, {7.6f, 12}, {10.8f, 10.8f}}, {12, 12}, 0.6f, pen.lit);
}

void sign_launch(Pen& pen, float t, float) {
    pen.dot({5.8f, 18.2f}, 2.6f - 0.5f * t, pen.lit);
    auto way = pen;                  // it leaves
    way.shift = {1.8f * t, -1.2f * t};
    way.stroke("M6.6 12.6C8 8.4 12 5.8 19 5.4M14.6 2.6L19.2 5.4L16 9.8", pen.ink);
}

void sign_worlds(Pen& pen, float t, float) {
    pen.ring({10.0f, 13.6f}, 6.9f, pen.ink);
    pen.stroke("M12.6 7.4C14.6 11 14 16 11 19.4", pen.ink);
    auto moon = pen;                 // the moon goes along its orbit
    moon.pivot[0] = {10.0f, 13.6f};
    moon.angle[0] = 46.0f * t;
    moon.dot({19.2f, 5.2f}, 2.4f, pen.lit);
}

void sign_station(Pen& pen, float t, float) {
    auto ring = pen;                 // the four on the ring move a quarter round
    ring.pivot[0] = {12.0f, 12.0f};
    ring.angle[0] = -20.0f;
    ring.stroke("M3.4 12A8.6 5.6 0 1 0 20.6 12A8.6 5.6 0 1 0 3.4 12", pen.ink);
    for (int i = 0; i < 4; ++i) {
        const float a = (90.0f * i + 90.0f * t) * kPi / 180.0f;
        ring.dot({12.0f + 8.6f * std::cos(a), 12.0f + 5.6f * std::sin(a)}, 2.4f, pen.lit);
    }
}

void sign_build(Pen& pen, float t, float) {
    pen.stroke("M14.6 6.6A7.4 7.4 0 1 0 14.6 17.4", pen.ink);
    auto part = pen;                 // the part turns into its place
    part.pivot[0] = {16.2f, 12.0f};
    part.angle[0] = -20.0f + 65.0f * t;
    part.shift = {-1.3f * t, 0.0f};
    part.solid(box({16.2f, 12.0f}, 5.0f, 5.0f), {16.2f, 12.0f}, 1.0f, pen.lit);
    pen.line({21.4f, 10.2f}, {21.4f, 13.8f}, pen.ink, 1.5f);
}

void sign_code(Pen& pen, float t, float) {
    auto left = pen, right = pen;    // the brackets open round what is written
    left.shift = {-1.3f * t, 0.0f};
    right.shift = {1.3f * t, 0.0f};
    left.stroke("M7.6 6.6L2.8 12L7.6 17.4", pen.ink);
    right.stroke("M16.4 6.6L21.2 12L16.4 17.4", pen.ink);
    pen.dot({12.0f, 12.0f}, 2.1f + 0.9f * t, pen.lit);
}

void sign_tool(Pen& pen, float t, float) {
    auto wrench = pen;               // the wrench gives a turn
    wrench.pivot[0] = {12.0f, 12.0f};
    wrench.angle[0] = -26.0f * t;
    wrench.stroke("M14.7 6.3a4 4 0 0 0-5-5L12 3.6 9.6 6 7.3 3.7a4 4 0 0 0 5 5L4 17a2.1 2.1 0 0 0 3 3l8.3-8.3a4 4 0 0 0 5-5L18 9l-2.4-2.4L18 4.3a4 4 0 0 0-3.3 2z", pen.ink);
    wrench.dot({5.5f, 18.5f}, 1.2f * t, pen.lit);
}

void sign_design(Pen& pen, float t, float) {
    pen.dot({3.2f + 1.2f * t, 15.4f - 0.3f * t}, 1.9f, pen.lit);   // light goes in, and comes out wider
    pen.line({5.8f + 1.0f * t, 14.6f - 0.3f * t}, {9.4f, 13.6f}, pen.ink);
    pen.stroke("M13 4.4L19.4 17.4H6.6Z", pen.ink);
    pen.line({17.2f, 11.8f}, {21.4f + 1.2f * t, 10.0f - 0.9f * t}, pen.lit);
    pen.line({18.4f, 14.6f}, {21.6f + 1.2f * t, 14.6f + 0.6f * t}, pen.lit);
}

void sign_data(Pen& pen, float t, float) {
    auto stack = pen;                // the top record lifts off
    stack.pivot[0] = {12.0f, 12.0f};
    stack.angle[0] = -20.0f;
    stack.stroke("M4.4 12A7.6 2.8 0 0 0 19.6 12M4.4 17.4A7.6 2.8 0 0 0 19.6 17.4", pen.ink);
    stack.shift = {0.0f, -1.9f * t};
    stack.solid(oval({12.0f, 6.6f}, 7.2f, 2.4f), {12.0f, 6.6f}, 0.8f, pen.lit);
}

void sign_sheet(Pen& pen, float t, float) {
    pen.stroke("M5.2 4.4H18.8A1.8 1.8 0 0 1 20.6 6.2V17.8A1.8 1.8 0 0 1 18.8 19.6H5.2A1.8 1.8 0 0 1 3.4 17.8V6.2A1.8 1.8 0 0 1 5.2 4.4ZM3.4 9.4H20.6M9.4 4.4V19.6", pen.ink);
    pen.dot({15.0f, 12.3f + 4.4f * t}, 2.0f, pen.lit);   // the cell in hand goes to the next row
}

void sign_quality(Pen& pen, float t, float) {
    pen.ring({12.0f, 12.0f}, 7.6f, pen.ink);
    for (int i = 0; i < 4; ++i) {    // the sights close on it
        const float a = kPi * 0.5f * i, in = 7.2f - 1.4f * t, out = 10.2f - 1.4f * t;
        pen.line({12.0f + in * std::cos(a), 12.0f + in * std::sin(a)}, {12.0f + out * std::cos(a), 12.0f + out * std::sin(a)}, pen.ink);
    }
    const float k = 1.0f + 0.3f * t;
    pen.solid({{12, 12 - 3.8f * k}, {12 + 0.9f * k, 12 - 0.9f * k}, {12 + 3.8f * k, 12}, {12 + 0.9f * k, 12 + 0.9f * k}, {12, 12 + 3.8f * k}, {12 - 0.9f * k, 12 + 0.9f * k}, {12 - 3.8f * k, 12}, {12 - 0.9f * k, 12 - 0.9f * k}}, {12, 12}, 0.5f, pen.lit);
}

void sign_security(Pen& pen, float t, float) {
    pen.stroke("M12 2.6L19.6 5.6V11.2C19.6 15.8 16.4 19.6 12 21.4C7.6 19.6 4.4 15.8 4.4 11.2V5.6Z", pen.ink);
    pen.dot({12.0f, 11.6f}, 3.0f - 0.7f * t, pen.lit);   // what it guards is ringed
    if (t > 0.03f) pen.ring({12.0f, 11.6f}, 2.6f + 2.2f * t, faded(pen.lit, t));
}

void sign_decision(Pen& pen, float t, float) {
    pen.stroke("M12 3.6V20.4M7.6 20.4H16.4", pen.ink);
    const Dot left = turned({4.6f, 7.8f}, {12.0f, 6.7f}, 13.0f * t), right = turned({19.4f, 5.6f}, {12.0f, 6.7f}, 13.0f * t);
    pen.line(left, right, pen.ink);  // the side that weighs more goes down
    pen.ring({left.x + 0.2f, left.y + 4.6f}, 2.4f, pen.ink);
    pen.dot({right.x - 0.2f, right.y + 4.6f}, 2.6f, pen.lit);
}

void sign_research(Pen& pen, float t, float) {
    auto dish = pen;                 // the dish turns to another part of the sky
    dish.pivot[0] = {12.0f, 12.0f};
    dish.angle[0] = -20.0f + 32.0f * t;
    dish.stroke("M3.6 7.2A8.4 8.4 0 0 0 20.4 7.2ZM12 7.2V2.6", pen.ink);
    dish.dot({12.0f, 2.4f}, 1.7f, pen.lit);
    pen.stroke("M11.4 16.6L9 21.6H15.4", pen.ink);
}

void sign_papers(Pen& pen, float t, float) {
    auto top = pen, low = pen;       // the top sheet is taken up
    top.shift = {0.0f, -1.7f * t};
    low.shift = {0.0f, 0.8f * t};
    top.stroke("M12 3.4L20 7.2L12 11L4 7.2Z", pen.lit);
    pen.stroke("M4 12L12 15.8L20 12", pen.ink);
    low.stroke("M4 16.8L12 20.6L20 16.8", pen.ink);
}

void sign_watch(Pen& pen, float t, float) {
    pen.stroke("M16.3 4.9A8.4 8.4 0 1 0 19.4 8.6", pen.ink);
    pen.line({12.0f, 12.0f}, {15.4f, 14.2f}, pen.ink);
    pen.line({12.0f, 12.0f}, turned({12.0f, 7.4f}, {12.0f, 12.0f}, 90.0f * t), pen.ink);   // time passes
    pen.dot({19.6f, 4.4f}, 2.0f + 0.5f * t, pen.lit);
}

void sign_news(Pen& pen, float t, float) {
    const float k = 1.0f + 0.28f * t;   // the pulse beats higher
    pen.line({3.0f, 12.0f}, {6.6f, 12.0f}, pen.ink);
    pen.line({6.6f, 12.0f}, {8.8f, 12.0f - 6.2f * k}, pen.ink);
    pen.line({8.8f, 12.0f - 6.2f * k}, {13.4f, 12.0f + 6.2f * k}, pen.ink);
    pen.line({13.4f, 12.0f + 6.2f * k}, {15.6f, 12.0f}, pen.ink);
    pen.line({15.6f, 12.0f}, {17.6f, 12.0f}, pen.ink);
    pen.dot({20.0f, 12.0f}, 1.9f + 0.7f * t, pen.lit);
}

void sign_writing(Pen& pen, float t, float) {
    pen.stroke("M2.6 18.8C5.2 18.6 6.2 15.4 8.6 15.4C11 15.4 11.4 18.2 13.8 17.8C15.8 17.4 16.4 14.2 17.4 11.8", pen.ink);
    pen.dot({18.8f + 0.9f * t, 8.4f - 1.3f * t}, 2.6f, pen.lit);     // the nib goes on, and the line under it grows
    pen.line({3.0f, 21.4f}, {12.0f + 5.5f * t, 21.4f}, pen.ink, 1.5f);
}

void sign_report(Pen& pen, float t, float) {
    pen.stroke("M6 3H14.2L18 6.8V21H6Z", pen.ink);
    pen.line({9.4f, 12.4f}, {14.6f, 12.4f}, pen.lit);                // one more line is written
    pen.line({9.4f, 16.4f}, {9.4f + 5.2f * (0.45f + 0.55f * t), 16.4f}, pen.lit);
    if (t > 0.03f) pen.line({9.4f, 8.4f}, {9.4f + 2.6f * t, 8.4f}, faded(pen.lit, t));
}

void sign_talk(Pen& pen, float t, float) {
    pen.stroke("M3 4.5H21V16H3ZM12 16V20.6M7.8 20.6H16.2", pen.ink);
    pen.dot({12.0f, 10.2f}, 2.0f, pen.lit);                          // what is shown reaches the room
    if (t > 0.03f) pen.ring({12.0f, 10.2f}, 2.2f + 2.4f * t, faded(pen.lit, 1.0f - 0.5f * t));
}

void sign_picture(Pen& pen, float t, float) {
    pen.stroke("M5.4 4.4H18.6A2.4 2.4 0 0 1 21 6.8V17.2A2.4 2.4 0 0 1 18.6 19.6H5.4A2.4 2.4 0 0 1 3 17.2V6.8A2.4 2.4 0 0 1 5.4 4.4ZM4 17.6L9 12.4L12.8 15.8L15.6 13.4L20 17.6", pen.ink);
    pen.dot({16.0f, 9.0f - 1.3f * t}, 1.8f + 0.5f * t, pen.lit);     // the sun rises
}

void sign_operations(Pen& pen, float t, float) {
    auto craft = pen;                // the craft levels out and opens its panels
    craft.pivot[0] = {12.0f, 12.0f};
    craft.angle[0] = -20.0f + 20.0f * t;
    craft.solid(box({12.0f, 12.0f}, 4.2f, 4.2f), {12.0f, 12.0f}, 0.9f, pen.lit);
    craft.stroke("M12 9.6V6.4", pen.ink);
    const float out = 1.2f * t;
    craft.stroke("M7.4 12H9.6M14.4 12H16.6", pen.ink);
    auto wing = craft;
    wing.shift = {-out, 0.0f};
    wing.stroke("M2.4 10H7.4V14H2.4Z", pen.ink);
    wing.shift = {out, 0.0f};
    wing.stroke("M16.6 10H21.6V14H16.6Z", pen.ink);
}

void sign_workflow(Pen& pen, float t, float) {
    auto way = pen;                  // what is done is carried to the next
    way.pivot[0] = {12.0f, 12.0f};
    way.angle[0] = -20.0f;
    way.stroke("M3 15.2A9 6 0 0 1 17.6 8.2M14.6 6.4L17.6 8.2L16.4 11.4", pen.ink);
    auto load = pen;
    load.pivot[0] = {18.4f, 16.9f};
    load.angle[0] = -20.0f;
    load.shift = {-1.8f * t, -1.0f * t};
    load.solid(box({18.4f, 16.9f}, 5.6f, 4.6f), {18.4f, 16.9f}, 1.0f, pen.lit);
}

void stop_icon(Pen& pen, float t, float) {
    const float k = 13.0f - 2.0f * t;   // it closes in
    pen.solid(box({12.0f, 12.0f}, k, k), {12.0f, 12.0f}, 2.0f, pen.lit);
}

void more_icon(Pen& pen, float t, float) {
    for (int i = 0; i < 3; ++i) {    // the three rise one after another
        const float at = std::clamp(t * 1.6f - 0.3f * i, 0.0f, 1.0f);
        pen.dot({5.5f + 6.5f * i, 12.0f - 2.6f * std::sin(at * kPi)}, 1.7f, i == 1 ? pen.lit : pen.ink);
    }
}

void sync_icon(Pen& pen, float t, float) {
    auto round = pen;                // the two arrows go half round
    round.pivot[0] = {12.0f, 12.0f};
    round.angle[0] = 180.0f * t;
    round.stroke("M19.4 9.4A7.8 7.8 0 0 0 5.4 8M19.8 4.6V9.6H14.8", pen.ink);
    round.stroke("M4.6 14.6A7.8 7.8 0 0 0 18.6 16M4.2 19.4V14.4H9.2", pen.lit);
}

void commit_icon(Pen& pen, float t, float) {
    pen.line({2.6f, 12.0f}, {7.6f, 12.0f}, pen.ink);                 // the commit is made on the line
    pen.line({16.4f, 12.0f}, {21.4f, 12.0f}, pen.ink);
    pen.ring({12.0f, 12.0f}, 4.4f, pen.ink);
    if (t > 0.03f) pen.dot({12.0f, 12.0f}, 2.6f * t, pen.lit);
}

void note_add_icon(Pen& pen, float t, float) {
    pen.stroke("M13 3H6a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h9M13 3v5h5M13 3l5 5v4", pen.ink);
    auto plus = pen;                 // the plus turns a quarter as the new page is taken
    plus.pivot[0] = {18.5f, 18.0f};
    plus.angle[0] = 90.0f * t;
    plus.line({18.5f, 14.6f}, {18.5f, 21.4f}, pen.lit, 2.0f);
    plus.line({15.1f, 18.0f}, {21.9f, 18.0f}, pen.lit, 2.0f);
}

void guide_icon(Pen& pen, float t, float) {
    pen.stroke("M14 3H6a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V9zM14 3v6h6", pen.ink);
    pen.line({8.0f, 13.0f}, {16.0f, 13.0f}, pen.lit);                 // the page is read: a line more
    pen.line({8.0f, 17.0f}, {13.0f + 3.0f * t, 17.0f}, pen.lit);
}

void skill_icon(Pen& pen, float t, float) {
    auto spark = pen;                // the spark turns and a small one lights beside it
    spark.pivot[0] = {11.0f, 13.0f};
    spark.angle[0] = 45.0f * t;
    const float k = 1.0f + 0.12f * t;
    spark.solid({{11, 13 - 8 * k}, {12.6f, 11.4f}, {11 + 8 * k, 13}, {12.6f, 14.6f}, {11, 13 + 8 * k}, {9.4f, 14.6f}, {11 - 8 * k, 13}, {9.4f, 11.4f}}, {11, 13}, 0.5f, pen.lit);
    if (t > 0.03f) pen.solid({{19.5f, 2.6f}, {20.2f, 4.8f}, {22.4f, 5.5f}, {20.2f, 6.2f}, {19.5f, 8.4f}, {18.8f, 6.2f}, {16.6f, 5.5f}, {18.8f, 4.8f}}, {19.5f, 5.5f}, 0.4f, faded(pen.lit, t));
}

// The Scratch: a place with no walls yet (four corners, no sides) and the spark of what starts in it.
void scratch_icon(Pen& pen, float t, float) {
    auto corners = pen;              // the corners give way as the spark grows
    for (int i = 0; i < 4; ++i) {
        const float sx = i % 2 ? 1.0f : -1.0f, sy = i / 2 ? 1.0f : -1.0f, o = 0.9f * t;
        const Dot c{12.0f + sx * (8.6f + o), 12.0f + sy * (8.6f + o)};
        corners.line({c.x - sx * 3.6f, c.y}, c, pen.ink);
        corners.line(c, {c.x, c.y - sy * 3.6f}, pen.ink);
    }
    auto spark = pen;
    spark.pivot[0] = {12.0f, 12.0f};
    spark.angle[0] = 45.0f * t;
    const float k = 6.4f + 1.0f * t, w = 1.7f;
    spark.solid({{12, 12 - k}, {12 + w, 12 - w}, {12 + k, 12}, {12 + w, 12 + w}, {12, 12 + k}, {12 - w, 12 + w}, {12 - k, 12}, {12 - w, 12 - w}}, {12, 12}, 0.5f, pen.lit);
}

void export_icon(Pen& pen, float t, float) {
    pen.stroke("M4 14.5V18.5A1.8 1.8 0 0 0 5.8 20.3H18.2A1.8 1.8 0 0 0 20 18.5V14.5", pen.ink);
    auto arrow = pen;                // what was made goes out
    arrow.shift = {0.0f, -2.0f * t};
    arrow.stroke("M12 15.5V5.2M7.8 9.2L12 5L16.2 9.2", pen.lit);
}

// Icons made in code, where a button is: the same family, the same one move under the pointer.
// This is the library: every drawn icon by its name, for an IconButton (ui/widgets.xml) or App::moving_face.
struct Moving { const char* kind; void (*draw)(Pen&, float, float); };
constexpr Moving kMoving[] = {{"beat", beat}, {"open-out", open_out}, {"pull-request", pull_request}, {"terminal", terminal},
    {"sleep", sleep_icon}, {"wake", wake_icon}, {"plus", plus_icon}, {"retry", retry_icon}, {"watch", watch_icon}, {"undo", undo_icon},
    {"expand", expand_icon}, {"group-new", group_new_icon}, {"archive", archive_icon}, {"keep", keep_icon}, {"trash", trash_icon}, {"copy", copy_icon}, {"close", close_icon}, {"search", search_icon},
    {"annotate", annotate}, {"full-screen", full_screen}, {"attach", attach}, {"settings", settings}, {"chat", chat}, {"new-chat", new_chat},
    {"activity", activity}, {"review", review}, {"files", files}, {"agents", agents}, {"knowledge", knowledge}, {"worktrees", worktrees},
    {"compare", compare}, {"missions", missions}, {"canvas", canvas}, {"remote", remote}, {"automata", automata}, {"gamepad", gamepad}, {"sprite", sprite}, {"music", music}, {"guide", guide_icon}, {"scratch", scratch_icon}, {"note-add", note_add_icon}, {"sync", sync_icon}, {"commit", commit_icon}, {"stop", stop_icon}, {"more", more_icon}, {"schedule", sign_watch}, {"skill", skill_icon}, {"export", export_icon},
    // An agent's signs, by the names of agent_icons().
    {"nav-agents", agents}, {"team", sign_team}, {"compass", sign_compass}, {"launch", sign_launch}, {"worlds", sign_worlds}, {"nav-knowledge", knowledge},
    {"encore", sign_station}, {"kind-build", sign_build}, {"space-code", sign_code}, {"tool", sign_tool}, {"nav-canvas", canvas}, {"kind-design", sign_design},
    {"kind-data", sign_data}, {"space-sheet", sign_sheet}, {"nav-worktrees", worktrees}, {"kind-quality", sign_quality}, {"nav-review", review},
    {"kind-security", sign_security}, {"space-decision", sign_decision}, {"kind-research", sign_research}, {"space-papers", sign_papers},
    {"space-look", sign_watch}, {"space-news", sign_news}, {"kind-writing", sign_writing}, {"space-report", sign_report}, {"space-talk", sign_talk},
    {"space-picture", sign_picture}, {"kind-operations", sign_operations}, {"kind-workflow", sign_workflow}, {"nav-workflows", missions}, {"nav-remote", remote}};

// The IconButtons of ui/main.xml and what each wears (a button whose sign changes is bound again where it changes).
struct Worn { const char* place; const char* kind; };
constexpr Worn kWorn[] = {{"automata.toggle", "sleep"}, {"automata.new", "plus"}, {"encore.group.new", "group-new"}, {"threads.view", "archive"}, {"mission.review", "retry"}, {"mission.sync", "sync"}, {"mission.enter", "open-out"}, {"mission.land", "commit"}, {"mission.apply", "keep"}, {"mission.discard", "trash"}, {"mission.apply_hunk", "keep"}, {"notes.add", "note-add"}, {"settings.store.copy", "copy"}, {"settings.store.backups.remove", "trash"}, {"alerts.clear", "trash"}, {"activity.review.code", "review"}, {"activity.review.knowledge", "review"}, {"proposal.more", "guide"}, {"proposal.source", "space-code"}, {"proposal.discard.all", "trash"}, {"automaton.file.save", "keep"}, {"turn.stop", "stop"}, {"turn.chat", "chat"}, {"turn.close", "close"}, {"close.endurance.recurrence.toggle", "close"}, {"close.agent.docs.toggle", "close"}, {"close.agent.captain.toggle", "close"}, {"theme.gallery.close", "close"}, {"close.solo.panel", "close"}, {"agent.docs.toggle", "guide"}, {"agent.skills.attach", "skill"}, {"agent.captain.toggle", "compass"}, {"tesseract.export", "export"}, {"tesseract.pages", "space-papers"}, {"tesseract.page.new", "plus"}, {"endurance.recurrence.toggle", "schedule"}, {"endurance.launch", "launch"}, {"endurance.more", "more"}};

void paint_icon(Rid row, RSpring& spring, void (*draw)(Pen&, float, float), RPainter* painter, float width, bool filled = false, bool accent_ink = false, bool danger_ink = false) {
    if (!Rwidget_is_valid(row)) return;
    const bool wanted = Rwidget_is_hovered(row) || Rwidget_is_focus_visible(row);
    const float t = std::clamp(Rdraw_spring(painter, &spring, wanted ? 1.0f : 0.0f, R_MOTION_SMOOTH), 0.0f, 1.0f);
    Pen pen{painter, width / 24.0f, {}, {}, {}};
    Ink accent{};
    Rwidget_get_color(row, R_COLOR_TEXT, &pen.ink.c[0], &pen.ink.c[1], &pen.ink.c[2], &pen.ink.c[3]);
    Rwidget_get_color(row, R_COLOR_ACCENT, &accent.c[0], &accent.c[1], &accent.c[2], &accent.c[3]);
    // (on a filled button both are the colour that reads on the accent)
    if (filled) Rwidget_get_color(row, R_COLOR_ACCENT_TEXT, &pen.ink.c[0], &pen.ink.c[1], &pen.ink.c[2], &pen.ink.c[3]);
    pen.lit = filled ? pen.ink : mix(pen.ink, accent, t);
    // (a sign that is the chosen one, or stands on an accent tint, is in the accent whole)
    if (accent_ink) pen.ink = pen.lit = accent;
    // (Stop is in the danger colour, on a quiet button: the square was lost in the dark on a filled one)
    if (danger_ink) { Rwidget_get_color(row, R_COLOR_DANGER, &pen.ink.c[0], &pen.ink.c[1], &pen.ink.c[2], &pen.ink.c[3]); pen.lit = pen.ink; }
    const float pose = Raccessibility_get_reduce_motion() ? 0.0f : t;
    draw(pen, pose, std::clamp((pose - 0.35f) / 0.65f, 0.0f, 1.0f));
}

} // namespace

// A drawn icon for a custom widget that answers `row` (the button it stands in). `key` names it across
// rebuilds of the place it is in, so a move under way is not cut when the place is drawn again.
void App::bind_moving_icon(Rid custom, Rid row, const std::string& key, const char* kind) {
    auto& icon = moving_icons_[key];
    icon.row = row;
    icon.which = 0;
    for (size_t i = 0; i < std::size(kMoving); ++i) if (std::string_view(kMoving[i].kind) == kind) icon.which = static_cast<int>(i);
    Rwidget_set_hit_testable(custom, R_FALSE);
    Rwidget_set_accessible_hidden(custom, R_TRUE);
    Rcustom_set_paint_callback(custom, [](Rid, RPainter* painter, float width, float, void* user) {
        auto& icon = *static_cast<NavIcon*>(user);
        paint_icon(icon.row, icon.spring, kMoving[icon.which].draw, painter, width, icon.filled, icon.accent, icon.danger);
    }, &icon);
    Rwidget_invalidate(custom);
}

bool App::moving_icon_known(const std::string& kind) const {
    for (const auto& one : kMoving) if (kind == one.kind) return true;
    return false;
}

// ---- Tabs with signs ---------------------------------------------------------------------------------
namespace {
constexpr float kTabSign = 16.0f, kTabSignGap = 7.0f;
float text_wide(float size, const std::string& text) {
    float w = 0.0f, h = 0.0f;
    Rfont_measure_text(R_INVALID_ID, size, text.c_str(), &w, &h);
    return w;
}
}

void App::dress_tabs(const char* name, std::initializer_list<std::pair<const char*, const char*>> tabs) {
    auto& dress = tab_dress_[name];
    dress.tabs = id(name);
    dress.layer = id((std::string(name) + ".icons").c_str());
    if (!Rwidget_is_valid(dress.tabs) || !Rwidget_is_valid(dress.layer)) return;
    // Room for the sign: as many spaces before the words as the sign and its gap are wide.
    const float size = Rwidget_get_metric(dress.tabs, R_METRIC_FONT_SIZE);
    dress.pad.clear();
    while (dress.pad.size() < 24 && text_wide(size, "x" + dress.pad + "x") - text_wide(size, "xx") < kTabSign + kTabSignGap) dress.pad += ' ';
    // (a bar that is built again, as the one in an automaton's pane, is dressed again from nothing)
    dress.which.clear();
    dress.titles.clear();
    dress.springs.clear();
    dress.hot = -1;
    int index = 0;
    for (const auto& [title, kind] : tabs) {
        int which = 0;
        for (size_t i = 0; i < std::size(kMoving); ++i) if (std::string_view(kMoving[i].kind) == kind) which = static_cast<int>(i);
        dress.which.push_back(which);
        dress.titles.push_back(title);
        dress.springs.push_back({});
        Rtab_view_set_tab_title(dress.tabs, Rtab_view_get_tab(dress.tabs, index), (dress.pad + title).c_str());
        ++index;
    }
    Rwidget_set_user_handle(dress.layer, &dress);
    Rcustom_set_paint_callback(dress.layer, [](Rid layer, RPainter* painter, float, float, void*) {
        auto& dress = *static_cast<App::TabDress*>(Rwidget_get_user_handle(layer));
        const float size = Rwidget_get_metric(dress.tabs, R_METRIC_FONT_SIZE), padding = Rwidget_get_metric(dress.tabs, R_METRIC_PADDING_X);
        const float bar = Rwidget_get_metric(dress.tabs, R_METRIC_CONTROL_HEIGHT) + 2.0f;
        const int open = Rtab_view_get_active(dress.tabs);
        Ink text{}, accent{};
        Rwidget_get_color(dress.tabs, R_COLOR_TEXT, &text.c[0], &text.c[1], &text.c[2], &text.c[3]);
        Rwidget_get_color(dress.tabs, R_COLOR_ACCENT, &accent.c[0], &accent.c[1], &accent.c[2], &accent.c[3]);
        float x = 0.0f;
        for (size_t i = 0; i < dress.titles.size(); ++i) {
            // (as Raven's bar measures a tab: its words, the padding at both sides, and four)
            const float wide = text_wide(size, dress.pad + dress.titles[i]) + padding * 2.0f + 4.0f;
            const float t = std::clamp(Rdraw_spring(painter, &dress.springs[i], static_cast<int>(i) == dress.hot ? 1.0f : 0.0f, R_MOTION_SMOOTH), 0.0f, 1.0f);
            Pen pen{painter, kTabSign / 24.0f, {}, {}, {}};
            pen.origin = {std::round(x + padding + 2.0f), std::round((bar - kTabSign) * 0.5f)};
            pen.ink = text;
            if (static_cast<int>(i) != open) pen.ink.c[3] *= 0.7f;   // (the words of a tab that is not open are dimmer too)
            pen.lit = mix(pen.ink, accent, t);
            const float pose = Raccessibility_get_reduce_motion() ? 0.0f : t;
            kMoving[dress.which[i]].draw(pen, pose, std::clamp((pose - 0.35f) / 0.65f, 0.0f, 1.0f));
            x += wide;
        }
    }, this);
}

// A tab's words changed (a count after them): the room for its sign stays.
void App::set_tab_title(const char* name, int index, const std::string& title) {
    const auto found = tab_dress_.find(name);
    const auto tabs = id(name);
    if (found == tab_dress_.end() || index < 0 || index >= static_cast<int>(found->second.titles.size())) {
        Rtab_view_set_tab_title(tabs, Rtab_view_get_tab(tabs, index), title.c_str());
        return;
    }
    if (found->second.titles[index] == title) return;
    found->second.titles[index] = title;
    Rtab_view_set_tab_title(tabs, Rtab_view_get_tab(tabs, index), (found->second.pad + title).c_str());
    Rwidget_invalidate(found->second.layer);
}

// Each frame: which tab the pointer is over, so its sign makes its move; the open tab's sign follows the bar.
void App::tick_tab_icons() {
    float mx = 0.0f, my = 0.0f;
    Rwindow_get_mouse_position(window_, &mx, &my);
    for (auto& [name, dress] : tab_dress_) {
        if (!Rwidget_is_valid(dress.tabs) || !Rwidget_is_valid(dress.layer)) continue;
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        Rwidget_get_rect(dress.tabs, &x, &y, &w, &h);
        const float size = Rwidget_get_metric(dress.tabs, R_METRIC_FONT_SIZE), padding = Rwidget_get_metric(dress.tabs, R_METRIC_PADDING_X);
        const float bar = Rwidget_get_metric(dress.tabs, R_METRIC_CONTROL_HEIGHT) + 2.0f;
        int hot = -1;
        if (w > 0.0f && my >= y && my < y + bar && Rwidget_is_hovered(dress.tabs)) {
            float at = x;
            for (size_t i = 0; i < dress.titles.size(); ++i) {
                const float wide = text_wide(size, dress.pad + dress.titles[i]) + padding * 2.0f + 4.0f;
                if (mx >= at && mx < at + wide) hot = static_cast<int>(i);
                at += wide;
            }
        }
        const int open = Rtab_view_get_active(dress.tabs);
        static std::map<std::string, int> opened;
        if (hot != dress.hot || opened[name] != open) {
            dress.hot = hot;
            opened[name] = open;
            Rwidget_invalidate(dress.layer);
        }
    }
}

// Every IconButton of the layout gets its drawn sign.
void App::bind_icon_buttons() {
    for (const auto& worn : kWorn) wear_icon(worn.place, worn.kind);
}

// An IconButton's sign, by the name of the place it was given: {Place} is the button and {Place}.icon its sign.
void App::wear_icon(const std::string& place, const char* kind, bool filled) {
    const auto button = id(place.c_str()), sign = id((place + ".icon").c_str());
    if (!Rwidget_is_valid(button) || !Rwidget_is_valid(sign)) return;
    bind_moving_icon(sign, button, place, kind);
    moving_icons_[place].filled = filled;
}

// The face of a button made in code: its drawn icon, then its words (none for an icon alone).
void App::moving_face(Rid button, const std::string& key, const char* kind, const std::string& words, float size) {
    const auto face = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(face, 8);
    Rwidget_set_hit_testable(face, R_FALSE);
    Rslot_set_halign(face, R_HALIGN_CENTER);
    Rslot_set_valign(face, R_VALIGN_CENTER);
    const auto custom = Rwidget_add_child(face, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(custom, size, size);
    Rslot_set_valign(custom, R_VALIGN_CENTER);
    bind_moving_icon(custom, button, key, kind);
    if (words.empty()) return;
    const auto label = Rwidget_add_child(face, Rwidget_create(R_WIDGET_LABEL));
    Rlabel_set_text(label, words.c_str());
    Rwidget_set_hit_testable(label, R_FALSE);
    Rslot_set_valign(label, R_VALIGN_CENTER);
}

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
            if (icon.danger) { Rwidget_get_color(icon.row, R_COLOR_DANGER, &pen.ink.c[0], &pen.ink.c[1], &pen.ink.c[2], &pen.ink.c[3]); pen.lit = pen.ink; }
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
