#include "insignia.hpp"

#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <random>

namespace stellar {
namespace fs = std::filesystem;

namespace {

fs::path config_file() {
    if (const char* config = std::getenv("XDG_CONFIG_HOME"); config && *config) return fs::path(config) / "stellar" / "insignia.json";
    if (const char* home = std::getenv("HOME"); home && *home) return fs::path(home) / ".config" / "stellar" / "insignia.json";
    return {};
}

std::set<std::string> read_set(const fs::path& file, const char* key) {
    std::set<std::string> result;
    std::error_code error;
    if (file.empty() || !fs::is_regular_file(file, error)) return result;
    try {
        const auto data = nlohmann::json::parse(read_file(file));
        if (data.contains(key) && data[key].is_array()) {
            for (const auto& item : data[key]) if (item.is_string() && find_insignia(item.get<std::string>())) result.insert(item.get<std::string>());
        }
    } catch (const std::exception&) {
    }
    return result;
}

void write_set(const fs::path& file, const char* key, const std::set<std::string>& values) {
    if (file.empty()) return;
    nlohmann::json data = nlohmann::json::object();
    std::error_code error;
    if (fs::is_regular_file(file, error)) {
        try { data = nlohmann::json::parse(read_file(file)); } catch (const std::exception&) { data = nlohmann::json::object(); }
    }
    data[key] = std::vector<std::string>(values.begin(), values.end());
    fs::create_directories(file.parent_path(), error);
    write_file(file, data.dump(2) + "\n");
}

std::string frontmatter_value(const std::string& text, const std::string& key) {
    if (text.rfind("---", 0) != 0) return {};
    const auto end = text.find("\n---", 3);
    std::string head = text.substr(0, end == std::string::npos ? std::string::npos : end);
    size_t at = 0;
    while ((at = head.find("\n" + key + ":", at)) != std::string::npos) {
        auto line_end = head.find('\n', at + 1);
        auto value = head.substr(at + key.size() + 2, line_end == std::string::npos ? std::string::npos : line_end - at - key.size() - 2);
        while (!value.empty() && (value.front() == ' ' || value.front() == '"' || value.front() == '\'')) value.erase(value.begin());
        while (!value.empty() && (value.back() == ' ' || value.back() == '"' || value.back() == '\'' || value.back() == '\r')) value.pop_back();
        if (value == ">" || value == "|" || value == ">-" || value == "|-") {
            // a folded value: the indented lines under it
            std::string folded;
            size_t next = line_end;
            while (next != std::string::npos && next + 1 < head.size() && (head[next + 1] == ' ' || head[next + 1] == '\t')) {
                const auto stop = head.find('\n', next + 1);
                auto piece = head.substr(next + 1, stop == std::string::npos ? std::string::npos : stop - next - 1);
                piece.erase(0, piece.find_first_not_of(" \t"));
                folded += (folded.empty() ? "" : " ") + piece;
                next = stop;
            }
            return folded;
        }
        return value;
    }
    return {};
}

InsigniaSkill read_skill(const Insignia& insignia, const fs::path& file) {
    InsigniaSkill skill;
    skill.insignia = insignia.id;
    skill.file = file;
    std::string text;
    try { text = read_file(file); } catch (const std::exception&) {}
    skill.name = frontmatter_value(text, "name");
    if (skill.name.empty()) skill.name = file.parent_path().filename().string();
    skill.description = frontmatter_value(text, "description");
    if (skill.description.size() > 160) skill.description = skill.description.substr(0, 157) + "…";
    skill.entry = insignia.entries.empty() || std::find(insignia.entries.begin(), insignia.entries.end(), skill.name) != insignia.entries.end() ||
        std::find(insignia.entries.begin(), insignia.entries.end(), file.parent_path().filename().string()) != insignia.entries.end();
    return skill;
}

std::vector<InsigniaSkill> skills_in(const Insignia& insignia, const fs::path& folder, bool pack) {
    std::vector<InsigniaSkill> result;
    std::error_code error;
    if (!pack) {
        if (fs::is_regular_file(folder / "SKILL.md", error)) result.push_back(read_skill(insignia, folder / "SKILL.md"));
        return result;
    }
    for (const auto& entry : fs::directory_iterator(folder, error)) {
        if (entry.is_directory(error) && fs::is_regular_file(entry.path() / "SKILL.md", error)) result.push_back(read_skill(insignia, entry.path() / "SKILL.md"));
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    return result;
}

std::string quoted(const std::string& text) {
    std::string result = "'";
    for (const char c : text) result += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return result + "'";
}

} // namespace

const std::vector<Insignia>& insignia_catalog() {
    static const std::vector<Insignia> catalog = {
        {"impeccable", "Impeccable", "#E8C36A",
         "Design craft for interfaces: shape, critique, audit, polish and animate, held to a quality floor.",
         "Apache-2.0", "Paul Bakaus", "https://github.com/pbakaus/impeccable.git", "e27f603ee6259fd7a7bc1429b9006a1bb3f16bca",
         ".agents/skills/impeccable", false, {"impeccable"}, {"impeccable"}, "2 MB"},
        {"taste", "Taste", "#7FD1C2",
         "The anti-slop frontend: one system, real imagery, plain copy, checked in a real browser before it ships.",
         "MIT", "Leonxlnx", "https://github.com/Leonxlnx/taste-skill.git", "bada7b70eb0c0f0d59ebfeac5c3022d54646b0eb",
         "skills/taste-skill", false, {}, {"design-taste-frontend", "taste-skill"}, "120 MB, with its images"},
        {"hyperframes", "HyperFrames", "#F09A7E",
         "Video from HTML: launch films, explainers, title cards and captions, rendered to a file.",
         "Apache-2.0", "HeyGen", "https://github.com/heygen-com/hyperframes.git", "53de54da1687be447312fdbf0efaf11ea837fdc8",
         "skills/hyperframes", false, {"hyperframes"}, {"hyperframes"}, "1 MB"},
        {"pstack", "pstack", "#B49CF0",
         "Poteto's rigorous engineering: /poteto-mode picks a playbook (bug fix, perf, feature, refactor…) and runs the pack's skills as each step needs them.",
         "MIT", "Lauren Tan (poteto)", "https://github.com/cursor/plugins.git", "afb86ec1a63782b2fbf7c7baa77753f5b232135d",
         "harness/pstack/claude-code/skills", true, {"poteto-mode", "poteto-help"}, {}, "5 MB, 60 skills"},
    };
    return catalog;
}

const Insignia* find_insignia(const std::string& id) {
    for (const auto& insignia : insignia_catalog()) if (insignia.id == id) return &insignia;
    return nullptr;
}

fs::path insignia_root() {
    if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data) return fs::path(data) / "stellar" / "insignia";
    if (const char* home = std::getenv("HOME"); home && *home) return fs::path(home) / ".local" / "share" / "stellar" / "insignia";
    return {};
}

std::set<std::string> insignia_on() { return read_set(config_file(), "on"); }
void set_insignia_on(const std::set<std::string>& on) { write_set(config_file(), "on", on); }
std::set<std::string> insignia_off_in(const fs::path& workspace) { return read_set(workspace / ".stellar" / "insignia.json", "off"); }
void set_insignia_off_in(const fs::path& workspace, const std::set<std::string>& off) { write_set(workspace / ".stellar" / "insignia.json", "off", off); }

std::vector<InsigniaSkill> insignia_skills_of(const Insignia& insignia) {
    if (const auto root = insignia_root(); !root.empty()) {
        auto fetched = skills_in(insignia, root / insignia.id, insignia.pack);
        if (!fetched.empty()) return fetched;
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        for (const auto& name : insignia.local_names) {
            for (const auto* folder : {".claude/skills", ".agents/skills"}) {
                auto found = skills_in(insignia, fs::path(home) / folder / name, false);
                if (!found.empty()) return found;
            }
        }
    }
    return {};
}

std::string insignia_source(const Insignia& insignia) {
    if (const auto root = insignia_root(); !root.empty() && !skills_in(insignia, root / insignia.id, insignia.pack).empty()) return "fetched";
    return insignia_skills_of(insignia).empty() ? "" : "yours";
}

std::vector<InsigniaSkill> active_insignia_skills(const fs::path& workspace) {
    const auto on = insignia_on();
    const auto off = insignia_off_in(workspace);
    std::vector<InsigniaSkill> result;
    for (const auto& insignia : insignia_catalog()) {
        if (!on.count(insignia.id) || off.count(insignia.id)) continue;
        for (auto& skill : insignia_skills_of(insignia)) result.push_back(std::move(skill));
    }
    return result;
}

std::string fetch_insignia(const Insignia& insignia) {
    const auto root = insignia_root();
    if (root.empty()) return "No place to keep it: neither XDG_DATA_HOME nor HOME is set";
    std::error_code error;
    fs::create_directories(root, error);
    std::random_device random;
    const auto work = root / (".fetch-" + insignia.id + "-" + std::to_string(random()));
    fs::remove_all(work, error);
    fs::create_directories(work, error);
    const auto git = "git -C " + quoted(work.string()) + " ";
    // Only the insignia's folder, at its commit: a sparse, shallow fetch of that one commit.
    const std::string command = git + "init -q && " + git + "remote add origin " + quoted(insignia.repository) + " && " +
        git + "sparse-checkout set --no-cone " + quoted("/" + insignia.folder + "/") + " && " +
        git + "-c protocol.version=2 fetch -q --depth 1 --filter=blob:none origin " + quoted(insignia.commit) + " && " +
        git + "-c advice.detachedHead=false checkout -q FETCH_HEAD 2>&1";
    const int status = std::system((command + " > " + quoted((work / ".log").string()) + " 2>&1").c_str());
    std::string log;
    try { log = read_file(work / ".log"); } catch (const std::exception&) {}
    const auto source = work / insignia.folder;
    if (status != 0 || !fs::is_directory(source, error)) {
        fs::remove_all(work, error);
        auto reason = log.substr(0, log.find('\n'));
        return reason.empty() ? "git could not fetch it (no network, or git is missing)" : reason;
    }
    const auto destination = root / insignia.id;
    fs::remove_all(destination, error);
    fs::rename(source, destination, error);
    if (error) {
        error.clear();
        fs::copy(source, destination, fs::copy_options::recursive, error);
    }
    fs::remove_all(work, error);
    if (error) return "It could not be put in place: " + error.message();
    write_file(destination / ".insignia", insignia.repository + "@" + insignia.commit + "\n" + insignia.licence + "\n");
    return {};
}

std::string insignia_guide(const std::vector<InsigniaSkill>& skills) {
    std::string text;
    std::map<std::string, std::vector<const InsigniaSkill*>> by;
    for (const auto& skill : skills) by[skill.insignia].push_back(&skill);
    for (const auto& insignia : insignia_catalog()) {
        const auto found = by.find(insignia.id);
        if (found == by.end()) continue;
        for (const auto* skill : found->second) {
            if (!skill->entry) continue;
            text += "- " + skill->name + " (" + insignia.name + "): " + skill->description + " Its instructions: " + skill->file.string() + "\n";
        }
        if (insignia.pack && !found->second.empty()) text += "  (" + insignia.name + "'s other skills are folders beside it, in " + found->second.front()->file.parent_path().parent_path().string() + ")\n";
    }
    if (text.empty()) return {};
    return "\nSTELLAR INSIGNIA (skills the user has switched on; read a skill's file and follow it when the task calls for it, or when the user names it):\n" + text;
}

} // namespace stellar
