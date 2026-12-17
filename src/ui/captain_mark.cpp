#include "captain_mark.hpp"

#include <algorithm>
#include <cmath>

namespace stellar {
namespace {

constexpr float kTau = 6.2831853f;

struct Ink { float r, g, b, a; };

void ring(RPainter* painter, float x, float y, float radius, float width, const Ink& ink) {
    if (ink.a < 0.01f) return;
    Rdraw_rect_outline(painter, x - radius, y - radius, radius * 2.0f, radius * 2.0f, radius, width, ink.r, ink.g, ink.b, ink.a);
}

// Four thin points, two triangles each.
void star(RPainter* painter, float x, float y, float radius, const Ink& ink, float turn = 0.0f) {
    const float waist = radius * 0.21f;
    for (int i = 0; i < 4; ++i) {
        const float a = turn + kTau * static_cast<float>(i) / 4.0f;
        const float px = x + std::cos(a) * radius, py = y + std::sin(a) * radius;
        const float l = a - kTau / 8.0f, r = a + kTau / 8.0f, w = waist * 1.414f;
        Rdraw_triangle(painter, px, py, x + std::cos(l) * w, y + std::sin(l) * w, x + std::cos(r) * w, y + std::sin(r) * w, ink.r, ink.g, ink.b, ink.a);
        Rdraw_triangle(painter, x, y, x + std::cos(l) * w, y + std::sin(l) * w, x + std::cos(r) * w, y + std::sin(r) * w, ink.r, ink.g, ink.b, ink.a);
    }
}

} // namespace

void paint_captain_mark(Rid widget, RPainter* painter, float x, float y, float radius, CaptainMood mood, float time, bool still, float pose) {
    Ink ink{};
    Rwidget_get_color(widget, mood == CaptainMood::Hail ? R_COLOR_WARNING : R_COLOR_ACCENT, &ink.r, &ink.g, &ink.b, &ink.a);
    const auto faint = [&](float a) { return Ink{ink.r, ink.g, ink.b, ink.a * a}; };
    const float line = std::max(1.1f, radius * 0.085f), outer = radius * 0.94f, body = radius * 0.66f;
    if (still) time = 0.0f;
    // Waves leave while it answers, and while it calls.
    if ((mood == CaptainMood::Answer || mood == CaptainMood::Hail) && !still) {
        for (int i = 0; i < (mood == CaptainMood::Answer ? 2 : 1); ++i) {
            const float t = std::fmod(time / 2.0f + static_cast<float>(i) * 0.5f, 1.0f);
            const float out = 1.0f - std::pow(1.0f - t, 4.0f);
            ring(painter, x, y, body + (radius - body) * out, line * 0.7f, faint((1.0f - t) * 0.7f));
        }
    }
    const bool quiet = mood == CaptainMood::Think;
    const float turn = (quiet ? 0.0f : time * kTau / 60.0f) + pose * kTau / 8.0f;
    for (int i = 0; i < 8; ++i) {
        const float a = turn + kTau * static_cast<float>(i) / 8.0f - kTau / 4.0f;
        const float from = body + line * 0.5f, to = i % 2 == 0 ? outer : outer - radius * 0.07f;
        // While it reads, the bearing the star passes lights up.
        float strength = quiet ? 0.35f : 1.0f;
        if (quiet && !still) {
            const float at = std::fmod(time / 1.7f, 1.0f) * kTau - kTau / 4.0f;
            const float apart = std::abs(std::remainder(a - at, kTau));
            strength = 0.3f + 0.7f * std::max(0.0f, 1.0f - apart / 0.9f);
        }
        const auto c = faint(strength);
        Rdraw_line(painter, x + std::cos(a) * from, y + std::sin(a) * from, x + std::cos(a) * to, y + std::sin(a) * to, i % 2 == 0 ? line * 1.15f : line * 0.75f, c.r, c.g, c.b, c.a);
    }
    ring(painter, x, y, body, line, ink);
    const float beat = still ? 1.0f : mood == CaptainMood::Listen ? 1.0f + 0.08f * std::sin(time * kTau / 1.6f)
        : mood == CaptainMood::Answer ? 1.0f + 0.05f * std::sin(time * kTau / 1.1f) : 1.0f;
    star(painter, x, y, body * 0.72f * beat * (1.0f + 0.16f * std::clamp(pose, 0.0f, 1.2f)), quiet ? faint(0.75f) : ink, -pose * kTau / 8.0f);
    if (quiet) {
        const float at = (still ? 0.0f : std::fmod(time / 1.7f, 1.0f)) * kTau - kTau / 4.0f;
        Rdraw_circle(painter, x + std::cos(at) * body, y + std::sin(at) * body, line * 1.5f, ink.r, ink.g, ink.b, ink.a);
    }
}

} // namespace stellar
