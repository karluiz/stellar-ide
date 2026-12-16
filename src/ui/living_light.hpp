#pragma once

#include <Raven.h>

#include <string>
#include <utility>
#include <vector>

namespace stellar {

// A check that draws itself: `t` from 0 (nothing) to 1 (whole), in a square of `size` centred at (cx, cy).
void paint_check(RPainter* painter, float cx, float cy, float size, float t, const float* colour, float opacity = 1.0f);
// Its opposite: a cross, the second stroke after the first.
void paint_cross(RPainter* painter, float cx, float cy, float size, float t, const float* colour, float opacity = 1.0f);

// The lines of `after` that are not in `before`: first line (from 1) and how many.
std::vector<std::pair<int, int>> changed_lines(const std::string& before, const std::string& after);

// The answer ends by asking something: the chat waits for the person.
bool asks_question(const std::string& answer);

} // namespace stellar
