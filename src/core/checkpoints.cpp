#include "checkpoints.hpp"

#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>

namespace fs = std::filesystem;

namespace stellar {

bool ignored_directory(const fs::path& path) {
    const auto name = path.filename().string();
    return name == ".git" || name == ".stellar" || name == "build" || name == "node_modules" ||
        name == "dist" || name == "out" || name == "target" || name == ".next" || name == ".cache" ||
        name == ".venv" || name == "venv" || name == "__pycache__";
}

// Executables, object files and archives produced by builds. They are rebuilt rather than reviewed,
// and a compiled binary otherwise appears in Review as an unreadable "changed file".
bool compiled_artifact(const fs::path& path) {
    const auto extension = path.extension().string();
    static const char* extensions[] = {".o", ".obj", ".a", ".so", ".dylib", ".dll", ".exe", ".lib", ".pyc", ".class", ".wasm"};
    for (const auto* candidate : extensions) {
        if (extension == candidate) return true;
    }
    std::ifstream input(path, std::ios::binary);
    unsigned char magic[4] = {};
    if (!input.read(reinterpret_cast<char*>(magic), sizeof(magic))) return false;
    const auto is = [&](unsigned char a, unsigned char b, unsigned char c, unsigned char d) {
        return magic[0] == a && magic[1] == b && magic[2] == c && magic[3] == d;
    };
    return is(0x7F, 'E', 'L', 'F') ||                                  // ELF
        is(0xCF, 0xFA, 0xED, 0xFE) || is(0xCE, 0xFA, 0xED, 0xFE) ||    // Mach-O, little-endian
        is(0xFE, 0xED, 0xFA, 0xCF) || is(0xFE, 0xED, 0xFA, 0xCE) ||    // Mach-O, big-endian
        is(0xCA, 0xFE, 0xBA, 0xBE);                                     // universal Mach-O
}

namespace {

constexpr std::uintmax_t max_file_size = 2 * 1024 * 1024;
constexpr std::uintmax_t max_snapshot_size = 128 * 1024 * 1024;
constexpr size_t max_snapshot_files = 12'000;

struct WorkspaceScan {
    std::map<std::string, fs::path> files;
    bool partial = false;
};

WorkspaceScan scan_workspace(const fs::path& root) {
    WorkspaceScan result;
    std::error_code error;
    fs::recursive_directory_iterator iterator(root, fs::directory_options::skip_permission_denied, error);
    const fs::recursive_directory_iterator end;
    std::uintmax_t total_size = 0;
    while (iterator != end) {
        if (error) {
            result.partial = true;
            error.clear();
            iterator.increment(error);
            continue;
        }
        const auto& entry = *iterator;
        if (entry.is_directory()) {
            if (ignored_directory(entry.path())) iterator.disable_recursion_pending();
        } else if (entry.is_regular_file() && !entry.is_symlink() && !compiled_artifact(entry.path())) {
            const auto size = entry.file_size(error);
            if (error) {
                result.partial = true;
                error.clear();
            } else if (size > max_file_size) {
                result.partial = true;
            } else if (total_size + size > max_snapshot_size || result.files.size() >= max_snapshot_files) {
                // Full: a large workspace is not walked to its end for files that cannot enter.
                result.partial = true;
                break;
            } else {
                auto relative = fs::relative(entry.path(), root, error).generic_string();
                if (error) {
                    result.partial = true;
                    error.clear();
                } else {
                    total_size += size;
                    result.files.emplace(std::move(relative), entry.path());
                }
            }
        }
        iterator.increment(error);
    }
    return result;
}

std::string valid_relative(const std::string& value) {
    const fs::path path(value);
    if (path.empty() || path.is_absolute()) throw std::runtime_error("Checkpoint contains an invalid file path");
    for (const auto& part : path) {
        if (part == "..") throw std::runtime_error("Checkpoint file path escapes the workspace");
    }
    return path.lexically_normal().generic_string();
}

bool contained(const fs::path& root, const fs::path& candidate) {
    return candidate == root || std::mismatch(root.begin(), root.end(), candidate.begin()).first == root.end();
}

fs::path workspace_file(const fs::path& root, const std::string& relative) {
    const auto canonical_root = fs::weakly_canonical(root);
    const auto candidate = fs::weakly_canonical(root / fs::path(valid_relative(relative)));
    if (!contained(canonical_root, candidate)) throw std::runtime_error("Checkpoint file path escapes the workspace");
    return candidate;
}

std::vector<CheckpointChange> read_changes(const nlohmann::json& data) {
    std::vector<CheckpointChange> changes;
    for (const auto& item : data.at("changes")) {
        const auto kind = item.at("kind").get<std::string>();
        changes.push_back({valid_relative(item.at("path").get<std::string>()),
            kind == "added" ? CheckpointChangeKind::Added
                : kind == "deleted" ? CheckpointChangeKind::Deleted : CheckpointChangeKind::Modified});
    }
    return changes;
}

std::vector<VerificationCheck> read_checks(const nlohmann::json& data) {
    std::vector<VerificationCheck> checks;
    if (!data.contains("checks")) return checks;
    for (const auto& item : data.at("checks")) {
        const auto status = item.value("status", "failed");
        checks.push_back({item.value("id", ""), item.at("command").get<std::string>(), item.value("kind", "test"),
            status == "passed" ? VerificationStatus::Passed
                : status == "running" ? VerificationStatus::Running : VerificationStatus::Failed,
            item.value("output", "")});
    }
    return checks;
}

const char* change_kind(CheckpointChangeKind kind) {
    switch (kind) {
    case CheckpointChangeKind::Added: return "added";
    case CheckpointChangeKind::Modified: return "modified";
    case CheckpointChangeKind::Deleted: return "deleted";
    }
    return "modified";
}

bool binary(const std::string& content) {
    return content.find('\0') != std::string::npos;
}

std::string shell_quote(const std::string& value) {
    std::string result = "'";
    for (const char c : value) {
        if (c == '\'') result += "'\\''";
        else result.push_back(c);
    }
    return result + "'";
}

void apply_patch(const fs::path& root, const fs::path& patch, bool reverse) {
    const auto command = "git -C " + shell_quote(root.string()) + " apply " + (reverse ? "-R " : "") +
        "--whitespace=nowarn " + shell_quote(patch.string());
    if (std::system((command + " --check >/dev/null 2>&1").c_str()) != 0) {
        throw std::runtime_error("Selected hunks conflict with the current files");
    }
    if (std::system((command + " >/dev/null 2>&1").c_str()) != 0) {
        throw std::runtime_error("Selected hunks could not be applied");
    }
}

} // namespace

CheckpointStore::CheckpointStore(fs::path workspace)
    : root_(fs::absolute(std::move(workspace)).lexically_normal()), storage_(root_ / ".stellar" / "checkpoints") {}

fs::path CheckpointStore::directory(const std::string& id) const {
    if (id.empty() || id.find_first_of("/\\") != std::string::npos || id == "." || id == "..") {
        throw std::runtime_error("Invalid checkpoint identifier");
    }
    return storage_ / id;
}

void CheckpointStore::load() {
    checkpoints_.clear();
    std::error_code error;
    if (!fs::is_directory(storage_, error)) return;
    for (const auto& entry : fs::directory_iterator(storage_, error)) {
        if (!entry.is_directory()) continue;
        const auto manifest = entry.path() / "checkpoint.json";
        if (!fs::is_regular_file(manifest, error)) continue;
        const auto data = nlohmann::json::parse(read_file(manifest));
        TaskCheckpoint checkpoint;
        checkpoint.id = data.at("id").get<std::string>();
        if (directory(checkpoint.id) != entry.path()) throw std::runtime_error("Checkpoint identifier does not match its directory");
        checkpoint.title = data.at("title").get<std::string>();
        checkpoint.status = data.value("status", "complete");
        checkpoint.created_at = data.value("created_at", std::int64_t{0});
        checkpoint.finished_at = data.value("finished_at", std::int64_t{0});
        checkpoint.partial = data.value("partial", false);
        if (data.contains("applied_hunks")) checkpoint.applied_hunks = data.at("applied_hunks").get<std::vector<std::string>>();
        checkpoint.changes = read_changes(data);
        checkpoint.checks = read_checks(data);
        if (data.contains("kept")) checkpoint.kept = data.at("kept").get<std::vector<std::string>>();
        if (data.contains("comments")) {
            for (const auto& item : data.at("comments")) {
                checkpoint.comments.push_back({item.value("path", ""), item.value("before", false), item.value("line", 0),
                                               item.value("code", ""), item.value("text", "")});
            }
        }
        if (checkpoint.status != "recording" && (!checkpoint.changes.empty() || !checkpoint.checks.empty())) {
            checkpoints_.push_back(std::move(checkpoint));
        }
    }
    std::sort(checkpoints_.begin(), checkpoints_.end(), [](const auto& a, const auto& b) {
        return a.created_at > b.created_at;
    });
}

void CheckpointStore::save(const TaskCheckpoint& checkpoint) const {
    nlohmann::json changes = nlohmann::json::array();
    for (const auto& change : checkpoint.changes) {
        changes.push_back({{"path", change.path}, {"kind", change_kind(change.kind)}});
    }
    nlohmann::json checks = nlohmann::json::array();
    for (const auto& check : checkpoint.checks) {
        checks.push_back({{"id", check.id}, {"command", check.command}, {"kind", check.kind},
            {"status", verification_status_name(check.status)}, {"output", check.output}});
    }
    nlohmann::json comments = nlohmann::json::array();
    for (const auto& comment : checkpoint.comments) {
        comments.push_back({{"path", comment.path}, {"before", comment.before}, {"line", comment.line},
                            {"code", comment.code}, {"text", comment.text}});
    }
    const nlohmann::json data = {
        {"kept", checkpoint.kept}, {"comments", std::move(comments)},
        {"version", 1}, {"id", checkpoint.id}, {"title", checkpoint.title}, {"status", checkpoint.status},
        {"created_at", checkpoint.created_at}, {"finished_at", checkpoint.finished_at},
        {"partial", checkpoint.partial}, {"applied_hunks", checkpoint.applied_hunks}, {"changes", std::move(changes)}, {"checks", std::move(checks)}
    };
    write_file(directory(checkpoint.id) / "checkpoint.json", data.dump(2) + "\n");
}

std::string CheckpointStore::begin(const std::string& title) {
    static int sequence = 0;
    fs::create_directories(storage_);
    std::string id;
    do {
        id = "run-" + std::to_string(std::time(nullptr)) + "-" + std::to_string(++sequence);
    } while (fs::exists(directory(id)));

    TaskCheckpoint checkpoint;
    checkpoint.id = id;
    checkpoint.title = title.empty() ? "Agent task" : title;
    checkpoint.status = "recording";
    checkpoint.created_at = std::time(nullptr);
    const auto dir = directory(id);
    try {
        const auto scan = scan_workspace(root_);
        checkpoint.partial = scan.partial;
        for (const auto& [relative, source] : scan.files) {
            const auto destination = dir / "before" / fs::path(relative);
            fs::create_directories(destination.parent_path());
            fs::copy_file(source, destination, fs::copy_options::none);
        }
        save(checkpoint);
    } catch (...) {
        std::error_code error;
        fs::remove_all(dir, error);
        throw;
    }
    return id;
}

TaskCheckpoint CheckpointStore::finish(const std::string& id, const std::string& status,
                                       const std::vector<VerificationCheck>& checks) {
    const auto dir = directory(id);
    const auto manifest = dir / "checkpoint.json";
    if (!fs::is_regular_file(manifest)) throw std::runtime_error("Checkpoint is no longer available");
    const auto data = nlohmann::json::parse(read_file(manifest));
    TaskCheckpoint checkpoint;
    checkpoint.id = id;
    checkpoint.title = data.at("title").get<std::string>();
    checkpoint.status = status;
    checkpoint.created_at = data.value("created_at", std::int64_t{0});
    checkpoint.finished_at = std::time(nullptr);
    checkpoint.partial = data.value("partial", false);
    checkpoint.checks = checks;
    try { record_step(id, "", ""); } catch (const std::exception&) {}   // what no tool accounted for

    WorkspaceScan before_scan;
    if (fs::is_directory(dir / "before")) {
        for (const auto& entry : fs::recursive_directory_iterator(dir / "before")) {
            if (entry.is_regular_file()) {
                before_scan.files[fs::relative(entry.path(), dir / "before").generic_string()] = entry.path();
            }
        }
    }
    const auto after_scan = scan_workspace(root_);
    checkpoint.partial = checkpoint.partial || after_scan.partial;
    std::set<std::string> changed;
    for (const auto& [relative, current] : after_scan.files) {
        const auto before = before_scan.files.find(relative);
        if (before == before_scan.files.end() || read_file(before->second) != read_file(current)) {
            changed.insert(relative);
            checkpoint.changes.push_back({relative, before == before_scan.files.end() ? CheckpointChangeKind::Added : CheckpointChangeKind::Modified});
        }
    }
    for (const auto& [relative, before] : before_scan.files) {
        if (!after_scan.files.count(relative)) {
            changed.insert(relative);
            checkpoint.changes.push_back({relative, CheckpointChangeKind::Deleted});
        }
    }
    std::sort(checkpoint.changes.begin(), checkpoint.changes.end(), [](const auto& a, const auto& b) {
        return a.path < b.path;
    });

    if (checkpoint.changes.empty() && checkpoint.checks.empty()) {
        fs::remove_all(dir);
        checkpoints_.erase(std::remove_if(checkpoints_.begin(), checkpoints_.end(), [&](const auto& item) {
            return item.id == id;
        }), checkpoints_.end());
        return checkpoint;
    }

    // The steps need where their files started from, also those that ended as they began.
    for (const auto& path : step_files(id)) changed.insert(path);
    for (const auto& change : checkpoint.changes) {
        if (change.kind == CheckpointChangeKind::Deleted) continue;
        const auto source = workspace_file(root_, change.path);
        const auto destination = dir / "after" / fs::path(change.path);
        fs::create_directories(destination.parent_path());
        fs::copy_file(source, destination, fs::copy_options::overwrite_existing);
    }
    for (const auto& [relative, before] : before_scan.files) {
        if (!changed.count(relative)) fs::remove(before);
    }
    save(checkpoint);
    const auto existing = std::find_if(checkpoints_.begin(), checkpoints_.end(), [&](const auto& item) {
        return item.id == id;
    });
    if (existing == checkpoints_.end()) checkpoints_.push_back(checkpoint);
    else *existing = checkpoint;
    std::sort(checkpoints_.begin(), checkpoints_.end(), [](const auto& a, const auto& b) {
        return a.created_at > b.created_at;
    });
    return checkpoint;
}

const TaskCheckpoint* CheckpointStore::find(const std::string& id) const {
    const auto found = std::find_if(checkpoints_.begin(), checkpoints_.end(), [&](const auto& checkpoint) {
        return checkpoint.id == id;
    });
    return found == checkpoints_.end() ? nullptr : &*found;
}

const std::vector<TaskCheckpoint>& CheckpointStore::checkpoints() const { return checkpoints_; }

std::string CheckpointStore::diff(const std::string& id, const std::string& relative) const {
    const auto* checkpoint = find(id);
    if (!checkpoint) throw std::runtime_error("Checkpoint not found");
    const auto normalized = valid_relative(relative);
    const auto change = std::find_if(checkpoint->changes.begin(), checkpoint->changes.end(), [&](const auto& item) {
        return item.path == normalized;
    });
    if (change == checkpoint->changes.end()) throw std::runtime_error("File is not part of this checkpoint");
    const auto dir = directory(id);
    const auto before_path = dir / "before" / fs::path(normalized);
    const auto after_path = dir / "after" / fs::path(normalized);
    const auto before = fs::is_regular_file(before_path) ? read_file(before_path) : "";
    const auto after = fs::is_regular_file(after_path) ? read_file(after_path) : "";
    if (binary(before) || binary(after)) return "Binary file changed; no text diff is available.\n";
    // Only the changes, each with three lines around it: a few lines changed in a long file read
    // as those lines, and each hunk can be restored on its own.
    const auto from = change->kind == CheckpointChangeKind::Added ? std::string("/dev/null") : "a/" + normalized;
    const auto to = change->kind == CheckpointChangeKind::Deleted ? std::string("/dev/null") : "b/" + normalized;
    return "--- " + from + "\n+++ " + to + "\n" + Workspace::unified_diff(before, after);
}

void CheckpointStore::update_check(const std::string& id, const VerificationCheck& check) {
    const auto checkpoint = std::find_if(checkpoints_.begin(), checkpoints_.end(), [&](const auto& item) {
        return item.id == id;
    });
    if (checkpoint == checkpoints_.end()) throw std::runtime_error("Checkpoint not found");
    const auto existing = std::find_if(checkpoint->checks.begin(), checkpoint->checks.end(), [&](const auto& item) {
        return item.id == check.id;
    });
    if (existing == checkpoint->checks.end()) throw std::runtime_error("Verification check not found");
    *existing = check;
    save(*checkpoint);
}

std::vector<DiffFile> CheckpointStore::hunks(const std::string& id) const {
    const auto* checkpoint = find(id);
    if (!checkpoint) throw std::runtime_error("Checkpoint not found");
    std::vector<DiffFile> result;
    for (const auto& change : checkpoint->changes) {
        const auto normalized = valid_relative(change.path);
        const auto difference = diff(id, normalized);
        if (difference.find("Binary file changed") == 0) continue;
        std::string metadata;
        if (change.kind == CheckpointChangeKind::Added) metadata = "new file mode 100644\n";
        else if (change.kind == CheckpointChangeKind::Deleted) metadata = "deleted file mode 100644\n";
        const auto text = "diff --git a/" + normalized + " b/" + normalized + "\n" + metadata + difference;
        auto parsed = parse_unified_diff(text);
        for (auto& file : parsed) {
            file.hunks.erase(std::remove_if(file.hunks.begin(), file.hunks.end(), [&](const auto& hunk) {
                return std::find(checkpoint->applied_hunks.begin(), checkpoint->applied_hunks.end(), hunk.id) != checkpoint->applied_hunks.end();
            }), file.hunks.end());
        }
        result.insert(result.end(), parsed.begin(), parsed.end());
    }
    return result;
}

void CheckpointStore::restore_hunks(const std::string& id, const std::vector<std::string>& hunk_ids) {
    const auto* checkpoint = find(id);
    if (!checkpoint) throw std::runtime_error("Checkpoint not found");
    const auto files = hunks(id);
    const auto selected_patch = build_patch(files, hunk_ids);
    if (selected_patch.empty()) throw std::runtime_error("Select at least one text hunk to restore");
    const auto dir = directory(id);
    std::set<std::string> paths;
    for (const auto& file : files) {
        for (const auto& hunk : file.hunks) {
            if (std::find(hunk_ids.begin(), hunk_ids.end(), hunk.id) != hunk_ids.end()) paths.insert(file.path);
        }
    }
    for (const auto& path : paths) {
        const auto normalized = valid_relative(path);
        const auto current_path = workspace_file(root_, normalized);
        const auto after_path = dir / "after" / fs::path(normalized);
        if (!fs::is_regular_file(after_path)) {
            if (fs::exists(current_path)) throw std::runtime_error("Cannot restore " + normalized + ": the file was recreated after this run");
        } else if (!fs::is_regular_file(current_path) || read_file(after_path) != read_file(current_path)) {
            throw std::runtime_error("Cannot restore " + normalized + ": the file changed after this run");
        }
    }
    const auto patch_path = dir / "restore-hunks.patch";
    write_file(patch_path, selected_patch);
    apply_patch(root_, patch_path, true);
    auto restored = *checkpoint;
    for (const auto& hunk_id : hunk_ids) {
        if (std::find(restored.applied_hunks.begin(), restored.applied_hunks.end(), hunk_id) == restored.applied_hunks.end()) {
            restored.applied_hunks.push_back(hunk_id);
        }
    }
    restored.status = "partially-restored";
    restored.finished_at = std::time(nullptr);
    save(restored);
    const auto existing = std::find_if(checkpoints_.begin(), checkpoints_.end(), [&](const auto& item) {
        return item.id == id;
    });
    *existing = std::move(restored);
}

void CheckpointStore::restore(const std::string& id) {
    const auto* checkpoint = find(id);
    if (!checkpoint) throw std::runtime_error("Checkpoint not found");
    if (checkpoint->status == "restored") throw std::runtime_error("This task has already been restored");
    const auto dir = directory(id);
    if (!checkpoint->applied_hunks.empty()) {
        const auto files = hunks(id);
        std::vector<std::string> remaining;
        for (const auto& file : files) for (const auto& hunk : file.hunks) remaining.push_back(hunk.id);
        if (!remaining.empty()) restore_hunks(id, remaining);
        auto restored = *find(id);
        restored.status = "restored";
        restored.finished_at = std::time(nullptr);
        save(restored);
        const auto existing = std::find_if(checkpoints_.begin(), checkpoints_.end(), [&](const auto& item) {
            return item.id == id;
        });
        *existing = std::move(restored);
        return;
    }

    for (const auto& change : checkpoint->changes) {
        const auto current_path = workspace_file(root_, change.path);
        const auto after_path = dir / "after" / fs::path(change.path);
        if (change.kind == CheckpointChangeKind::Deleted) {
            if (fs::exists(current_path)) throw std::runtime_error("Cannot restore " + change.path + ": the file was recreated after this run");
        } else {
            if (!fs::is_regular_file(after_path) || !fs::is_regular_file(current_path) ||
                read_file(after_path) != read_file(current_path)) {
                throw std::runtime_error("Cannot restore " + change.path + ": the file changed after this run");
            }
        }
    }

    std::vector<CheckpointChange> applied;
    try {
        for (const auto& change : checkpoint->changes) {
            const auto current_path = workspace_file(root_, change.path);
            if (change.kind == CheckpointChangeKind::Added) {
                fs::remove(current_path);
            } else {
                const auto before_path = dir / "before" / fs::path(change.path);
                if (!fs::is_regular_file(before_path)) throw std::runtime_error("Checkpoint content is missing for " + change.path);
                write_file(current_path, read_file(before_path));
            }
            applied.push_back(change);
        }
    } catch (...) {
        for (const auto& change : applied) {
            const auto current_path = workspace_file(root_, change.path);
            std::error_code error;
            if (change.kind == CheckpointChangeKind::Deleted) {
                fs::remove(current_path, error);
            } else {
                const auto after_path = dir / "after" / fs::path(change.path);
                if (fs::is_regular_file(after_path)) write_file(current_path, read_file(after_path));
            }
        }
        throw;
    }

    auto restored = *checkpoint;
    restored.status = "restored";
    restored.finished_at = std::time(nullptr);
    save(restored);
    const auto existing = std::find_if(checkpoints_.begin(), checkpoints_.end(), [&](const auto& item) {
        return item.id == id;
    });
    *existing = std::move(restored);
}

namespace {

// Lines with their line ends, so putting them together again gives the same text.
std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    for (size_t at = 0; at < text.size();) {
        const auto end = text.find('\n', at);
        const auto next = end == std::string::npos ? text.size() : end + 1;
        lines.push_back(text.substr(at, next - at));
        at = next;
    }
    return lines;
}

std::string join_lines(const std::vector<std::string>& lines) {
    std::string text;
    for (const auto& line : lines) text += line;
    return text;
}

using Lines = std::vector<std::string>;

Lines slice(const Lines& lines, size_t from, size_t count) {
    from = std::min(from, lines.size());
    return Lines(lines.begin() + static_cast<std::ptrdiff_t>(from), lines.begin() + static_cast<std::ptrdiff_t>(std::min(lines.size(), from + count)));
}

void replace_lines(Lines& lines, size_t from, size_t count, const Lines& with) {
    // A last line without its end cannot have another after it.
    const auto at = lines.begin() + static_cast<std::ptrdiff_t>(from);
    lines.erase(at, at + static_cast<std::ptrdiff_t>(count));
    lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(from), with.begin(), with.end());
    for (size_t i = 0; i + 1 < lines.size(); ++i) if (lines[i].empty() || lines[i].back() != '\n') lines[i] += '\n';
}

