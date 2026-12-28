#include "missions.hpp"
#include "folders.hpp"

#include "workspace.hpp"

#include <nlohmann/json.hpp>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cctype>
#include <array>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <stdexcept>
#include <sys/wait.h>

namespace stellar {
namespace {

namespace fs = std::filesystem;

struct CommandResult {
    int status = -1;
    std::string output;
};

std::string shell_quote(const std::string& value) {
    std::string result = "'";
    for (const char c : value) {
        if (c == '\'') result += "'\\''";
        else result.push_back(c);
    }
    return result + "'";
}

std::string trimmed(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

CommandResult run(const std::string& command) {
    CommandResult result;
    FILE* pipe = popen((command + " 2>&1").c_str(), "r");
    if (!pipe) throw std::runtime_error("Could not start Git");
    std::array<char, 4096> buffer{};
    while (std::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe)) result.output += buffer.data();
    const int status = pclose(pipe);
    result.status = status == -1 ? -1 : WIFEXITED(status) ? WEXITSTATUS(status) : 128;
    return result;
}

void require_success(const CommandResult& result, const std::string& action) {
    if (result.status != 0) throw std::runtime_error(action + ": " + trimmed(result.output));
}

bool contained(const fs::path& root, const fs::path& candidate) {
    return candidate == root || std::mismatch(root.begin(), root.end(), candidate.begin()).first == root.end();
}

std::string valid_id(const std::string& id) {
    if (id.empty() || id == "." || id == ".." || id.find_first_of("/\\") != std::string::npos) {
        throw std::runtime_error("Invalid task identifier");
    }
    return id;
}

void copy_shared(const fs::path& source, const fs::path& destination) {
    if (!fs::exists(source)) return;
    fs::create_directories(destination.parent_path());
    fs::copy(source, destination, fs::copy_options::recursive | fs::copy_options::overwrite_existing);
}

bool binary_file(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    std::array<char, 4096> buffer{};
    input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    return std::find(buffer.begin(), buffer.begin() + input.gcount(), '\0') != buffer.begin() + input.gcount();
}

std::string git_in(const fs::path& folder) { return "git -C " + shell_quote(folder.string()) + " "; }

std::string first_line(const std::string& text) {
    const auto clean = trimmed(text);
    return clean.substr(0, clean.find('\n'));
}

// Where a branch is checked out among the repository's worktrees; empty when nowhere.
fs::path checkout_of(const fs::path& repo, const std::string& branch) {
    const auto listed = run(git_in(repo) + "worktree list --porcelain");
    if (listed.status != 0) return {};
    fs::path current;
    size_t begin = 0;
    while (begin < listed.output.size()) {
        auto end = listed.output.find('\n', begin);
        if (end == std::string::npos) end = listed.output.size();
        const auto line = listed.output.substr(begin, end - begin);
        if (line.rfind("worktree ", 0) == 0) current = fs::path(line.substr(9));
        else if (line == "branch refs/heads/" + branch) return current;
        begin = end + 1;
    }
    return {};
}

void exclude_stellar(const fs::path& root) {
    if (!fs::is_directory(root / ".git")) return;
    const auto exclude = root / ".git" / "info" / "exclude";
    const auto current = fs::exists(exclude) ? read_file(exclude) : "";
    if (current.find(".stellar/") == std::string::npos) {
        write_file(exclude, current + (current.empty() || current.back() == '\n' ? "" : "\n") + ".stellar/\n");
    }
}

} // namespace

WorktreeDefaults worktree_defaults(const fs::path& workspace) {
    WorktreeDefaults defaults;
    const auto path = workspace / ".stellar" / "wt.yaml";
    std::error_code error;
    if (!fs::is_regular_file(path, error)) return defaults;
    try {
        const auto root = YAML::Load(read_file(path));
        if (root.IsNull()) return defaults;
        if (!root.IsMap()) throw std::runtime_error("it must hold base, land and setup");
        if (root["base"]) defaults.base = trimmed(root["base"].as<std::string>());
        if (root["land"]) defaults.land = trimmed(root["land"].as<std::string>());
        if (root["setup"]) defaults.setup = trimmed(root["setup"].as<std::string>());
    } catch (const std::exception& problem) {
        throw std::runtime_error(".stellar/wt.yaml cannot be read: " + std::string(problem.what()));
    }
    if (!defaults.land.empty() && defaults.land != "apply" && defaults.land != "commit" && defaults.land != "pr") {
        throw std::runtime_error(".stellar/wt.yaml: land is apply, commit or pr, not " + defaults.land);
    }
    return defaults;
}

std::string worktree_name(const std::string& title) {
    static const char* small[] = {"the", "a", "an", "to", "of", "in", "on", "for", "and", "it", "is", "that", "this", "with", "please"};
    std::string name, word;
    int words = 0;
    const auto take = [&] {
        if (word.empty()) return;
        const bool skip = std::any_of(std::begin(small), std::end(small), [&](const char* one) { return word == one; });
        if (!skip && words < 4 && name.size() + word.size() < 40) {
            name += (name.empty() ? "" : "-") + word;
            ++words;
        }
        word.clear();
    };
    for (const char c : title) {
        if (std::isalnum(static_cast<unsigned char>(c))) word += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        else take();
    }
    take();
    return name.empty() ? "worktree" : name;
}

void initialize_repository(const fs::path& folder) {
    const auto root = fs::absolute(folder).lexically_normal();
    const auto git = "git -C " + shell_quote(root.string()) + " ";
    if (fs::exists(root / ".git")) throw std::runtime_error("This folder is already a Git repository");
    // A repository created inside another one would be an untracked folder of the outer one.
    const auto outer = run(git + "rev-parse --show-toplevel");
    if (outer.status == 0) {
        throw std::runtime_error("This folder is inside the Git repository at " + trimmed(outer.output) +
            ". Open that folder as the workspace instead.");
    }
    try {
        require_success(run(git + "init"), "Git could not create a repository here");
        // Stellar's own records stay out of the first commit, as they stay out of every mission.
        const auto exclude = root / ".git" / "info" / "exclude";
        const auto current = fs::exists(exclude) ? read_file(exclude) : "";
        write_file(exclude, current + (current.empty() || current.back() == '\n' ? "" : "\n") + ".stellar/\n");
        require_success(run(git + "add -A"), "Git could not add the files in this folder");
        // A worktree starts from a commit, so an empty folder still gets one.
        const auto committed = run(git + "commit --allow-empty -m " + shell_quote("Initial commit"));
        if (committed.status != 0 && (committed.output.find("tell me who you are") != std::string::npos ||
                                      committed.output.find("empty ident") != std::string::npos)) {
            throw std::runtime_error("Git has no name and email for the first commit. Run "
                "git config --global user.name \"Your Name\" and git config --global user.email you@example.com, then try again.");
        }
        require_success(committed, "Git could not make the first commit");
    } catch (...) {
        // Without its first commit the repository cannot give a worktree; do not leave half of one.
        std::error_code ignored;
        fs::remove_all(root / ".git", ignored);
        throw;
    }
}

GitMissionStore::GitMissionStore(fs::path workspace)
    : root_(fs::absolute(std::move(workspace)).lexically_normal()), storage_(root_ / ".stellar" / "wt"),
      legacy_(root_ / ".stellar" / "missions") {}

const fs::path& GitMissionStore::workspace() const { return root_; }

// Where a task from before the protocol keeps its record, its checkout and its patches.
fs::path GitMissionStore::directory(const std::string& id) const {
    return legacy_ / valid_id(id);
}

fs::path GitMissionStore::record(const GitMission& mission) const {
    return mission.legacy ? directory(mission.id) / "mission.json" : storage_ / (valid_id(mission.id) + ".json");
}

// A file of the store's own beside the record: the patch being applied, a scratch index.
fs::path GitMissionStore::scratch(const GitMission& mission, const std::string& name) const {
    return mission.legacy ? directory(mission.id) / name : storage_ / (valid_id(mission.id) + "." + name);
}

fs::path GitMissionStore::validate_repository(const fs::path& repository) const {
    const auto root = fs::weakly_canonical(root_);
    const auto candidate = fs::weakly_canonical(repository);
    if (!contained(root, candidate)) throw std::runtime_error("Task repository is outside the workspace");
    const auto top = run("git -C " + shell_quote(candidate.string()) + " rev-parse --show-toplevel");
    require_success(top, "Not a Git worktree");
    if (fs::weakly_canonical(trimmed(top.output)) != candidate) {
        throw std::runtime_error("Task repository must be the root of its Git worktree");
    }
    return candidate;
}

void GitMissionStore::load() {
    missions_.clear();
    std::error_code error;
    const auto canonical_root = fs::weakly_canonical(root_);
    const auto read = [&](const fs::path& manifest, bool legacy) {
        const auto data = nlohmann::json::parse(read_file(manifest));
        GitMission mission;
        mission.legacy = legacy;
        mission.id = valid_id(data.at("id").get<std::string>());
        if (record(mission) != manifest) throw std::runtime_error("Task identifier does not match its record");
        mission.title = data.at("title").get<std::string>();
        mission.repository = fs::path(data.at("repository").get<std::string>());
        mission.worktree = fs::path(data.at("worktree").get<std::string>());
        mission.branch = data.at("branch").get<std::string>();
        mission.base_head = data.at("base_head").get<std::string>();
        mission.status = data.value("status", "ready");
        mission.created_at = data.value("created_at", std::int64_t{0});
        mission.applied_at = data.value("applied_at", std::int64_t{0});
        mission.base_branch = data.value("base_branch", std::string());
        mission.origin = data.value("origin", std::string());
        mission.landed_as = data.value("landed_as", std::string());
        mission.landed_commit = data.value("landed_commit", std::string());
        mission.pull_request = data.value("pull_request", std::string());
        if (data.contains("applied_hunks")) mission.applied_hunks = data.at("applied_hunks").get<std::vector<std::string>>();
        if (!contained(canonical_root, fs::weakly_canonical(mission.repository)) ||
            !contained(fs::weakly_canonical(legacy ? legacy_ : storage_), fs::weakly_canonical(mission.worktree))) {
            throw std::runtime_error("Task manifest contains an unsafe path");
        }
        missions_.push_back(std::move(mission));
    };
    if (fs::is_directory(storage_, error)) {
        for (const auto& entry : fs::directory_iterator(storage_, error)) {
            if (entry.is_regular_file() && entry.path().extension() == ".json") read(entry.path(), false);
        }
    }
    // Tasks made before the protocol stay where they are until they are applied or discarded.
    if (fs::is_directory(legacy_, error)) {
        for (const auto& entry : fs::directory_iterator(legacy_, error)) {
            if (!entry.is_directory()) continue;
            const auto manifest = entry.path() / "mission.json";
            if (fs::is_regular_file(manifest, error)) read(manifest, true);
        }
    }
    std::stable_sort(missions_.begin(), missions_.end(), [](const auto& a, const auto& b) {
        return a.created_at > b.created_at;
    });
}

GitMission* GitMissionStore::find(const std::string& id) {
    const auto found = std::find_if(missions_.begin(), missions_.end(), [&](const auto& mission) {
        return mission.id == id;
    });
    return found == missions_.end() ? nullptr : &*found;
}

const GitMission* GitMissionStore::find(const std::string& id) const {
    const auto found = std::find_if(missions_.begin(), missions_.end(), [&](const auto& mission) {
        return mission.id == id;
    });
    return found == missions_.end() ? nullptr : &*found;
}

const std::vector<GitMission>& GitMissionStore::missions() const { return missions_; }

void GitMissionStore::save(const GitMission& mission) const {
    nlohmann::json data = {
        {"version", 2}, {"id", mission.id}, {"title", mission.title},
        {"repository", mission.repository.string()}, {"worktree", mission.worktree.string()},
        {"branch", mission.branch}, {"base_branch", mission.base_branch}, {"base_head", mission.base_head},
        {"status", mission.status}, {"origin", mission.origin},
        {"created_at", mission.created_at}, {"applied_at", mission.applied_at},
        {"applied_hunks", mission.applied_hunks}, {"landed_as", mission.landed_as},
        {"landed_commit", mission.landed_commit}, {"pull_request", mission.pull_request}
    };
    write_file(record(mission), data.dump(2) + "\n");
}

std::string GitMissionStore::current_branch(const fs::path& repository) const {
    const auto head = run(git_in(repository) + "symbolic-ref --quiet --short HEAD");
    return head.status == 0 ? trimmed(head.output) : std::string();
}

bool GitMissionStore::has_branch(const fs::path& repository, const std::string& branch) const {
    if (branch.empty() || branch[0] == '-') return false;
    for (const char* place : {"refs/heads/", "refs/remotes/origin/"}) {
        if (run(git_in(repository) + "show-ref --verify --quiet " + shell_quote(place + branch)).status == 0) return true;
    }
    return false;
}

GitMission GitMissionStore::create(const fs::path& repository, const std::string& title, const WorktreeRequest& request) {
    load();
    const auto repo = validate_repository(repository);
    if (trimmed(title).empty()) throw std::runtime_error("Describe the task first");
    const auto git = git_in(repo);

    GitMission mission;
    mission.created_at = std::time(nullptr);
    mission.title = trimmed(title);
    mission.repository = repo;
    mission.origin = request.origin;
    mission.status = "ready";
    // The base is named: the branch asked for, or the one the repository has checked out.
    mission.base_branch = trimmed(request.base).empty() ? current_branch(repo) : trimmed(request.base);
    if (!mission.base_branch.empty()) {
        if (!has_branch(repo, mission.base_branch)) throw std::runtime_error("This repository has no branch called " + mission.base_branch);
        if (run(git + "show-ref --verify --quiet " + shell_quote("refs/heads/" + mission.base_branch)).status != 0) {
            // Known only from origin: a local branch of the same name follows it, to land on.
            require_success(run(git + "branch --track " + shell_quote(mission.base_branch) + " " +
                shell_quote("origin/" + mission.base_branch)), "Could not bring " + mission.base_branch + " from origin");
        }
    }
    const auto start = mission.base_branch.empty() ? std::string("HEAD") : "refs/heads/" + mission.base_branch;
    mission.base_head = trimmed(run(git + "rev-parse --verify --quiet " + shell_quote(start + "^{commit}")).output);
    if (mission.base_head.empty()) throw std::runtime_error("Task repository has no HEAD commit");

    // One name for the folder, the record and the branch; a second of the same name gets a number.
    const auto wanted = worktree_name(mission.title);
    for (int number = 1;; ++number) {
        mission.id = number == 1 ? wanted : wanted + "-" + std::to_string(number);
        mission.branch = "stellar/" + mission.id;
        if (!fs::exists(storage_ / mission.id) && !fs::exists(record(mission)) &&
            run(git + "show-ref --verify --quiet " + shell_quote("refs/heads/" + mission.branch)).status != 0) break;
    }
    mission.worktree = storage_ / mission.id;

    fs::create_directories(storage_);
    exclude_stellar(root_);
    const auto added = run(git + "worktree add -b " + shell_quote(mission.branch) + " " +
        shell_quote(mission.worktree.string()) + " " + shell_quote(mission.base_head));
    require_success(added, "Could not create task worktree");
    try {
        copy_shared(root_ / ".agents", mission.worktree / ".agents");
        for (const char* folder : {"agents", "skills"}) copy_shared(root_ / ".stellar" / folder, mission.worktree / ".stellar" / folder);
        // The same wiki at the same place: in .stellar, or in the project when git still tracks it there.
        const auto wiki = wiki_folder(root_);
        copy_shared(wiki, mission.worktree / fs::relative(wiki, root_));
        save(mission);
    } catch (...) {
        run(git + "worktree remove --force " + shell_quote(mission.worktree.string()));
        run(git + "branch -D " + shell_quote(mission.branch));
        std::error_code ignored;
        fs::remove_all(mission.worktree, ignored);
        fs::remove(record(mission), ignored);
        throw;
    }
    missions_.insert(missions_.begin(), mission);
    return mission;
}

// Everything the worktree holds that its base does not: what the agent left in the files and
// what it committed.
std::string GitMissionStore::patch(const std::string& id) const {
    const auto* mission = find(id);
    if (!mission) throw std::runtime_error("Task not found");
    if (!fs::is_directory(mission->worktree)) throw std::runtime_error("Task worktree is missing");
    const auto git = git_in(mission->worktree);
    const auto base = shell_quote(mission->base_head);
    require_success(run(git + "add -A"), "Could not stage task diff");
    const auto added = run(git + "diff --cached --name-only --diff-filter=A " + base);
    require_success(added, "Could not inspect task artifacts");
    std::string excluded;
    size_t begin = 0;
    while (begin < added.output.size()) {
        const auto end = added.output.find('\n', begin);
        const auto relative = added.output.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
        if (!relative.empty() && binary_file(mission->worktree / relative)) {
            run(git + "reset -q -- " + shell_quote(relative));
            excluded += " " + shell_quote(":(exclude)" + relative);
        }
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    require_success(run(git + "add -A -- ." + excluded), "Could not stage task diff");
    const auto difference = run(git + "diff --cached --no-ext-diff --binary " + base +
        " -- . ':(exclude).agents' ':(exclude)wiki' ':(exclude).stellar'" + excluded);
    require_success(difference, "Could not read task diff");
    return difference.output;
}

std::string GitMissionStore::diff(const std::string& id) {
    auto output = remaining_patch(id);
    if (output.empty()) return "No unapplied changes in this task.";
    if (output.size() > 2 * 1024 * 1024) {
        output.resize(2 * 1024 * 1024);
        output += "\n… Diff truncated for display; apply still uses the complete patch.\n";
    }
    return output;
}

std::vector<DiffFile> GitMissionStore::hunks(const std::string& id) {
    const auto* mission = find(id);
    if (!mission) throw std::runtime_error("Task not found");
    auto files = parse_unified_diff(patch(id));
    for (auto& file : files) {
        file.hunks.erase(std::remove_if(file.hunks.begin(), file.hunks.end(), [&](const auto& hunk) {
            return std::find(mission->applied_hunks.begin(), mission->applied_hunks.end(), hunk.id) != mission->applied_hunks.end();
        }), file.hunks.end());
    }
    return files;
}

// The patch of every hunk that has not been applied yet.
std::string GitMissionStore::remaining_patch(const std::string& id) {
    const auto files = hunks(id);
    std::vector<std::string> remaining;
    for (const auto& file : files) for (const auto& hunk : file.hunks) remaining.push_back(hunk.id);
    return build_patch(files, remaining);
}

WorktreeStats GitMissionStore::stats(const std::string& id) {
    WorktreeStats stats;
    for (const auto& file : hunks(id)) {
        if (file.hunks.empty()) continue;
        ++stats.files;
        for (const auto& hunk : file.hunks) {
            size_t begin = 0;
            while (begin < hunk.body.size()) {
                if (hunk.body[begin] == '+') ++stats.added;
                else if (hunk.body[begin] == '-') ++stats.removed;
                const auto end = hunk.body.find('\n', begin);
                if (end == std::string::npos) break;
                begin = end + 1;
            }
        }
    }
    return stats;
}

bool GitMissionStore::base_checked_out(const std::string& id) const {
    const auto* mission = find(id);
    if (!mission) throw std::runtime_error("Task not found");
    return mission->base_branch.empty() || current_branch(mission->repository) == mission->base_branch;
}

int GitMissionStore::behind(const std::string& id) const {
    const auto* mission = find(id);
    if (!mission || mission->base_branch.empty()) return 0;
    const auto count = run(git_in(mission->repository) + "rev-list --count " +
        shell_quote(mission->base_head + "..refs/heads/" + mission->base_branch));
    if (count.status != 0) return 0;
    try { return std::stoi(trimmed(count.output)); } catch (...) { return 0; }
}

void GitMissionStore::apply_hunks(const std::string& id, const std::vector<std::string>& hunk_ids) {
    auto* mission = find(id);
    if (!mission) throw std::runtime_error("Task not found");
    if (mission->status == "applied" || mission->status == "landed") throw std::runtime_error("Task has already been applied");
    const auto repo = validate_repository(mission->repository);
    if (!base_checked_out(id)) {
        throw std::runtime_error("This worktree lands on " + mission->base_branch + ", which is not the branch checked out here · land it as a commit");
    }
    const auto selected_patch = build_patch(hunks(id), hunk_ids);
    if (selected_patch.empty()) throw std::runtime_error("Select at least one hunk to apply");
    const auto patch_path = scratch(*mission, "selected-hunks.patch");
    write_file(patch_path, selected_patch);
    const auto quoted_patch = shell_quote(patch_path.string());
    require_success(run("git -C " + shell_quote(repo.string()) + " apply --check --whitespace=nowarn " + quoted_patch),
        "Selected task hunks conflict with the current workspace");
    require_success(run("git -C " + shell_quote(repo.string()) + " apply --whitespace=nowarn " + quoted_patch),
        "Could not apply selected task hunks");
    for (const auto& hunk_id : hunk_ids) {
        if (std::find(mission->applied_hunks.begin(), mission->applied_hunks.end(), hunk_id) == mission->applied_hunks.end()) {
            mission->applied_hunks.push_back(hunk_id);
        }
    }
    mission->status = "partially-applied";
    mission->applied_at = std::time(nullptr);
    save(*mission);
}

void GitMissionStore::apply(const std::string& id) {
    auto* mission = find(id);
    if (!mission) throw std::runtime_error("Task not found");
    if (mission->status == "applied" || mission->status == "landed") throw std::runtime_error("Task has already been applied");
    const auto repo = validate_repository(mission->repository);
    if (!base_checked_out(id)) {
        throw std::runtime_error("This worktree lands on " + mission->base_branch + ", which is not the branch checked out here · land it as a commit");
    }
    const auto difference = remaining_patch(id);
    if (!difference.empty()) {
        const auto patch_path = scratch(*mission, "mission.patch");
        write_file(patch_path, difference);
        const auto quoted_patch = shell_quote(patch_path.string());
        require_success(run("git -C " + shell_quote(repo.string()) + " apply --check --whitespace=nowarn " + quoted_patch),
            "Task conflicts with the current workspace");
        require_success(run("git -C " + shell_quote(repo.string()) + " apply --whitespace=nowarn " + quoted_patch),
            "Could not apply task");
    }
    mission->status = "applied";
    mission->landed_as = "apply";
    mission->applied_at = std::time(nullptr);
    save(*mission);
}

// One commit, with `parent` as its parent, of the parent's tree plus the patch. Made on a scratch
// index, so no checkout and no index of the user's is touched. Empty when the patch changes nothing.
std::string GitMissionStore::commit_of(const GitMission& mission, const fs::path& repo, const std::string& parent,
                                       const std::string& patch_file, const std::string& conflict, const LandWords& words) const {
    const auto index = scratch(mission, "index");
    const auto git = "GIT_INDEX_FILE=" + shell_quote(index.string()) + " " + git_in(repo);
    std::error_code ignored;
    fs::remove(index, ignored);
    try {
        require_success(run(git + "read-tree " + shell_quote(parent)), "Could not read " + parent);
        if (run(git + "apply --cached --whitespace=nowarn " + shell_quote(patch_file)).status != 0) throw std::runtime_error(conflict);
        const auto tree = run(git + "write-tree");
        require_success(tree, "Could not write the landing's tree");
        fs::remove(index, ignored);
        if (trimmed(tree.output) == trimmed(run(git_in(repo) + "rev-parse " + shell_quote(parent + "^{tree}")).output)) return {};
        const bool sign = trimmed(run(git_in(repo) + "config --get --type=bool commit.gpgsign").output) == "true";
        // (in someone's name, they are the author; whoever git is configured for commits it, and signs it)
        const auto author = words.author_name.empty() ? std::string()
            : "GIT_AUTHOR_NAME=" + shell_quote(words.author_name) + " GIT_AUTHOR_EMAIL=" + shell_quote(words.author_email) + " ";
        const auto message = (words.title.empty() ? mission.title : words.title) + (words.body.empty() ? std::string() : "\n\n" + words.body);
        const auto commit = run(author + git_in(repo) + "commit-tree " + (sign ? "-S " : "") + trimmed(tree.output) + " -p " +
            shell_quote(parent) + " -m " + shell_quote(message));
        require_success(commit, "Could not make the commit");
        // With signing on, gpg may talk before the hash: the hash is the last line.
        const auto said = trimmed(commit.output);
        const auto last = said.rfind('\n');
        return last == std::string::npos ? said : said.substr(last + 1);
    } catch (...) {
        fs::remove(index, ignored);
        throw;
    }
}

LandResult GitMissionStore::land_commit(const std::string& id) {
    auto* mission = find(id);
    if (!mission) throw std::runtime_error("Task not found");
    if (mission->status == "applied" || mission->status == "landed") throw std::runtime_error("This worktree has already landed");
    if (mission->base_branch.empty()) throw std::runtime_error("This worktree names no base branch to commit to · apply it to the workspace instead");
    const auto repo = validate_repository(mission->repository);
    const auto git = git_in(repo);
    const auto& base = mission->base_branch;
    const auto difference = remaining_patch(id);
    if (difference.empty()) throw std::runtime_error("This worktree holds nothing to land");
    const auto tip = trimmed(run(git + "rev-parse --verify --quiet " + shell_quote("refs/heads/" + base)).output);
    if (tip.empty()) throw std::runtime_error("The branch " + base + " no longer exists");
    const auto patch_path = scratch(*mission, "mission.patch");
    write_file(patch_path, difference);
    const auto quoted_patch = shell_quote(patch_path.string());
    std::error_code ignored;

    // Where the base is checked out, its files have to follow the commit, or they would read as
    // the commit undone.
    const auto checkout = checkout_of(repo, base);
    const bool here = !checkout.empty() && fs::weakly_canonical(checkout) == repo;
    if (!checkout.empty() && !here) {
        throw std::runtime_error(base + " is checked out in " + checkout.string() + " · land this worktree from there, or as a pull request");
    }
    if (here && run(git + "apply --check --index --whitespace=nowarn " + quoted_patch).status != 0) {
        throw std::runtime_error("Uncommitted changes in " + repo.filename().string() + " touch the same files, or " + base +
            " has moved on · commit or stash them, or sync the worktree, then land again");
    }
    const auto commit = commit_of(*mission, repo, tip, patch_path.string(),
        base + " has moved on and this worktree no longer applies to it · sync it first");
    if (commit.empty()) throw std::runtime_error(base + " already holds these changes");
    if (here) require_success(run(git + "apply --index --whitespace=nowarn " + quoted_patch), "Could not bring the commit's files to " + repo.filename().string());
    const auto moved = run(git + "update-ref -m " + shell_quote("stellar: land " + mission->id) + " " +
        shell_quote("refs/heads/" + base) + " " + commit + " " + tip);
    if (moved.status != 0) {
        if (here) run(git + "apply --index -R --whitespace=nowarn " + quoted_patch);
        throw std::runtime_error("Could not move " + base + ": " + first_line(moved.output));
    }
    fs::remove(patch_path, ignored);
    mission->status = "landed";
    mission->landed_as = "commit";
    mission->landed_commit = commit;
    mission->applied_at = std::time(nullptr);
    save(*mission);
    return {"commit", base, tip, commit, {}, {}};
}

LandResult GitMissionStore::land_pull_request(const std::string& id, const LandWords& words) {
    auto* mission = find(id);
    if (!mission) throw std::runtime_error("Task not found");
    if (mission->status == "applied" || mission->status == "landed") throw std::runtime_error("This worktree has already landed");
    if (mission->base_branch.empty()) throw std::runtime_error("This worktree names no base branch to open a pull request against");
    const auto repo = validate_repository(mission->repository);
    const auto git = git_in(repo);
    if (run(git + "remote get-url origin").status != 0) throw std::runtime_error("This repository has no remote called origin to push to");
    const auto difference = remaining_patch(id);
    if (difference.empty()) throw std::runtime_error("This worktree holds nothing to land");
    const auto patch_path = scratch(*mission, "mission.patch");
    write_file(patch_path, difference);
    const auto commit = commit_of(*mission, repo, mission->base_head, patch_path.string(), "Could not turn this worktree's changes into a commit", words);
    std::error_code ignored;
    fs::remove(patch_path, ignored);
    if (commit.empty()) throw std::runtime_error("This worktree holds nothing to land");
    // The branch at origin is Stellar's own for this worktree, so a later landing replaces it.
    const auto pushed = run(git + "push --force origin " + shell_quote(commit + ":refs/heads/" + mission->branch));
    if (pushed.status != 0) throw std::runtime_error("Could not push " + mission->branch + ": " + first_line(pushed.output));

    LandResult result{"pr", mission->base_branch, mission->base_head, commit, mission->pull_request, {}};
    if (result.url.empty()) {
        const auto in_repo = "cd " + shell_quote(repo.string()) + " && ";
        const auto opened = run(in_repo + "gh pr create --base " + shell_quote(mission->base_branch) + " --head " +
            shell_quote(mission->branch) + " --title " + shell_quote(words.title.empty() ? mission->title : words.title) + " --body " +
            shell_quote(words.body.empty() ? "From the Stellar worktree " + mission->id + "." : words.body));
        const auto said = trimmed(opened.output);
        const auto at = said.rfind("https://");
        if (at != std::string::npos) {
            // gh ends with the address, both for a new pull request and for one that exists.
            auto end = said.find_first_of(" \t\r\n", at);
            result.url = said.substr(at, end == std::string::npos ? std::string::npos : end - at);
        } else {
            result.note = opened.status == 127 || said.find("not found") != std::string::npos
                ? std::string("gh is not installed, so the pull request is yours to open")
                : "gh could not open the pull request: " + first_line(said);
        }
    }
    mission->status = "in-review";
    mission->landed_as = "pr";
    mission->pull_request = result.url;
    save(*mission);
    return result;
}

std::string GitMissionStore::sync(const std::string& id) {
    auto* mission = find(id);
    if (!mission) throw std::runtime_error("Task not found");
    if (mission->status == "applied" || mission->status == "landed") throw std::runtime_error("This worktree has already landed");
    if (mission->base_branch.empty()) throw std::runtime_error("This worktree names no base branch to sync with");
    if (!fs::is_directory(mission->worktree)) throw std::runtime_error("Task worktree is missing");
    const auto tip = trimmed(run(git_in(mission->repository) + "rev-parse --verify --quiet " +
        shell_quote("refs/heads/" + mission->base_branch)).output);
    if (tip.empty()) throw std::runtime_error("The branch " + mission->base_branch + " no longer exists");
    if (tip == mission->base_head) return {};
    const auto git = git_in(mission->worktree);
    // What the agent left uncommitted is set aside, the branch is replayed, and it is put back.
    const auto replayed = run(git + "rebase --autostash " + shell_quote(tip));
    if (replayed.status != 0) {
        run(git + "rebase --abort");
        throw std::runtime_error("Could not sync with " + mission->base_branch + ", so the worktree is as it was: " + first_line(replayed.output));
    }
    mission->base_head = tip;
    // Hunks are named by their place in the old diff; against a new base none of those names hold.
    save(*mission);
    if (replayed.output.find("resulted in conflicts") != std::string::npos) {
        return "Now on the tip of " + mission->base_branch + ", with conflicts to resolve in the worktree's files (your changes are also kept in its stash)";
    }
    return {};
}

namespace {
// Stellar's own commits in a worktree: never signed with the person's key, never through their hooks.
const char* const kOwnCommit = "-c user.name=Stellar -c user.email=stellar@localhost -c commit.gpgsign=false ";
}

std::vector<std::string> GitMissionStore::merge_onto(const std::string& id, const std::string& onto) {
    auto* mission = find(id);
    if (!mission) throw std::runtime_error("Task not found");
    if (!fs::is_directory(mission->worktree)) throw std::runtime_error("Task worktree is missing");
    const auto git = git_in(mission->worktree);
    const auto tip = trimmed(run(git + "rev-parse --verify --quiet " + shell_quote(onto + "^{commit}")).output);
    if (tip.empty()) throw std::runtime_error("The base it was cut from is not here: " + onto);
    if (run(git + "rev-parse --verify --quiet MERGE_HEAD").status == 0) run(git + "merge --abort");   // (one left under way by a Stellar that closed)
    require_success(run(git + "add -A"), "Could not stage the worktree's changes");
    if (run(git + "diff --cached --quiet HEAD").status != 0)
        require_success(run(git + kOwnCommit + "commit -q --no-verify -m " + shell_quote("Stellar: the change as it was before the base moved")), "Could not keep the worktree's changes");
    const auto merged = run(git + kOwnCommit + "merge --no-edit --no-verify " + shell_quote(tip));
    if (merged.status == 0) {
        mission->base_head = tip;
        save(*mission);
        return {};
    }
    std::vector<std::string> files;
    const auto unmerged = run(git + "diff --name-only --diff-filter=U").output;
    for (size_t begin = 0; begin < unmerged.size();) {
        const auto end = unmerged.find('\n', begin);
        const auto file = unmerged.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
        if (!file.empty()) files.push_back(file);
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    if (files.empty()) {
        run(git + "merge --abort");
        throw std::runtime_error("Could not merge the base into it: " + first_line(merged.output));
    }
    return files;
}

void GitMissionStore::merge_finish(const std::string& id) {
    auto* mission = find(id);
    if (!mission) throw std::runtime_error("Task not found");
    const auto git = git_in(mission->worktree);
    const auto tip = trimmed(run(git + "rev-parse --verify --quiet MERGE_HEAD").output);
    if (tip.empty()) throw std::runtime_error("No merge is under way in this worktree");
    // A file with a conflict's marks left in it is not resolved, whatever was said.
    const auto unmerged = run(git + "diff --name-only --diff-filter=U").output;
    for (size_t begin = 0; begin < unmerged.size();) {
        const auto end = unmerged.find('\n', begin);
        const auto file = unmerged.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
        if (!file.empty() && run("grep -q -E '^(<<<<<<<|>>>>>>>)( |$)' -- " + shell_quote((mission->worktree / file).string())).status == 0)
            throw std::runtime_error(file + " still holds the marks of the conflict");
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    require_success(run(git + "add -A"), "Could not stage the resolved files");
    require_success(run(git + kOwnCommit + "commit -q --no-verify --no-edit"), "Could not commit the merge");
    mission->base_head = tip;
    save(*mission);
}

void GitMissionStore::merge_abort(const std::string& id) {
    const auto* mission = find(id);
    if (!mission || !fs::is_directory(mission->worktree)) return;
    run(git_in(mission->worktree) + "merge --abort");
}

void GitMissionStore::discard(const std::string& id) {
    const auto* mission = find(id);
    if (!mission) throw std::runtime_error("Task not found");
    const auto repo = validate_repository(mission->repository);
    if (fs::exists(mission->worktree)) {
        require_success(run("git -C " + shell_quote(repo.string()) + " worktree remove --force " + shell_quote(mission->worktree.string())),
            "Could not remove task worktree");
    } else {
        run(git_in(repo) + "worktree prune");
    }
    const auto branch = run("git -C " + shell_quote(repo.string()) + " branch -D " + shell_quote(mission->branch));
    if (branch.status != 0 && run(git_in(repo) + "show-ref --verify --quiet " + shell_quote("refs/heads/" + mission->branch)).status == 0) {
        require_success(branch, "Could not remove task branch");
    }
    std::error_code ignored;
    if (mission->legacy) fs::remove_all(directory(id));
    else {
        for (const char* name : {"json", "mission.patch", "selected-hunks.patch", "index"}) {
            fs::remove(name == std::string("json") ? record(*mission) : scratch(*mission, name), ignored);
        }
    }
    missions_.erase(std::remove_if(missions_.begin(), missions_.end(), [&](const auto& item) {
        return item.id == id;
    }), missions_.end());
}

std::vector<std::string> GitMissionStore::strays() const {
    std::vector<std::string> found;
    std::error_code error;
    for (const auto& mission : missions_) {
        if (!fs::is_directory(mission.worktree, error)) found.push_back(mission.id + " · its checkout is gone");
    }
    if (fs::is_directory(storage_, error)) {
        for (const auto& entry : fs::directory_iterator(storage_, error)) {
            if (entry.is_directory() && !find(entry.path().filename().string())) {
                found.push_back(".stellar/wt/" + entry.path().filename().string() + " · a checkout without a record");
            }
        }
    }
    return found;
}

int GitMissionStore::remove_strays() {
    int removed = 0;
    std::error_code error;
    std::vector<std::string> gone;
    for (const auto& mission : missions_) if (!fs::is_directory(mission.worktree, error)) gone.push_back(mission.id);
    for (const auto& id : gone) {
        discard(id);
        ++removed;
    }
    std::vector<fs::path> unrecorded;
    if (fs::is_directory(storage_, error)) {
        for (const auto& entry : fs::directory_iterator(storage_, error)) {
            if (entry.is_directory() && !find(entry.path().filename().string())) unrecorded.push_back(entry.path());
        }
    }
    for (const auto& folder : unrecorded) {
        // A checkout knows its repository; a plain folder is only removed.
        const auto common = run(git_in(folder) + "rev-parse --path-format=absolute --git-common-dir");
        const auto top = run(git_in(folder) + "rev-parse --show-toplevel");
        if (common.status == 0 && top.status == 0 && fs::weakly_canonical(trimmed(top.output)) == fs::weakly_canonical(folder)) {
            const auto repo = fs::path(trimmed(common.output)).parent_path();
            const auto branch = trimmed(run(git_in(folder) + "symbolic-ref --quiet --short HEAD").output);
            run(git_in(repo) + "worktree remove --force " + shell_quote(folder.string()));
            // Only a branch Stellar named, and only the one this checkout was on.
            if (branch == "stellar/" + folder.filename().string()) run(git_in(repo) + "branch -D " + shell_quote(branch));
        }
        fs::remove_all(folder, error);
        ++removed;
    }
    return removed;
}

} // namespace stellar
