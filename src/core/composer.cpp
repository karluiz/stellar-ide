#include "composer.hpp"

#include "checkpoints.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <utility>
#include <nlohmann/json.hpp>

namespace stellar {
namespace {

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::string trim(const std::string& value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::string shortened(const std::string& value, size_t limit) {
    return value.size() <= limit ? value : value.substr(0, limit - 1) + "…";
}

CompletionItem read_skill(const std::filesystem::path& path, bool directory_form) {
    std::ifstream input(path);
    std::string line;
    std::string name;
    std::string description;
    bool frontmatter = false;
    bool closed = false;
    bool block = false;   // inside a YAML block description (`description: >-` and indented lines)
    while (std::getline(input, line)) {
        const auto clean = trim(line);
        if (block) {
            if (!line.empty() && (line[0] == ' ' || line[0] == '\t')) {
                if (!clean.empty()) description += (description.empty() ? "" : " ") + clean;
                continue;
            }
            block = false;
        }
        if (!frontmatter && clean == "---") {
            frontmatter = true;
            continue;
        }
        if (frontmatter && !closed && clean == "---") {
            closed = true;
            continue;
        }
        if (frontmatter && !closed) {
            const auto colon = clean.find(':');
            if (colon == std::string::npos) continue;
            const auto key = trim(clean.substr(0, colon));
            const auto value = trim(clean.substr(colon + 1));
            if (line[0] == ' ' || line[0] == '\t') continue;
            if (key == "name") name = value;
            else if (key == "description") {
                if (value.empty() || ((value[0] == '>' || value[0] == '|') && value.size() <= 2)) block = true;
                else if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front()) description = value.substr(1, value.size() - 2);
                else description = value;
            }
            continue;
        }
        if (!directory_form && description.empty() && !clean.empty()) description = clean;
    }
    if (!directory_form && name.empty()) name = path.stem().string();
    if (name.empty() || description.empty()) return {};
    return {name, shortened(description, 72)};
}

void scan_skills(const std::filesystem::path& root, std::map<std::string, CompletionItem>& result, std::map<std::string, std::filesystem::path>& files) {
    std::error_code error;
    if (!std::filesystem::is_directory(root, error)) return;
    for (const auto& entry : std::filesystem::directory_iterator(root, error)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".md") continue;
        auto skill = read_skill(entry.path(), false);
        if (!skill.text.empty()) { files[lower(skill.text)] = entry.path(); result[lower(skill.text)] = std::move(skill); }
    }
    for (const auto& entry : std::filesystem::directory_iterator(root, error)) {
        if (!entry.is_directory()) continue;
        const auto path = entry.path() / "SKILL.md";
        if (!std::filesystem::is_regular_file(path, error)) continue;
        auto skill = read_skill(path, true);
        if (!skill.text.empty()) { files[lower(skill.text)] = path; result[lower(skill.text)] = std::move(skill); }
    }
}

} // namespace

void ComposerIndex::set_workspace(std::filesystem::path root) {
    root_ = std::move(root);
}

void ComposerIndex::refresh() {
    skills_.clear();
    files_.clear();
    file_set_.clear();
    skill_files_.clear();
    std::map<std::string, CompletionItem> skills;
    // The user's skills, then the workspace's (a workspace's own wins): Kimi Code's, the shared
    // .agents ones, and Claude Code's.
    if (const auto* home = std::getenv("HOME")) {
        scan_skills(std::filesystem::path(home) / ".claude" / "skills", skills, skill_files_);
        scan_skills(std::filesystem::path(home) / ".kimi-code" / "skills", skills, skill_files_);
        scan_skills(std::filesystem::path(home) / ".agents" / "skills", skills, skill_files_);
    }
    scan_skills(root_ / ".claude" / "skills", skills, skill_files_);
    scan_skills(root_ / ".kimi-code" / "skills", skills, skill_files_);
    scan_skills(root_ / ".agents" / "skills", skills, skill_files_);
    scan_skills(root_ / ".stellar" / "skills", skills, skill_files_);
    for (const auto& one : insignia_) { skills.erase(lower(one.name)); skill_files_[lower(one.name)] = one.file; }
    for (auto& [name, skill] : skills) skills_.push_back(std::move(skill));
    std::sort(skills_.begin(), skills_.end(), [](const auto& a, const auto& b) {
        return lower(a.text) < lower(b.text);
    });

    std::error_code error;
    std::filesystem::recursive_directory_iterator iterator(root_, std::filesystem::directory_options::skip_permission_denied, error);
    const std::filesystem::recursive_directory_iterator end;
    while (iterator != end) {
        if (error) {
            error.clear();
            iterator.increment(error);
            continue;
        }
        const auto& entry = *iterator;
        if (entry.is_directory()) {
            // Same exclusions as checkpoints, so mentions never offer build output or binaries.
            if (ignored_directory(entry.path())) iterator.disable_recursion_pending();
        } else if (entry.is_regular_file() && !entry.is_symlink() && !compiled_artifact(entry.path())) {
            auto relative = std::filesystem::relative(entry.path(), root_, error).generic_string();
            if (!error && file_set_.insert(relative).second) files_.push_back(std::move(relative));
        }
        iterator.increment(error);
        if (files_.size() >= 8000) break;
    }
    std::sort(files_.begin(), files_.end());
}

