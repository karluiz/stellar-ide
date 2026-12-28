#include "compare.hpp"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <unistd.h>

namespace {

void expect(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void run(const std::string& command) {
    if (std::system(command.c_str()) != 0) throw std::runtime_error("command failed: " + command);
}

std::string wait_status(stellar::CompareController& controller, const std::string& expected, int milliseconds = 8000) {
    for (int elapsed = 0; elapsed < milliseconds; elapsed += 10) {
        controller.tick();
        if (controller.current() && controller.current()->status == expected) return expected;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return controller.current() ? controller.current()->status : "missing";
}

void diff_stats_tests() {
    const auto stats = stellar::compare_diff_stats(
        "diff --git a/a.sql b/a.sql\n"
        "index 1..2 100644\n"
        "--- a/a.sql\n"
        "+++ b/a.sql\n"
        "@@ -1,2 +1,2 @@\n"
        "--- an old SQL comment\n"
        "+++ a new line that starts with plus signs\n"
        " unchanged\n"
        "diff --git a/b.txt b/b.txt\n"
        "new file mode 100644\n"
        "--- /dev/null\n"
        "+++ b/b.txt\n"
        "@@ -0,0 +1,2 @@\n"
        "+one\n"
        "+two\n");
    expect(stats.files == 2, "diff stats counted the wrong number of files");
    expect(stats.additions == 3 && stats.deletions == 1, "diff stats confused hunk lines with file headers");
    const auto empty = stellar::compare_diff_stats("");
    expect(empty.files == 0 && empty.additions == 0 && empty.deletions == 0, "an empty diff has changes");
}

} // namespace

int main() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-compare-runtime-tests-" + std::to_string(getpid()));
    const auto bin = std::filesystem::temp_directory_path() / ("stellar-compare-fake-bin-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::remove_all(bin);
    std::filesystem::create_directories(root);
    std::filesystem::create_directories(bin);
    // A fake Claude Code: each model writes its own answer into the worktree it runs in.
    // "--model slow" keeps working until it is stopped; "--model broken" reports an error.
    const auto fake = bin / "claude";
    {
        std::ofstream script(fake);
        script << "#!/bin/bash\n"
               << "model=default\n"
               << "while [[ $# -gt 0 ]]; do if [[ $1 == --model ]]; then model=$2; fi; shift; done\n"
               << "echo '{\"type\":\"system\",\"subtype\":\"init\",\"session_id\":\"fake-'$$'\"}'\n"
               << "if [[ $model == slow ]]; then sleep 30; fi\n"
               << "if [[ $model == broken ]]; then\n"
               << "  echo '{\"type\":\"result\",\"subtype\":\"error\",\"is_error\":true,\"result\":\"simulated failure\"}'\n"
               << "  exit 0\n"
               << "fi\n"
               << "echo \"greeting from $model\" > README.md\n"
               << "echo \"$model\" > \"$model.txt\"\n"
               << "echo '{\"type\":\"assistant\",\"session_id\":\"fake-'$$'\",\"message\":{\"id\":\"m\",\"content\":[{\"type\":\"tool_use\",\"id\":\"t1\",\"name\":\"Write\",\"input\":{}}]}}'\n"
               << "echo '{\"type\":\"assistant\",\"session_id\":\"fake-'$$'\",\"message\":{\"id\":\"m2\",\"content\":[{\"type\":\"text\",\"text\":\"answer from '$model'\"}]}}'\n"
               << "echo '{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,\"result\":\"done\",\"total_cost_usd\":0.02,\"usage\":{\"input_tokens\":11,\"output_tokens\":13}}'\n";
    }
    std::filesystem::permissions(fake, std::filesystem::perms::owner_all);
    const auto* previous_path = std::getenv("PATH");
    const std::string path = bin.string() + ":" + (previous_path ? previous_path : "");
    setenv("PATH", path.c_str(), 1);

    try {
        diff_stats_tests();

        const auto quoted = "'" + root.string() + "'";
        run("git -C " + quoted + " init -q && git -C " + quoted + " config user.email t@example.com && git -C " + quoted +
            " config user.name Test && echo original > " + quoted + "/README.md && git -C " + quoted +
            " add README.md && git -C " + quoted + " commit -qm init");
        stellar::Workspace workspace(root);
        workspace.initialize();
        stellar::GitMissionStore missions(root);
        missions.load();
        stellar::CompareController controller(workspace, missions);
        controller.load();
        expect(controller.current() == nullptr && controller.history().empty(), "a new workspace has comparisons");

        const stellar::CompareConfig a{stellar::Harness::ClaudeCode, "sonnet", "", "Claude · Sonnet"};
        const stellar::CompareConfig b{stellar::Harness::ClaudeCode, "opus", "high", "Claude · Opus"};
        std::string error;
        expect(!controller.start("   ", root, a, b, {}, false, error), "an empty task started a comparison");
        expect(controller.start("Change the greeting", root, a, b, {}, false, error), error);
        expect(controller.busy(), "a started comparison is not busy");
        expect(!controller.start("Another", root, a, b, {}, false, error), "a second comparison started while one runs");
        expect(wait_status(controller, "ready") == "ready", "the comparison did not finish");

        const auto& run_a = controller.current()->sides[0];
        const auto& run_b = controller.current()->sides[1];
        for (const auto* side : {&run_a, &run_b}) {
            expect(side->status == "completed", "a side did not complete: " + side->error);
            expect(side->files == 2 && side->additions == 2 && side->deletions == 1,
                   "diff stats are wrong: " + std::to_string(side->files) + " files +" + std::to_string(side->additions) +
                   " -" + std::to_string(side->deletions));
            expect(side->cost_usd == 0.02 && side->input_tokens == 11 && side->output_tokens == 13, "usage was not recorded");
            expect(side->tool_calls == 1, "tool calls were not counted");
            expect(side->finished_at >= side->started_at && side->started_at > 0, "timing was not recorded");
        }
        expect(run_a.output.find("answer from sonnet") != std::string::npos, "side A's answer is missing");
        expect(run_b.output.find("answer from opus") != std::string::npos, "side B's answer is missing");
        expect(run_a.diff.find("+greeting from sonnet") != std::string::npos && run_a.diff.find("opus") == std::string::npos,
               "side A saw side B's work");
        expect(run_b.diff.find("+greeting from opus") != std::string::npos, "side B's diff is missing its change");
        expect(stellar::read_file(root / "README.md") == "original\n", "a side changed the workspace before being kept");

        const auto mission_a = run_a.mission_id;
        const auto mission_b = run_b.mission_id;
        expect(controller.choose(1, error), error);
        expect(stellar::read_file(root / "README.md") == "greeting from opus\n", "keeping B did not apply its change");
        expect(std::filesystem::exists(root / "opus.txt") && !std::filesystem::exists(root / "sonnet.txt"), "the wrong side was applied");
        missions.load();
        expect(missions.find(mission_a) == nullptr, "the discarded side's worktree remains");
        expect(missions.find(mission_b) && missions.find(mission_b)->status == "applied", "the kept side is not marked applied");
        expect(!controller.choose(0, error), "a decided comparison was decided twice");

        stellar::CompareController reloaded(workspace, missions);
        reloaded.load();
        expect(reloaded.history().size() == 1 && reloaded.current() && reloaded.current()->status == "decided" &&
               reloaded.current()->winner == 1 && reloaded.current()->sides[1].config.effort == "high",
               "the decided comparison was not persisted");

        run("git -C " + quoted + " add -A && git -C " + quoted + " commit -qm kept");
        const stellar::CompareConfig slow{stellar::Harness::ClaudeCode, "slow", "", "Slow"};
        const stellar::CompareConfig broken{stellar::Harness::ClaudeCode, "broken", "", "Broken"};
        expect(controller.start("Stop me", root, slow, broken, {}, false, error), error);
        for (int i = 0; i < 300 && controller.current()->sides[1].status == "running"; ++i) {
            controller.tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        expect(controller.current()->sides[1].status == "failed" &&
               controller.current()->sides[1].error.find("simulated failure") != std::string::npos, "a failing side was not reported");
        expect(controller.busy(), "the comparison ended while one side still runs");
        controller.stop();
        expect(!controller.busy() && controller.current()->status == "ready" && controller.current()->sides[0].status == "stopped",
               "stopping did not end the running side");
        const auto stopped_a = controller.current()->sides[0].mission_id;
        const auto stopped_b = controller.current()->sides[1].mission_id;
        expect(controller.discard(error), error);
        missions.load();
        expect(!missions.find(stopped_a) && !missions.find(stopped_b), "discard left a worktree behind");
        expect(controller.current()->status == "discarded" && controller.history().size() == 2, "discard was not recorded: " + controller.current()->status + " history " + std::to_string(controller.history().size()) + " ids " + controller.history().front().id + " " + controller.history().back().id);

        std::filesystem::remove_all(root);
        std::filesystem::remove_all(bin);
        std::cout << "All compare runtime tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(root);
        std::filesystem::remove_all(bin);
        return 1;
    }
}
