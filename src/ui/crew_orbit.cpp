// The crew in orbit, at the head of Activity's Crew: the lead is a planet holding its sign, and each
// subagent a moon on an orbit of its own, the first ones closest. A moon leaves the planet when its
// work starts (0.8 s), circles while it works, and stops where it is when it ends: in Success, or in
// Danger when it failed. Up to six orbits; more moons share the outer one. Reduced motion shows the
// moons in place, still. The rows below stay the crew's list for the keyboard and screen readers.
#include "app.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>

namespace stellar {
namespace {

constexpr float kPi = 3.14159265f;
constexpr int kOrbits = 6;
constexpr float kSquash = 0.42f;  // an orbit's height to its width: seen a little from above

struct Colour {
    float r, g, b, a;
};

Colour colour_of(Rid widget, RColorRole role, float alpha = 1.0f) {
    Colour c{};
    Rwidget_get_color(widget, role, &c.r, &c.g, &c.b, &c.a);
    c.a *= alpha;
    return c;
}

void ellipse(RPainter* painter, float cx, float cy, float rx, float ry, float tilt, float thickness, Colour c, bool dashed) {
    const float ct = std::cos(tilt), st = std::sin(tilt);
    const int steps = 96;
    float px = cx + rx * ct, py = cy + rx * st;
    for (int i = 1; i <= steps; ++i) {
        const float t = 2.0f * kPi * i / steps;
        const float ex = rx * std::cos(t), ey = ry * std::sin(t);
        const float nx = cx + ex * ct - ey * st, ny = cy + ex * st + ey * ct;
        if (!dashed || (i / 3) % 2 == 0) Rdraw_line(painter, px, py, nx, ny, thickness, c.r, c.g, c.b, c.a);
        px = nx;
        py = ny;
    }
}

float seconds_since(std::chrono::steady_clock::time_point at) {
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - at).count();
}

} // namespace

void App::crew_launch(const std::string& id, const std::string& name, Rid sign) {
    if (std::any_of(crew_.begin(), crew_.end(), [&](const auto& moon) { return moon.id == id; })) return;
    CrewMoon moon;
    moon.id = id;
    moon.name = name;
    moon.sign = sign;
    moon.started = std::chrono::steady_clock::now();
    crew_.push_back(moon);
    Rwidget_set_visibility(this->id("activity.orbit"), R_VISIBLE);
    Rwidget_set_visibility(this->id("activity.empty"), R_COLLAPSED);
    Rwidget_invalidate(this->id("activity.orbit"));
}

void App::crew_end(const std::string& id, bool failed) {
    for (auto& moon : crew_) {
        if (moon.id != id || moon.state != 0) continue;
        moon.state = failed ? 2 : 1;
        moon.ended = std::chrono::steady_clock::now();
    }
    Rwidget_invalidate(this->id("activity.orbit"));
}

