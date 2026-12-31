#include "solo.hpp"

#include "session.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <ctime>
#include <fstream>
#include <sstream>

namespace stellar {
namespace fs = std::filesystem;
namespace {

std::string trimmed(const std::string& value) {
    const auto start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    return value.substr(start, value.find_last_not_of(" \t\r\n") - start + 1);
}

fs::path mark_of(const fs::path& workspace) { return workspace / ".stellar" / "solo.json"; }

// A folder named as the sessions of a day were: solo-2026-12-21.
bool day_name(const std::string& name, int& month, int& day) {
    int year = 0;
    return name.size() == 15 && std::sscanf(name.c_str(), "solo-%4d-%2d-%2d", &year, &month, &day) == 3 && month >= 1 && month <= 12;
}

nlohmann::json read_json(const fs::path& file) {
    std::ifstream in(file);
    return nlohmann::json::parse(in, nullptr, false);
}

void write_whole(const fs::path& file, const std::string& text) {
    const auto beside = fs::path(file.string() + ".part");
    { std::ofstream out(beside); out << text; }
    fs::rename(beside, file);
}

} // namespace

fs::path solo_home() {
    if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data) return fs::path(data) / "stellar" / "solo";
    if (const char* home = std::getenv("HOME"); home && *home) return fs::path(home) / ".local" / "share" / "stellar" / "solo";
    return fs::temp_directory_path() / "stellar-solo";
}

fs::path solo_place(const fs::path& home) { return home / "desk"; }

fs::path solo_desk(const fs::path& home) {
    const auto folder = solo_place(home);
    fs::create_directories(folder / ".stellar");
    if (!fs::exists(mark_of(folder))) std::ofstream(mark_of(folder)) << "{\"solo\":true}\n";
    return folder;
}

std::string solo_label(const fs::path& folder) {
    if (folder.parent_path().lexically_normal() != solo_home().lexically_normal()) return {};
    if (folder.filename() == "desk") return "solo";
    int month = 0, day = 0;
    if (!day_name(folder.filename().string(), month, day)) return {};
    static const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    return std::string("solo · ") + months[month - 1] + " " + std::to_string(day);
}

bool solo_is(const fs::path& workspace) {
    std::error_code error;
    return fs::is_regular_file(mark_of(workspace), error);
}

int solo_gather(const fs::path& home) {
    std::error_code error;
    std::vector<fs::path> days;
    for (fs::directory_iterator it(home, error), end; !error && it != end; it.increment(error)) {
        int month = 0, day = 0;
        // Only what Solo made itself: a folder of its home, by its name and with its mark, that still has its chats.
        if (!it->is_directory(error) || it->is_symlink(error) || !day_name(it->path().filename().string(), month, day) || !solo_is(it->path())) continue;
        if (fs::is_regular_file(it->path() / ".stellar" / "threads.json", error)) days.push_back(it->path());
    }
    if (days.empty()) return 0;
    std::sort(days.begin(), days.end());
    const auto desk = solo_desk(home);
    const auto chats_file = desk / ".stellar" / "threads.json";
    auto chats = read_json(chats_file);
    if (fs::exists(chats_file, error) && !(chats.is_object() && chats.contains("threads") && chats["threads"].is_array())) return 0;   // (unreadable: left alone)
    if (!chats.is_object()) chats = nlohmann::json{{"version", 1}, {"threads", nlohmann::json::array()}};
    SoloStore store(desk);
    store.load();
    auto notes = store.notes();
    const auto known = [&](const std::string& id) {
        for (const auto& item : chats["threads"]) if (item.value("id", "") == id) return true;
        return false;
    };
    int came = 0;
    for (const auto& day : days) {
        const auto file = day / ".stellar" / "threads.json";
        const auto theirs = read_json(file);
        if (!theirs.is_object() || !theirs.contains("threads") || !theirs["threads"].is_array()) continue;
        std::vector<std::string> removed;
        if (theirs.contains("removed") && theirs["removed"].is_array())
            for (const auto& id : theirs["removed"]) if (id.is_string()) removed.push_back(id.get<std::string>());
        SoloStore old(day);
        old.load();
        for (auto item : theirs["threads"]) {
            if (!item.is_object() || !item.contains("id") || !item["id"].is_string()) continue;
            const auto was = item["id"].get<std::string>();
            if (std::find(removed.begin(), removed.end(), was) != removed.end()) continue;
            auto id = was;
            if (known(id)) id += "-" + day.filename().string().substr(5);
            if (known(id)) continue;
            item["id"] = id;
            chats["threads"].push_back(std::move(item));
            // It goes on working where it did: the folder it was given, or its day's own.
            store.folders[id] = old.folder(was).lexically_normal().string();
            ++came;
        }
        for (auto it = old.recent.rbegin(); it != old.recent.rend(); ++it) {
            store.recent.erase(std::remove(store.recent.begin(), store.recent.end(), *it), store.recent.end());
            store.recent.insert(store.recent.begin(), *it);
        }
        for (const auto& note : old.notes())
            if (std::find_if(notes.begin(), notes.end(), [&](const auto& one) { return one.text == note.text; }) == notes.end()) notes.push_back(note);
        if (store.recent.size() > 8) store.recent.resize(8);
        // The desk has them before the day lets go of them.
        write_whole(chats_file, chats.dump(2) + "\n");
        store.save();
        if (!notes.empty()) store.write_notes(notes);
        fs::rename(file, fs::path(file.string() + ".gathered"), error);
    }
    return came;
}

