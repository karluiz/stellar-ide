#include "remote_internal.hpp"

#include "automata.hpp"

namespace stellar {

using namespace remote_detail;
using json = nlohmann::json;

// ------------------------------------------------------------------------------------------------
// Server

struct Server::Impl {
    ServerOptions options;
    int listen_fd = -1;
    int port = 0;
    std::unique_ptr<CoreService> owned_service;
    CoreService* service = nullptr;       // owned_service, or the desktop app's own
    std::vector<ServiceEvent> published;  // events the app collected from its own service
    // Missions and their schedules, run here without any interface.
    std::unique_ptr<Workspace> mission_workspace;
    std::unique_ptr<CheckpointStore> checkpoints;
    std::unique_ptr<GitMissionStore> worktrees;
    std::unique_ptr<EnduranceController> missions;
    // The goals of the workspace and the loop that works on them, when this server runs its missions.
    std::unique_ptr<Automata> automata;
    std::unique_ptr<SchedulerLock> automata_lock;   // one Stellar runs the automatons, whoever fires the schedules
    std::unique_ptr<EnduranceStore> mission_store;
    std::unique_ptr<SchedulerLock> scheduler_lock;
    std::vector<EnduranceWorkflow> workflows;
    std::chrono::steady_clock::time_point next_mission_check{};
    std::chrono::steady_clock::time_point next_mission_broadcast{};
    bool missions_dirty = false;
    std::vector<std::unique_ptr<ws::Connection>> clients;
    std::map<const ws::Connection*, std::string> device_of;  // which paired device each client is
    std::unique_ptr<DeviceRegistry> registry;
    std::string accepted_device;  // set by accept_target for the connection being accepted
    struct Failures {
        int count = 0;
        std::chrono::steady_clock::time_point window{};   // when the counting minute started
        std::chrono::steady_clock::time_point blocked{};  // refused until then
    };
    std::map<std::string, Failures> failures;
    std::chrono::steady_clock::time_point next_device_check{};
    std::chrono::steady_clock::time_point next_ping{};
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();

    std::string health() const {
        return json{{"name", options.name}, {"version", 1}, {"workspace_name", service ? service->workspace().name() : ""},
                    {"clients", clients.size()}, {"devices", registry ? registry->devices().size() : 0},
                    {"tailnet_only", options.tailnet_only},
                    {"uptime_seconds", std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started).count()}}.dump();
    }
    std::atomic<std::size_t> client_count{0};  // read from other threads (the desktop share)

    ~Impl() {
        clients.clear();
        if (listen_fd >= 0) ::close(listen_fd);
    }

    static bool accept_target(const std::string& target, void* user) {
        const auto* self = static_cast<Impl*>(user);
        const auto query_at = target.find('?');
        const auto path = target.substr(0, query_at);
        if (path != "/rpc" && path != "/") return false;
        const auto token = query_value(query_at == std::string::npos ? "" : target.substr(query_at + 1), "token");
        auto* mutable_self = static_cast<Impl*>(user);
        mutable_self->accepted_device.clear();
        if (!self->options.token.empty() && same_secret(token, self->options.token)) return true;
        // Pairings made or removed since the server started count at once.
        mutable_self->registry->load();
        if (const auto* device = mutable_self->registry->match(token)) {
            mutable_self->accepted_device = device->name;
            return true;
        }
        return false;
    }

