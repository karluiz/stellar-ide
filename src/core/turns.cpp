#include "turns.hpp"

#include "composer.hpp"

#include <algorithm>
#include <cstdio>

namespace stellar::turns {

void prompt(std::vector<ThreadMessage>& messages, std::string& transcript, const std::string& text,
            const std::vector<Image>& images, std::int64_t at) {
    ThreadMessage asked{"YOU", text, true};
    for (const auto& image : images) {
        asked.images.push_back(image.path);
        asked.image_numbers.push_back(image.number);
    }
    asked.at = at;
    messages.push_back(std::move(asked));
    transcript += "\n\nUSER:\n" + text;
    for (const auto& image : images) transcript += "\n" + image_token(image.number) + ": " + image.path;
}

std::string answer(std::vector<ThreadMessage>& messages, std::string& transcript, const std::string& text) {
    transcript += "\n\nASSISTANT:\n" + text;
    auto shown = text;
    auto note = split_team_note(shown);
    messages.push_back({"ORCHESTRATOR", shown, false});
    return note;
}

void failure(std::vector<ThreadMessage>& messages, const std::string& text) {
    messages.push_back({"RUN ERROR", text.empty() ? std::string("The run ended with an error") : text, false});
}

std::size_t close(std::vector<ThreadMessage>& messages, const ThreadRunClose& close, std::size_t index) {
    if (index < messages.size() && messages[index].has_close) {
        auto& entry = messages[index].close;
        const auto rating = entry.rating;
        const auto feedback = entry.feedback;
        entry = close;
        entry.rating = rating;
        entry.feedback = feedback;
        return index;
    }
    ThreadMessage entry{"RUN CLOSE", "", false};
    entry.has_close = true;
    entry.close = close;
    messages.push_back(std::move(entry));
    return messages.size() - 1;
}

std::string duration_text(double elapsed) {
    const auto seconds = static_cast<long long>(std::max(0.0, elapsed) + 0.5);
    char text[32];
    if (seconds < 60) std::snprintf(text, sizeof text, "%llds", seconds);
    else if (seconds < 3600) std::snprintf(text, sizeof text, "%lldm %02llds", seconds / 60, seconds % 60);
    else std::snprintf(text, sizeof text, "%lldh %02lldm", seconds / 3600, seconds / 60 % 60);
    return text;
}

std::string compact_count(std::uint64_t value) {
    char buffer[32];
    if (value >= 1'000'000) std::snprintf(buffer, sizeof buffer, "%.1fM", static_cast<double>(value) / 1e6);
    else if (value >= 10'000) std::snprintf(buffer, sizeof buffer, "%.0fk", static_cast<double>(value) / 1e3);
    else if (value >= 1'000) std::snprintf(buffer, sizeof buffer, "%.1fk", static_cast<double>(value) / 1e3);
    else std::snprintf(buffer, sizeof buffer, "%llu", static_cast<unsigned long long>(value));
    return buffer;
}

std::string cost_text(const ThreadRunClose& close) {
    if (!close.usage_reported || close.cost_usd < 0.0) return {};
    if (close.cost_usd > 0.0 && close.cost_usd < 0.005) return "<$0.01";
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "$%.2f", close.cost_usd);
    return buffer;
}

std::string summary(const ThreadRunClose& close) {
    auto line = (close.stopped ? "Stopped after " : "Finished in ") + duration_text(close.elapsed_seconds);
    if (close.steps > 0) line += " · " + std::to_string(close.steps) + (close.steps == 1 ? " step" : " steps");
    // (a step the agent got an error from and went on: the run itself did not fail)
    if (close.failed_steps > 0) line += " · " + std::to_string(close.failed_steps) + (close.failed_steps == 1 ? " error" : " errors") + " on the way";
    if (const auto cost = cost_text(close); !cost.empty()) line += " · " + cost;
    if (close.usage_reported && (close.input_tokens > 0 || close.output_tokens > 0)) {
        line += " · " + compact_count(static_cast<std::uint64_t>(close.input_tokens)) + " in · " +
                compact_count(static_cast<std::uint64_t>(close.output_tokens)) + " out";
    }
    return line;
}

} // namespace stellar::turns
