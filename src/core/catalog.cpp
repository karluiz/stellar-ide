#include "catalog.hpp"

#include "workspace.hpp"

#include <algorithm>
#include <sstream>
#include <stdexcept>

namespace stellar {

namespace fs = std::filesystem;

namespace {

const char* const block_open = "<!-- stellar:skills -->";
const char* const block_close = "<!-- /stellar:skills -->";

std::string trimmed(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

// Splits a Markdown file into its frontmatter lines and the rest. No frontmatter: all body.
void split_frontmatter(const std::string& text, std::vector<std::string>& header, std::string& body) {
    header.clear();
    std::istringstream input(text);
    std::string line;
    if (!std::getline(input, line) || trimmed(line) != "---") {
        body = text;
        return;
    }
    bool closed = false;
    while (std::getline(input, line)) {
        if (trimmed(line) == "---") {
            closed = true;
            break;
        }
        header.push_back(line);
    }
    if (!closed) {
        header.clear();
        body = text;
        return;
    }
    body.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

// A value may be written on the key's line, in quotes, or as a YAML block (`key: >-` followed by
// indented lines); a block is returned as one line of text.
std::string header_value(const std::vector<std::string>& header, const std::string& key) {
    for (size_t index = 0; index < header.size(); ++index) {
        const auto& line = header[index];
        const auto colon = line.find(':');
        if (colon == std::string::npos || line.empty() || line[0] == ' ' || line[0] == '\t' || trimmed(line.substr(0, colon)) != key) continue;
        auto value = trimmed(line.substr(colon + 1));
        if (value.empty() || value[0] == '>' || value[0] == '|') {
            if (!value.empty() && value.size() > 2) return value;   // text that merely starts with > or |
            value.clear();
            for (size_t next = index + 1; next < header.size(); ++next) {
                const auto& more = header[next];
                if (!more.empty() && more[0] != ' ' && more[0] != '\t') break;
                const auto text = trimmed(more);
                if (!text.empty()) value += (value.empty() ? "" : " ") + text;
            }
            return value;
        }
        if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front()) value = value.substr(1, value.size() - 2);
        return value;
    }
    return {};
}

std::vector<std::string> comma_list(const std::string& text) {
    std::vector<std::string> result;
    std::istringstream input(text);
    std::string item;
    while (std::getline(input, item, ',')) {
        item = trimmed(item);
        if (!item.empty()) result.push_back(item);
    }
    return result;
}

// A catalog file as it should land in a workspace. `skills` is the catalog's own key (the skills are
// installed beside the agent); `category` stays, since it gives the agent its sign in Stellar's lists.
CatalogItem read_item(const fs::path& path, const std::string& fallback_name) {
    CatalogItem item;
    std::vector<std::string> header;
    std::string body;
    split_frontmatter(read_file(path), header, body);
    item.name = header_value(header, "name");
    if (item.name.empty()) item.name = fallback_name;
    item.description = header_value(header, "description");
    item.category = header_value(header, "category");
    item.skills = comma_list(header_value(header, "skills"));
    item.content = "---\n";
    for (const auto& line : header) {
        const auto key = trimmed(line.substr(0, line.find(':')));
        if (key != "skills") item.content += line + "\n";
    }
    item.content += "---\n" + body;
    return item;
}

bool safe_name(const std::string& name) {
    return !name.empty() && name != "." && name != ".." && name.find_first_of("/\\") == std::string::npos;
}

} // namespace

Catalog::Catalog(const fs::path& directory) : directory_(directory) {
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(directory / "agents", error)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".md") continue;
        try {
            agents_.push_back(read_item(entry.path(), entry.path().stem().string()));
        } catch (const std::exception&) {
            // An unreadable template is left out; the rest of the catalog still loads.
        }
    }
    for (const auto& entry : fs::directory_iterator(directory / "skills", error)) {
        const auto file = entry.path() / "SKILL.md";
        if (!entry.is_directory() || !fs::exists(file)) continue;
        try {
            skills_.push_back(read_item(file, entry.path().filename().string()));
        } catch (const std::exception&) {
        }
    }
    const auto by_category = [](const CatalogItem& a, const CatalogItem& b) {
        return a.category != b.category ? a.category < b.category : a.name < b.name;
    };
    std::sort(agents_.begin(), agents_.end(), by_category);
    std::sort(skills_.begin(), skills_.end(), by_category);
}

const CatalogItem* Catalog::skill(const std::string& name) const {
    const auto found = std::find_if(skills_.begin(), skills_.end(), [&](const auto& item) { return item.name == name; });
    return found == skills_.end() ? nullptr : &*found;
}

