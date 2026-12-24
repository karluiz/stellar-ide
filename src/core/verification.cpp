#include "verification.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <mutex>
#include <regex>
#include <sstream>
#include <sys/wait.h>
#include <unordered_map>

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

namespace {

// What a text says does not change, and reading it is dear: every line of a check's output is tried
// against a dozen patterns, and a chat redraws the proof of each of its runs whenever it is opened
// (changing workspace tab read them all again). So each answer is kept by the text it came from.
template <typename Value, typename Read>
Value remembered(const std::string& text, const Read& read) {
    static std::mutex guard;
    static std::unordered_map<std::string, Value> known;
    static size_t held = 0;
    {
        const std::lock_guard lock(guard);
        if (const auto found = known.find(text); found != known.end()) return found->second;
    }
    auto value = read(text);
    const std::lock_guard lock(guard);
    // (a bound on what is kept: past it, start again)
    if (known.size() >= 512 || held + text.size() > 32u * 1024u * 1024u) known.clear(), held = 0;
    if (known.emplace(text, value).second) held += text.size();
    return value;
}

TestCounts count_tests(const std::string& output) {
    TestCounts total;
    const auto add = [&](int passed, int failed) {
        total.passed += std::max(0, passed);
        total.failed += std::max(0, failed);
        total.known = true;
    };
    // (colour codes of a runner that thinks it has a terminal)
    static const std::regex colour("\x1b\\[[0-9;]*m");
    const auto text = std::regex_replace(output, colour, "");
    static const std::regex ctest(R"((\d+)% tests passed(?:, (\d+) tests? failed)? out of (\d+))");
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
            const int failed = match[2].matched ? std::stoi(match[2].str().substr(0, 8)) : 0, all = std::stoi(match[3].str().substr(0, 8));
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

std::vector<std::string> name_failed_tests(const std::string& output) {
    static const std::regex colour("\x1b\\[[0-9;]*m");
    static const std::regex ctest(R"(^\s*\d+ - (.+?) \((?:Failed|Timeout|SEGFAULT|Subprocess aborted|Not Run|Exit code.*|.*Exception.*)\).*$)");
    static const std::regex pytest(R"(^FAILED (\S+).*$)");
    static const std::regex cargo(R"(^test (\S+) \.\.\. FAILED$)");
    static const std::regex go(R"(^\s*--- FAIL: (\S+).*$)");
    static const std::regex jest(R"(^\s*\xE2\x97\x8F (.+)$)");
    std::vector<std::string> names;
    std::istringstream lines(std::regex_replace(output, colour, ""));
    for (std::string line; std::getline(lines, line) && names.size() < 20;) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() > 600) continue;
        std::smatch match;
        for (const auto* what : {&ctest, &pytest, &cargo, &go, &jest}) {
            if (!std::regex_match(line, match, *what)) continue;
            if (std::find(names.begin(), names.end(), match[1].str()) == names.end()) names.push_back(match[1].str());
            break;
        }
    }
    return names;
}

std::string suite_of(const std::string& command) {
    // What comes after a pipe or a redirection only shows the output differently.
    static const std::regex shown(R"(\s*[0-9&]?>+\s*&?\s*\S+)"), piped(R"(([^|])\|(?!\|).*)");
    static const std::regex how(R"(\s(-j\s*\d*|--parallel(=|\s+)?\d*|--output-on-failure|--progress|--verbose|--quiet|--extra-verbose|-V+|-v+|-q+|--color(=\S+)?|--no-tests=\S+|--stop-on-failure|--tb=\S+)(?=\s|$))");
    auto words = " " + std::regex_replace(std::regex_replace(command, piped, "$1"), shown, "") + " ";
    for (std::string before; before != words;) {
        before = words;
        words = std::regex_replace(words, how, "");
    }
    words = std::regex_replace(words, std::regex(R"(\s+)"), " ");
    const auto first = words.find_first_not_of(' '), last = words.find_last_not_of(' ');
    return first == std::string::npos ? std::string{} : words.substr(first, last - first + 1);
}

} // namespace

TestCounts parse_test_counts(const std::string& output) { return remembered<TestCounts>(output, count_tests); }
std::vector<std::string> failed_tests(const std::string& output) { return remembered<std::vector<std::string>>(output, name_failed_tests); }
std::string verification_suite(const std::string& command) { return remembered<std::string>(command, suite_of); }