// First line (from 0) of a side of a span: with nothing on that side, the place the lines go.
size_t first_line(int line, int count) { return static_cast<size_t>(std::max(0, count > 0 ? line - 1 : line)); }

std::optional<std::string> read_if(const fs::path& path) {
    if (!fs::is_regular_file(path)) return std::nullopt;
    return read_file(path);
}

void write_or_remove(const fs::path& path, const std::optional<std::string>& content) {
    if (!content) {
        fs::remove(path);
        return;
    }
    std::error_code error;
    const auto mode = fs::status(path, error).permissions();
    const bool existed = !error && fs::is_regular_file(path);
    fs::create_directories(path.parent_path());
    write_file(path, *content);
    if (existed) fs::permissions(path, mode, error);   // a script stays executable
}

} // namespace

TaskCheckpoint& CheckpointStore::editable(const std::string& id) {
    const auto found = std::find_if(checkpoints_.begin(), checkpoints_.end(), [&](const auto& item) { return item.id == id; });
    if (found == checkpoints_.end()) throw std::runtime_error("Checkpoint not found");
    return *found;
}

CheckpointStore::Texts CheckpointStore::texts(const std::string& id, const std::string& relative) const {
    if (!find(id)) throw std::runtime_error("Checkpoint not found");
    const auto normalized = valid_relative(relative);
    const auto dir = directory(id);
    Texts result;
    result.before = read_if(dir / "before" / fs::path(normalized)).value_or("");
    result.after = read_if(dir / "after" / fs::path(normalized)).value_or("");
    result.binary = binary(result.before) || binary(result.after);
    return result;
}

