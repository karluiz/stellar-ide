#pragma once

#include <Raven.h>

namespace stellar {

// The drawn sign above an empty state: the same orbital line work as the chat's planet, in the
// theme's accent and muted text colours, so an empty page reads as part of the world.
// Kinds: files, runs, worktrees, mission, knowledge, notes, remote, review, proposal, compare, orbit.
void paint_empty_sign(const char* kind, Rid widget, RPainter* painter, float width, float height, float twinkle);

} // namespace stellar