std::vector<CompletionItem> ComposerIndex::skills(const std::string& prefix, bool namespaced, bool plain) const {
    std::vector<CompletionItem> result;
    const auto query = lower(prefix);
    // The insignia lead, as /name whatever the harness: Stellar tells the agent where they are written.
    for (const auto& one : insignia_) {
        if (one.offered && lower(one.name).rfind(query, 0) == 0) result.push_back({one.name, one.detail});
    }
    for (const auto& skill : skills_) {
        if (lower(skill.text).rfind(query, 0) != 0) continue;
        auto text = plain || namespaced || !query.empty() ? skill.text : "skill:" + skill.text;
        result.push_back({std::move(text), skill.detail});
        if (result.size() >= 400) break;
    }
    return result;
}

std::vector<CompletionItem> ComposerIndex::files(const std::string& directory, const std::string& prefix) const {
    std::vector<CompletionItem> result;
    const auto query = lower(prefix);
    for (const auto& file : files_) {
        if (file.rfind(directory, 0) != 0) continue;
        const auto remaining = file.substr(directory.size());
        if (lower(remaining).rfind(query, 0) != 0) continue;
        const auto parent = std::filesystem::path(file).parent_path().generic_string();
        // A suggestion that already spells its folder ("wiki/Home.md") does not say it again.
        const bool shows_folder = remaining.find('/') != std::string::npos;
        result.push_back({remaining, shows_folder ? std::string() : parent.empty() ? "Workspace root" : parent});
        if (result.size() >= 400) break;
    }
    return result;
}

std::vector<CompletionItem> ComposerIndex::search_files(const std::string& query, size_t limit) const {
    std::vector<CompletionItem> result;
    const auto needle = lower(query);
    for (const auto& file : files_) {
        if (!needle.empty() && lower(file).find(needle) == std::string::npos) continue;
        const auto parent = std::filesystem::path(file).parent_path().generic_string();
        result.push_back({file, parent.empty() ? "Workspace root" : parent});
        if (result.size() >= limit) break;
    }
    return result;
}

std::vector<ContentMatch> ComposerIndex::search_content(const std::string& query, size_t limit) const {
    std::vector<ContentMatch> result;
    const auto needle = lower(trim(query));
    if (needle.empty() || limit == 0) return result;
    for (const auto& relative : files_) {
        const auto path = root_ / relative;
        std::error_code error;
        if (std::filesystem::file_size(path, error) > 2 * 1024 * 1024 || error) continue;
        std::ifstream input(path, std::ios::binary);
        if (!input) continue;
        const std::string content{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        if (content.find('\0') != std::string::npos) continue;
        int line_number = 1;
        size_t begin = 0;
        while (begin <= content.size()) {
            const auto end = content.find('\n', begin);
            auto line = content.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (lower(line).find(needle) != std::string::npos) {
                result.push_back({relative, line_number, shortened(trim(line), 160)});
                if (result.size() >= limit) return result;
            }
            if (end == std::string::npos) break;
            begin = end + 1;
            ++line_number;
        }
    }
    return result;
}

std::vector<ComposerIndex::MentionSpan> ComposerIndex::mention_spans(const std::string& text) const {
    std::vector<MentionSpan> result;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '@' || (i > 0 && !std::isspace(static_cast<unsigned char>(text[i - 1])))) continue;
        const size_t at = i;
        size_t begin = ++i;
        size_t end = begin;
        bool quoted = false;
        if (begin < text.size() && text[begin] == '"') {
            quoted = true;
            ++begin;
            end = text.find('"', begin);
            if (end == std::string::npos) continue;
        } else {
            end = text.find_first_of(" \t\r\n", begin);
            if (end == std::string::npos) end = text.size();
        }
        const auto token = text.substr(begin, end - begin);
        if (auto relative = resolve_mention(token); !relative.empty()) {
            result.push_back({at, end + (quoted ? 1 : 0), token, std::move(relative)});
        }
        i = end;
    }
    return result;
}

std::string ComposerIndex::resolve_mention(const std::string& token) const {
    if (token.empty()) return {};
    if (has_file(token)) return token;
    if (token.back() == '/') return {};
    std::string found;
    for (const auto& file : files_) {
        if (file.size() <= token.size() || file[file.size() - token.size() - 1] != '/') continue;
        if (file.compare(file.size() - token.size(), token.size(), token) != 0 || !file_set_.count(file)) continue;
        if (!found.empty()) return {};  // two files end so: the mention must say more
        found = file;
    }
    return found;
}

