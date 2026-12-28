#include "recall.hpp"

#include "store.hpp"
#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <iomanip>
#include <sstream>

namespace stellar {
namespace {

std::string trimmed(const std::string& value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::string lowercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::string prompt_id(const std::string& text) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const unsigned char c : text) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    std::ostringstream id;
    id << "prompt-" << std::hex << std::setw(16) << std::setfill('0') << hash;
    return id.str();
}

std::int64_t now() {
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

} // namespace

RecallStore::RecallStore(std::filesystem::path workspace_root, std::shared_ptr<WorkspaceStore> store)
    : path_(std::move(workspace_root) / ".stellar" / "recall.json"), store_(std::move(store)) {
    load();
}

void RecallStore::load() {
    prompts_.clear();
    kept_ = false;
    std::error_code error;
    const bool file = std::filesystem::is_regular_file(path_, error);
    if (auto* store = store_ ? store_->get(file) : nullptr) {
        for (const auto& item : store_kept(*store, "prompt")) {
            RecallPrompt prompt;
            prompt.id = item.key;
            prompt.text = item.record.body;
            prompt.uses = std::max<std::uint64_t>(1, item.record.fields.value("uses", std::uint64_t{1}));
            prompt.last_used = item.record.fields.value("last_used", std::int64_t{0});
            prompt.pinned = item.record.fields.value("pinned", false);
            if (!prompt.text.empty()) prompts_.push_back(std::move(prompt));
        }
        // (a store with an aside file beside the old place was filled from it, also when every prompt was erased since)
        auto aside = path_;
        aside += ".imported";
        kept_ = !prompts_.empty() || std::filesystem::exists(aside, error);
    }
    if (!file) return;
    const auto root = nlohmann::json::parse(read_file(path_));
    if (!root.is_object() || !root.contains("prompts") || !root["prompts"].is_array()) {
        throw std::runtime_error("Invalid Recall library");
    }
    for (const auto& item : root["prompts"]) {
        const auto text = trimmed(item.value("text", ""));
        if (text.empty() || text.size() > 20'000) continue;
        RecallPrompt prompt;
        prompt.id = prompt_id(text);
        prompt.text = text;
        prompt.uses = std::max<std::uint64_t>(1, item.value("uses", std::uint64_t{1}));
        prompt.last_used = item.value("last_used", std::int64_t{0});
        prompt.pinned = item.value("pinned", false);
        const auto existing = std::find_if(prompts_.begin(), prompts_.end(), [&](const auto& current) {
            return current.id == prompt.id;
        });
        if (existing == prompts_.end()) prompts_.push_back(std::move(prompt));
        else {
            existing->uses += prompt.uses;
            existing->last_used = std::max(existing->last_used, prompt.last_used);
            existing->pinned = existing->pinned || prompt.pinned;
        }
    }
    if (store_ && store_->get(true)) {
        save();
        store_set_aside(path_);
        kept_ = true;
    }
}

void RecallStore::save() const {
    if (auto* store = store_ ? store_->get(true) : nullptr) {
        std::vector<StoreItem> items;
        for (const auto& prompt : prompts_) {
            StoreItem item;
            item.key = prompt.id;
            // (its first line is its title; the whole prompt is its body)
            item.record.title = prompt.text.substr(0, std::min<size_t>(prompt.text.find('\n'), 80));
            // (cut in the middle of a letter of several bytes, the letter goes whole)
            if (item.record.title.size() < prompt.text.size() && prompt.text[item.record.title.size()] != '\n') {
                while (!item.record.title.empty() && (static_cast<unsigned char>(item.record.title.back()) & 0xC0) == 0x80) item.record.title.pop_back();
                if (!item.record.title.empty() && static_cast<unsigned char>(item.record.title.back()) >= 0xC0) item.record.title.pop_back();
            }
            item.record.body = prompt.text;
            item.record.created_at = prompt.last_used;
            item.record.fields = {{"uses", prompt.uses}, {"last_used", prompt.last_used}, {"pinned", prompt.pinned}};
            items.push_back(std::move(item));
        }
        store_keep(*store, "prompt", items);
        return;
    }
    nlohmann::json prompts = nlohmann::json::array();
    for (const auto& prompt : prompts_) {
        prompts.push_back({
            {"id", prompt.id}, {"text", prompt.text}, {"uses", prompt.uses},
            {"last_used", prompt.last_used}, {"pinned", prompt.pinned}
        });
    }
    write_file(path_, nlohmann::json{{"version", 1}, {"prompts", prompts}}.dump(2) + "\n");
}

bool RecallStore::storage_exists() const {
    std::error_code error;
    return kept_ || std::filesystem::is_regular_file(path_, error);
}

void RecallStore::remember(const std::string& text, std::int64_t timestamp, bool persist) {
    const auto clean = trimmed(text);
    if (clean.empty() || clean.size() > 20'000) return;
    if (timestamp == 0) timestamp = now();
    const auto id = prompt_id(clean);
    const auto existing = std::find_if(prompts_.begin(), prompts_.end(), [&](const auto& prompt) {
        return prompt.id == id;
    });
    if (existing == prompts_.end()) prompts_.push_back({id, clean, 1, timestamp, false});
    else {
        ++existing->uses;
        existing->last_used = std::max(existing->last_used, timestamp);
    }
    if (prompts_.size() > 200) {
        const auto oldest = std::min_element(prompts_.begin(), prompts_.end(), [](const auto& a, const auto& b) {
            if (a.pinned != b.pinned) return a.pinned < b.pinned;
            return a.last_used < b.last_used;
        });
        if (!oldest->pinned) prompts_.erase(oldest);
    }
    if (persist) save();
}

bool RecallStore::toggle_pin(const std::string& id) {
    const auto existing = std::find_if(prompts_.begin(), prompts_.end(), [&](const auto& prompt) {
        return prompt.id == id;
    });
    if (existing == prompts_.end()) return false;
    existing->pinned = !existing->pinned;
    save();
    return existing->pinned;
}

bool RecallStore::erase(const std::string& id) {
    const auto existing = std::find_if(prompts_.begin(), prompts_.end(), [&](const auto& prompt) {
        return prompt.id == id;
    });
    if (existing == prompts_.end()) return false;
    prompts_.erase(existing);
    save();
    return true;
}

const RecallPrompt* RecallStore::find(const std::string& id) const {
    const auto existing = std::find_if(prompts_.begin(), prompts_.end(), [&](const auto& prompt) {
        return prompt.id == id;
    });
    return existing == prompts_.end() ? nullptr : &*existing;
}

std::vector<const RecallPrompt*> RecallStore::recommend(const std::string& query, std::size_t limit) const {
    const auto needle = lowercase(trimmed(query));
    std::vector<const RecallPrompt*> result;
    for (const auto& prompt : prompts_) {
        if (!needle.empty() && lowercase(prompt.text).find(needle) == std::string::npos) continue;
        result.push_back(&prompt);
    }
    std::sort(result.begin(), result.end(), [](const auto* a, const auto* b) {
        if (a->pinned != b->pinned) return a->pinned > b->pinned;
        if (a->uses != b->uses) return a->uses > b->uses;
        if (a->last_used != b->last_used) return a->last_used > b->last_used;
        return a->text < b->text;
    });
    if (result.size() > limit) result.erase(result.begin() + limit, result.end());
    return result;
}

const std::vector<RecallPrompt>& RecallStore::entries() const { return prompts_; }

} // namespace stellar
