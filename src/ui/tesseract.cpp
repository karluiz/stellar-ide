#include "tesseract.hpp"

#include "memory.hpp"
#include "platform.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <utility>
#include <limits>
#include <string>
#include <string_view>

namespace stellar {
namespace {

using Color = TesseractColor;

Color theme_color(Rid widget, RColorRole role, float alpha = 1.0f) {
    Color value;
    Rwidget_get_color(widget, role, &value.r, &value.g, &value.b, &value.a);
    value.a *= alpha;
    return value;
}

float luminance(const Color& value) {
    const auto channel = [](float c) { return c <= 0.03928f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * channel(value.r) + 0.7152f * channel(value.g) + 0.0722f * channel(value.b);
}

float contrast(const Color& a, const Color& b) {
    const float la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f);
}

// `tone` moved toward `text` as far as it takes to read at 4.5:1 on `ground`.
Color readable_on(const Color& tone, const Color& text, const Color& ground) {
    Color value = tone;
    value.a = 1.0f;
    for (int step = 1; step <= 10 && contrast(value, ground) < 4.5f; ++step) {
        const float t = static_cast<float>(step) / 10.0f;
        value = Color{tone.r + (text.r - tone.r) * t, tone.g + (text.g - tone.g) * t, tone.b + (text.b - tone.b) * t, 1.0f};
    }
    return value;
}

std::uint32_t hash_text(const std::string& value) {
    std::uint32_t result = 2166136261u;
    for (const unsigned char c : value) {
        result ^= c;
        result *= 16777619u;
    }
    return result;
}

Color mix_color(const Color& from, const Color& to, float amount, float alpha) {
    return {from.r + (to.r - from.r) * amount, from.g + (to.g - from.g) * amount,
            from.b + (to.b - from.b) * amount, alpha};
}

void circle(RPainter* painter, float x, float y, float radius, const Color& color) {
    Rdraw_circle(painter, x, y, radius, color.r, color.g, color.b, color.a);
}

void line(RPainter* painter, float x0, float y0, float x1, float y1, float thickness, const Color& color) {
    Rdraw_line(painter, x0, y0, x1, y1, thickness, color.r, color.g, color.b, color.a);
}

Rid font_for(const TesseractNode& node) {
    Rid font = node.font_family == "mono" ? Rfont_get_monospace() : Rfont_get_default();
    int numeric_weight = 400;
    if (!node.font_weight.empty()) {
        if (node.font_weight == "bold" || node.font_weight == "semibold" || node.font_weight == "demibold") numeric_weight = 700;
        else {
            try { numeric_weight = std::stoi(node.font_weight); } catch (const std::exception&) {}
        }
    }
    return numeric_weight >= 600 ? Rfont_get_variant(font, R_FONT_BOLD) : font;
}

float text_width(Rid font, float size, const std::string& text) {
    float width = 0.0f;
    float height = 0.0f;
    Rfont_measure_text(font, size, text.c_str(), &width, &height);
    return width;
}

const TesseractNode* deepest_at(const TesseractNode& node, float x, float y) {
    for (auto it = node.children.rbegin(); it != node.children.rend(); ++it) {
        const auto& bounds = it->bounds;
        if (x >= bounds.x && x <= bounds.x + bounds.width && y >= bounds.y && y <= bounds.y + bounds.height) {
            return deepest_at(*it, x, y);
        }
    }
    return &node;
}

// The face of every empty state's title (App::display_font), given once at start.
Rid g_display_font = R_INVALID_ID;

void centered_text(RPainter* painter, float x, float y, const std::string& text, float size, const Color& color, bool display = false) {
    const auto font = display && Rfont_is_valid(g_display_font) ? g_display_font : Rfont_get_default();
    const float width = text_width(font, size, text);
    Rdraw_text(painter, font, size, x - width * 0.5f, y, text.c_str(), color.r, color.g, color.b, color.a);
}

RCursor cursor_for_edges(int edges) {
    const bool left = edges & 1, right = edges & 2, top = edges & 4, bottom = edges & 8;
    if ((left && top) || (right && bottom)) return R_CURSOR_RESIZE_NWSE;
    if ((right && top) || (left && bottom)) return R_CURSOR_RESIZE_NESW;
    if (left || right) return R_CURSOR_RESIZE_H;
    if (top || bottom) return R_CURSOR_RESIZE_V;
    return R_CURSOR_ARROW;
}

} // namespace

void tesseract_set_display_font(Rid font) { g_display_font = font; }

namespace {

// A gradient is drawn as a small picture of it, stretched to the node (which keeps its rounded
// corners). One per different fill; none when the fill is a plain colour.
Rid gradient_texture(const std::string& fill, const std::map<std::string, std::string>& variables) {
    if (fill.size() < 18 || fill.compare(0, 16, "linear-gradient(") != 0) return R_INVALID_ID;
    static std::map<std::string, Rid> made;
    std::string key = fill;
    for (const auto& [name, value] : variables) if (fill.find("$" + name) != std::string::npos) key += "|" + value;
    if (const auto found = made.find(key); found != made.end()) return found->second;
    const auto gradient = tesseract_gradient(fill, variables);
    Rid texture = R_INVALID_ID;
    if (!gradient.stops.empty()) {
        constexpr int side = 64;
        std::vector<std::uint8_t> pixels(side * side * 4);
        const float radians = gradient.angle * 3.14159265f / 180.0f;
        const float dx = std::sin(radians), dy = -std::cos(radians);
        const float reach = std::abs(dx) + std::abs(dy);
        for (int py = 0; py < side; ++py) {
            for (int px = 0; px < side; ++px) {
                const float u = (static_cast<float>(px) + 0.5f) / side - 0.5f, v = (static_cast<float>(py) + 0.5f) / side - 0.5f;
                const float along = std::clamp((u * dx + v * dy) / reach + 0.5f, 0.0f, 1.0f) * static_cast<float>(gradient.stops.size() - 1);
                const auto from = std::min(static_cast<std::size_t>(along), gradient.stops.size() - 2);
                const float mix = along - static_cast<float>(from);
                const auto& a = gradient.stops[from];
                const auto& b = gradient.stops[from + 1];
                auto* out = &pixels[static_cast<std::size_t>((py * side + px) * 4)];
                out[0] = static_cast<std::uint8_t>(std::lround((a.r + (b.r - a.r) * mix) * 255.0f));
                out[1] = static_cast<std::uint8_t>(std::lround((a.g + (b.g - a.g) * mix) * 255.0f));
                out[2] = static_cast<std::uint8_t>(std::lround((a.b + (b.b - a.b) * mix) * 255.0f));
                out[3] = static_cast<std::uint8_t>(std::lround((a.a + (b.a - a.a) * mix) * 255.0f));
            }
        }
        texture = Rtexture_create_from_pixels(pixels.data(), side, side);
    }
    if (made.size() > 256) {
        for (const auto& [name, old] : made) if (old != R_INVALID_ID) Rtexture_destroy(old);
        made.clear();
    }
    made[key] = texture;
    return texture;
}

// An image node's picture: a file in the workspace (PNG, JPEG or SVG) or SVG written in the node.
// Loaded once and again when the file changes, which is looked at twice a second at most.
Rid picture_texture(const TesseractNode& node, const std::filesystem::path& workspace) {
    struct Entry { Rid texture = R_INVALID_ID; std::filesystem::file_time_type written{}; std::chrono::steady_clock::time_point looked{}; std::size_t sign = 0; };
    static std::map<std::string, Entry> made;
    const auto now = std::chrono::steady_clock::now();
    const auto from_svg = [](const std::string& markup) {
        return markup.empty() ? R_INVALID_ID : Rtexture_create_from_svg(markup.c_str(), markup.size(), 2.0f);
    };
    if (node.src.empty()) {
        if (node.svg.empty()) return R_INVALID_ID;
        auto& entry = made["svg:" + node.id];
        const auto sign = std::hash<std::string>{}(node.svg);
        if (entry.sign != sign) {
            if (entry.texture != R_INVALID_ID) Rtexture_destroy(entry.texture);
            entry.texture = from_svg(node.svg);
            entry.sign = sign;
        }
        return entry.texture;
    }
    std::filesystem::path file = node.src;
    if (file.is_relative()) file = workspace / file;
    auto& entry = made[file.string()];
    if (entry.sign != 0 && now - entry.looked < std::chrono::milliseconds(500)) return entry.texture;
    entry.looked = now;
    std::error_code error;
    const auto written = std::filesystem::last_write_time(file, error);
    if (error) {
        entry.sign = 1;   // (looked for, not there: asked again in half a second)
        return entry.texture;
    }
    if (entry.sign == 2 && written == entry.written) return entry.texture;
    Rid next = R_INVALID_ID;
    auto extension = file.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extension == ".svg") {
        std::ifstream in(file, std::ios::binary);
        next = from_svg(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    } else if (std::filesystem::file_size(file, error) < 40u * 1024u * 1024u && !error) {
        next = Rtexture_create_from_file(file.string().c_str());
    }
    // A file caught half written keeps the picture it had.
    if (next != R_INVALID_ID || entry.texture == R_INVALID_ID) {
        if (entry.texture != R_INVALID_ID && next != R_INVALID_ID) Rtexture_destroy(entry.texture);
        if (next != R_INVALID_ID) entry.texture = next;
    }
    entry.written = written;
    entry.sign = 2;
    return entry.texture;
}

}  // namespace

TesseractCanvas::TesseractCanvas() {
    // Frames are laid out with the same fonts they are painted with.
    document_.set_text_measure([](const TesseractNode& node, float size, const std::string& text) {
        return text_width(font_for(node), size, text);
    });
}

void TesseractCanvas::open(const std::filesystem::path& file) {
    hovered_id_.clear();
    fitted_ = false;
    navigating_ = false;
    fit_width_ = fit_height_ = 0.0f;
    zoom_ = 0.85f;
    pan_x_ = pan_y_ = 40.0f;
    document_.open(file);
    live_ = replaying_ = false;
    marks_.clear();
    crew_.clear();
    takes_.clear();
    // STELLAR_TESSERACT_TAKES: a folder of documents, in name order, taken as the moments of a run
    // that made this one (for the captures, where no agent runs).
    if (const char* folder = std::getenv("STELLAR_TESSERACT_TAKES"); folder && *folder) {
        std::vector<std::filesystem::path> files;
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(folder, error)) files.push_back(entry.path());
        std::sort(files.begin(), files.end());
        for (const auto& one : files) {
            std::ifstream in(one, std::ios::binary);
            takes_.emplace_back(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
    }
}

bool TesseractCanvas::reload_if_changed() {
    // Never under a drag: the in-memory move would be lost. Nor while the making is played again.
    if (tracking_ || replaying_) return false;
    if (!document_.reload_if_changed()) return false;
    if (live_ && document_.error().empty()) {
        note_changes(false);
        if (takes_.empty() || takes_.back() != document_.text()) takes_.push_back(document_.text());
        if (takes_.size() > 240) takes_.erase(takes_.begin() + 1);   // (a very long run keeps its start and its latest moments)
    }
    return true;
}

// ---- Live creation ------------------------------------------------------------------------------

namespace {

// For the captures, whose frames do not come at the wall's pace (STELLAR_LIVE_CLOCK=frames): a clock
// that counts a sixtieth of a second for every frame.
double g_frame_clock = 0.0;
bool frame_clock() {
    static const bool on = [] { const char* value = std::getenv("STELLAR_LIVE_CLOCK"); return value && std::string_view(value) == "frames"; }();
    return on;
}

double live_now() {
    if (frame_clock()) return g_frame_clock;
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// STELLAR_TESSERACT_DEMO=live: the replay shows as a run in progress does, for a capture of one.
bool demo_live() {
    static const bool on = [] { const char* value = std::getenv("STELLAR_TESSERACT_DEMO"); return value && std::string_view(value) == "live"; }();
    return on;
}

// A maker's colour: by its place among those of the run, the same wherever it shows. They differ
// in lightness as well as hue, and are light enough for near-black words on them.
Color maker_color(std::size_t index) {
    static constexpr Color tones[] = {{0.56f, 0.82f, 0.91f, 1.0f}, {0.96f, 0.55f, 0.69f, 1.0f}, {0.95f, 0.76f, 0.31f, 1.0f}, {0.56f, 0.89f, 0.71f, 1.0f}, {0.72f, 0.66f, 0.98f, 1.0f}};
    return tones[index % std::size(tones)];
}

void hash_into(std::uint32_t& sign, const std::string& text) {
    for (const unsigned char c : text) sign = (sign ^ c) * 16777619u;
    sign = (sign ^ 0xffu) * 16777619u;
}

void hash_into(std::uint32_t& sign, float value) {
    hash_into(sign, std::to_string(static_cast<long>(std::lround(value * 100.0f))));
}

// Everything that shows of a node and of what is inside it, as one number: when it differs, it was written.
std::uint32_t sign_of(const TesseractNode& node, std::map<std::string, std::uint32_t>& all) {
    std::uint32_t sign = 2166136261u;
    for (const auto* text : {&node.name, &node.content, &node.layout, &node.justify_content, &node.align_items, &node.fill, &node.stroke,
                             &node.font_family, &node.font_weight, &node.text_align, &node.text_growth, &node.by})
        hash_into(sign, *text);
    for (const float value : {node.width.value, node.height.value, node.x, node.y, node.padding[0], node.padding[1], node.padding[2], node.padding[3],
                              node.gap, node.corner_radius, node.stroke_width, node.font_size, node.line_height, node.opacity,
                              static_cast<float>(node.width.kind), static_cast<float>(node.height.kind), node.planned ? 1.0f : 0.0f})
        hash_into(sign, value);
    for (const auto& child : node.children) hash_into(sign, std::to_string(sign_of(child, all)));
    all[node.id] = sign;
    return sign;
}

float ease_back(float t) {
    // Past its place and back: what makes a piece land instead of appear.
    const float c = 1.70158f, u = t - 1.0f;
    return 1.0f + (c + 1.0f) * u * u * u + c * u * u;
}

}  // namespace

void TesseractCanvas::set_live(bool running, const std::string& lead) {
    if (replaying_ && demo_live()) return;
    // STELLAR_TESSERACT_DEMO=idle: a run that is on and has not written yet, for a capture of one.
    static const bool idle = [] { const char* value = std::getenv("STELLAR_TESSERACT_DEMO"); return value && std::string_view(value) == "idle"; }();
    if (idle) running = true;
    if (running == live_) return;
    if (running) {
        if (replaying_) end_replay();
        lead_ = lead.empty() ? "agent" : lead;
        crew_.clear();
        follow_.clear();
        takes_.clear();
        if (document_.error().empty()) takes_.push_back(document_.text());
        note_changes(true);   // what is there already is not new
        crew_.push_back({lead_});
        crew_.back().at = live_now();
        pulses_.clear();
        energy_ = 1.0f;
        live_ = true;
        follow_ = "*";        // the view stays with the work, at a size it can be seen at, until the person moves it
        view_touched_ = false;
        return;
    }
    live_ = false;
    if (follow_ == "*") fitted_ = false;   // (the view was with the work: now the whole of it)
    follow_.clear();
    // The last part is in: one ring, if anything was made.
    if (takes_.size() > 1 && !document_.empty()) ring_at_ = live_now();
    if (takes_.size() < 3) takes_.clear();
}

// The part of a page a node belongs to: the frame's direct child that holds it (the frame itself for the frame).
const TesseractNode* TesseractCanvas::section_of(const TesseractNode& node) const {
    if (node.path.size() < 2) return &node;
    const auto* section = &document_.roots()[node.path[0]];
    return node.path[1] < section->children.size() ? &section->children[node.path[1]] : section;
}

// After a write: which nodes are new, which changed, and who is where. What is new does not show
// at once: the pieces land one after another in the document's order, so a page written in one
// go is still seen being built, and its maker's cursor goes from piece to piece as they land.
void TesseractCanvas::note_changes(bool baseline) {
    const double now = live_now();
    std::map<std::string, std::uint32_t> signs;
    for (const auto& root : document_.roots()) sign_of(root, signs);
    if (baseline) {
        marks_.clear();
        for (const auto& [id, sign] : signs) marks_[id].sign = sign;
        return;
    }
    std::size_t fresh_count = 0;
    for (const auto& [id, sign] : signs) if (!marks_.count(id)) ++fresh_count;
    const double step = fresh_count > 1 ? std::min(0.075, 2.8 / static_cast<double>(fresh_count)) : 0.0;
    std::size_t order = 0;
    double last = now;
    bool any = false;
    const auto maker_named = [&](const std::string& who) -> Maker& {
        const auto name = who.empty() ? lead_ : who;
        auto maker = std::find_if(crew_.begin(), crew_.end(), [&](const Maker& one) { return one.name == name; });
        if (maker == crew_.end()) crew_.push_back({name}), maker = std::prev(crew_.end()), maker->at = now;
        return *maker;
    };
    const auto differs = [&](const TesseractNode& node) {
        const auto mark = marks_.find(node.id);
        return mark == marks_.end() || mark->second.sign != signs[node.id];
    };
    const std::function<void(const TesseractNode&, const std::string&)> walk = [&](const TesseractNode& node, const std::string& maker) {
        const auto& who = node.by.empty() ? maker : node.by;
        if (!differs(node)) return;
        const bool fresh = !marks_.count(node.id);
        bool deeper = false;
        for (const auto& child : node.children) deeper = deeper || differs(child);
        double at = now;
        auto& mark = marks_[node.id];
        if (fresh) at = now + step * static_cast<double>(order++), mark.born = at;
        mark.touched = at;
        mark.sign = signs[node.id];
        if ((fresh || !deeper) && !node.planned) {
            maker_named(who).trail.emplace_back(at, node.id);
            last = std::max(last, at);
            any = true;
        }
        for (const auto& child : node.children) walk(child, who);
    };
    for (const auto& root : document_.roots()) walk(root, "");
    for (auto it = marks_.begin(); it != marks_.end();) it = signs.count(it->first) ? std::next(it) : marks_.erase(it);
    if (any) {
        last_change_ = last;
        live_changed_ = true;
        energy_ = std::min(1.0f, energy_ + 0.65f);
    }
}

void TesseractCanvas::set_live_status(const std::string& given) {
    static const char* demo = std::getenv("STELLAR_TESSERACT_STATUS");
    const std::string status = demo && *demo ? std::string(demo) : given;
    if (status == status_) return;
    status_ = status;
    if (live_) energy_ = std::min(1.0f, energy_ + 0.3f);   // (every step of the agent is felt)
}

std::string TesseractCanvas::live_line() const {
    if (!live_ || document_.roots().empty()) return {};
    // The page in work: the frame of the latest write (the first frame before any).
    const TesseractNode* page = &document_.roots().front();
    const Maker* latest = nullptr;
    for (const auto& maker : crew_) if (!latest || maker.at > latest->at) latest = &maker;
    const TesseractNode* now_part = latest ? document_.find(latest->section) : nullptr;
    if (now_part) page = &document_.roots()[now_part->path[0]];
    std::size_t done = 0, total = page->children.size();
    std::string next;
    for (const auto& part : page->children) {
        if (!part.planned) ++done;
        else if (next.empty() && &part != now_part) next = part.name;
    }
    if (total < 2 || (done == total && !now_part)) return {};
    std::string line = now_part && now_part != page ? now_part->name + " · " : std::string();
    line += std::to_string(std::min(done, total)) + " of " + std::to_string(total);
    if (!next.empty()) line += " · next: " + next;
    if (crew_.size() > 1) line += " · " + std::to_string(crew_.size()) + " agents";
    return line;
}

void TesseractCanvas::replay() {
    if (!can_replay()) return;
    replaying_ = true;
    replay_index_ = 0;
    replay_at_ = live_now();
    view_touched_ = false;
    crew_.clear();
    follow_ = "*";
    document_.clear_selection();
    document_.preview(takes_.front());
    note_changes(true);
    if (demo_live()) live_ = true;
}

// How much is happening, as one number: it rises with every step of the agent and every piece
// that lands and settles between them. The canvas's dots light with it around each maker.
void TesseractCanvas::paint_waves(Rid widget, RPainter* painter) {
    const double now = live_now();
    const bool on = live_ || replaying_;
    const float dt = static_cast<float>(std::clamp(now - wave_frame_, 0.0, 0.1));
    wave_frame_ = now;
    const float rest = on ? 0.3f : 0.0f;
    energy_ += (rest - energy_) * (1.0f - std::exp(-dt * (energy_ > rest ? 1.5f : 3.0f)));
}

// What only shows while the document is made (or its making is played again): the ring when the last
// part is in, a ring where each piece lands, each maker's lit part, cursor and name, and the
// controls at the canvas's top right: follow the work, or one maker.
void TesseractCanvas::paint_live(Rid widget, RPainter* painter) {
    faces_.clear();
    const double now = live_now();
    const float dt = static_cast<float>(std::clamp(now - live_frame_, 0.0, 0.1));
    live_frame_ = now;
    if (!reduce_motion_ && now - ring_at_ < 0.9) {
        const float t = static_cast<float>((now - ring_at_) / 0.9), out = 1.0f - (1.0f - t) * (1.0f - t);
        const auto tone = theme_color(widget, R_COLOR_SUCCESS);
        for (const auto& root : document_.roots()) {
            for (const float lag : {0.0f, 0.18f}) {
                const float grow = 4.0f + std::max(0.0f, out - lag) * 22.0f;
                Rdraw_rect_outline(painter, pan_x_ + root.bounds.x * zoom_ - grow, pan_y_ + root.bounds.y * zoom_ - grow, root.bounds.width * zoom_ + grow * 2.0f,
                                   root.bounds.height * zoom_ + grow * 2.0f, 6.0f + grow, 2.0f, tone.r, tone.g, tone.b, (1.0f - t) * (lag > 0.0f ? 0.5f : 1.0f));
            }
        }
    }
    const bool on = live_ || replaying_;
    const float fade = on ? 1.0f : static_cast<float>(std::clamp(1.0 - (now - last_change_ - 1.2) / 0.8, 0.0, 1.0));
    for (auto pulse = pulses_.begin(); pulse != pulses_.end();) {
        const float t = static_cast<float>((now - pulse->at) / 0.7);
        if (t >= 1.0f) {
            pulse = pulses_.erase(pulse);
            continue;
        }
        if (!reduce_motion_) {
            const auto tone = maker_color(pulse->tone);
            const float radius = 6.0f + 44.0f * (1.0f - (1.0f - t) * (1.0f - t));
            const float cx = pan_x_ + pulse->x * zoom_, cy = pan_y_ + pulse->y * zoom_;
            Rdraw_rect_outline(painter, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f, radius, 1.5f, tone.r, tone.g, tone.b, (1.0f - t) * 0.7f);
        }
        ++pulse;
    }
    if (crew_.empty() || fade <= 0.0f) return;
    // The pieces whose moment has come: their maker's cursor goes to each, and a ring marks it.
    Maker* latest = nullptr;
    for (std::size_t i = 0; i < crew_.size(); ++i) {
        auto& maker = crew_[i];
        std::size_t landed = 0;
        while (landed < maker.trail.size() && maker.trail[landed].first <= now) ++landed;
        if (landed > 0) {
            maker.node = maker.trail[landed - 1].second;
            maker.at = maker.trail[landed - 1].first;
            if (const auto* piece = document_.find(maker.node)) {
                maker.section = section_of(*piece)->id;
                if (pulses_.size() < 24) pulses_.push_back({piece->bounds.x + piece->bounds.width * 0.5f, piece->bounds.y + piece->bounds.height * 0.5f, now, i});
            }
            maker.trail.erase(maker.trail.begin(), maker.trail.begin() + static_cast<std::ptrdiff_t>(landed));
        }
        if (!latest || maker.at > latest->at) latest = &maker;
    }
    const Maker* followed = nullptr;
    if (follow_ == "*" && latest) {
        // Whoever wrote last, once it has been the last for a moment.
        // (follow_next_at_: when the one followed was last the latest.)
        if (follow_pick_.empty()) follow_pick_ = latest->name, follow_next_at_ = now;
        if (latest->name == follow_pick_) follow_next_at_ = now;
        else if (now - follow_next_at_ > 0.9) follow_pick_ = latest->name, follow_next_at_ = now;
        for (const auto& maker : crew_) if (maker.name == follow_pick_) followed = &maker;
        if (!followed) followed = latest, follow_pick_ = latest->name;
    }
    else if (!follow_.empty()) for (const auto& maker : crew_) if (maker.name == follow_) followed = &maker;
    const bool one = followed && follow_ != "*";
    const Color ink{0.04f, 0.055f, 0.086f, 1.0f};
    const float pulse = reduce_motion_ ? 1.0f : 0.72f + 0.28f * static_cast<float>(std::sin(now * 4.0));
    std::string latest_what;
    bool aimed = false;
    // What the run reports, short enough for a tag: a path is said by its file's name.
    std::string short_status;
    {
        std::size_t at = 0;
        while (at < status_.size()) {
            auto end = status_.find(' ', at);
            if (end == std::string::npos) end = status_.size();
            auto word = status_.substr(at, end - at);
            if (const auto slash = word.rfind('/'); slash != std::string::npos && slash + 1 < word.size()) word = word.substr(slash + 1);
            if (!word.empty()) short_status += (short_status.empty() ? "" : " ") + word;
            at = end + 1;
        }
    }
    for (std::size_t i = 0; i < crew_.size(); ++i) {
        auto& maker = crew_[i];
        const auto* section = document_.find(maker.section);
        const auto tone = maker_color(i);
        const float alpha = fade * (one && followed != &maker ? 0.22f : 1.0f);
        // Between writes a maker is not gone: it reads, thinks, runs tools. Its cursor stays on the
        // canvas and goes over the design piece by piece (its own part, once it has one), and its
        // tag says what the run reports it is doing. Where it looks is ours; what it says is the run's.
        if (on && !document_.empty() && maker.trail.empty() && now - maker.at > 1.8) {
            const long slot = static_cast<long>((now + static_cast<double>(i) * 0.61) / 1.7);
            if (slot != maker.look_slot || !document_.find(maker.look)) {
                maker.look_slot = slot;
                std::vector<const TesseractNode*> pieces;
                const std::function<void(const TesseractNode&, int)> gather = [&](const TesseractNode& node, int depth) {
                    if (depth > 0 && depth <= 4 && !node.planned && node.bounds.width * zoom_ > 10.0f && node.bounds.height * zoom_ > 6.0f) pieces.push_back(&node);
                    if (depth < 4) for (const auto& child : node.children) gather(child, depth + 1);
                };
                if (section && section->path.size() > 1) gather(*section, 1);
                else for (const auto& root : document_.roots()) gather(root, 0);
                if (pieces.empty()) for (const auto& root : document_.roots()) pieces.push_back(&root);
                std::uint32_t pick = static_cast<std::uint32_t>(slot) * 2654435761u + static_cast<std::uint32_t>(i) * 40503u;
                pick ^= pick >> 13, pick *= 0x5bd1e995u, pick ^= pick >> 15;
                maker.look = pieces[pick % pieces.size()]->id;
            }
            const auto* piece = document_.find(maker.look);
            if (!piece) continue;
            const float px = pan_x_ + piece->bounds.x * zoom_, py = pan_y_ + piece->bounds.y * zoom_;
            const float pw = piece->bounds.width * zoom_, ph = piece->bounds.height * zoom_;
            // The piece under its eye: a fine line in its colour, and a light that passes over it once.
            const float seen = static_cast<float>(std::fmod(now + static_cast<double>(i) * 0.61, 1.7) / 1.7);
            Rdraw_rect_outline(painter, px - 2.0f, py - 2.0f, pw + 4.0f, ph + 4.0f, 3.0f, 1.25f, tone.r, tone.g, tone.b, alpha * 0.75f * std::min(1.0f, seen * 6.0f));
            if (!reduce_motion_ && seen < 0.55f) {
                const float at = px + pw * (seen / 0.55f);
                Rdraw_rect(painter, at - 10.0f < px ? px : at - 10.0f, py, std::min(10.0f, at - px), ph, 0.0f, tone.r, tone.g, tone.b, alpha * 0.10f);
                Rdraw_rect(painter, at, py, 1.5f, ph, 0.0f, tone.r, tone.g, tone.b, alpha * 0.55f);
            }
            // The cursor goes there in its own time and does not stand dead still once it has arrived.
            const float drift = reduce_motion_ ? 0.0f : 3.0f / std::max(zoom_, 0.05f);
            const float to_x = piece->bounds.x + piece->bounds.width * 0.6f + drift * static_cast<float>(std::sin(now * 2.3 + static_cast<double>(i)));
            const float to_y = piece->bounds.y + piece->bounds.height * 0.55f + drift * static_cast<float>(std::cos(now * 1.7 + static_cast<double>(i)));
            if (!maker.placed || reduce_motion_) maker.x = to_x, maker.y = to_y, maker.placed = true;
            else {
                const float pull = 1.0f - std::exp(-dt * 4.5f);
                maker.x += (to_x - maker.x) * pull, maker.y += (to_y - maker.y) * pull;
            }
            const float cx = pan_x_ + maker.x * zoom_, cy = pan_y_ + maker.y * zoom_;
            Rdraw_triangle(painter, cx - 1.5f, cy - 2.5f, cx - 1.5f, cy + 19.0f, cx + 14.5f, cy + 12.5f, live_ground_.r, live_ground_.g, live_ground_.b, alpha);
            Rdraw_triangle(painter, cx, cy, cx, cy + 16.0f, cx + 11.5f, cy + 11.0f, tone.r, tone.g, tone.b, alpha);
            std::string doing = maker.name == lead_ ? short_status : std::string();
            if (doing.empty()) doing = "looking over " + (piece->name != piece->id ? piece->name : section ? section->name : std::string("the page"));
            if (doing.size() > 40) {
                std::size_t end = 40;
                while (end > 0 && (static_cast<unsigned char>(doing[end]) & 0xC0) == 0x80) --end;
                doing = doing.substr(0, end) + "…";
            }
            const float name_width = text_width(Rfont_get_default(), 11.0f, maker.name), tag_width = name_width + text_width(Rfont_get_default(), 11.0f, " · " + doing) + 16.0f;
            Rdraw_rect(painter, cx + 9.0f, cy + 15.0f, tag_width, 20.0f, 10.0f, tone.r, tone.g, tone.b, alpha);
            Rdraw_text(painter, Rfont_get_default(), 11.0f, cx + 17.0f, cy + 18.0f, maker.name.c_str(), ink.r, ink.g, ink.b, alpha);
            Rdraw_text(painter, Rfont_get_default(), 11.0f, cx + 17.0f + name_width, cy + 18.0f, (" · " + doing).c_str(), ink.r, ink.g, ink.b, alpha * 0.78f);
            if (followed == &maker && (cx < 48.0f || cx > width_ - 48.0f || cy < 72.0f || cy > height_ - reserved_bottom_ - 48.0f)) {
                // Followed while it only looks: the view moves when its cursor would leave it, and not otherwise.
                aim_x_ = piece->bounds.x + piece->bounds.width * 0.5f, aim_y_ = piece->bounds.y + piece->bounds.height * 0.5f;
                if (aim_z_ <= 0.0f) aim_z_ = zoom_;
                aimed = true;
            }
            continue;
        }
        if (!section) continue;
        const float sx = pan_x_ + section->bounds.x * zoom_, sy = pan_y_ + section->bounds.y * zoom_;
        const float sw = section->bounds.width * zoom_, sh = section->bounds.height * zoom_;
        // The part it holds is lit in its colour: a line on its bounds, a glow around it, and
        // while it works a band of light that goes down through the part.
        Rdraw_rect_outline(painter, sx - 1.0f, sy - 1.0f, sw + 2.0f, sh + 2.0f, 3.0f, 2.0f, tone.r, tone.g, tone.b, alpha * (on ? pulse : 1.0f));
        // (The whole page held by the one who laid it out is only outlined: the light is for a part.)
        if (on && !(section->path.size() == 1 && !section->children.empty())) {
            Rdraw_rect_outline(painter, sx - 4.0f, sy - 4.0f, sw + 8.0f, sh + 8.0f, 6.0f, 2.0f, tone.r, tone.g, tone.b, alpha * 0.3f * pulse);
            Rdraw_rect_outline(painter, sx - 8.0f, sy - 8.0f, sw + 16.0f, sh + 16.0f, 10.0f, 3.0f, tone.r, tone.g, tone.b, alpha * 0.12f * pulse);
            if (!reduce_motion_ && now - maker.at < 3.0) {
                const float sweep = static_cast<float>(std::fmod(now * 0.6 + static_cast<double>(i) * 0.37, 1.0));
                for (int band = 0; band < 7; ++band) {
                    const float y = sy + sweep * sh - static_cast<float>(band) * 5.0f;
                    if (y < sy || y + 5.0f > sy + sh) continue;
                    Rdraw_rect(painter, sx, y, sw, 5.0f, 0.0f, tone.r, tone.g, tone.b, alpha * 0.2f * (1.0f - static_cast<float>(band) / 7.0f));
                }
            }
        }
        // Its cursor glides to the piece it last wrote, and says who it is and what that piece is.
        const auto* piece = document_.find(maker.node);
        if (!piece) piece = section;
        const float to_x = piece->bounds.x + piece->bounds.width * 0.78f, to_y = piece->bounds.y + piece->bounds.height * 0.62f;
        if (!maker.placed || reduce_motion_) maker.x = to_x, maker.y = to_y, maker.placed = true;
        else {
            const float pull = 1.0f - std::exp(-dt * 14.0f);
            maker.x += (to_x - maker.x) * pull, maker.y += (to_y - maker.y) * pull;
        }
        const float cx = pan_x_ + maker.x * zoom_, cy = pan_y_ + maker.y * zoom_;
        Rdraw_triangle(painter, cx - 1.5f, cy - 2.5f, cx - 1.5f, cy + 19.0f, cx + 14.5f, cy + 12.5f, live_ground_.r, live_ground_.g, live_ground_.b, alpha);
        Rdraw_triangle(painter, cx, cy, cx, cy + 16.0f, cx + 11.5f, cy + 11.0f, tone.r, tone.g, tone.b, alpha);
        // What the piece is, in words a person would use: its name when it was given one, what a
        // text says, and otherwise the name of what holds it.
        auto what = piece->name;
        if (what == piece->id) {
            what = piece->kind == TesseractNodeKind::Text && !piece->content.empty() ? "“" + piece->content + "”" : std::string();
            for (const auto* up = document_.parent(piece->id); what.empty() && up; up = document_.parent(up->id))
                if (up->name != up->id) what = up->name;
            if (what.empty()) what = section->name;
        }
        if (const auto line = what.find('\n'); line != std::string::npos) what.resize(line);
        if (what.size() > 26) {
            std::size_t end = 26;
            while (end > 0 && (static_cast<unsigned char>(what[end]) & 0xC0) == 0x80) --end;
            what = what.substr(0, end) + "…";
            if (what.rfind("“", 0) == 0) what += "”";
        }
        if (&maker == latest) latest_what = maker.name + " · " + what;
        const float name_width = text_width(Rfont_get_default(), 11.0f, maker.name), tag_width = name_width + text_width(Rfont_get_default(), 11.0f, " · " + what) + 16.0f;
        Rdraw_rect(painter, cx + 9.0f, cy + 15.0f, tag_width, 20.0f, 10.0f, tone.r, tone.g, tone.b, alpha);
        Rdraw_text(painter, Rfont_get_default(), 11.0f, cx + 17.0f, cy + 18.0f, maker.name.c_str(), ink.r, ink.g, ink.b, alpha);
        Rdraw_text(painter, Rfont_get_default(), 11.0f, cx + 17.0f + name_width, cy + 18.0f, (" · " + what).c_str(), ink.r, ink.g, ink.b, alpha * 0.78f);
        if (!on) continue;
        if (followed == &maker) {
            // Followed: the view stays with its part, at a size the part can be read at. A new aim is
            // only taken when it differs enough to matter, so a part that grows line by line does not
            // keep the view creeping.
            const float room_x = std::max(width_ - 96.0f, 120.0f), room_y = std::max(height_ - reserved_bottom_ - 120.0f, 120.0f);
            const float fit = std::clamp(std::min(room_x / std::max(section->bounds.width, 1.0f), room_y / std::max(section->bounds.height, 1.0f)), 0.12f, 1.1f);
            const float to_cx = section->bounds.x + section->bounds.width * 0.5f, to_cy = section->bounds.y + section->bounds.height * 0.5f;
            const float span = std::max(40.0f, 0.05f * std::min(width_, height_) / std::max(fit, 0.05f));
            if (aim_z_ <= 0.0f || std::abs(fit / aim_z_ - 1.0f) > 0.07f || std::abs(to_cx - aim_x_) > span || std::abs(to_cy - aim_y_) > span)
                aim_x_ = to_cx, aim_y_ = to_cy, aim_z_ = fit;
            aimed = true;
        } else if (!followed && !view_touched_ && &maker == latest) {
            // Nobody followed and the view untouched: it goes down with the work, so the part in work is never under the dock.
            const float top = sy, bottom = sy + sh, floor = height_ - reserved_bottom_ - 24.0f;
            float want = pan_y_;
            if (bottom > floor) want -= std::min(bottom - floor, std::max(0.0f, top - 64.0f));
            else if (top < 64.0f) want += 64.0f - top;
            pan_y_ += (want - pan_y_) * (reduce_motion_ ? 1.0f : 1.0f - std::exp(-dt * 6.0f));
        }
    }
    // The camera: it eases to its aim with a spring that does not overshoot, the same for where it
    // looks and how close, so the move starts gently, travels and settles as one motion.
    if (on && followed && (aimed || cam_on_) && aim_z_ > 0.0f) {
        const float view_x = width_ * 0.5f, view_y = (height_ - reserved_bottom_) * 0.5f;
        if (!cam_on_) {
            cam_on_ = true;
            cam_z_ = std::log(std::max(zoom_, 0.01f));
            cam_x_ = (view_x - pan_x_) / zoom_, cam_y_ = (view_y - pan_y_) / zoom_;
            cam_vx_ = cam_vy_ = cam_vz_ = 0.0f;
        }
        if (reduce_motion_) {
            cam_x_ = aim_x_, cam_y_ = aim_y_, cam_z_ = std::log(aim_z_);
        } else {
            // Small steps keep the spring true when a frame comes late.
            const float stiffness = 7.5f, damping = 2.0f * std::sqrt(stiffness);
            for (float left = dt; left > 0.0f; left -= 1.0f / 120.0f) {
                const float h = std::min(left, 1.0f / 120.0f);
                const auto ease = [&](float& value, float& speed, float aim) {
                    speed += ((aim - value) * stiffness - speed * damping) * h;
                    value += speed * h;
                };
                ease(cam_x_, cam_vx_, aim_x_);
                ease(cam_y_, cam_vy_, aim_y_);
                ease(cam_z_, cam_vz_, std::log(aim_z_));
            }
        }
        zoom_ = std::exp(cam_z_);
        pan_x_ = view_x - cam_x_ * zoom_;
        pan_y_ = view_y - cam_y_ * zoom_;
    } else {
        cam_on_ = false;
        if (!followed) aim_z_ = 0.0f, follow_pick_.clear(), follow_next_.clear();
    }
    if (!on) return;
    // The controls, at the top right: one for each maker in its colour (a click follows it, the
    // others dim), and Follow the work, which keeps the view with whoever wrote last.
    const auto text = theme_color(widget, R_COLOR_TEXT);
    const auto accent = theme_color(widget, R_COLOR_ACCENT);
    float x = width_ - 16.0f;
    const float y = 12.0f, h = 28.0f;
    const auto chip = [&](const std::string& label, const Color& tone, bool active, bool dim, const std::string& key) {
        const float w = text_width(Rfont_get_default(), 12.0f, label) + 36.0f;
        if (x - w < 16.0f) return;
        x -= w;
        if (active) Rdraw_rect(painter, x, y, w, h, 14.0f, tone.r, tone.g, tone.b, 1.0f);
        else Rdraw_rect(painter, x, y, w, h, 14.0f, live_ground_.r, live_ground_.g, live_ground_.b, 0.94f);
        Rdraw_rect_outline(painter, x, y, w, h, 14.0f, 1.0f, tone.r, tone.g, tone.b, dim ? 0.35f : 0.9f);
        const auto& dot = active ? ink : tone;
        Rdraw_circle(painter, x + 14.0f, y + 14.0f, 4.0f, dot.r, dot.g, dot.b, dim ? 0.4f : 1.0f);
        const auto& words = active ? ink : text;
        Rdraw_text(painter, Rfont_get_default(), 12.0f, x + 24.0f, y + 6.0f, label.c_str(), words.r, words.g, words.b, dim ? 0.5f : 1.0f);
        faces_.push_back({{x, y, w, h}, key});
        x -= 6.0f;
    };
    for (std::size_t n = crew_.size(); n-- > 0;) chip(crew_[n].name, maker_color(n), one && followed == &crew_[n], one && followed != &crew_[n], crew_[n].name);
    chip(follow_ == "*" ? "Following the work" : "Follow the work", accent, follow_ == "*", false, "*");
    // Under them, what is happening this moment: the piece that just landed, or between writes what the agent reports.
    std::string ticker = latest && now - latest->at < 1.6 && !latest_what.empty() ? latest_what : short_status.empty() ? latest_what : lead_ + " · " + short_status;
    if (!ticker.empty()) {
        if (ticker.size() > 72) {
            std::size_t end = 72;
            while (end > 0 && (static_cast<unsigned char>(ticker[end]) & 0xC0) == 0x80) --end;
            ticker = ticker.substr(0, end) + "…";
        }
        const float w = text_width(Rfont_get_default(), 11.0f, ticker);
        if (w + 32.0f < width_) {
            Rdraw_rect(painter, width_ - 24.0f - w, 46.0f, w + 12.0f, 18.0f, 9.0f, live_ground_.r, live_ground_.g, live_ground_.b, 0.85f);
            Rdraw_text(painter, Rfont_get_default(), 11.0f, width_ - 18.0f - w, 48.0f, ticker.c_str(), live_caption_.r, live_caption_.g, live_caption_.b, 1.0f);
        }
    }
}

void TesseractCanvas::plain_size(int& width, int& height) const {
    float right = 0.0f, bottom = 0.0f, left = 1.0e9f, top = 1.0e9f;
    for (const auto& root : document_.roots()) {
        left = std::min(left, root.bounds.x), top = std::min(top, root.bounds.y);
        right = std::max(right, root.bounds.x + root.bounds.width), bottom = std::max(bottom, root.bounds.y + root.bounds.height);
    }
    if (document_.roots().empty()) left = top = 0.0f, right = 480.0f, bottom = 320.0f;
    // As large as it is, down to what a reader of pictures still takes in one look.
    const float scale = std::min({1.0f, 1800.0f / std::max(right - left, 1.0f), 2600.0f / std::max(bottom - top + 28.0f, 1.0f)});
    width = static_cast<int>(std::ceil((right - left) * scale)) + 48;
    height = static_cast<int>(std::ceil((bottom - top + 28.0f) * scale)) + 48;
}

void TesseractCanvas::paint_plain(RPainter* painter, float width, float height) {
    const float kept_zoom = zoom_, kept_x = pan_x_, kept_y = pan_y_;
    float right = 0.0f, bottom = 0.0f, left = 1.0e9f, top = 1.0e9f;
    for (const auto& root : document_.roots()) {
        left = std::min(left, root.bounds.x), top = std::min(top, root.bounds.y);
        right = std::max(right, root.bounds.x + root.bounds.width), bottom = std::max(bottom, root.bounds.y + root.bounds.height);
    }
    Rdraw_rect(painter, 0.0f, 0.0f, width, height, 0.0f, 0.075f, 0.082f, 0.098f, 1.0f);
    if (!document_.roots().empty()) {
        zoom_ = std::min({1.0f, (width - 48.0f) / std::max(right - left, 1.0f), (height - 48.0f) / std::max(bottom - top + 28.0f, 1.0f)});
        pan_x_ = 24.0f - left * zoom_;
        pan_y_ = 24.0f + 28.0f * zoom_ - top * zoom_;
        live_caption_ = {0.62f, 0.66f, 0.72f, 1.0f};
        for (const auto& root : document_.roots()) {
            Rdraw_text(painter, Rfont_get_default(), std::max(9.0f, 12.0f * zoom_), pan_x_ + root.bounds.x * zoom_, pan_y_ + (root.bounds.y - 22.0f) * zoom_,
                       (root.name + "  ·  " + root.id).c_str(), 0.62f, 0.66f, 0.72f, 1.0f);
            paint_node(painter, root);
        }
    }
    zoom_ = kept_zoom, pan_x_ = kept_x, pan_y_ = kept_y;
}

void TesseractCanvas::end_replay() {
    if (!replaying_) return;
    replaying_ = false;
    if (demo_live()) live_ = false;
    follow_.clear();
    fitted_ = false;
    document_.load();   // the file's own again
    note_changes(true);
    ring_at_ = live_now();
}

float TesseractCanvas::zoom_percent() const { return zoom_ * 100.0f; }

void TesseractCanvas::clear_selection() {
    document_.clear_selection();
    text_edit_requested_ = false;
}

TesseractRect TesseractCanvas::screen_bounds(const std::string& id) const {
    const auto* node = document_.find(id);
    if (!node) return {};
    return {pan_x_ + node->bounds.x * zoom_, pan_y_ + node->bounds.y * zoom_,
            node->bounds.width * zoom_, node->bounds.height * zoom_};
}

bool TesseractCanvas::consume_text_edit_request() {
    const bool requested = text_edit_requested_;
    text_edit_requested_ = false;
    return requested;
}

void TesseractCanvas::set_editing(const std::string& id) { editing_id_ = id; }

void TesseractCanvas::fit() {
    navigating_ = false;
    fitted_ = width_ > 0.0f && height_ > 0.0f;
    fit_width_ = width_;
    fit_height_ = height_;
    if (document_.roots().empty() || !fitted_) {
        zoom_ = 0.85f;
        pan_x_ = pan_y_ = 40.0f;
        return;
    }
    float min_x = 100000.0f;
    float min_y = 100000.0f;
    float max_x = -100000.0f;
    float max_y = -100000.0f;
    for (const auto& root : document_.roots()) {
        min_x = std::min(min_x, root.bounds.x);
        min_y = std::min(min_y, root.bounds.y - 28.0f);
        max_x = std::max(max_x, root.bounds.x + root.bounds.width);
        max_y = std::max(max_y, root.bounds.y + root.bounds.height);
    }
    // Frame the design in the free area: under a top margin that leaves room for the frame names, and
    // above the prompt docked at the foot of the canvas.
    const float top = 24.0f;
    const float bottom = 40.0f + (height_ > 420.0f ? reserved_bottom_ : 0.0f);
    const float available_width = std::max(100.0f, width_ - 100.0f);
    const float available_height = std::max(100.0f, height_ - top - bottom);
    zoom_ = std::clamp(std::min(available_width / std::max(1.0f, max_x - min_x),
                                available_height / std::max(1.0f, max_y - min_y)), 0.15f, 1.6f);
    pan_x_ = width_ * 0.5f - (min_x + max_x) * 0.5f * zoom_;
    pan_y_ = top + std::max(100.0f, height_ - top - bottom) * 0.5f - (min_y + max_y) * 0.5f * zoom_;
}

void TesseractCanvas::zoom_at(float x, float y, float factor) {
    navigating_ = true;
    const float next = std::clamp(zoom_ * factor, 0.15f, 4.0f);
    const float world_x = (x - pan_x_) / zoom_;
    const float world_y = (y - pan_y_) / zoom_;
    pan_x_ = x - world_x * next;
    pan_y_ = y - world_y * next;
    zoom_ = next;
}

void TesseractCanvas::zoom_by(float factor) { zoom_at(width_ * 0.5f, height_ * 0.5f, factor); }

const TesseractNode* TesseractCanvas::hit_root(float x, float y) const {
    const float world_x = (x - pan_x_) / zoom_;
    const float world_y = (y - pan_y_) / zoom_;
    for (auto it = document_.roots().rbegin(); it != document_.roots().rend(); ++it) {
        const auto& bounds = it->bounds;
        if (world_x >= bounds.x && world_x <= bounds.x + bounds.width &&
            world_y >= bounds.y - 24.0f && world_y <= bounds.y + bounds.height) return &*it;
    }
    return nullptr;
}

const TesseractNode* TesseractCanvas::hit_deepest(float x, float y) const {
    const auto* root_node = hit_root(x, y);
    if (!root_node) return nullptr;
    const float world_x = (x - pan_x_) / zoom_;
    const float world_y = (y - pan_y_) / zoom_;
    return deepest_at(*root_node, world_x, world_y);
}

std::vector<const TesseractNode*> TesseractCanvas::chain_at(float x, float y) const {
    std::vector<const TesseractNode*> chain;
    const auto* node = hit_root(x, y);
    const float world_x = (x - pan_x_) / zoom_;
    const float world_y = (y - pan_y_) / zoom_;
    while (node) {
        chain.push_back(node);
        const TesseractNode* next = nullptr;
        for (auto it = node->children.rbegin(); it != node->children.rend(); ++it) {
            const auto& b = it->bounds;
            if (world_x >= b.x && world_x <= b.x + b.width && world_y >= b.y && world_y <= b.y + b.height) {
                next = &*it;
                break;
            }
        }
        node = next;
    }
    return chain;
}

const TesseractNode* TesseractCanvas::scoped_pick(const std::vector<const TesseractNode*>& chain, bool deeper) const {
    if (chain.empty()) return nullptr;
    int selected = -1;
    for (std::size_t i = 0; i < chain.size(); ++i) if (chain[i]->id == document_.selected_id()) selected = static_cast<int>(i);
    if (selected >= 0) {
        // Inside the selection: keep it (so it can be dragged), or step one level in.
        if (deeper && selected + 1 < static_cast<int>(chain.size())) return chain[static_cast<std::size_t>(selected) + 1];
        return chain[static_cast<std::size_t>(selected)];
    }
    // A sibling of the selection, or of one of its ancestors, at the same level.
    if (const auto* parent_node = document_.parent(document_.selected_id())) {
        for (std::size_t i = 0; i + 1 < chain.size(); ++i) {
            if (chain[i]->id == parent_node->id) return chain[i + 1];
        }
    }
    return chain.size() > 1 ? chain[1] : chain[0];
}

void TesseractCanvas::paint_node(RPainter* painter, const TesseractNode& node) {
    float x = pan_x_ + node.bounds.x * zoom_;
    float y = pan_y_ + node.bounds.y * zoom_;
    float width = node.bounds.width * zoom_;
    float height = node.bounds.height * zoom_;
    // A piece just written lands: it grows to its size, a little past it and back, as it fades in.
    float arrive = 1.0f, age = 1.0e9f;
    if (!reduce_motion_ && !marks_.empty()) {
        if (const auto mark = marks_.find(node.id); mark != marks_.end() && mark->second.born >= 0.0) {
            const float t = static_cast<float>((live_now() - mark->second.born) / 0.38);
            if (t < 0.0f) return;   // (its moment has not come)
            age = t * 0.38f;
            if (t < 1.0f) {
                arrive = std::clamp(t * 2.2f, 0.0f, 1.0f);
                const float scale = 0.9f + 0.1f * ease_back(std::clamp(t, 0.0f, 1.0f));
                x += width * (1.0f - scale) * 0.5f, y += height * (1.0f - scale) * 0.5f;
                width *= scale, height *= scale;
                if (node.kind == TesseractNodeKind::Text) y += (1.0f - arrive) * 6.0f;
            }
        }
    }
    if (node.planned && node.kind == TesseractNodeKind::Frame) {
        // A part still to come: a dashed outline that holds its place, with its name.
        const auto tone = live_caption_;
        const float dash = 6.0f, gap = 5.0f, thick = 1.25f;
        for (float at = 0.0f; at < width; at += dash + gap) {
            const float w = std::min(dash, width - at);
            Rdraw_rect(painter, x + at, y, w, thick, 0.0f, tone.r, tone.g, tone.b, 0.8f * arrive);
            Rdraw_rect(painter, x + at, y + height - thick, w, thick, 0.0f, tone.r, tone.g, tone.b, 0.8f * arrive);
        }
        for (float at = 0.0f; at < height; at += dash + gap) {
            const float h = std::min(dash, height - at);
            Rdraw_rect(painter, x, y + at, thick, h, 0.0f, tone.r, tone.g, tone.b, 0.8f * arrive);
            Rdraw_rect(painter, x + width - thick, y + at, thick, h, 0.0f, tone.r, tone.g, tone.b, 0.8f * arrive);
        }
        const float size = std::clamp(12.0f * zoom_, 9.0f, 14.0f);
        const float label = text_width(Rfont_get_default(), size, node.name);
        if (label + 12.0f < width && size + 8.0f < height)
            Rdraw_text(painter, Rfont_get_default(), size, x + (width - label) * 0.5f, y + (height - size * 1.3f) * 0.5f, node.name.c_str(), tone.r, tone.g, tone.b, arrive);
        return;
    }
    if (node.kind != TesseractNodeKind::Text) {
        if (node.shadow_blur > 0.0f || node.shadow_x != 0.0f || node.shadow_y != 0.0f) {
            const auto shade = tesseract_color(node.shadow_color.empty() ? "#00000040" : node.shadow_color, document_.variables(), node.opacity * arrive);
            Rdraw_shadow(painter, x + node.shadow_x * zoom_, y + node.shadow_y * zoom_, width, height, node.corner_radius * zoom_,
                         std::max(0.5f, node.shadow_blur * zoom_), shade.r, shade.g, shade.b, shade.a);
        }
        if (const Rid blend = gradient_texture(node.fill, document_.variables()); blend != R_INVALID_ID) {
            Rdraw_image_rounded(painter, blend, x, y, width, height, node.corner_radius * zoom_, 1.0f, 1.0f, 1.0f, node.opacity * arrive);
        } else if (!node.fill.empty()) {
            const auto fill = tesseract_color(node.fill, document_.variables(), node.opacity * arrive);
            Rdraw_rect(painter, x, y, width, height, node.corner_radius * zoom_, fill.r, fill.g, fill.b, fill.a);
        }
        if (node.kind == TesseractNodeKind::Image) {
            int wide = 0, high = 0;
            const Rid picture = picture_texture(node, document_.file().parent_path().parent_path());
            if (picture != R_INVALID_ID) Rtexture_get_size(picture, &wide, &high);
            if (wide > 0 && high > 0 && width > 0.5f && height > 0.5f) {
                const float box = width / height, own = static_cast<float>(wide) / static_cast<float>(high);
                const float tint = node.opacity * arrive;
                if (node.fit == "fill" || std::abs(box / own - 1.0f) < 0.012f) {
                    Rdraw_image_rounded(painter, picture, x, y, width, height, node.corner_radius * zoom_, 1.0f, 1.0f, 1.0f, tint);
                } else if (node.fit == "contain") {
                    const float w = own > box ? width : height * own, h = own > box ? width / own : height;
                    Rdraw_image_rounded(painter, picture, x + (width - w) * 0.5f, y + (height - h) * 0.5f, w, h, 0.0f, 1.0f, 1.0f, 1.0f, tint);
                } else {
                    // Cover: the picture fills the box and what does not fit is cut.
                    const float w = own > box ? height * own : width, h = own > box ? height : width / own;
                    Rdraw_push_clip_rect(painter, x, y, width, height);
                    Rdraw_image(painter, picture, x + (width - w) * 0.5f, y + (height - h) * 0.5f, w, h, 1.0f, 1.0f, 1.0f, tint);
                    Rdraw_pop_clip_rect(painter);
                }
            } else {
                // No picture to show (not written yet, or not one): its place, quietly, with its name.
                const auto tone = live_caption_;
                Rdraw_rect(painter, x, y, width, height, node.corner_radius * zoom_, tone.r, tone.g, tone.b, 0.14f * arrive);
                const float size = std::clamp(11.0f * zoom_, 8.0f, 13.0f);
                const float label = text_width(Rfont_get_default(), size, node.name);
                if (label + 8.0f < width && size + 6.0f < height)
                    Rdraw_text(painter, Rfont_get_default(), size, x + (width - label) * 0.5f, y + (height - size * 1.3f) * 0.5f, node.name.c_str(), tone.r, tone.g, tone.b, arrive);
            }
        }
        if (!node.stroke.empty() && node.stroke_width > 0.0f) {
            const auto stroke = tesseract_color(node.stroke, document_.variables(), node.opacity * arrive);
            Rdraw_rect_outline(painter, x, y, width, height, node.corner_radius * zoom_, std::max(0.5f, node.stroke_width * zoom_),
                               stroke.r, stroke.g, stroke.b, stroke.a);
        }
    } else {
        // The text being edited inline is drawn by the editor on top; painting it here too doubled it.
        if (node.id == editing_id_) return;
        const auto fill = tesseract_color(node.fill.empty() ? "$ink" : node.fill, document_.variables(), node.opacity * arrive);
        const Rid font = font_for(node);
        const auto lines = document_.wrap(node, node.text_growth == "auto" ? 0.0f : node.bounds.width);
        const float line_step = node.font_size * node.line_height * zoom_;
        // Words just written are written out: letter by letter, with a caret at their end.
        std::size_t letters = 0;
        for (const auto& one : lines) letters += one.size();
        const float writing = std::clamp(static_cast<float>(letters) * 0.016f, 0.2f, 0.95f);
        if (age < writing) {
            auto left = static_cast<std::size_t>(static_cast<float>(letters) * age / writing);
            for (std::size_t i = 0; i < lines.size(); ++i) {
                std::size_t take = std::min(left, lines[i].size());
                while (take > 0 && take < lines[i].size() && (static_cast<unsigned char>(lines[i][take]) & 0xC0) == 0x80) --take;
                const auto shown = lines[i].substr(0, take);
                float line_x = x;
                const float measured = text_width(font, node.font_size * zoom_, lines[i]);
                if (node.text_align == "center") line_x += (width - measured) * 0.5f;
                else if (node.text_align == "right") line_x += width - measured;
                const float line_y = pan_y_ + node.bounds.y * zoom_ + static_cast<float>(i) * line_step;
                if (!shown.empty()) Rdraw_text(painter, font, node.font_size * zoom_, line_x, line_y, shown.c_str(), fill.r, fill.g, fill.b, fill.a);
                if (take < lines[i].size() || i + 1 == lines.size()) {
                    Rdraw_rect(painter, line_x + text_width(font, node.font_size * zoom_, shown) + 1.0f, line_y + 1.0f, std::max(1.5f, node.font_size * zoom_ * 0.08f),
                               node.font_size * zoom_ * 1.1f, 0.0f, fill.r, fill.g, fill.b, 1.0f);
                    break;
                }
                left -= take;
            }
            return;
        }
        for (std::size_t i = 0; i < lines.size(); ++i) {
            float line_x = x;
            const float measured = text_width(font, node.font_size * zoom_, lines[i]);
            if (node.text_align == "center") line_x += (width - measured) * 0.5f;
            else if (node.text_align == "right") line_x += width - measured;
            Rdraw_text(painter, font, node.font_size * zoom_, line_x, y + static_cast<float>(i) * line_step,
                       lines[i].c_str(), fill.r, fill.g, fill.b, fill.a);
        }
        return;
    }
    if (node.clip) Rdraw_push_clip_rect(painter, x, y, width, height);
    for (const auto& child : node.children) paint_node(painter, child);
    if (node.clip) Rdraw_pop_clip_rect(painter);
}


bool TesseractCanvas::advance(double delta, bool reduce_motion) {
    reduce_motion_ = reduce_motion;
    if (frame_clock()) g_frame_clock += 1.0 / 60.0;
    const double now = live_now();
    if (replaying_) {
        // One moment of the making every 0.42 s, and the file's own at the end.
        const auto due = static_cast<std::size_t>((now - replay_at_) / 0.42);
        if (due >= takes_.size()) {
            end_replay();
            return true;
        }
        if (due > replay_index_) {
            replay_index_ = due;
            if (document_.preview(takes_[replay_index_])) note_changes(false);
        }
        return true;
    }
    if (std::exchange(live_changed_, false)) return true;
    // While it is made the cursors move and the part in work breathes; after the last write the
    // pieces still land, and the ring goes out.
    if (!reduce_motion && (now - last_change_ < 1.2 || now - ring_at_ < 1.0 || live_ || energy_ > 0.012f || !pulses_.empty())) {
        if (now - live_painted_ < 1.0 / 60.0) return false;
        live_painted_ = now;
        return true;
    }
    if (reduce_motion || !empty()) return false;
    time_ += std::max(delta, 0.0);
    if (time_ - animation_frame_ < 1.0 / 30.0) return false;
    animation_frame_ = time_;
    return true;
}

float TesseractCanvas::empty_scale() const {
    return std::clamp(std::min(width_ / 760.0f, height_ / 640.0f), 0.55f, 1.35f);
}

void TesseractCanvas::paint_empty(Rid widget, RPainter* painter) {
    const auto content = Rwindow_get_content(Rwidget_get_window(widget));
    const auto text = theme_color(widget, R_COLOR_TEXT);
    const auto muted = theme_color(widget, R_COLOR_TEXT_PLACEHOLDER);
    const auto accent = theme_color(widget, R_COLOR_ACCENT);
    const auto link = theme_color(widget, R_COLOR_LINK);
    const auto success = theme_color(widget, R_COLOR_SUCCESS);
    const float scale = empty_scale();
    const float center_x = width_ * 0.5f;
    const float center_y = height_ * 0.34f;
    const float clock = static_cast<float>(time_);

    for (int i = 0; i < 150; ++i) {
        const auto hash = hash_text("tesseract:star:" + std::to_string(i));
        const float x = static_cast<float>(hash % 10000) / 10000.0f * width_;
        const float y = static_cast<float>((hash / 10000) % 10000) / 10000.0f * height_;
        const float phase = static_cast<float>(hash % 628) / 100.0f;
        const float alpha = 0.10f + 0.20f * (0.5f + 0.5f * std::sin(clock * 0.7f + phase));
        circle(painter, x, y, 0.35f + static_cast<float>(hash % 4) * 0.18f, mix_color(muted, text, 0.45f, alpha));
    }

    struct ProjectedVertex {
        float x;
        float y;
        float depth;
        bool outer;
    };
    ProjectedVertex vertices[16];
    const float xw = 0.48f + clock * 0.30f;
    const float yw = 0.36f + clock * 0.21f;
    const float zw = 0.22f + clock * 0.16f;
    const float xy = 0.30f + clock * 0.10f;
    for (int i = 0; i < 16; ++i) {
        float x = (i & 1) ? 1.0f : -1.0f;
        float y = (i & 2) ? 1.0f : -1.0f;
        float z = (i & 4) ? 1.0f : -1.0f;
        float w = (i & 8) ? 1.0f : -1.0f;
        const bool outer = w > 0.0f;
        {
            const float nx = x * std::cos(xw) - w * std::sin(xw);
            w = x * std::sin(xw) + w * std::cos(xw);
            x = nx;
        }
        {
            const float ny = y * std::cos(yw) - w * std::sin(yw);
            w = y * std::sin(yw) + w * std::cos(yw);
            y = ny;
        }
        {
            const float nz = z * std::cos(zw) - w * std::sin(zw);
            w = z * std::sin(zw) + w * std::cos(zw);
            z = nz;
        }
        {
            const float nx = x * std::cos(xy) - y * std::sin(xy);
            y = x * std::sin(xy) + y * std::cos(xy);
            x = nx;
        }
        const float perspective4 = 2.8f / (3.4f - w);
        const float perspective3 = 3.2f / (4.0f - z * perspective4);
        const float depth = perspective3 * perspective4;
        vertices[i] = {center_x + x * perspective4 * perspective3 * 92.0f * scale,
                       center_y + y * perspective4 * perspective3 * 92.0f * scale, depth, outer};
    }
    for (int i = 0; i < 16; ++i) {
        for (int bit = 1; bit <= 8; bit <<= 1) {
            const int other = i ^ bit;
            if (other < i) continue;
            const auto& a = vertices[i];
            const auto& b = vertices[other];
            const float depth = std::clamp((a.depth + b.depth) * 0.5f, 0.45f, 1.65f);
            const auto base = a.outer && b.outer ? accent : !(a.outer || b.outer) ? link : success;
            const auto color = mix_color(base, text, std::clamp(depth * 0.28f, 0.0f, 0.45f),
                                         std::clamp(0.18f + depth * 0.42f, 0.0f, 0.88f));
            line(painter, a.x, a.y, b.x, b.y, (0.65f + depth * 0.55f) * scale, color);
        }
    }
    for (const auto& vertex : vertices) {
        const auto base = vertex.outer ? accent : link;
        circle(painter, vertex.x, vertex.y, (0.85f + vertex.depth * 1.15f) * scale,
               mix_color(base, text, 0.45f, std::clamp(vertex.depth * 0.62f, 0.35f, 1.0f)));
    }

    // (the page is "Design canvas": its empty state says what to do, not the engine's name)
    centered_text(painter, center_x, center_y + 157.0f * scale, "Describe an interface", 26.0f, text, true);   // (as "No file open" is set)
    centered_text(painter, center_x, center_y + 197.0f * scale, "It takes shape here, frame by frame.", 14.0f, muted);
}

void TesseractCanvas::paint(Rid widget, RPainter* painter, float width, float height) {
    width_ = width;
    height_ = height;
    // The first size frames the design; later size changes (a divider, a folded panel, the window)
    // keep the zoom and the view's center instead of reframing, which made the design jump.
    if (document_.consume_emptiness_change()) fitted_ = false;
    if (!fitted_) {
        fit();
    } else if (std::abs(width_ - fit_width_) > 0.5f || std::abs(height_ - fit_height_) > 0.5f) {
        pan_x_ += (width_ - fit_width_) * 0.5f;
        pan_y_ += (height_ - fit_height_) * 0.5f;
        fit_width_ = width_;
        fit_height_ = height_;
    }
    const auto content = Rwindow_get_content(Rwidget_get_window(widget));
    // The ground, dots and rules come from the palette the workflow graph and Memory Universe use,
    // read on every paint so a theme change shows on the next one.
    const auto palette = canvas_palette(widget, canvas_uses_glass(widget));
    const Color ground{palette.ground[0], palette.ground[1], palette.ground[2], 1.0f};
    const Color rule{palette.card_border[0], palette.card_border[1], palette.card_border[2], 1.0f};
    const auto text = theme_color(widget, R_COLOR_TEXT);
    const auto muted = theme_color(widget, R_COLOR_TEXT_PLACEHOLDER);
    const auto accent = theme_color(widget, R_COLOR_ACCENT);
    const auto danger = theme_color(widget, R_COLOR_DANGER);
    // Frame names are small text on the ground: each tone moves toward the text colour until it
    // reaches 4.5:1 there.
    const Color caption = readable_on(muted, text, ground);
    const Color caption_active = readable_on(accent, text, ground);
    Rdraw_rect(painter, 0.0f, 0.0f, width, height, 0.0f, ground.r, ground.g, ground.b, 1.0f);
    live_caption_ = caption;
    live_ground_ = ground;
    paint_waves(widget, painter);

    if (!document_.roots().empty()) {
        float step = 24.0f * zoom_;
        while (step < 16.0f || (width / step) * (height / step) > 4000.0f) step *= 2.0f;
        std::vector<std::array<float, 3>> lights;
        if (live_ || replaying_) {
            for (std::size_t i = 0; i < crew_.size(); ++i)
                if (crew_[i].placed) lights.push_back({pan_x_ + crew_[i].x * zoom_, pan_y_ + crew_[i].y * zoom_, static_cast<float>(i)});
        }
        const float offset_x = std::fmod(pan_x_, step);
        const float offset_y = std::fmod(pan_y_, step);
        for (float y = offset_y; y < height; y += step) {
            for (float x = offset_x; x < width; x += step) {
                // Around a maker at work the ground's dots light in its colour, more when more is happening.
                float glow = 0.0f;
                std::size_t whose = 0;
                for (std::size_t i = 0; i < lights.size(); ++i) {
                    const float dx = x - lights[i][0], dy = y - lights[i][1];
                    const float one = std::exp(-(dx * dx + dy * dy) / (2.0f * 190.0f * 190.0f));
                    if (one > glow) glow = one, whose = lights[i][2] > 0.5f ? static_cast<std::size_t>(lights[i][2]) : 0;
                }
                glow *= std::min(1.0f, 0.35f + energy_);
                if (glow > 0.04f) {
                    const auto tone = maker_color(whose);
                    Rdraw_circle(painter, x, y, 0.65f + 1.5f * glow, tone.r, tone.g, tone.b, 0.25f + 0.75f * glow);
                } else {
                    Rdraw_circle(painter, x, y, 0.65f, rule.r, rule.g, rule.b, 1.0f);
                }
            }
        }
    }

    const auto* selected_root = document_.root(document_.selected_id());
    const auto* hovered_root = document_.root(hovered_id_);
    for (const auto& root_node : document_.roots()) {
        const bool active = selected_root == &root_node || hovered_root == &root_node;
        const float caption_size = std::max(8.0f, 11.0f * zoom_);
        Rdraw_text(painter, Rfont_get_default(), caption_size,
                   pan_x_ + root_node.bounds.x * zoom_, pan_y_ + (root_node.bounds.y - 22.0f) * zoom_,
                   root_node.name.c_str(), active ? caption_active.r : caption.r, active ? caption_active.g : caption.g,
                   active ? caption_active.b : caption.b, 1.0f);
        paint_node(painter, root_node);
    }
    // Selection chrome follows the element exactly: a hairline on its bounds, square handles on the
    // corners (on the sides for text, which only resizes sideways), and its size underneath.
    const auto accent_text = theme_color(content, R_COLOR_ACCENT_TEXT);
    const auto draw_outline = [&](const TesseractNode* node, bool selected) {
        if (!node) return;
        const float x = pan_x_ + node->bounds.x * zoom_;
        const float y = pan_y_ + node->bounds.y * zoom_;
        const float w = node->bounds.width * zoom_;
        const float h = node->bounds.height * zoom_;
        Rdraw_rect_outline(painter, x, y, w, h, 0.0f, selected ? 1.5f : 1.0f, accent.r, accent.g, accent.b, selected ? 1.0f : 0.55f);
        if (!selected) return;
        const auto handle = [&](float cx, float cy) {
            Rdraw_rect(painter, cx - 4.0f, cy - 4.0f, 8.0f, 8.0f, 1.5f, 1.0f, 1.0f, 1.0f, 1.0f);
            Rdraw_rect_outline(painter, cx - 4.0f, cy - 4.0f, 8.0f, 8.0f, 1.5f, 1.0f, accent.r, accent.g, accent.b, 1.0f);
        };
        if (node->kind == TesseractNodeKind::Text) {
            handle(x, y + h * 0.5f);
            handle(x + w, y + h * 0.5f);
        } else {
            handle(x, y);
            handle(x + w, y);
            handle(x, y + h);
            handle(x + w, y + h);
        }
        const auto size = std::to_string(static_cast<int>(std::lround(node->bounds.width))) + " × " +
            std::to_string(static_cast<int>(std::lround(node->bounds.height)));
        const float label_width = text_width(Rfont_get_default(), 11.0f, size) + 12.0f;
        const float label_x = x + w * 0.5f - label_width * 0.5f;
        const float label_y = y + h + 8.0f;
        Rdraw_rect(painter, label_x, label_y, label_width, 18.0f, 4.0f, accent.r, accent.g, accent.b, 1.0f);
        Rdraw_text(painter, Rfont_get_default(), 11.0f, label_x + 6.0f, label_y + 2.0f, size.c_str(),
                   accent_text.r, accent_text.g, accent_text.b, 1.0f);
    };
    // A take on another frame says so, and can be kept: the frame it was a take on and the other takes then go.
    keeps_.clear();
    for (const auto& root_node : document_.roots()) {
        if (root_node.variant_of.empty() || !document_.find(root_node.variant_of) || live_) continue;
        const std::string label = "Keep this one";
        const float w = text_width(Rfont_get_default(), 12.0f, label) + 24.0f;
        const float kx = pan_x_ + (root_node.bounds.x + root_node.bounds.width) * zoom_ - w, ky = pan_y_ + root_node.bounds.y * zoom_ - 34.0f;
        if (root_node.bounds.width * zoom_ < w + 8.0f) continue;
        Rdraw_rect(painter, kx, ky, w, 26.0f, 13.0f, accent.r, accent.g, accent.b, 1.0f);
        Rdraw_text(painter, Rfont_get_default(), 12.0f, kx + 12.0f, ky + 5.0f, label.c_str(), accent_text.r, accent_text.g, accent_text.b, 1.0f);
        keeps_.push_back({{kx, ky, w, 26.0f}, root_node.id});
    }
    // The selection can be talked about: Ask puts the words (typed or spoken) to the agent, for that piece alone.
    ask_box_ = {};
    if (const auto* chosen = document_.find(document_.selected_id()); chosen && !dragging_ && editing_id_.empty()) {
        const std::string label = "Ask  /";
        const float w = text_width(Rfont_get_default(), 12.0f, label) + 24.0f;
        float ax = pan_x_ + (chosen->bounds.x + chosen->bounds.width) * zoom_ + 8.0f, ay = pan_y_ + chosen->bounds.y * zoom_;
        if (ax + w > width_ - 8.0f) ax = pan_x_ + chosen->bounds.x * zoom_ - w - 8.0f;
        if (ax < 8.0f) ax = std::clamp(pan_x_ + (chosen->bounds.x + chosen->bounds.width) * zoom_ - w - 8.0f, 8.0f, width_ - w - 8.0f), ay += 8.0f;
        ay = std::clamp(ay, 8.0f, std::max(8.0f, height_ - 34.0f));
        Rdraw_rect(painter, ax, ay, w, 26.0f, 13.0f, palette.card[0], palette.card[1], palette.card[2], 0.97f);
        Rdraw_rect_outline(painter, ax, ay, w, 26.0f, 13.0f, 1.0f, accent.r, accent.g, accent.b, 0.9f);
        Rdraw_text(painter, Rfont_get_default(), 12.0f, ax + 12.0f, ay + 5.0f, label.c_str(), text.r, text.g, text.b, 1.0f);
        ask_box_ = {ax, ay, w, 26.0f};
    }
    paint_live(widget, painter);
    if (!hovered_id_.empty() && hovered_id_ != document_.selected_id()) draw_outline(document_.find(hovered_id_), false);
    draw_outline(document_.find(document_.selected_id()), true);
    // Reordering inside an automatic layout: the dragged ghost and the insertion line.
    if (reorder_index_ >= 0 && dragging_) {
        Rdraw_rect(painter, drag_ghost_.x, drag_ghost_.y, drag_ghost_.width, drag_ghost_.height, 2.0f,
                   accent.r, accent.g, accent.b, 0.12f);
        Rdraw_rect_outline(painter, drag_ghost_.x, drag_ghost_.y, drag_ghost_.width, drag_ghost_.height, 2.0f, 1.0f,
                           accent.r, accent.g, accent.b, 0.7f);
        Rdraw_rect(painter, reorder_line_.x, reorder_line_.y, reorder_line_.width, reorder_line_.height, 1.0f,
                   accent.r, accent.g, accent.b, 1.0f);
    }
    // Alignment guides while a root frame snaps to another.
    // In the theme's link colour, apart from the accent of the selection they line up.
    const auto guide = theme_color(widget, R_COLOR_LINK);
    for (const float gx : guide_x_) {
        const float sx = pan_x_ + gx * zoom_;
        Rdraw_rect(painter, sx - 0.5f, 0.0f, 1.0f, height, 0.0f, guide.r, guide.g, guide.b, 1.0f);
    }
    for (const float gy : guide_y_) {
        const float sy = pan_y_ + gy * zoom_;
        Rdraw_rect(painter, 0.0f, sy - 0.5f, width, 1.0f, 0.0f, guide.r, guide.g, guide.b, 1.0f);
    }

    // The title, frame count and zoom controls are the destination's header, above the canvas.
    if (document_.roots().empty()) paint_empty(widget, painter);
    // One rule under the header, where the full-width ground begins.
    Rdraw_rect(painter, 0.0f, 0.0f, width, 1.0f, 0.0f, rule.r, rule.g, rule.b, 1.0f);
    if (!document_.error().empty()) {
        // At the top of the canvas, clear of both composer placements.
        const float error_y = 24.0f;
        Rdraw_rect(painter, 16.0f, error_y - 8.0f, width - 32.0f, 42.0f, 10.0f, palette.card[0], palette.card[1], palette.card[2], 0.96f);
        Rdraw_text(painter, Rfont_get_default(), 11.0f, 28.0f, error_y, "Document not updated · fix the JSON to recover.", danger.r, danger.g, danger.b, 1.0f);
        Rdraw_text(painter, Rfont_get_default(), 10.0f, 28.0f, error_y + 18.0f, document_.error().c_str(), muted.r, muted.g, muted.b, 1.0f);
    }
}

// The selection's handles: within 6 px of a corner or a side. Text resizes only sideways (its
// height follows its lines), so it answers to the left and right sides alone.
int TesseractCanvas::edges_at(float x, float y) const {
    const auto* node = document_.find(document_.selected_id());
    if (!node) return EdgeNone;
    const auto b = screen_bounds(document_.selected_id());
    const float reach = 6.0f;
    if (x < b.x - reach || x > b.x + b.width + reach || y < b.y - reach || y > b.y + b.height + reach) return EdgeNone;
    int edges = EdgeNone;
    const float to_left = std::abs(x - b.x);
    const float to_right = std::abs(x - (b.x + b.width));
    if (std::min(to_left, to_right) <= reach) edges |= to_left <= to_right ? EdgeLeft : EdgeRight;
    if (node->kind != TesseractNodeKind::Text) {
        const float to_top = std::abs(y - b.y);
        const float to_bottom = std::abs(y - (b.y + b.height));
        if (std::min(to_top, to_bottom) <= reach) edges |= to_top <= to_bottom ? EdgeTop : EdgeBottom;
    }
    return edges;
}

// Edges and centers of the other root frames along one axis: what a root frame snaps to.
std::vector<float> TesseractCanvas::snap_targets(bool horizontal) const {
    std::vector<float> targets;
    const auto* moving = document_.root(document_.selected_id());
    for (const auto& other : document_.roots()) {
        if (&other == moving) continue;
        const float start = horizontal ? other.bounds.x : other.bounds.y;
        const float size = horizontal ? other.bounds.width : other.bounds.height;
        targets.insert(targets.end(), {start, start + size * 0.5f, start + size});
    }
    return targets;
}

// Snaps `value` to the nearest target within 6 screen pixels; `guide` receives the target, or NaN.
float TesseractCanvas::snap_axis(float value, const std::vector<float>& targets, float& guide) const {
    guide = std::numeric_limits<float>::quiet_NaN();
    float best = 6.0f / zoom_;
    float snapped = value;
    for (const float target : targets) {
        if (std::abs(target - value) < best) {
            best = std::abs(target - value);
            snapped = target;
            guide = target;
        }
    }
    return snapped;
}

void TesseractCanvas::apply_move(TesseractNode& node, float dx, float dy, bool snap) {
    float x = start_x_ + dx;
    float y = start_y_ + dy;
    guide_x_.clear();
    guide_y_.clear();
    // Root frames snap any of their edges or their center to the other frames'.
    if (snap && document_.root(node.id) == &node) {
        const auto snap_rect = [&](float& position, float size, const std::vector<float>& targets, std::vector<float>& guides) {
            float best = 6.0f / zoom_;
            float shift = 0.0f;
            float found = std::numeric_limits<float>::quiet_NaN();
            for (const float anchor : {0.0f, size * 0.5f, size}) {
                for (const float target : targets) {
                    const float delta = target - (position + anchor);
                    if (std::abs(delta) < best) {
                        best = std::abs(delta);
                        shift = delta;
                        found = target;
                    }
                }
            }
            position += shift;
            if (!std::isnan(found)) guides.push_back(found);
        };
        snap_rect(x, node.bounds.width, snap_targets(true), guide_x_);
        snap_rect(y, node.bounds.height, snap_targets(false), guide_y_);
    }
    node.x = std::round(x);
    node.y = std::round(y);
    node.has_x = node.has_y = true;
}

// Resizes from the dragged sides: the opposite side stays put (or the center with Alt), Shift keeps
// the proportions on a corner, and root frames snap the moving side to the other frames.
void TesseractCanvas::apply_resize(TesseractNode& node, float dx, float dy, unsigned modifiers) {
    const bool left = resize_edges_ & EdgeLeft, right = resize_edges_ & EdgeRight;
    const bool top = resize_edges_ & EdgeTop, bottom = resize_edges_ & EdgeBottom;
    const bool centered = modifiers & R_MOD_ALT;
    const bool proportional = (modifiers & R_MOD_SHIFT) && (left || right) && (top || bottom);
    const float factor = centered ? 2.0f : 1.0f;
    float width = start_width_ + (right ? dx : left ? -dx : 0.0f) * factor;
    float height = start_height_ + (bottom ? dy : top ? -dy : 0.0f) * factor;
    if (proportional && start_width_ > 0.0f && start_height_ > 0.0f) {
        const float ratio = start_width_ / start_height_;
        if (std::abs(width / start_width_ - 1.0f) >= std::abs(height / start_height_ - 1.0f)) height = width / ratio;
        else width = height * ratio;
    }
    float x = start_x_;
    float y = start_y_;
    guide_x_.clear();
    guide_y_.clear();
    if (document_.root(node.id) == &node && !centered && !proportional) {
        float guide = 0.0f;
        if (right) {
            width = snap_axis(start_x_ + width, snap_targets(true), guide) - start_x_;
            if (!std::isnan(guide)) guide_x_.push_back(guide);
        } else if (left) {
            const float edge = snap_axis(start_x_ + start_width_ - width, snap_targets(true), guide);
            width = start_x_ + start_width_ - edge;
            if (!std::isnan(guide)) guide_x_.push_back(guide);
        }
        if (bottom) {
            height = snap_axis(start_y_ + height, snap_targets(false), guide) - start_y_;
            if (!std::isnan(guide)) guide_y_.push_back(guide);
        } else if (top) {
            const float edge = snap_axis(start_y_ + start_height_ - height, snap_targets(false), guide);
            height = start_y_ + start_height_ - edge;
            if (!std::isnan(guide)) guide_y_.push_back(guide);
        }
    }
    width = std::max(1.0f, std::round(width));
    height = std::max(1.0f, std::round(height));
    if (centered) {
        x = start_x_ - (width - start_width_) * 0.5f;
        y = start_y_ - (height - start_height_) * 0.5f;
    } else {
        if (left) x = start_x_ + start_width_ - width;
        if (top) y = start_y_ + start_height_ - height;
    }
    if (left || right) {
        node.width = {TesseractSizeKind::Fixed, width};
        if (node.kind == TesseractNodeKind::Text) node.text_growth = "fixed-width";
        // A child in an automatic layout keeps its place in the flow; only free nodes move.
        if ((left || centered) && !in_flow_) {
            node.x = std::round(x);
            node.has_x = true;
        }
    }
    if ((top || bottom) && node.kind != TesseractNodeKind::Text) {
        node.height = {TesseractSizeKind::Fixed, height};
        if ((top || centered) && !in_flow_) {
            node.y = std::round(y);
            node.has_y = true;
        }
    }
}

// Where a dragged child of an automatic layout would land: before the first sibling whose center
// lies past the pointer along the layout's axis.
void TesseractCanvas::update_reorder(float x, float y) {
    reorder_index_ = -1;
    const auto* node = document_.find(document_.selected_id());
    const auto* parent_node = document_.parent(document_.selected_id());
    if (!node || !parent_node) return;
    const bool vertical = parent_node->layout == "vertical";
    const float pointer = vertical ? (y - pan_y_) / zoom_ : (x - pan_x_) / zoom_;
    int index = 0;
    int self = -1;
    const TesseractNode* before = nullptr;
    const TesseractNode* last = nullptr;
    for (std::size_t i = 0; i < parent_node->children.size(); ++i) {
        const auto& sibling = parent_node->children[i];
        if (sibling.id == node->id) {
            self = static_cast<int>(i);
            continue;
        }
        if (sibling.has_x || sibling.has_y) continue;
        last = &sibling;
        const float center = vertical ? sibling.bounds.y + sibling.bounds.height * 0.5f : sibling.bounds.x + sibling.bounds.width * 0.5f;
        if (pointer > center) index = static_cast<int>(i) + 1 - (self >= 0 ? 1 : 0);
        else if (!before) before = &sibling;
    }
    reorder_index_ = index;
    // The insertion line sits in the gap before `before`, or after the last sibling.
    const float gap = parent_node->gap * 0.5f;
    const float cross_start = vertical ? parent_node->bounds.x + parent_node->padding[3] : parent_node->bounds.y + parent_node->padding[0];
    const float cross_size = vertical ? parent_node->bounds.width - parent_node->padding[1] - parent_node->padding[3]
                                      : parent_node->bounds.height - parent_node->padding[0] - parent_node->padding[2];
    float along = 0.0f;
    if (before) along = (vertical ? before->bounds.y : before->bounds.x) - gap;
    else if (last) along = (vertical ? last->bounds.y + last->bounds.height : last->bounds.x + last->bounds.width) + gap;
    else along = vertical ? node->bounds.y : node->bounds.x;
    if (vertical) reorder_line_ = {pan_x_ + cross_start * zoom_, pan_y_ + along * zoom_ - 1.0f, cross_size * zoom_, 2.0f};
    else reorder_line_ = {pan_x_ + along * zoom_ - 1.0f, pan_y_ + cross_start * zoom_, 2.0f, cross_size * zoom_};
}

// Writes what a finished drag changed into the document as one undoable step.
void TesseractCanvas::persist_drag(DragMode mode) {
    auto* selected = document_.find_mutable(document_.selected_id());
    if (!selected) return;
    auto* raw = document_.raw_node(*selected);
    if (!raw) return;
    if (mode == DragMode::Move) {
        (*raw)["x"] = selected->x;
        (*raw)["y"] = selected->y;
    } else {
        if (resize_edges_ & (EdgeLeft | EdgeRight)) {
            (*raw)["width"] = selected->width.value;
            if (selected->kind == TesseractNodeKind::Text) (*raw)["textGrowth"] = "fixed-width";
        }
        if ((resize_edges_ & (EdgeTop | EdgeBottom)) && selected->kind != TesseractNodeKind::Text) {
            (*raw)["height"] = selected->height.value;
        }
        if (selected->has_x) (*raw)["x"] = selected->x;
        if (selected->has_y) (*raw)["y"] = selected->y;
    }
    document_.save_selected();
}

int TesseractCanvas::event(Rid widget, const REvent* event) {
    if (event->type == R_EVENT_MOUSE_DOWN) {
        // The making played again is only looked at: a press ends it, and the document is the file's again.
        if (replaying_) {
            end_replay();
            Rwidget_invalidate(widget);
            return R_TRUE;
        }
        const auto inside = [&](const std::array<float, 4>& box) {
            return box[2] > 0.0f && event->local_x >= box[0] && event->local_x <= box[0] + box[2] && event->local_y >= box[1] && event->local_y <= box[1] + box[3];
        };
        if (event->button == R_MOUSE_LEFT && inside(ask_box_)) {
            ask_requested_ = true;
            return R_TRUE;
        }
        for (const auto& [box, take] : keeps_) {
            if (event->button != R_MOUSE_LEFT || !inside(box)) continue;
            if (document_.keep_variant(take)) kept_variant_ = true, fitted_ = false;
            Rwidget_invalidate(widget);
            return R_TRUE;
        }
        // A face follows its maker: the view stays with it until the face is clicked again.
        for (const auto& [box, name] : faces_) {
            if (event->local_x < box[0] || event->local_x > box[0] + box[2] || event->local_y < box[1] || event->local_y > box[1] + box[3]) continue;
            follow_ = follow_ == name ? std::string() : name;
            Rwidget_invalidate(widget);
            return R_TRUE;
        }
        follow_.clear();
    } else if (event->type == R_EVENT_MOUSE_WHEEL) {
        follow_.clear();   // (moving the view oneself lets go of who was followed)
        view_touched_ = true;
    }
    switch (event->type) {
    case R_EVENT_MOUSE_DOWN: {
        Rwidget_focus(widget);
        if (event->button != R_MOUSE_LEFT) return R_TRUE;
        down_x_ = event->local_x;
        down_y_ = event->local_y;
        dragging_ = false;
        drag_mode_ = DragMode::None;
        // Ctrl+click on Linux and Windows (Cmd+click on macOS) picks the deepest element.
        const auto chain = chain_at(down_x_, down_y_);
        const TesseractNode* node = (event->modifiers & (R_MOD_CTRL | R_MOD_SUPER)) ? (chain.empty() ? nullptr : chain.back())
                                                                                   : scoped_pick(chain, event->clicks >= 2);
        // A handle of the current selection wins over whatever lies under it.
        if (edges_at(down_x_, down_y_) != EdgeNone) node = document_.find(document_.selected_id());
        if (space_down_) node = nullptr;
        if (!node) {
            document_.clear_selection();
            drag_mode_ = DragMode::Pan;
            tracking_ = true;
            return R_TRUE;
        }
        document_.select(node->id);
        if (event->clicks >= 2 && node->kind == TesseractNodeKind::Text) {
            text_edit_requested_ = true;
            tracking_ = false;
            Rwidget_invalidate(widget);
            return R_TRUE;
        }
        resize_edges_ = edges_at(down_x_, down_y_);
        drag_mode_ = resize_edges_ != EdgeNone ? DragMode::Resize : DragMode::Move;
        start_width_ = node->bounds.width;
        start_height_ = node->bounds.height;
        start_x_ = node->x;
        start_y_ = node->y;
        in_flow_ = false;
        if (const auto* parent_node = document_.parent(document_.selected_id())) {
            if (!node->has_x) start_x_ = node->bounds.x - parent_node->bounds.x - parent_node->padding[3];
            if (!node->has_y) start_y_ = node->bounds.y - parent_node->bounds.y - parent_node->padding[0];
            in_flow_ = parent_node->layout != "none" && !node->has_x && !node->has_y;
        } else {
            if (!node->has_x) start_x_ = node->bounds.x;
            if (!node->has_y) start_y_ = node->bounds.y;
        }
        tracking_ = true;
        Rwidget_invalidate(widget);
        return R_TRUE;
    }
    case R_EVENT_MOUSE_MOVE:
        if (tracking_) {
            const float dx = event->local_x - down_x_;
            const float dy = event->local_y - down_y_;
            if (dx * dx + dy * dy > 12.0f) dragging_ = true;
            if (dragging_) {
                navigating_ = true;
                if (drag_mode_ == DragMode::Pan) {
                    pan_x_ += event->delta_x;
                    pan_y_ += event->delta_y;
                    Rwidget_set_cursor(widget, R_CURSOR_MOVE);
                } else if (auto* selected = document_.find_mutable(document_.selected_id())) {
                    if (drag_mode_ == DragMode::Move && in_flow_) {
                        // A child of an automatic layout is reordered, not placed: it stays in
                        // the flow while a ghost follows the pointer and a line shows where it lands.
                        const auto origin = screen_bounds(document_.selected_id());
                        drag_ghost_ = {origin.x + dx, origin.y + dy, origin.width, origin.height};
                        update_reorder(event->local_x, event->local_y);
                        Rwidget_set_cursor(widget, R_CURSOR_MOVE);
                        Rwidget_invalidate(widget);
                        return R_TRUE;
                    } else if (drag_mode_ == DragMode::Move) {
                        // Ctrl/Cmd while dragging turns snapping off for fine placement.
                        apply_move(*selected, dx / zoom_, dy / zoom_, !(event->modifiers & (R_MOD_CTRL | R_MOD_SUPER)));
                        Rwidget_set_cursor(widget, R_CURSOR_MOVE);
                    } else if (drag_mode_ == DragMode::Resize) {
                        apply_resize(*selected, dx / zoom_, dy / zoom_, event->modifiers);
                        Rwidget_set_cursor(widget, cursor_for_edges(resize_edges_));
                    }
                    document_.layout();
                }
                Rwidget_invalidate(widget);
            }
        } else {
            const auto chain = chain_at(event->local_x, event->local_y);
            const auto* node = (event->modifiers & (R_MOD_CTRL | R_MOD_SUPER)) ? (chain.empty() ? nullptr : chain.back())
                                                                               : scoped_pick(chain, false);
            const std::string next = node ? node->id : "";
            if (next != hovered_id_) {
                hovered_id_ = next;
                Rwidget_invalidate(widget);
            }
            const int edges = edges_at(event->local_x, event->local_y);
            Rwidget_set_cursor(widget, edges != EdgeNone ? cursor_for_edges(edges) : node ? R_CURSOR_HAND : R_CURSOR_ARROW);
        }
        return R_TRUE;
    case R_EVENT_MOUSE_UP: {
        if (event->button != R_MOUSE_LEFT) return R_TRUE;
        const auto completed_mode = drag_mode_;
        const bool commit = tracking_ && dragging_ && (completed_mode == DragMode::Move || completed_mode == DragMode::Resize);
        tracking_ = false;
        dragging_ = false;
        drag_mode_ = DragMode::None;
        guide_x_.clear();
        guide_y_.clear();
        if (commit && completed_mode == DragMode::Move && in_flow_) {
            const int index = reorder_index_;
            const auto id = document_.selected_id();
            reorder_index_ = -1;
            if (document_.move_in_flow(index)) document_.select(id);
        } else if (commit) {
            persist_drag(completed_mode);
        }
        reorder_index_ = -1;
        Rwidget_set_cursor(widget, R_CURSOR_ARROW);
        Rwidget_invalidate(widget);
        return R_TRUE;
    }
    case R_EVENT_MOUSE_WHEEL:
        // A trackpad swipe moves the view (pinch zooms, see App::pump); a mouse wheel, or Ctrl/Cmd
        // with the trackpad, zooms at the pointer.
        if (platform::precise_scrolling() && !(event->modifiers & (R_MOD_CTRL | R_MOD_SUPER))) {
            pan_x_ += event->wheel_x * platform::kWheelLine;   // (as far as the fingers went)
            pan_y_ += event->wheel_y * platform::kWheelLine;
        } else {
            zoom_at(event->local_x, event->local_y, std::exp(event->wheel_y * 0.12f));
        }
        Rwidget_invalidate(widget);
        return R_TRUE;
    case R_EVENT_MOUSE_LEAVE:
        if (!tracking_) {
            hovered_id_.clear();
            Rwidget_invalidate(widget);
        }
        return tracking_ ? R_TRUE : R_FALSE;
    case R_EVENT_KEY_DOWN:
        // "/" with something selected: tell the agent about it.
        if (event->key == R_KEY_SLASH && !(event->modifiers & (R_MOD_CTRL | R_MOD_SUPER | R_MOD_ALT)) && !document_.selected_id().empty()) {
            ask_requested_ = true;
            return R_TRUE;
        }
        // While it is made: F follows the work, 1 to 9 follow a maker, Escape lets go.
        if ((live_ || replaying_) && !(event->modifiers & (R_MOD_CTRL | R_MOD_SUPER | R_MOD_ALT))) {
            if (event->key == R_KEY_F) {
                follow_ = follow_ == "*" ? std::string() : "*";
                Rwidget_invalidate(widget);
                return R_TRUE;
            }
            if (event->key >= R_KEY_1 && event->key <= R_KEY_9 && static_cast<std::size_t>(event->key - R_KEY_1) < crew_.size()) {
                const auto& name = crew_[static_cast<std::size_t>(event->key - R_KEY_1)].name;
                follow_ = follow_ == name ? std::string() : name;
                Rwidget_invalidate(widget);
                return R_TRUE;
            }
            if (event->key == R_KEY_ESCAPE && !follow_.empty() && !tracking_) {
                follow_.clear();
                Rwidget_invalidate(widget);
                return R_TRUE;
            }
        }
        // Ctrl+Z / Ctrl+Shift+Z / Ctrl+Y (Cmd on macOS) undo and redo canvas edits.
        if ((event->modifiers & (R_MOD_CTRL | R_MOD_SUPER)) && (event->key == R_KEY_Z || event->key == R_KEY_Y)) {
            const bool redo_requested = event->key == R_KEY_Y || (event->modifiers & R_MOD_SHIFT);
            if (redo_requested ? document_.redo() : document_.undo()) Rwidget_invalidate(widget);
            return R_TRUE;
        }
        // Escape during a drag puts the element back where it was.
        if (event->key == R_KEY_ESCAPE && tracking_) {
            tracking_ = dragging_ = false;
            drag_mode_ = DragMode::None;
            guide_x_.clear();
            guide_y_.clear();
            reorder_index_ = -1;
            document_.load();
            Rwidget_set_cursor(widget, R_CURSOR_ARROW);
            Rwidget_invalidate(widget);
            return R_TRUE;
        }
        // Ctrl+D (Cmd+D on macOS) duplicates the selection.
        if ((event->modifiers & (R_MOD_CTRL | R_MOD_SUPER)) && event->key == R_KEY_D) {
            if (document_.duplicate_selected()) Rwidget_invalidate(widget);
            return R_TRUE;
        }
        // Arrows move the selection by a pixel (ten with Shift); with nothing selected they pan.
        if (!document_.selected_id().empty() && (event->key == R_KEY_LEFT || event->key == R_KEY_RIGHT ||
                                      event->key == R_KEY_UP || event->key == R_KEY_DOWN)) {
            // Inside an automatic layout the arrows along its axis reorder instead.
            const auto* node = document_.find(document_.selected_id());
            const auto* parent_node = document_.parent(document_.selected_id());
            if (node && parent_node && parent_node->layout != "none" && !node->has_x && !node->has_y) {
                const bool vertical = parent_node->layout == "vertical";
                const int index = static_cast<int>(node->path.back());
                int to = index;
                if (vertical && event->key == R_KEY_UP) to = index - 1;
                else if (vertical && event->key == R_KEY_DOWN) to = index + 1;
                else if (!vertical && event->key == R_KEY_LEFT) to = index - 1;
                else if (!vertical && event->key == R_KEY_RIGHT) to = index + 1;
                const auto id = document_.selected_id();
                if (to != index && to >= 0 && document_.move_in_flow(to)) {
                    document_.select(id);
                    Rwidget_invalidate(widget);
                }
                return R_TRUE;
            }
            const float step = (event->modifiers & R_MOD_SHIFT) ? 10.0f : 1.0f;
            const float nx = event->key == R_KEY_LEFT ? -step : event->key == R_KEY_RIGHT ? step : 0.0f;
            const float ny = event->key == R_KEY_UP ? -step : event->key == R_KEY_DOWN ? step : 0.0f;
            if (document_.nudge_selected(nx, ny)) Rwidget_invalidate(widget);
            return R_TRUE;
        }
        // Delete or Backspace removes the selected element (undoable with Cmd/Ctrl+Z).
        if ((event->key == R_KEY_DELETE || event->key == R_KEY_BACKSPACE) && !(event->modifiers & (R_MOD_CTRL | R_MOD_SUPER | R_MOD_ALT))) {
            if (document_.delete_selected()) Rwidget_invalidate(widget);
            return R_TRUE;
        }
        if (event->key == R_KEY_SPACE) space_down_ = true;
        else if (event->key == R_KEY_0) fit();
        else if (event->key == R_KEY_EQUAL || event->key == R_KEY_KP_ADD) zoom_by(1.15f);
        else if (event->key == R_KEY_MINUS || event->key == R_KEY_KP_SUBTRACT) zoom_by(1.0f / 1.15f);
        else if (event->key == R_KEY_LEFT) pan_x_ += 30.0f;
        else if (event->key == R_KEY_RIGHT) pan_x_ -= 30.0f;
        else if (event->key == R_KEY_UP) pan_y_ += 30.0f;
        else if (event->key == R_KEY_DOWN) pan_y_ -= 30.0f;
        else if (event->key == R_KEY_PAGE_DOWN || event->key == R_KEY_PAGE_UP) {
            // The keyboard's way to select: the next or previous element beside the selected one,
            // or the first frame when nothing is selected. Enter goes inside, Shift+Enter back out.
            const auto* selected = document_.find(document_.selected_id());
            if (!selected) {
                if (document_.roots().empty()) return R_FALSE;
                document_.select(document_.roots().front().id);
            } else if (!selected->path.empty()) {
                const auto* parent_node = document_.parent(document_.selected_id());
                const auto& siblings = parent_node ? parent_node->children : document_.roots();
                const int count = static_cast<int>(siblings.size());
                const int to = std::clamp(static_cast<int>(selected->path.back()) + (event->key == R_KEY_PAGE_DOWN ? 1 : -1), 0, count - 1);
                if (to >= 0) document_.select(siblings[to].id);
            }
        }
        else if (event->key == R_KEY_ENTER) {
            const auto* selected = document_.find(document_.selected_id());
            if (!selected && !document_.roots().empty()) document_.select(document_.roots().front().id);
            else if (selected && (event->modifiers & R_MOD_SHIFT)) {
                if (const auto* parent_node = document_.parent(document_.selected_id())) document_.select(parent_node->id);
            } else if (selected && selected->kind == TesseractNodeKind::Text) text_edit_requested_ = true;
            else if (selected && !selected->children.empty()) document_.select(selected->children.front().id);
        }
        else if (event->key == R_KEY_ESCAPE) clear_selection();
        else return R_FALSE;
        Rwidget_invalidate(widget);
        return R_TRUE;
    case R_EVENT_KEY_UP:
        if (event->key == R_KEY_SPACE) {
            space_down_ = false;
            return R_TRUE;
        }
        return R_FALSE;
    default:
        return R_FALSE;
    }
}

} // namespace stellar
