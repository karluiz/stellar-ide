#include "endurance.hpp"
#include "workspace.hpp"

#include <algorithm>
#include <ctime>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unistd.h>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::int64_t timestamp(int year, int month, int day, int hour, int minute) {
    std::tm time{};
    time.tm_year = year - 1900;
    time.tm_mon = month - 1;
    time.tm_mday = day;
    time.tm_hour = hour;
    time.tm_min = minute;
    return timegm(&time);
}

} // namespace

int main() {
    try {
        auto workflow = stellar::endurance_default_workflow();
        expect(stellar::endurance_validate(workflow).empty(), "default Endurance workflow is invalid");
        expect(workflow.steps.size() == 5, "default Endurance workflow does not contain five steps");
        workflow.path = "mission.yaml";
        workflow.recurrence.enabled = true;
        const auto source = stellar::endurance_workflow_yaml(workflow);
        const auto parsed = stellar::endurance_parse_workflow(source, workflow.path);
        expect(parsed.name == workflow.name && parsed.steps.size() == workflow.steps.size(), "workflow YAML round-trip failed");
        expect(parsed.recurrence.enabled && parsed.recurrence.expression == "0 9 * * 1-5", "recurrence YAML round-trip failed");
        expect(parsed.steps[1].needs.at(0) == "research" && parsed.steps[4].mode == "review", "step YAML round-trip failed");
        expect(parsed.input_default.find("verifiable improvement") != std::string::npos, "default task was not preserved");

        bool rejected = false;
        try { (void)stellar::endurance_parse_workflow("version: 1\nunknown: true\nsteps: []\n"); } catch (...) { rejected = true; }
        expect(rejected, "unknown YAML fields were accepted");

        auto invalid = workflow;
        invalid.steps.push_back(invalid.steps[0]);
        expect(!stellar::endurance_validate(invalid).empty(), "duplicate step IDs were accepted");
        invalid = workflow;
        invalid.steps[0].needs = {"verify"};
        expect(!stellar::endurance_validate(invalid).empty(), "dependency cycle was accepted");
        invalid = workflow;
        invalid.steps.push_back(invalid.steps[1]);
        invalid.steps.back().id = "independent-build";
        invalid.steps.back().mode = "build";
        invalid.steps.back().needs.clear();
        expect(!stellar::endurance_validate(invalid).empty(), "parallel Build steps were accepted");
        invalid = workflow;
        invalid.input_default.clear();
        expect(!stellar::endurance_validate(invalid).empty(), "recurring workflow without a default task was accepted");

        const auto root = std::filesystem::temp_directory_path() / ("stellar-endurance-tests-" + std::to_string(getpid()));
        std::filesystem::remove_all(root);
        stellar::EnduranceStore store(root);
        auto stored = store.create_workflow();
        stored.recurrence.enabled = true;
        store.save_workflow(stored);
        expect(store.load_workflows().size() == 1, "workflow did not persist");
        auto claude_workflow = store.create_workflow("claude");
        expect(claude_workflow.default_harness == "claude", "a new workflow ignored the requested default harness");
        expect(store.load_workflows().size() == 2, "the second workflow did not persist");
        std::filesystem::remove(store.workflows_root() / claude_workflow.path);
        auto run = store.create_run(stored, "Implement durable workflows");
        auto& research = stellar::endurance_result(run, "research");
        research.status = "succeeded";
        research.output = "Use the existing process and checkpoint boundaries.";
        const auto review = std::find_if(run.snapshot.steps.begin(), run.snapshot.steps.end(), [](const auto& step) { return step.id == "review"; });
        const auto prompt = stellar::endurance_render_prompt(run, *review);
        expect(prompt.find(research.output) != std::string::npos, "step output template was not rendered");
        expect(prompt.find("Implement durable workflows") == std::string::npos, "unrelated input leaked into review template");
        stellar::endurance_block_downstream(run, "review");
        expect(stellar::endurance_result(run, "approval").status == "blocked" && stellar::endurance_result(run, "verify").status == "blocked",
               "failed dependency did not block descendants");
        stellar::endurance_reset_for_resume(run);
        expect(stellar::endurance_result(run, "approval").status == "ready" && run.status == "running", "resume did not requeue descendants");
        store.save_run(run, "tested");
        const auto loaded = store.load_run(run.id);
        expect(loaded.input == run.input && stellar::endurance_result(loaded, "research").output == research.output,
               "run state or output did not survive reload");
        expect(store.load_runs().size() == 1, "run history did not reload");
        rejected = false;
        try { (void)store.load_run("../outside"); } catch (...) { rejected = true; }
        expect(rejected, "run path traversal was accepted");

        std::map<std::string, stellar::EnduranceScheduleState> schedules;
        schedules["mission.yaml"] = {1234, 1200, true};
        store.save_schedule(schedules);
        const auto restored = store.load_schedule();
        expect(restored.at("mission.yaml").next_at == 1234 && restored.at("mission.yaml").queued, "schedule state did not persist");

        const auto after = timestamp(2026, 11, 3, 12, 0);
        const auto next = stellar::endurance_next_cron("0 9 * * 1-5", after, "UTC");
        expect(next == timestamp(2026, 11, 4, 9, 0), "weekday cron selected the wrong occurrence");
        const auto hourly = stellar::endurance_next_cron("*/15 * * * *", after, "UTC");
        expect(hourly == timestamp(2026, 11, 3, 12, 15), "step cron selected the wrong occurrence");
        rejected = false;
        try { (void)stellar::endurance_next_cron("invalid", after); } catch (...) { rejected = true; }
        expect(rejected, "invalid cron was accepted");

        // What a person chooses and what the file says are the same thing.
        const auto said = [](const char* cron) { return stellar::endurance_times_words(stellar::endurance_times(cron)); };
        expect(said("0 9 * * 1-5") == "Every weekday at 09:00", "weekdays were not said");
        expect(said("30 18 * * 1,5") == "Every Monday and Friday at 18:30", "chosen days were not said");
        expect(said("0 8 * * 0,6") == "Every Saturday and Sunday at 08:00", "a week must begin on Monday");
        expect(said("0 * * * *") == "Every hour" && said("0 * * * 1-5") == "Every hour on weekdays", "hours were not said");
        expect(said("5 4 * * *") == "Every day at 04:05", "every day was not said");
        for (const char* cron : {"0 9 * * 1-5", "30 18 * * 1,3,5", "0 * * * *", "0 * * * 0,6", "5 4 * * *", "0 9 1 * *", "*/15 * * * *", "0 9 * * 99", "words"})
            expect(stellar::endurance_cron(stellar::endurance_times(cron)) == cron, "a schedule changed by being read");
        expect(stellar::endurance_times("0 9 1 * *").kind == stellar::EnduranceTimes::Kind::Rule, "a rule was read as days");
        const auto launches = stellar::endurance_launches("0 9 * * 1-5", after, after + 7 * 86400, "UTC", 50);
        expect(launches.size() == 5 && launches.front() == timestamp(2026, 11, 4, 9, 0), "the week's launches are wrong");

        std::filesystem::remove_all(root);
        std::cout << "All Endurance tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
