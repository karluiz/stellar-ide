#include "tesseract.hpp"

#include "memory.hpp"
#include "platform.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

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
}

bool TesseractCanvas::reload_if_changed() {
    // Never under a drag: the in-memory move would be lost.
    if (tracking_) return false;
    return document_.reload_if_changed();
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
    // Frame the design in the free area: under a top margin that leaves room for the frame names,
    // above the bottom margin, and left of the floating prompt panel in the bottom-right corner (412px).
    const float top = 24.0f;
    const float bottom = 40.0f;
    const float right = width_ > 900.0f ? reserved_right_ : 0.0f;
    const float available_width = std::max(100.0f, width_ - right - 100.0f);
    const float available_height = std::max(100.0f, height_ - top - bottom);
    zoom_ = std::clamp(std::min(available_width / std::max(1.0f, max_x - min_x),
                                available_height / std::max(1.0f, max_y - min_y)), 0.15f, 1.6f);
    pan_x_ = (width_ - right) * 0.5f - (min_x + max_x) * 0.5f * zoom_;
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
    const float x = pan_x_ + node.bounds.x * zoom_;
    const float y = pan_y_ + node.bounds.y * zoom_;
    const float width = node.bounds.width * zoom_;
    const float height = node.bounds.height * zoom_;
    if (node.kind == TesseractNodeKind::Frame || node.kind == TesseractNodeKind::Rect) {
        if (!node.fill.empty()) {
            const auto fill = tesseract_color(node.fill, document_.variables(), node.opacity);
            Rdraw_rect(painter, x, y, width, height, node.corner_radius * zoom_, fill.r, fill.g, fill.b, fill.a);
        }
        if (!node.stroke.empty() && node.stroke_width > 0.0f) {
            const auto stroke = tesseract_color(node.stroke, document_.variables(), node.opacity);
            Rdraw_rect_outline(painter, x, y, width, height, node.corner_radius * zoom_, std::max(0.5f, node.stroke_width * zoom_),
                               stroke.r, stroke.g, stroke.b, stroke.a);
        }
    } else {
        // The text being edited inline is drawn by the editor on top; painting it here too doubled it.
        if (node.id == editing_id_) return;
        const auto fill = tesseract_color(node.fill.empty() ? "$ink" : node.fill, document_.variables(), node.opacity);
        const Rid font = font_for(node);
        const auto lines = document_.wrap(node, node.text_growth == "auto" ? 0.0f : node.bounds.width);
        const float line_step = node.font_size * node.line_height * zoom_;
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
    if (reduce_motion || !empty()) return false;
    time_ += std::max(delta, 0.0);
    if (time_ - animation_frame_ < 1.0 / 30.0) return false;
    animation_frame_ = time_;
    return true;
}

float TesseractCanvas::empty_scale() const {
    return std::clamp(std::min(width_ / 760.0f, height_ / 640.0f), 0.55f, 1.35f);
}

float TesseractCanvas::intro_bottom() const {
    // The last intro line is 12px text drawn from its top at 223 (scaled) under the hypercube.
    return height_ * 0.34f + 223.0f * empty_scale() + 16.0f;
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
    centered_text(painter, center_x, center_y + 223.0f * scale, "Edit directly, or select a frame and ask the agent to refine it.", 12.0f, muted);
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

    if (!document_.roots().empty()) {
        float step = 24.0f * zoom_;
        while (step < 16.0f || (width / step) * (height / step) > 4000.0f) step *= 2.0f;
        const float offset_x = std::fmod(pan_x_, step);
        const float offset_y = std::fmod(pan_y_, step);
        for (float y = offset_y; y < height; y += step) {
            for (float x = offset_x; x < width; x += step) {
                Rdraw_circle(painter, x, y, 0.65f, rule.r, rule.g, rule.b, 1.0f);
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
            pan_x_ += event->wheel_x;
            pan_y_ += event->wheel_y;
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