bool solo_move_in(const fs::path& home, SessionStore& session) {
    std::error_code error;
    if (!fs::is_directory(home, error)) return false;
    solo_gather(home);
    const auto day_tab = [&](const fs::path& root) { return solo_label(root).rfind("solo · ", 0) == 0; };
    std::vector<fs::path> days;
    for (const auto& root : session.tabs()) if (day_tab(root)) days.push_back(root);
    if (days.empty()) return false;
    const bool stood = session.active() >= 0 && day_tab(session.tabs()[static_cast<std::size_t>(session.active())]);
    const auto before = session.active() >= 0 ? session.tabs()[static_cast<std::size_t>(session.active())] : fs::path();
    const auto desk = SessionStore::normalize(solo_desk(home));
    // (the desk first, so that a day's tab is never the last one, which cannot be closed)
    if (stood || session.tabs().size() == days.size()) session.open(desk);
    for (const auto& root : days) session.close(session.find(root));
    session.activate(session.find(stood ? desk : before));
    return true;
}

std::string solo_branch(const fs::path& folder) {
    std::error_code error;
    auto at = fs::absolute(folder, error).lexically_normal();
    if (error) return {};
    for (int up = 0; up < 32 && !at.empty(); ++up) {
        auto git = at / ".git";
        if (fs::is_regular_file(git, error)) {
            // A worktree: its .git is a line that says where the repository keeps it.
            std::ifstream in(git);
            std::string line;
            std::getline(in, line);
            if (line.rfind("gitdir:", 0) != 0) return {};
            git = fs::path(trimmed(line.substr(7)));
            if (git.is_relative()) git = at / git;
        } else if (!fs::is_directory(git, error)) {
            if (at == at.parent_path()) break;
            at = at.parent_path();
            continue;
        }
        std::ifstream in(git / "HEAD");
        std::string head;
        std::getline(in, head);
        head = trimmed(head);
        if (head.rfind("ref:", 0) == 0) {
            head = trimmed(head.substr(4));
            return head.rfind("refs/heads/", 0) == 0 ? head.substr(11) : head;
        }
        return head.substr(0, 7);
    }
    return {};
}

std::string solo_named_folder(std::string& message, const std::vector<std::string>& folders) {
    if (message.size() < 2 || message[0] != '@') return {};
    const auto end = message.find_first_of(" \t\n");
    const auto lower = [](std::string text) {
        for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    };
    const auto name = lower(message.substr(1, end == std::string::npos ? std::string::npos : end - 1));
    const auto rest = end == std::string::npos ? std::string() : trimmed(message.substr(end));
    if (name.empty() || rest.empty()) return {};   // (a folder and nothing to do there is not a message)
    for (const auto& folder : folders) {
        if (lower(fs::path(folder).filename().string()) != name) continue;
        message = rest;
        return folder;
    }
    return {};
}

namespace {

// What a command prints, at most `limit` bytes of it.
std::string printed(const std::string& command, std::size_t limit) {
    std::string text;
    FILE* pipe = popen(command.c_str(), "r");
    if (!pipe) return text;
    char buffer[8192];
    for (std::size_t count; (count = std::fread(buffer, 1, sizeof buffer, pipe)) > 0;) {
        if (text.size() < limit) text.append(buffer, std::min(count, limit - text.size()));
    }
    pclose(pipe);
    return text;
}

std::string quoted(const fs::path& path) {
    std::string text = "'";
    for (const char c : path.string()) text += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return text + "'";
}

} // namespace

