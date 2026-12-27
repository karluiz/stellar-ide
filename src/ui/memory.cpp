#include "memory.hpp"
#include <string_view>
#include "platform.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <map>
#include <sstream>
#include <ctime>

namespace stellar {
namespace {

constexpr float pi = 3.14159265358979323846f;

struct Color {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

Color color(Rid widget, RColorRole role, float alpha = 1.0f) {
    Color value;
    Rwidget_get_color(widget, role, &value.r, &value.g, &value.b, &value.a);
    value.a *= alpha;
    return value;
}

Color mix(const Color& from, const Color& to, float amount, float alpha = 1.0f) {
    return {from.r + (to.r - from.r) * amount, from.g + (to.g - from.g) * amount,
            from.b + (to.b - from.b) * amount, alpha};
}

bool role_opaque(const Color& value) {
    return value.a >= 0.04f && (value.r + value.g + value.b > 0.003f);
}


Color surface_color(Rid widget, bool glass) {
    const auto content = Rwindow_get_content(Rwidget_get_window(widget));
    const std::pair<Rid, RColorRole> roles[] = {
        {widget, R_COLOR_PANEL}, {widget, R_COLOR_WINDOW}, {widget, R_COLOR_CONTROL},
        {content, R_COLOR_PANEL}, {content, R_COLOR_WINDOW}, {content, R_COLOR_CONTROL}, {content, R_COLOR_INPUT},
    };
    Color surface = color(widget, R_COLOR_INPUT);
    for (const auto& [target, role] : roles) {
        const auto value = color(target, role);
        if (role_opaque(value)) {
            surface = value;
            break;
        }
    }
    if (glass) {
        const auto accent = color(widget, R_COLOR_ACCENT);
        const Color base{0.07f, 0.085f, 0.11f, 1.0f};
        surface = mix(mix(base, accent, 0.32f), surface, role_opaque(surface) ? 0.4f : 0.0f);
    }
    return surface;
}

void circle(RPainter* painter, float x, float y, float radius, const Color& value) {
    Rdraw_circle(painter, x, y, radius, value.r, value.g, value.b, value.a);
}

void line(RPainter* painter, float x0, float y0, float x1, float y1, float thickness, const Color& value) {
    Rdraw_line(painter, x0, y0, x1, y1, thickness, value.r, value.g, value.b, value.a);
}

// Half an ellipse leaning by `rotation`, seen from above: the far half (`near` false) or the near one.
void arc(RPainter* painter, float x, float y, float rx, float ry, float rotation, bool near, float thickness, const Color& value) {
    if (value.a < 0.004f) return;
    const int segments = std::clamp(static_cast<int>(rx * 0.35f), 14, 64);
    const float c = std::cos(rotation), s = std::sin(rotation);
    float last_x = 0.0f, last_y = 0.0f;
    for (int i = 0; i <= segments; ++i) {
        const float a = pi * static_cast<float>(i) / static_cast<float>(segments) + (near ? 0.0f : pi);
        const float px = std::cos(a) * rx, py = std::sin(a) * ry;
        const float at_x = x + px * c - py * s, at_y = y + px * s + py * c;
        if (i > 0) line(painter, last_x, last_y, at_x, at_y, thickness, value);
        last_x = at_x;
        last_y = at_y;
    }
}

void ring(RPainter* painter, float x, float y, float radius, float thickness, const Color& value) {
    if (value.a > 0.004f) Rdraw_rect_outline(painter, x - radius, y - radius, radius * 2.0f, radius * 2.0f, radius, thickness, value.r, value.g, value.b, value.a);
}

void glow(RPainter* painter, float x, float y, float radius, const Color& value) {
    if (value.a > 0.004f) Rdraw_shadow(painter, x - radius * 0.25f, y - radius * 0.25f, radius * 0.5f, radius * 0.5f, radius * 0.25f, radius, value.r, value.g, value.b, value.a);
}

Color with(Color value, float alpha) {
    value.a *= std::clamp(alpha, 0.0f, 1.0f);
    return value;
}

// A ball lit from (lx, ly): darker at the edge away from the light.
void sphere(RPainter* painter, float x, float y, float radius, float lx, float ly, const Color& lit, const Color& shade, float alpha) {
    const float length = std::max(0.001f, std::sqrt(lx * lx + ly * ly));
    lx /= length;
    ly /= length;
    circle(painter, x, y, radius, with(shade, alpha));
    constexpr int layers = 5;
    for (int i = 1; i <= layers; ++i) {
        const float t = static_cast<float>(i) / layers;
        circle(painter, x + lx * radius * 0.42f * t, y + ly * radius * 0.42f * t, radius * (1.0f - 0.5f * t) * 0.98f, with(mix(shade, lit, t, 1.0f), alpha * 0.55f));
    }
}

float smooth(float v) { v = std::clamp(v, 0.0f, 1.0f); return v * v * (3.0f - 2.0f * v); }

std::pair<float, float> bend(float ax, float ay, float bx, float by, float cx, float cy, float t) {
    const float u = 1.0f - t;
    return {ax * u * u + cx * 2.0f * u * t + bx * t * t, ay * u * u + cy * 2.0f * u * t + by * t * t};
}

std::string cut_text(const std::string& text, size_t bytes) {
    if (text.size() <= bytes) return text;
    while (bytes > 0 && (static_cast<unsigned char>(text[bytes]) & 0xC0) == 0x80) --bytes;
    return text.substr(0, bytes) + "…";
}

float text_width(Rid font, float size, const std::string& text) {
    float width = 0.0f, height = 0.0f;
    Rfont_measure_text(font, size, text.c_str(), &width, &height);
    return width;
}

// At most two lines of `room`, the second ending in … when there is more.
std::vector<std::string> wrapped(const std::string& text, float size, float room) {
    std::vector<std::string> lines;
    std::string line;
    std::istringstream words(text);
    for (std::string word; words >> word;) {
        const auto longer = line.empty() ? word : line + " " + word;
        if (line.empty() || text_width(R_INVALID_ID, size, longer) <= room) { line = longer; continue; }
        if (lines.size() == 1) { lines.push_back(line + "…"); return lines; }
        lines.push_back(line);
        line = word;
    }
    if (!line.empty()) lines.push_back(line);
    for (auto& one : lines) while (one.size() > 8 && text_width(R_INVALID_ID, size, one) > room * 1.25f) one = cut_text(one, one.size() - 6);
    return lines;
}

uint32_t hash(const std::string& value) {
    uint32_t result = 2166136261u;
    for (const unsigned char c : value) {
        result ^= c;
        result *= 16777619u;
    }
    return result;
}

void centered_text(RPainter* painter, float x, float y, const std::string& text, float size, const Color& value) {
    float width = 0.0f;
    float height = 0.0f;
    Rfont_measure_text(R_INVALID_ID, size, text.c_str(), &width, &height);
    Rdraw_text(painter, R_INVALID_ID, size, x - width * 0.5f, y, text.c_str(), value.r, value.g, value.b, value.a);
}

} // namespace

bool canvas_uses_glass(Rid widget) {
    const auto content = Rwindow_get_content(Rwidget_get_window(widget));
    if (color(content, R_COLOR_PANEL).a < 0.04f && color(content, R_COLOR_WINDOW).a < 0.04f) return true;
    // A Glass theme keeps its base's opaque colours on the window and clears them by class, so the
    // colours alone no longer tell: the theme's name does.
    const char* theme = Rtheme_get_name();
    return theme && std::string_view(theme).find("Glass") != std::string_view::npos;
}

CanvasPalette canvas_palette(Rid widget, bool glass) {
    const auto surface = surface_color(widget, glass);
    const auto accent = color(widget, R_COLOR_ACCENT);
    const auto border = color(widget, R_COLOR_BORDER);
    // A light surface is barely darkened, or the canvas reads as a grey slab on a white window; on glass
    // the ground is taken down to the level of the wallpaper under the page's header and of the sidebar
    // beside it, so the canvas is part of the page and not a lighter slab set into it.
    const bool light = surface.r * 0.2126f + surface.g * 0.7152f + surface.b * 0.0722f > 0.5f;
    const float tint = glass ? 0.14f : light ? 0.04f : 0.08f;
    const float ground_dark = glass ? 0.45f : light ? 0.03f : 0.15f;
    const auto tinted = mix(surface, accent, tint);
    // (On glass that level is near black with a little of the world's accent in it, which is what the
    // wallpapers are made of; measured against the header and the sidebar in each Glass theme.)
    const auto ground = glass ? mix(Color{0.04f, 0.04f, 0.04f, 1.0f}, accent, 0.07f)
                              : mix(tinted, Color{0.0f, 0.0f, 0.0f, 1.0f}, ground_dark);
    const auto card = mix(mix(surface, accent, tint * 0.9f), Color{1.0f, 1.0f, 1.0f, 1.0f}, glass ? 0.04f : 0.07f);
    const auto card_border = mix(border, accent, glass ? 0.38f : 0.14f);
    const auto core = mix(ground, Color{0.0f, 0.0f, 0.0f, 1.0f}, 0.58f);
    return CanvasPalette{{ground.r, ground.g, ground.b, 1.0f},
                         {card.r, card.g, card.b, 1.0f},
                         {card_border.r, card_border.g, card_border.b, 1.0f},
                         {core.r, core.g, core.b, 1.0f}};
}


namespace {
constexpr float kNameSize = 13.0f, kPartSize = 16.0f;
constexpr float kFresh = 3.0f * 86400.0f;   // a record kept in the last three days rings
}

void MemoryUniverse::set_data(const std::vector<GraphOperation>& entities, const std::vector<GraphOperation>& relations, const std::vector<UniverseChat>& chats) {
    const bool first = universe_.bodies.empty();
    const auto part = focused_ >= 0 && focused_ < static_cast<int>(universe_.systems.size()) ? universe_.systems[static_cast<size_t>(focused_)].name : std::string();
    std::map<std::string, Look> before;
    for (size_t i = 0; i < looks_.size(); ++i) before[universe_.bodies[i].record.id] = looks_[i];
    universe_ = build_universe(entities, relations, chats);
    looks_.clear();
    phases_.clear();
    for (const auto& body : universe_.bodies) phases_.push_back(static_cast<float>(hash(body.record.id) % 628) / 100.0f);
    for (const auto& body : universe_.bodies) {
        const auto known = before.find(body.record.id);
        looks_.push_back(known == before.end() ? Look{} : known->second);   // a new one grows into its place
    }
    system_lit_.assign(universe_.systems.size(), 1.0f);
    system_grown_.assign(universe_.systems.size(), first ? 0.0f : 1.0f);
    if (universe_.find(selected_id_) < 0) selected_id_.clear();
    focused_ = -1;
    for (size_t i = 0; i < universe_.systems.size(); ++i) if (!part.empty() && universe_.systems[i].name == part) focused_ = static_cast<int>(i);
    conflict_ = -1;
    hovered_ = hovered_system_ = -1;
    tracking_ = dragging_ = false;
    if (searching_) matches_ = universe_.search(words_);
    if (first) fitted_ = false;
    own_view_ = false;
    aim();
}

MemoryUniverse::Stats MemoryUniverse::stats() const {
    size_t runs = 0;
    for (const auto& body : universe_.bodies) if (body.kind == UniverseKind::Run) ++runs;
    return {universe_.bodies.size(), universe_.links.size(), runs};
}

const std::string& MemoryUniverse::selected_id() const { return selected_id_; }

void MemoryUniverse::select(const std::string& id) {
    const int body = id.empty() ? -1 : universe_.find(id);
    selected_id_ = body < 0 ? std::string() : id;
    conflict_ = -1;
    if (body >= 0) {
        const int part = universe_.bodies[static_cast<size_t>(body)].system;
        if (part != focused_ || own_view_) focus(part);
    }
    names_dirty_ = true;
}

void MemoryUniverse::focus(int system) {
    focused_ = system >= 0 && system < static_cast<int>(universe_.systems.size()) ? system : -1;
    if (conflict_ >= 0 && focused_ < 0) conflict_ = -1;
    own_view_ = false;
    aim();
}

void MemoryUniverse::show_conflict(int link) {
    conflict_ = link >= 0 && link < static_cast<int>(universe_.links.size()) ? link : -1;
    names_dirty_ = true;
    if (conflict_ < 0) return;
    selected_id_.clear();
    const auto& both = universe_.links[static_cast<size_t>(conflict_)];
    const int a = universe_.bodies[static_cast<size_t>(both.from)].system, b = universe_.bodies[static_cast<size_t>(both.to)].system;
    focused_ = a == b ? a : -1;
    own_view_ = false;
    aim();
}

void MemoryUniverse::search(const std::string& words) {
    if (words == words_) return;
    words_ = words;
    searching_ = words.find_first_not_of(' ') != std::string::npos;
    matches_ = universe_.search(words);
    if (searching_) { selected_id_.clear(); conflict_ = -1; if (focused_ >= 0) focus(-1); }
    names_dirty_ = true;
}

void MemoryUniverse::set_moment(std::int64_t moment) {
    if (moment == moment_) return;
    moment_ = moment;
    names_dirty_ = true;
}

void MemoryUniverse::set_first(int count) {
    if (count == first_) return;
    first_ = count;
    names_dirty_ = true;
}

void MemoryUniverse::recenter() {
    own_view_ = false;
    aim();
}

void MemoryUniverse::zoom_by(float factor) {
    // Eased, unlike the wheel: a button is one step, not a movement of the hand.
    to_zoom_ = std::clamp(to_zoom_ * factor, 0.3f, 3.6f);
    own_view_ = true;
    names_dirty_ = true;
}

bool MemoryUniverse::shows(const UniverseBody& body) const { return first_ > 0 ? body.order < first_ : moment_ == 0 || body.at == 0 || body.at <= moment_; }

size_t MemoryUniverse::visible() const {
    return static_cast<size_t>(std::count_if(universe_.bodies.begin(), universe_.bodies.end(), [&](const auto& body) { return shows(body); }));
}

void MemoryUniverse::set_insets(float top, float right, float bottom) {
    if (top == top_ && right == right_ && bottom == bottom_) return;
    top_ = top;
    right_ = right;
    bottom_ = bottom;
    if (!own_view_) aim();
    names_dirty_ = true;
}

float MemoryUniverse::wanted(int index) const {
    const auto& body = universe_.bodies[static_cast<size_t>(index)];
    if (searching_) return std::find(matches_.begin(), matches_.end(), index) != matches_.end() ? 1.0f : 0.14f;
    if (conflict_ >= 0) {
        const auto& both = universe_.links[static_cast<size_t>(conflict_)];
        return index == both.from || index == both.to ? 1.0f : 0.3f;
    }
    const float here = focused_ >= 0 && body.system != focused_ ? 0.16f : 1.0f;
    return here * (body.superseded ? 0.38f : 1.0f);
}

// Where the camera should be: every part, or the one it is in, in the room the page leaves free.
void MemoryUniverse::aim() {
    const float room_w = std::max(200.0f, width_ - right_ - 40.0f), room_h = std::max(160.0f, height_ - top_ - bottom_ - 20.0f);
    float left = -150.0f, right = 150.0f, up = -90.0f, down = 110.0f;
    float most = 1.35f;
    if (focused_ >= 0) {
        const auto& system = universe_.systems[static_cast<size_t>(focused_)];
        left = system.x - system.reach() - 95.0f;
        right = system.x + system.reach() + 95.0f;
        up = system.y - system.reach() * kUniverseFlat - 46.0f;
        down = system.y + system.reach() * kUniverseFlat + 62.0f;
        most = 2.7f;
    } else {
        const float core = universe_.core_orbits.empty() ? 0.0f : universe_.core_orbits.back();
        left = std::min(left, -core - 130.0f);
        right = std::max(right, core + 130.0f);
        up = std::min(up, -core * kUniverseFlat - 50.0f);
        down = std::max(down, core * kUniverseFlat + 70.0f);
        for (const auto& system : universe_.systems) {
            left = std::min(left, system.x - system.reach() - 120.0f);
            right = std::max(right, system.x + system.reach() + 120.0f);
            up = std::min(up, system.y - system.reach() * kUniverseFlat - 40.0f);
            down = std::max(down, system.y + system.reach() * kUniverseFlat + 62.0f);
        }
    }
    to_zoom_ = std::clamp(std::min(room_w / (right - left), room_h / (down - up)), 0.35f, most);
    to_x_ = (left + right) * 0.5f;
    to_y_ = (up + down) * 0.5f;
    names_dirty_ = true;
}

void MemoryUniverse::fit() {
    focused_ = -1;
    own_view_ = false;
    aim();
}

bool MemoryUniverse::moving() const {
    if (std::abs(x_ - to_x_) > 0.5f || std::abs(y_ - to_y_) > 0.5f || std::abs(zoom_ / to_zoom_ - 1.0f) > 0.002f || std::abs(shown_right_ - right_) > 0.5f || opened_ < 2.4f) return true;
    for (size_t i = 0; i < looks_.size(); ++i) {
        const float grown = shows(universe_.bodies[i]) ? 1.0f : 0.0f;
        if (std::abs(looks_[i].grown - grown) > 0.01f || std::abs(looks_[i].lit - wanted(static_cast<int>(i))) > 0.01f) return true;
    }
    return false;
}

void MemoryUniverse::ease(float seconds) {
    const bool snap = seconds < 0.0f;
    const auto go = [&](float& value, float to, float speed) { value = snap ? to : value + (to - value) * (1.0f - std::exp(-seconds * speed)); };
    // The zoom eases as a ratio, so flying in and out feel alike.
    float from = std::log(zoom_);
    go(from, std::log(to_zoom_), 8.5f);
    zoom_ = std::exp(from);
    go(x_, to_x_, 8.5f);
    go(y_, to_y_, 8.5f);
    go(shown_right_, right_, 8.5f);
    opened_ = snap ? 10.0f : opened_ + seconds;
    for (size_t i = 0; i < looks_.size(); ++i) {
        auto& look = looks_[i];
        const auto& body = universe_.bodies[i];
        // The suns come first, one after another, then what goes round them.
        const float turn = body.system < 0 ? 0.25f : 0.35f + 0.16f * static_cast<float>(body.system) + 0.1f * static_cast<float>(body.orbit);
        go(look.grown, shows(body) && opened_ > turn ? 1.0f : 0.0f, 6.5f);
        go(look.lit, wanted(static_cast<int>(i)), 7.0f);
        const bool asked = body.record.id == selected_id_ || static_cast<int>(i) == hovered_;
        go(look.named, look.room && (look.lit > 0.5f || asked || body.superseded) ? 1.0f : 0.0f, 9.0f);
    }
    for (size_t i = 0; i < universe_.systems.size(); ++i) {
        const auto& members = universe_.systems[i].bodies;
        const bool there = std::any_of(members.begin(), members.end(), [&](int body) { return shows(universe_.bodies[static_cast<size_t>(body)]); });
        go(system_grown_[i], there && opened_ > 0.1f + 0.16f * static_cast<float>(i) ? 1.0f : 0.0f, 5.5f);
        const bool away = focused_ >= 0 && focused_ != static_cast<int>(i);
        go(system_lit_[i], away ? 0.14f : searching_ || (conflict_ >= 0 && focused_ < 0) ? 0.3f : 1.0f, 7.0f);
    }
}

bool MemoryUniverse::advance(double delta, bool reduce_motion) {
    if (reduce_motion) return false;
    const float step = static_cast<float>(std::clamp(delta, 0.0, 0.1));
    time_ += step;
    ease(step);
    // Every frame of the screen: held to 30 a second it beat against the display's own pace, and stuttered.
    return true;
}

// ---- Where things are ---------------------------------------------------------------------------

float MemoryUniverse::sway(int index, float radius) const {
    return std::min(0.05f, 3.5f / std::max(1.0f, radius * zoom_)) * std::sin(static_cast<float>(time_) * 0.5f + phases_[static_cast<size_t>(index)]);
}

MemoryUniverse::Point MemoryUniverse::place(int index, bool resting) const {
    const auto& body = universe_.bodies[static_cast<size_t>(index)];
    const bool core = body.system < 0;
    const auto* system = core ? nullptr : &universe_.systems[static_cast<size_t>(body.system)];
    const auto& orbits = core ? universe_.core_orbits : system->orbits;
    const float radius = orbits[static_cast<size_t>(body.orbit)];
    // Records sway on their orbits, a few pixels however near the camera is, round where their names stand.
    float angle = body.angle;
    if (!resting) angle += sway(index, radius);
    const float tilt = core ? -0.12f : system->tilt;
    const float px = std::cos(angle) * radius, py = std::sin(angle) * radius * kUniverseFlat;
    return {(core ? 0.0f : system->x) + px * std::cos(tilt) - py * std::sin(tilt), (core ? 0.0f : system->y) + px * std::sin(tilt) + py * std::cos(tilt), std::sin(angle)};
}

MemoryUniverse::Point MemoryUniverse::screen(float x, float y) const {
    return {(width_ - shown_right_) * 0.5f + (x - x_) * zoom_, top_ + (height_ - top_ - bottom_) * 0.5f + (y - y_) * zoom_};
}

MemoryUniverse::Point MemoryUniverse::goal(float x, float y) const {
    return {(width_ - right_) * 0.5f + (x - to_x_) * to_zoom_, top_ + (height_ - top_ - bottom_) * 0.5f + (y - to_y_) * to_zoom_};
}

float MemoryUniverse::size(int index, float depth, float zoom) const {
    const auto kind = universe_.bodies[static_cast<size_t>(index)].kind;
    const float base = kind == UniverseKind::Rule ? 7.5f : kind == UniverseKind::Run ? 4.6f : 4.8f;
    return base * std::pow(zoom, 0.75f) * (1.0f + 0.15f * depth);
}

// Gives each name a side where it covers nothing. What matters most chooses first; a name without
// room waits until it is pointed at, or until the camera is nearer.
void MemoryUniverse::set_names(Rid) {
    names_dirty_ = false;
    struct Box { float x, y, w, h; };
    std::vector<Box> taken;
    const auto free = [&](const Box& box) {
        if (box.x < 10.0f || box.x + box.w > width_ - right_ - 10.0f || box.y < top_ - 14.0f || box.y + box.h > height_ - bottom_ + 8.0f) return false;
        return std::none_of(taken.begin(), taken.end(), [&](const Box& other) {
            return box.x < other.x + other.w && other.x < box.x + box.w && box.y < other.y + other.h && other.y < box.y + box.h;
        });
    };
    // The workspace, the suns and their names, and every body are there before any name.
    const auto core = goal(0.0f, 0.0f);
    const float hole = 34.0f * std::pow(to_zoom_, 0.75f);
    taken.push_back({core.x - hole * 2.0f, core.y - hole, hole * 4.0f, hole * 2.0f});
    const float named = text_width(font_, kPartSize, name_);
    taken.push_back({core.x - named * 0.5f - 4.0f, core.y + (universe_.core_orbits.empty() ? hole + 4.0f : universe_.core_orbits.back() * kUniverseFlat * to_zoom_) + 10.0f, named + 8.0f, 26.0f});
    for (size_t i = 0; i < universe_.systems.size(); ++i) {
        const auto& system = universe_.systems[i];
        const auto sun = goal(system.x, system.y);
        const float r = 15.0f * std::pow(to_zoom_, 0.75f);
        taken.push_back({sun.x - r, sun.y - r, r * 2.0f, r * 2.0f});
        const float wide = text_width(font_, kPartSize, system.name);
        taken.push_back({sun.x - wide * 0.5f - 4.0f, sun.y + system.reach() * kUniverseFlat * to_zoom_ + 10.0f, wide + 8.0f, 26.0f});
    }
    std::vector<int> order;
    for (size_t i = 0; i < looks_.size(); ++i) {
        const auto spot = place(static_cast<int>(i), true);
        const auto at = goal(spot.x, spot.y);
        const float r = size(static_cast<int>(i), spot.depth, to_zoom_) + 3.0f;
        if (shows(universe_.bodies[i])) taken.push_back({at.x - r, at.y - r, r * 2.0f, r * 2.0f});
        order.push_back(static_cast<int>(i));
    }
    const auto weight = [&](int index) {
        const auto& body = universe_.bodies[static_cast<size_t>(index)];
        if (body.record.id == selected_id_ || index == hovered_) return -2;
        if (conflict_ >= 0 && (index == universe_.links[static_cast<size_t>(conflict_)].from || index == universe_.links[static_cast<size_t>(conflict_)].to)) return -2;
        return static_cast<int>(body.kind) + (body.superseded ? 4 : 0);
    };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return weight(a) < weight(b); });
    const float room = std::clamp(172.0f * std::sqrt(to_zoom_), 140.0f, 230.0f);
    for (const int index : order) {
        auto& look = looks_[static_cast<size_t>(index)];
        const auto& body = universe_.bodies[static_cast<size_t>(index)];
        look.room = false;
        if (!shows(body) || (wanted(index) < 0.3f && index != hovered_)) continue;
        auto name = body.record.name;
        // A file is known by its last folder and name; the card says the rest.
        if (body.kind == UniverseKind::File) if (const auto last = name.rfind('/'); last != std::string::npos) if (const auto before = name.rfind('/', last - 1); before != std::string::npos && name.find(' ') == std::string::npos) name = name.substr(before + 1);
        look.lines = wrapped(name, kNameSize, room);
        look.text_width = 0.0f;
        for (const auto& text : look.lines) look.text_width = std::max(look.text_width, text_width(R_INVALID_ID, kNameSize, text));
        const auto spot = place(index, true);
        const auto at = goal(spot.x, spot.y);
        const float r = size(index, spot.depth, to_zoom_) * (body.record.id == selected_id_ ? (body.kind == UniverseKind::Rule ? 2.35f : 1.9f) : body.kind == UniverseKind::Rule ? 2.1f : 1.0f) + (body.record.id == selected_id_ ? 13.0f : 7.0f);   // clear of the ring round the chosen one
        const float w = look.text_width, h = 17.0f * static_cast<float>(look.lines.size());
        const float sun_x = body.system < 0 ? core.x : goal(universe_.systems[static_cast<size_t>(body.system)].x, 0.0f).x;
        const bool outward = at.x >= sun_x;
        const int sides[4] = {outward ? 0 : 1, outward ? 1 : 0, spot.depth < 0.0f ? 2 : 3, spot.depth < 0.0f ? 3 : 2};
        for (const int side : sides) {
            const Box box = side == 0 ? Box{at.x + r, at.y - h * 0.5f, w, h} : side == 1 ? Box{at.x - r - w, at.y - h * 0.5f, w, h}
                : side == 2 ? Box{at.x - w * 0.5f, at.y - r - h, w, h} : Box{at.x - w * 0.5f, at.y + r, w, h};
            if (!free(box)) continue;
            look.side = side;
            look.room = true;
            taken.push_back({box.x - 3.0f, box.y, box.w + 6.0f, box.h});
            break;
        }
        if (!look.room && weight(index) == -2) { look.side = outward && at.x + r + w < width_ - right_ ? 0 : 1; look.room = true; }
    }
}

