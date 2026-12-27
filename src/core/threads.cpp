#include "threads.hpp"

#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <map>
#include <string_view>

namespace stellar {

namespace {

nlohmann::json run_close_to_json(const ThreadRunClose& close) {
    nlohmann::json value = {
        {"stopped", close.stopped}, {"elapsed_seconds", close.elapsed_seconds}, {"steps", close.steps},
        {"changed_files", close.changed_files}, {"failed_steps", close.failed_steps},
        {"usage_reported", close.usage_reported}, {"cost_usd", close.cost_usd},
        {"input_tokens", close.input_tokens}, {"output_tokens", close.output_tokens},
        {"checkpoint_id", close.checkpoint_id}
    };
    if (close.cache_tokens > 0) value["cache_tokens"] = close.cache_tokens;
    for (const auto& file : close.files) {
        value["files"].push_back({{"path", file.path}, {"kind", std::string(1, file.kind)},
                                  {"added", file.added}, {"removed", file.removed}});
    }
    for (const auto& commit : close.commits) {
        value["commits"].push_back({{"sha", commit.sha}, {"subject", commit.subject},
                                    {"added", commit.added}, {"removed", commit.removed}});
    }
    if (!close.team_note.empty()) value["team_note"] = close.team_note;
    if (close.rating != 0) value["rating"] = close.rating;
    if (!close.feedback.empty()) value["feedback"] = close.feedback;
    if (close.transcript_end > 0) value["transcript_end"] = close.transcript_end;
    if (close.estimated_cost_usd >= 0.0) {
        value["estimated_cost_usd"] = close.estimated_cost_usd;
        value["estimate_basis"] = close.estimate_basis;
    }
    return value;
}

ThreadRunClose run_close_from_json(const nlohmann::json& value) {
    ThreadRunClose close;
    close.stopped = value.value("stopped", false);
    close.elapsed_seconds = value.value("elapsed_seconds", 0.0);
    close.steps = value.value("steps", 0);
    close.changed_files = value.value("changed_files", 0);
    close.failed_steps = value.value("failed_steps", 0);
    close.usage_reported = value.value("usage_reported", false);
    close.cost_usd = value.value("cost_usd", -1.0);
    close.input_tokens = value.value("input_tokens", 0);
    close.output_tokens = value.value("output_tokens", 0);
    close.cache_tokens = value.value("cache_tokens", 0);
    close.checkpoint_id = value.value("checkpoint_id", "");
    if (value.contains("files") && value["files"].is_array()) {
        for (const auto& item : value["files"]) {
            if (!item.is_object()) continue;
            TurnFile file;
            file.path = item.value("path", "");
            const auto kind = item.value("kind", "M");
            file.kind = kind.empty() ? 'M' : kind.front();
            file.added = item.value("added", 0);
            file.removed = item.value("removed", 0);
            if (!file.path.empty()) close.files.push_back(std::move(file));
        }
    }
    if (value.contains("commits") && value["commits"].is_array()) {
        for (const auto& item : value["commits"]) {
            if (!item.is_object()) continue;
            TurnCommit commit;
            commit.sha = item.value("sha", "");
            commit.subject = item.value("subject", "");
            commit.added = item.value("added", 0);
            commit.removed = item.value("removed", 0);
            if (!commit.sha.empty()) close.commits.push_back(std::move(commit));
        }
    }
    close.team_note = value.value("team_note", "");
    close.rating = value.value("rating", 0);
    close.feedback = value.value("feedback", "");
    close.transcript_end = value.value("transcript_end", size_t{0});
    close.estimated_cost_usd = value.value("estimated_cost_usd", -1.0);
    close.estimate_basis = value.value("estimate_basis", "");
    return close;
}

std::string trimmed(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

} // namespace

std::string split_team_note(std::string& text) {
    const auto at = text.rfind("For the team");
    if (at == std::string::npos) return {};
    size_t start = at;
    while (start > 0 && (text[start - 1] == '*' || text[start - 1] == '_' || text[start - 1] == '#' || text[start - 1] == ' ')) --start;
    if (start > 0 && text[start - 1] != '\n') return {};
    size_t after = at + std::string_view("For the team").size();
    bool colon = false;
    while (after < text.size() && (text[after] == '*' || text[after] == '_' || text[after] == ':' || text[after] == ' ')) {
        colon = colon || text[after] == ':';
        ++after;
    }
    if (!colon) return {};
    auto note = trimmed(text.substr(after));
    if (note.empty()) return {};
    auto answer = trimmed(text.substr(0, start));
    if (answer.size() >= 3 && answer.compare(answer.size() - 3, 3, "---") == 0) answer = trimmed(answer.substr(0, answer.size() - 3));
    text = answer;
    return note;
}

namespace {

constexpr std::string_view kReactionWord = "Reaction:";

// "  **Reaction:** copy": where the word starts once blanks and Markdown markers are skipped.
size_t reaction_start(const std::string& text) {
    size_t at = 0;
    while (at < text.size() && (text[at] == ' ' || text[at] == '\n' || text[at] == '\r' || text[at] == '\t' ||
                                text[at] == '*' || text[at] == '_' || text[at] == '`')) ++at;
    return at;
}

} // namespace

const std::vector<std::string>& reaction_keys() {
    static const std::vector<std::string> keys = {"copy", "course", "haul", "star", "turbulence", "coordinates", "correct"};
    return keys;
}

bool reaction_line_pending(const std::string& text) {
    const auto at = reaction_start(text);
    const auto rest = std::string_view(text).substr(at);
    if (rest.size() < kReactionWord.size()) return kReactionWord.substr(0, rest.size()) == rest;
    return rest.substr(0, kReactionWord.size()) == kReactionWord && rest.find('\n') == std::string_view::npos;
}

std::string split_reaction(std::string& text) {
    const auto at = reaction_start(text);
    if (text.compare(at, kReactionWord.size(), kReactionWord) != 0) return {};
    const auto end = text.find('\n', at);
    std::string word = text.substr(at + kReactionWord.size(), end == std::string::npos ? std::string::npos : end - at - kReactionWord.size());
    std::string key;
    for (const char c : word) if (std::isalpha(static_cast<unsigned char>(c))) key += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    text = end == std::string::npos ? std::string() : trimmed(text.substr(end + 1));
    const auto& keys = reaction_keys();
    return std::find(keys.begin(), keys.end(), key) != keys.end() ? key : std::string();
}

ThreadStore::ThreadStore(std::filesystem::path workspace)
    : path_(std::move(workspace) / ".stellar" / "threads.json") {}

void ThreadStore::load() {
    threads_.clear();
    removed_.clear();
    std::error_code error;
    if (!std::filesystem::is_regular_file(path_, error)) return;
    const auto data = nlohmann::json::parse(read_file(path_));
    if (data.contains("removed") && data["removed"].is_array())
        for (const auto& id : data["removed"]) if (id.is_string()) removed_.push_back(id.get<std::string>());
    for (const auto& item : data.at("threads")) {
        ConversationThread thread;
        thread.id = item.at("id").get<std::string>();
        if (std::find(removed_.begin(), removed_.end(), thread.id) != removed_.end()) continue;
        thread.title = item.at("title").get<std::string>();
        thread.session_id = item.value("session_id", "");
        thread.transcript = item.value("transcript", "");
        thread.harness = harness_from_key(item.value("harness", "kimi"), Harness::KimiCode);
        thread.agent = item.value("agent", "");
        thread.updated_at = item.value("updated_at", std::int64_t{0});
        thread.archived = item.value("archived", false);
        thread.failed = item.value("failed", false);
        thread.settled = item.value("settled", false);
        thread.last_run_error = item.value("last_run_error", "");
        if (item.contains("last_run_close") && item["last_run_close"].is_object()) {
            thread.has_last_run_close = true;
            thread.last_run_close = run_close_from_json(item["last_run_close"]);
        }
        for (const auto& message : item.at("messages")) {
            ThreadMessage entry{message.at("role"), message.at("text"), message.value("user", false), {}, {}};
            if (message.contains("images") && message["images"].is_array()) {
                for (const auto& image : message["images"]) {
                    if (!image.is_object() || !image.contains("path") || !image["path"].is_string()) continue;
                    entry.images.push_back(image["path"].get<std::string>());
                    entry.image_numbers.push_back(image.value("number", static_cast<int>(entry.images.size())));
                }
            }
            entry.at = message.value("at", static_cast<std::int64_t>(0));
            entry.reaction = message.value("reaction", "");
            entry.insignia = message.value("insignia", "");
            if (message.contains("close") && message["close"].is_object()) {
                entry.has_close = true;
                entry.close = run_close_from_json(message["close"]);
            }
            thread.messages.push_back(std::move(entry));
        }
        threads_.push_back(std::move(thread));
    }
    std::sort(threads_.begin(), threads_.end(), [](const auto& a, const auto& b) {
        return a.updated_at > b.updated_at;
    });
}

void ThreadStore::save() const {
    nlohmann::json data;
    data["version"] = 1;
    data["threads"] = nlohmann::json::array();
    for (const auto& thread : threads_) {
        nlohmann::json item = {
            {"id", thread.id}, {"title", thread.title}, {"session_id", thread.session_id},
            {"transcript", thread.transcript}, {"harness", harness_key(thread.harness)},
            {"agent", thread.agent}, {"updated_at", thread.updated_at}, {"archived", thread.archived}, {"failed", thread.failed}, {"messages", nlohmann::json::array()}
        };
        for (const auto& message : thread.messages) {
            nlohmann::json entry = {{"role", message.role}, {"text", message.text}, {"user", message.user}};
            for (size_t index = 0; index < message.images.size(); ++index) {
                entry["images"].push_back({{"path", message.images[index]},
                    {"number", index < message.image_numbers.size() ? message.image_numbers[index] : static_cast<int>(index) + 1}});
            }
            if (message.has_close) entry["close"] = run_close_to_json(message.close);
            if (message.at > 0) entry["at"] = message.at;
            if (!message.reaction.empty()) entry["reaction"] = message.reaction;
            if (!message.insignia.empty()) entry["insignia"] = message.insignia;
            item["messages"].push_back(std::move(entry));
        }
        if (thread.has_last_run_close) item["last_run_close"] = run_close_to_json(thread.last_run_close);
        if (thread.settled) item["settled"] = true;
        if (!thread.last_run_error.empty()) item["last_run_error"] = thread.last_run_error;
        data["threads"].push_back(std::move(item));
    }
    // Another process may share this workspace's chats (a `stellar-ide serve` running here, or a
    // second window): keep the chats it added since this store loaded, and its version of a chat
    // it changed more recently than this one did.
    std::vector<std::string> gone = removed_;
    std::error_code missing;
    if (std::filesystem::is_regular_file(path_, missing)) {
        try {
            const auto disk = nlohmann::json::parse(read_file(path_));
            std::map<std::string, std::size_t> mine;
            for (std::size_t i = 0; i < data["threads"].size(); ++i) mine[data["threads"][i]["id"].get<std::string>()] = i;
            for (const auto& item : disk.value("threads", nlohmann::json::array())) {
                if (!item.is_object() || !item.contains("id") || !item["id"].is_string()) continue;
                const auto found = mine.find(item["id"].get<std::string>());
                if (found == mine.end()) {
                    data["threads"].push_back(item);
                } else if (item.value("updated_at", std::int64_t{0}) > data["threads"][found->second].value("updated_at", std::int64_t{0})) {
                    data["threads"][found->second] = item;
                }
            }
            // What either process took away stays away.
            if (disk.contains("removed") && disk["removed"].is_array())
                for (const auto& id : disk["removed"])
                    if (id.is_string() && std::find(gone.begin(), gone.end(), id.get<std::string>()) == gone.end()) gone.insert(gone.begin(), id.get<std::string>());
        } catch (const std::exception&) {
            // An unreadable file is replaced, as before.
        }
    }
    if (!gone.empty()) {
        if (gone.size() > 600) gone.erase(gone.begin(), gone.end() - 600);
        auto kept = nlohmann::json::array();
        for (auto& item : data["threads"]) if (std::find(gone.begin(), gone.end(), item["id"].get<std::string>()) == gone.end()) kept.push_back(std::move(item));
        data["threads"] = std::move(kept);
        data["removed"] = gone;
    }
    write_file(path_, data.dump(2) + "\n");
}

void ThreadStore::remove(const std::vector<std::string>& ids) {
    for (const auto& id : ids) {
        threads_.erase(std::remove_if(threads_.begin(), threads_.end(), [&](const auto& thread) { return thread.id == id; }), threads_.end());
        if (std::find(removed_.begin(), removed_.end(), id) == removed_.end()) removed_.push_back(id);
    }
}

void ThreadStore::upsert(ConversationThread thread) {
    const auto found = std::find_if(threads_.begin(), threads_.end(), [&](const auto& current) {
        return current.id == thread.id;
    });
    if (found == threads_.end()) threads_.push_back(std::move(thread));
    else *found = std::move(thread);
    std::sort(threads_.begin(), threads_.end(), [](const auto& a, const auto& b) {
        return a.updated_at > b.updated_at;
    });
}

ConversationThread* ThreadStore::find(const std::string& id) {
    const auto found = std::find_if(threads_.begin(), threads_.end(), [&](const auto& thread) {
        return thread.id == id;
    });
    return found == threads_.end() ? nullptr : &*found;
}

const ConversationThread* ThreadStore::find(const std::string& id) const {
    const auto found = std::find_if(threads_.begin(), threads_.end(), [&](const auto& thread) {
        return thread.id == id;
    });
    return found == threads_.end() ? nullptr : &*found;
}

const ConversationThread* ThreadStore::latest() const {
    const auto found = std::find_if(threads_.begin(), threads_.end(), [](const auto& thread) {
        return !thread.archived;
    });
    return found == threads_.end() ? nullptr : &*found;
}

const std::vector<ConversationThread>& ThreadStore::threads() const {
    return threads_;
}

} // namespace stellar
