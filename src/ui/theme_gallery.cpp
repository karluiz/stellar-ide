#include "theme_gallery.hpp"
#include "planet_art.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <string>

namespace stellar {
namespace {

constexpr float pi = 3.14159265358979323846f;

struct Color {
    float r;
    float g;
    float b;
    float a;
};

struct Point {
    float x;
    float y;
};

constexpr Color rgb(uint32_t hex, float alpha = 1.0f) {
    return {static_cast<float>((hex >> 16) & 0xff) / 255.0f,
            static_cast<float>((hex >> 8) & 0xff) / 255.0f,
            static_cast<float>(hex & 0xff) / 255.0f, alpha};
}

std::string xml_tag(const std::string& xml, const char* name) {
    const auto start = xml.find(name);
    if (start == std::string::npos) return {};
    const auto end = xml.find('>', start);
    return end == std::string::npos ? std::string{} : xml.substr(start, end - start + 1);
}

std::string xml_attribute(const std::string& tag, const std::string& name) {
    const std::string needle = name + "=\"";
    const auto start = tag.find(needle);
    if (start == std::string::npos) return {};
    const auto value = start + needle.size();
    const auto end = tag.find('"', value);
    return end == std::string::npos ? std::string{} : tag.substr(value, end - value);
}

std::uint32_t hex_color(const std::string& value) {
    if (value.size() < 7 || value[0] != '#') return 0;
    return static_cast<std::uint32_t>(std::stoul(value.substr(1, 6), nullptr, 16));
}

std::string theme_filename(const std::string& name) {
    static const std::pair<const char*, const char*> files[] = {
        {"EarthPlanet", "earth-planet.xml"}, {"EarthPlanetLight", "earth-planet-light.xml"},
        {"EarthPlanetGlass", "earth-planet-glass.xml"}, {"MillerPlanet", "miller-planet.xml"},
        {"MillerPlanetLight", "miller-planet-light.xml"}, {"MillerPlanetGlass", "miller-planet-glass.xml"},
        {"MannPlanet", "mann-planet.xml"}, {"MannPlanetDark", "mann-planet-dark.xml"},
        {"MannPlanetGlass", "mann-planet-glass.xml"}, {"EdmundsPlanet", "edmunds-planet.xml"},
        {"EdmundsPlanetDark", "edmunds-planet-dark.xml"}, {"EdmundsPlanetGlass", "edmunds-planet-glass.xml"},
        {"Gargantua", "gargantua.xml"}, {"GargantuaLight", "gargantua-light.xml"},
        {"GargantuaGlass", "gargantua-glass.xml"}, {"Wormhole", "wormhole.xml"},
        {"WormholeLight", "wormhole-light.xml"}, {"WormholeGlass", "wormhole-glass.xml"}
    };
    for (const auto& [theme, file] : files) if (name == theme) return file;
    return {};
}

ThemePreviewPalette read_palette(const std::filesystem::path& path) {
    std::ifstream input(path);
    if (!input) return {};
    const std::string xml((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    const auto root = xml_tag(xml, "<Theme");
    const auto colors = xml_tag(xml, "<Colors");
    ThemePreviewPalette palette;
    const auto base = xml_attribute(root, "Base");
    if (!base.empty() && base != "Dark" && base != "Light") {
        const auto parent = theme_filename(base);
        if (!parent.empty()) palette = read_palette(path.parent_path() / parent);
    }
    static const char* color_keys[] = {
        "Window", "Panel", "Input", "Text", "TextDisabled", "TextPlaceholder", "Border", "Control", "ControlHovered",
        "ControlBorder", "Selection", "Header", "TabActive", "Accent", "AccentText", "Link"
    };
    for (const auto* key : color_keys) {
        const auto value = xml_attribute(key == std::string("Accent") || key == std::string("AccentText") ? root : colors, key);
        if (!value.empty()) palette[key] = hex_color(value);
    }
    // The chrome of the app takes its grounds from class styles, not from the plain roles: the rail is "surface",
    // the centre "workspace", and so on. A fully transparent value (a glass theme showing its wallpaper) is skipped,
    // so the preview keeps the opaque colour of the base theme.
    static const struct { const char* key; const char* style; const char* attribute; } style_keys[] = {
        {"HeaderBar", "<Style Widget=\"HeaderBar\"", "Header"}, {"Rail", "<Style Class=\"surface\"", "Panel"},
        {"Workspace", "<Style Class=\"workspace\"", "Window"}, {"StatusBar", "<Style Class=\"statusbar\"", "Panel"},
        {"Composer", "<Style Class=\"composer\"", "Panel"}, {"ComposerBorder", "<Style Class=\"composer\"", "Border"},
        {"Activity", "<Style Class=\"activity\"", "Panel"}, {"Muted", "<Style Widget=\"Label\" Class=\"muted\"", "Text"}
    };
    for (const auto& item : style_keys) {
        const auto value = xml_attribute(xml_tag(xml, item.style), item.attribute);
        if (value.size() == 9 && value.compare(7, 2, "00") == 0) continue;
        if (!value.empty()) palette[item.key] = hex_color(value);
    }
    return palette;
}

Color palette_color(const ThemePreviewPalette& palette, const char* key, std::uint32_t fallback, float alpha = 1.0f) {
    const auto found = palette.find(key);
    return rgb(found == palette.end() ? fallback : found->second, alpha);
}

void circle(RPainter* painter, float x, float y, float radius, Color color) {
    Rdraw_circle(painter, x, y, radius, color.r, color.g, color.b, color.a);
}

void line(RPainter* painter, float x0, float y0, float x1, float y1, float thickness, Color color) {
    Rdraw_line(painter, x0, y0, x1, y1, thickness, color.r, color.g, color.b, color.a);
}

void polygon(RPainter* painter, std::initializer_list<Point> points, Color color) {
    if (points.size() < 3) return;
    const auto first = points.begin();
    for (auto point = first + 1; point + 1 != points.end(); ++point) {
        Rdraw_triangle(painter, first->x, first->y, point->x, point->y, (point + 1)->x, (point + 1)->y,
                       color.r, color.g, color.b, color.a);
    }
}

Point rotated(float cx, float cy, float x, float y, float rotation) {
    return {cx + x * std::cos(rotation) - y * std::sin(rotation),
            cy + x * std::sin(rotation) + y * std::cos(rotation)};
}

void ellipse(RPainter* painter, float cx, float cy, float rx, float ry, float rotation,
             float thickness, Color color, bool upper_only = false) {
    constexpr int segments = 40;
    const int first = upper_only ? segments / 2 : 0;
    for (int i = first; i < segments; ++i) {
        const auto a = rotated(cx, cy, std::cos(static_cast<float>(i) * 2.0f * pi / segments) * rx,
                               std::sin(static_cast<float>(i) * 2.0f * pi / segments) * ry, rotation);
        const auto b = rotated(cx, cy, std::cos(static_cast<float>(i + 1) * 2.0f * pi / segments) * rx,
                               std::sin(static_cast<float>(i + 1) * 2.0f * pi / segments) * ry, rotation);
        line(painter, a.x, a.y, b.x, b.y, thickness, color);
    }
}

void sky(RPainter* painter, float x, float y, float width, float height, bool dark, float time) {
    const auto background = rgb(dark ? 0x071117 : 0xEAF2EF);
    Rdraw_rect(painter, x, y, width, height, std::min(4.0f, height * 0.05f),
               background.r, background.g, background.b, 1.0f);
    if (height < 42.0f) return;
    for (int i = 0; i < 28; ++i) {
        const float star_x = x + (0.03f + static_cast<float>((i * 37) % 93) / 100.0f) * width;
        const float star_y = y + (0.05f + static_cast<float>((i * 53) % 89) / 100.0f) * height;
        const float twinkle = 0.25f + 0.25f * (1.0f + std::sin(time * 0.8f + static_cast<float>(i) * 1.7f));
        circle(painter, star_x, star_y, i % 4 == 0 ? 0.9f : 0.55f, rgb(dark ? 0xD7EEEF : 0x6B8582, twinkle));
    }
}

void sphere(RPainter* painter, float cx, float cy, float radius, Color base, bool dark) {
    circle(painter, cx + 2.0f, cy + 3.0f, radius + 2.0f, rgb(dark ? 0x000000 : 0x536863, 0.28f));
    circle(painter, cx, cy, radius + 1.2f, rgb(base.r * 255.0f > 180 ? 0xB8E4E5 : 0x77B9C4, 0.20f));
    circle(painter, cx, cy, radius, base);
    circle(painter, cx - radius * 0.30f, cy - radius * 0.32f, radius * 0.48f, rgb(0xFFFFFF, 0.12f));
    ellipse(painter, cx, cy + radius * 0.28f, radius * 0.74f, radius * 0.26f, 0.08f, 0.8f, rgb(0x061318, 0.20f), true);
}

void earth(RPainter* painter, float cx, float cy, float radius, float time, bool light) {
    sphere(painter, cx, cy, radius, rgb(light ? 0x318EB5 : 0x15597D), !light);
    const float drift = std::sin(time * 0.32f) * radius * 0.20f;
    const auto land = rgb(light ? 0x55A66B : 0x347B51);
    const auto highland = rgb(light ? 0x91C778 : 0x4C9562);
    polygon(painter, {{cx - radius * 0.64f + drift, cy - radius * 0.30f},
                      {cx - radius * 0.22f + drift, cy - radius * 0.58f},
                      {cx + radius * 0.02f + drift, cy - radius * 0.28f},
                      {cx - radius * 0.10f + drift, cy - radius * 0.02f},
                      {cx - radius * 0.30f + drift, cy + radius * 0.10f},
                      {cx - radius * 0.52f + drift, cy - radius * 0.02f}}, land);
    polygon(painter, {{cx + radius * 0.12f + drift, cy - radius * 0.18f},
                      {cx + radius * 0.56f + drift, cy - radius * 0.34f},
                      {cx + radius * 0.70f + drift, cy - radius * 0.02f},
                      {cx + radius * 0.38f + drift, cy + radius * 0.18f},
                      {cx + radius * 0.24f + drift, cy + radius * 0.58f},
                      {cx + radius * 0.02f + drift, cy + radius * 0.30f}}, highland);
    for (int band = -1; band <= 1; ++band) {
        const float phase = time * 0.55f + static_cast<float>(band) * 1.8f;
        const float yy = cy + static_cast<float>(band) * radius * 0.42f;
        Rdraw_curve(painter, cx - radius * 0.72f, yy,
                    cx - radius * 0.22f, yy - std::sin(phase) * radius * 0.20f,
                    cx + radius * 0.22f, yy + std::cos(phase) * radius * 0.16f,
                    cx + radius * 0.72f, yy - radius * 0.05f,
                    1.2f, 0.94f, 0.99f, 1.0f, 0.58f);
    }
}

void miller(RPainter* painter, float cx, float cy, float radius, float time, bool light) {
    sphere(painter, cx, cy, radius, rgb(light ? 0x3E9BB8 : 0x1D6987), !light);
    for (int band = -3; band <= 3; ++band) {
        const float yy = cy + static_cast<float>(band) * radius * 0.22f;
        const float half = std::sqrt(std::max(0.0f, radius * radius - (yy - cy) * (yy - cy))) * 0.90f;
        for (int segment = 0; segment < 10; ++segment) {
            const float x0 = cx - half + 2.0f * half * static_cast<float>(segment) / 10.0f;
            const float x1 = cx - half + 2.0f * half * static_cast<float>(segment + 1) / 10.0f;
            const float phase0 = static_cast<float>(segment) * pi / 2.5f + time * 1.15f + band;
            const float phase1 = static_cast<float>(segment + 1) * pi / 2.5f + time * 1.15f + band;
            line(painter, x0, yy + std::sin(phase0) * radius * 0.055f,
                 x1, yy + std::sin(phase1) * radius * 0.055f,
                 band % 2 ? 1.0f : 1.5f, rgb(0xC4F2F2, 0.60f));
        }
    }
    for (int i = 0; i < 5; ++i) {
        const float angle = time * 0.45f + static_cast<float>(i) * 2.0f * pi / 5.0f;
        circle(painter, cx + std::cos(angle) * radius * 1.30f, cy + std::sin(angle) * radius * 0.54f,
               1.0f, rgb(0xB6E4E8, 0.45f));
    }
}

void mann(RPainter* painter, float cx, float cy, float radius, float time, bool light) {
    sphere(painter, cx, cy, radius, rgb(light ? 0xB8D8DE : 0x5D8290), !light);
    const auto ice = rgb(0xE9F7F6, 0.72f);
    polygon(painter, {{cx - radius * 0.70f, cy - radius * 0.22f}, {cx - radius * 0.20f, cy - radius * 0.70f},
                      {cx + radius * 0.12f, cy - radius * 0.20f}, {cx - radius * 0.18f, cy + radius * 0.02f}}, ice);
    polygon(painter, {{cx + radius * 0.10f, cy + radius * 0.06f}, {cx + radius * 0.66f, cy - radius * 0.20f},
                      {cx + radius * 0.48f, cy + radius * 0.44f}, {cx - radius * 0.10f, cy + radius * 0.62f}}, rgb(0xD2ECEF, 0.64f));
    const float shimmer = std::sin(time * 0.65f) * radius * 0.55f;
    line(painter, cx - radius * 0.58f + shimmer, cy - radius * 0.56f,
         cx + radius * 0.10f + shimmer, cy + radius * 0.52f, 2.0f, rgb(0xFFFFFF, 0.32f));
    ellipse(painter, cx, cy, radius * 1.28f, radius * 0.36f, -0.12f, 0.8f, rgb(0xD9F2F2, 0.35f));
}

void edmunds(RPainter* painter, float cx, float cy, float radius, float time, bool light) {
    sphere(painter, cx, cy, radius, rgb(light ? 0xD3B57C : 0x987444), !light);
    circle(painter, cx - radius * 0.32f, cy - radius * 0.18f, radius * 0.22f, rgb(0x6F5131, 0.30f));
    circle(painter, cx - radius * 0.35f, cy - radius * 0.22f, radius * 0.14f, rgb(0xF0D6A0, 0.24f));
    circle(painter, cx + radius * 0.30f, cy + radius * 0.26f, radius * 0.17f, rgb(0x6F5131, 0.24f));
    ellipse(painter, cx, cy + radius * 0.04f, radius * 0.84f, radius * 0.24f, 0.18f, 1.0f, rgb(0x6F5131, 0.36f));
    for (int i = 0; i < 12; ++i) {
        const float phase = time * 0.28f + static_cast<float>(i) * 2.39996323f;
        const float orbit = radius * (1.18f + static_cast<float>(i % 3) * 0.16f);
        circle(painter, cx + std::cos(phase) * orbit, cy + std::sin(phase) * orbit * 0.40f,
               0.7f + static_cast<float>(i % 2) * 0.4f, rgb(light ? 0xA37C42 : 0xE1BD7C, 0.48f));
    }
}

void gargantua(RPainter* painter, float cx, float cy, float radius, float time, bool light) {
    const auto gold = rgb(light ? 0xA87328 : 0xF2B35D);
    const float pulse = 1.0f + 0.025f * std::sin(time * 0.85f);
    const float rotation = -0.18f + 0.025f * std::sin(time * 0.22f);
    for (int ring = 4; ring >= 0; --ring) {
        ellipse(painter, cx, cy, radius * (1.55f + ring * 0.22f) * pulse,
                radius * (0.30f + ring * 0.065f) * pulse, rotation,
                ring == 0 ? 2.0f : 0.9f, rgb(light ? 0xA87328 : 0xF2B35D, 0.20f + (4 - ring) * 0.11f));
    }
    for (int i = 0; i < 28; ++i) {
        const float phase = time * (0.34f + static_cast<float>(i % 4) * 0.025f) + static_cast<float>(i) * 2.39996323f;
        const float orbit = radius * (1.45f + static_cast<float>(i % 6) * 0.15f);
        const auto point = rotated(cx, cy, std::cos(phase) * orbit, std::sin(phase) * orbit * 0.24f, rotation);
        circle(painter, point.x, point.y, 0.65f + static_cast<float>(i % 3) * 0.35f,
               rgb(light ? 0xA87328 : 0xF8D49A, 0.35f + static_cast<float>(i % 4) * 0.12f));
    }
    circle(painter, cx + 1.5f, cy + 2.5f, radius * 1.08f, rgb(light ? 0x9B8870 : 0x6A5232, 0.30f));
    circle(painter, cx, cy, radius, rgb(0x010203));
    ellipse(painter, cx, cy, radius * 1.55f * pulse, radius * 0.30f * pulse, rotation, 1.8f, gold, true);
    circle(painter, cx - radius * 0.18f, cy - radius * 0.20f, radius * 0.72f, rgb(0x000000, 0.70f));
}

int family_for_theme(int index) {
    return index >= 12 && index <= 14 ? 0 : index == 3 || index == 8 || index == 15 ? 1 :
        index == 4 || index == 9 || index == 16 ? 2 : index == 5 || index == 10 || index == 17 ? 3 :
        index == 6 || index == 11 || index == 18 ? 4 : index >= 19 && index <= 21 ? 5 : 6;
}

// The wormhole: a dark glass sphere that bends the starfield behind it into rings around a still
// core, with the accent on its rim. In daylight it is a silver lens.
void wormhole(RPainter* painter, float cx, float cy, float radius, float time, bool light) {
    circle(painter, cx, cy, radius * 1.18f, rgb(light ? 0x8E99A8 : 0x4C9AFF, light ? 0.10f : 0.07f));
    circle(painter, cx + 2.0f, cy + 3.0f, radius + 2.0f, rgb(light ? 0x56606C : 0x000000, 0.24f));
    // A radial falloff toward the throat: lighter glass at the edge, darkest at the center.
    const Color edge = rgb(light ? 0xE4E8EE : 0x1C2433);
    const Color throat = rgb(light ? 0x8A93A0 : 0x040507);
    constexpr int steps = 14;
    for (int k = 0; k < steps; ++k) {
        const float t = static_cast<float>(k) / static_cast<float>(steps - 1);
        const float eased = t * t;
        circle(painter, cx, cy, radius * (1.0f - 0.82f * t),
               {edge.r + (throat.r - edge.r) * eased, edge.g + (throat.g - edge.g) * eased,
                edge.b + (throat.b - edge.b) * eased, 1.0f});
    }
    // Lensed rings drift slowly; inner rings turn faster, like light falling toward the throat.
    for (int ring = 0; ring < 4; ++ring) {
        const float r = radius * (0.34f + 0.18f * static_cast<float>(ring));
        ellipse(painter, cx, cy, r, r * 0.92f, time * (0.12f - 0.025f * static_cast<float>(ring)), 0.7f,
                rgb(light ? 0x5C6674 : 0x8FB4F0, (light ? 0.26f : 0.22f) - 0.03f * static_cast<float>(ring)));
    }
    // The starfield behind, bent into orbits: evenly spread, faster near the center.
    for (int i = 0; i < 30; ++i) {
        const float band = 0.28f + 0.64f * std::fmod(static_cast<float>(i) * 0.618034f, 1.0f);
        const float angle = static_cast<float>(i) * 2.39996323f + time * 0.16f / band;
        const auto star = rotated(cx, cy, std::cos(angle) * radius * band, std::sin(angle) * radius * band * 0.92f, 0.0f);
        circle(painter, star.x, star.y, std::max(0.4f, radius * (i % 6 == 0 ? 0.02f : 0.011f)),
               rgb(light ? 0x2F3742 : 0xE6EEF8, (light ? 0.45f : 0.70f) * (0.45f + 0.55f * band)));
    }
    ellipse(painter, cx, cy, radius, radius, 0.0f, 1.2f, rgb(light ? 0x0A6CDB : 0x4C9AFF, 0.60f));
    ellipse(painter, cx, cy, radius * 0.985f, radius * 0.985f, -0.6f, 1.6f, rgb(0xFFFFFF, light ? 0.30f : 0.10f), true);
}

void paint_planet(RPainter* painter, int index, float cx, float cy, float radius, float time, Rid texture,
                  Rid shader, bool animate) {
    const int family = family_for_theme(index);
    const bool light = index == 1 || index == 4 || index == 5 || index == 7 || index == 8 || index == 11 || index == 13 || index == 20;
    const float size = radius * 2.44f;
    if (family >= 0 && family < 6 && Rshader_is_valid(shader)) {
        RShaderLook look;
        Rshader_look_init(&look);
        look.params[0] = static_cast<float>(family);
        look.params[1] = light ? 1.0f : 0.0f;
        // The caller's clock, not the window's: a world rests and holds still with the scene around it.
        look.params[2] = time;
        look.texture = R_INVALID_ID;
        look.pointer = R_FALSE;
        look.animate = animate ? R_TRUE : R_FALSE;
        Rdraw_shader(painter, shader, cx - size * 0.5f, cy - size * 0.5f, size, size, &look);
        return;
    }
    if (family >= 0 && family < 5 && Rtexture_is_valid(texture)) {
        Rdraw_image(painter, texture, cx - size * 0.5f, cy - size * 0.5f, size, size, 1.0f, 1.0f, 1.0f, 1.0f);
        if (family == 4 && radius > 12.0f) {
            for (int i = 0; i < 14; ++i) {
                const float phase = time * 0.24f + static_cast<float>(i) * 2.39996323f;
                const float orbit = radius * (1.03f + static_cast<float>(i % 3) * 0.10f);
                const auto point = rotated(cx, cy, std::cos(phase) * orbit, std::sin(phase) * orbit * 0.28f, -0.18f);
                circle(painter, point.x, point.y, std::max(0.45f, radius * 0.009f), rgb(0xFFD898, 0.36f + (i % 3) * 0.12f));
            }
        }
        return;
    }
    switch (family) {
    case 0: earth(painter, cx, cy, radius, time, light); break;
    case 1: miller(painter, cx, cy, radius, time, light); break;
    case 2: mann(painter, cx, cy, radius, time, light); break;
    case 3: edmunds(painter, cx, cy, radius, time, light); break;
    case 4: gargantua(painter, cx, cy, radius, time, light); break;
    case 5: wormhole(painter, cx, cy, radius, time, light); break;
    default: sphere(painter, cx, cy, radius, rgb(0x799CA4), !light); break;
    }
}

void paint_scene(RPainter* painter, int index, float x, float y, float width, float height,
                 float time, float hover, Rid texture, Rid shader) {
    const bool light = index == 1 || index == 4 || index == 5 || index == 7 || index == 8 || index == 11 || index == 13 || index == 20;
    sky(painter, x, y, width, height, !light, time);
    if (height > 42.0f) {
        circle(painter, x + width * 0.50f, y + height * 0.56f, std::min(width, height) * 0.43f,
               rgb(light ? 0xFFFFFF : 0x3A6870, light ? 0.20f : 0.12f));
    }
    const float radius = std::min(width, height) * 0.29f * (1.0f + hover * 0.06f);
    paint_planet(painter, index, x + width * 0.5f, y + height * 0.53f - hover * 2.0f, radius, time, texture, shader, false);
}

// A small picture of the app as it is: header with the workspace tab and run state, the rail with its Work and
// Workspace groups and recent chats, and a chat with a user bubble, the work activity row, an answer and the composer.
void paint_workspace(RPainter* painter, int index, const ThemePreviewPalette& palette,
                     float x, float y, float width, float height, float time, Rid texture, Rid shader, bool animate) {
    const bool glass = (index >= 14 && index <= 18) || index == 21;
    const auto has = [&](const char* key) { return palette.find(key) != palette.end(); };
    const auto window = palette_color(palette, "Window", 0x071411);
    const auto panel = palette_color(palette, "Panel", 0x0D211C);
    const auto input = palette_color(palette, "Input", 0x123028);
    const auto text = palette_color(palette, "Text", 0xEAF5EF);
    const auto disabled = palette_color(palette, "TextDisabled", 0x9AB8AA);
    const auto muted = has("Muted") ? palette_color(palette, "Muted", 0) : disabled;
    const auto placeholder = has("TextPlaceholder") ? palette_color(palette, "TextPlaceholder", 0) : disabled;
    const auto border = palette_color(palette, "Border", 0x31594A);
    const auto control = palette_color(palette, "Control", 0x15372C);
    const auto control_hovered = has("ControlHovered") ? palette_color(palette, "ControlHovered", 0) : control;
    const auto control_border = has("ControlBorder") ? palette_color(palette, "ControlBorder", 0) : border;
    const auto selection = palette_color(palette, "Selection", 0x1D5543);
    const auto accent = palette_color(palette, "Accent", 0x70D6B0);
    const auto link = palette_color(palette, "Link", 0x8FD8E8);
    const auto header = has("HeaderBar") ? palette_color(palette, "HeaderBar", 0) : palette_color(palette, "Header", 0x102A22);
    const auto status = has("StatusBar") ? palette_color(palette, "StatusBar", 0) : header;
    const auto rail = has("Rail") ? palette_color(palette, "Rail", 0) : panel;
    const auto ground = has("Workspace") ? palette_color(palette, "Workspace", 0) : window;
    const auto composer = has("Composer") ? palette_color(palette, "Composer", 0) : input;
    const auto composer_border = has("ComposerBorder") ? palette_color(palette, "ComposerBorder", 0) : control_border;
    const auto activity = has("Activity") ? palette_color(palette, "Activity", 0) : panel;
    const auto rect = [&](float rx, float ry, float rw, float rh, float radius, Color color) {
        Rdraw_rect(painter, rx, ry, rw, rh, radius, color.r, color.g, color.b, color.a);
    };
    const auto sign = [&](const char* name, float left, float middle, float size, Color ink) {
        const auto texture = ThemeGallery::icons ? ThemeGallery::icons(name) : R_INVALID_ID;
        if (Rtexture_is_valid(texture)) Rdraw_image(painter, texture, left, middle - size * 0.5f, size, size, ink.r, ink.g, ink.b, ink.a);
    };
    const auto outline = [&](float rx, float ry, float rw, float rh, float radius, Color color) {
        Rdraw_rect_outline(painter, rx, ry, rw, rh, radius, 1.0f, color.r, color.g, color.b, color.a);
    };
    const auto surface = [&](float rx, float ry, float rw, float rh, float radius, Color color) {
        if (glass) Rdraw_glass(painter, rx, ry, rw, rh, radius, color.r, color.g, color.b, 0.52f);
        else rect(rx, ry, rw, rh, radius, color);
    };
    const auto label = [&](float lx, float ly, float size, const char* value, Color color) {
        Rdraw_text(painter, R_INVALID_ID, size, lx, ly, value, color.r, color.g, color.b, color.a);
    };
    const auto text_width = [&](float size, const char* value) {
        float measured = 0.0f, line = 0.0f;
        Rfont_measure_text(R_INVALID_ID, size, value, &measured, &line);
        return measured;
    };
    const float tiny = std::clamp(height * 0.017f, 5.0f, 9.0f);
    const float small = std::clamp(height * 0.021f, 6.5f, 10.5f);
    const float body = std::clamp(height * 0.025f, 7.5f, 12.0f);
    const float header_height = height * 0.088f;
    const float status_height = height * 0.055f;
    const float content_y = y + header_height;
    const float content_height = height - header_height - status_height;
    const float left_width = width * 0.19f;
    const float center_x = x + left_width;
    const float center_width = width - left_width;

    rect(x, y, width, height, 0.0f, window);
    if (!glass) rect(center_x, content_y, center_width, content_height, 0.0f, ground);
    if (glass) {
        for (int step = 14; step >= 1; --step) {
            const float fraction = static_cast<float>(step) / 14.0f;
            circle(painter, center_x + center_width * 0.26f, content_y + content_height * 0.74f,
                   content_height * 0.68f * fraction, {accent.r, accent.g, accent.b, 0.005f + (1.0f - fraction) * 0.004f});
            circle(painter, center_x + center_width * 0.88f, content_y + content_height * 0.10f,
                   content_height * 0.54f * fraction, {link.r, link.g, link.b, 0.005f + (1.0f - fraction) * 0.004f});
        }
    }
    rect(x, y, width, header_height, 0.0f, header);
    rect(x, content_y, left_width, content_height, 0.0f, {rail.r, rail.g, rail.b, glass ? 0.84f : 1.0f});
    rect(x, y + height - status_height, width, status_height, 0.0f, status);
    line(painter, x, content_y, x + width, content_y, 1.0f, border);
    line(painter, center_x, content_y, center_x, y + height - status_height, 1.0f, border);
    line(painter, x, y + height - status_height, x + width, y + height - status_height, 1.0f, border);

    // Header: the sidebar toggle, the workspace tab, the chat's title and the run state; New chat and Activity on the right.
    const float header_text_y = y + (header_height - small) * 0.42f;
    sign("panels", x + width * 0.020f, y + header_height * 0.5f, small * 1.1f, text);
    const float tab_x = x + width * 0.020f + small * 1.1f + width * 0.018f;
    const float tab_width = text_width(small, "my-game") + width * 0.024f;
    const float tab_height = header_height * 0.56f;
    rect(tab_x, y + (header_height - tab_height) * 0.5f, tab_width, tab_height, tab_height * 0.26f, control);
    outline(tab_x, y + (header_height - tab_height) * 0.5f, tab_width, tab_height, tab_height * 0.26f, control_border);
    label(tab_x + width * 0.012f, header_text_y, small, "my-game", text);
    const float title_x = tab_x + tab_width + width * 0.014f;
    label(title_x, header_text_y, small, "+", text);
    label(title_x + width * 0.030f, header_text_y, small, "Memory universe", muted);
    float actions_x = x + width * 0.976f;
    for (const char* action : {"Activity", "New chat", "Side by side", "Captain"}) {
        actions_x -= text_width(small, action);
        label(actions_x, header_text_y, small, action, text);
        actions_x -= width * 0.024f;
    }

    // Rail: two groups of destinations, the recent chats, and Settings at the foot. Chat is the view on screen.
    const float row_height = content_height * 0.056f;
    const float row_pitch = content_height * 0.064f;
    const float row_x = x + left_width * 0.045f;
    const float row_width = left_width * 0.91f;
    const float icon = small * 0.82f;
    const auto nav_row = [&](float ry, const char* glyph, const char* name, bool active) {
        if (active) rect(row_x, ry, row_width, row_height, height * 0.008f, selection);
        sign(glyph, row_x + left_width * 0.065f, ry + row_height * 0.5f, icon * 1.15f, active ? text : muted);
        label(row_x + left_width * 0.065f + icon + left_width * 0.065f, ry + (row_height - small) * 0.42f, small, name, active ? text : muted);
    };
    float rail_y = content_y + content_height * 0.030f;
    label(row_x + left_width * 0.065f, rail_y, tiny, "Work", muted);
    rail_y += content_height * 0.040f;
    static const char* work[][2] = {{"nav-chat", "Chat"}, {"nav-workflows", "Missions"}, {"nav-compare", "Compare runs"}, {"nav-canvas", "Design canvas"}};
    for (int i = 0; i < 4; ++i, rail_y += row_pitch) nav_row(rail_y, work[i][0], work[i][1], i == 0);
    rail_y += content_height * 0.018f;
    label(row_x + left_width * 0.065f, rail_y, tiny, "Workspace", muted);
    rail_y += content_height * 0.040f;
    static const char* places[][2] = {{"nav-files", "Files"}, {"nav-review", "Review"}, {"nav-knowledge", "Knowledge"}, {"nav-agents", "Agents"}, {"nav-worktrees", "Worktrees"}};
    for (int i = 0; i < 5; ++i, rail_y += row_pitch) nav_row(rail_y, places[i][0], places[i][1], false);
    rail_y += content_height * 0.018f;
    label(row_x + left_width * 0.065f, rail_y, tiny, "Recent", muted);
    rail_y += content_height * 0.040f;
    // The open chat: a quiet fill and no outline, as in the app.
    rect(row_x, rail_y, row_width, row_height, height * 0.008f, control_hovered);
    label(row_x + left_width * 0.065f, rail_y + (row_height - small) * 0.42f, small, "Memory universe", text);
    label(row_x + left_width * 0.065f, rail_y + row_pitch + (row_height - small) * 0.42f, small, "Refine theme gallery", muted);
    nav_row(content_y + content_height - row_pitch * 1.08f, "nav-settings", "Settings", false);

    // Chat: one centred column, as wide as the composer.
    const int planet_family = family_for_theme(index);
    const bool black_hole = planet_family == 4;
    const float column_width = center_width * 0.76f;
    const float column_x = center_x + (center_width - column_width) * 0.5f;
    const float bubble_height = content_height * 0.074f;
    const float bubble_width = text_width(body, "Make the universe feel alive") + column_width * 0.060f;
    const float bubble_x = column_x + column_width - bubble_width;
    const float bubble_y = content_y + content_height * 0.050f;
    surface(bubble_x, bubble_y, bubble_width, bubble_height, height * 0.018f, control);
    outline(bubble_x, bubble_y, bubble_width, bubble_height, height * 0.018f, {control_border.r, control_border.g, control_border.b, 0.6f});
    label(bubble_x + column_width * 0.030f, bubble_y + (bubble_height - body) * 0.42f, body, "Make the universe feel alive", text);
    const float work_y = content_y + content_height * 0.165f;
    const float work_height = content_height * 0.068f;
    const float chevron_x = column_x + column_width * 0.030f;
    const float chevron_y = work_y + work_height * 0.5f;
    const float chevron = small * 0.30f;
    line(painter, chevron_x, chevron_y - chevron, chevron_x + chevron, chevron_y, 1.0f, text);
    line(painter, chevron_x + chevron, chevron_y, chevron_x, chevron_y + chevron, 1.0f, text);
    label(column_x + column_width * 0.062f, work_y + (work_height - small) * 0.42f, small, "3 steps", text);
    label(column_x, content_y + content_height * 0.275f, tiny, "Orchestrator", muted);
    label(column_x, content_y + content_height * 0.315f, body, "A living map of reviewed memories,", text);
    label(column_x, content_y + content_height * 0.360f, body, "with every world rendered locally.", text);

    const float planet_cx = column_x + column_width * 0.70f;
    const float planet_cy = content_y + content_height * 0.515f;
    const float planet_radius = std::min(center_width, content_height) * (black_hole ? 0.20f : 0.185f);
    if (!black_hole) {
        ellipse(painter, planet_cx, planet_cy, planet_radius * 1.60f, planet_radius * 0.48f, -0.18f, 0.8f,
                {link.r, link.g, link.b, 0.32f});
        ellipse(painter, planet_cx, planet_cy, planet_radius * 1.34f, planet_radius * 0.92f, 0.32f, 0.6f,
                {accent.r, accent.g, accent.b, 0.22f});
        if (planet_family != 1) {
            const float phase = time * (0.34f + planet_family * 0.04f) + planet_family;
            const auto satellite = rotated(planet_cx, planet_cy, std::cos(phase) * planet_radius * 1.60f,
                                           std::sin(phase) * planet_radius * 0.48f, -0.18f);
            circle(painter, satellite.x, satellite.y, std::max(1.2f, planet_radius * 0.025f), accent);
            circle(painter, satellite.x, satellite.y, std::max(0.5f, planet_radius * 0.009f), text);
        }
    }
    paint_planet(painter, index, planet_cx, planet_cy, planet_radius, time, texture, shader, animate);

    // Composer: the input fill with its outline, the placeholder, and a row with the options, the agent and Send.
    const float composer_height = content_height * 0.170f;
    const float composer_y = content_y + content_height - composer_height - content_height * 0.045f;
    surface(column_x, composer_y, column_width, composer_height, height * 0.022f, composer);
    outline(column_x, composer_y, column_width, composer_height, height * 0.022f, composer_border);
    label(column_x + column_width * 0.030f, composer_y + composer_height * 0.20f, small,
          "Describe a task · @ for files", placeholder);
    // The agent, then what will run in a quieter tone, each with a small chevron: the app's two chips.
    const float tools_y = composer_y + composer_height * 0.70f;
    float chip_x = column_x + column_width * 0.030f;
    const auto chip = [&](const char* name, Color ink) {
        label(chip_x, tools_y - small * 0.58f, small, name, ink);
        chip_x += text_width(small, name) + small * 0.55f;
        const float half = small * 0.20f;
        const Color dim{ink.r, ink.g, ink.b, ink.a * 0.5f};
        line(painter, chip_x - half, tools_y - half * 0.5f, chip_x, tools_y + half * 0.5f, 1.0f, dim);
        line(painter, chip_x, tools_y + half * 0.5f, chip_x + half, tools_y - half * 0.5f, 1.0f, dim);
        chip_x += half + small * 1.4f;
    };
    chip("orchestrator", text);
    chip("Claude Code", muted);
    // Send is a quiet control until there is something to send.
    const float send_x = column_x + column_width * 0.960f;
    const float send_radius = height * 0.020f;
    circle(painter, send_x, tools_y, send_radius, control_hovered);
    line(painter, send_x, tools_y + send_radius * 0.38f, send_x, tools_y - send_radius * 0.38f, 1.2f, text);
    line(painter, send_x, tools_y - send_radius * 0.38f, send_x - send_radius * 0.28f, tools_y - send_radius * 0.08f, 1.2f, text);
    line(painter, send_x, tools_y - send_radius * 0.38f, send_x + send_radius * 0.28f, tools_y - send_radius * 0.08f, 1.2f, text);

    const float status_text_y = y + height - status_height + (status_height - tiny) * 0.42f;
    label(x + width * 0.024f, status_text_y, tiny, "Workspace ready · 2 agents", muted);
    static const char* names[] = {"Earth", "Miller's Planet", "Mann's Planet", "Edmunds' Planet", "Gargantua", "Wormhole"};
    static const char* finishes[] = {"Dark", "Light", "Glass"};
    const int family = family_for_theme(index);
    const int finish = index >= 19 ? index - 19 : index >= 14 ? 2 : (index == 1 || index == 4 || index == 5 || index == 7 || index == 8 || index == 11 || index == 13) ? 1 : 0;
    if (family >= 0 && family < 6) {
        const std::string theme_name = std::string(names[family]) + " " + finishes[finish];
        label(x + width * 0.976f - text_width(tiny, theme_name.c_str()), status_text_y, tiny, theme_name.c_str(), text);
    }
}

struct CardRect {
    float x;
    float y;
    float width;
    float height;
};

float wrapped_relative(int family, double position) {
    float relative = std::remainder(static_cast<float>(family) - static_cast<float>(position), 6.0f);
    if (relative > 3.0f) relative -= 6.0f;
    if (relative < -3.0f) relative += 6.0f;
    return relative;
}

CardRect card_rect(float width, float height, float relative) {
    const float distance = std::min(std::abs(relative), 1.0f);
    const float central_width = std::min(width * 0.54f, height * 1.52f);
    const float central_height = std::min(height * 0.88f, central_width * 0.61f);
    const float card_width = central_width * (1.0f - distance * 0.36f);
    const float card_height = central_height * (1.0f - distance * 0.20f);
    return {width * 0.5f + relative * central_width * 0.69f - card_width * 0.5f,
            (height - card_height) * 0.5f + distance * height * 0.035f, card_width, card_height};
}

} // namespace

void ThemeGallery::load_palettes(const std::filesystem::path& theme_directory) {
    static const std::pair<int, const char*> files[] = {
        {3, "miller-planet.xml"}, {4, "mann-planet.xml"}, {5, "edmunds-planet.xml"},
        {6, "gargantua.xml"}, {8, "miller-planet-light.xml"}, {9, "mann-planet-dark.xml"},
        {10, "edmunds-planet-dark.xml"}, {11, "gargantua-light.xml"}, {12, "earth-planet.xml"},
        {13, "earth-planet-light.xml"}, {14, "earth-planet-glass.xml"}, {15, "miller-planet-glass.xml"},
        {16, "mann-planet-glass.xml"}, {17, "edmunds-planet-glass.xml"}, {18, "gargantua-glass.xml"},
        {19, "wormhole.xml"}, {20, "wormhole-light.xml"}, {21, "wormhole-glass.xml"}
    };
    for (const auto& [index, file] : files) palettes_[index] = read_palette(theme_directory / file);
    auto shader_path = theme_directory.parent_path() / "shaders" / "planet.spv";
#ifdef STELLAR_IDE_BUILD_PLANET_SHADER
    if (std::filesystem::exists(STELLAR_IDE_BUILD_PLANET_SHADER)) shader_path = STELLAR_IDE_BUILD_PLANET_SHADER;
#endif
    planet_shader_ = Rshader_create_from_file(shader_path.c_str(), R_SHADER_ANIMATED);
    if (!Rshader_is_valid(planet_shader_)) planet_textures_ = create_planet_textures();
}

bool ThemeGallery::advance(double delta, bool reduce_motion) {
    reduce_motion_ = reduce_motion;
    const double step = std::max(delta, 0.0);
    bool changed = false;
    if (reduce_motion) {
        changed = position_ != target_;
        position_ = target_;
        return changed;
    }
    time_ += step;
    const float blend = 1.0f - std::exp(-static_cast<float>(step) * 13.0f);
    position_ += (target_ - position_) * blend;
    if (std::abs(target_ - position_) < 0.001) position_ = target_;
    if (time_ - animation_frame_ < 1.0 / 30.0) return false;
    animation_frame_ = time_;
    return true;
}

void ThemeGallery::set_family(int family, bool animate) {
    family = std::clamp(family, 0, 5);
    const int difference = family - family_;
    const int wrapped = (difference + 9) % 6 - 3;
    target_ += wrapped;
    family_ = family;
    if (!animate) position_ = target_;
}

void ThemeGallery::set_finish(int finish) { finish_ = std::clamp(finish, 0, 2); }

int ThemeGallery::move(int delta, bool animate) {
    target_ += delta;
    family_ = (family_ + delta % 6 + 6) % 6;
    if (!animate) position_ = target_;
    return family_;
}

int ThemeGallery::family() const { return family_; }

// What a point in the carousel is on: the world in front (kChooseWorld, which picks it), a world
// beside it (-1 or 1, the way to turn), or nothing (0). The world in front is drawn over the others.
int ThemeGallery::hit_direction(float x, float y) const {
    if (width_ <= 0.0f || height_ <= 0.0f) return 0;
    const auto inside = [&](const CardRect& rect) {
        return x >= rect.x && x <= rect.x + rect.width && y >= rect.y && y <= rect.y + rect.height;
    };
    float nearest = 10.0f;
    int direction = 0;
    for (int family = 0; family < 6; ++family) {
        const float relative = wrapped_relative(family, position_);
        const float distance = std::abs(relative);
        if (distance > 1.75f || !inside(card_rect(width_, height_, relative))) continue;
        if (distance < 0.25f) return kChooseWorld;
        if (distance >= nearest) continue;
        nearest = distance;
        direction = relative < 0.0f ? -1 : 1;
    }
    return direction;
}

int ThemeGallery::event(Rid widget, const REvent* event) {
    if (event->type == R_EVENT_MOUSE_WHEEL) {
        if (std::abs(event->wheel_y) < 0.0001f) return 0;
        const auto now = std::chrono::steady_clock::now();
        if (now - last_wheel_ < std::chrono::milliseconds(300)) return 0;
        last_wheel_ = now;
        return event->wheel_y > 0.0f ? -1 : 1;
    }
    if (event->type == R_EVENT_MOUSE_DOWN) {
        Rwidget_focus(widget);
        tracking_ = event->button == R_MOUSE_LEFT;
        return 0;
    }
    if (event->type == R_EVENT_MOUSE_MOVE) {
        hovered_direction_ = hit_direction(event->local_x, event->local_y);
        Rwidget_set_cursor(widget, hovered_direction_ == 0 ? R_CURSOR_ARROW : R_CURSOR_HAND);
        Rwidget_invalidate(widget);
        return 0;
    }
    if (event->type == R_EVENT_MOUSE_LEAVE) {
        hovered_direction_ = 0;
        return R_FALSE;
    }
    if (event->type == R_EVENT_MOUSE_UP && event->button == R_MOUSE_LEFT) {
        const int direction = tracking_ ? hit_direction(event->local_x, event->local_y) : 0;
        tracking_ = false;
        return direction;
    }
    return 0;
}

void ThemeGallery::paint(Rid widget, RPainter* painter, float width, float height) const {
    const int index = static_cast<int>(reinterpret_cast<intptr_t>(Rwidget_get_user_handle(widget))) - 1;
    // Graphite is not a planet world: its chip is a plain accent dot.
    static RSpring hover_springs[22];
    const float hover = index >= 0 && index < 22 ? Rdraw_spring(painter, &hover_springs[index], Rwidget_is_hovered(widget) ? 1.0f : 0.0f, R_MOTION_SMOOTH) : 0.0f;
    paint_scene(painter, index, 0.0f, 0.0f, width, height, static_cast<float>(time_), hover,
                planet_textures_[std::clamp(family_for_theme(index), 0, 4)], planet_shader_);
}

void ThemeGallery::paint_at(Rid widget, RPainter* painter, float width, float height, float time) const {
    const int index = static_cast<int>(reinterpret_cast<intptr_t>(Rwidget_get_user_handle(widget))) - 1;
    paint_scene(painter, index, 0.0f, 0.0f, width, height, time, 0.0f,
                planet_textures_[std::clamp(family_for_theme(index), 0, 4)], planet_shader_);
}

void ThemeGallery::paint_planet_only(Rid widget, RPainter* painter, float x, float y, float radius, float time) const {
    const int index = static_cast<int>(reinterpret_cast<intptr_t>(Rwidget_get_user_handle(widget))) - 1;
    paint_planet(painter, index, x, y, radius, time, planet_textures_[std::clamp(family_for_theme(index), 0, 4)], planet_shader_, false);
}

void ThemeGallery::paint_carousel(Rid widget, RPainter* painter, float width, float height) {
    width_ = width;
    height_ = height;
    static const int indices[6][3] = {
        {12, 13, 14}, {3, 8, 15}, {9, 4, 16}, {10, 5, 17}, {6, 11, 18}, {19, 20, 21}
    };
    struct Card {
        int family;
        float relative;
    };
    Card cards[6];
    for (int family = 0; family < 6; ++family) cards[family] = {family, wrapped_relative(family, position_)};
    std::sort(cards, cards + 6, [](const Card& left, const Card& right) {
        return std::abs(left.relative) > std::abs(right.relative);
    });
    float accent[4];
    float muted[4];
    float window[4];
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    Rwidget_get_color(widget, R_COLOR_TEXT_DISABLED, &muted[0], &muted[1], &muted[2], &muted[3]);
    Rwidget_get_color(widget, R_COLOR_WINDOW, &window[0], &window[1], &window[2], &window[3]);
    for (const auto& card : cards) {
        if (std::abs(card.relative) > 1.75f) continue;
        const auto rect = card_rect(width, height, card.relative);
        const float distance = std::abs(card.relative);
        Rdraw_push_clip_rect(painter, rect.x, rect.y, rect.width, rect.height);
        const int index = indices[card.family][finish_];
        paint_workspace(painter, index, palettes_[index], rect.x, rect.y, rect.width, rect.height,
                        static_cast<float>(time_), planet_textures_[std::clamp(family_for_theme(index), 0, 4)],
                        planet_shader_, !reduce_motion_);
        if (distance > 0.08f) {
            const bool hovered = (card.relative < 0.0f ? -1 : 1) == hovered_direction_;
            Rdraw_rect(painter, rect.x, rect.y, rect.width, rect.height, 12.0f,
                       window[0], window[1], window[2], hovered ? 0.34f : 0.52f);
        }
        const float selected = std::clamp(1.0f - distance, 0.0f, 1.0f);
        Rdraw_pop_clip_rect(painter);
        // The mockup paints square to its edges and the painter has no rounded clip, so a band in the
        // gallery's own ground colour covers the corners outside the card's radius.
        const float radius = 12.0f, band = 8.0f;
        Rdraw_rect_outline(painter, rect.x - band * 0.5f, rect.y - band * 0.5f, rect.width + band, rect.height + band,
                           radius + band * 0.5f, band, window[0], window[1], window[2], 1.0f);
        Rdraw_rect_outline(painter, rect.x, rect.y, rect.width, rect.height, radius, 1.0f,
                           muted[0], muted[1], muted[2], 0.38f);
        if (selected > 0.0f) {
            Rdraw_rect_outline(painter, rect.x, rect.y, rect.width, rect.height, radius, 1.5f,
                               accent[0], accent[1], accent[2], selected);
        }
    }
}

} // namespace stellar