void App::paint_crew_orbit(Rid widget, RPainter* painter, float width, float height) {
    if (crew_.empty()) return;
    const bool still = Raccessibility_get_reduce_motion();
    const auto accent = colour_of(widget, R_COLOR_ACCENT);
    const auto text = colour_of(widget, R_COLOR_TEXT);
    const auto faint = colour_of(widget, R_COLOR_TEXT_DISABLED, 0.45f);
    const auto success = colour_of(widget, R_COLOR_SUCCESS);
    const auto danger = colour_of(widget, R_COLOR_DANGER);
    const float cx = width * 0.5f, cy = height * 0.5f;
    const float tilt = -0.18f;
    // The orbits share the room: the outer one reaches the canvas's edge, the inner ones spread inside it.
    const int used = std::min(kOrbits, static_cast<int>(crew_.size()));
    const float outer = std::min(width * 0.5f - 22.0f, (height * 0.5f - 12.0f) / kSquash);
    const float inner = std::min(40.0f, outer);
    const auto orbit_rx = [&](int orbit) {
        return used <= 1 ? (inner + outer) * 0.5f : inner + (outer - inner) * static_cast<float>(orbit) / static_cast<float>(used - 1);
    };

    // The orbits, quiet; the ones whose moons are done, dashed.
    for (int orbit = 0; orbit < used; ++orbit) {
        const bool done = crew_[static_cast<size_t>(orbit)].state != 0 && static_cast<int>(crew_.size()) <= kOrbits;
        const float rx = orbit_rx(orbit);
        ellipse(painter, cx, cy, rx, rx * kSquash, tilt, 1.0f, faint, done);
    }

    // The lead: a planet with its sign.
    Rdraw_circle(painter, cx, cy, 15.0f, accent.r, accent.g, accent.b, accent.a * 0.16f);
    ellipse(painter, cx, cy, 15.0f, 15.0f, 0.0f, 1.2f, Colour{accent.r, accent.g, accent.b, accent.a * 0.7f}, false);
    if (const auto sign = agent_kind_icon(true, ""); Rtexture_is_valid(sign)) {
        Rdraw_image(painter, sign, cx - 8.0f, cy - 8.0f, 16.0f, 16.0f, accent.r, accent.g, accent.b, accent.a);
    }

    bool moving = false;
    const double clock = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    for (size_t i = 0; i < crew_.size(); ++i) {
        const auto& moon = crew_[i];
        const int orbit = std::min(static_cast<int>(i), kOrbits - 1);
        const float rx = orbit_rx(orbit), ry = rx * kSquash;
        // Each moon starts at its own angle; a working one turns once in 6 s on the inner orbit,
        // more slowly further out. An ended one stays where it stopped.
        const float speed = 2.0f * kPi / (6.0f + orbit * 1.5f);
        const float base = 0.6f + static_cast<float>(i) * 2.4f;
        const float travelled = moon.state == 0 ? seconds_since(moon.started) : std::chrono::duration<float>(moon.ended - moon.started).count();
        const float angle = base + (still ? 0.0f : speed * travelled);
        // Leaving the planet: the orbit's radius grows from it in 0.8 s.
        const float leave = still ? 1.0f : std::min(1.0f, seconds_since(moon.started) / 0.8f);
        const float out = 1.0f - std::pow(1.0f - leave, 3.0f);
        const float ex = rx * out * std::cos(angle), ey = ry * out * std::sin(angle);
        const float mx = cx + ex * std::cos(tilt) - ey * std::sin(tilt);
        const float my = cy + ex * std::sin(tilt) + ey * std::cos(tilt);
        const Colour ink = moon.state == 1 ? success : moon.state == 2 ? danger : accent;
        // (a moon behind the planet is drawn dimmer)
        const float depth = std::sin(angle) < 0.0f ? 0.75f : 1.0f;
        Rdraw_circle(painter, mx, my, 5.5f, ink.r, ink.g, ink.b, ink.a * 0.22f * depth);
        Rdraw_circle(painter, mx, my, 3.4f, ink.r, ink.g, ink.b, ink.a * depth);
        if (i < static_cast<size_t>(kOrbits)) {
            const auto label = moon.name.size() > 16 ? moon.name.substr(0, 15) + "…" : moon.name;
            const float lx = std::clamp(mx + 8.0f, 2.0f, width - 90.0f);
            Rdraw_text(painter, R_INVALID_ID, 11.0f, lx, my - 7.0f, label.c_str(), text.r, text.g, text.b, text.a * 0.7f * depth);
        }
        moving = moving || moon.state == 0 || leave < 1.0f;
    }
    if (crew_.size() > static_cast<size_t>(kOrbits)) {
        const auto more = "+" + std::to_string(crew_.size() - kOrbits) + " on the outer orbit";
        Rdraw_text(painter, R_INVALID_ID, 11.0f, 6.0f, height - 16.0f, more.c_str(), text.r, text.g, text.b, text.a * 0.6f);
    }
    if (moving && !still) Rwindow_request_redraw(Rwidget_get_window(widget));
}

} // namespace stellar
