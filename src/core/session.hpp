#pragma once

#include <optional>
#include <filesystem>
#include <vector>

namespace stellar {

// The workspaces open as tabs in one Stellar window, and the roots opened recently. Unlike the rest
// of Stellar's state this belongs to the user, not to a workspace, so it lives in the user's
// configuration folder.
class SessionStore {
public:
    static constexpr std::size_t max_tabs = 12;
    static constexpr std::size_t max_recent = 12;

    SessionStore() = default;
    explicit SessionStore(std::filesystem::path file);

    // $XDG_CONFIG_HOME/stellar/session.json, or ~/.config/stellar/session.json.
    static std::filesystem::path default_file();
    // Where Stellar stands until a folder is chosen: its own, empty, never one of the person's.
    static std::filesystem::path start_place();
    // Absolute, lexically normal, and without a trailing separator, as Workspace stores its root.
    static std::filesystem::path normalize(const std::filesystem::path& root);

    // Tabs whose folder no longer exists are dropped. A missing or unreadable file gives an empty session.
    void load();
    void save() const;

    // Zoom belongs to the person, not to a workspace: every tab shows the same size. Unset until
    // the first session is saved, when the first workspace's own profile supplies it.
    std::optional<float> interface_zoom;
    std::optional<float> editor_zoom;
    // Once the first run's line about where words go has been shown (App::refresh_chat_empty).
    bool privacy_seen = false;
    // The very first run: no workspace was ever opened and the line has not been shown.
    bool first_run() const { return !privacy_seen && tabs_.empty() && recent_.empty(); }

    const std::vector<std::filesystem::path>& tabs() const { return tabs_; }
    int active() const { return active_; }
    int find(const std::filesystem::path& root) const;

    // Makes the root the active tab, adding it after the current one when it has none, and puts it
    // first in the recent list. Returns its index, or -1 when every tab slot is taken.
    int open(const std::filesystem::path& root);
    // Removes a tab and returns the index that is active afterwards: the tab to its left when the
    // active one closed. The last tab cannot be closed; -1 means nothing changed.
    int close(int index);
    void activate(int index);
    // Moves a tab to another place in the row; the active workspace stays the active one.
    void move(int from, int to);

    // Recently opened roots that still exist and have no tab, newest first.
    std::vector<std::filesystem::path> recent() const;
    // Takes a root out of the recent list (the + menu's Delete); its folder is not touched.
    void forget(const std::filesystem::path& root);

private:
    std::filesystem::path file_;
    std::vector<std::filesystem::path> tabs_;
    std::vector<std::filesystem::path> recent_;
    int active_ = -1;

    void remember(const std::filesystem::path& path);
};

} // namespace stellar
