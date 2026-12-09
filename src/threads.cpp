#include "threads.hpp"

#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>

namespace stellar {

ThreadStore::ThreadStore(std::filesystem::path workspace)
    : path_(std::move(workspace) / ".stellar" / "threads.json") {}

void ThreadStore::load() {
    threads_.clear();
    std::error_code error;
    if (!std::filesystem::is_regular_file(path_, error)) return;
    const auto data = nlohmann::json::parse(read_file(path_));
    for (const auto& item : data.at("threads")) {
        ConversationThread thread;
        thread.id = item.at("id").get<std::string>();
        thread.title = item.at("title").get<std::string>();
        thread.session_id = item.value("session_id", "");
        thread.transcript = item.value("transcript", "");
        thread.harness = item.value("harness", "kimi") == "kimi" ? Harness::KimiCode : Harness::ClaudeCode;
        thread.agent = item.value("agent", "");
        thread.updated_at = item.value("updated_at", std::int64_t{0});
        thread.archived = item.value("archived", false);
        thread.failed = item.value("failed", false);
        thread.last_run_error = item.value("last_run_error", "");
        if (item.contains("last_run_close") && item["last_run_close"].is_object()) {
            const auto& close = item["last_run_close"];
            thread.has_last_run_close = true;
            thread.last_run_close.stopped = close.value("stopped", false);
            thread.last_run_close.elapsed_seconds = close.value("elapsed_seconds", 0.0);
            thread.last_run_close.steps = close.value("steps", 0);
            thread.last_run_close.changed_files = close.value("changed_files", 0);
            thread.last_run_close.failed_steps = close.value("failed_steps", 0);
            thread.last_run_close.usage_reported = close.value("usage_reported", false);
            thread.last_run_close.cost_usd = close.value("cost_usd", -1.0);
            thread.last_run_close.input_tokens = close.value("input_tokens", 0);
            thread.last_run_close.output_tokens = close.value("output_tokens", 0);
            thread.last_run_close.checkpoint_id = close.value("checkpoint_id", "");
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
            {"transcript", thread.transcript}, {"harness", thread.harness == Harness::KimiCode ? "kimi" : "claude"},
            {"agent", thread.agent}, {"updated_at", thread.updated_at}, {"archived", thread.archived}, {"failed", thread.failed}, {"messages", nlohmann::json::array()}
        };
        for (const auto& message : thread.messages) {
            nlohmann::json entry = {{"role", message.role}, {"text", message.text}, {"user", message.user}};
            for (size_t index = 0; index < message.images.size(); ++index) {
                entry["images"].push_back({{"path", message.images[index]},
                    {"number", index < message.image_numbers.size() ? message.image_numbers[index] : static_cast<int>(index) + 1}});
            }
            item["messages"].push_back(std::move(entry));
        }
        if (thread.has_last_run_close) {
            const auto& close = thread.last_run_close;
            item["last_run_close"] = {
                {"stopped", close.stopped}, {"elapsed_seconds", close.elapsed_seconds}, {"steps", close.steps},
                {"changed_files", close.changed_files}, {"failed_steps", close.failed_steps},
                {"usage_reported", close.usage_reported}, {"cost_usd", close.cost_usd},
                {"input_tokens", close.input_tokens}, {"output_tokens", close.output_tokens},
                {"checkpoint_id", close.checkpoint_id}
            };
        }
        if (!thread.last_run_error.empty()) item["last_run_error"] = thread.last_run_error;
        data["threads"].push_back(std::move(item));
    }
    write_file(path_, data.dump(2) + "\n");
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
