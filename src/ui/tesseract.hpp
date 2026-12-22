#pragma once

#include "tesseract_document.hpp"

#include <Raven.h>

#include <array>
#include <map>
#include <optional>
#include <string>
#include <utility>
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
    void set_reserved_bottom(float height) { reserved_bottom_ = height; }
    void open(const std::filesystem::path& file);
    bool reload_if_changed();

    // Live creation: while a run makes the document, every write is shown as it lands. What is new
    // pops in, the part in work wears its maker's colour with a cursor that names it, parts still to
    // come stand as dashed outlines, and with several makers each has a face (a click follows it).
    // `lead`: what the agent without a name of its own is called.
    void set_live(bool running, const std::string& lead = "agent");
    bool live() const { return live_; }
    // What the agent is doing between writes ("Reading PRODUCT.md"): shown under the makers.
    void set_live_status(const std::string& status);
    // The dock's line while it is made: the part in work and how far ("Companions · 3 of 5 · next: How it plays").
    std::string live_line() const;
    // How many makers have written in this run.
    std::size_t crew() const { return crew_.size(); }
    // The making, kept as its moments, played again on the canvas. Any press ends it.
    // The document alone, every frame of it in a `width` by `height` picture: what the agent is
    // given to look at (stellar-ide shot). `size` says how large a picture the document asks for.
    void paint_plain(RPainter* painter, float width, float height);
    void plain_size(int& width, int& height) const;
    // True once after the person asked, on the canvas, to tell the agent about the selection.
    // The root frame holding `id`, or null.
    const TesseractNode* root(const std::string& id) const { return document_.root(id); }
    bool consume_ask_request() { return std::exchange(ask_requested_, false); }
    // True once after one take was kept (the others are gone from the document).
    bool consume_kept_variant() { return std::exchange(kept_variant_, false); }
    bool can_replay() const { return !live_ && !replaying_ && takes_.size() >= 3; }
    bool replaying() const { return replaying_; }
    void replay();

    void paint(Rid widget, RPainter* painter, float width, float height);
    int event(Rid widget, const REvent* event);
    bool advance(double delta, bool reduce_motion);
    bool empty() const { return document_.empty(); }
    // The canvas size at the last paint, and where the empty state's intro text ends, so the
    // prompt can sit centred under that text while there is nothing to design around.
    float width() const { return width_; }
    float height() const { return height_; }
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
    float reserved_bottom_ = 0.0f;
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

    struct LiveMark { double born = -1.0, touched = -1.0; std::uint32_t sign = 0; };
    struct Maker {
        std::string name, section, node;   // who, the part it holds, and the piece it last wrote
        float x = 0.0f, y = 0.0f;          // its cursor, in the document's coordinates
        bool placed = false;
        double at = 0.0;
        std::vector<std::pair<double, std::string>> trail;   // the pieces of its last write, each with when it lands
        std::string look;      // between writes: the piece it is looking over
        long look_slot = -1;
    };
    struct Pulse { float x = 0.0f, y = 0.0f; double at = 0.0; std::size_t tone = 0; };
    std::vector<Pulse> pulses_;       // a ring where each piece lands
    std::string status_;              // what the lead is doing between writes, as the run reports it
    float energy_ = 0.0f;             // how much is happening: what the ground's dots light with
    double wave_frame_ = 0.0;
    void paint_waves(Rid widget, RPainter* painter);
    bool live_ = false, replaying_ = false, reduce_motion_ = false, live_changed_ = false, view_touched_ = false;
    std::string lead_ = "agent", follow_;
    std::map<std::string, LiveMark> marks_;
    std::vector<Maker> crew_;
    std::vector<std::string> takes_;                 // the document at each write of the last run
    std::vector<std::pair<std::array<float, 4>, std::string>> faces_;   // where each face is drawn, to click
    double last_change_ = -10.0, ring_at_ = -10.0, replay_at_ = 0.0, live_painted_ = 0.0, live_frame_ = 0.0;
    std::size_t replay_index_ = 0;
    // Following: the view is a camera that eases to where the work is (its centre in the document's
    // coordinates and its zoom, each with its own speed), and changes whom it follows only after
    // that one has been the latest for a moment, so it never jumps or swings between two makers.
    bool cam_on_ = false;
    float cam_x_ = 0.0f, cam_y_ = 0.0f, cam_z_ = 0.0f, cam_vx_ = 0.0f, cam_vy_ = 0.0f, cam_vz_ = 0.0f;
    float aim_x_ = 0.0f, aim_y_ = 0.0f, aim_z_ = 0.0f;
    std::string follow_pick_, follow_next_;
    double follow_next_at_ = 0.0;
    bool ask_requested_ = false, kept_variant_ = false;
    std::array<float, 4> ask_box_{};                                   // the selection's Ask, to click
    std::vector<std::pair<std::array<float, 4>, std::string>> keeps_;  // each take's Keep, to click
    void note_changes(bool baseline);
    void end_replay();
    const TesseractNode* section_of(const TesseractNode& node) const;
    void paint_live(Rid widget, RPainter* painter);
    TesseractColor live_caption_, live_ground_;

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
