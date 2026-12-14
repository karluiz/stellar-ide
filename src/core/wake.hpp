#pragma once

namespace stellar {

// The core never talks to a toolkit. Worker threads that queue events for the host (agent output,
// finished jobs) call wake(); the host installs what that means for it: the desktop app wakes its
// event loop, a headless server wakes its connection loop. Without a handler wake() does nothing.
using WakeHandler = void (*)();
void set_wake_handler(WakeHandler handler);
void wake();

} // namespace stellar