// Lines `from` (from 0) to `from + count` of a text, with their line ends: what joining those of
// split_lines gives, without making a string of every line of the file for each change named.
static std::string lines_of(const std::string& text, size_t from, size_t count) {
    size_t at = 0;
    const auto skip = [&](size_t lines) {
        for (; lines > 0 && at < text.size(); --lines) {
            const auto end = text.find('\n', at);
            at = end == std::string::npos ? text.size() : end + 1;
        }
    };
    skip(from);
    const auto start = at;
    skip(count);
    return text.substr(start, at - start);
}

std::string CheckpointStore::change_key(const std::string& relative, const Texts& texts, const ChangeSpan& span) {
    const auto from = first_line(span.right_line, span.right_count);
    // The line above tells apart two changes that say the same.
    std::string said = relative + "\n" + (from > 0 ? lines_of(texts.after, from - 1, 1) : "") + "\x01";
    said += lines_of(texts.before, first_line(span.left_line, span.left_count), static_cast<size_t>(span.left_count)) + "\x01";
    said += lines_of(texts.after, from, static_cast<size_t>(span.right_count));
    std::uint64_t hash = 1469598103934665603ULL;
    for (const unsigned char c : said) hash = (hash ^ c) * 1099511628211ULL;
    char text[17];
    std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(hash));
    return text;
}

