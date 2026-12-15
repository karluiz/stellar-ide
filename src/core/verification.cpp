#include "verification.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <regex>
#include <sstream>
#include <sys/wait.h>

#include <nlohmann/json.hpp>

namespace stellar {
namespace {

std::string lowercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

int number(const std::sub_match<const char*>& match) {
    try {
        return std::stoi(match.str());
    } catch (const std::exception&) {
        return 0;
    }
}

std::string shell_quote(const std::string& value) {
    std::string result = "'";
    for (const char c : value) {
        if (c == '\'') result += "'\\''";
        else result.push_back(c);
    }
    return result + "'";
}

} // namespace

VerificationCheck run_verification_command(const std::string& id, const std::string& command, const std::filesystem::path& working_directory) {
    VerificationCheck result{id, command, verification_command_kind(command), VerificationStatus::Failed, {}};
    if (result.kind.empty()) result.kind = "check";
    const auto invocation = "cd " + shell_quote(working_directory.string()) + " && " + command;
    FILE* pipe = popen((invocation + " 2>&1").c_str(), "r");
    if (!pipe) {
        result.output = "Could not start command";
        return result;
    }
    std::array<char, 4096> buffer{};
    while (std::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe)) result.output += buffer.data();
    const auto status = pclose(pipe);
    result.status = status != -1 && WIFEXITED(status) && WEXITSTATUS(status) == 0 ? VerificationStatus::Passed : VerificationStatus::Failed;
    if (result.output.size() > 8'000) result.output = result.output.substr(0, 4'000) + "\n…\n" + result.output.substr(result.output.size() - 4'000);
    return result;
}

std::string verification_command_kind(const std::string& command) {
    const auto value = lowercase(command);
    static const std::regex tests(
        R"((^|[\s;&|])(ctest|pytest|py\.test|cargo\s+test|go\s+test|npm\s+(run\s+)?test|pnpm\s+(run\s+)?test|yarn\s+test|dotnet\s+test|mvn\s+test|gradle\s+test|(bun|deno|swift|mix)\s+test|bun\s+run\s+test|vitest|jest|mocha|rspec|phpunit|python3?\s+-m\s+unittest|(make|ninja|just)\s+(test|check))(?=[\s;&|:]|$))",
        std::regex::icase);
    if (std::regex_search(value, tests)) return "test";
    if (value.find("cmake --build") != std::string::npos) return "build";
    static const std::regex builds(
        R"((^|[\s;&|])(cmake\s+--build|ninja|make|g\+\+|clang\+\+|gcc|clang|cc|cargo\s+build|go\s+build|npm\s+run\s+build|pnpm\s+run\s+build|yarn\s+build|tsc|dotnet\s+build|mvn\s+package|bun\s+run\s+build|(vite|astro|next)\s+build|swift\s+build|just\s+build)(?=[\s;&|:]|$))",
        std::regex::icase);
    if (std::regex_search(value, builds)) return "build";
    return {};
}

const char* verification_status_name(VerificationStatus status) {
    switch (status) {
    case VerificationStatus::Running: return "running";
    case VerificationStatus::Passed: return "passed";
    case VerificationStatus::Failed: return "failed";
    }
    return "failed";
}

std::vector<Diagnostic> parse_diagnostics(const std::string& output) {
    std::vector<Diagnostic> result;
    static const std::regex native(
        R"(^(.+?):([0-9]+)(?::([0-9]+))?:\s+(fatal error|error|warning|note):\s*(.*)$)",
        std::regex::icase);
    static const std::regex python(R"re(^\s*File "([^"]+)", line ([0-9]+)(?:, in (.*))?$)re");
    static const std::regex rust(R"(^\s*-->\s+(.+):([0-9]+):([0-9]+)\s*$)");
    std::istringstream input(output);
    std::string line;
    while (std::getline(input, line) && result.size() < 200) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::match_results<const char*> match;
        const char* text = line.c_str();
        if (std::regex_match(text, match, native)) {
            result.push_back({match[1].str(), number(match[2]), number(match[3]),
                lowercase(match[4].str()), match[5].str()});
        } else if (std::regex_match(text, match, python)) {
            result.push_back({match[1].str(), number(match[2]), 0, "error",
                match[3].matched ? "in " + match[3].str() : "Python traceback"});
        } else if (std::regex_match(text, match, rust)) {
            result.push_back({match[1].str(), number(match[2]), number(match[3]), "error", "Rust diagnostic"});
        }
    }
    return result;
}

std::string tool_command(const std::string& input) {
    const auto data = nlohmann::json::parse(input, nullptr, false);
    if (!data.is_object()) return {};
    for (const char* key : {"command", "cmd", "script"}) {
        const auto found = data.find(key);
        if (found == data.end()) continue;
        if (found->is_string()) return found->get<std::string>();
        if (found->is_array()) {
            std::string words;
            for (const auto& word : *found) if (word.is_string()) words += (words.empty() ? "" : " ") + word.get<std::string>();
            return words;
        }
    }
    return {};
}

TestCounts parse_test_counts(const std::string& output) {
    TestCounts total;
    const auto add = [&](int passed, int failed) {
        total.passed += std::max(0, passed);
        total.failed += std::max(0, failed);
        total.known = true;
    };
    // (colour codes of a runner that thinks it has a terminal)
    static const std::regex colour("\x1b\\[[0-9;]*m");
    const auto text = std::regex_replace(output, colour, "");
    static const std::regex ctest(R"((\d+)% tests passed, (\d+) tests? failed out of (\d+))");
    static const std::regex cargo(R"(test result: \w+\. (\d+) passed; (\d+) failed)");
    static const std::regex dotnet(R"(Failed:\s*(\d+), Passed:\s*(\d+))");
    static const std::regex jest(R"(^\s*Tests:?\s+(.*(?:passed|failed).*)$)");
    static const std::regex pytest(R"(^=*\s*(.*\d+ (?:passed|failed|error).*) in [\d.:]+s?.*$)");
    static const std::regex unittest(R"(^Ran (\d+) tests? in )");
    static const std::regex unittest_bad(R"(^FAILED \((.*)\))");
    static const std::regex passed_words(R"((\d+) (?:passed|passing|pass\b))"), failed_words(R"((\d+) (?:failed|failing|fail\b|errors?\b))");
    static const std::regex alone(R"(^\s*(\d+) (passing|failing|pass|fail)\b.*$)");
    static const std::regex number_of(R"((\d+))");
    const auto first = [](const std::string& line, const std::regex& what) {
        std::smatch match;
        return std::regex_search(line, match, what) ? std::stoi(match[1].str().substr(0, 8)) : 0;
    };
    int go_ok = 0, go_failed = 0;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() > 600) continue;
        std::smatch match;
        if (std::regex_search(line, match, ctest)) {
            const int failed = std::stoi(match[2].str().substr(0, 8)), all = std::stoi(match[3].str().substr(0, 8));
            add(all - failed, failed);
        } else if (std::regex_search(line, match, cargo)) add(std::stoi(match[1].str().substr(0, 8)), std::stoi(match[2].str().substr(0, 8)));
        else if (std::regex_search(line, match, dotnet)) add(std::stoi(match[2].str().substr(0, 8)), std::stoi(match[1].str().substr(0, 8)));
        else if (std::regex_match(line, match, jest) || std::regex_match(line, match, pytest)) {
            const auto words = match[1].str();
            add(first(words, passed_words), first(words, failed_words));
        } else if (std::regex_match(line, match, alone)) {
            const int count = std::stoi(match[1].str().substr(0, 8));
            const bool good = match[2].str().rfind("pass", 0) == 0;
            add(good ? count : 0, good ? 0 : count);
        } else if (std::regex_search(line, match, unittest)) add(std::stoi(match[1].str().substr(0, 8)), 0);
        else if (std::regex_search(line, match, unittest_bad) && total.known) {
            int bad = 0;
            const auto words = match[1].str();
            for (std::sregex_iterator it(words.begin(), words.end(), number_of), end; it != end; ++it) bad += std::stoi((*it)[1].str().substr(0, 8));
            total.passed = std::max(0, total.passed - bad);
            total.failed += bad;
        } else if (line.rfind("--- PASS:", 0) == 0) ++go_ok;
        else if (line.rfind("--- FAIL:", 0) == 0) ++go_failed;
    }
    if (!total.known && go_ok + go_failed > 0) add(go_ok, go_failed);
    return total;
}

