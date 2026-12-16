#pragma once

#include <Raven.h>

namespace stellar {

// How a scene is looked at: its own time (seconds since its page was opened), and where the pointer
// leans the view (-1 to 1 each way). `still` holds one composed moment, for reduced motion.
struct SceneView {
    float time = 0.0f;
    float lean_x = 0.0f, lean_y = 0.0f;
    float ground[3] = {0.0f, 0.0f, 0.0f};   // the window's colour, where a glass theme gives none
    bool still = false;
};

// The scene above an empty state's words, drawn on a 360 x 190 stage in the theme's accent and muted
// text colours: it acts out what will happen on that page (a module docking for Review, commits
// coming home for isolated tasks). Kinds: files, runs, worktrees, mission, knowledge, notes, remote,
// review, proposal, compare, orbit.
void paint_empty_sign(const char* kind, Rid widget, RPainter* painter, float width, float height, const SceneView& view);

// A moon on its ring around the world of an empty chat: the far half before the world is drawn, the
// near half (`front`) after it.
void paint_moon(Rid widget, RPainter* painter, float x, float y, float world, const SceneView& view, bool front);

// The sky behind an empty page: faint stars at three depths that drift and twinkle, and now and then
// one that falls.
void paint_star_field(Rid widget, RPainter* painter, float width, float height, const SceneView& view);

// Where the Knowledge header's line of stars was being drawn from, kept between frames.
struct SkyGrowth {
    int from = 0;         // the star the line grows from
    float since = 0.0f;   // when it began, in the scene's time
    float time = 0.0f;    // the last moment drawn
    int count = 0;        // the stars there were
};

// The workspace's constellation in the Knowledge header: one star per accepted record (up to 24,
// then the brightest stand for the rest), each placed by a stable hash of its position in the
// count, so a new record adds a star and never moves the others. Neighbours are joined faintly.
// It draws itself when its page opens, floats, and now and then a light runs to the newest record.
void paint_knowledge_sky(Rid widget, RPainter* painter, float width, float height, int records, const SceneView& view, SkyGrowth& growth);

} // namespace stellar
