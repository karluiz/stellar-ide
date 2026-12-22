// Solo: Stellar with no project in front of it. A Solo session is a folder of Stellar's own, the
// Scratch, opened like any workspace and shown side by side; each of its chats works in a folder
// the person chooses (the Scratch when none), and all of them share a short memory of what the
// sitting has settled. The Scratch holds what nobody has filed yet.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace stellar {

// Where Solo sessions are kept: $XDG_DATA_HOME/stellar/solo, or ~/.local/share/stellar/solo.
std::filesystem::path solo_home();
// The session of the day `now` falls on, made when it is not there yet: <home>/solo-2026-12-22.
std::filesystem::path solo_session(const std::filesystem::path& home, std::int64_t now);
// Where the session of that day is or would be, without making it.
std::filesystem::path solo_today(const std::filesystem::path& home, std::int64_t now);
// Whether a workspace is a Solo session (it carries Solo's mark).
bool solo_is(const std::filesystem::path& workspace);
// How a session is called on a tab and in a list: "solo" for the one of the day `now` falls on,
// "solo · Dec 21" for an earlier one, and "" for a folder that is not a session of Solo's.
std::string solo_label(const std::filesystem::path& folder, std::int64_t now);
// Sessions nobody has touched for `days`, other than the ones in `open`: what may be emptied.
std::vector<std::filesystem::path> solo_stale(const std::filesystem::path& home, std::int64_t now, int days,
                                              const std::vector<std::filesystem::path>& open);

struct SoloNote {
    std::string text;
    std::string by;        // the chat it came from, or "you"
    bool pinned = false;
};
// The memory as a Markdown list, one note a line, and back. A line the agents wrote by hand is read too.
std::vector<SoloNote> solo_notes(const std::string& markdown);
std::string solo_notes_text(const std::vector<SoloNote>& notes);

struct SoloFile {
    std::filesystem::path path;
    std::uintmax_t size = 0;
    bool folder = false;
};

class SoloStore {
public:
    SoloStore() = default;
    explicit SoloStore(std::filesystem::path workspace);
    void load();
    void save() const;

    bool solo = false;                              // this workspace is a Solo session
    std::map<std::string, std::string> folders;     // chat -> the folder it works in
    std::vector<std::string> recent;                // folders chats were given, newest first

    const std::filesystem::path& root() const { return root_; }
    // Where a chat works: its folder while that still exists, else the Scratch.
    std::filesystem::path folder(const std::string& thread) const;
    void set_folder(const std::string& thread, const std::filesystem::path& folder);
    std::filesystem::path memory_file() const;
    std::vector<SoloNote> notes() const;
    void write_notes(const std::vector<SoloNote>& notes) const;
    // What a run is told: where the Scratch is, what the session knows, and how to add to it.
    std::string guide(const std::string& chat_title) const;
    // What lies loose in the Scratch: its files and folders, newest first, Stellar's own left out.
    std::vector<SoloFile> files() const;

private:
    std::filesystem::path root_;
};

// Moves a file of the Scratch into a folder and returns where it is now. Never replaces: a name
// that is taken gets a number.
std::filesystem::path solo_keep(const std::filesystem::path& file, const std::filesystem::path& folder);

} // namespace stellar