fs::path workspace_skills_root(const fs::path& workspace) { return workspace / ".stellar" / "skills"; }

namespace {
// As an agent's file names it, from the workspace.
std::string skill_place(const WorkspaceSkill& skill) {
    const auto folder = skill.path.parent_path().parent_path().parent_path().filename();
    return (folder == ".agents" ? ".agents/skills/" : ".stellar/skills/") + skill.name + "/SKILL.md";
}
} // namespace

std::vector<WorkspaceSkill> workspace_skills(const fs::path& workspace) {
    std::vector<WorkspaceSkill> result;
    std::error_code error;
    for (const auto& folder : {workspace_skills_root(workspace), workspace / ".agents" / "skills"})
    for (const auto& entry : fs::directory_iterator(folder, error)) {
        const auto file = entry.path() / "SKILL.md";
        if (!entry.is_directory() || !fs::exists(file)) continue;
        // (Stellar's own comes first)
        if (std::any_of(result.begin(), result.end(), [&](const auto& known) { return known.name == entry.path().filename().string(); })) continue;
        WorkspaceSkill skill;
        skill.name = entry.path().filename().string();
        skill.path = file;
        try {
            std::vector<std::string> header;
            std::string body;
            split_frontmatter(read_file(file), header, body);
            skill.description = header_value(header, "description");
        } catch (const std::exception&) {
        }
        result.push_back(std::move(skill));
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    return result;
}

bool install_skill(const fs::path& workspace, const CatalogItem& skill) {
    if (!safe_name(skill.name)) throw std::runtime_error("Skill name is not a valid folder name");
    const auto file = workspace_skills_root(workspace) / skill.name / "SKILL.md";
    if (fs::exists(file) || fs::exists(workspace / ".agents" / "skills" / skill.name / "SKILL.md")) return false;
    write_file(file, skill.content);
    return true;
}

void remove_skill(const fs::path& workspace, const std::string& name) {
    if (!safe_name(name)) throw std::runtime_error("Skill name is not a valid folder name");
    const auto folder = workspace_skills_root(workspace) / name;
    if (!fs::exists(folder / "SKILL.md")) {
        if (fs::exists(workspace / ".agents" / "skills" / name / "SKILL.md")) throw std::runtime_error("That skill is in .agents/skills, which other tools share · remove it there");
        throw std::runtime_error("That skill is not in this workspace");
    }
    fs::remove_all(folder);
}

std::vector<std::string> attached_skills(const std::string& agent_markdown) {
    std::vector<std::string> result;
    const auto open = agent_markdown.find(block_open);
    if (open == std::string::npos) return result;
    const auto close = agent_markdown.find(block_close, open);
    std::istringstream input(agent_markdown.substr(open, close == std::string::npos ? std::string::npos : close - open));
    const std::string suffix = "/SKILL.md`";
    std::string line;
    while (std::getline(input, line)) {
        const std::string prefix = line.rfind("- `.agents/skills/", 0) == 0 ? "- `.agents/skills/" : "- `.stellar/skills/";
        if (line.rfind(prefix, 0) != 0) continue;
        const auto end = line.find(suffix, prefix.size());
        if (end == std::string::npos) continue;
        const auto name = line.substr(prefix.size(), end - prefix.size());
        if (safe_name(name) && std::find(result.begin(), result.end(), name) == result.end()) result.push_back(name);
    }
    return result;
}

std::string with_attached_skills(const std::string& agent_markdown, const std::vector<WorkspaceSkill>& skills) {
    std::string text = agent_markdown;
    if (const auto open = text.find(block_open); open != std::string::npos) {
        auto close = text.find(block_close, open);
        close = close == std::string::npos ? text.size() : close + std::string(block_close).size();
        text.erase(open, close - open);
    }
    while (!text.empty() && (text.back() == '\n' || text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.pop_back();
    text += "\n";
    if (skills.empty()) return text;
    text += std::string("\n") + block_open + "\n## Skills\n\nBefore you start, read each of these skill files and follow them:\n\n";
    for (const auto& skill : skills) {
        text += "- `" + skill_place(skill) + "`" + (skill.description.empty() ? "" : ": " + skill.description) + "\n";
    }
    text += std::string(block_close) + "\n";
    return text;
}

std::string renamed_agent(const std::string& agent_markdown, const std::string& name) {
    std::vector<std::string> header;
    std::string body;
    split_frontmatter(agent_markdown, header, body);
    std::string result = "---\nname: " + name + "\n";
    for (const auto& line : header) {
        if (trimmed(line.substr(0, line.find(':'))) != "name") result += line + "\n";
    }
    return result + "---\n" + body;
}

} // namespace stellar
