#pragma once

#include "service.hpp"

#include <nlohmann/json.hpp>

#include <atomic>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// Stellar as a server, and the desktop app as its client, in the manner of a remote agent IDE:
// `stellar-ide serve` runs the core for a workspace without a window, and paired clients start,
// follow and stop chat turns on it over JSON-RPC 2.0 carried by WebSocket messages.
//
// Requests (client → server):
//   hello                                  → {name, workspace, version, harnesses[]}
//   threads.list                           → [{id, title, updated_at, harness, agent, failed, running}]
//   threads.get    {id}                    → {id, title, ..., messages[{role, text, user, at}]}
//   turn.start     {thread_id?, prompt, mode, harness, model?, effort?} → {thread_id}
//   turn.stop      {thread_id}             → {stopped}
//   threads.archive {id, archived?}        → {archived}   (archived chats leave threads.list)
//   files.list     {path?}                 → [{name, dir, size}]   (read-only, inside the workspace, no .git)
//   files.read     {path}                  → {path, text, size, truncated}  (text files, the first 256 KB)
//   missions.list                          → {workflows[], active, runs[], scheduler{here, holder}}
//   mission.start  {path, input?}          → {run_id}
//   mission.stop / mission.approve {approved} / mission.resume {run_id}
//   automata.get                           → {on, working, stopped, goals[], items[], log[], steps_today, spent_today, here, …}
//   automata.set {on} / automata.wake / automata.stop → the same (limits change at the computer)
//   automata.goal {text}                   → the same; an agent writes the loose words as a goal in the intent
//   automata.say {slug, text}              → the same; the person speaks to one of them, and it answers at once (automatons[].talk)
// Notifications (server → client):
//   turn.event     {thread_id, kind, text, name, detail, tool_id, is_error, cost_usd}
//   thread.changed {thread_id}
//   turn.ended     {thread_id}
//   missions.changed {same as missions.list}
//   automata.changed {same as automata.get}
//   mission.notify {title, text, error, key}   (a run needs approval, failed, or finished)
namespace stellar {

// An agent event as the protocol carries it (turn.event's params, beside thread_id): every field of
// ClaudeEvent, so a client can drive the same views the desktop app drives from a local run.
nlohmann::json event_to_json(const ClaudeEvent& event);
ClaudeEvent event_from_json(const nlohmann::json& value);

// A server this machine has paired with, or this machine's own share.
struct RemoteServer {
    std::string name;   // what the server calls itself (its host name)
    std::string host;   // a Tailscale IP or MagicDNS name, or any reachable address
    int port = 0;
    std::string token;  // the pairing secret
};

constexpr int default_server_port = 47821;

// stellar://HOST:PORT/?token=TOKEN&name=NAME, the link a server shows to pair a client.
std::string pairing_link(const RemoteServer& server);
std::optional<RemoteServer> parse_pairing_link(const std::string& link);
// http://HOST:PORT/#token=TOKEN&name=NAME: the same pairing for a browser. The token rides in the
// fragment, which the browser never sends to the server or its logs; the page reads it there.
std::string web_link(const RemoteServer& server);

// A login service that keeps `stellar-ide serve` running after logout and restarts it: a launchd
// agent on macOS, a systemd user unit on Linux. `arguments` is the full command line.
struct ServiceDefinition {
    std::filesystem::path file;  // where the definition is written
    std::string label;           // dev.stellar.serve.<workspace>
    std::string content;
};
ServiceDefinition service_definition(const std::vector<std::string>& arguments, const std::filesystem::path& workspace,
                                     bool macos);

// ~/.config/stellar/ (or $XDG_CONFIG_HOME/stellar/).
std::filesystem::path stellar_config_folder();

// The servers this machine has paired with, kept in remotes.json.
class RemoteStore {
public:
    explicit RemoteStore(std::filesystem::path file = stellar_config_folder() / "remotes.json");
    void load();
    void save() const;
    const std::vector<RemoteServer>& servers() const { return servers_; }
    // Adds the server, or replaces the one at the same host and port.
    void add(const RemoteServer& server);
    void remove(const std::string& host, int port);

private:
    std::filesystem::path file_;
    std::vector<RemoteServer> servers_;
};

// A device paired with this machine's server, with its own secret: unpairing one device leaves
// the others paired.
struct PairedDevice {
    std::string name;
    std::string token;
    std::int64_t created_at = 0;
    std::int64_t last_seen = 0;
};

// This machine's share: its port and its paired devices, kept in server.json (0600). A server
// reads it again on every connection, so pairing or unpairing from the desktop app or the command
// line takes effect without a restart. A server.json from before devices (one shared token) keeps
// working: that token becomes the device "First device".
class DeviceRegistry {
public:
    explicit DeviceRegistry(std::filesystem::path file = stellar_config_folder() / "server.json");
    void load();
    void save() const;
    int port() const { return port_; }
    const std::vector<PairedDevice>& devices() const { return devices_; }
    // Pairs a new device under `name` (made unique) with a fresh token, saves, and returns it.
    PairedDevice pair(const std::string& name);
    bool unpair(const std::string& name);
    // The device holding `token`, compared in constant time; null when none does.
    const PairedDevice* match(const std::string& token) const;
    void touch(const std::string& name);

private:
    std::filesystem::path file_;
    int port_ = default_server_port;
    std::vector<PairedDevice> devices_;
    // Reads, changes and saves under an flock on server.json.lock: the desktop app, a server and the
    // command line all change this file, and none may drop what another just wrote.
    template <typename Change>
    void change(Change change);
};

struct ServerOptions {
    std::filesystem::path workspace;
    std::filesystem::path knowledge_binary;
    std::string bind = "127.0.0.1";  // the address to listen on: loopback, a Tailscale IP, 0.0.0.0
    int port = default_server_port;
    std::string token;               // one more accepted secret besides the paired devices (tests)
    std::filesystem::path devices = stellar_config_folder() / "server.json";
    std::string name;                // shown to clients; defaults to the host name
    bool tailnet_only = false;       // accept only loopback and Tailscale (100.64.0.0/10, fd7a:115c:a1e0::/48) peers
    // Run missions and fire their schedules (when this process holds the workspace's scheduler
    // lock). The desktop app's own share leaves them to the app, which runs them already.
    bool missions = true;
    // Abuse limits: connections served at once, and failed handshakes an address may make in a
    // minute before it is refused, without a handshake, for the next minute.
    std::size_t max_clients = 32;
    // How long an accepted connection may take to send its handshake. The desktop app serves its
    // share on the interface thread, so it keeps this short: a slow peer must not freeze the window.
    int handshake_timeout_ms = 5000;
    // Liveness: every client is pinged this often, and closed after this long without a byte
    // (a pong counts), so a device that vanished from the network does not hold a slot.
    double ping_interval_seconds = 20.0;
    double idle_timeout_seconds = 60.0;
    int max_failures_per_minute = 5;
};

// The command line a login service starts: `executable` (stellar-ide gets "serve"), then the
// workspace, port and listening choice with their values; --tailscale finds its address at start.
std::vector<std::string> service_command(const std::filesystem::path& executable, const std::filesystem::path& workspace,
                                         const ServerOptions& options, bool tailscale, const std::string& pairing_address);

// The server loop. start() listens; run() serves until `stop` is set. It owns a CoreService for
// the workspace and runs it on the serving thread.
class Server {
public:
    Server();
    ~Server();
    // Serves a CoreService of its own, or `external` (the desktop app's), which its owner polls and
    // hands over with publish() on the thread that calls serve_once().
    bool start(const ServerOptions& options, std::string& error, CoreService* external = nullptr);
    void publish(const std::vector<ServiceEvent>& events);
    void run(const std::atomic<bool>& stop);
    // Serves for at most `timeout_ms`: accepts, reads requests, advances turns, sends events.
    void serve_once(int timeout_ms);
    int port() const;
    const ServerOptions& options() const;
    std::size_t clients() const;
    // Nothing is under way here: no chat turn, no mission, no automaton's turn or check. A moment it can be replaced in.
    bool idle() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// `relative` inside `root` (no "..", no absolute path, no symlink out of it), or nullopt.
std::optional<std::filesystem::path> path_inside(const std::filesystem::path& root, const std::string& relative);

// True for loopback and Tailscale addresses.
bool tailnet_or_loopback(const std::string& address);

// The command line `stellar-ide serve …` and `stellar-ide-server …`: parses the options, prints
// the pairing link, and serves until interrupted. Returns the process exit code.
int serve_main(int argc, char** argv, const std::filesystem::path& knowledge_binary);

// A connection to a Stellar server. connect() blocks briefly for the handshake; afterwards a reader
// thread queues what arrives and calls stellar::wake(), and the owner drains it on its own thread.
class RemoteClient {
public:
    struct Message {
        bool response = false;  // an answer to call() (id, result or error), else a notification
        int id = 0;
        nlohmann::json result;
        std::string error;
        std::string method;     // a notification's method
        nlohmann::json params;
    };

    RemoteClient();
    ~RemoteClient();
    bool connect(const RemoteServer& server, std::string& error, int timeout_ms = 4000);
    void disconnect();
    bool connected() const;
    // Sends a request and returns its id; the answer arrives through drain(). 0 when not connected.
    int call(const std::string& method, const nlohmann::json& params = nlohmann::json::object());
    std::vector<Message> drain();
    // Waits up to `timeout_ms` for the answer to `id`, keeping any other messages for drain().
    std::optional<Message> wait(int id, int timeout_ms);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace stellar
