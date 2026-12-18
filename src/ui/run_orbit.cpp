// The chat's capsule in the header (Orbit): its name, then its clock, in a quiet capsule tinted by
// the run's state. While the run works a light circles the capsule's outline, as the launch light
// once circles the composer; it lands with a flare of Success that rests lit; a failure breaks the
// outline in Danger. Light is work: the light moves only while the run does, and with reduced motion
// the outline is simply lit.
#include "app.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace stellar {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kLap = 2.6f;      // seconds round the capsule
constexpr float kFlare = 1.8f;    // the landing's flare

struct Point { float x, y; };

// Where `d` (0 at the top-left end of the straight edge, growing clockwise) lies on the outline of a
// capsule `w` by `h`, `inset` inside its edge.
Point on_capsule(float d, float w, float h, float inset) {
    const float r = h * 0.5f - inset, straight = std::max(0.0f, w - h);
    const float around = 2.0f * straight + 2.0f * kPi * r;
    d = std::fmod(std::fmod(d, around) + around, around);
    const float left = h * 0.5f, right = left + straight, middle = h * 0.5f;
    if (d < straight) return {left + d, inset};
    d -= straight;
    if (d < kPi * r) { const float a = -kPi * 0.5f + d / r; return {right + r * std::cos(a), middle + r * std::sin(a)}; }
    d -= kPi * r;
    if (d < straight) return {right - d, h - inset};
    d -= straight;
    const float a = kPi * 0.5f + d / r;
    return {left + r * std::cos(a), middle + r * std::sin(a)};
}

} // namespace

void App::setup_run_orbit() {
    Rcustom_set_paint_callback(id("run.orbit"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_run_orbit(widget, painter, width, height);
    }, this);
}

void App::paint_run_orbit(Rid widget, RPainter* painter, float w, float h) {
    const std::string_view state = run_state_;
    const bool running = state == "RUNNING" || state == "DEMO · ACTIVE" || state == "KNOWLEDGE REVIEW";
    const bool landed = state == "COMPLETE";
    const bool failed = state == "ERROR" || state == "STOPPED" || state == "KNOWLEDGE ERROR";
    const auto now = std::chrono::steady_clock::now();
    if (orbit_state_ != run_state_) {
        orbit_state_ = run_state_;
        orbit_since_ = now;
    }
    const float since = std::chrono::duration<float>(now - orbit_since_).count();
    const bool still = Raccessibility_get_reduce_motion() != 0;
    float c[4];
    Rwidget_get_color(widget, running ? R_COLOR_ACCENT : landed ? R_COLOR_SUCCESS : failed ? R_COLOR_DANGER : R_COLOR_TEXT_PLACEHOLDER, &c[0], &c[1], &c[2], &c[3]);
    const float radius = h * 0.5f, edge = 1.5f;
    Rdraw_rect(painter, 0.0f, 0.0f, w, h, radius, c[0], c[1], c[2], c[3] * 0.10f);
    bool more = false;
    if (failed) {
        // The outline broken where the run was lost: three pieces with gaps, near its right end.
        const float r = radius - 0.75f, around = 2.0f * std::max(0.0f, w - h) + 2.0f * kPi * r;
        const float pieces[][2] = {{0.0f, 0.46f}, {0.49f, 0.56f}, {0.585f, 0.61f}, {0.64f, 1.0f}};
        for (const auto& piece : pieces) {
            constexpr int kSteps = 40;
            for (int i = 0; i < kSteps; ++i) {
                const float a = around * (piece[0] + (piece[1] - piece[0]) * static_cast<float>(i) / kSteps);
                const float b = around * (piece[0] + (piece[1] - piece[0]) * static_cast<float>(i + 1) / kSteps);
                const auto p = on_capsule(a, w, h, 0.75f), q = on_capsule(b, w, h, 0.75f);
                Rdraw_line(painter, p.x, p.y, q.x, q.y, edge, c[0], c[1], c[2], c[3] * 0.85f);
            }
        }
        return;
    }
    float outline = running ? 0.22f : landed ? 0.34f : 0.18f, width = edge;
    if (landed && !still && since < kFlare) {
        const float k = 1.0f - std::clamp(since / kFlare, 0.0f, 1.0f);
        outline += 0.55f * k * k;
        width += 1.0f * k * k;
        more = true;
    }
    if (running && still) outline = 0.6f;
    Rdraw_rect_outline(painter, 0.75f, 0.75f, w - 1.5f, h - 1.5f, radius - 0.75f, width, c[0], c[1], c[2], c[3] * outline);
    if (running && !still) {
        // The light: a head and a tail that fades behind it.
        const float r = radius - 0.75f, around = 2.0f * std::max(0.0f, w - h) + 2.0f * kPi * r;
        const float head = around * std::fmod(since / kLap, 1.0f), tail = std::min(around * 0.22f, 70.0f);
        constexpr int kTail = 18;
        for (int i = kTail; i > 0; --i) {
            const auto p = on_capsule(head - tail * static_cast<float>(i) / kTail, w, h, 0.75f);
            const auto q = on_capsule(head - tail * static_cast<float>(i - 1) / kTail, w, h, 0.75f);
            const float fade = 1.0f - static_cast<float>(i) / (kTail + 1.0f);
            Rdraw_line(painter, p.x, p.y, q.x, q.y, 3.2f, c[0], c[1], c[2], c[3] * 0.22f * fade);
            Rdraw_line(painter, p.x, p.y, q.x, q.y, 1.6f, c[0], c[1], c[2], c[3] * fade);
        }
        // (brighter than the accent on a dark ground, stronger on a light one)
        float ink[4];
        Rwidget_get_color(widget, R_COLOR_TEXT, &ink[0], &ink[1], &ink[2], &ink[3]);
        const bool dark = ink[0] + ink[1] + ink[2] > 1.5f;
        const auto p = on_capsule(head, w, h, 0.75f);
        Rdraw_line(painter, p.x - 0.02f, p.y, p.x + 0.02f, p.y, 5.0f, c[0], c[1], c[2], c[3] * 0.35f);
        Rdraw_line(painter, p.x - 0.02f, p.y, p.x + 0.02f, p.y, 2.8f, dark ? 0.92f : c[0], dark ? 0.97f : c[1], dark ? 1.0f : c[2], 1.0f);
        more = true;
    }
    if (more) Rwindow_request_redraw(window_);
}

} // namespace stellar
