#include "session.hpp"

#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>

namespace stellar {
namespace {

namespace fs = std::filesystem;
using json = nlohmann::json;

fs::path normalized(const fs::path& root) {
    auto path = fs::absolute(root).lexically_normal();
    // "/a/b/" and "/a/b" are the same workspace.
    if (!path.has_filename() && path.has_parent_path() && path != path.root_path()) path = path.parent_path();
    return path;
}

bool is_folder(const fs::path& path) {
    std::error_code error;
    return fs::is_directory(path, error);
}

std::vector<fs::path> read_paths(const json& root, const char* key, std::size_t limit) {
    std::vector<fs::path> paths;
    if (!root.contains(key) || !root[key].is_array()) return paths;
    for (const auto& item : root[key]) {
        if (!item.is_string() || paths.size() >= limit) continue;
        const auto path = normalized(item.get<std::string>());
        if (std::find(paths.begin(), paths.end(), path) == paths.end()) paths.push_back(path);
    }
    return paths;
}

} // namespace

fs::path SessionStore::normalize(const fs::path& root) { return normalized(root); }

SessionStore::SessionStore(fs::path file) : file_(std::move(file)) {}

fs::path SessionStore::default_file() {
    if (const char* config = std::getenv("XDG_CONFIG_HOME"); config && *config) return fs::path(config) / "stellar" / "session.json";
    if (const char* home = std::getenv("HOME"); home && *home) return fs::path(home) / ".config" / "stellar" / "session.json";
    return {};
}

fs::path SessionStore::start_place() {
    if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data) return fs::path(data) / "stellar" / "start";
    if (const char* home = std::getenv("HOME"); home && *home) return fs::path(home) / ".local" / "share" / "stellar" / "start";
    return {};
}

void SessionStore::load() {
    tabs_.clear();
    recent_.clear();
    active_ = -1;
    interface_zoom.reset();
    editor_zoom.reset();
    privacy_seen = false;
    if (file_.empty() || !fs::exists(file_)) return;
    try {
        const auto root = json::parse(read_file(file_));
        if (!root.is_object()) return;
        const auto saved = read_paths(root, "tabs", max_tabs);
        const auto active = root.value("active", std::string());
        for (const auto& path : saved) {
            if (!is_folder(path)) continue;
            if (!active.empty() && path == normalized(active)) active_ = static_cast<int>(tabs_.size());
            tabs_.push_back(path);
        }
        if (active_ < 0 && !tabs_.empty()) active_ = 0;
        recent_ = read_paths(root, "recent", max_recent);
        privacy_seen = root.value("privacy_seen", false);
        if (root.contains("interface_zoom") && root["interface_zoom"].is_number()) interface_zoom = std::clamp(root["interface_zoom"].get<float>(), 0.5f, 2.0f);
        if (root.contains("editor_zoom") && root["editor_zoom"].is_number()) editor_zoom = std::clamp(root["editor_zoom"].get<float>(), 0.5f, 2.5f);
    } catch (const std::exception&) {
        // A damaged session file only costs the tab list; the workspaces themselves are untouched.
        tabs_.clear();
        recent_.clear();
        active_ = -1;
    }
}

void SessionStore::save() const {
    if (file_.empty()) return;
    json tabs = json::array(), recent = json::array();
    for (const auto& path : tabs_) tabs.push_back(path.string());
    for (const auto& path : recent_) recent.push_back(path.string());
    json root = {
        {"version", 1}, {"tabs", tabs}, {"recent", recent},
        {"active", active_ >= 0 ? tabs_[static_cast<std::size_t>(active_)].string() : std::string()}
    };
    if (interface_zoom) root["interface_zoom"] = *interface_zoom;
    if (editor_zoom) root["editor_zoom"] = *editor_zoom;
    if (privacy_seen) root["privacy_seen"] = true;
    write_file(file_, root.dump(2) + "\n");
}

int SessionStore::find(const fs::path& root) const {
    const auto path = normalized(root);
    const auto found = std::find(tabs_.begin(), tabs_.end(), path);
    return found == tabs_.end() ? -1 : static_cast<int>(found - tabs_.begin());
}

int SessionStore::open(const fs::path& root) {
    const auto path = normalized(root);
    int index = find(path);
    if (index < 0) {
        if (tabs_.size() >= max_tabs) return -1;
        index = active_ < 0 ? static_cast<int>(tabs_.size()) : active_ + 1;
        tabs_.insert(tabs_.begin() + index, path);
    }
    active_ = index;
    remember(path);
    return index;
}

void SessionStore::remember(const fs::path& path) {
    recent_.erase(std::remove(recent_.begin(), recent_.end(), path), recent_.end());
    recent_.insert(recent_.begin(), path);
    if (recent_.size() > max_recent) recent_.resize(max_recent);
}

int SessionStore::close(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.size()) || tabs_.size() < 2) return -1;
    // A closed workspace is the one most likely to be reopened.
    remember(fs::path(tabs_[static_cast<std::size_t>(index)]));
    tabs_.erase(tabs_.begin() + index);
    if (index < active_ || (index == active_ && active_ > 0)) --active_;
    return active_;
}

void SessionStore::activate(int index) {
    if (index >= 0 && index < static_cast<int>(tabs_.size())) active_ = index;
}

void SessionStore::move(int from, int to) {
    const int count = static_cast<int>(tabs_.size());
    if (from < 0 || to < 0 || from >= count || to >= count || from == to) return;
    auto path = std::move(tabs_[static_cast<std::size_t>(from)]);
    tabs_.erase(tabs_.begin() + from);
    tabs_.insert(tabs_.begin() + to, std::move(path));
    if (active_ == from) active_ = to;
    else if (from < active_ && to >= active_) --active_;
    else if (from > active_ && to <= active_) ++active_;
}

void SessionStore::forget(const fs::path& root) {
    const auto path = normalize(root);
    recent_.erase(std::remove(recent_.begin(), recent_.end(), path), recent_.end());
}

std::vector<fs::path> SessionStore::recent() const {
    std::vector<fs::path> paths;
    for (const auto& path : recent_) {
        if (find(path) < 0 && is_folder(path)) paths.push_back(path);
    }
    return paths;
}

} // namespace stellar