std::string solo_harness_settings(const fs::path& state) {
    const auto file = state.string();
    if (file.empty() || file.find_first_of("\"$`\\\n") != std::string::npos) return {};
    const auto says = [&](const char* word, const char* matcher = nullptr) {
        nlohmann::json entry = {{"hooks", nlohmann::json::array({{{"type", "command"}, {"command", std::string("printf ") + word + " > \"" + file + "\""}}})}};
        if (matcher) entry["matcher"] = matcher;
        return nlohmann::json::array({entry});
    };
    const nlohmann::json settings = {{"hooks", {
        {"UserPromptSubmit", says("running")},
        {"PostToolUse", says("running")},
        {"PreToolUse", says("waiting", "AskUserQuestion|ExitPlanMode")},
        {"PermissionRequest", says("waiting")},
        {"Notification", says("waiting", "permission_prompt")},
        {"Stop", says("done")},
        {"SessionEnd", says("gone")},
    }}};
    return settings.dump();
}

std::string solo_harness_state(const fs::path& state) {
    std::ifstream in(state);
    std::string word;
    in >> word;
    return word == "running" || word == "waiting" || word == "done" ? word : std::string();
}

SoloChanges solo_changes(const fs::path& folder, std::size_t limit) {
    SoloChanges changes;
    if (solo_branch(folder).empty()) return changes;
    changes.repository = true;
    const auto git = "git -C " + quoted(folder) + " --no-pager -c color.ui=never -c diff.mnemonicPrefix=false -c diff.noprefix=false ";   // (as git prints it by default, whatever the person's own settings)
    const auto status = printed(git + "status --short 2>/dev/null", 60000);
    for (const char c : status) if (c == '\n') ++changes.files;
    if (changes.files == 0) return changes;
    // Against the last commit, so what is staged is there too; a repository with no commit yet has only its index.
    auto diff = printed("(" + git + "diff HEAD 2>/dev/null || " + git + "diff --cached 2>/dev/null)", limit + 1);
    const bool cut = diff.size() > limit;
    if (cut) diff.resize(diff.rfind('\n', limit) == std::string::npos ? limit : diff.rfind('\n', limit) + 1);
    changes.text = status + "\n" + diff + (cut ? "\n(the rest of the diff is too long to show here)\n" : "");
    return changes;
}

std::vector<SoloNote> solo_notes(const std::string& markdown) {
    std::vector<SoloNote> notes;
    std::istringstream stream(markdown);
    for (std::string line; std::getline(stream, line);) {
        line = trimmed(line);
        if (line.rfind("- ", 0) != 0 && line.rfind("* ", 0) != 0) continue;
        SoloNote note;
        line = trimmed(line.substr(2));
        if (line.rfind("[pin] ", 0) == 0) {
            note.pinned = true;
            line = trimmed(line.substr(6));
        }
        if (const auto from = line.rfind(" (from "); from != std::string::npos && line.back() == ')') {
            note.by = line.substr(from + 7, line.size() - from - 8);
            line = trimmed(line.substr(0, from));
        }
        note.text = line;
        if (!note.text.empty()) notes.push_back(std::move(note));
    }
    return notes;
}

std::string solo_notes_text(const std::vector<SoloNote>& notes) {
    std::string text = "# What has been settled\n\n";
    for (const auto& note : notes) {
        auto words = note.text;
        std::replace(words.begin(), words.end(), '\n', ' ');
        text += std::string("- ") + (note.pinned ? "[pin] " : "") + words + (note.by.empty() ? "" : " (from " + note.by + ")") + "\n";
    }
    return text;
}

SoloStore::SoloStore(fs::path workspace) : root_(std::move(workspace)) {}

void SoloStore::load() {
    solo = solo_is(root_);
    folders.clear();
    recent.clear();
    if (!solo) return;
    std::ifstream in(mark_of(root_));
    const auto data = nlohmann::json::parse(in, nullptr, false);
    if (!data.is_object()) return;
    if (data.contains("folders") && data["folders"].is_object())
        for (const auto& [thread, folder] : data["folders"].items()) if (folder.is_string()) folders[thread] = folder.get<std::string>();
    if (data.contains("recent") && data["recent"].is_array())
        for (const auto& folder : data["recent"]) if (folder.is_string()) recent.push_back(folder.get<std::string>());
}

void SoloStore::save() const {
    if (!solo) return;
    fs::create_directories(root_ / ".stellar");
    nlohmann::json data{{"solo", true}, {"folders", folders}, {"recent", recent}};
    const auto file = mark_of(root_), beside = fs::path(file.string() + ".part");
    { std::ofstream out(beside); out << data.dump(2) << "\n"; }
    fs::rename(beside, file);
}

fs::path SoloStore::folder(const std::string& thread) const {
    const auto found = folders.find(thread);
    if (found == folders.end() || found->second.empty()) return root_;
    std::error_code error;
    return fs::is_directory(found->second, error) ? fs::path(found->second) : root_;
}

