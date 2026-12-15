#pragma once

#include <Raven.h>

namespace stellar {

// The drawn sign above an empty state: the same orbital line work as the chat's planet, in the
// theme's accent and muted text colours, so an empty page reads as part of the world.
// Kinds: files, runs, worktrees, mission, knowledge, notes, remote, review, proposal, compare, orbit.
void paint_empty_sign(const char* kind, Rid widget, RPainter* painter, float width, float height, float twinkle);

// A faint, still star field behind an empty page: the same sky as Missions and Tesseract at a third
// of their strength, in the muted text colour (graphite dots on a light theme).
void paint_star_field(Rid widget, RPainter* painter, float width, float height);

} // namespace stellar
