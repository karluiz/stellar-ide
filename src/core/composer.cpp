#include "composer.hpp"

#include "checkpoints.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>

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

} // namespace stellar