void CheckpointStore::set_after(const std::string& id, const std::string& relative, const std::string& text) {
    auto& checkpoint = editable(id);
    const auto normalized = valid_relative(relative);
    const auto dir = directory(id);
    const auto before = read_if(dir / "before" / fs::path(normalized));
    const bool gone = !before && text.empty();
    write_or_remove(dir / "after" / fs::path(normalized), gone ? std::nullopt : std::optional<std::string>(text));
    const auto change = std::find_if(checkpoint.changes.begin(), checkpoint.changes.end(), [&](const auto& item) { return item.path == normalized; });
    const bool same = gone || (before && *before == text);
    if (same && change != checkpoint.changes.end()) checkpoint.changes.erase(change);
    else if (!same && change == checkpoint.changes.end()) checkpoint.changes.push_back({normalized, before ? CheckpointChangeKind::Modified : CheckpointChangeKind::Added});
    if (checkpoint.changes.empty()) checkpoint.status = "restored";
    else if (same) checkpoint.status = "partially-restored";
    save(checkpoint);
}

void CheckpointStore::undo_change(const std::string& id, const std::string& relative, const ChangeSpan& span) {
    auto& checkpoint = editable(id);
    const auto normalized = valid_relative(relative);
    const auto change = std::find_if(checkpoint.changes.begin(), checkpoint.changes.end(), [&](const auto& item) { return item.path == normalized; });
    if (change == checkpoint.changes.end()) throw std::runtime_error("File is not part of this checkpoint");
    const auto dir = directory(id);
    const auto before_path = dir / "before" / fs::path(normalized), after_path = dir / "after" / fs::path(normalized);
    const auto file_path = workspace_file(root_, normalized);
    const auto before = read_if(before_path), after = read_if(after_path), file = read_if(file_path);
    if (before && binary(*before)) throw std::runtime_error("A binary file can only be restored whole");
    const bool untouched = file == after;
    if (!untouched && (!file || !after)) throw std::runtime_error("Cannot undo in " + normalized + ": the file was added or removed after this run");

    const auto old_lines = split_lines(before.value_or("")), new_lines = split_lines(after.value_or(""));
    const auto left = first_line(span.left_line, span.left_count), right = first_line(span.right_line, span.right_count);
    const auto left_count = static_cast<size_t>(std::max(0, span.left_count)), right_count = static_cast<size_t>(std::max(0, span.right_count));
    if (left + left_count > old_lines.size() || right + right_count > new_lines.size()) throw std::runtime_error("That change is no longer in the diff");
    const auto back = slice(old_lines, left, left_count);
    auto undone_after = new_lines;
    replace_lines(undone_after, right, right_count, back);
    auto undone_file = undone_after;
    if (!untouched) {
        // The file moved on: find the change's lines with up to three lines around them, in one place only.
        constexpr size_t kAround = 3;
        const size_t above = std::min(right, kAround);
        const auto needle = slice(new_lines, right - above, above + right_count + kAround);
        undone_file = split_lines(*file);
        std::vector<size_t> places;
        for (size_t at = 0; at + needle.size() <= undone_file.size() && places.size() < 2; ++at) {
            if (std::equal(needle.begin(), needle.end(), undone_file.begin() + static_cast<std::ptrdiff_t>(at))) places.push_back(at);
        }
        if (needle.empty() || places.size() != 1) throw std::runtime_error("Cannot undo in " + normalized + ": these lines changed after this run");
        replace_lines(undone_file, places.front() + above, right_count, back);
    }

    // An undone file that did not exist before goes; one that is back to what it was leaves the diff.
    const auto settled = [&](const std::vector<std::string>& lines) -> std::optional<std::string> {
        auto text = join_lines(lines);
        if (!before && text.empty()) return std::nullopt;
        return text;
    };
    Undone record{id, normalized, file, after, std::nullopt, checkpoint.status, checkpoint.changes, checkpoint.comments};
    const auto next_file = settled(undone_file), next_after = settled(undone_after);
    if (next_file && !file && before) {
        fs::create_directories(file_path.parent_path());
        fs::copy_file(before_path, file_path, fs::copy_options::overwrite_existing);   // with its permissions
    }
    write_or_remove(file_path, next_file);
    write_or_remove(after_path, next_after);
    record.left = next_file;
    if (next_after == before) checkpoint.changes.erase(change);
    else if (change->kind == CheckpointChangeKind::Deleted) change->kind = CheckpointChangeKind::Modified;
    checkpoint.status = checkpoint.changes.empty() ? "restored" : "partially-restored";
    // Comments further down the new file stay on their lines.
    for (auto& comment : checkpoint.comments) {
        if (comment.path == normalized && !comment.before && comment.line > static_cast<int>(right + right_count)) comment.line += static_cast<int>(left_count) - static_cast<int>(right_count);
    }
    undone_.push_back(std::move(record));
    save(checkpoint);
}

