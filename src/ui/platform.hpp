#pragma once

namespace stellar::platform {

// Call once before Rinit_ex(). Applies window-system adjustments the host platform needs before any
// window exists. No-op outside macOS.
void prepare_windowing();

// Call after the main window exists. Keeps it inside the visible area of its display, since the
// requested size is scaled by the interface zoom and can exceed a laptop screen. No-op outside macOS.
void fit_main_window_to_display();

// Trackpad pinch accumulated since the last call: a zoom factor (1 when there was none) and where
// the gesture happened, in window pixels (the units of Raven mouse events). No-op outside macOS.
struct PinchGesture {
    float factor = 1.0f;
    float x = 0.0f;
    float y = 0.0f;
};
PinchGesture take_pinch();

// True when the latest scroll came from a trackpad or another device with precise deltas, where a
// two-finger swipe means "move the view", not "turn a wheel". False outside macOS.
bool precise_scrolling();
// A wheel event counts in lines, a trackpad's too: Raven divides its pixels by this many (its
// RVN_WHEEL_LINE). A canvas that moves with the fingers multiplies them back.
constexpr float kWheelLine = 48.0f;

// Runs accessibility presses (VoiceOver, automation) queued by the macOS layer. Call from the frame
// callback, outside any AppKit callout, so a press that opens a modal dialog cannot unbalance
// AppKit's autorelease pools. No-op outside macOS.
void run_deferred_accessibility_actions();

} // namespace stellar::platform
