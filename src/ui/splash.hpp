#pragma once

#include <Raven.h>

#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

// The opening: a fall into Gargantua (ui/shaders/fall.frag). Five seconds: the hole comes nearer
// and faster, its horizon is crossed, a lattice of threads of light opens from that point with
// things from the person's own work passing by, and it goes flat into a grid that lets the
// interface through. No two falls are alike, and the pointer steers the view.
class SplashScreen {
public:
    void load(const std::filesystem::path& ui_directory);
    // `memories`: short lines from the work in this workspace, met on the way in.
    void begin(std::vector<std::string> memories = {});
    bool advance(double delta, bool reduce_motion);
    void dismiss();
    bool active() const { return active_; }
    // False when its shader could not be read: there is nothing to fall through, and Stellar opens.
    bool drawable() const { return Rshader_is_valid(shader_) != R_FALSE; }
    bool animating() const { return active_; }
    // The moments the sound is placed by.
    static constexpr double kHorizon = 2.4;
    static constexpr double kFold = 3.7;
    static constexpr double kLanding = 4.1;
    static constexpr double kDone = 5.0;
    float opacity() const { return opacity_; }
    // True once, when the interface starts to arrive (the landing note is played then).
    bool landed();
    // True when the fall ran to its end, and not when it was left: the score may then fade slowly.
    bool finished() const { return finished_; }
    bool event(const REvent* event);
    void paint(Rid widget, RPainter* painter, float width, float height) const;

private:
    double time_ = 0.0, clock_ = 0.0;
    float opacity_ = 1.0f;
    double hold_ = -1.0;   // STELLAR_OPENING_HOLD: the fall stays at this second, to be looked at
    bool active_ = false, finished_ = false, landing_due_ = false, landing_told_ = false;
    float seed_[4] = {0.31f, 0.42f, 0.53f, 0.24f};
    float pointer_[2] = {0.0f, 0.0f}, aim_[2] = {0.0f, 0.0f};   // -1..1 across the window
    mutable float width_ = 0.0f, height_ = 0.0f;
    struct Memory { std::string text; float at, angle; };
    std::vector<Memory> memories_;
    Rid shader_ = R_INVALID_ID;
    Rid font_ = R_INVALID_ID;
};

} // namespace stellar