bool CheckpointStore::redo_change() {
    if (undone_.empty()) return false;
    const auto record = std::move(undone_.back());
    undone_.pop_back();
    auto& checkpoint = editable(record.id);
    const auto file_path = workspace_file(root_, record.path);
    if (read_if(file_path) != record.left) return false;
    write_or_remove(file_path, record.file);
    write_or_remove(directory(record.id) / "after" / fs::path(record.path), record.after);
    checkpoint.status = record.status;
    checkpoint.changes = record.changes;
    checkpoint.comments = record.comments;
    save(checkpoint);
    return true;
}

void CheckpointStore::set_kept(const std::string& id, std::vector<std::string> keys) {
    auto& checkpoint = editable(id);
    checkpoint.kept = std::move(keys);
    save(checkpoint);
}

void CheckpointStore::set_comments(const std::string& id, std::vector<ReviewComment> comments) {
    auto& checkpoint = editable(id);
    checkpoint.comments = std::move(comments);
    save(checkpoint);
}

// ---- The steps of a run

CheckpointStore::Recording& CheckpointStore::recording(const std::string& id) const {
    const auto found = recordings_.find(id);
    if (found != recordings_.end()) return found->second;
    auto& entry = recordings_[id];
    const auto file = directory(id) / "steps.json";
    if (!fs::is_regular_file(file)) return entry;
    try {
        const auto data = nlohmann::json::parse(read_file(file));
        for (const auto& item : data.at("steps")) {
            entry.steps.push_back({item.value("tool", ""), item.value("detail", ""), item.value("at", std::int64_t{0}), read_changes(item)});
        }
    } catch (const std::exception&) {
        entry.steps.clear();
    }
    return entry;
}