Proof prove(const std::vector<VerificationCheck>& checks) {
    Proof proof;
    for (size_t i = 0; i < checks.size(); ++i) {
        const auto& check = checks[i];
        if (check.status == VerificationStatus::Running) continue;
        const bool again = std::any_of(checks.begin() + static_cast<std::ptrdiff_t>(i) + 1, checks.end(), [&](const auto& later) {
            return later.command == check.command && later.status != VerificationStatus::Running;
        });
        if (again) continue;
        auto ok = check.status == VerificationStatus::Passed;
        if (check.kind == "test") {
            const auto counts = parse_test_counts(check.output);
            // "ctest | tail" ends well whatever the tests did: the totals know better.
            if (counts.known && counts.failed > 0) ok = false;
            proof.tested = true;
            proof.tests_ok = proof.tests_ok && ok;
            proof.tests.passed += counts.passed;
            proof.tests.failed += counts.failed;
            proof.tests.known = proof.tests.known || counts.known;
        } else {
            proof.built = true;
            proof.build_ok = proof.build_ok && ok;
        }
        if (!ok) proof.failing = static_cast<int>(i);
    }
    return proof;
}

std::string build_words(const Proof& proof) { return !proof.built ? "" : proof.build_ok ? "Build passed" : "Build failed"; }

std::string test_words(const Proof& proof) {
    if (!proof.tested) return {};
    const auto count = [](int number) { return std::to_string(number) + (number == 1 ? " test" : " tests"); };
    if (proof.tests_ok) return proof.tests.known && proof.tests.passed > 0 ? count(proof.tests.passed) + " passed" : "Tests passed";
    if (!proof.tests.known || proof.tests.failed == 0) return "Tests failed";
    return std::to_string(proof.tests.failed) + " of " + count(proof.tests.passed + proof.tests.failed) + " failed";
}

} // namespace stellar
