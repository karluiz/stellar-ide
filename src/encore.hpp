#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

// Encore shows up to four chats of a workspace side by side. Each place holds a stack of chats:
// one shown, the others a tab away. A group is a named set of places that can be brought back.
struct EncoreSlot {
    std::vector<std::string> threads;
    int top = 0;   // the chat shown in this place
    const std::string& shown() const { return threads[static_cast<size_t>(top)]; }
};

struct EncoreGroup {
    std::string id;
    std::string name;
    std::vector<EncoreSlot> slots;
    int focus = 0;  // the place that has the keyboard and the live chat
};

constexpr int kEncoreMaxSlots = 4;

// Index of the place holding the chat, or -1.
int encore_slot_of(const EncoreGroup& group, const std::string& thread);
// The chat shown in the focused place, or "" when the group is empty.
std::string encore_focused_thread(const EncoreGroup& group);
// Takes a chat out of every place; a place left empty goes and the focus follows its place.
void encore_remove(EncoreGroup& group, const std::string& thread);
// Opens a chat in a place of its own when there is room, else stacks it on the last place.
// A chat already in the group moves. Returns its place, which is focused.
int encore_open(EncoreGroup& group, const std::string& thread);
// Stacks a chat on a place and shows it there. Returns the place, which is focused.
int encore_stack(EncoreGroup& group, int slot, const std::string& thread);
// Shows a chat that is already in a place, and focuses that place. False when it is in none.
bool encore_show(EncoreGroup& group, const std::string& thread);

class EncoreStore {
public:
    explicit EncoreStore(std::filesystem::path workspace);
    void load();
    void save() const;

    std::vector<EncoreGroup> groups;
    std::string active;   // id of the group on screen
    bool on = false;      // Encore is shown

    EncoreGroup* active_group();
    EncoreGroup& create_group(const std::string& name);
    void remove_group(const std::string& id);
    // "Encore", then "Encore 2", "Encore 3"…: a name no group has yet.
    std::string next_name() const;
    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

} // namespace stellar
