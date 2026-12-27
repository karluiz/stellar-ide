#include "service.hpp"
#include "spaces.hpp"

#include "turns.hpp"

#include <algorithm>
#include <ctime>
#include <utility>

namespace stellar {
namespace {

std::string quoted(const std::string& value) {
    std::string result = "'";
    for (const char c : value) result += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return result + "'";
}

std::int64_t now() { return static_cast<std::int64_t>(std::time(nullptr)); }

std::string new_thread_id() {
    static int sequence = 0;
    return "thread-" + std::to_string(std::time(nullptr)) + "-r" + std::to_string(++sequence);
}

} // namespace

CoreService::CoreService(std::filesystem::path workspace, std::filesystem::path knowledge_binary)
    : workspace_(std::move(workspace)), knowledge_binary_(std::move(knowledge_binary)), store_(workspace_.root()) {
    workspace_.initialize();
}

CoreService::~CoreService() {
    for (auto& [id, turn] : turns_) turn.process->stop();
    for (auto& [key, run] : hosted_) run.process->stop();
}

void CoreService::rebind(const std::filesystem::path& workspace) {
    workspace_ = Workspace(workspace);
    workspace_.initialize();
    store_ = ThreadStore(workspace);
}

void CoreService::notify_thread_changed(const std::string& thread_id) {
    if (!thread_id.empty()) pending_.push_back({ServiceEvent::Kind::ThreadChanged, thread_id, {}});
}

// Moves what a hosted run's process said into its buffer, and queues it for clients.
void CoreService::pump_hosted(int key) {
    const auto found = hosted_.find(key);
    if (found == hosted_.end()) return;
    auto& run = found->second;
    for (auto& event : run.process->drain()) {
        if (!run.thread_id.empty()) {
            pending_.push_back({ServiceEvent::Kind::Agent, run.thread_id, event});
            if (event.kind == EventKind::RunFinished) pending_.push_back({ServiceEvent::Kind::TurnEnded, run.thread_id, {}});
        }
        run.buffer.push_back(std::move(event));
    }
}

HostedRun::HostedRun(CoreService& service) : service_(service), key_(++service.next_hosted_) {
    service_.hosted_[key_];
}

HostedRun::~HostedRun() {
    const auto found = service_.hosted_.find(key_);
    if (found == service_.hosted_.end()) return;
    found->second.process->stop();
    service_.hosted_.erase(found);
}

bool HostedRun::start(const RunOptions& options, std::string& error) {
    auto& run = service_.hosted_[key_];
    run.buffer.clear();
    return run.process->start(options, error);
}

void HostedRun::stop() { service_.hosted_[key_].process->stop(); }

bool HostedRun::running() const {
    const auto found = service_.hosted_.find(key_);
    return found != service_.hosted_.end() && found->second.process->running();
}

bool HostedRun::steer(const std::string& text) {
    const auto found = service_.hosted_.find(key_);
    return found != service_.hosted_.end() && found->second.process->steer(text);
}

std::deque<ClaudeEvent> HostedRun::drain() {
    service_.pump_hosted(key_);
    return std::exchange(service_.hosted_[key_].buffer, {});
}

void HostedRun::set_thread(const std::string& thread_id) { service_.hosted_[key_].thread_id = thread_id; }

std::vector<ConversationThread> CoreService::threads() {
    store_.load();
    std::vector<ConversationThread> result;
    for (const auto& thread : store_.threads()) if (!thread.archived && !automaton_talk(thread)) result.push_back(thread);
    std::stable_sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.updated_at > b.updated_at; });
    return result;
}

std::optional<ConversationThread> CoreService::thread(const std::string& id) {
    store_.load();
    if (const auto* found = store_.find(id)) return *found;
    return std::nullopt;
}

template <typename Change>
bool CoreService::update(const std::string& thread_id, Change change) {
    store_.load();
    auto* thread = store_.find(thread_id);
    if (!thread) return false;
    change(*thread);
    thread->updated_at = now();
    store_.save();
    return true;
}

