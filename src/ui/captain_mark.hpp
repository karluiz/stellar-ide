#pragma once

#include <Raven.h>

namespace stellar {

// How the Captain is: its compass says it without words.
enum class CaptainMood { Rest, Listen, Think, Answer, Hail };

// The Captain's mark: a ring with eight bearings and a four-point star. `time` drives its motion, in
// seconds; `still` draws each mood as one held moment (reduced motion). `pose` (0 at rest, 1 pointed at,
// past 1 as a spring overshoots) swings the bearings an eighth round and turns the star the other way.
void paint_captain_mark(Rid widget, RPainter* painter, float x, float y, float radius, CaptainMood mood, float time, bool still, float pose = 0.0f);

} // namespace stellar
