// How a turn is written and summed up (core/turns), and which paths a server may read (path_inside).
#include "remote.hpp"
#include "turns.hpp"
#include "workspace.hpp"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unistd.h>

namespace {

void expect(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void format_tests() {
    using namespace stellar::turns;
    expect(duration_text(0) == "0s" && duration_text(9.4) == "9s", "short durations");
    expect(duration_text(59.6) == "1m 00s", "a duration rounding up to a minute: " + duration_text(59.6));
    expect(duration_text(125) == "2m 05s" && duration_text(3840) == "1h 04m", "minutes and hours");
    expect(duration_text(-3) == "0s", "a negative duration");
    expect(compact_count(0) == "0" && compact_count(512) == "512" && compact_count(1000) == "1.0k", "small counts");
    expect(compact_count(7800) == "7.8k" && compact_count(48000) == "48k" && compact_count(1'300'000) == "1.3M", "large counts");

    stellar::ThreadRunClose close;
    expect(cost_text(close).empty(), "an unreported cost is shown");
    close.usage_reported = true;
    close.cost_usd = 0.003;
    expect(cost_text(close) == "<$0.01", "a cost under a cent");
    close.cost_usd = 0.0;
    expect(cost_text(close) == "$0.00", "a free run");
    close.cost_usd = 0.04;
    expect(cost_text(close) == "$0.04", "a cost in cents");

    close.elapsed_seconds = 5;
    close.steps = 1;
    close.input_tokens = 3800;
    close.output_tokens = 319;
    expect(summary(close) == "Finished in 5s · 1 step · $0.04 · 3.8k in · 319 out", "the figures line: " + summary(close));
    close.stopped = true;
    close.steps = 3;
    close.failed_steps = 1;
    close.usage_reported = false;
    expect(summary(close) == "Stopped after 5s · 3 steps · 1 error on the way", "a stopped run's line: " + summary(close));
}

void record_tests() {
    using namespace stellar::turns;
    std::vector<stellar::ThreadMessage> messages;
    std::string transcript;
    prompt(messages, transcript, "Look at [Image #1]", {{"/tmp/shot.png", 1}}, 42);
    expect(messages.size() == 1 && messages[0].user && messages[0].images.size() == 1 && messages[0].at == 42, "the prompt");
    expect(transcript.find("[Image #1]: /tmp/shot.png") != std::string::npos, "the image in the transcript");
    const auto note = answer(messages, transcript, "Done.\n\nFor the team: did it.");
    expect(note == "did it." && messages.back().text == "Done.", "the team note split off");
    expect(transcript.find("For the team: did it.") != std::string::npos, "the transcript keeps the whole answer");
    stellar::ThreadRunClose first;
    first.elapsed_seconds = 3;
    const auto at = close(messages, first);
    messages[at].close.rating = 1;
    messages[at].close.feedback = "great";
    stellar::ThreadRunClose later;
    later.elapsed_seconds = 9;
    expect(close(messages, later, at) == at && messages[at].close.elapsed_seconds == 9 && messages[at].close.rating == 1 &&
           messages[at].close.feedback == "great", "updating a close keeps its rating");
    failure(messages, "");
    expect(messages.back().role == "RUN ERROR" && !messages.back().text.empty(), "an empty failure still says something");
}

void path_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-path-tests-" + std::to_string(::getpid()));
    const auto outside = root.string() + "-outside";
    std::filesystem::create_directories(root / "src");
    std::filesystem::create_directories(outside);
    stellar::write_file(root / "src" / "main.cpp", "int main() {}\n");
    stellar::write_file(std::filesystem::path(outside) / "secret.txt", "secret\n");
    std::filesystem::create_directory_symlink(outside, root / "out");
    std::filesystem::create_directory_symlink(root / "src", root / "alias");
    using stellar::path_inside;
    expect(path_inside(root, "").has_value(), "the root itself");
    expect(path_inside(root, "src/main.cpp").has_value() && path_inside(root, "src/new.txt").has_value(), "files inside, even missing");
    expect(path_inside(root, "alias/main.cpp").has_value(), "a symlink that stays inside");
    expect(!path_inside(root, "../x") && !path_inside(root, "src/../../x") && !path_inside(root, "/etc/passwd"), "climbing or absolute paths");
    expect(!path_inside(root, ".git/config") && !path_inside(root, "src/.git"), ".git anywhere");
    expect(!path_inside(root, "out/secret.txt") && !path_inside(root, "out"), "a symlink out of the workspace");
    std::error_code ignored;
    std::filesystem::remove(root / "out", ignored);
    std::filesystem::remove(root / "alias", ignored);
}

} // namespace

int main() {
    try {
        format_tests();
        record_tests();
        path_tests();
        std::cout << "All turns tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
