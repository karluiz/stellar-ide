#include "solo.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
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

// The newest change anywhere in a session, as seconds since 1970; 0 when it cannot be read.
std::int64_t touched(const fs::path& folder) {
    std::error_code error;
    fs::file_time_type newest = fs::last_write_time(folder, error);
    if (error) return 0;
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error)) {
        std::error_code local;
        const auto time = fs::last_write_time(it->path(), local);
        if (!local && time > newest) newest = time;
    }
    const auto system = std::chrono::time_point_cast<std::chrono::system_clock::duration>(newest - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    return std::chrono::duration_cast<std::chrono::seconds>(system.time_since_epoch()).count();
}

} // namespace

fs::path solo_home() {
    if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data) return fs::path(data) / "stellar" / "solo";
    if (const char* home = std::getenv("HOME"); home && *home) return fs::path(home) / ".local" / "share" / "stellar" / "solo";
    return fs::temp_directory_path() / "stellar-solo";
}

fs::path solo_today(const fs::path& home, std::int64_t now) {
    const std::time_t time = static_cast<std::time_t>(now);
    std::tm local{};
    localtime_r(&time, &local);
    char name[32];
    std::strftime(name, sizeof(name), "solo-%Y-%m-%d", &local);
    return home / name;
}

fs::path solo_session(const fs::path& home, std::int64_t now) {
    const auto folder = solo_today(home, now);
    fs::create_directories(folder / ".stellar");
    if (!fs::exists(mark_of(folder))) std::ofstream(mark_of(folder)) << "{\"solo\":true}\n";
    return folder;
}

std::string solo_label(const fs::path& folder, std::int64_t now) {
    const auto name = folder.filename().string();
    int year = 0, month = 0, day = 0;
    if (name.size() != 15 || std::sscanf(name.c_str(), "solo-%4d-%2d-%2d", &year, &month, &day) != 3) return {};
    if (folder.parent_path().lexically_normal() != solo_home().lexically_normal()) return {};
    const std::time_t time = static_cast<std::time_t>(now);
    std::tm local{};
    localtime_r(&time, &local);
    if (local.tm_year + 1900 == year && local.tm_mon + 1 == month && local.tm_mday == day) return "solo";
    static const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (month < 1 || month > 12) return {};
    return std::string("solo · ") + months[month - 1] + " " + std::to_string(day);
}

bool solo_is(const fs::path& workspace) {
    std::error_code error;
    return fs::is_regular_file(mark_of(workspace), error);
}

std::vector<fs::path> solo_stale(const fs::path& home, std::int64_t now, int days, const std::vector<fs::path>& open) {
    std::vector<fs::path> stale;
    std::error_code error;
    for (fs::directory_iterator it(home, error), end; !error && it != end; it.increment(error)) {
        const auto folder = it->path();
        // Only what Solo made itself: a folder of its home, by its name and with its mark.
        if (!it->is_directory(error) || it->is_symlink(error) || folder.filename().string().rfind("solo-", 0) != 0 || !solo_is(folder)) continue;
        if (std::find_if(open.begin(), open.end(), [&](const auto& one) { return one.lexically_normal() == folder.lexically_normal(); }) != open.end()) continue;
        const auto last = touched(folder);
        if (last > 0 && now - last > static_cast<std::int64_t>(days) * 86400) stale.push_back(folder);
    }
    std::sort(stale.begin(), stale.end());
    return stale;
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
    std::string text = "# What this session has settled\n\n";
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

fs::path SoloStore::memory_file() const { return root_ / ".stellar" / "solo-memory.md"; }

std::vector<SoloNote> SoloStore::notes() const {
    std::ifstream in(memory_file());
    std::stringstream text;
    text << in.rdbuf();
    return solo_notes(text.str());
}

void SoloStore::write_notes(const std::vector<SoloNote>& notes) const {
    fs::create_directories(root_ / ".stellar");
    const auto file = memory_file(), beside = fs::path(file.string() + ".part");
    { std::ofstream out(beside); out << solo_notes_text(notes); }
    fs::rename(beside, file);
}

std::string SoloStore::guide(const std::string& chat_title) const {
    if (!solo) return {};
    std::string text = "\n\nSOLO SESSION\nThis chat is one of several the person has open side by side, each in a folder of its own. "
        "Files that belong to no project (a sketch, a probe, an asset nobody has filed) go in the Scratch folder, " + root_.string() +
        ", never loose in a project.\n";
    const auto known = notes();
    if (!known.empty()) {
        text += "WHAT THE SESSION HAS SETTLED (every chat knows this; do not ask for it again):\n";
        for (const auto& note : known) text += "- " + note.text + (note.by.empty() ? "" : " (from " + note.by + ")") + "\n";
    }
    text += "When this chat settles something the other chats should know (a decision, a fact found, where a thing is), add one line to " +
        memory_file().string() + " in the form `- the fact (from " + (chat_title.empty() ? std::string("this chat") : chat_title) +
        ")`. One short line, only what will still matter in an hour; never remove a line that is there.\n";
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
