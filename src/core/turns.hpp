#pragma once

#include "threads.hpp"

#include <cstdint>
#include <string>
#include <vector>

// How a chat turn is written into a conversation: the user's prompt with its images, the agent's
// answer without its team note, a failure, and the run's close. The desktop app and CoreService
// (which serves remote devices) both record turns through these, so a chat reads the same
// wherever it ran. `messages` and `transcript` are a ConversationThread's.
namespace stellar::turns {

struct Image {
    std::string path;
    int number = 0;  // the N of its [Image #N] token in the prompt
};

void prompt(std::vector<ThreadMessage>& messages, std::string& transcript, const std::string& text,
            const std::vector<Image>& images, std::int64_t at);
// Adds the answer without its team note, and returns the note ("" when there is none).
std::string answer(std::vector<ThreadMessage>& messages, std::string& transcript, const std::string& text);
void failure(std::vector<ThreadMessage>& messages, const std::string& text);
// The run's close: replaces the one at `index` (keeping its rating and feedback) when there is
// one, else adds a "RUN CLOSE" entry. Returns where it is.
std::size_t close(std::vector<ThreadMessage>& messages, const ThreadRunClose& close, std::size_t index = static_cast<std::size_t>(-1));

// "9s", "2m 05s", "1h 04m": a run's length as it is said, not as a clock.
std::string duration_text(double elapsed_seconds);
// "1.3M", "48k", "7.8k", "512": token counts as they are read at a glance.
std::string compact_count(std::uint64_t value);
// "$0.04", "<$0.01", or "" when the harness reported no cost.
std::string cost_text(const ThreadRunClose& close);
// The close's one line of figures: "Finished in 5s · 2 steps · $0.04 · 3.8k in · 319 out".
std::string summary(const ThreadRunClose& close);

} // namespace stellar::turns
