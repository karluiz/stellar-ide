// Solo: Stellar with no project in front of it. Solo is one folder of Stellar's own, the desk,
// opened like any workspace and shown side by side; each of its chats works in a folder the
// person chooses (the Scratch, which is the desk itself, when none), and all of them share a
// short memory of what has been settled. It is the same place every day, and nothing in it is
// emptied: a chat stays until the person archives it.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace stellar {

class SessionStore;

// Where Solo keeps its own: $XDG_DATA_HOME/stellar/solo, or ~/.local/share/stellar/solo.
std::filesystem::path solo_home();
// Where the desk is or would be, without making it: <home>/desk.
std::filesystem::path solo_place(const std::filesystem::path& home);
// The desk, made when it is not there yet.
std::filesystem::path solo_desk(const std::filesystem::path& home);
// Whether a workspace is Solo's (it carries Solo's mark): the desk, or a session of the time
// when Solo opened a folder a day.
bool solo_is(const std::filesystem::path& workspace);
// How it is called on a tab and in a list: "solo" for the desk, "solo · Dec 21" for a session
// of an earlier day, and "" for a folder that is not Solo's.
std::string solo_label(const std::filesystem::path& folder);
// Brings the chats of the day sessions to the desk, once: each keeps working in the folder it
// had (its day's folder when it had none, so its files and its harness session are where it
// left them), the folders used lately and the notes come too, and the day's list of chats is
// set aside as threads.json.gathered. Nothing is deleted. Returns how many chats came. Only
// for a start, before any workspace is open.
int solo_gather(const std::filesystem::path& home);
// At a start: gathers, and the tabs that stood on a day session stand on the desk. True when
// the session changed and should be saved.
bool solo_move_in(const std::filesystem::path& home, SessionStore& session);

// The branch the folder is on, as its repository says it (the folder itself or one above it):
// "main", the first seven of a commit when no branch is out, and "" where there is no repository.
std::string solo_branch(const std::filesystem::path& folder);

// "@raven fix the tests" as the first words of a new chat: the folder among `folders` whose name
// is the word after @ (letter case aside), and `message` without that word. "" when the message
// does not begin so or no folder has that name, and the message is left as it was.
std::string solo_named_folder(std::string& message, const std::vector<std::string>& folders);

// What has changed in a folder's repository since its last commit, as git says it: the files
// (changed, staged and new) and then the diff. `repository` is false where there is none, and
// `files` 0 when nothing has changed. A very long diff is cut at `limit` bytes, and says so.
struct SoloChanges {
    bool repository = false;
    int files = 0;
    std::string text;
};
SoloChanges solo_changes(const std::filesystem::path& folder, std::size_t limit = 600000);

// How a harness that runs in a terminal says where it stands. Claude Code is started with these
// settings (its --settings): hooks that write one word into `state` as it goes: "running" when a
// message is sent and after each tool, "waiting" when it asks for a permission or puts a question,
// "done" when it has answered, "gone" when it is left. They add to the person's own hooks. Empty
// when the file's path could not be written safely into a hook's command.
std::string solo_harness_settings(const std::filesystem::path& state);
// The word last written there: "running", "waiting", "done", or "" (nothing yet, or it was left).
std::string solo_harness_state(const std::filesystem::path& state);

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
    // The memory is a list for each folder chats work in, told to the chats that work there, so a
    // note about one project never reaches a chat in another. The Scratch's (no folder given, or
    // the desk itself) is .stellar/solo-memory.md; a folder's is .stellar/memory/<name>-<hash>.md,
    // in the desk and never in the folder, where a repository would see it.
    std::filesystem::path memory_file(const std::filesystem::path& folder = {}) const;
    std::vector<SoloNote> notes(const std::filesystem::path& folder = {}) const;
    void write_notes(const std::vector<SoloNote>& notes, const std::filesystem::path& folder = {}) const;
    // What a run is told: where the Scratch is, what has been settled where the chat works, and how to add to it.
    std::string guide(const std::string& chat_title, const std::string& thread = {}) const;
    // What lies loose in the Scratch: its files and folders, newest first, Stellar's own left out.
    std::vector<SoloFile> files() const;

private:
    std::filesystem::path root_;
};

// Moves a file of the Scratch into a folder and returns where it is now. Never replaces: a name
// that is taken gets a number.
std::filesystem::path solo_keep(const std::filesystem::path& file, const std::filesystem::path& folder);

} // namespace stellar