std::string ComposerIndex::short_mention(const std::string& relative) const {
    for (size_t cut = relative.rfind('/'); cut != std::string::npos; cut = cut == 0 ? std::string::npos : relative.rfind('/', cut - 1)) {
        const auto tail = relative.substr(cut + 1);
        if (resolve_mention(tail) == relative) return tail;
    }
    return relative;
}

std::string ComposerIndex::expand_mentions(const std::string& text) const {
    std::string result;
    size_t copied = 0;
    for (const auto& span : mention_spans(text)) {
        if (span.token == span.relative) continue;
        result += text.substr(copied, span.from - copied);
        const bool spaced = span.relative.find_first_of(" \t") != std::string::npos;
        result += spaced ? "@\"" + span.relative + "\"" : "@" + span.relative;
        copied = span.to;
    }
    return result + text.substr(copied);
}

std::vector<std::filesystem::path> ComposerIndex::mentions(const std::string& text) const {
    std::vector<std::filesystem::path> result;
    for (const auto& span : mention_spans(text)) result.push_back(root_ / std::filesystem::path(span.relative));
    return result;
}

std::vector<ContextAttachment> ComposerIndex::mention_details(const std::string& text) const {
    std::vector<ContextAttachment> result;
    for (const auto& path : mentions(text)) {
        std::error_code error;
        const auto bytes = std::filesystem::file_size(path, error);
        if (error) continue;
        result.push_back({path, bytes, std::max<std::uintmax_t>(1, (bytes + 3) / 4)});
    }
    return result;
}

// Takes out the mention in [token, stop) with one of the spaces around it, so "Compare @a with"
// reads "Compare with", not "Compare  with".
static void erase_mention(std::string& text, size_t token, size_t stop) {
    const bool space_before = token == 0 || text[token - 1] == ' ';
    if (space_before && stop < text.size() && text[stop] == ' ') ++stop;
    else if (stop >= text.size() && token > 0 && text[token - 1] == ' ') --token;
    text.erase(token, stop - token);
}

std::string ComposerIndex::strip_mention(const std::string& text, const std::string& relative) const {
    std::string result = text;
    for (size_t i = 0; i < result.size(); ++i) {
        if (result[i] != '@' || (i > 0 && !std::isspace(static_cast<unsigned char>(result[i - 1])))) continue;
        const size_t token = i;
        size_t begin = ++i;
        size_t end = begin;
        bool quoted = false;
        if (begin < result.size() && result[begin] == '"') {
            quoted = true;
            ++begin;
            end = result.find('"', begin);
            if (end == std::string::npos) continue;
        } else {
            end = result.find_first_of(" \t\r\n", begin);
            if (end == std::string::npos) end = result.size();
        }
        if (resolve_mention(result.substr(begin, end - begin)) != relative) continue;
        erase_mention(result, token, end + (quoted ? 1 : 0));
        i = token;
    }
    return result;
}

std::string ComposerIndex::strip_mentions(const std::string& text) const {
    std::string result = text;
    for (size_t i = 0; i < result.size(); ++i) {
        if (result[i] != '@' || (i > 0 && !std::isspace(static_cast<unsigned char>(result[i - 1])))) continue;
        const size_t token = i;
        size_t begin = ++i;
        size_t end = begin;
        bool quoted = false;
        if (begin < result.size() && result[begin] == '"') {
            quoted = true;
            ++begin;
            end = result.find('"', begin);
            if (end == std::string::npos) continue;
        } else {
            end = result.find_first_of(" \t\r\n", begin);
            if (end == std::string::npos) end = result.size();
        }
        if (resolve_mention(result.substr(begin, end - begin)).empty()) continue;
        erase_mention(result, token, end + (quoted ? 1 : 0));
        i = token;
    }
    return result;
}

std::vector<std::pair<std::string, std::filesystem::path>> ComposerIndex::asked_skills(const std::string& text) const {
    std::vector<std::pair<std::string, std::filesystem::path>> result;
    for (size_t at = text.find('/'); at != std::string::npos; at = text.find('/', at + 1)) {
        if (at > 0 && !std::isspace(static_cast<unsigned char>(text[at - 1]))) continue;
        size_t from = at + 1;
        if (text.compare(from, 6, "skill:") == 0) from += 6;
        size_t to = from;
        while (to < text.size() && !std::isspace(static_cast<unsigned char>(text[to]))) ++to;
        const auto found = skill_files_.find(lower(text.substr(from, to - from)));
        if (found == skill_files_.end()) continue;
        const auto name = text.substr(from, to - from);
        if (std::none_of(result.begin(), result.end(), [&](const auto& one) { return lower(one.first) == lower(name); })) result.emplace_back(name, found->second);
    }
    return result;
}

