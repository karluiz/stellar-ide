#pragma once

#include <Raven.h>

#include <functional>
#include <string>
#include <vector>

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
// review, proposal, compare, alerts, lost, orbit.
void paint_empty_sign(const char* kind, Rid widget, RPainter* painter, float width, float height, const SceneView& view);
// Automata's heart alone, as a mark beside a title: gathered already, beating when `awake`.
void paint_heart_mark(Rid widget, RPainter* painter, float width, float height, const SceneView& view, bool awake);

// A moon on its ring around the world of an empty chat: the far half before the world is drawn, the
// near half (`front`) after it.
void paint_moon(Rid widget, RPainter* painter, float x, float y, float world, const SceneView& view, bool front);

// The sky behind an empty page: faint stars at three depths that drift and twinkle, and now and then
// one that falls.
void paint_star_field(Rid widget, RPainter* painter, float width, float height, const SceneView& view);

// A new project being born: one story across the Captain's panel and the project's own page. While it
// is drafted, dust spirals into a young star; the plan is what the dust settles into, a blueprint of
// orbits whose worlds arrive one by one; while it is made the world in the middle is built from the
// ground up, and each thing the agent does sends it a light; when there is something to see, the first
// part ignites.
struct ProjectScene {
    enum class Moment { Drafting, Plan, Making, Ready, Stopped } moment = Moment::Drafting;
    std::string name;
    std::vector<std::string> parts;                  // at most three are drawn
    float built = 0.0f;                              // how much of the middle world is made, 0 to 1
    int deeds = 0;                                   // what the agent has done so far
    Rid font = R_INVALID_ID;                         // of the name
    std::function<void(float x, float y, float radius, float time)> world;   // the theme's own planet
};
// What the scene remembers between frames, and between one view and the next.
struct ProjectSky {
    float seen = 0.0f;                               // the view's time at the last frame
    float clock = 0.0f, formed = -1.0f, ready = -1.0f, built = 0.0f;
    int deeds = -1;
    std::string names[3];
    float came[3] = {-1.0f, -1.0f, -1.0f};
    float lights[6] = {-9.0f, -9.0f, -9.0f, -9.0f, -9.0f, -9.0f};
    int next_light = 0;
};
void paint_project_scene(Rid widget, RPainter* painter, float width, float height, const ProjectScene& scene, const SceneView& view, ProjectSky& sky);

// A step of the list beside it: still ahead, under way (a light goes round it), done (the check is
// drawn, `age` seconds ago) or stopped.
enum class StepSign { Ahead, Here, Done, Stopped };
void paint_step_sign(Rid widget, RPainter* painter, float width, float height, StepSign sign, float age, const SceneView& view);

// The week ahead of a mission that launches itself: a line through seven days from today, `now` on it,
// and a light at each launch (all of them in days from today's midnight). They ignite one after the
// other when it is turned on, and a light travels to the next one.
struct LaunchWeek {
    float now = 0.0f;
    std::vector<float> launches;
    std::vector<std::string> times;                  // said under each, when there is room
    bool on = false;
};
void paint_launch_week(Rid widget, RPainter* painter, float width, float height, const LaunchWeek& week, const SceneView& view, RSpring& lit);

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
