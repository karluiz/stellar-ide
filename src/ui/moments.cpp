// A run's moments, each played once and drawn over the composer (composer.moment): launch, a
// light running once round its outline; landing, the outline lit in the accent and a check
// drawing itself where Stop was; failure, the outline lit in Danger, slowly, without moving. And while an answer
// streams, a comet caret after its last character (transcript.caret). Each
// moment its own length, and reduced motion (the system's, or Settings') shows none of them; between moments
// nothing is drawn and no frame is asked for.
#include "app.hpp"
#include "living_light.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace stellar {
namespace {

constexpr float kPi = 3.14159265f;

// A point at `t` (0..1) along a rounded rectangle's outline, clockwise from the top-left corner's end.
void outline_point(float x, float y, float w, float h, float r, float t, float& px, float& py) {
    const float straight_w = std::max(0.0f, w - 2.0f * r), straight_h = std::max(0.0f, h - 2.0f * r);
    const float arc = 0.5f * kPi * r;
    const float total = 2.0f * (straight_w + straight_h) + 4.0f * arc;
    float d = std::fmod(std::fmod(t, 1.0f) + 1.0f, 1.0f) * total;
    const auto corner = [&](float cx, float cy, float from) {
        const float a = from + (d / arc) * 0.5f * kPi;
        px = cx + r * std::cos(a);
        py = cy + r * std::sin(a);
    };
    if (d < straight_w) { px = x + r + d; py = y; return; }
    d -= straight_w;
    if (d < arc) { corner(x + w - r, y + r, -0.5f * kPi); return; }
    d -= arc;
    if (d < straight_h) { px = x + w; py = y + r + d; return; }
    d -= straight_h;
    if (d < arc) { corner(x + w - r, y + h - r, 0.0f); return; }
    d -= arc;
    if (d < straight_w) { px = x + w - r - d; py = y + h; return; }
    d -= straight_w;
    if (d < arc) { corner(x + r, y + h - r, 0.5f * kPi); return; }
    d -= arc;
    if (d < straight_h) { px = x; py = y + h - r - d; return; }
    d -= straight_h;
    corner(x + r, y + r, kPi);
}

void stroke_outline(RPainter* painter, float x, float y, float w, float h, float r, float from, float to,
                    float thickness, const float colour[4], float alpha_from, float alpha_to) {
    const int steps = std::max(8, static_cast<int>((to - from) * 160.0f));
    float px = 0.0f, py = 0.0f;
    outline_point(x, y, w, h, r, from, px, py);
    for (int i = 1; i <= steps; ++i) {
        const float k = static_cast<float>(i) / static_cast<float>(steps);
        float nx = 0.0f, ny = 0.0f;
        outline_point(x, y, w, h, r, from + (to - from) * k, nx, ny);
        const float alpha = alpha_from + (alpha_to - alpha_from) * k;
        Rdraw_line(painter, px, py, nx, ny, thickness, colour[0], colour[1], colour[2], colour[3] * alpha);
        px = nx;
        py = ny;
    }
}

} // namespace

void App::play_moment(Moment moment) {
    if (Raccessibility_get_reduce_motion()) return;
    moment_ = moment;
    Rwidget_set_opacity(id("run.send.icon"), 1.0f);
    moment_start_ = std::chrono::steady_clock::now();
    Rwidget_invalidate(id("composer.moment"));
}

void App::paint_moment(Rid widget, RPainter* painter, float width, float height) {
    if (moment_ == Moment::None) return;
    // Launch 0.9 s, landing 1.7 s, failure 1.6 s; eased out, and each frame asks for the next until it ends.
    const float length = moment_ == Moment::Launch ? 0.9f : moment_ == Moment::Landing ? 1.7f : 1.6f;
    const float t = std::chrono::duration<float>(std::chrono::steady_clock::now() - moment_start_).count() / length;
    if (t >= 1.0f || Raccessibility_get_reduce_motion()) {
        moment_ = Moment::None;
        Rwidget_set_opacity(id("run.send.icon"), 1.0f);
        return;
    }
    const float progress = moment_ == Moment::Launch ? t : 1.0f - std::pow(1.0f - t, 2.2f);
    Rwindow_request_redraw(Rwidget_get_window(widget));
    float accent[4], danger[4];
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    Rwidget_get_color(widget, R_COLOR_DANGER, &danger[0], &danger[1], &danger[2], &danger[3]);
    // The composer's outline sits on the widget's bounds (the shell fills the stage).
    const float x = 0.5f, y = 0.5f, w = width - 1.0f, h = height - 1.0f, r = 14.0f;
    switch (moment_) {
        case Moment::Launch: {
            // A light runs once round the outline from the top-left, its tail fading behind it.
            const float head = progress * 1.05f;
            stroke_outline(painter, x, y, w, h, r, std::max(0.0f, head - 0.22f), std::min(1.0f, head), 2.0f, accent, 0.0f, 1.0f - progress * 0.6f);
            break;
        }
        case Moment::Landing: {
            const float fade = 1.0f - progress;
            stroke_outline(painter, x, y, w, h, r, 0.0f, 1.0f, 1.6f, accent, fade * 0.9f, fade * 0.9f);
            // where Stop was, a check draws itself, stays a moment and gives the place back to Send
            float sx = 0, sy = 0, sw = 0, sh = 0, ox = 0, oy = 0;
            Rwidget_get_rect(id("run.send"), &sx, &sy, &sw, &sh);
            Rwidget_get_rect(widget, &ox, &oy, nullptr, nullptr);
            if (sw > 1.0f) {
                const float draw = std::clamp((t - 0.06f) / 0.30f, 0.0f, 1.0f), leave = std::clamp((t - 0.80f) / 0.20f, 0.0f, 1.0f);
                paint_check(painter, sx - ox + sw * 0.5f, sy - oy + sh * 0.5f, 22.0f, 1.0f - std::pow(1.0f - draw, 3.0f), accent, 1.0f - leave);
                Rwidget_set_opacity(id("run.send.icon"), leave);
            }
            break;
        }
        case Moment::Failure: {
            const float fade = 1.0f - progress;
            stroke_outline(painter, x, y, w, h, r, 0.0f, 1.0f, 1.6f, danger, fade * 0.85f, fade * 0.85f);
            break;
        }
        case Moment::None:
            break;
    }
}