void ComposerIndex::set_insignia(std::vector<InsigniaEntry> entries) {
    for (const auto& one : insignia_) skill_files_.erase(lower(one.name));
    insignia_ = std::move(entries);
    for (const auto& one : insignia_) skill_files_[lower(one.name)] = one.file;
    // (a skill the user has under the same name gives way to the insignia)
    skills_.erase(std::remove_if(skills_.begin(), skills_.end(), [&](const auto& skill) { return is_insignia(skill.text); }), skills_.end());
}

bool ComposerIndex::is_insignia(const std::string& name) const {
    const auto query = lower(name);
    return std::any_of(insignia_.begin(), insignia_.end(), [&](const auto& one) { return lower(one.name) == query; });
}

std::vector<ComposerIndex::SkillArgument> ComposerIndex::skill_arguments(const std::string& skill) const {
    auto name = lower(skill);
    if (name.rfind("skill:", 0) == 0) name = name.substr(6);
    const auto found = skill_files_.find(name);
    if (found == skill_files_.end()) return {};
    std::ifstream input(found->second);
    std::vector<SkillArgument> out;
    std::string line;
    int fences = 0;
    bool frontmatter = false;
    while (std::getline(input, line)) {
        const auto clean = trim(line);
        if (clean == "---" && fences < 2) { ++fences; frontmatter = fences == 1; continue; }
        if (frontmatter) {
            if (clean.rfind("argument-hint:", 0) == 0) {
                auto hint = trim(clean.substr(14));
                if (hint.size() >= 2 && (hint.front() == '"' || hint.front() == '\'') && hint.back() == hint.front()) hint = hint.substr(1, hint.size() - 2);
                if (!hint.empty()) out.insert(out.begin(), {"", hint, ""});
            }
            continue;
        }
        // "| `name [what]` | … | detail |": the first cell a command in backticks, the last but one (or the second) its detail
        if (clean.size() < 6 || clean[0] != '|') continue;
        std::vector<std::string> cells;
        for (size_t at = 1; at < clean.size();) {
            const auto bar = clean.find('|', at);
            if (bar == std::string::npos) break;
            cells.push_back(trim(clean.substr(at, bar - at)));
            at = bar + 1;
        }
        if (cells.size() < 2 || cells[0].size() < 3 || cells[0].front() != '`' || cells[0].back() != '`') continue;
        const auto command = cells[0].substr(1, cells[0].size() - 2);
        const auto space = command.find(' ');
        const auto word = command.substr(0, space);
        if (word.empty() || !std::all_of(word.begin(), word.end(), [](unsigned char c) { return std::islower(c) || std::isdigit(c) || c == '-' || c == '_'; })) continue;
        if (std::any_of(out.begin(), out.end(), [&](const auto& one) { return one.name == word; })) continue;
        // the longest cell after the first is the description
        std::string detail;
        for (size_t k = 1; k < cells.size(); ++k) if (cells[k].size() > detail.size() && cells[k].find("](") == std::string::npos) detail = cells[k];
        out.push_back({word, space == std::string::npos ? "" : trim(command.substr(space + 1)), shortened(detail, 72)});
    }
    return out;
}

bool ComposerIndex::has_skill(const std::string& name) const {
    if (is_insignia(name)) return true;
    const auto query = lower(name);
    return std::any_of(skills_.begin(), skills_.end(), [&](const auto& skill) {
        return lower(skill.text) == query;
    });
}

bool ComposerIndex::has_file(const std::string& relative) const {
    return file_set_.count(relative) > 0;
}

std::string image_token(int number) { return "[Image #" + std::to_string(number) + "]"; }

std::vector<int> image_tokens(const std::string& text) {
    static const std::string opening = "[Image #";
    std::vector<int> numbers;
    for (size_t at = text.find(opening); at != std::string::npos; at = text.find(opening, at + 1)) {
        size_t end = at + opening.size();
        int number = 0;
        size_t digits = 0;
        while (end < text.size() && text[end] >= '0' && text[end] <= '9' && digits < 4) {
            number = number * 10 + (text[end] - '0');
            ++end;
            ++digits;
        }
        if (digits == 0 || end >= text.size() || text[end] != ']' || number == 0) continue;
        if (std::find(numbers.begin(), numbers.end(), number) == numbers.end()) numbers.push_back(number);
    }
    return numbers;
}

std::string strip_image_token(const std::string& text, int number) {
    const auto token = image_token(number);
    std::string result = text;
    for (size_t at = result.find(token); at != std::string::npos; at = result.find(token, at)) {
        const size_t length = token.size() + (at + token.size() < result.size() && result[at + token.size()] == ' ' ? 1 : 0);
        result.erase(at, length);
    }
    return result;
}

