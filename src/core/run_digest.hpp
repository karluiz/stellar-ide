#pragma once

#include "claude.hpp"
#include "threads.hpp"

#include <string>
#include <vector>

namespace stellar {

// What a lead run has produced so far, read from its events alone. A run that keeps working in a
// background workspace tab has no transcript on screen, so its tab status and, if the tab is closed
// before the run is opened again, the messages saved to its chat come from here.
struct RunDigest {
    std::vector<ThreadMessage> messages;  // lead answers, in order
    std::string transcript;               // the same answers as "\n\nASSISTANT:\n…" transcript text
    std::string reaction;                 // the run's reaction to the message that started it, if any
    std::string session_id;               // empty until the harness reports one
    bool finished = false;
    bool failed = false;
    std::string error;
};

RunDigest digest_run(const std::vector<ClaudeEvent>& events);

} // namespace stellar