// While the answer streams: a short accent bar after its last character, a tail fading behind it,
// breathing on the run's quarter-second tick (still under reduced motion).
void App::paint_stream_caret(Rid widget, RPainter* painter, float, float) {
    if (!lead_process_->running() || !Rwidget_is_valid(current_message_)) return;
    const char* text = Rlabel_get_text(current_message_);
    if (!text || !*text) return;
    float ex = 0.0f, ey = 0.0f, eh = 0.0f;
    if (!Rlabel_get_text_end(current_message_, &ex, &ey, &eh)) return;
    float lx = 0.0f, ly = 0.0f, lw = 0.0f, lh = 0.0f, ox = 0.0f, oy = 0.0f, ow = 0.0f, oh = 0.0f;
    Rwidget_get_rect(current_message_, &lx, &ly, &lw, &lh);
    Rwidget_get_rect(widget, &ox, &oy, &ow, &oh);
    const float x = lx - ox + ex + 3.0f, top = ly - oy + ey + eh * 0.18f, bar = eh * 0.64f;
    if (top + bar < 0.0f || top > oh) return;
    float accent[4];
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    const bool still = Raccessibility_get_reduce_motion();
    const auto now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const float breath = still ? 1.0f : 0.6f + 0.4f * static_cast<float>(0.5 + 0.5 * std::sin(now * 3.2));
    const float mid = top + bar * 0.5f;
    for (int i = 0; i < 6; ++i) {
        const float a = (1.0f - static_cast<float>(i) / 6.0f) * 0.35f * breath;
        Rdraw_line(painter, x - 3.0f * i - 3.0f, mid, x - 3.0f * i, mid, 1.4f, accent[0], accent[1], accent[2], accent[3] * a);
    }
    Rdraw_rect(painter, x, top, 2.0f, bar, 1.0f, accent[0], accent[1], accent[2], accent[3] * breath);
}

// The landed turn's figures count up once, over 0.7 s, easing out: time, steps, cost, tokens.
void App::start_count_up() {
    if (Raccessibility_get_reduce_motion()) return;
    if (Rtimer_is_valid(count_up_timer_)) Rtimer_destroy(count_up_timer_);
    count_up_start_ = std::chrono::steady_clock::now();
    count_up_timer_ = Rtimer_create(1.0 / 60.0, R_TRUE, [](Rid, void* user) { static_cast<App*>(user)->step_count_up(); }, this);
}

void App::step_count_up() {
    const float elapsed = std::chrono::duration<float>(std::chrono::steady_clock::now() - count_up_start_).count();
    const float t = std::min(1.0f, elapsed / 0.7f);
    const float k = 1.0f - std::pow(1.0f - t, 3.0f);
    auto close = run_close_from_storage_ && stored_run_close_ ? *stored_run_close_ : live_run_close();
    if (t < 1.0f) {
        close.elapsed_seconds *= k;
        close.steps = static_cast<int>(std::round(close.steps * k));
        if (close.cost_usd > 0.0) close.cost_usd *= k;
        if (close.estimated_cost_usd > 0.0) close.estimated_cost_usd *= k;
        close.input_tokens = static_cast<int>(close.input_tokens * k);
        close.output_tokens = static_cast<int>(close.output_tokens * k);
        close.cache_tokens = static_cast<int>(close.cache_tokens * k);
    }
    apply_turn_figures(latest_turn_, close);
    if (t >= 1.0f && Rtimer_is_valid(count_up_timer_)) {
        Rtimer_destroy(count_up_timer_);
        count_up_timer_ = R_INVALID_ID;
    }
}

// A working chat's row: a small moon circling a dot, a turn every 1.6 s (still under reduced motion).
void paint_row_orbit(Rid widget, RPainter* painter, float width, float height) {
    float accent[4];
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    const float cx = width * 0.5f, cy = height * 0.5f, r = std::min(width, height) * 0.36f;
    const bool still = Raccessibility_get_reduce_motion();
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const float a = still ? -0.8f : static_cast<float>(std::fmod(now / 1.6, 1.0) * 2.0 * kPi);
    for (int i = 0; i < 32; ++i) {
        const float a0 = 2.0f * kPi * i / 32, a1 = 2.0f * kPi * (i + 1) / 32;
        Rdraw_line(painter, cx + r * std::cos(a0), cy + r * std::sin(a0), cx + r * std::cos(a1), cy + r * std::sin(a1),
                   1.0f, accent[0], accent[1], accent[2], accent[3] * 0.35f);
    }
    Rdraw_circle(painter, cx, cy, 1.6f, accent[0], accent[1], accent[2], accent[3] * 0.7f);
    Rdraw_circle(painter, cx + r * std::cos(a), cy + r * std::sin(a), 2.0f, accent[0], accent[1], accent[2], accent[3]);
    if (!still) Rwindow_request_redraw(Rwidget_get_window(widget));
}

} // namespace stellar
