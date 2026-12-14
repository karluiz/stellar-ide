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

enum class TesseractNodeKind { Frame, Text, Rect };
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

    bool restore(std::vector<std::string>& from, std::vector<std::string>& to);
    bool commit_document();
};

} // namespace stellar
