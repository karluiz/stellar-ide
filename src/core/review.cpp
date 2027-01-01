#include "review.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <set>
#include <stdexcept>
#include <sys/wait.h>

namespace stellar {
namespace {

namespace fs = std::filesystem;

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string trimmed(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    return first == std::string::npos ? std::string() : text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

std::string quoted(const std::string& value) {
    std::string result = "'";
    for (const char c : value) {
        if (c == '\'') result += "'\\''";
        else result.push_back(c);
    }
    return result + "'";
}

struct Said {
    int status = -1;
    std::string output;
};

// Git asks nothing here: there is no terminal to answer in.
Said git(const fs::path& root, const std::string& arguments, bool errors) {
    Said said;
    FILE* pipe = popen(("GIT_TERMINAL_PROMPT=0 git -C " + quoted(root.string()) + " " + arguments + (errors ? " 2>&1" : " 2>/dev/null") + " </dev/null").c_str(), "r");
    if (!pipe) return said;
    std::array<char, 4096> buffer{};
    while (const size_t read = std::fread(buffer.data(), 1, buffer.size(), pipe)) said.output.append(buffer.data(), read);
    const int status = pclose(pipe);
    said.status = status != -1 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return said;
}

std::string list_of(const std::vector<std::string>& paths) {
    std::string list;
    for (const auto& path : paths) list += " " + quoted(path);
    return list;
}

bool word(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-'; }

// Where a text names a file, as a whole name ("app.cpp" is not in "my_app.cpp").
size_t named(const std::string& text, const std::string& name) {
    for (size_t at = text.find(name); at != std::string::npos; at = text.find(name, at + 1)) {
        const size_t end = at + name.size();
        if ((at == 0 || (!word(text[at - 1]) && text[at - 1] != '.')) && (end >= text.size() || !word(text[end]))) return at;
    }
    return std::string::npos;
}

// A line of Markdown as words: no bullets, bold, code marks, and links by their text.
std::string plain(const std::string& line) {
    std::string out;
    size_t i = line.find_first_not_of(" \t");
    if (i == std::string::npos) return {};
    while (i < line.size() && (line[i] == '#' || line[i] == '>' || ((line[i] == '-' || line[i] == '*' || line[i] == '+') && i + 1 < line.size() && line[i + 1] == ' '))) {
        ++i;
        while (i < line.size() && line[i] == ' ') ++i;
    }
    for (; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '`' || (c == '*' && i + 1 < line.size() && line[i + 1] == '*') || (c == '*' && i > 0 && line[i - 1] == '*')) continue;
        if (c == '[') {
            const auto close = line.find("](", i);
            const auto end = close == std::string::npos ? close : line.find(')', close);
            if (end != std::string::npos) {
                for (size_t k = i + 1; k < close; ++k) if (line[k] != '`') out += line[k];
                i = end;
                continue;
            }
        }
        out += c;
    }
    return trimmed(out);
}

} // namespace

// The group of a path, whatever happened to its file.
ReviewGroup group_of_path(const std::string& where);

ReviewGroup review_group(const CheckpointChange& change) {
    if (change.kind == CheckpointChangeKind::Deleted) return ReviewGroup::Deleted;
    return group_of_path(change.path);
}

bool path_is_picture(const std::string& where) {
    static const std::set<std::string> pictures = {".png", ".jpg", ".jpeg", ".gif", ".webp", ".ico", ".bmp", ".avif", ".heic", ".tiff", ".mp3", ".wav", ".ogg", ".flac",
        ".mp4", ".mov", ".webm", ".mkv", ".ttf", ".otf", ".woff", ".woff2", ".zip", ".gz", ".tar", ".7z", ".pdf"};
    return pictures.count(fs::path(lower(where)).extension().string()) != 0;
}

bool path_needs_proof(const std::string& path) {
    return group_of_path(path) != ReviewGroup::Documents;
}

bool review_needs_proof(const std::vector<CheckpointChange>& changes) {
    for (const auto& change : changes) if (group_of_path(change.path) != ReviewGroup::Documents) return true;
    return false;
}

ReviewGroup group_of_path(const std::string& where) {
    const fs::path path(lower(where));
    const auto name = path.filename().string(), stem = path.stem().string(), extension = path.extension().string();
    static const std::set<std::string> documents = {".md", ".markdown", ".mdx", ".txt", ".log", ".rst", ".adoc", ".pdf", ".png", ".jpg", ".jpeg", ".gif", ".webp", ".svg", ".ico", ".bmp"};
    static const std::set<std::string> settings = {"", ".json", ".yaml", ".yml", ".toml", ".ini", ".cfg", ".conf", ".lock", ".env", ".xml", ".csv", ".cmake", ".properties"};
    if (name == "cmakelists.txt") return ReviewGroup::Settings;
    const auto begins = [&](const char* with) { return stem.rfind(with, 0) == 0; };
    const auto ends = [&](const std::string& with) { return stem.size() >= with.size() && stem.compare(stem.size() - with.size(), with.size(), with) == 0; };
    if (!documents.count(extension)) {
        bool tests = begins("test_") || ends("_test") || ends("_tests") || ends(".test") || ends(".spec") || ends("_spec");
        for (const auto& part : path.parent_path()) tests = tests || part == "test" || part == "tests" || part == "__tests__" || part == "spec";
        if (tests) return ReviewGroup::Tests;
    }
    if (documents.count(extension)) return ReviewGroup::Documents;
    if (settings.count(extension)) return ReviewGroup::Settings;
    return ReviewGroup::Code;
}

const char* review_group_name(ReviewGroup group) {
    switch (group) {
    case ReviewGroup::Code: return "Code";
    case ReviewGroup::Tests: return "Tests";
    case ReviewGroup::Settings: return "Settings";
    case ReviewGroup::Documents: return "Documents";
    case ReviewGroup::Deleted: return "Deleted";
    }
    return "";
}

std::vector<CheckpointChange> review_order(std::vector<CheckpointChange> changes) {
    std::stable_sort(changes.begin(), changes.end(), [](const auto& a, const auto& b) {
        const auto first = review_group(a), second = review_group(b);
        return first != second ? first < second : a.path < b.path;
    });
    return changes;
}

std::string review_reason(const std::string& answer, const std::string& path) {
    const auto name = fs::path(path).filename().string();
    if (name.empty()) return {};
    bool fenced = false;
    for (size_t from = 0; from < answer.size();) {
        const auto end = std::min(answer.find('\n', from), answer.size());
        const auto line = answer.substr(from, end - from);
        from = end + 1;
        if (trimmed(line).rfind("```", 0) == 0) { fenced = !fenced; continue; }
        if (fenced) continue;
        const auto words = plain(line);
        const auto at = named(words, name);
        if (at == std::string::npos) continue;
        // Its sentence, in a line with several.
        size_t start = 0, stop = words.size();
        for (size_t i = 0; i + 1 < words.size(); ++i) {
            if ((words[i] != '.' && words[i] != '!' && words[i] != '?') || words[i + 1] != ' ') continue;
            if (i < at) start = i + 2;
            else if (i >= at + name.size()) { stop = i + 1; break; }
        }
        auto said = trimmed(words.substr(start, stop - start));
        // "src/app.cpp: waits longer" says it without its name, which the page already shows.
        const auto here = named(said, name);
        const auto before = said.substr(0, here);
        if (before.find(' ') == std::string::npos) {
            size_t after = here + name.size();
            while (after < said.size() && (said[after] == ' ' || said[after] == ':' || said[after] == '-')) ++after;
            if (said.compare(after, 3, "\xE2\x80\x94") == 0 || said.compare(after, 3, "\xE2\x80\x93") == 0) after += 3;
            const bool marked = said.find_first_of(":-", here + name.size()) < after || said.compare(std::min(said.size(), here + name.size() + 1), 2, "\xE2\x80") == 0;
            if (marked) said = trimmed(said.substr(std::min(after, said.size())));
        }
        if (said.size() < name.size() + 8 && named(said, name) != std::string::npos) continue;   // only the name
        if (std::count(said.begin(), said.end(), ' ') >= 2) return said;
    }
    return {};
}

std::vector<std::string> uncommitted(const fs::path& root, const std::vector<std::string>& paths) {
    std::vector<std::string> found;
    if (paths.empty()) return found;
    // (paths come back from the top of the repository, which may be above the workspace)
    const auto prefix = git(root, "rev-parse --show-prefix", false);
    if (prefix.status != 0) return found;
    const auto under = trimmed(prefix.output);
    const auto said = git(root, "status --porcelain=v1 -z --no-renames --untracked-files=all --" + list_of(paths), false);
    if (said.status != 0) return found;
    for (size_t at = 0; at + 3 < said.output.size();) {
        const auto end = std::min(said.output.find('\0', at), said.output.size());
        auto path = said.output.substr(at + 3, end - at - 3);
        if (path.rfind(under, 0) == 0) path = path.substr(under.size());
        if (std::find(paths.begin(), paths.end(), path) != paths.end()) found.push_back(path);
        at = end + 1;
    }
    return found;
}

std::string commit_paths(const fs::path& root, const std::vector<std::string>& paths, const std::string& message) {
    if (paths.empty()) throw std::runtime_error("There is nothing to commit");
    const auto list = list_of(paths);
    // A new file has to be known to Git before it can be named in a commit.
    if (const auto added = git(root, "add -A --" + list, true); added.status != 0) throw std::runtime_error("Git could not take the files: " + trimmed(added.output));
    const auto made = git(root, "commit -q -m " + quoted(message) + " --only --" + list, true);
    if (made.status != 0) throw std::runtime_error("Git did not commit: " + (trimmed(made.output).empty() ? std::string("it gave no reason") : trimmed(made.output)));
    return trimmed(git(root, "rev-parse --short HEAD", false).output);
}

std::string time_ago(std::int64_t when) {
    const auto seconds = std::max<std::int64_t>(0, std::time(nullptr) - when);
    if (seconds < 90) return "just now";
    if (seconds < 5400) return std::to_string((seconds + 30) / 60) + " min ago";
    if (seconds < 129600) return std::to_string((seconds + 1800) / 3600) + " h ago";
    return std::to_string((seconds + 43200) / 86400) + " days ago";
}

} // namespace stellar
