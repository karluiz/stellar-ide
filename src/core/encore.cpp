#include "encore.hpp"

#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <ctime>

namespace stellar {

int encore_slot_of(const EncoreGroup& group, const std::string& thread) {
    for (size_t i = 0; i < group.slots.size(); ++i) {
        const auto& threads = group.slots[i].threads;
        if (std::find(threads.begin(), threads.end(), thread) != threads.end()) return static_cast<int>(i);
    }
    return -1;
}

std::string encore_focused_thread(const EncoreGroup& group) {
    if (group.slots.empty()) return {};
    const auto focus = std::clamp(group.focus, 0, static_cast<int>(group.slots.size()) - 1);
    return group.slots[static_cast<size_t>(focus)].shown();
}

void encore_remove(EncoreGroup& group, const std::string& chat) {
    const std::string thread = chat;   // (the name may be the group's own, erased below)
    for (size_t i = 0; i < group.slots.size();) {
        auto& slot = group.slots[i];
        const auto found = std::find(slot.threads.begin(), slot.threads.end(), thread);
        if (found != slot.threads.end()) {
            const auto at = static_cast<int>(found - slot.threads.begin());
            slot.threads.erase(found);
            if (slot.top > at || slot.top >= static_cast<int>(slot.threads.size())) slot.top = std::max(0, slot.top - 1);
        }
        if (slot.threads.empty()) {
            group.slots.erase(group.slots.begin() + static_cast<long>(i));
            if (group.focus > static_cast<int>(i)) --group.focus;
            continue;
        }
        ++i;
    }
    group.focus = group.slots.empty() ? 0 : std::clamp(group.focus, 0, static_cast<int>(group.slots.size()) - 1);
}

int encore_open(EncoreGroup& group, const std::string& thread) {
    encore_remove(group, thread);
    if (static_cast<int>(group.slots.size()) < kEncoreMaxSlots) {
        group.slots.push_back({{thread}, 0});
        group.focus = static_cast<int>(group.slots.size()) - 1;
        return group.focus;
    }
    return encore_stack(group, static_cast<int>(group.slots.size()) - 1, thread);
}

int encore_stack(EncoreGroup& group, int slot, const std::string& thread) {
    const auto before = encore_slot_of(group, thread);
    const auto count_before = group.slots.size();
    encore_remove(group, thread);
    // Removing the chat may have removed a place before the target.
    if (group.slots.size() < count_before && before >= 0 && before < slot) --slot;
    if (group.slots.empty()) {
        group.slots.push_back({{thread}, 0});
        group.focus = 0;
        return 0;
    }
    slot = std::clamp(slot, 0, static_cast<int>(group.slots.size()) - 1);
    auto& target = group.slots[static_cast<size_t>(slot)];
    target.threads.push_back(thread);
    target.top = static_cast<int>(target.threads.size()) - 1;
    group.focus = slot;
    return slot;
}

bool encore_show(EncoreGroup& group, const std::string& thread) {
    const auto slot = encore_slot_of(group, thread);
    if (slot < 0) return false;
    auto& place = group.slots[static_cast<size_t>(slot)];
    place.top = static_cast<int>(std::find(place.threads.begin(), place.threads.end(), thread) - place.threads.begin());
    group.focus = slot;
    return true;
}

EncoreStore::EncoreStore(std::filesystem::path workspace)
    : path_(std::move(workspace) / ".stellar" / "encore.json") {}

void EncoreStore::load() {
    groups.clear();
    active.clear();
    on = false;
    std::error_code error;
    if (!std::filesystem::is_regular_file(path_, error)) return;
    const auto data = nlohmann::json::parse(read_file(path_), nullptr, false);
    if (!data.is_object()) return;
    on = data.value("on", false);
    active = data.value("active", "");
    if (!data.contains("groups") || !data["groups"].is_array()) return;
    for (const auto& item : data["groups"]) {
        if (!item.is_object()) continue;
        EncoreGroup group;
        group.id = item.value("id", "");
        group.name = item.value("name", "");
        group.focus = item.value("focus", 0);
        if (item.contains("slots") && item["slots"].is_array()) {
            for (const auto& entry : item["slots"]) {
                if (!entry.is_object() || !entry.contains("threads") || !entry["threads"].is_array()) continue;
                EncoreSlot slot;
                for (const auto& thread : entry["threads"]) if (thread.is_string()) slot.threads.push_back(thread.get<std::string>());
                if (slot.threads.empty()) continue;
                slot.top = std::clamp(entry.value("top", 0), 0, static_cast<int>(slot.threads.size()) - 1);
                if (static_cast<int>(group.slots.size()) < kEncoreMaxSlots) group.slots.push_back(std::move(slot));
            }
        }
        group.focus = group.slots.empty() ? 0 : std::clamp(group.focus, 0, static_cast<int>(group.slots.size()) - 1);
        if (!group.id.empty()) groups.push_back(std::move(group));
    }
    if (!active_group()) on = false;
}

void EncoreStore::save() const {
    nlohmann::json data = {{"version", 1}, {"on", on}, {"active", active}, {"groups", nlohmann::json::array()}};
    for (const auto& group : groups) {
        nlohmann::json item = {{"id", group.id}, {"name", group.name}, {"focus", group.focus}, {"slots", nlohmann::json::array()}};
        for (const auto& slot : group.slots) item["slots"].push_back({{"threads", slot.threads}, {"top", slot.top}});
        data["groups"].push_back(std::move(item));
    }
    write_file(path_, data.dump(2) + "\n");
}

EncoreGroup* EncoreStore::active_group() {
    const auto found = std::find_if(groups.begin(), groups.end(), [&](const auto& group) { return group.id == active; });
    return found == groups.end() ? nullptr : &*found;
}

EncoreGroup& EncoreStore::create_group(const std::string& name) {
    static int sequence = 0;
    EncoreGroup group;
    group.id = "encore-" + std::to_string(std::time(nullptr)) + "-" + std::to_string(++sequence);
    group.name = name.empty() ? next_name() : name;
    groups.push_back(std::move(group));
    active = groups.back().id;
    return groups.back();
}

void EncoreStore::remove_group(const std::string& id) {
    groups.erase(std::remove_if(groups.begin(), groups.end(), [&](const auto& group) { return group.id == id; }), groups.end());
    if (active == id) {
        active = groups.empty() ? std::string{} : groups.front().id;
        if (groups.empty()) on = false;
    }
}

std::string EncoreStore::next_name() const {
    for (int n = 1;; ++n) {
        const auto name = n == 1 ? std::string("Side by side") : "Side by side " + std::to_string(n);
        if (std::none_of(groups.begin(), groups.end(), [&](const auto& group) { return group.name == name; })) return name;
    }
}

} // namespace stellar
