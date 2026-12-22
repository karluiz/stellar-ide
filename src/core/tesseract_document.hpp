#pragma once

#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace stellar {

enum class TesseractNodeKind { Frame, Text, Rect, Image };
enum class TesseractSizeKind { Fit, Fixed, Fill };

struct TesseractDimension {
    TesseractSizeKind kind = TesseractSizeKind::Fit;
    float value = 0.0f;
};

struct TesseractRect {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

struct TesseractNode {
    TesseractNodeKind kind = TesseractNodeKind::Frame;
    std::string id;
    std::string name;
    std::string content;
    std::string layout = "horizontal";
    std::string justify_content = "start";
    std::string align_items = "start";
    std::string fill;
    std::string stroke;
    std::string font_family;
    std::string font_weight;
    std::string text_align = "left";
    std::string text_growth = "auto";
    TesseractDimension width;
    TesseractDimension height;
    float x = 0.0f;
    float y = 0.0f;
    bool has_x = false;
    bool has_y = false;
    float padding[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float gap = 0.0f;
    float corner_radius = 0.0f;
    float stroke_width = 0.0f;
    float font_size = 14.0f;
    float line_height = 1.3f;
    float opacity = 1.0f;
    bool clip = false;
    // While the agent builds: a part still to come (drawn as a dashed outline with its name, its
    // children not yet), and who made the part (a sub-agent's name; "" for the lead).
    bool planned = false;
    std::string by;
    // A picture (kind Image): a file, by its path from the workspace, or an SVG written in the
    // document; how it sits in its box ("cover", "contain" or "fill").
    std::string src, svg, fit = "cover";
    // A soft shadow under a frame, rect or image: offset, blur, colour. None when blur and offset are 0.
    float shadow_x = 0.0f, shadow_y = 0.0f, shadow_blur = 0.0f;
    std::string shadow_color;
    // A root frame that is one take on another: that frame's id.
    std::string variant_of;
    TesseractRect bounds;
    float measured_width = 0.0f;
    float measured_height = 0.0f;
    std::size_t line_count = 1;
    std::vector<std::size_t> path;
    std::vector<TesseractNode> children;
};

struct TesseractColor { float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f; };

// A colour from the document: #RGB, #RRGGBB, #RRGGBBAA or a $variable, times `opacity`.
TesseractColor tesseract_color(const std::string& raw, const std::map<std::string, std::string>& variables, float opacity = 1.0f);

// A fill that goes from one colour to others: "linear-gradient(135deg, #A, #B[, …])". `angle` in
// degrees as CSS counts them (0 up, 90 to the right, 180 down). Empty `stops` when `fill` is not one.
struct TesseractGradient {
    float angle = 180.0f;
    std::vector<TesseractColor> stops;
};
TesseractGradient tesseract_gradient(const std::string& fill, const std::map<std::string, std::string>& variables, float opacity = 1.0f);

// What the workspace's own design already fixes, for the agent to build with: colours and fonts
// declared as CSS custom properties or in a Tailwind configuration. Empty when it declares none.
std::string tesseract_project_tokens(const std::filesystem::path& workspace);

// Width of one line of `text` in `node`'s font at `size`. The desktop app installs its toolkit's
// font measure; without one the document estimates from the text's length.
using TesseractTextMeasure = std::function<float(const TesseractNode& node, float size, const std::string& text)>;

// The Tesseract UI document, `.stellar/tesseract.json`: parsing, layout, the selection, the user's
// edits with their undo history, and the contract the agent writes against. It knows nothing of
// how it is drawn; the desktop canvas (ui/tesseract.hpp) and any remote client sit on top of it.
class TesseractDocument {
public:
    void set_text_measure(TesseractTextMeasure measure);
    float measure_text(const TesseractNode& node, float size, const std::string& text) const;
    // A text node's lines when wrapped at `max_width` (0: only at line breaks).
    std::vector<std::string> wrap(const TesseractNode& node, float max_width) const;

    void open(const std::filesystem::path& file);
    // Reloads when someone else (usually the agent) rewrote the file; polled at most every 350 ms.
    bool reload_if_changed();
    // Reads the file again, dropping in-memory changes that were not committed (a cancelled drag).
    void load();
    // Places every node again after in-memory changes (a drag in progress).
    void layout();
    // True once after the document went from empty to not empty or back.
    bool consume_emptiness_change() { return std::exchange(emptiness_changed_, false); }

    // The document as text, as it stands on disk, and showing another version of it without writing
    // it (a moment of its making, replayed): load() brings the file's own back.
    const std::string& text() const { return saved_document_; }
    bool preview(const std::string& text);

    bool empty() const { return roots_.empty(); }
    const std::filesystem::path& file() const;
    const std::vector<TesseractNode>& roots() const;
    const std::map<std::string, std::string>& variables() const { return variables_; }
    const std::string& error() const;
    const TesseractNode* find(const std::string& id) const;
    TesseractNode* find_mutable(const std::string& id);
    const TesseractNode* parent(const std::string& id) const;
    // The root frame holding `id`, or null.
    const TesseractNode* root(const std::string& id) const;
    // The JSON object behind a node, to write an edit into before save_selected().
    nlohmann::json* raw_node(const TesseractNode& node);

    const std::string& selected_id() const;
    void select(const std::string& id);
    void clear_selection();
    std::string selection_context() const;
    std::string agent_guide(const std::optional<std::string>& frozen_selection = std::nullopt) const;
    // The colour a text node is drawn with.
    TesseractColor text_color(const TesseractNode& node) const;

    // Every edit below is written to the file as one undoable step. Agent rewrites of the document
    // clear the history so an undo never silently reverts the agent's work.
    bool undo();
    bool redo();
    bool can_undo() const { return !undo_stack_.empty(); }
    bool save_selected();
    bool update_selected_text(const std::string& text);
    // Removes the selected element.
    bool delete_selected();
    // Copies the selected element (with fresh ids) next to it and selects the copy.
    bool duplicate_selected();
    // Moves the selected element by whole pixels.
    bool nudge_selected(float dx, float dy);
    // Moves the selected child to another position among its siblings.
    bool move_in_flow(int to_index);
    // Root frames that are takes on `id` (their "variantOf" names it).
    std::vector<const TesseractNode*> variants_of(const std::string& id) const;
    // Keeps one take: the frame it was a take on and the other takes go, and it stands where that frame stood.
    bool keep_variant(const std::string& id);

private:
    std::filesystem::path file_;
    std::filesystem::file_time_type modified_{};
    bool has_modified_ = false;
    bool emptiness_changed_ = false;
    nlohmann::json document_ = nlohmann::json::object();
    std::vector<TesseractNode> roots_;
    std::map<std::string, std::string> variables_;
    std::string selected_id_;
    std::string error_;
    std::chrono::steady_clock::time_point next_poll_{};
    std::string saved_document_;
    std::vector<std::string> undo_stack_;
    std::vector<std::string> redo_stack_;
    TesseractTextMeasure measure_;

    void read(const nlohmann::json& document);
    bool restore(std::vector<std::string>& from, std::vector<std::string>& to);
    bool commit_document();
};

} // namespace stellar
