#include "antigravity.hpp"

#include "session.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <sstream>
#include <string_view>
#include <thread>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace stellar {

using json = nlohmann::json;

namespace {

constexpr std::string_view kEfforts[] = {"none", "minimal", "low", "medium", "high", "xhigh", "max"};

int effort_rank(std::string_view effort) {
    const auto found = std::find(std::begin(kEfforts), std::end(kEfforts), effort);
    return found == std::end(kEfforts) ? -1 : static_cast<int>(found - std::begin(kEfforts));
}

// "gemini-4-neon" of "gemini-4-neon-high"; empty for a model with no effort in its name.
std::string family_of(const std::string& id) {
    const auto dash = id.rfind('-');
    return dash == std::string::npos || dash == 0 || effort_rank(std::string_view(id).substr(dash + 1)) < 0 ? std::string() : id.substr(0, dash);
}

std::filesystem::path models_file() {
    const auto session = SessionStore::default_file();
    return session.empty() ? session : session.parent_path() / "antigravity-models.txt";
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

constexpr auto kKeptOpen = std::chrono::minutes(5);

struct Kept {
    std::mutex mutex;
    std::optional<OpenAntigravity> agent;
    unsigned long turn = 0;
};

// Never destroyed: a thread may still look at it while the program ends. The system closes its pipes then,
// and agy leaves when its input closes.
Kept& kept() {
    static auto* one = new Kept;
    return *one;
}

void let_go(OpenAntigravity agent) {
    close(agent.input);
    close(agent.output);
    std::thread([pid = agent.pid] {
        for (int wait = 0; wait < 30; ++wait) {
            const auto gone = waitpid(pid, nullptr, WNOHANG);
            if (gone == pid || (gone < 0 && errno != EINTR)) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (kill(-pid, SIGTERM) != 0) kill(pid, SIGTERM);
        while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
        }
    }).detach();
}

} // namespace

void keep_antigravity_open(OpenAntigravity agent) {
    // (a program started meanwhile would hold them open, and agy would never see its input close)
    fcntl(agent.input, F_SETFD, FD_CLOEXEC);
    fcntl(agent.output, F_SETFD, FD_CLOEXEC);
    std::optional<OpenAntigravity> before;
    unsigned long turn = 0;
    {
        std::lock_guard lock(kept().mutex);
        before = std::exchange(kept().agent, std::move(agent));
        turn = ++kept().turn;
    }
    if (before) let_go(std::move(*before));
    std::thread([turn] {
        std::this_thread::sleep_for(kKeptOpen);
        std::optional<OpenAntigravity> idle;
        {
            std::lock_guard lock(kept().mutex);
            if (kept().turn == turn) idle = std::exchange(kept().agent, std::nullopt);
        }
        if (idle) let_go(std::move(*idle));
    }).detach();
}

std::optional<OpenAntigravity> take_open_antigravity(const std::filesystem::path& folder, const std::string& settings, bool model, bool effort) {
    std::optional<OpenAntigravity> agent;
    {
        std::lock_guard lock(kept().mutex);
        agent = std::exchange(kept().agent, std::nullopt);
        ++kept().turn;
    }
    if (!agent) return agent;
    if (waitpid(agent->pid, nullptr, WNOHANG) != 0) {   // it left by itself
        close(agent->input);
        close(agent->output);
        return std::nullopt;
    }
    if (agent->folder == folder && agent->settings == settings && (model || !agent->model) && (effort || !agent->effort)) return agent;
    let_go(std::move(*agent));
    return std::nullopt;
}

std::string antigravity_settings() {
    const char* home = std::getenv("HOME");
    return home && *home ? read_file(std::filesystem::path(home) / ".gemini/antigravity-cli/settings.json") : std::string();
}

AntigravityModels antigravity_model_list(const std::string& said) {
    AntigravityModels listed;
    std::map<std::string, int> variants;
    std::istringstream lines(said);
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto tab = line.find('\t');
        if (tab == std::string::npos || tab == 0) continue;
        // (an id: letters, digits and marks between them, not the words of a message)
        if (line.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._:/") != tab || !std::isalnum(static_cast<unsigned char>(line[tab - 1]))) continue;
        const auto id = line.substr(0, tab), name = line.substr(tab + 1);
        listed.emplace_back(id, name.empty() ? id : name);
        ++variants[family_of(id)];
    }
    AntigravityModels models;
    const auto has = [](const AntigravityModels& in, const std::string& id) { return std::any_of(in.begin(), in.end(), [&](const auto& one) { return one.first == id; }); };
    for (const auto& [id, name] : listed) {
        const auto family = family_of(id);
        if (family.empty() || variants[family] < 2 || has(listed, family)) { models.emplace_back(id, name); continue; }
        if (has(models, family)) continue;
        const auto effort = name.rfind(" (");
        models.emplace_back(family, effort == std::string::npos || effort == 0 || name.back() != ')' ? name : name.substr(0, effort));
    }
    return models;
}

AntigravityModels antigravity_models() {
    // Read again only when it was written again: the lists ask for it often.
    static std::filesystem::path from;
    static std::filesystem::file_time_type seen{};
    static AntigravityModels models;
    const auto file = models_file();
    std::error_code error;
    const auto written = std::filesystem::last_write_time(file, error);
    if (error) { models.clear(); from.clear(); return models; }
    if (file == from && written == seen) return models;
    from = file;
    seen = written;
    return models = antigravity_model_list(read_file(file));
}

bool list_antigravity_models() {
    const auto file = models_file();
    if (file.empty()) return false;
    std::string said;
    FILE* pipe = popen("AGY_CLI_DISABLE_AUTO_UPDATE=true agy models 2>/dev/null </dev/null", "r");
    if (!pipe) return false;
    char chunk[4096];
    while (const auto count = std::fread(chunk, 1, sizeof(chunk), pipe)) said.append(chunk, count);
    // What it had stays when it cannot say (not installed, not signed in, no network).
    if (pclose(pipe) != 0) return false;
    const auto models = antigravity_model_list(said);
    if (models.empty() || models == antigravity_model_list(read_file(file))) return false;
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    auto beside = file;
    beside += ".new";
    {
        std::ofstream out(beside, std::ios::binary | std::ios::trunc);
        out << said;
        if (!out.flush()) return false;
    }
    std::filesystem::rename(beside, file, error);
    return !error;
}

std::string antigravity_effort(const std::string& wanted, const std::vector<std::string>& offered) {
    if (std::find(offered.begin(), offered.end(), wanted) != offered.end()) return wanted;
    std::string below, lowest;
    for (const auto& effort : offered) {
        const int rank = effort_rank(effort);
        if (rank < 0) continue;
        if (rank < effort_rank(wanted) && (below.empty() || rank > effort_rank(below))) below = effort;
        if (lowest.empty() || rank < effort_rank(lowest)) lowest = effort;
    }
    return below.empty() ? lowest : below;
}

std::string antigravity_unasked(const std::string& settings) {
    const json root = json::parse(settings, nullptr, false, true);
    if (root.is_object() && root.contains("toolPermission") && root["toolPermission"] == "always-proceed") return "toolPermission: always-proceed";
    if (!root.is_object() || !root.contains("permissions") || !root["permissions"].is_object()) return {};
    const auto& permissions = root["permissions"];
    if (!permissions.contains("allow") || !permissions["allow"].is_array()) return {};
    for (const auto& entry : permissions["allow"]) {
        const auto rule = entry.is_string() ? entry.get<std::string>() : std::string();
        if (rule.rfind("write_file(", 0) == 0 || rule == "command(*)" || rule == "unsandboxed(*)") return rule;
    }
    return {};
}

bool command_only_reads(const std::string& command) {
    struct Word { std::string text; bool glob_first = false; };
    const auto starts = [](const std::string& text, std::string_view with) { return text.compare(0, with.size(), with) == 0; };
    const auto reads = [&](const std::vector<Word>& words) {
        static constexpr std::string_view plain[] = {"ls", "cat", "head", "tail", "wc", "grep", "pwd", "cd", "echo", "printf", "true", "stat", "du", "cut", "nl", "tr", "diff", "basename", "dirname", "realpath"};
        const auto& program = words.front().text;
        if (words.front().glob_first) return false;
        if (std::find(std::begin(plain), std::end(plain), program) != std::end(plain)) return true;
        // The rest have options that write or run: no name of a file may stand where one would be read.
        for (const auto& word : words) if (word.glob_first) return false;
        const auto none = [&](auto&& bad) { return std::none_of(words.begin() + 1, words.end(), [&](const Word& word) { return bad(word.text); }); };
        if (program == "find") return none([&](const std::string& word) {
            return starts(word, "-exec") || starts(word, "-ok") || starts(word, "-delete") || starts(word, "-fls") || starts(word, "-fprint"); });
        if (program == "rg") return none([&](const std::string& word) { return word == "--pre" || starts(word, "--pre=") || starts(word, "--hostname-bin"); });
        if (program == "sort") return none([&](const std::string& word) { return starts(word, "-") && word.find_first_not_of("-bdfghinruVk0123456789,") != std::string::npos; });
        if (program == "uniq") return none([&](const std::string& word) { return !starts(word, "-"); });   // (its second file is written)
        if (program == "sed") {   // (sed -n 1,80p FILE: its lines, and none of its other commands)
            return words.size() >= 3 && words[1].text == "-n" && words[2].text.size() > 1 && words[2].text.back() == 'p' &&
                words[2].text.find_first_not_of("0123456789,$") == words[2].text.size() - 1 &&
                std::none_of(words.begin() + 3, words.end(), [&](const Word& word) { return starts(word.text, "-"); });
        }
        if (program != "git") return false;
        std::size_t at = 1;
        while (at < words.size() && (words[at].text == "--no-pager" || words[at].text == "-C")) at += words[at].text == "-C" ? 2 : 1;
        if (at >= words.size()) return false;
        static constexpr std::string_view looks[] = {"log", "show", "diff", "status", "blame", "grep", "ls-files", "ls-tree", "rev-parse", "rev-list", "merge-base", "shortlog", "describe"};
        const auto& verb = words[at].text;
        const bool grep = verb == "grep";
        if (std::find(std::begin(looks), std::end(looks), verb) == std::end(looks)) return false;
        // (git takes a long option cut short: --outp=FILE is --output=FILE)
        return none([&](const std::string& word) {
            return (starts(word, "--o") && word != "--oneline") || (starts(word, "--ex") && word != "--exit-code") ||
                (grep && starts(word, "-") && !starts(word, "--") && word.find('O') != std::string::npos);
        });
    };

    std::vector<Word> words;
    Word word;
    bool open = false;   // a word is being read
    const auto end_word = [&] { if (open) words.push_back(std::move(word)); word = {}; open = false; };
    // The programs before an operator; `needs` when one has to be there (a && b, a | b).
    const auto end_command = [&](bool needs) {
        end_word();
        const bool good = words.empty() ? !needs : reads(words);
        words.clear();
        return good;
    };
    bool owed = false;   // after && || and |, another command has to follow
    for (std::size_t i = 0; i < command.size(); ++i) {
        const char c = command[i];
        if (static_cast<unsigned char>(c) < ' ' && c != '\t' && c != '\n') return false;
        if (c == ' ' || c == '\t') { end_word(); continue; }
        if (c == '\n' || c == ';') { if (!end_command(owed)) return false; owed = false; continue; }
        if (c == '|' || c == '&') {
            const bool twice = i + 1 < command.size() && command[i + 1] == c;
            if ((c == '&' && !twice) || !end_command(true)) return false;
            if (twice) ++i;
            else if (i + 1 < command.size() && command[i + 1] == '&') return false;
            owed = true;
            continue;
        }
        if (!open && c == '2') {   // errors thrown away, or said with the rest
            bool skipped = false;
            for (const std::string_view aside : {"2>/dev/null", "2> /dev/null", "2>&1"}) {
                const auto after = i + aside.size();
                if (command.compare(i, aside.size(), aside) != 0 || (after < command.size() && std::string_view(" \t\n;|&").find(command[after]) == std::string_view::npos)) continue;
                i = after - 1;
                skipped = true;
                break;
            }
            if (skipped) continue;
        }
        if (std::string_view("<>$`(){}#!").find(c) != std::string_view::npos) return false;
        if (c == '\'' || c == '"') {
            open = true;
            for (++i; i < command.size() && command[i] != c; ++i) {
                if (c == '"' && (command[i] == '$' || command[i] == '`')) return false;
                if (c == '"' && command[i] == '\\' && i + 1 < command.size()) ++i;
                word.text += command[i];
            }
            if (i >= command.size()) return false;
            continue;
        }
        if (c == '\\') {
            if (i + 1 >= command.size() || command[i + 1] == '\n') return false;
            open = true;
            word.text += command[++i];
            continue;
        }
        if ((c == '*' || c == '?' || c == '[') && (word.text.empty() || word.text.front() == '-')) word.glob_first = true;
        open = true;
        word.text += c;
    }
    const bool any = open || !words.empty();
    if (!any && command.find_first_not_of(" \t\n;") == std::string::npos) return false;
    return end_command(owed);
}

} // namespace stellar
