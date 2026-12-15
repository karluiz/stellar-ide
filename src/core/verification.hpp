#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

enum class VerificationStatus {
    Running,
    Passed,
    Failed,
};

struct VerificationCheck {
    std::string id;
    std::string command;
    std::string kind;
    VerificationStatus status = VerificationStatus::Running;
    std::string output;
};

struct Diagnostic {
    std::string path;
    int line = 0;
    int column = 0;
    std::string severity;
    std::string message;
};

// The shell command of a tool call, from its input (JSON): "" when it runs none. What a harness
// shows for the call is often a description ("Run the tests"), which says nothing certain.
std::string tool_command(const std::string& input);

struct TestCounts {
    int passed = 0;
    int failed = 0;
    bool known = false;
};
// The totals a test runner prints at the end: CTest, pytest, Cargo, Go, Jest, Vitest, Mocha, .NET,
// unittest, Bun. Several summaries in one output (a crate each) are added up.
TestCounts parse_test_counts(const std::string& output);

// What a run's checks prove, the last run of each command counting: a test that failed and then
// passed is a test that passes.
struct Proof {
    bool built = false, build_ok = true;
    bool tested = false, tests_ok = true;
    TestCounts tests;
    int failing = -1;   // index of the check that failed last, -1 when all pass
    bool any() const { return built || tested; }
    bool ok() const { return build_ok && tests_ok; }
};
Proof prove(const std::vector<VerificationCheck>& checks);
// "Build passed", "42 tests passed", "1 of 8 tests failed".
std::string build_words(const Proof& proof);
std::string test_words(const Proof& proof);

std::string verification_command_kind(const std::string& command);
const char* verification_status_name(VerificationStatus status);
std::vector<Diagnostic> parse_diagnostics(const std::string& output);
VerificationCheck run_verification_command(const std::string& id, const std::string& command, const std::filesystem::path& working_directory);

} // namespace stellar
