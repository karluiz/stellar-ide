#pragma once

#include "claude.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace stellar {

struct ThreadMessage {
    std::string role;
    std::string text;
    bool user = false;
    // Absolute paths of the images sent with a user message, in the order of their [Image #N] numbers.
    std::vector<std::string> images;
    std::vector<int> image_numbers;
};

struct ConversationThread {
    std::string id;
    std::string title;
    std::string session_id;
    std::string transcript;
    Harness harness = Harness::KimiCode;
    std::string agent;   // who the chat is with; empty in chats saved before the picker existed
    std::int64_t updated_at = 0;
    bool archived = false;
    bool failed = false; // the last run in this chat ended in an error
    std::vector<ThreadMessage> messages;
};

class ThreadStore {
public:
    explicit ThreadStore(std::filesystem::path workspace);

    void load();
    void save() const;
    void upsert(ConversationThread thread);
    ConversationThread* find(const std::string& id);
    const ConversationThread* find(const std::string& id) const;
    const ConversationThread* latest() const;
    const std::vector<ConversationThread>& threads() const;

private:
    std::filesystem::path path_;
    std::vector<ConversationThread> threads_;
};

} // namespace stellar