bool CoreService::start_turn(const TurnRequest& request, std::string& thread_id, std::string& error) {
    if (request.prompt.find_first_not_of(" \t\r\n") == std::string::npos) {
        error = "Write a task first";
        return false;
    }
    thread_id = request.thread_id;
    if (!thread_id.empty() && running(thread_id)) {
        error = "This chat is already running a turn";
        return false;
    }
    if (request.prompt.front() == '/' && request.mode != RunMode::Build) {
        error = "Slash commands require Build mode";
        return false;
    }

    const auto agents = workspace_.agents();
    const AgentDefinition* lead = nullptr;
    for (const auto& agent : agents) if (agent.name == request.agent) lead = &agent;
    if (!lead) for (const auto& agent : agents) if (agent.orchestrator) { lead = &agent; break; }
    if (!lead && !agents.empty()) lead = &agents.front();

    // The chat as stored, or a new one.
    store_.load();
    ConversationThread thread;
    if (!thread_id.empty()) {
        const auto* found = store_.find(thread_id);
        if (!found) {
            error = "No chat " + thread_id + " in this workspace";
            return false;
        }
        thread = *found;
    } else {
        thread_id = new_thread_id();
        thread.id = thread_id;
        thread.title = conversation_title(request.prompt);
        thread.agent = lead ? lead->name : "";
    }
    // An agent session only resumes in the harness that started it; another harness starts fresh
    // and is given the conversation so far instead.
    if (thread.harness != request.harness) thread.session_id.clear();
    const auto prior_conversation = thread.session_id.empty() ? thread.transcript : std::string();

    turns::prompt(thread.messages, thread.transcript, request.prompt, {}, now());
    thread.harness = request.harness;
    thread.failed = false;
    thread.last_run_error.clear();
    thread.updated_at = now();
    store_.upsert(thread);
    store_.save();

    RunOptions options;
    options.working_directory = request.directory.empty() ? workspace_.root() : request.directory;
    options.read_only = request.mode != RunMode::Build;
    options.web = space_reads_web(workspace_.root());
    options.harness = request.harness;
    options.session_id = thread.session_id;
    options.model = request.model;
    options.effort = request.effort;
    options.wrap = request.wrap;
    options.knowledge_binary = knowledge_binary_;
    if (lead) {
        options.agent = lead->name;
        options.agent_file = lead->path;
    }
    if (request.prompt.front() == '/') {
        options.prompt = request.prompt;
    } else {
        RunPromptInput input;
        input.mode = request.mode;
        input.task = request.prompt;
        input.knowledge_tool = quoted(knowledge_binary_.string()) + " --workspace " + quoted(workspace_.root().string());
        input.knowledge_context = workspace_.knowledge_for_run(request.prompt, thread_id);
        input.prior_conversation = prior_conversation;
        options.prompt = compose_run_prompt(input);
    }

    Turn turn;
    turn.process = std::make_unique<ClaudeProcess>();
    if (!turn.process->start(options, error)) {
        update(thread_id, [&](ConversationThread& stored) {
            turns::failure(stored.messages, "Could not start " + std::string(harness_label(request.harness)) + " · " + error);
            stored.failed = true;
            stored.last_run_error = error;
        });
        return false;
    }
    turns_[thread_id] = std::move(turn);
    return true;
}

bool CoreService::stop_turn(const std::string& thread_id) {
    bool stopped = false;
    if (const auto found = turns_.find(thread_id); found != turns_.end()) {
        found->second.process->stop();
        stopped = true;
    }
    // A hosted run answering in this chat (the desktop app's) stops too.
    for (auto& [key, run] : hosted_) {
        if (run.thread_id == thread_id && run.process->running()) {
            run.process->stop();
            stopped = true;
        }
    }
    return stopped;
}

bool CoreService::archive(const std::string& thread_id, bool archived) {
    const bool done = update(thread_id, [&](ConversationThread& thread) { thread.archived = archived; });
    if (done) pending_.push_back({ServiceEvent::Kind::ThreadChanged, thread_id, {}, true});
    return done;
}

int CoreService::prune_automaton_talks(std::size_t keep, const std::vector<std::string>& needed) {
    store_.load();
    std::vector<const ConversationThread*> talks;
    for (const auto& thread : store_.threads())
        if (thread.title.rfind("Automata \xC2\xB7 heartbeat", 0) == 0 || thread.title.rfind("Automata \xC2\xB7 birth", 0) == 0) talks.push_back(&thread);
    std::sort(talks.begin(), talks.end(), [](const auto* a, const auto* b) { return a->updated_at > b->updated_at; });
    std::map<std::string, std::size_t> seen;   // by whose it is: the first line of what it was asked
    std::vector<std::string> old;
    for (const auto* talk : talks) {
        std::string whose = talk->title;
        for (const auto& message : talk->messages) {
            if (!message.user) continue;
            whose = message.text.substr(0, message.text.find('\n'));
            break;
        }
        if (++seen[whose] <= keep || running(talk->id) || std::find(needed.begin(), needed.end(), talk->id) != needed.end()) continue;
        old.push_back(talk->id);
    }
    if (old.empty()) return 0;
    store_.remove(old);
    store_.save();
    return static_cast<int>(old.size());
}