int MemoryUniverse::hit(float x, float y) const {
    int best = -1;
    float nearest = 1e9f;
    for (size_t i = 0; i < looks_.size(); ++i) {
        const auto& look = looks_[i];
        if (look.grown < 0.5f || look.lit < 0.12f) continue;
        const auto spot = place(static_cast<int>(i), false);
        const auto at = screen(spot.x, spot.y);
        const float reach = size(static_cast<int>(i), spot.depth, zoom_) + 9.0f;
        const float away = std::hypot(x - at.x, y - at.y);
        if (away <= reach && away < nearest) { nearest = away; best = static_cast<int>(i); }
        if (best < 0 && look.named > 0.5f && x >= look.label[0] && x <= look.label[0] + look.label[2] && y >= look.label[1] && y <= look.label[1] + look.label[3]) best = static_cast<int>(i);
    }
    return best;
}

int MemoryUniverse::hit_system(float x, float y) const {
    for (size_t i = 0; i < universe_.systems.size(); ++i) {
        if (system_grown_[i] < 0.5f) continue;
        const auto& system = universe_.systems[i];
        const auto sun = screen(system.x, system.y);
        if (std::hypot(x - sun.x, y - sun.y) <= 15.0f * std::pow(zoom_, 0.75f) + 10.0f) return static_cast<int>(i);
        const float name_y = sun.y + system.reach() * kUniverseFlat * zoom_ + 10.0f, wide = text_width(font_, kPartSize, system.name);
        if (std::abs(x - sun.x) <= wide * 0.5f + 8.0f && y >= name_y && y <= name_y + 28.0f) return static_cast<int>(i);
        // From afar the whole system opens it.
        const float dx = (x - sun.x) / (system.reach() * zoom_ + 12.0f), dy = (y - sun.y) / (system.reach() * kUniverseFlat * zoom_ + 12.0f);
        if (focused_ < 0 && dx * dx + dy * dy <= 1.0f) return static_cast<int>(i);
    }
    return -1;
}