namespace {

std::vector<int> numbered_tokens(const std::string& text, const std::string& opening) {
    std::vector<int> numbers;
    for (size_t at = text.find(opening); at != std::string::npos; at = text.find(opening, at + 1)) {
        size_t end = at + opening.size();
        int number = 0;
        size_t digits = 0;
        while (end < text.size() && text[end] >= '0' && text[end] <= '9' && digits < 4) {
            number = number * 10 + (text[end] - '0');
            ++end;
            ++digits;
        }
        if (digits == 0 || end >= text.size() || text[end] != ']') continue;
        if (std::find(numbers.begin(), numbers.end(), number) == numbers.end()) numbers.push_back(number);
    }
    return numbers;
}

std::string grouped(size_t number) {
    auto digits = std::to_string(number);
    for (int at = static_cast<int>(digits.size()) - 3; at > 0; at -= 3) digits.insert(static_cast<size_t>(at), ",");
    return digits;
}

std::string about_tokens(size_t tokens) {
    if (tokens < 1000) return "about " + std::to_string(std::max<size_t>(10, (tokens + 5) / 10 * 10)) + " tokens";
    if (tokens < 10'000) {
        const auto tenths = (tokens + 50) / 100;
        return "about " + std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + "k tokens";
    }
    return "about " + std::to_string((tokens + 500) / 1000) + "k tokens";
}

std::string counted_as(size_t count, const char* one, const char* many) { return grouped(count) + " " + (count == 1 ? one : many); }

std::string strip_ends(const std::string& text) {
    const auto from = text.find_first_not_of(" \t\r\n"), to = text.find_last_not_of(" \t\r\n");
    return from == std::string::npos ? std::string{} : text.substr(from, to - from + 1);
}

// At most `most` bytes, cut between characters, with an ellipsis when something was left out.
std::string clipped(const std::string& text, size_t most) {
    if (text.size() <= most) return text;
    size_t end = most;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
    return text.substr(0, end) + "…";
}

bool starts_with_word(const std::string& line, const char* word) {
    const size_t length = std::char_traits<char>::length(word);
    return line.compare(0, length, word) == 0;
}

bool holds(const std::string& text, const char* what) { return text.find(what) != std::string::npos; }

bool error_line(const std::string& line) {
    for (const char* sign : {"ERROR", "Error:", "error:", " error ", "FATAL", "Exception", "Traceback (most recent call last)", "panic:", "FAILED", "CRITICAL"})
        if (holds(line, sign)) return true;
    return false;
}

bool warning_line(const std::string& line) {
    for (const char* sign : {"WARN", "Warning:", "warning:", "DeprecationWarning"}) if (holds(line, sign)) return true;
    return false;
}

// A line of a log: it starts with a time or a level, or it is a frame of a stack trace.
bool log_line(const std::string& line) {
    const auto at = line.find_first_not_of(" \t");
    if (at == std::string::npos) return false;
    const auto body = line.substr(at, 40);
    if (starts_with_word(body, "at ") || starts_with_word(body, "File \"") || starts_with_word(body, "Traceback")) return true;
    for (const char* level : {"INFO", "DEBUG", "WARN", "ERROR", "TRACE", "FATAL", "[info]", "[error]", "[warn]", "[debug]"})
        if (holds(body, level)) return true;
    // 2026-12-24T10:45:21 or 10:45:21 or [12/24/2026
    int digits = 0, colons = 0;
    for (size_t i = 0; i < body.size() && i < 24; ++i) {
        if (body[i] >= '0' && body[i] <= '9') ++digits;
        else if (body[i] == ':') ++colons;
    }
    return digits >= 6 && colons >= 2;
}

struct Language {
    const char* name;
    std::vector<const char*> signs;
};

// The language of a code, by what only it says; nothing when no sign is strong enough.
std::string language_of(const std::vector<std::string>& lines) {
    static const std::vector<Language> languages = {
        {"Python", {"def ", "import ", "from ", "self.", "elif ", "print(", "    return ", "__name__"}},
        {"TypeScript", {": string", ": number", "interface ", "export type ", "<T>", ": Promise<", "as const"}},
        {"JavaScript", {"const ", "let ", "=> {", "function ", "require(", "console.log(", "export default", "module.exports"}},
        {"C++", {"#include <", "std::", "::", "nullptr", "template <", "const auto"}},
        {"C", {"#include \"", "#define ", "int main(", "printf(", "void *", "->"}},
        {"Rust", {"fn ", "let mut ", "impl ", "pub fn ", "use std::", "match ", "-> Result<"}},
        {"Go", {"func ", "package ", ":= ", "fmt.", "err != nil"}},
        {"Java", {"public class ", "private ", "System.out", "import java.", "@Override", "public static void"}},
        {"C#", {"using System", "namespace ", "public async ", "Console.Write", "{ get; set; }"}},
        {"SQL", {"SELECT ", "FROM ", "WHERE ", "INSERT INTO", "CREATE TABLE", "JOIN "}},
        {"Shell", {"#!/bin/", "echo ", "fi", "then", "$(", "set -e", "export "}},
        {"HTML", {"<!doctype", "<!DOCTYPE", "<div", "</div>", "<html", "<span", "<script"}},
        {"CSS", {"{", "px;", "margin:", "display:", "color:", "@media"}},
        {"YAML", {"- name:", "apiVersion:", "kind:", "  - ", "version:"}},
        {"GDScript", {"extends ", "func _", "var ", "@export", "@onready"}},
    };
    std::string best;
    int most = 0;
    for (const auto& language : languages) {
        int score = 0;
        for (const auto& line : lines) {
            for (const char* sign : language.signs) if (holds(line, sign)) { ++score; break; }
        }
        // (a language is named by several of its signs, not by one word a sentence could hold)
        int kinds = 0;
        for (const char* sign : language.signs) {
            if (std::any_of(lines.begin(), lines.end(), [&](const auto& line) { return holds(line, sign); })) ++kinds;
        }
        if (kinds < 2) continue;
        score += kinds * 2;
        if (score > most) most = score, best = language.name;
    }
    return best;
}

// A line of code: it ends as code does or begins with a word of a language.
bool code_line(const std::string& line) {
    const auto text = strip_ends(line);
    if (text.empty()) return false;
    const char last = text.back();
    if (last == ';' || last == '{' || last == '}' || last == ')' || last == ',') return true;
    if (last == ':' && (starts_with_word(text, "def ") || starts_with_word(text, "class ") || starts_with_word(text, "if ") ||
                        starts_with_word(text, "for ") || starts_with_word(text, "else") || starts_with_word(text, "while ") ||
                        starts_with_word(text, "try") || starts_with_word(text, "except") || starts_with_word(text, "with "))) return true;
    for (const char* word : {"import ", "from ", "#include", "const ", "let ", "var ", "return ", "func ", "fn ", "public ", "private ", "//", "# ", "/*", "@", "</", "<"})
        if (starts_with_word(text, word)) return word[0] != '#' || text.size() < 2 || text[1] != ' ' || !holds(text, " the ");
    return holds(text, " = ") || holds(text, "->") || holds(text, "=>") || holds(text, "()");
}

// A line that names something in a code: a function, a class, what it brings in.
bool naming_line(const std::string& line) {
    const auto text = strip_ends(line);
    for (const char* word : {"def ", "class ", "function ", "func ", "fn ", "pub fn ", "import ", "from ", "#include", "export ", "interface ", "struct ", "impl ", "public class ", "CREATE "})
        if (starts_with_word(text, word)) return true;
    return false;
}

std::string first_sentence(const std::string& text) {
    auto words = strip_ends(text);
    // (a heading's marks are not its words)
    while (!words.empty() && (words.front() == '#' || words.front() == '>' || words.front() == '*' || words.front() == '-' || words.front() == ' ')) words.erase(0, 1);
    const auto line_end = words.find('\n');
    if (line_end != std::string::npos) words = words.substr(0, line_end);
    for (size_t at = 0; at + 1 < words.size(); ++at) {
        if ((words[at] == '.' || words[at] == '?' || words[at] == '!') && words[at + 1] == ' ' && at > 24) {
            words = words.substr(0, at + 1);
            break;
        }
    }
    words = strip_ends(words);
    if (words.size() <= 120) return words;
    // (cut between words, not inside one)
    const auto space = words.rfind(' ', 116);
    words = words.substr(0, space == std::string::npos || space < 60 ? 116 : space);
    while (!words.empty() && (words.back() == ':' || words.back() == ',' || words.back() == ';' || words.back() == ' ')) words.pop_back();
    return words + "…";
}

std::string listed(const std::vector<std::string>& names) {
    std::string words;
    const size_t shown = std::min<size_t>(names.size(), 4);
    for (size_t i = 0; i < shown; ++i) words += (i == 0 ? "" : i + 1 == shown && shown == names.size() ? " and " : ", ") + names[i];
    if (names.size() > shown) words += " and " + std::to_string(names.size() - shown) + " more";
    return words;
}

} // namespace

