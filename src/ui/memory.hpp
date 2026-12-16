#pragma once

#include "knowledge.hpp"
#include "universe.hpp"

#include <Raven.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace stellar {

/** Ground, cards and borders for custom canvases and workflow NodeGraphs. */
struct CanvasPalette {
    float ground[4]{};
    float card[4]{};
    float card_border[4]{};
    float core[4]{};
};

bool canvas_uses_glass(Rid widget);
CanvasPalette canvas_palette(Rid widget, bool glass);

// Memory Universe's canvas: draws the parts of the project as systems and flies between them. What
// is where comes from universe.hpp; the words beside it (header, card, time rail) from app_universe.cpp.
class MemoryUniverse {
public:
    struct Stats {
        size_t entities = 0;
        size_t relations = 0;
        size_t episodes = 0;
    };

    void set_data(const std::vector<GraphOperation>& entities, const std::vector<GraphOperation>& relations, const std::vector<UniverseChat>& chats = {});
    bool advance(double delta, bool reduce_motion);
    bool moving() const;                 // the camera flies, or something is coming in or going
    // Zooms by `factor` around a point in canvas coordinates (trackpad pinch).
    void pinch(float x, float y, float factor) { zoom_at(x, y, factor); }
    void fit();                          // every part in view
    Stats stats() const;
    const Universe& universe() const { return universe_; }

    const std::string& selected_id() const;
    void select(const std::string& id);   // "" for nothing; flies to its part
    int focused() const { return focused_; }
    void focus(int system);               // -1: every part
    int conflict() const { return conflict_; }
    void show_conflict(int link);         // the two records of a disagreement; -1: none
    void search(const std::string& words);
    const std::vector<int>& matches() const { return matches_; }
    bool searching() const { return searching_; }
    // Shows what there was at a moment; 0: everything, now. Records without a date are always there.
    void set_moment(std::int64_t moment);
    // Or only the first so many, in the order they were kept; 0 is all of them.
    void set_first(int count);
    int first() const { return first_; }
    void recenter();                     // back to what it is in: the part, or every part
    void zoom_by(float factor);
    std::int64_t moment() const { return moment_; }
    size_t visible() const;
    // What lies over the canvas: names and systems keep clear of it.
    void set_insets(float top, float right, float bottom);
    void set_font(Rid font) { font_ = font; }
    void set_name(const std::string& name) { name_ = name; names_dirty_ = true; }   // the workspace, in the middle
    void restart() { opened_ = 0.0f; }    // the systems come in again, one after another

    void paint(Rid widget, RPainter* painter, float width, float height);
    int event(Rid widget, const REvent* event);

private:
    struct Look {
        float grown = 0.0f, lit = 1.0f, named = 0.0f;   // eased towards what they should be
        int side = 0;                                    // where its name goes: 0 right, 1 left, 2 above, 3 below
        bool room = false;                               // its name fits there
        std::vector<std::string> lines;
        float text_width = 0.0f;
        float label[4] = {0, 0, 0, 0};                   // where the name was last drawn
    };
    struct Point { float x = 0.0f, y = 0.0f, depth = 0.0f; };

    Universe universe_;
    std::vector<Look> looks_;
    std::vector<float> phases_;   // of each body's sway
    std::vector<float> system_lit_, system_grown_;
    std::string selected_id_;
    int hovered_ = -1, hovered_system_ = -1;
    int focused_ = -1;
    int conflict_ = -1;
    std::string words_;
    bool searching_ = false;
    std::vector<int> matches_;
    std::int64_t moment_ = 0;
    int first_ = 0;
    std::string name_ = "Whole project";
    Rid font_ = R_INVALID_ID;
    float x_ = 0.0f, y_ = 0.0f, zoom_ = 1.0f;                 // what the camera looks at
    float to_x_ = 0.0f, to_y_ = 0.0f, to_zoom_ = 1.0f;        // and where it is going
    float top_ = 0.0f, right_ = 0.0f, bottom_ = 0.0f, shown_right_ = 0.0f;
    float width_ = 900.0f, height_ = 700.0f;
    float down_x_ = 0.0f, down_y_ = 0.0f;
    float opened_ = 0.0f;
    double time_ = 0.0;
    bool tracking_ = false, dragging_ = false, fitted_ = false, own_view_ = false, names_dirty_ = true;

    bool shows(const UniverseBody& body) const;
    float wanted(int body) const;                     // how lit a body should be
    float sway(int body, float radius) const;         // how far along its orbit it is from its place
    Point place(int body, bool resting) const;        // in the universe
    Point screen(float x, float y) const;
    Point goal(float x, float y) const;               // where it will be once the camera arrives
    float size(int body, float depth, float zoom) const;
    void aim();
    void ease(float seconds);
    void set_names(Rid widget);
    int hit(float x, float y) const;
    int hit_system(float x, float y) const;
    void zoom_at(float x, float y, float factor);
    void draw_body(Rid widget, RPainter* painter, int body) const;
};

} // namespace stellar