bool CoreService::running(const std::string& thread_id) const {
    if (turns_.count(thread_id) > 0) return true;
    for (const auto& [key, run] : hosted_) if (run.thread_id == thread_id && run.process->running()) return true;
    return false;
}

std::vector<std::string> CoreService::running_threads() const {
    std::vector<std::string> ids;
    for (const auto& [id, turn] : turns_) ids.push_back(id);
    return ids;
}

void CoreService::record(const std::string& thread_id, Turn& turn, const ClaudeEvent& event, std::vector<ServiceEvent>& out) {
    out.push_back({ServiceEvent::Kind::Agent, thread_id, event});
    const auto changed = [&] { out.push_back({ServiceEvent::Kind::ThreadChanged, thread_id, {}, true}); };
    // Delegated agents' words belong to their tool, not the conversation.
    if (!event.parent_tool_id.empty()) return;
    switch (event.kind) {
    case EventKind::SessionStarted:
        if (update(thread_id, [&](ConversationThread& thread) { thread.session_id = event.session_id; })) changed();
        break;
    case EventKind::AssistantDelta:
        turn.streamed += event.text;
        break;
    case EventKind::ToolStarted:
    case EventKind::SubagentStarted:
        ++turn.steps;
        break;
    case EventKind::AssistantMessage: {
        turn.streamed.clear();
        if (update(thread_id, [&](ConversationThread& thread) {
                if (auto note = turns::answer(thread.messages, thread.transcript, event.text); !note.empty()) turn.team_note = note;
            })) changed();
        break;
    }
    case EventKind::Error:
    case EventKind::RunFinished: {
        const bool failed = event.kind == EventKind::Error || event.is_error;
        auto streamed = std::move(turn.streamed);
        turn.streamed.clear();
        if (update(thread_id, [&](ConversationThread& thread) {
                if (!streamed.empty()) {
                    if (auto note = turns::answer(thread.messages, thread.transcript, streamed); !note.empty()) turn.team_note = note;
                }
                if (failed) {
                    turns::failure(thread.messages, event.text);
                    thread.last_run_error = thread.messages.back().text;
                    thread.has_last_run_close = false;
                } else if (event.kind == EventKind::RunFinished) {
                    // The run's close, as the desktop app writes it: time, steps, figures, team note.
                    ThreadRunClose close;
                    close.elapsed_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - turn.started).count();
                    close.steps = turn.steps;
                    close.usage_reported = event.has_usage;
                    close.cost_usd = event.cost_usd;
                    close.input_tokens = static_cast<int>(event.input_tokens);
                    close.output_tokens = static_cast<int>(event.output_tokens);
                    close.cache_tokens = static_cast<int>(event.cache_tokens);
                    close.team_note = turn.team_note;
                    close.transcript_end = thread.transcript.size();
                    turns::close(thread.messages, close);
                    thread.last_run_close = close;
                    thread.has_last_run_close = true;
                }
                thread.failed = failed;
            })) changed();
        if (event.kind == EventKind::RunFinished) turn.finished = true;
        break;
    }
    default:
        break;
    }
}

std::vector<ServiceEvent> CoreService::poll() {
    for (auto& [key, run] : hosted_) pump_hosted(key);
    std::vector<ServiceEvent> out = std::exchange(pending_, {});
    for (auto it = turns_.begin(); it != turns_.end();) {
        auto& [thread_id, turn] = *it;
        const bool alive = turn.process->running();
        for (const auto& event : turn.process->drain()) record(thread_id, turn, event, out);
        if (!turn.finished && !alive && !turn.process->running()) {
            // The agent exited without closing its turn (stopped, or crashed).
            ClaudeEvent ended;
            ended.kind = EventKind::RunFinished;
            ended.is_error = true;
            ended.text = "The agent stopped before finishing";
            record(thread_id, turn, ended, out);
        }
        if (turn.finished) {
            out.push_back({ServiceEvent::Kind::TurnEnded, thread_id, {}});
            it = turns_.erase(it);
        } else {
            ++it;
        }
    }
    return out;
}

} // namespace stellar