    void accept_client() {
        const int fd = ::accept(listen_fd, nullptr, nullptr);
        if (fd < 0) return;  // EAGAIN or ECONNABORTED: the connection went away
        // Accepted sockets inherit O_NONBLOCK on BSD; the handshake waits with poll() either way.
        const auto address = ws::peer_address(fd);
        if (options.tailnet_only && !tailnet_or_loopback(address)) {
            log_line("WARN", "Refused ", address, ": not on the tailnet");
            ::close(fd);
            return;
        }
        // An address that keeps failing the handshake (a guessed token) waits out a minute unheard.
        const auto now = std::chrono::steady_clock::now();
        if (auto found = failures.find(address); found != failures.end() && now < found->second.blocked) {
            ::close(fd);
            return;
        }
        if (clients.size() >= options.max_clients) {
            static const char busy[] = "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            [[maybe_unused]] const auto sent = ::send(fd, busy, sizeof(busy) - 1, 0);
            log_line("WARN", "Refused ", address, ": ", clients.size(), " clients already connected");
            ::close(fd);
            return;
        }
        std::string target, error;
        bool served = false;
        if (!ws::server_handshake(fd, target, error, &Impl::accept_target, this, web_client_page(), &served, options.handshake_timeout_ms, health())) {
            if (served) {
                if (error != "served health") log_line("INFO", "Served the web client to ", address);
            } else {
                log_line("WARN", "Refused ", address, ": ", error);
                // Only a wrong token counts: browsers open speculative connections that close
                // before any handshake, and those must not block their own address.
                if (error.find("pairing token") == std::string::npos) {
                    ::close(fd);
                    return;
                }
                auto& record = failures[address];
                if (now - record.window > std::chrono::minutes(1)) record = {0, now, {}};
                if (++record.count >= options.max_failures_per_minute) {
                    record.blocked = now + std::chrono::minutes(1);
                    log_line("WARN", "Blocking ", address, " for a minute after ", record.count, " failed handshakes");
                }
                if (failures.size() > 4096) failures.clear();  // a flood of addresses cannot grow it without end
            }
            ::close(fd);
            return;
        }
        log_line("INFO", "Paired client connected from ", address, accepted_device.empty() ? "" : " · " + accepted_device);
        clients.push_back(std::make_unique<ws::Connection>(fd, false, std::string(), 250));
        device_of[clients.back().get()] = accepted_device;
        if (!accepted_device.empty()) {
            registry->touch(accepted_device);
        }
    }