std::string paste_token(int number) { return "[Pasted text #" + std::to_string(number) + "]"; }

std::vector<int> paste_tokens(const std::string& text) { return numbered_tokens(text, "[Pasted text #"); }

std::string strip_paste_token(const std::string& text, int number) {
    const auto token = paste_token(number);
    std::string result = text;
    for (size_t at = result.find(token); at != std::string::npos; at = result.find(token, at)) {
        const size_t length = token.size() + (at + token.size() < result.size() && result[at + token.size()] == ' ' ? 1 : 0);
        result.erase(at, length);
    }
    return result;
}

bool folds_when_pasted(const std::string& text) {
    if (text.size() >= 800) return true;
    return std::count(text.begin(), text.end(), '\n') >= 11;
}

PastedSummary summarize_pasted(const std::string& text) {
    PastedSummary summary;
    std::vector<std::string> lines;
    {
        std::istringstream stream(text);
        for (std::string line; std::getline(stream, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            lines.push_back(std::move(line));
        }
    }
    summary.lines = lines.size();
    bool inside = false;
    for (const unsigned char c : text) {
        const bool space = c == ' ' || c == '\n' || c == '\t' || c == '\r';
        if (!space && !inside) ++summary.words;
        inside = !space;
    }
    summary.tokens = (text.size() + 3) / 4;
    const auto lines_and_tokens = counted_as(summary.lines, "line", "lines") + " · " + about_tokens(summary.tokens);

    // Data: it reads whole as JSON.
    const auto body = strip_ends(text);
    if (!body.empty() && (body.front() == '{' || body.front() == '[') && (body.back() == '}' || body.back() == ']') && body.size() <= 8u * 1024u * 1024u) {
        const auto data = nlohmann::json::parse(body, nullptr, false);
        if (!data.is_discarded() && (data.is_array() || data.is_object())) {
            summary.kind = PastedSummary::Kind::Data;
            summary.title = "Pasted data · JSON";
            const auto keys_of = [](const nlohmann::json& object) {
                std::vector<std::string> keys;
                for (auto it = object.begin(); it != object.end(); ++it) keys.push_back(clipped(it.key(), 24));
                return keys;
            };
            if (data.is_array()) {
                summary.size = counted_as(data.size(), "item", "items");
                if (!data.empty() && data.front().is_object()) {
                    const auto keys = keys_of(data.front());
                    summary.size += " · " + counted_as(keys.size(), "field", "fields") + " each";
                    summary.gist = "A list of objects with " + listed(keys) + ".";
                } else if (!data.empty()) {
                    summary.gist = std::string("A list of ") + (data.front().is_number() ? "numbers" : data.front().is_string() ? "texts" : "values") + ". The first is " + clipped(data.front().dump(), 60) + ".";
                } else summary.gist = "An empty list.";
            } else {
                const auto keys = keys_of(data);
                summary.size = counted_as(keys.size(), "key", "keys");
                summary.gist = keys.empty() ? "An empty object." : "An object with " + listed(keys) + ".";
            }
            summary.size += " · " + about_tokens(summary.tokens);
            return summary;
        }
    }

    size_t full = 0, logs = 0, codes = 0, errors = 0, warnings = 0, first_error = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        const auto& line = lines[i];
        if (strip_ends(line).empty()) continue;
        ++full;
        if (log_line(line)) ++logs;
        if (code_line(line)) ++codes;
        if (error_line(line)) {
            if (errors++ == 0) first_error = i + 1;
        } else if (warning_line(line)) ++warnings;
    }
    full = std::max<size_t>(full, 1);

    // A log: most of its lines begin as a log's do, or it is a stack trace.
    const bool trace = holds(text, "Traceback (most recent call last)") || (errors > 0 && logs * 3 >= full);
    if (logs * 2 >= full || trace) {
        summary.kind = PastedSummary::Kind::Log;
        summary.title = trace && logs * 2 < full ? "Pasted log · a stack trace" : "Pasted log";
        summary.size = lines_and_tokens;
        if (errors > 0) {
            // (of a Python trace the line that says what failed is its last)
            size_t said = first_error;
            if (holds(lines[first_error - 1], "Traceback")) {
                for (size_t i = lines.size(); i > first_error; --i) if (!strip_ends(lines[i - 1]).empty()) { said = i; break; }
            }
            summary.gist = "First error at line " + std::to_string(said) + ": “" + clipped(strip_ends(lines[said - 1]), 96) + "”";
            summary.note = counted_as(errors, "error", "errors") + (warnings > 0 ? " · " + counted_as(warnings, "warning", "warnings") : "");
        } else {
            summary.gist = "No error in it. It begins “" + clipped(strip_ends(lines.front()), 90) + "”";
            if (warnings > 0) summary.note = counted_as(warnings, "warning", "warnings");
        }
        return summary;
    }

    // Code: most of its lines are code, and a language is named when its signs are there.
    if (codes * 5 >= full * 3) {
        summary.kind = PastedSummary::Kind::Code;
        const auto language = language_of(lines);
        summary.title = language.empty() ? "Pasted code" : "Pasted code · " + language;
        summary.size = lines_and_tokens;
        size_t functions = 0, classes = 0;
        std::string first;
        for (const auto& line : lines) {
            const auto words = strip_ends(line);
            if (words.empty()) continue;
            if (first.empty()) first = words;
            if (starts_with_word(words, "def ") || starts_with_word(words, "function ") || starts_with_word(words, "func ") || starts_with_word(words, "fn ") ||
                starts_with_word(words, "pub fn ") || starts_with_word(words, "async def ") || starts_with_word(words, "async function ") || starts_with_word(words, "export function ")) ++functions;
            else if (starts_with_word(words, "class ") || starts_with_word(words, "struct ") || starts_with_word(words, "interface ") || starts_with_word(words, "public class ") || starts_with_word(words, "export class ")) ++classes;
        }
        std::string parts;
        if (classes > 0) parts = counted_as(classes, "class", "classes");
        if (functions > 0) parts += (parts.empty() ? "" : ", ") + counted_as(functions, "function", "functions");
        summary.gist = (parts.empty() ? "" : parts + ". ") + "Begins with “" + clipped(first, 80) + "”";
        return summary;
    }

    summary.title = "Pasted text";
    const bool markdown = std::count_if(lines.begin(), lines.end(), [](const auto& line) { return starts_with_word(line, "# ") || starts_with_word(line, "## ") || starts_with_word(line, "### "); }) >= 1;
    if (markdown) summary.title += " · Markdown";
    summary.size = counted_as(summary.words, "word", "words") + " · " + lines_and_tokens;
    const auto opening = first_sentence(body);
    summary.gist = opening.empty() ? std::string{} : "“" + opening + "”";
    if (!body.empty() && body.back() == '?') summary.gist += (summary.gist.empty() ? "" : " ") + std::string("It ends on a question.");
    return summary;
}

