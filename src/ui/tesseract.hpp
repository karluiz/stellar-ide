#pragma once

#include "tesseract_document.hpp"

#include <Raven.h>

#include <optional>
#include <string>
#include <vector>

namespace stellar {

// The desktop view of a TesseractDocument: zoom and pan, the design-tool pointer and keyboard
// handling, and painting. Document state (nodes, selection, edits, undo) lives in the core.
class TesseractCanvas {
public:
    TesseractCanvas();
    using TesseractColor = stellar::TesseractColor;

    TesseractDocument& document() { return document_; }
    const TesseractDocument& document() const { return document_; }

    // Zooms by `factor` around a point in canvas coordinates (trackpad pinch).
    void pinch(float x, float y, float factor) { zoom_at(x, y, factor); }
    // Width at the right edge that a floating panel covers; Fit frames designs left of it.
    void set_reserved_right(float width) { reserved_right_ = width; }
    void open(const std::filesystem::path& file);
    bool reload_if_changed();

    void paint(Rid widget, RPainter* painter, float width, float height);
    int event(Rid widget, const REvent* event);
    bool advance(double delta, bool reduce_motion);
    bool empty() const { return document_.empty(); }
    // The canvas size at the last paint, and where the empty state's intro text ends, so the
    // prompt can sit centred under that text while there is nothing to design around.
    float width() const { return width_; }
    float height() const { return height_; }
    float intro_bottom() const;
    void fit();
    void zoom_by(float factor);
    float zoom_percent() const;
    TesseractRect screen_bounds(const std::string& id) const;

    const std::filesystem::path& file() const { return document_.file(); }
    const std::vector<TesseractNode>& roots() const { return document_.roots(); }
    const TesseractNode* find(const std::string& id) const { return document_.find(id); }
    const std::string& selected_id() const { return document_.selected_id(); }
    // The root frame holding the selection, or null when nothing is selected.
    const TesseractNode* selected_root() const { return document_.root(document_.selected_id()); }
    const std::map<std::string, std::string>& variables() const { return document_.variables(); }
    const std::string& error() const { return document_.error(); }
    std::string selection_context() const { return document_.selection_context(); }
    std::string agent_guide(const std::optional<std::string>& frozen_selection = std::nullopt) const {
        return document_.agent_guide(frozen_selection);
    }
    void select(const std::string& id) { document_.select(id); }
    void clear_selection();
    bool consume_text_edit_request();
    bool update_selected_text(const std::string& text) { return document_.update_selected_text(text); }
    // While a text node is edited inline, the canvas leaves it to the editor drawn above it.
    void set_editing(const std::string& id);
    TesseractColor text_color(const TesseractNode& node) const { return document_.text_color(node); }
    bool undo() { return document_.undo(); }
    bool redo() { return document_.redo(); }
    bool can_undo() const { return document_.can_undo(); }
    bool delete_selected() { return document_.delete_selected(); }
    bool duplicate_selected() { return document_.duplicate_selected(); }
    bool nudge_selected(float dx, float dy) { return document_.nudge_selected(dx, dy); }

private:
    enum class DragMode { None, Pan, Move, Resize };
    // Which side or corner of the selection a resize drags; bit flags combine into corners.
    enum Edge { EdgeNone = 0, EdgeLeft = 1, EdgeRight = 2, EdgeTop = 4, EdgeBottom = 8 };

    TesseractDocument document_;
    std::string hovered_id_;
    float zoom_ = 0.85f;
    float reserved_right_ = 412.0f;
    float pan_x_ = 40.0f;
    float pan_y_ = 40.0f;
    float width_ = 0.0f;
    float height_ = 0.0f;
    float fit_width_ = 0.0f;
    float fit_height_ = 0.0f;
    bool fitted_ = false;
    bool navigating_ = false;
    double time_ = 0.0;
    double animation_frame_ = 0.0;
    bool tracking_ = false;
    bool dragging_ = false;
    bool space_down_ = false;
    bool text_edit_requested_ = false;
    DragMode drag_mode_ = DragMode::None;
    float down_x_ = 0.0f;
    float down_y_ = 0.0f;
    float start_x_ = 0.0f;
    float start_y_ = 0.0f;
    float start_width_ = 0.0f;
    float start_height_ = 0.0f;
    int resize_edges_ = EdgeNone;
    bool in_flow_ = false;
    // Dragging a child of an automatic layout reorders it: where it would land among its siblings
    // (-1: no change) and, for painting, the insertion line and the dragged ghost (screen space).
    int reorder_index_ = -1;
    TesseractRect reorder_line_;
    TesseractRect drag_ghost_;
    void update_reorder(float x, float y);
    // Alignment guides shown while a root frame snaps to another one (world coordinates).
    std::vector<float> guide_x_;
    std::vector<float> guide_y_;
    int edges_at(float x, float y) const;
    void apply_resize(TesseractNode& node, float dx, float dy, unsigned modifiers);
    void apply_move(TesseractNode& node, float dx, float dy, bool snap);
    float snap_axis(float value, const std::vector<float>& targets, float& guide) const;
    std::vector<float> snap_targets(bool horizontal) const;
    void persist_drag(DragMode mode);
    std::string editing_id_;

    void paint_empty(Rid widget, RPainter* painter);
    float empty_scale() const;
    void paint_node(RPainter* painter, const TesseractNode& node);
    const TesseractNode* hit_root(float x, float y) const;
    const TesseractNode* hit_deepest(float x, float y) const;
    // Every node under a point, from its root frame down to the deepest element.
    std::vector<const TesseractNode*> chain_at(float x, float y) const;
    // What a click selects, as in design tools: the root's direct child first, a sibling of the
    // current selection next, and one level deeper on a double-click.
    const TesseractNode* scoped_pick(const std::vector<const TesseractNode*>& chain, bool deeper) const;
    void zoom_at(float x, float y, float factor);
};

// The display face for the canvas's empty state, the one every other empty state's title has.
void tesseract_set_display_font(Rid font);

} // namespace stellar
