#include "splash.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <random>

namespace stellar {
namespace {

float smooth(float from, float to, float value) {
    const float t = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

void SplashScreen::load(const std::filesystem::path& ui_directory) {
    auto shader_path = ui_directory / "shaders" / "fall.spv";
#ifdef STELLAR_IDE_BUILD_FALL_SHADER
    if (std::filesystem::exists(STELLAR_IDE_BUILD_FALL_SHADER)) shader_path = STELLAR_IDE_BUILD_FALL_SHADER;
#endif
    shader_ = Rshader_create_from_file(shader_path.c_str(), R_SHADER_ANIMATED);
    font_ = Rfont_get_monospace();
}

void SplashScreen::begin(std::vector<std::string> memories) {
    time_ = 0.0;
    opacity_ = 1.0f;
    if (const char* hold = std::getenv("STELLAR_OPENING_HOLD")) hold_ = std::atof(hold);
    active_ = true;
    finished_ = landing_due_ = landing_told_ = false;
    // What this fall is: where it comes in from, how the disc leans and what colour it is, the sky,
    // and which way the lattice turns.
    std::random_device device;
    std::mt19937 random(device());
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    for (auto& one : seed_) one = unit(random);
    std::shuffle(memories.begin(), memories.end(), random);
    if (memories.size() > 6) memories.resize(6);
    memories_.clear();
    for (std::size_t i = 0; i < memories.size(); ++i) {
        memories_.push_back({std::move(memories[i]), 2.6f + static_cast<float>(i) * 0.17f, static_cast<float>(i) * 2.4f + unit(random) * 0.9f});
    }
}

bool SplashScreen::advance(double delta, bool reduce_motion) {
    if (!active_) return false;
    // With reduced motion nothing falls: Stellar simply opens.
    if (reduce_motion) {
        dismiss();
        return true;
    }
    const double step = std::clamp(delta, 0.0, 0.1);   // (a long first frame does not eat the fall)
    time_ += step;
    if (hold_ >= 0.0) time_ = std::min(hold_, kDone - 0.01);
    clock_ = std::fmod(clock_ + step, 1000.0);
    aim_[0] += (pointer_[0] - aim_[0]) * 0.08f;
    aim_[1] += (pointer_[1] - aim_[1]) * 0.08f;
    if (!landing_told_ && time_ >= kLanding) landing_due_ = landing_told_ = true;
    opacity_ = 1.0f - smooth(4.55f, static_cast<float>(kDone), static_cast<float>(time_));
    if (time_ >= kDone) {
        finished_ = true;
        dismiss();
    }
    return true;
}

bool SplashScreen::landed() {
    const bool due = landing_due_;
    landing_due_ = false;
    return due;
}

void SplashScreen::dismiss() {
    active_ = false;
    opacity_ = 0.0f;
}

bool SplashScreen::event(const REvent* event) {
    if (!active_ || !event) return false;
    if (event->type == R_EVENT_MOUSE_MOVE && width_ > 1.0f && height_ > 1.0f) {
        pointer_[0] = std::clamp(event->x / width_ * 2.0f - 1.0f, -1.0f, 1.0f);
        pointer_[1] = std::clamp(event->y / height_ * 2.0f - 1.0f, -1.0f, 1.0f);
        return false;
    }
    // A click or a key leaves it for the work.
    if (event->type != R_EVENT_MOUSE_DOWN && event->type != R_EVENT_KEY_DOWN) return false;
    dismiss();
    return true;
}

void SplashScreen::paint(Rid, RPainter* painter, float width, float height) const {
    width_ = width;
    height_ = height;
    if (!Rshader_is_valid(shader_)) return;
    const float t = static_cast<float>(time_);
    const float x = std::min(1.0f, t / static_cast<float>(kHorizon)), inside = t - static_cast<float>(kHorizon);
    RShaderLook look;
    Rshader_look_init(&look);
    look.params[0] = t;
    look.params[1] = inside < 0.0f ? 0.03f * std::pow(x, 8.0f) : 0.012f * std::exp(-inside * 5.0f);   // it trembles as the horizon nears
    look.params[2] = smooth(static_cast<float>(kLanding) - 0.05f, 4.75f, t);
    look.params[3] = static_cast<float>(clock_);
    for (int i = 0; i < 4; ++i) look.color[i] = seed_[i];
    look.color2[0] = aim_[0] * 0.5f + 0.5f;
    look.color2[1] = aim_[1] * 0.5f + 0.5f;
    look.color2[2] = 0.0f;
    look.color2[3] = 1.0f;
    look.texture = R_INVALID_ID;
    look.pointer = R_FALSE;
    look.animate = R_FALSE;   // advance() redraws while the fall runs
    Rdraw_shader(painter, shader_, 0.0f, 0.0f, width, height, &look);

    // The name, as the fall begins.
    const float brand = smooth(0.1f, 0.7f, t) * (1.0f - smooth(1.5f, 2.1f, t));
    if (brand > 0.0f) {
        const float margin = std::clamp(width * 0.052f, 48.0f, 132.0f);
        Rdraw_text(painter, R_INVALID_ID, 12.0f, margin, margin * 0.80f, "S T E L L A R", 0.93f, 0.92f, 0.88f, brand);
        Rdraw_line(painter, margin, margin * 0.80f + 26.0f, margin + 34.0f, margin * 0.80f + 26.0f, 1.0f, 0.90f, 0.64f, 0.32f, brand * 0.72f);
    }
    // Things from the work, met inside: each comes out of the centre and passes close by.
    const float reach = std::min(width, height) * 0.62f;
    for (const auto& memory : memories_) {
        const float u = (t - memory.at) / 0.95f;
        if (u <= 0.0f || u >= 1.0f) continue;
        const float far = std::pow(u, 2.4f) * reach;
        const float size = 9.0f + u * u * 30.0f;
        float text_width = 0.0f, text_height = 0.0f;
        Rfont_measure_text(font_, size, memory.text.c_str(), &text_width, &text_height);
        const float cx = width * 0.5f + std::cos(memory.angle) * far * 1.5f, cy = height * 0.5f + std::sin(memory.angle) * far;
        const float alpha = std::pow(std::sin(u * 3.14159265f), 0.7f) * (1.0f - smooth(0.7f, 1.0f, u)) * 0.95f;
        Rdraw_text(painter, font_, size, cx - text_width * 0.5f, cy - text_height * 0.5f, memory.text.c_str(), 0.95f, 0.89f, 0.77f, alpha);
    }
}

} // namespace stellar