std::vector<PastedRow> pasted_miniature(const std::string& text, PastedSummary::Kind kind, size_t rows) {
    std::vector<PastedRow> result;
    std::istringstream stream(text);
    const size_t width = kind == PastedSummary::Kind::Text ? 104 : 96;
    std::string rest;   // what is left of a line of prose after the row it filled
    for (std::string line; result.size() < rows && (!rest.empty() || std::getline(stream, line));) {
        if (!rest.empty()) line = std::exchange(rest, {});
        if (!line.empty() && line.back() == '\r') line.pop_back();
        // A line of prose wraps as it would in the box: a row is filled, and the next takes the rest.
        if (kind == PastedSummary::Kind::Text && line.size() > width) {
            size_t cut = line.rfind(' ', width);
            if (cut == std::string::npos || cut < width / 2) {
                cut = width;
                while (cut > 0 && (static_cast<unsigned char>(line[cut]) & 0xC0) == 0x80) --cut;
            }
            rest = line.substr(line.find_first_not_of(' ', cut) == std::string::npos ? line.size() : line.find_first_not_of(' ', cut));
            line.erase(cut);
        }
        PastedRow row;
        size_t indent = 0, at = 0;
        for (; at < line.size() && (line[at] == ' ' || line[at] == '\t'); ++at) indent += line[at] == '\t' ? 4 : 1;
        const size_t length = line.size() - at;
        row.indent = std::min(0.5f, static_cast<float>(indent) / static_cast<float>(width));
        row.length = length == 0 ? 0.0f : std::clamp(static_cast<float>(length) / static_cast<float>(width), 0.04f, 1.0f - row.indent);
        if (kind == PastedSummary::Kind::Log) row.tone = error_line(line) ? 2 : warning_line(line) ? 3 : 0;
        else if (kind == PastedSummary::Kind::Code) row.tone = naming_line(line) ? 1 : 0;
        else if (kind == PastedSummary::Kind::Data) row.tone = holds(line, "\":") ? 1 : 0;
        else row.tone = starts_with_word(line, "#") ? 1 : 0;
        row.text = clipped(line.substr(at), 120);
        result.push_back(std::move(row));
    }
    return result;
}