const std::vector<CheckpointStep>& CheckpointStore::steps(const std::string& id) const { return recording(id).steps; }

std::vector<std::string> CheckpointStore::step_files(const std::string& id) const {
    std::vector<std::string> files;
    for (const auto& step : recording(id).steps) {
        for (const auto& change : step.changes) if (std::find(files.begin(), files.end(), change.path) == files.end()) files.push_back(change.path);
    }
    return files;
}

std::optional<std::string> CheckpointStore::text_at(const std::string& id, size_t step, const std::string& relative) const {
    const auto normalized = valid_relative(relative);
    const auto& steps = recording(id).steps;
    for (size_t at = std::min(step, steps.size()); at > 0; --at) {
        const auto& changes = steps[at - 1].changes;
        const auto change = std::find_if(changes.begin(), changes.end(), [&](const auto& item) { return item.path == normalized; });
        if (change == changes.end()) continue;
        if (change->kind == CheckpointChangeKind::Deleted) return std::nullopt;
        return read_if(directory(id) / "steps" / std::to_string(at) / fs::path(normalized));
    }
    return read_if(directory(id) / "before" / fs::path(normalized));
}

bool CheckpointStore::record_step(const std::string& id, const std::string& tool, const std::string& detail, const std::string& path) {
    const auto dir = directory(id);
    const auto manifest = dir / "checkpoint.json";
    if (!fs::is_regular_file(manifest)) return false;
    auto& entry = recording(id);
    std::error_code error;
    if (!entry.ready) {
        entry.ready = true;
        if (fs::is_directory(dir / "before", error)) {
            for (const auto& file : fs::recursive_directory_iterator(dir / "before", error)) {
                if (file.is_regular_file()) entry.known.insert(fs::relative(file.path(), dir / "before").generic_string());
            }
        }
        for (const auto& step : entry.steps) {
            for (const auto& change : step.changes) {
                if (change.kind == CheckpointChangeKind::Deleted) entry.known.erase(change.path);
                else entry.known.insert(change.path);
            }
        }
        entry.seen = fs::last_write_time(entry.steps.empty() ? manifest : dir / "steps.json", error);
    }

    // What may have changed: everything written since the last step, by any means. In a workspace
    // too large to look through after each tool, the file the tool named and those already touched.
    const auto started = std::chrono::steady_clock::now();
    const auto now = fs::file_time_type::clock::now();
    std::set<std::string> candidates;
    bool whole = !entry.slow || tool.empty();
    std::set<std::string> there;
    if (whole) {
        // (file times are coarse on some file systems: a file written in the same instant is looked at again)
        const auto since = entry.seen - std::chrono::seconds(2);
        fs::recursive_directory_iterator iterator(root_, fs::directory_options::skip_permission_denied, error);
        const fs::recursive_directory_iterator end;
        size_t files = 0;
        while (iterator != end) {
            if (error) { whole = false; break; }
            const auto& file = *iterator;
            std::error_code ignored;
            if (file.is_directory(ignored)) {
                if (ignored_directory(file.path())) iterator.disable_recursion_pending();
            } else if (file.is_regular_file(ignored) && !file.is_symlink(ignored)) {
                auto relative = fs::relative(file.path(), root_, ignored).generic_string();
                if (++files > max_snapshot_files * 2) { whole = false; break; }
                if (file.last_write_time(ignored) >= since || !entry.known.count(relative)) candidates.insert(relative);
                there.insert(std::move(relative));
            }
            iterator.increment(error);
        }
        if (std::chrono::steady_clock::now() - started > std::chrono::milliseconds(120)) entry.slow = true;
    } else {
        for (const auto& file : step_files(id)) candidates.insert(file);
    }
    if (!path.empty()) {
        const auto named = fs::path(path).is_absolute() ? fs::path(path).lexically_normal() : (root_ / path).lexically_normal();
        const auto relative = named.lexically_relative(root_).generic_string();
        if (!relative.empty() && relative.rfind("..", 0) != 0 && relative.rfind(".stellar/", 0) != 0) candidates.insert(relative);
    }

    CheckpointStep step;
    step.tool = tool;
    step.detail = detail;
    const auto number = entry.steps.size() + 1;
    for (const auto& relative : candidates) {
        const auto file = root_ / fs::path(relative);
        const bool exists = fs::is_regular_file(file, error);
        if (exists && (fs::file_size(file, error) > max_file_size || compiled_artifact(file))) continue;
        const auto last = text_at(id, entry.steps.size(), relative);
        if (!exists) {
            if (last) step.changes.push_back({relative, CheckpointChangeKind::Deleted});
            continue;
        }
        // A file the snapshot left out (too large a workspace) has no "before" to compare with.
        auto content = read_file(file);
        if (last && *last == content) continue;
        step.changes.push_back({relative, last ? CheckpointChangeKind::Modified : CheckpointChangeKind::Added});
        write_file(dir / "steps" / std::to_string(number) / fs::path(relative), content);
    }
    if (whole) {
        for (const auto& relative : entry.known) {
            if (!there.count(relative) && !candidates.count(relative) && text_at(id, entry.steps.size(), relative)) step.changes.push_back({relative, CheckpointChangeKind::Deleted});
        }
    }
    entry.seen = now;
    if (step.changes.empty()) return false;
    std::sort(step.changes.begin(), step.changes.end(), [](const auto& a, const auto& b) { return a.path < b.path; });
    for (const auto& change : step.changes) {
        if (change.kind == CheckpointChangeKind::Deleted) entry.known.erase(change.path);
        else entry.known.insert(change.path);
    }
    const auto began = fs::last_write_time(dir / "before", error);
    step.at = error ? 0 : std::chrono::duration_cast<std::chrono::milliseconds>(now - began).count();
    if (!entry.steps.empty()) step.at = std::max(step.at, entry.steps.back().at);
    entry.steps.push_back(std::move(step));

    nlohmann::json steps = nlohmann::json::array();
    for (const auto& item : entry.steps) {
        nlohmann::json changes = nlohmann::json::array();
        for (const auto& change : item.changes) changes.push_back({{"path", change.path}, {"kind", change_kind(change.kind)}});
        steps.push_back({{"tool", item.tool}, {"detail", item.detail}, {"at", item.at}, {"changes", std::move(changes)}});
    }
    write_file(dir / "steps.json", nlohmann::json{{"version", 1}, {"steps", std::move(steps)}}.dump(2) + "\n");
    return true;
}

std::string CheckpointStore::rewind(const std::string& id, size_t step) {
    const auto* checkpoint = find(id);
    if (!checkpoint) throw std::runtime_error("Checkpoint not found");
    const auto title = checkpoint->title;
    const auto files = step_files(id);
    const auto last = recording(id).steps.size();
    for (const auto& path : files) {
        if (read_if(workspace_file(root_, path)) != text_at(id, last, path)) throw std::runtime_error("Cannot go back: " + path + " changed after this run");
    }
    const auto back = begin("Back to step " + std::to_string(step) + " · " + title);
    for (const auto& path : files) {
        const auto file = workspace_file(root_, path);
        const auto content = text_at(id, step, path);
        if (read_if(file) != content) write_or_remove(file, content);
    }
    finish(back, "complete");
    return back;
}

} // namespace stellar