void MemoryUniverse::zoom_at(float x, float y, float factor) {
    const float next = std::clamp(zoom_ * factor, 0.3f, 3.6f);
    const float middle_x = (width_ - shown_right_) * 0.5f, middle_y = top_ + (height_ - top_ - bottom_) * 0.5f;
    const float world_x = (x - middle_x) / zoom_ + x_, world_y = (y - middle_y) / zoom_ + y_;
    zoom_ = to_zoom_ = next;
    x_ = to_x_ = world_x - (x - middle_x) / next;
    y_ = to_y_ = world_y - (y - middle_y) / next;
    own_view_ = true;
    names_dirty_ = true;
}

// ---- Drawing ------------------------------------------------------------------------------------

void MemoryUniverse::draw_body(Rid widget, RPainter* painter, int index) const {
    const auto& body = universe_.bodies[static_cast<size_t>(index)];
    const auto& look = looks_[static_cast<size_t>(index)];
    if (look.grown < 0.01f) return;
    const auto spot = place(index, false);
    const auto at = screen(spot.x, spot.y);
    const float grown = smooth(look.grown) * (1.0f + 0.3f * std::sin(pi * std::clamp(look.grown, 0.0f, 1.0f)));
    const float r = size(index, spot.depth, zoom_) * grown;
    if (at.x < -80.0f || at.x > width_ + 80.0f || at.y < -80.0f || at.y > height_ + 80.0f) return;
    const bool clash = !searching_ && std::any_of(universe_.links.begin(), universe_.links.end(), [&](const auto& link) { return link.conflict && (link.from == index || link.to == index); });
    const bool selected = body.record.id == selected_id_, hovered = index == hovered_;
    const auto accent = color(widget, clash ? R_COLOR_WARNING : R_COLOR_ACCENT);
    const auto text = color(widget, R_COLOR_TEXT), muted = color(widget, R_COLOR_TEXT_DISABLED);
    const auto ground = color(Rwindow_get_content(Rwidget_get_window(widget)), R_COLOR_WINDOW);
    const bool light = text.r + text.g + text.b < 1.5f;
    const Color white{1.0f, 1.0f, 1.0f, 1.0f}, black{0.0f, 0.0f, 0.0f, 1.0f};
    const float alpha = look.lit;
    float sun_x = 0.0f, sun_y = 0.0f;
    if (body.system >= 0) { sun_x = universe_.systems[static_cast<size_t>(body.system)].x; sun_y = universe_.systems[static_cast<size_t>(body.system)].y; }
    const float to_sun_x = sun_x - spot.x, to_sun_y = sun_y - spot.y;

    if (hovered || selected) glow(painter, at.x, at.y, r * 4.2f + 10.0f, with(accent, 0.34f * alpha));
    switch (body.kind) {
    case UniverseKind::Rule: {
        glow(painter, at.x, at.y, r * 3.0f, with(accent, (light ? 0.22f : 0.34f) * alpha));
        const float ring_x = r * 1.95f, ring_y = ring_x * 0.34f, lean = -0.35f, thick = std::max(1.1f, r * 0.17f);
        arc(painter, at.x, at.y, ring_x, ring_y, lean, false, thick, with(accent, 0.6f * alpha));
        sphere(painter, at.x, at.y, r, to_sun_x, to_sun_y, mix(accent, white, light ? 0.45f : 0.72f), mix(accent, black, light ? 0.25f : 0.35f), alpha);
        arc(painter, at.x, at.y, ring_x, ring_y, lean, true, thick, with(accent, 0.95f * alpha));
        break;
    }
    case UniverseKind::Fact:
        if (clash) glow(painter, at.x, at.y, r * 3.4f, with(accent, 0.4f * alpha));
        sphere(painter, at.x, at.y, r, to_sun_x, to_sun_y, clash ? mix(accent, white, 0.5f) : mix(muted, light ? white : text, 0.45f), clash ? mix(accent, black, 0.3f) : mix(muted, light ? muted : black, 0.5f), alpha);
        break;
    case UniverseKind::File:
        circle(painter, at.x, at.y, r, with(Color{ground.r, ground.g, ground.b, 1.0f}, 0.75f * alpha));
        ring(painter, at.x, at.y, r, std::max(1.3f, r * 0.28f), with(clash ? accent : mix(muted, text, 0.25f), alpha));
        break;
    case UniverseKind::Run: {
        // A comet: its tail lies along the orbit it came by.
        const auto tail = with(mix(accent, text, 0.35f), alpha);
        const auto& orbits = body.system < 0 ? universe_.core_orbits : universe_.systems[static_cast<size_t>(body.system)].orbits;
        const float radius = orbits[static_cast<size_t>(body.orbit)], tilt = body.system < 0 ? -0.12f : universe_.systems[static_cast<size_t>(body.system)].tilt;
        const float head = body.angle + sway(index, radius);
        Point last = at;
        for (int i = 1; i <= 16; ++i) {
            const float a = head - 0.034f * static_cast<float>(i) * 48.0f / std::max(48.0f, radius) * 2.4f;
            const float px = std::cos(a) * radius, py = std::sin(a) * radius * kUniverseFlat;
            const auto next = screen(sun_x + px * std::cos(tilt) - py * std::sin(tilt), sun_y + px * std::sin(tilt) + py * std::cos(tilt));
            const float fade = 1.0f - static_cast<float>(i) / 17.0f;
            line(painter, last.x, last.y, next.x, next.y, std::max(0.8f, r * 0.9f * fade), with(tail, 0.75f * fade * fade * grown));
            last = next;
        }
        glow(painter, at.x, at.y, r * 2.8f, with(tail, 0.4f));
        circle(painter, at.x, at.y, r * 0.85f, with(light ? accent : mix(accent, white, 0.75f), alpha));
        break;
    }
    }
    if (selected) ring(painter, at.x, at.y, r * (body.kind == UniverseKind::Rule ? 2.35f : 1.9f) + 5.0f, 1.5f, with(text, 0.9f));
    // New here: it rings until it is three days old.
    const auto now = moment_ > 0 ? moment_ : static_cast<std::int64_t>(std::time(nullptr));
    if (body.at > 0 && now - body.at < static_cast<std::int64_t>(kFresh) && !searching_ && alpha > 0.5f && look.grown > 0.9f) {
        const float beat = std::fmod(static_cast<float>(time_) * 0.42f + static_cast<float>(hash(body.record.id) % 100) / 100.0f, 1.0f);
        const float out = 1.0f - std::pow(1.0f - beat, 3.0f);
        ring(painter, at.x, at.y, r * 1.4f + (r * 1.6f + 8.0f) * out, 1.3f, with(accent, (1.0f - beat) * 0.8f));
    }
}

