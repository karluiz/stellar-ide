#pragma once

#include <Raven.h>

#include <chrono>
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>

namespace stellar {

using ThemePreviewPalette = std::map<std::string, std::uint32_t>;

class ThemeGallery {
public:
    // The app's own signs, so the preview wears them too.
    static inline std::function<Rid(const char*)> icons;
    void load_palettes(const std::filesystem::path& theme_directory);
    bool advance(double delta, bool reduce_motion);
    void set_family(int family, bool animate);
    void set_finish(int finish);
    int move(int delta, bool animate);
    int family() const;
    // -1 or 1: turn to the world on that side; kChooseWorld: the world in front was clicked.
    static constexpr int kChooseWorld = 2;
    int event(Rid widget, const REvent* event);
    void paint(Rid widget, RPainter* painter, float width, float height) const;
    // The same, its planet turned to `time` (the status bar's, which turns while it is pointed at).
    void paint_at(Rid widget, RPainter* painter, float width, float height, float time) const;
    // The world's planet alone, filling the widget: no sky, stars or halo (the empty chat's mark).
    void paint_planet_only(Rid widget, RPainter* painter, float x, float y, float radius, float time) const;
    void paint_carousel(Rid widget, RPainter* painter, float width, float height);

private:
    double time_ = 0.0;
    double animation_frame_ = 0.0;
    double position_ = 0.0;
    double target_ = 0.0;
    int family_ = 0;
    int finish_ = 0;
    int hovered_direction_ = 0;
    bool tracking_ = false;
    std::chrono::steady_clock::time_point last_wheel_;
    std::array<ThemePreviewPalette, 22> palettes_;
    std::array<Rid, 5> planet_textures_{};
    Rid planet_shader_ = R_INVALID_ID;
    bool reduce_motion_ = false;
    float width_ = 0.0f;
    float height_ = 0.0f;

    int hit_direction(float x, float y) const;
};

} // namespace stellar
