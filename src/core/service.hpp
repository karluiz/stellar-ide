#pragma once

#include "claude.hpp"
#include "run_prompt.hpp"
#include "threads.hpp"
#include "workspace.hpp"

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace stellar {

// One turn of a chat: what the user asks, and how the agent should run it.
struct TurnRequest {
    std::string thread_id;  // empty: start a new chat
    std::string prompt;
    RunMode mode = RunMode::Build;
    Harness harness = Harness::ClaudeCode;
    std::string model;
    std::string effort;
    std::string agent;  // the lead agent's name; empty: the workspace's orchestrator
};

// What the service reports while turns run.
struct ServiceEvent {
    enum class Kind {
        Agent,          // an event from a running turn's agent
        ThreadChanged,  // a chat's stored conversation changed
        TurnEnded,      // a turn finished, failed or was stopped
    };
    Kind kind = Kind::Agent;
    std::string thread_id;
    ClaudeEvent event;
};

// Stellar's runtime for one workspace, without any interface: it starts chat turns with an agent
// harness, follows them, and records each conversation in the workspace's .stellar/threads.json,
// the same chats the desktop app lists. A headless `stellar-ide serve` runs one per workspace and
// remote clients drive it; it is not thread-safe, so one thread calls it.
class CoreService {
public:
    CoreService(std::filesystem::path workspace, std::filesystem::path knowledge_binary);
    ~CoreService();

    const Workspace& workspace() const { return workspace_; }

    // The workspace's chats as stored, newest first, archived ones left out.
    std::vector<ConversationThread> threads();
    std::optional<ConversationThread> thread(const std::string& id);

    // Starts a turn; a new chat when `request.thread_id` is empty. `thread_id` receives the chat.
    bool start_turn(const TurnRequest& request, std::string& thread_id, std::string& error);
    bool stop_turn(const std::string& thread_id);
    bool running(const std::string& thread_id) const;
    std::vector<std::string> running_threads() const;

    // Drains every running turn: records what the agents said and returns it, in order.
    std::vector<ServiceEvent> poll();

private:
    struct Turn {
        std::unique_ptr<ClaudeProcess> process;
        std::string streamed;  // the answer as it streams, until the agent sends it whole
        bool finished = false;
    };

    Workspace workspace_;
    std::filesystem::path knowledge_binary_;
    ThreadStore store_;
    std::map<std::string, Turn> turns_;

    // Re-reads the store (the desktop app may have saved meanwhile), applies `change` to the chat
    // and saves. Returns false when the chat no longer exists.
    template <typename Change>
    bool update(const std::string& thread_id, Change change);
    void record(const std::string& thread_id, Turn& turn, const ClaudeEvent& event, std::vector<ServiceEvent>& out);
};

} // namespace stellar