    json handle(const std::string& method, const json& params) {
        if (method == "hello") {
            return {{"name", options.name}, {"workspace", service->workspace().root().string()},
                    {"workspace_name", service->workspace().name()}, {"version", 1},
                    {"harnesses", json::array({"claude", "kimi", "copilot", "codex", "grok", "cursor", "antigravity"})}};
        }
        if (method == "threads.list") {
            json list = json::array();
            for (const auto& thread : service->threads()) list.push_back(thread_summary(thread, service->running(thread.id)));
            return list;
        }
        if (method == "threads.get") {
            const auto id = params.value("id", "");
            const auto thread = service->thread(id);
            if (!thread) throw std::runtime_error("No chat " + id);
            return thread_detail(*thread, service->running(id));
        }
        if (method == "turn.start") {
            TurnRequest request;
            request.thread_id = params.value("thread_id", "");
            request.prompt = params.value("prompt", "");
            request.mode = mode_from_key(params.value("mode", "build"));
            request.harness = harness_from_key(params.value("harness", "claude"), Harness::ClaudeCode);
            request.model = params.value("model", "");
            request.effort = params.value("effort", "");
            request.agent = params.value("agent", "");
            std::string thread_id, error;
            const bool started = service->start_turn(request, thread_id, error);
            if (!thread_id.empty()) broadcast("thread.changed", {{"thread_id", thread_id}});
            if (!started) throw std::runtime_error(error);
            return {{"thread_id", thread_id}};
        }
        if (method == "turn.stop") return {{"stopped", service->stop_turn(params.value("thread_id", ""))}};
        if (method == "files.list" || method == "files.read") {
            const auto relative = params.value("path", "");
            const auto target = path_inside(service->workspace().root(), relative);
            if (!target) throw std::runtime_error("That path is outside the workspace");
            std::error_code error;
            if (method == "files.list") {
                if (!std::filesystem::is_directory(*target, error)) throw std::runtime_error("Not a folder: " + relative);
                std::vector<json> entries;
                for (const auto& entry : std::filesystem::directory_iterator(*target, error)) {
                    const auto name = entry.path().filename().string();
                    if (name == ".git") continue;
                    const bool dir = entry.is_directory(error);
                    entries.push_back({{"name", name}, {"dir", dir}, {"size", dir ? 0 : static_cast<std::int64_t>(entry.file_size(error))}});
                    if (entries.size() >= 2000) break;
                }
                std::sort(entries.begin(), entries.end(), [](const json& a, const json& b) {
                    if (a["dir"] != b["dir"]) return a["dir"].get<bool>();
                    return a["name"].get<std::string>() < b["name"].get<std::string>();
                });
                return entries;
            }
            if (!std::filesystem::is_regular_file(*target, error)) throw std::runtime_error("Not a file: " + relative);
            constexpr std::size_t limit = 256 * 1024;
            const auto size = std::filesystem::file_size(*target, error);
            std::ifstream input(*target, std::ios::binary);
            std::string text(std::min<std::size_t>(size, limit), '\0');
            input.read(text.data(), static_cast<std::streamsize>(text.size()));
            text.resize(static_cast<std::size_t>(input.gcount()));
            if (text.substr(0, 8192).find('\0') != std::string::npos) throw std::runtime_error("Binary file: " + relative);
            return {{"path", relative}, {"text", text}, {"size", static_cast<std::int64_t>(size)}, {"truncated", size > limit}};
        }
        if (method == "threads.archive") {
            const auto id = params.value("id", "");
            if (service->running(id)) throw std::runtime_error("Stop the chat's run before archiving it");
            if (!service->archive(id, params.value("archived", true))) throw std::runtime_error("No chat " + id);
            return {{"archived", params.value("archived", true)}};
        }
        if (method.rfind("automata.", 0) == 0) {
            if (!automata) throw std::runtime_error("Automata runs in the Stellar app on this computer, not on this share");
            const auto now = static_cast<std::int64_t>(std::time(nullptr));
            // A device may turn it on and off, wake it, stop the step under way and say a new goal.
            // Goals are edited and limits changed at the computer, where everything can be read first.
            if (method == "automata.set") {
                auto settings = automata->settings();
                settings.on = params.value("on", settings.on);
                automata->set_settings(settings, now);
            } else if (method == "automata.goal") {
                if (!automata_lock || !automata_lock->held()) throw std::runtime_error("Another Stellar on this computer runs the automatons; ask for one there");
                automata->add_wish(params.value("text", std::string()), now);
            } else if (method == "automata.sleep") {
                // One of them, put to sleep or woken: its own file says so.
                const auto slug = automaton_slug(params.value("slug", std::string()));
                if (slug != params.value("slug", std::string())) throw std::runtime_error("No one of that name lives here");
                try { automata->set_asleep(slug, params.value("asleep", true)); }
                catch (const std::exception&) { throw std::runtime_error("No one of that name lives here"); }
            } else if (method == "automata.say") {
                // The person speaks to one of them: it answers at once, awake or not.
                const auto slug = automaton_slug(params.value("slug", std::string()));
                if (slug != params.value("slug", std::string())) throw std::runtime_error("No one of that name lives here");
                automata->ask_say(slug, params.value("text", std::string()));
            } else if (method == "automata.wake") {
                automata->wake();
            } else if (method == "automata.stop") {
                automata->stop(*service, now);
            } else if (method != "automata.get") {
                throw std::runtime_error("Unknown method: " + method);
            }
            auto state = automata_state(now);
            if (method != "automata.get") broadcast("automata.changed", state);
            return state;
        }
        if (method.rfind("mission", 0) == 0 && !missions) throw std::runtime_error("This server does not run missions");
        if (method == "missions.list") return missions_state();
        if (method == "mission.start") {
            const auto path = params.value("path", "");
            const auto found = std::find_if(workflows.begin(), workflows.end(), [&](const auto& workflow) { return workflow.path.string() == path; });
            if (found == workflows.end()) throw std::runtime_error("No mission " + path + " in this workspace");
            const auto input = params.value("input", found->input_default);
            std::string error;
            if (!missions->start(*found, input, false, error)) throw std::runtime_error(error);
            missions_dirty = true;
            return {{"run_id", missions->active_run() ? missions->active_run()->id : ""}};
        }
        if (method == "mission.stop") {
            missions->stop();
            missions_dirty = true;
            return {{"stopped", true}};
        }
        if (method == "mission.approve") {
            std::string error;
            if (!missions->approve(params.value("approved", false), error)) throw std::runtime_error(error);
            missions_dirty = true;
            return {{"ok", true}};
        }
        if (method == "mission.resume") {
            std::string error;
            if (!missions->resume(params.value("run_id", ""), error)) throw std::runtime_error(error);
            missions_dirty = true;
            return {{"ok", true}};
        }
        throw std::invalid_argument("Unknown method " + method);
    }

    void start_missions(const std::filesystem::path& root) {
        mission_workspace = std::make_unique<Workspace>(root);
        checkpoints = std::make_unique<CheckpointStore>(root);
        worktrees = std::make_unique<GitMissionStore>(root);
        try {
            checkpoints->load();
            worktrees->load();
        } catch (const std::exception& error) {
            log_line("ERROR", "Missions: ", error.what());
        }
        missions = std::make_unique<EnduranceController>(*mission_workspace, *checkpoints, *worktrees, options.knowledge_binary, EndurancePreferences{});
        missions->set_callbacks(
            [this] { missions_dirty = true; },
            [this](const std::string& title, const std::string& text, bool error, const std::string& key) {
                log_line("INFO", title, " · ", text);
                broadcast("mission.notify", {{"title", title}, {"text", text}, {"error", error}, {"key", key}});
            },
            [](const EnduranceRun&) {});
        missions->load();
        mission_store = std::make_unique<EnduranceStore>(root);
        scheduler_lock = std::make_unique<SchedulerLock>(root, "stellar-ide serve on " + options.name);
        missions->set_scheduler(false);
    }

