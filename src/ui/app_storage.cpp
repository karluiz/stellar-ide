// Storage: where what the open workspace knows is kept, as Settings says it. The store itself is
// src/core/store.hpp: an encrypted database per workspace, outside the project.
#include "app.hpp"
#include "controls.hpp"

#include <cctype>
#include <filesystem>
#include <string>
#include <vector>

namespace stellar {
namespace {

namespace fs = std::filesystem;

std::string size_words(std::uintmax_t bytes) {
    char text[32];
    if (bytes >= 1024 * 1024) std::snprintf(text, sizeof text, "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    else std::snprintf(text, sizeof text, "%llu KB", static_cast<unsigned long long>((bytes + 1023) / 1024));
    return text;
}

// The old files that were read into the store and set aside.
std::vector<fs::path> backups(const fs::path& root) {
    std::vector<fs::path> found;
    std::error_code error;
    for (fs::directory_iterator entry(root / ".stellar", error), end; !error && entry != end; entry.increment(error))
        if (entry->path().extension() == ".imported") found.push_back(entry->path());
    std::sort(found.begin(), found.end());
    return found;
}

} // namespace

// One gate for the open workspace; another workspace gets its own.
std::shared_ptr<WorkspaceStore> App::workspace_store() {
    if (!store_gate_ || store_gate_->root() != workspace_.root()) store_gate_ = std::make_shared<WorkspaceStore>(workspace_.root());
    return store_gate_;
}

void App::refresh_storage() {
    const auto gate = workspace_store();
    std::error_code error;
    std::string state, holds;
    if (!gate->trouble().empty()) {
        state = "Closed · " + gate->trouble() + " · Stellar keeps to the files in .stellar/ until it opens";
        holds = "Nothing can be read while it is closed.";
    } else if (auto* store = gate->get(false)) {
        std::uintmax_t bytes = 0;
        for (const char* part : {"store.db", "store.db-wal"}) if (const auto size = fs::file_size(gate->database().parent_path() / part, error); !error) bytes += size;
        // (where the key came from is said as it is: the keyring, or the one given to this session)
        const char* given = std::getenv("STELLAR_STORE_KEY");
        state = std::string("Encrypted · its key ") + (given && *given ? "was given to this session (STELLAR_STORE_KEY)" : "is in the system keyring") + " · " + size_words(bytes) + " · outside the project, so git cannot see it";
        for (const auto& [kind, count] : store->kinds()) holds += (holds.empty() ? "" : " · ") + std::to_string(count) + " " + kind + (count == 1 ? "" : "s");
        if (holds.empty()) holds = "Nothing yet.";
    } else {
        state = "Not made yet · it is made, encrypted, the first time something is kept";
        holds = "Nothing yet.";
    }
    Rlabel_set_text(id("settings.store.state"), state.c_str());
    Rlabel_set_text(id("settings.store.holds"), holds.c_str());
    Rwidget_set_tooltip(id("settings.store.state"), gate->database().string().c_str());
    // What has not moved yet, by what a person calls it.
    std::string left;
    static const std::pair<const char*, const char*> parts[] = {{"threads.json", "chats"}, {"automata", "automata"}, {"captain.json", "the Captain"},
        {"pending-wiki-edits.json", "proposals"}, {"wiki", "notes"}, {"canvas", "canvas pages"}, {"checkpoints", "checkpoints"}, {"wt", "worktrees"},
        {"notifications.json", "alerts"}, {"recall.json", "saved prompts"}};
    for (const auto& [file, said] : parts) if (fs::exists(workspace_.root() / ".stellar" / file, error)) left += (left.empty() ? "" : ", ") + std::string(said);
    if (!left.empty()) left[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(left[0])));
    Rlabel_set_text(id("settings.store.left"), left.empty() ? "Nothing: .stellar/ holds no knowledge of this workspace."
        : (left + " · as files in .stellar/, not encrypted; they move into the store next").c_str());
    const auto old = backups(workspace_.root());
    Rwidget_set_visibility(id("settings.store.backups.row"), old.empty() ? R_COLLAPSED : R_VISIBLE);
    std::string names;
    for (const auto& file : old) names += (names.empty() ? "" : ", ") + file.filename().string();
    Rlabel_set_text(id("settings.store.backups"), (names + " · the files as they were before the move; remove them when you trust the store").c_str());
}

bool App::storage_action(const std::string& name) {
    if (name == "settings.store.copy") {
        const auto path = workspace_store()->database().string();
        Rclipboard_set_text(path.c_str());
        set_status("Copied · " + path);
    } else if (name == "settings.store.backups.remove") {
        const auto old = backups(workspace_.root());
        if (old.empty()) return true;
        if (!confirm("Remove the backups?", std::to_string(old.size()) + (old.size() == 1 ? " old file" : " old files") +
            " in .stellar/ will be deleted. What they held is in the store; this cannot be undone.", "Remove", true)) return true;
        std::error_code error;
        for (const auto& file : old) fs::remove(file, error);
        refresh_storage();
        set_status("Backups removed · what they held is in the store");
    } else return false;
    return true;
}

} // namespace stellar
