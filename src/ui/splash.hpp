#pragma once

#include <Raven.h>

#include <filesystem>

namespace stellar {

class SplashScreen {
public:
    void load(const std::filesystem::path& ui_directory);
    void begin();
    bool advance(double delta, bool reduce_motion);
    void dismiss();
    bool active() const { return active_; }
    // (6.6 s of poem, then the progress line fades for 0.6 s; after that the poem waits for a key)
    bool animating() const { return active_ && !reduce_motion_ && time_ < kDone; }
    static constexpr double kReveal = 6.6;
    static constexpr double kDone = 7.2;
    float opacity() const { return opacity_; }
    bool event(const REvent* event);
    void paint(Rid widget, RPainter* painter, float width, float height) const;

private:
    double time_ = 0.0;
    float opacity_ = 1.0f;
    bool active_ = false;
    bool reduce_motion_ = false;
    Rid shader_ = R_INVALID_ID;
    Rid font_regular_ = R_INVALID_ID;
    Rid font_italic_ = R_INVALID_ID;
};

} // namespace stellar