void MemoryUniverse::paint(Rid widget, RPainter* painter, float width, float height) {
    if (width != width_ || height != height_) {
        width_ = width;
        height_ = height;
        names_dirty_ = true;
        if (!own_view_) { aim(); if (fitted_) { x_ = to_x_; y_ = to_y_; zoom_ = to_zoom_; } }
    }
    const bool still = Raccessibility_get_reduce_motion() != 0;
    if (!fitted_) {
        fitted_ = true;
        aim();
        // It opens from a little further away, and comes nearer.
        x_ = to_x_;
        y_ = to_y_;
        zoom_ = to_zoom_ * (still ? 1.0f : 0.82f);
        shown_right_ = right_;
        opened_ = 0.0f;
    }
    if (names_dirty_) set_names(widget);
    if (still) ease(-1.0f);
    // What is out of the page stays out of it: the sidebar is beside.
    Rdraw_push_clip_rect(painter, 0.0f, 0.0f, width, height);
    const auto text = color(widget, R_COLOR_TEXT), muted = color(widget, R_COLOR_TEXT_DISABLED), accent = color(widget, R_COLOR_ACCENT);
    const auto warning = color(widget, R_COLOR_WARNING);
    const bool light = text.r + text.g + text.b < 1.5f, glass = canvas_uses_glass(widget);
    const Color white{1.0f, 1.0f, 1.0f, 1.0f};
    if (glass) {
        // Glass shows what is behind the window: a veil keeps the sky dark enough to read names on.
        const auto palette = canvas_palette(widget, true);
        Rdraw_rect(painter, 0.0f, 0.0f, width, height, 0.0f, palette.ground[0] * 0.6f, palette.ground[1] * 0.6f, palette.ground[2] * 0.6f, 0.55f);
    }
    const float clock = static_cast<float>(time_);

    // The sky: three depths, each moving a little with the camera.
    const auto wrap = [](float value, float size) { value = std::fmod(value, size); return value < 0.0f ? value + size : value; };
    static const auto seeds = [] {
        std::array<uint32_t, 190> all{};
        for (size_t i = 0; i < all.size(); ++i) all[i] = hash("sky:" + std::to_string(i));
        return all;
    }();
    for (int i = 0; i < 190; ++i) {
        const uint32_t seed = seeds[static_cast<size_t>(i)];
        const float depth = 0.03f + 0.05f * static_cast<float>(i % 3);
        const float sx = wrap(static_cast<float>(seed % 10'000) / 10'000.0f * width - x_ * depth * zoom_, width);
        const float sy = wrap(static_cast<float>((seed / 10'000) % 10'000) / 10'000.0f * height - y_ * depth * zoom_, height);
        // Denser along a band across the sky.
        const float band = std::abs((sy / height - 0.5f) + (sx / width - 0.5f) * 0.35f);
        if (band > 0.2f && i % 2 == 0) continue;
        const float twinkle = i % 5 == 0 ? 0.6f + 0.4f * std::sin(clock * 0.9f + static_cast<float>(seed % 628) / 100.0f) : 1.0f;
        circle(painter, sx, sy, 0.5f + 0.3f * static_cast<float>(seed % 4), with(text, (0.1f + 0.06f * static_cast<float>((seed >> 8) % 6)) * twinkle));
    }

    const auto core = screen(0.0f, 0.0f);
    const float scale = std::pow(zoom_, 0.75f), hole = 28.0f * scale;
    const float core_lit = focused_ >= 0 ? 0.25f : searching_ ? 0.4f : 1.0f;

    // What ties each part to the workspace.
    for (size_t i = 0; i < universe_.systems.size(); ++i) {
        const auto& system = universe_.systems[i];
        const auto sun = screen(system.x, system.y);
        const float cx = (core.x + sun.x) * 0.5f, cy = (core.y + sun.y) * 0.5f + 26.0f * zoom_;
        const int dots = std::clamp(static_cast<int>(std::hypot(sun.x - core.x, sun.y - core.y) / 9.0f), 8, 90);
        for (int dot = 1; dot < dots; ++dot) {
            const float t = static_cast<float>(dot) / static_cast<float>(dots);
            if (t > system_grown_[i]) break;
            const auto [px, py] = bend(core.x, core.y, sun.x, sun.y, cx, cy, t);
            circle(painter, px, py, 0.8f, with(muted, 0.42f * system_lit_[i]));
        }
    }

    const auto orbit_ink = mix(muted, accent, 0.12f);
    const auto behind = [&](int system, bool near) {
        for (size_t i = 0; i < looks_.size(); ++i) {
            if (universe_.bodies[i].system != system) continue;
            if ((place(static_cast<int>(i), false).depth >= 0.0f) == near) draw_body(widget, painter, static_cast<int>(i));
        }
    };
    const auto used = [&](int system, size_t orbit) {
        float most = 0.0f;
        for (size_t i = 0; i < looks_.size(); ++i) if (universe_.bodies[i].system == system && universe_.bodies[i].orbit == static_cast<int>(orbit)) most = std::max(most, looks_[i].grown);
        return most;
    };

    // The workspace, in the middle of it all.
    for (size_t i = 0; i < universe_.core_orbits.size(); ++i) arc(painter, core.x, core.y, universe_.core_orbits[i] * zoom_, universe_.core_orbits[i] * zoom_ * kUniverseFlat, -0.12f, false, 1.0f, with(orbit_ink, 0.3f * core_lit * used(-1, i)));
    behind(-1, false);
    glow(painter, core.x, core.y, hole * 4.2f, with(accent, (light ? 0.14f : 0.3f) * core_lit));
    const float lean = -0.14f + 0.03f * std::sin(clock * 0.23f);
    const float bands[3][3] = {{2.9f, 1.0f, 0.35f}, {2.45f, 1.2f, 0.55f}, {2.05f, 2.0f, 0.95f}};
    for (const auto& band : bands) arc(painter, core.x, core.y, hole * band[0], hole * band[0] * 0.2f, lean, false, band[1], with(accent, band[2] * 0.75f * core_lit));
    for (int i = 0; i < 22; ++i) {
        const float a = clock * (0.3f + 0.025f * static_cast<float>(i % 5)) + static_cast<float>(i) * 2.39996f, reach = hole * (1.75f + 0.17f * static_cast<float>(i % 8));
        const float px = std::cos(a) * reach, py = std::sin(a) * reach * 0.2f;
        if (std::sin(a) < 0.0f) circle(painter, core.x + px * std::cos(lean) - py * std::sin(lean), core.y + px * std::sin(lean) + py * std::cos(lean), 1.0f * scale, with(accent, 0.55f * core_lit));
    }
    circle(painter, core.x, core.y, hole, Color{light ? 0.10f : 0.018f, light ? 0.15f : 0.025f, light ? 0.13f : 0.04f, std::max(core_lit, 0.5f)});
    ring(painter, core.x, core.y, hole, 1.5f, with(accent, 0.95f * core_lit));
    // The whole sky is one control: its focus shows on the workspace, not as a frame round the page.
    if (Rwidget_is_focus_visible(widget) && selected_id_.empty()) ring(painter, core.x, core.y, hole + 7.0f, 1.5f, with(color(widget, R_COLOR_FOCUS), 0.9f));
    for (const auto& band : bands) arc(painter, core.x, core.y, hole * band[0], hole * band[0] * 0.2f, lean, true, band[1] * 1.1f, with(accent, band[2] * core_lit));
    for (size_t i = 0; i < universe_.core_orbits.size(); ++i) arc(painter, core.x, core.y, universe_.core_orbits[i] * zoom_, universe_.core_orbits[i] * zoom_ * kUniverseFlat, -0.12f, true, 1.0f, with(orbit_ink, 0.6f * core_lit * used(-1, i)));

    // The parts, the far ones first.
    std::vector<size_t> far;
    for (size_t i = 0; i < universe_.systems.size(); ++i) far.push_back(i);
    std::sort(far.begin(), far.end(), [&](size_t a, size_t b) { return universe_.systems[a].y < universe_.systems[b].y; });
    const Color sun_ink = light ? Color{0.84f, 0.60f, 0.16f, 1.0f} : Color{1.0f, 0.95f, 0.86f, 1.0f}, sun_glow = light ? Color{0.89f, 0.66f, 0.30f, 1.0f} : Color{1.0f, 0.88f, 0.70f, 1.0f};
    for (const auto i : far) {
        const auto& system = universe_.systems[i];
        const float grown = smooth(system_grown_[i]), lit = system_lit_[i];
        if (grown < 0.01f) continue;
        const auto sun = screen(system.x, system.y);
        for (size_t orbit = 0; orbit < system.orbits.size(); ++orbit) {
            const float r = system.orbits[orbit] * zoom_ * (0.85f + 0.15f * grown);
            arc(painter, sun.x, sun.y, r, r * kUniverseFlat, system.tilt, false, 1.0f, with(orbit_ink, 0.36f * lit * used(static_cast<int>(i), orbit)));
        }
        behind(static_cast<int>(i), false);
        const bool near = static_cast<int>(i) == hovered_system_;
        const float breath = 1.0f + 0.03f * std::sin(clock * 0.8f + static_cast<float>(i) * 1.7f), r = 12.5f * scale * grown;
        glow(painter, sun.x, sun.y, r * 4.4f * breath, with(sun_glow, (light ? 0.34f : 0.42f) * lit * (near ? 1.5f : 1.0f)));
        circle(painter, sun.x, sun.y, r, with(sun_ink, std::max(lit, 0.12f)));
        if (!light) circle(painter, sun.x, sun.y, r * 0.62f, with(white, 0.5f * lit));
        for (size_t orbit = 0; orbit < system.orbits.size(); ++orbit) {
            const float radius = system.orbits[orbit] * zoom_ * (0.85f + 0.15f * grown);
            arc(painter, sun.x, sun.y, radius, radius * kUniverseFlat, system.tilt, true, 1.0f, with(orbit_ink, 0.75f * lit * used(static_cast<int>(i), orbit)));
        }
        behind(static_cast<int>(i), true);
    }
    behind(-1, true);

    // Links: those of the record chosen or pointed at, and every disagreement.
    const int chosen = hovered_ >= 0 ? hovered_ : universe_.find(selected_id_);
    for (size_t i = 0; i < universe_.links.size(); ++i) {
        const auto& link = universe_.links[i];
        const bool mine = chosen == link.from || chosen == link.to;
        if ((!mine && !link.conflict) || (searching_ && !mine)) continue;
        const float alive = std::min(looks_[static_cast<size_t>(link.from)].grown, looks_[static_cast<size_t>(link.to)].grown);
        if (alive < 0.5f) continue;
        const auto from = place(link.from, false), to = place(link.to, false);
        const auto a = screen(from.x, from.y), b = screen(to.x, to.y);
        const float away = std::max(1.0f, std::hypot(b.x - a.x, b.y - a.y));
        float cx = (a.x + b.x) * 0.5f, cy = (a.y + b.y) * 0.5f;
        // It bows away from the sun between them, or a line from side to side would cross it.
        const int part = universe_.bodies[static_cast<size_t>(link.from)].system;
        const bool together = part >= 0 && part == universe_.bodies[static_cast<size_t>(link.to)].system;
        const auto sun = together ? screen(universe_.systems[static_cast<size_t>(part)].x, universe_.systems[static_cast<size_t>(part)].y) : Point{cx, cy - 1.0f, 0.0f};
        float nx = -(b.y - a.y) / away, ny = (b.x - a.x) / away;
        // Decided where they rest, so it does not change sides as they sway.
        const auto rest_a = place(link.from, true), rest_b = place(link.to, true);
        const auto ra = screen(rest_a.x, rest_a.y), rb = screen(rest_b.x, rest_b.y);
        const float towards = ((ra.x + rb.x) * 0.5f - sun.x) * nx + ((ra.y + rb.y) * 0.5f - sun.y) * ny;
        if (towards < -0.5f || (std::abs(towards) <= 0.5f && ny < 0.0f)) { nx = -nx; ny = -ny; }
        const float bow = together ? std::min(150.0f, 34.0f * scale + away * 0.42f) : std::min(110.0f, 18.0f + away * 0.2f);
        cx += nx * bow;
        cy += ny * bow;
        const auto ink = link.conflict ? warning : accent;
        const float strength = link.conflict ? (static_cast<int>(i) == conflict_ || mine ? 1.0f : 0.6f) * (focused_ >= 0 && looks_[static_cast<size_t>(link.from)].lit < 0.3f ? 0.2f : 1.0f) : 0.5f;
        const int steps = std::clamp(static_cast<int>(away / 7.0f), 14, 72);
        auto last = bend(a.x, a.y, b.x, b.y, cx, cy, 0.0f);
        for (int step = 1; step <= steps; ++step) {
            const auto next = bend(a.x, a.y, b.x, b.y, cx, cy, static_cast<float>(step) / static_cast<float>(steps));
            if (!link.conflict || step % 2) line(painter, last.first, last.second, next.first, next.second, link.conflict ? 1.6f : 1.3f, with(ink, strength * alive));
            last = next;
        }
        if (link.conflict) continue;
        const float head = std::fmod(clock * 0.45f + static_cast<float>(i) * 0.37f, 1.25f);
        for (int part = 0; part < 8; ++part) {
            const float t = head - static_cast<float>(part) * 0.018f;
            if (t <= 0.0f || t >= 1.0f) continue;
            const auto [px, py] = bend(a.x, a.y, b.x, b.y, cx, cy, t);
            circle(painter, px, py, 2.1f * (1.0f - static_cast<float>(part) / 9.0f), with(mix(ink, white, light ? 0.0f : 0.4f), 1.0f - static_cast<float>(part) / 8.0f));
        }
    }
    // What a search found is one constellation.
    if (searching_ && matches_.size() > 1) {
        std::vector<Point> found;
        for (const int match : matches_) if (looks_[static_cast<size_t>(match)].grown > 0.5f) { const auto spot = place(match, false); found.push_back(screen(spot.x, spot.y)); }
        std::sort(found.begin(), found.end(), [](const auto& one, const auto& other) { return one.x < other.x; });
        for (size_t i = 1; i < found.size(); ++i) line(painter, found[i - 1].x, found[i - 1].y, found[i].x, found[i].y, 1.2f, with(accent, 0.5f));
    }

    // Names last, over everything.
    const auto write = [&](Rid font, float size, float x, float y, const std::string& words, const Color& ink) {
        if (ink.a > 0.02f) Rdraw_text(painter, font, size, std::round(x), std::round(y), words.c_str(), ink.r, ink.g, ink.b, ink.a);
    };
    if (core_lit > 0.5f && !universe_.bodies.empty()) {
        const float reach = universe_.core_orbits.empty() ? hole + 4.0f : universe_.core_orbits.back() * kUniverseFlat * zoom_;
        write(font_, kPartSize, core.x - text_width(font_, kPartSize, name_) * 0.5f, core.y + reach + 12.0f, name_, with(text, core_lit));
    }
    for (size_t i = 0; i < universe_.systems.size(); ++i) {
        const auto& system = universe_.systems[i];
        const auto sun = screen(system.x, system.y);
        const float wide = text_width(font_, kPartSize, system.name);
        write(font_, kPartSize, sun.x - wide * 0.5f, sun.y + system.reach() * kUniverseFlat * zoom_ + 12.0f, system.name, with(static_cast<int>(i) == hovered_system_ ? mix(text, accent, 0.5f) : text, smooth(system_grown_[i]) * (system_lit_[i] > 0.9f ? 1.0f : system_lit_[i] * 0.9f)));
    }
    for (size_t i = 0; i < looks_.size(); ++i) {
        auto& look = looks_[i];
        if (look.named < 0.02f || look.lines.empty()) continue;
        const auto& body = universe_.bodies[i];
        // Where the record rests: a name that followed its sway would step from pixel to pixel.
        const auto spot = place(static_cast<int>(i), true);
        const auto at = screen(spot.x, spot.y);
        const float r = size(static_cast<int>(i), spot.depth, zoom_) * (body.record.id == selected_id_ ? (body.kind == UniverseKind::Rule ? 2.35f : 1.9f) : body.kind == UniverseKind::Rule ? 2.1f : 1.0f) + (body.record.id == selected_id_ ? 13.0f : 7.0f);   // clear of the ring round the chosen one
        const float h = 17.0f * static_cast<float>(look.lines.size());
        const float x = look.side == 0 ? at.x + r : look.side == 1 ? at.x - r - look.text_width : at.x - look.text_width * 0.5f;
        const float y = look.side < 2 ? at.y - h * 0.5f : look.side == 2 ? at.y - r - h : at.y + r;
        look.label[0] = x; look.label[1] = y; look.label[2] = look.text_width; look.label[3] = h;
        const bool bright = body.kind == UniverseKind::Rule || body.record.id == selected_id_ || static_cast<int>(i) == hovered_;
        const auto ink = with(bright ? text : mix(muted, text, 0.4f), look.named * look.grown * std::max(look.lit, 0.5f));
        for (size_t row = 0; row < look.lines.size(); ++row) {
            const float w = text_width(R_INVALID_ID, kNameSize, look.lines[row]);
            const float shift = look.side == 1 ? look.text_width - w : look.side >= 2 ? (look.text_width - w) * 0.5f : 0.0f;
            write(R_INVALID_ID, kNameSize, x + shift, y + 17.0f * static_cast<float>(row), look.lines[row], ink);
        }
    }

    if (universe_.bodies.empty()) {
        centered_text(painter, core.x, core.y + 92.0f, "Nothing is remembered yet", 18.0f, text);
        centered_text(painter, core.x, core.y + 122.0f, "Let a task change files and accept what it learned, or ask the Captain to remember something.", 13.0f, muted);
    }
    Rdraw_pop_clip_rect(painter);
}

int MemoryUniverse::event(Rid widget, const REvent* event) {
    switch (event->type) {
    case R_EVENT_MOUSE_DOWN:
        Rwidget_focus(widget);
        if (event->button != R_MOUSE_LEFT) return R_TRUE;
        tracking_ = true;
        dragging_ = false;
        down_x_ = event->local_x;
        down_y_ = event->local_y;
        return R_TRUE;
    case R_EVENT_MOUSE_MOVE:
        if (tracking_) {
            const float dx = event->local_x - down_x_;
            const float dy = event->local_y - down_y_;
            if (dx * dx + dy * dy > 12.0f) dragging_ = true;
            if (dragging_) {
                x_ = to_x_ = x_ - event->delta_x / zoom_;
                y_ = to_y_ = y_ - event->delta_y / zoom_;
                to_zoom_ = zoom_;
                own_view_ = true;
                Rwidget_set_cursor(widget, R_CURSOR_MOVE);
                Rwidget_invalidate(widget);
            }
            return R_TRUE;
        } else {
            const int next = hit(event->local_x, event->local_y);
            const int part = next >= 0 ? -1 : hit_system(event->local_x, event->local_y);
            if (next != hovered_ || part != hovered_system_) {
                // A name that had no room shows while its record is pointed at.
                if ((next >= 0 && !looks_[static_cast<size_t>(next)].room) || (hovered_ >= 0 && hovered_ < static_cast<int>(looks_.size()))) names_dirty_ = true;
                hovered_ = next;
                hovered_system_ = part;
                Rwidget_invalidate(widget);
            }
            Rwidget_set_cursor(widget, hovered_ >= 0 || (hovered_system_ >= 0 && hovered_system_ != focused_) ? R_CURSOR_HAND : R_CURSOR_ARROW);
        }
        return R_TRUE;
    case R_EVENT_MOUSE_UP:
        if (event->button != R_MOUSE_LEFT) return R_TRUE;
        if (tracking_ && !dragging_) {
            const int body = hit(event->local_x, event->local_y);
            const int part = body >= 0 ? -1 : hit_system(event->local_x, event->local_y);
            if (body >= 0) select(universe_.bodies[static_cast<size_t>(body)].record.id);
            else if (part >= 0 && part != focused_) { selected_id_.clear(); conflict_ = -1; focus(part); }
            // Beside everything: the record is let go first, then the part.
            else if (part < 0 && (!selected_id_.empty() || conflict_ >= 0)) { selected_id_.clear(); conflict_ = -1; names_dirty_ = true; }
            else if (part < 0 && focused_ >= 0) focus(-1);
        } else if (dragging_) names_dirty_ = true;
        tracking_ = false;
        dragging_ = false;
        hovered_ = hit(event->local_x, event->local_y);
        Rwidget_set_cursor(widget, hovered_ >= 0 ? R_CURSOR_HAND : R_CURSOR_ARROW);
        Rwidget_invalidate(widget);
        return R_TRUE;
    case R_EVENT_MOUSE_WHEEL:
        // A trackpad swipe moves the view (pinch zooms, see App::pump); a mouse wheel, or Ctrl/Cmd
        // with the trackpad, zooms at the pointer.
        if (platform::precise_scrolling() && !(event->modifiers & (R_MOD_CTRL | R_MOD_SUPER))) {
            x_ = to_x_ = x_ - event->wheel_x * platform::kWheelLine / zoom_;   // (as far as the fingers went)
            y_ = to_y_ = y_ - event->wheel_y * platform::kWheelLine / zoom_;
            own_view_ = true;
            names_dirty_ = true;
        } else {
            zoom_at(event->local_x, event->local_y, std::exp(event->wheel_y * 0.12f));
        }
        Rwidget_invalidate(widget);
        return R_TRUE;
    case R_EVENT_MOUSE_LEAVE:
        if (!tracking_) {
            hovered_ = hovered_system_ = -1;
            Rwidget_invalidate(widget);
        }
        return tracking_ ? R_TRUE : R_FALSE;
    case R_EVENT_KEY_DOWN: {
        const auto slide = [&](float dx, float dy) { to_x_ += dx / zoom_; to_y_ += dy / zoom_; own_view_ = true; names_dirty_ = true; };
        if (event->key == R_KEY_C && !(event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER))) recenter();
        else if (event->key == R_KEY_0) { selected_id_.clear(); conflict_ = -1; fit(); }
        else if (event->key == R_KEY_EQUAL || event->key == R_KEY_KP_ADD) zoom_at((width_ - right_) * 0.5f, height_ * 0.5f, 1.15f);
        else if (event->key == R_KEY_MINUS || event->key == R_KEY_KP_SUBTRACT) zoom_at((width_ - right_) * 0.5f, height_ * 0.5f, 1.0f / 1.15f);
        else if (event->key == R_KEY_LEFT) slide(-60.0f, 0.0f);
        else if (event->key == R_KEY_RIGHT) slide(60.0f, 0.0f);
        else if (event->key == R_KEY_UP) slide(0.0f, -60.0f);
        else if (event->key == R_KEY_DOWN) slide(0.0f, 60.0f);
        else if ((event->key == R_KEY_PAGE_DOWN || event->key == R_KEY_PAGE_UP) && !universe_.bodies.empty()) {
            // The keyboard's way to choose: the next or the previous record, part after part.
            std::vector<int> order;
            for (const auto& system : universe_.systems) order.insert(order.end(), system.bodies.begin(), system.bodies.end());
            for (size_t i = 0; i < universe_.bodies.size(); ++i) if (universe_.bodies[i].system < 0) order.push_back(static_cast<int>(i));
            order.erase(std::remove_if(order.begin(), order.end(), [&](int body) { return !shows(universe_.bodies[static_cast<size_t>(body)]) || (searching_ && std::find(matches_.begin(), matches_.end(), body) == matches_.end()); }), order.end());
            if (order.empty()) return R_TRUE;
            const int count = static_cast<int>(order.size()), step = event->key == R_KEY_PAGE_DOWN ? 1 : -1;
            const auto found = std::find(order.begin(), order.end(), universe_.find(selected_id_));
            const int at = found == order.end() ? (step > 0 ? 0 : count - 1) : (static_cast<int>(found - order.begin()) + step + count) % count;
            select(universe_.bodies[static_cast<size_t>(order[static_cast<size_t>(at)])].record.id);
        }
        else if (event->key == R_KEY_ESCAPE && (!selected_id_.empty() || conflict_ >= 0)) { selected_id_.clear(); conflict_ = -1; names_dirty_ = true; }
        else if (event->key == R_KEY_ESCAPE && focused_ >= 0) focus(-1);
        else return R_FALSE;
        Rwidget_invalidate(widget);
        return R_TRUE;
    }
    default:
        return R_FALSE;
    }
}

} // namespace stellar
