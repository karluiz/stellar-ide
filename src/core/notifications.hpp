#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace stellar {

class WorkspaceStore;

struct NotificationEntry {
    std::string id;
    std::string title;
    std::string body;
    std::string kind;
    std::string action;
    std::string target;
    std::int64_t created_at = 0;
    bool error = false;
};

class NotificationStore {
public:
    NotificationStore() = default;
    // With a store the alerts are records of kind "alert" in it (encrypted, out of the project); what
    // .stellar/notifications.json held is read in once and set aside as its backup. Without one, the file.
    explicit NotificationStore(std::filesystem::path workspace_root, std::shared_ptr<WorkspaceStore> store = nullptr);

    void load();
    NotificationEntry add(NotificationEntry entry);
    void update_body(const std::string& id, const std::string& body);
    void clear();
    // Puts back entries that were cleared, before any that came since.
    void restore(const std::vector<NotificationEntry>& entries);
    const std::vector<NotificationEntry>& entries() const;
    std::optional<NotificationEntry> find(const std::string& id) const;

private:
    std::filesystem::path path_;
    std::shared_ptr<WorkspaceStore> store_;
    std::vector<NotificationEntry> entries_;
    std::uint64_t next_id_ = 1;

    void save() const;
};

} // namespace stellar