Proof prove(const std::vector<VerificationCheck>& checks) {
    // A command that only lists the tests proves nothing.
    static const std::regex lists(R"(\s(-N|--show-only\S*|--collect-only|--co|--list|--list-tests|-list)(?=\s|$))");
    // A CTest filter: that run is a part of the suite it names.
    static const std::regex filter(R"(\s(-R|-E|-L|-LE|-I|--tests-regex|--exclude-regex|--label-regex)\s*('[^']*'|"[^"]*"|\S+)|\s--rerun-failed)");
    struct Run {
        std::string suite, whole;
        TestCounts counts;
        bool ok = true, test = false, skip = false;
        std::vector<std::string> failed;
    };
    std::vector<Run> runs(checks.size());
    for (size_t i = 0; i < checks.size(); ++i) {
        const auto& check = checks[i];
        auto& run = runs[i];
        run.test = check.kind == "test";
        run.skip = check.status == VerificationStatus::Running || (run.test && std::regex_search(check.command, lists));
        if (run.skip) continue;
        run.suite = verification_suite(check.command);
        run.whole = std::regex_replace(run.suite, filter, "");
        run.ok = check.status == VerificationStatus::Passed;
        if (!run.test) continue;
        run.counts = parse_test_counts(check.output);
        // "ctest | tail" ends well whatever the tests did: the totals know better.
        if (run.counts.known && run.counts.failed > 0) run.ok = false;
        if (!run.ok) run.failed = failed_tests(check.output);
    }
    Proof proof;
    const auto recover = [&](const Run& run) {
        proof.retried = true;
        for (const auto& name : run.failed) if (std::find(proof.recovered.begin(), proof.recovered.end(), name) == proof.recovered.end()) proof.recovered.push_back(name);
    };
    for (size_t i = 0; i < checks.size(); ++i) {
        auto& run = runs[i];
        if (run.skip) continue;
        const auto later = [&](const auto& what) {
            for (size_t j = i + 1; j < runs.size(); ++j) if (!runs[j].skip && runs[j].test == run.test && what(runs[j], checks[j])) return static_cast<int>(j);
            return -1;
        };
        if (const int again = later([&](const Run& next, const auto&) { return next.suite == run.suite; }); again >= 0) {
            // (said once, by the failure right before what passed)
            if (run.test && !run.ok && runs[static_cast<size_t>(again)].ok) recover(run);
            continue;
        }
        if (!run.test) {
            proof.built = true;
            proof.build_ok = proof.build_ok && run.ok;
            if (!run.ok) proof.failing = static_cast<int>(i);
            continue;
        }
        // A part of a suite that ran whole, and passed, adds nothing to what the whole says.
        const bool part = run.suite != run.whole && std::any_of(runs.begin(), runs.end(), [&](const Run& other) { return !other.skip && other.test && other.suite == run.whole; });
        if (run.ok && part) continue;
        if (!run.ok && !run.failed.empty()) {
            // Each test that failed was run again later and passed.
            const bool fixed = std::all_of(run.failed.begin(), run.failed.end(), [&](const std::string& name) {
                return later([&](const Run& next, const auto& check) { return next.ok && check.output.find(name) != std::string::npos; }) >= 0;
            });
            if (fixed) {
                recover(run);
                run.ok = true;
                run.counts.passed += run.counts.failed;
                run.counts.failed = 0;
                if (part) continue;
            }
        }
        proof.tested = true;
        proof.tests_ok = proof.tests_ok && run.ok;
        proof.tests.passed += run.counts.passed;
        proof.tests.failed += run.counts.failed;
        proof.tests.known = proof.tests.known || run.counts.known;
        if (!run.ok) {
            proof.failing = static_cast<int>(i);
            proof.failed.insert(proof.failed.end(), run.failed.begin(), run.failed.end());
        }
    }
    // A test that fails at the end did not recover, whatever it did in between.
    std::erase_if(proof.recovered, [&](const auto& name) { return std::find(proof.failed.begin(), proof.failed.end(), name) != proof.failed.end(); });
    return proof;
}

std::string proof_detail(const Proof& proof) {
    const auto names = [](const std::vector<std::string>& all) {
        std::string words;
        for (size_t i = 0; i < std::min<size_t>(all.size(), 2); ++i) words += (i ? ", " : "") + all[i];
        if (all.size() > 2) words += " and " + std::to_string(all.size() - 2) + " more";
        return words;
    };
    if (!proof.tests_ok) return names(proof.failed);
    if (!proof.recovered.empty()) return names(proof.recovered) + " failed once, then passed";
    return proof.retried ? "Failed once, then passed" : std::string{};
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