namespace {
const std::string kPastedOpen = "<pasted-text number=\"";
const std::string kPastedClose = "\n</pasted-text>";
}

std::string with_pasted_texts(const std::string& prompt, const std::vector<PastedBlock>& texts) {
    std::string result = prompt;
    for (const int number : paste_tokens(prompt)) {
        const auto found = std::find_if(texts.begin(), texts.end(), [&](const auto& block) { return block.number == number; });
        if (found == texts.end()) continue;
        result += "\n\n" + kPastedOpen + std::to_string(number) + "\">\n" + found->text + kPastedClose;
    }
    return result;
}

std::string split_pasted_texts(const std::string& prompt, std::vector<PastedBlock>& texts) {
    texts.clear();
    const auto opening = "\n\n" + kPastedOpen;
    const auto first = prompt.find(opening);
    if (first == std::string::npos) return prompt;
    for (size_t at = first; at != std::string::npos;) {
        size_t from = at + opening.size();
        PastedBlock block;
        size_t digits = from;
        while (digits < prompt.size() && prompt[digits] >= '0' && prompt[digits] <= '9' && digits - from < 4) block.number = block.number * 10 + (prompt[digits++] - '0');
        if (digits == from || prompt.compare(digits, 3, "\">\n") != 0) return prompt;   // not one of ours: the prompt is shown as it is
        const auto body = digits + 3;
        const auto next = prompt.find(opening, body);
        // (a text that holds the closing words itself ends at the last of them before the next text)
        const auto close = prompt.rfind(kPastedClose, next == std::string::npos ? std::string::npos : next);
        if (close == std::string::npos || close < body) return texts.clear(), prompt;
        block.text = prompt.substr(body, close - body);
        texts.push_back(std::move(block));
        at = next;
    }
    return prompt.substr(0, first);
}

} // namespace stellar
