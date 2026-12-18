#pragma once

// Stellar insignia: skills that come with Stellar, each worn as a patch. Stellar carries their
// catalogue (name, patch, where each is kept, pinned to one commit, and its licence), not the skills:
// switched on, an insignia uses the copy already on this machine when there is one, or is fetched
// once from its repository into Stellar's data folder. Switched on for every workspace in
// ~/.config/stellar/insignia.json; a workspace may switch one off for itself in .stellar/insignia.json.
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace stellar {

struct Insignia {
    std::string id;            // its patch: ui/icons/insignia-<id>.png
    std::string name;
    std::string colour;        // the patch's thread, #RRGGBB
    std::string description;
    std::string licence;
    std::string author;
    std::string repository;    // a git address
    std::string commit;        // pinned
    std::string folder;        // in the repository: one skill's folder, or a folder of skills
    bool pack = false;         // `folder` holds many skills
    std::vector<std::string> entries;     // the skills offered in the / menu (a pack's way in)
    std::vector<std::string> local_names; // what the skill is called when the user already has it
    std::string size;          // what fetching it costs, roughly
};

const std::vector<Insignia>& insignia_catalog();
const Insignia* find_insignia(const std::string& id);

struct InsigniaSkill {
    std::string insignia;      // its insignia's id
    std::string name;
    std::string description;
    std::filesystem::path file;  // its SKILL.md
    bool entry = false;
};

// Where fetched insignia are kept: $XDG_DATA_HOME/stellar/insignia, or ~/.local/share/stellar/insignia.
std::filesystem::path insignia_root();

std::set<std::string> insignia_on();                       // for every workspace
void set_insignia_on(const std::set<std::string>& on);
std::set<std::string> insignia_off_in(const std::filesystem::path& workspace);
void set_insignia_off_in(const std::filesystem::path& workspace, const std::set<std::string>& off);

// The skills of one insignia as found now: fetched, or else the user's own copy. Empty when neither.
std::vector<InsigniaSkill> insignia_skills_of(const Insignia& insignia);
// Where they were found: "fetched", "yours" (already on this machine) or "" (not yet).
std::string insignia_source(const Insignia& insignia);
// Every skill of the insignia switched on for `workspace`.
std::vector<InsigniaSkill> active_insignia_skills(const std::filesystem::path& workspace);

// Fetches one insignia at its pinned commit (git, only its folder). Blocks; "" on success, else why not.
std::string fetch_insignia(const Insignia& insignia);

// The block an agent's task carries: which insignia it may wear, and where each is written.
std::string insignia_guide(const std::vector<InsigniaSkill>& skills);

} // namespace stellar
