#pragma once

#include "claude.hpp"
#include "run_prompt.hpp"
#include "threads.hpp"
#include "workspace.hpp"

#include <chrono>
#include <deque>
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
    // Where the agent works when it is not the workspace itself: a worktree of it (Automata's steps).
    std::filesystem::path directory;
    // What the harness is started inside (a sandbox), put before its command; empty: as the person.
    std::vector<std::string> wrap;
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
    // A ThreadChanged the service made itself (a device's turn or archive), not one announced by
    // the desktop app for its own save: the app reloads the chat if it has it open.
    bool by_service = false;
};

class CoreService;

// An agent run whose owner drives it (the desktop Chat, a knowledge review): the same start,
// stop, running and drain as ClaudeProcess, while the process belongs to the CoreService. The
// runtime then holds every agent of the workspace, and a paired client follows a hosted run of a
// chat live. Destroying the handle stops the run.
class HostedRun {
public:
    explicit HostedRun(CoreService& service);
    ~HostedRun();
    HostedRun(const HostedRun&) = delete;
    HostedRun& operator=(const HostedRun&) = delete;

    bool start(const RunOptions& options, std::string& error);
    void stop();
    bool running() const;
    bool steer(const std::string& text);
    std::deque<ClaudeEvent> drain();
    // The chat this run answers in, so clients can follow it; empty for runs outside a chat.
    void set_thread(const std::string& thread_id);

private:
    CoreService& service_;
    int key_ = 0;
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
    // Archives a chat (or brings it back): it leaves threads() but stays in the workspace.
    bool archive(const std::string& thread_id, bool archived);
    // Takes away the old talks automatons had with themselves at a heartbeat or a birth: of each one's,
    // the newest `keep` stay, and so does any that runs or is named in `needed`. Their steps stay.
    // Returns how many went.
    int prune_automaton_talks(std::size_t keep, const std::vector<std::string>& needed);
    bool running(const std::string& thread_id) const;
    std::vector<std::string> running_threads() const;

    // Drains every running turn: records what the agents said and returns it, in order. Hosted
    // runs' events are returned too (their owner records them), for clients to follow.
    std::vector<ServiceEvent> poll();
    // A chat changed outside the service (the desktop app saved it): clients read it again.
    void notify_thread_changed(const std::string& thread_id);
    // Follows the workspace to a new root, for turns started afterwards; hosted runs carry on.
    void rebind(const std::filesystem::path& workspace);

private:
    friend class HostedRun;
    struct Hosted {
        std::unique_ptr<ClaudeProcess> process = std::make_unique<ClaudeProcess>();
        std::deque<ClaudeEvent> buffer;  // drained from the process, not yet taken by the owner
        std::string thread_id;
        bool finished = false;
    };
    std::map<int, Hosted> hosted_;
    int next_hosted_ = 0;
    std::vector<ServiceEvent> pending_;  // hosted events and outside changes, for the next poll
    void pump_hosted(int key);

    struct Turn {
        std::unique_ptr<ClaudeProcess> process;
        std::string streamed;  // the answer as it streams, until the agent sends it whole
        bool finished = false;
        std::string team_note;
        std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
        int steps = 0;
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