    json missions_state() {
        json list = json::array();
        for (const auto& workflow : workflows) {
            const auto* schedule = missions->schedule(workflow.path);
            list.push_back({{"path", workflow.path.string()}, {"name", workflow.name}, {"description", workflow.description},
                            {"steps", workflow.steps.size()}, {"input_default", workflow.input_default},
                            {"input_required", workflow.input_required},
                            {"recurrence", workflow.recurrence.enabled ? workflow.recurrence.expression : ""},
                            {"next_at", schedule && workflow.recurrence.enabled ? schedule->next_at : 0},
                            {"busy", missions->busy_workflow(workflow.path)}});
        }
        json runs = json::array();
        const auto& history = missions->runs();
        for (std::size_t i = 0; i < history.size() && i < 8; ++i) runs.push_back(run_summary(history[i]));
        return {{"workflows", list}, {"active", missions->active_run() ? run_summary(*missions->active_run()) : json(nullptr)},
                {"runs", runs}, {"scheduler", {{"here", scheduler_lock->held()}, {"holder", scheduler_lock->held() ? "" : scheduler_lock->holder()}}}};
    }

    // What a client shows of Automata, and whether this server is the one doing its work.
    json automata_state(std::int64_t now) {
        auto state = automata->to_json(now);
        state["here"] = automata_lock && automata_lock->held();
        state["holder"] = automata_lock ? automata_lock->holder() : std::string();
        return state;
    }

    void tick_missions() {
        const auto now = std::chrono::steady_clock::now();
        if (now >= next_mission_check) {
            next_mission_check = now + std::chrono::seconds(5);
            // The desktop app may edit missions; read them again, and claim the schedule when free.
            try {
                workflows = mission_store->load_workflows();
            } catch (const std::exception& error) {
                log_line("ERROR", "Missions: ", error.what());
            }
            const bool was = scheduler_lock->held();
            const bool owner = scheduler_lock->try_acquire();
            missions->set_scheduler(owner);
            if (owner != was) {
                log_line("INFO", (owner ? "Firing this workspace's scheduled missions" : "Another Stellar fires the scheduled missions"));
                missions_dirty = true;
            }
        }
        missions->tick(workflows);
        if (missions_dirty && now >= next_mission_broadcast) {
            missions_dirty = false;
            next_mission_broadcast = now + std::chrono::milliseconds(400);
            broadcast("missions.changed", missions_state());
        }
    }

    void respond(ws::Connection& client, const std::string& text) {
        json reply{{"jsonrpc", "2.0"}};
        try {
            const auto request = json::parse(text);
            reply["id"] = request.value("id", json());
            try {
                reply["result"] = handle(request.value("method", ""), request.value("params", json::object()));
            } catch (const std::invalid_argument& error) {
                reply["error"] = {{"code", -32601}, {"message", error.what()}};
            } catch (const std::exception& error) {
                reply["error"] = {{"code", -32000}, {"message", error.what()}};
            }
            if (!request.contains("id")) return;  // a notification wants no answer
        } catch (const std::exception&) {
            reply["id"] = nullptr;
            reply["error"] = {{"code", -32700}, {"message", "Not JSON"}};
        }
        client.send_text(reply.dump());
    }

    void broadcast(const std::string& method, const json& params) {
        const auto text = json{{"jsonrpc", "2.0"}, {"method", method}, {"params", params}}.dump();
        for (auto& client : clients) client->send_text(text);
    }