void SoloStore::set_folder(const std::string& thread, const fs::path& folder) {
    const auto normal = folder.lexically_normal();
    if (normal.empty() || normal == root_.lexically_normal()) {
        folders.erase(thread);
        return;
    }
    folders[thread] = normal.string();
    recent.erase(std::remove(recent.begin(), recent.end(), normal.string()), recent.end());
    recent.insert(recent.begin(), normal.string());
    if (recent.size() > 8) recent.resize(8);
}

fs::path SoloStore::memory_file(const fs::path& folder) const {
    const auto normal = folder.lexically_normal();
    if (folder.empty() || normal == root_.lexically_normal()) return root_ / ".stellar" / "solo-memory.md";
    // (FNV-1a of the path, so two folders of one name keep two lists and the name stays the same from run to run)
    std::uint64_t hash = 1469598103934665603ull;
    for (const unsigned char c : normal.string()) hash = (hash ^ c) * 1099511628211ull;
    char tail[20];
    std::snprintf(tail, sizeof tail, "%08x", static_cast<unsigned>(hash & 0xffffffffu));
    auto name = normal.filename().string();
    for (auto& c : name) if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != '.') c = '-';
    return root_ / ".stellar" / "memory" / ((name.empty() ? std::string("folder") : name) + "-" + tail + ".md");
}

std::vector<SoloNote> SoloStore::notes(const fs::path& folder) const {
    std::ifstream in(memory_file(folder));
    std::stringstream text;
    text << in.rdbuf();
    return solo_notes(text.str());
}

void SoloStore::write_notes(const std::vector<SoloNote>& notes, const fs::path& folder) const {
    const auto file = memory_file(folder), beside = fs::path(file.string() + ".part");
    fs::create_directories(file.parent_path());
    { std::ofstream out(beside); out << solo_notes_text(notes); }
    fs::rename(beside, file);
}

std::string SoloStore::guide(const std::string& chat_title, const std::string& thread) const {
    if (!solo) return {};
    const auto place = thread.empty() ? root_ : folder(thread);
    const bool scratch = place.lexically_normal() == root_.lexically_normal();
    std::string text = "\n\nSOLO\nThis chat is one of several the person has open side by side, each in a folder of its own. "
        "Files that belong to no project (a sketch, a probe, an asset nobody has filed) go in the Scratch folder, " + root_.string() +
        ", never loose in a project.\n";
    const auto known = notes(place);
    if (!known.empty()) {
        text += scratch ? "WHAT HAS BEEN SETTLED (every chat in the Scratch knows this; do not ask for it again):\n"
                        : "WHAT HAS BEEN SETTLED ABOUT " + place.string() + " (every chat that works there knows this; do not ask for it again):\n";
        for (const auto& note : known) text += "- " + note.text + (note.by.empty() ? "" : " (from " + note.by + ")") + "\n";
    }
    text += std::string("When this chat settles something the other chats ") + (scratch ? "" : "that work in this folder ") +
        "should know (a decision, a fact found, where a thing is), add one line to " +
        memory_file(place).string() + " in the form `- the fact (from " + (chat_title.empty() ? std::string("this chat") : chat_title) +
        ")`. One short line, only what will still matter in a week; never remove a line that is there.\n";
    return text;
}

std::vector<SoloFile> SoloStore::files() const {
    std::vector<std::pair<fs::file_time_type, SoloFile>> found;
    std::error_code error;
    for (fs::directory_iterator it(root_, error), end; !error && it != end; it.increment(error)) {
        const auto name = it->path().filename().string();
        if (name.empty() || name.front() == '.') continue;   // Stellar's own, and what is hidden
        SoloFile file;
        file.path = it->path();
        std::error_code local;
        file.folder = it->is_directory(local);
        if (!file.folder) file.size = it->file_size(local);
        found.emplace_back(fs::last_write_time(it->path(), local), std::move(file));
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<SoloFile> files;
    for (auto& [time, file] : found) files.push_back(std::move(file));
    return files;
}

fs::path solo_keep(const fs::path& file, const fs::path& folder) {
    std::error_code error;
    if (!fs::exists(file, error)) throw std::runtime_error("That file is no longer in the Scratch");
    if (!fs::is_directory(folder, error)) throw std::runtime_error("That folder is not there");
    auto target = folder / file.filename();
    for (int number = 2; fs::exists(target, error); ++number)
        target = folder / (file.stem().string() + " " + std::to_string(number) + file.extension().string());
    fs::rename(file, target, error);
    if (error) {
        // Another disk: copied, and taken from the Scratch only once the copy is whole.
        error.clear();
        fs::copy(file, target, fs::copy_options::recursive, error);
        if (error) throw std::runtime_error("It could not be moved: " + error.message());
        fs::remove_all(file, error);
    }
    return target;
}

} // namespace stellar
