#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

// One entry of the curated catalog shipped with Stellar (ui/catalog): an agent template or a skill.
struct CatalogItem {
    std::string name;
    std::string description;
    std::string category;
    // The Markdown to write into a workspace: catalog-only frontmatter keys are already removed.
    std::string content;
    // Agent templates only: the catalog skills the agent is meant to work with.
    std::vector<std::string> skills;
};

// A Stellar skill is a folder with a SKILL.md, kept in the workspace at .stellar/skills/<name>/. Those
// another tool put in .agents/skills/ can be used too; they are never changed there.
struct WorkspaceSkill {
    std::string name;
    std::string description;
    std::filesystem::path path;
};

class Catalog {
public:
    // Reads <directory>/agents/*.md and <directory>/skills/*/SKILL.md. A missing directory gives an empty catalog.
    explicit Catalog(const std::filesystem::path& directory);

    const std::vector<CatalogItem>& agents() const { return agents_; }
    const std::vector<CatalogItem>& skills() const { return skills_; }
    const CatalogItem* skill(const std::string& name) const;
    const std::filesystem::path& directory() const { return directory_; }

private:
    std::filesystem::path directory_;
    std::vector<CatalogItem> agents_;
    std::vector<CatalogItem> skills_;
};

std::filesystem::path workspace_skills_root(const std::filesystem::path& workspace);
// Skills present in the workspace, by name.
std::vector<WorkspaceSkill> workspace_skills(const std::filesystem::path& workspace);
// Writes the skill into the workspace. An existing skill of that name is kept as it is, since the
// user may have edited it. Returns true when it wrote the file.
bool install_skill(const std::filesystem::path& workspace, const CatalogItem& skill);
// Removes the skill's folder. Only a direct child of the workspace skills folder can be removed.
void remove_skill(const std::filesystem::path& workspace, const std::string& name);

// Skills are attached to an agent by a block Stellar manages at the end of the agent's Markdown.
// It is plain instructions ("read and follow these files"), so every harness honours it.
std::vector<std::string> attached_skills(const std::string& agent_markdown);
// The agent Markdown with its block replaced by one for these skills, or removed when there are none.
std::string with_attached_skills(const std::string& agent_markdown, const std::vector<WorkspaceSkill>& skills);
// A catalog agent's Markdown under another name (a second copy of the same template).
std::string renamed_agent(const std::string& agent_markdown, const std::string& name);

} // namespace stellar