    void serve_once(int timeout_ms) {
        std::vector<pollfd> fds{{listen_fd, POLLIN, 0}};
        for (const auto& client : clients) fds.push_back({client->fd(), POLLIN, 0});
        // While a turn runs its events arrive through the service, so wait briefly.
        const bool active = !service->running_threads().empty() || (missions && missions->busy());
        const int wait = active ? std::min(timeout_ms, 30) : timeout_ms;
        if (::poll(fds.data(), fds.size(), wait) > 0) {
            if (fds[0].revents & POLLIN) accept_client();
            for (std::size_t i = 1; i < fds.size(); ++i) {
                if (!(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
                auto& client = *clients[i - 1];
                std::vector<std::string> messages;
                client.read(messages);
                for (const auto& message : messages) respond(client, message);
            }
        }
        // Liveness: ping everyone now and then; a client silent past the idle limit is gone.
        if (const auto now = std::chrono::steady_clock::now(); now >= next_ping) {
            next_ping = now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(options.ping_interval_seconds));
            for (auto& client : clients) {
                if (now - client->last_received() > std::chrono::duration<double>(options.idle_timeout_seconds)) {
                    log_line("WARN", "Closing a client silent for ", static_cast<int>(options.idle_timeout_seconds), "s");
                    client->close();
                } else {
                    client->ping();
                }
            }
        }
        // An unpaired device loses its connection within a few seconds.
        if (const auto now = std::chrono::steady_clock::now(); now >= next_device_check) {
            next_device_check = now + std::chrono::seconds(3);
            registry->load();
            for (auto& client : clients) {
                const auto& device = device_of[client.get()];
                if (device.empty()) continue;
                const bool paired = std::any_of(registry->devices().begin(), registry->devices().end(),
                                                [&](const auto& item) { return item.name == device; });
                if (!paired) {
                    log_line("WARN", "Unpaired ", device, ": closing its connection");
                    client->close();
                }
            }
        }
        std::erase_if(clients, [this](const auto& client) {
            if (client->open()) return false;
            device_of.erase(client.get());
            return true;
        });
        client_count = clients.size();
        if (missions) tick_missions();
        const auto events = owned_service ? service->poll() : std::exchange(published, {});
        // One Stellar works on the goals. The lock is its own: the app, open, fires the schedules and this still works.
        if (automata && automata_lock && automata_lock->try_acquire()) {
            const auto now = static_cast<std::int64_t>(std::time(nullptr));
            if (automata->advance(*service, events, now)) broadcast("automata.changed", automata_state(now));
        }
        for (const auto& event : events) {
            if (event.kind == ServiceEvent::Kind::ThreadChanged) {
                broadcast("thread.changed", {{"thread_id", event.thread_id}});
            } else if (event.kind == ServiceEvent::Kind::TurnEnded) {
                broadcast("turn.ended", {{"thread_id", event.thread_id}});
            } else {
                const auto& agent = event.event;
                auto params = event_to_json(agent);
                params["thread_id"] = event.thread_id;
                broadcast("turn.event", params);
            }
        }
    }
};

Server::Server() : impl_(std::make_unique<Impl>()) {}
Server::~Server() = default;

void Server::publish(const std::vector<ServiceEvent>& events) {
    impl_->published.insert(impl_->published.end(), events.begin(), events.end());
}

bool Server::start(const ServerOptions& options, std::string& error, CoreService* external) {
    impl_->options = options;
    if (impl_->options.name.empty()) impl_->options.name = host_name();
    if (!impl_->options.token.empty() && impl_->options.token.size() < 16) {
        error = "The pairing token is too short";
        return false;
    }
    impl_->registry = std::make_unique<DeviceRegistry>(options.devices);
    impl_->registry->load();
    std::error_code exists;
    if (!std::filesystem::is_directory(options.workspace, exists)) {
        error = "No workspace folder at " + options.workspace.string();
        return false;
    }
    impl_->listen_fd = ws::listen_tcp(options.bind, options.port, impl_->port, error);
    if (impl_->listen_fd < 0) return false;
    if (external) {
        impl_->service = external;
    } else {
        impl_->owned_service = std::make_unique<CoreService>(std::filesystem::absolute(options.workspace), options.knowledge_binary);
        impl_->service = impl_->owned_service.get();
    }
    if (options.missions) impl_->start_missions(std::filesystem::absolute(options.workspace));
    if (options.missions && impl_->owned_service) {
        impl_->automata = std::make_unique<Automata>(std::filesystem::absolute(options.workspace));
        impl_->automata->load();
        impl_->automata_lock = std::make_unique<SchedulerLock>(std::filesystem::absolute(options.workspace), "the background service on " + impl_->options.name, "automata.lock");
    }
    return true;
}

void Server::serve_once(int timeout_ms) { impl_->serve_once(timeout_ms); }

void Server::run(const std::atomic<bool>& stop) {
    while (!stop.load()) impl_->serve_once(250);
}

int Server::port() const { return impl_->port; }
const ServerOptions& Server::options() const { return impl_->options; }
std::size_t Server::clients() const { return impl_->client_count.load(); }
bool Server::idle() const {
    if (impl_->service && !impl_->service->running_threads().empty()) return false;
    if (impl_->missions && impl_->missions->busy()) return false;
    if (impl_->automata && impl_->automata->working()) return false;
    return true;
}

} // namespace stellar
