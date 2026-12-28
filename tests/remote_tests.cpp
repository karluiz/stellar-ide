// Stellar as a server: pairing links, the tailnet filter, the WebSocket layer, and a client that
// pairs, runs a chat turn on the server and follows it, all over loopback.
#include "endurance.hpp"
#include "remote.hpp"
#include "scheduler_lock.hpp"
#include "tailscale.hpp"
#include "websocket.hpp"
#include "web_client.hpp"

#include <sys/socket.h>
#include <unistd.h>
#include "workspace.hpp"

#include <atomic>
#include <ctime>
#include <functional>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string hex(const std::string& bytes) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    for (const unsigned char c : bytes) { out.push_back(digits[c >> 4]); out.push_back(digits[c & 15]); }
    return out;
}

void link_tests() {
    stellar::RemoteServer server{"Dev box", "dev-box.tail1234.ts.net", 47821, "0123456789abcdef0123456789abcdef"};
    const auto link = stellar::pairing_link(server);
    expect(link == "stellar://dev-box.tail1234.ts.net:47821/?token=0123456789abcdef0123456789abcdef&name=Dev%20box",
           "the pairing link is not in the documented form");
    const auto parsed = stellar::parse_pairing_link("  " + link + "\n");
    expect(parsed && parsed->host == server.host && parsed->port == 47821 && parsed->token == server.token && parsed->name == "Dev box",
           "a pairing link did not round-trip");
    const auto v6 = stellar::parse_pairing_link("stellar://[fd7a:115c:a1e0::1]:9000/?token=abc");
    expect(v6 && v6->host == "fd7a:115c:a1e0::1" && v6->port == 9000 && v6->name == v6->host, "an IPv6 link was not parsed");
    expect(!stellar::parse_pairing_link("https://example.com/?token=abc"), "a web link was taken for a pairing link");
    expect(!stellar::parse_pairing_link("stellar://host:47821/"), "a link without a token was accepted");

    expect(stellar::tailnet_or_loopback("100.64.0.1") && stellar::tailnet_or_loopback("100.127.255.254"), "a Tailscale address was refused");
    expect(stellar::tailnet_or_loopback("127.0.0.1") && stellar::tailnet_or_loopback("::1"), "loopback was refused");
    expect(stellar::tailnet_or_loopback("fd7a:115c:a1e0:ab12::1"), "a Tailscale IPv6 address was refused");
    expect(!stellar::tailnet_or_loopback("100.128.0.1") && !stellar::tailnet_or_loopback("192.168.1.5") &&
           !stellar::tailnet_or_loopback("8.8.8.8"), "an address outside the tailnet was accepted");

    stellar::ClaudeEvent tool;
    tool.kind = stellar::EventKind::ToolFinished;
    tool.tool_id = "t1";
    tool.name = "Read";
    tool.is_error = true;
    tool.input_tokens = 1200;
    tool.has_usage = true;
    const auto back = stellar::event_from_json(stellar::event_to_json(tool));
    expect(back.kind == stellar::EventKind::ToolFinished && back.tool_id == "t1" && back.is_error && back.input_tokens == 1200 && back.has_usage,
           "an agent event did not survive the protocol");
    expect(hex(stellar::ws::sha1("abc")) == "a9993e364706816aba3e25717850c26c9cd0d89d", "SHA-1 is wrong");
    expect(stellar::ws::accept_key("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", "the WebSocket accept key is wrong");
}

void server_tests(const std::filesystem::path& root) {
    const auto bin = root / "bin";
    const auto workspace = root / "workspace";
    std::filesystem::create_directories(bin);
    std::filesystem::create_directories(workspace);
    stellar::write_file(bin / "claude",
        "#!/bin/sh\n"
        "cat >/dev/null\n"
        "echo '{\"type\":\"system\",\"subtype\":\"init\",\"session_id\":\"remote-session\",\"model\":\"fake\"}'\n"
        "sleep 0.2\n"
        "echo '{\"type\":\"stream_event\",\"session_id\":\"remote-session\",\"event\":{\"type\":\"content_block_delta\",\"delta\":{\"type\":\"text_delta\",\"text\":\"Hi \"}}}'\n"
        "echo '{\"type\":\"assistant\",\"parent_tool_use_id\":null,\"message\":{\"id\":\"m1\",\"content\":[{\"type\":\"text\",\"text\":\"Hi from the remote workspace\"}]}}'\n"
        "echo '{\"type\":\"result\",\"subtype\":\"success\",\"result\":\"done\",\"is_error\":false}'\n");
    std::filesystem::permissions(bin / "claude", std::filesystem::perms::owner_all);
    const std::string path = bin.string() + ":" + (std::getenv("PATH") ? std::getenv("PATH") : "");
    setenv("PATH", path.c_str(), 1);

    stellar::ServerOptions options;
    options.workspace = workspace;
    options.knowledge_binary = bin / "knowledge";
    options.port = 0;
    options.token = "test-token-0123456789abcdef";
    options.name = "Test server";
    options.tailnet_only = true;  // loopback still counts
    stellar::Server server;
    std::string error;
    expect(server.start(options, error), "the server did not start");
    std::atomic<bool> stop{false};
    std::thread serving([&] { server.run(stop); });
    struct Join {
        std::atomic<bool>& stop;
        std::thread& thread;
        ~Join() { stop = true; if (thread.joinable()) thread.join(); }
    } join{stop, serving};

    stellar::RemoteServer remote{"Test server", "127.0.0.1", server.port(), "wrong-token-0123456789abcdef"};
    stellar::RemoteClient refused;
    expect(!refused.connect(remote, error) && error.find("pairing token") != std::string::npos, "a wrong token was not refused");

    remote.token = options.token;
    stellar::RemoteClient client;
    expect(client.connect(remote, error), "the client could not pair");
    auto hello = client.wait(client.call("hello"), 3000);
    expect(hello && hello->error.empty() && hello->result.value("name", "") == "Test server", "hello did not answer");
    // Automata is off until someone turns it on; a device may do that, and nothing else of its settings.
    auto automata = client.wait(client.call("automata.get"), 3000);
    expect(automata && automata->error.empty() && !automata->result.value("on", true) && automata->result["automatons"].empty(), "automata starts off, with no goal");
    automata = client.wait(client.call("automata.set", {{"on", true}, {"day_limit_usd", 999.0}}), 3000);
    expect(automata && automata->result.value("on", false) && automata->result.value("day_limit_usd", 0.0) == 20.0, "a device turns it on but cannot raise its limit");
    automata = client.wait(client.call("automata.set", {{"on", false}}), 3000);
    expect(automata && !automata->result.value("on", true), "and off again");

    auto started = client.wait(client.call("turn.start", {{"prompt", "Greet the remote user"}, {"mode", "ask"}, {"harness", "claude"}}), 3000);
    expect(started && started->error.empty(), "a remote turn did not start");
    const auto thread_id = started->result.value("thread_id", "");
    expect(!thread_id.empty(), "a remote turn returned no chat");

    bool saw_delta = false, saw_message = false, ended = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!ended && std::chrono::steady_clock::now() < deadline) {
        for (const auto& message : client.drain()) {
            if (message.method == "turn.event" && message.params.value("thread_id", "") == thread_id) {
                const auto kind = message.params.value("kind", "");
                saw_delta = saw_delta || kind == "delta";
                saw_message = saw_message || (kind == "message" && message.params.value("text", "") == "Hi from the remote workspace");
            }
            if (message.method == "turn.ended" && message.params.value("thread_id", "") == thread_id) ended = true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    expect(ended, "the remote turn never ended");
    expect(saw_delta && saw_message, "the remote turn's events did not stream to the client");

    auto list = client.wait(client.call("threads.list"), 3000);
    expect(list && list->result.is_array() && list->result.size() == 1 && list->result[0].value("title", "") == "Greet the remote user",
           "the remote chat list is wrong");
    auto detail = client.wait(client.call("threads.get", {{"id", thread_id}}), 3000);
    expect(detail && detail->result["messages"].size() == 3 && detail->result["messages"][1].value("text", "") == "Hi from the remote workspace" &&
           detail->result["messages"][2].contains("close"),
           "the remote chat's conversation is wrong");
    // /health answers a status check, without any secret.
    {
        std::string error_text;
        const int fd = stellar::ws::connect_tcp("127.0.0.1", server.port(), 2000, error_text);
        const std::string request = "GET /health HTTP/1.1\r\nHost: x\r\n\r\n";
        ::send(fd, request.data(), request.size(), 0);
        std::string response;
        char chunk[4096];
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (std::chrono::steady_clock::now() < deadline) {
            const auto got = ::recv(fd, chunk, sizeof(chunk), 0);
            if (got > 0) response.append(chunk, static_cast<std::size_t>(got));
            else if (got == 0) break;
            else std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        ::close(fd);
        const auto body = nlohmann::json::parse(response.substr(response.find("\r\n\r\n") + 4));
        expect(body.value("name", "") == "Test server" && body.value("clients", 0) >= 1 && body.contains("uptime_seconds"),
               "/health did not describe the server");
        expect(response.find(options.token) == std::string::npos && response.find(workspace.string()) == std::string::npos,
               "/health gave away a secret or the workspace path");
    }
    // "/" without an upgrade serves the web client, which holds no secret.
    {
        std::string error_text;
        const int fd = stellar::ws::connect_tcp("127.0.0.1", server.port(), 2000, error_text);
        expect(fd >= 0, "could not reach the server over HTTP");
        const std::string request = "GET / HTTP/1.1\r\nHost: x\r\n\r\n";
        ::send(fd, request.data(), request.size(), 0);
        std::string response;
        char chunk[8192];
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (std::chrono::steady_clock::now() < deadline) {
            const auto got = ::recv(fd, chunk, sizeof(chunk), 0);
            if (got > 0) response.append(chunk, static_cast<std::size_t>(got));
            else if (got == 0) break;
            else std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        ::close(fd);
        expect(response.rfind("HTTP/1.1 200", 0) == 0 && response.find("Content-Security-Policy: default-src 'none'") != std::string::npos,
               "the web client was not served with its security policy");
        expect(response.find("<title>Stellar</title>") != std::string::npos && response.find(options.token) == std::string::npos,
               "the web client page is wrong or carries a secret");
    }
    // Files, read-only and inside the workspace only.
    stellar::write_file(workspace / "docs" / "notes.md", "# Notes\nremote read\n");
    std::filesystem::create_directory_symlink(root, workspace / "escape");
    auto listing = client.wait(client.call("files.list", {{"path", ""}}), 3000);
    expect(listing && listing->error.empty() && !listing->result.empty() && listing->result[0].value("dir", false),
           "the workspace's files were not listed, folders first");
    auto file = client.wait(client.call("files.read", {{"path", "docs/notes.md"}}), 3000);
    expect(file && file->result.value("text", "") == "# Notes\nremote read\n", "a workspace file was not read");
    for (const char* outside : {"../secret.txt", "/etc/passwd", "escape/bin/claude", ".git/config"}) {
        auto refused = client.wait(client.call("files.read", {{"path", outside}}), 3000);
        expect(refused && !refused->error.empty(), "a path outside the workspace was read");
    }
    auto archived = client.wait(client.call("threads.archive", {{"id", thread_id}}), 3000);
    expect(archived && archived->error.empty(), "a chat could not be archived");
    auto after = client.wait(client.call("threads.list"), 3000);
    expect(after && after->result.empty(), "an archived chat stayed in the list");
    auto unknown = client.wait(client.call("files.delete"), 3000);
    expect(unknown && !unknown->error.empty(), "an unknown method did not fail");
    // The chat is the workspace's own: the desktop app opening it sees the same thread.
    expect(stellar::read_file(workspace / ".stellar" / "threads.json").find("Greet the remote user") != std::string::npos,
           "the remote chat was not stored in the workspace");
}


// Waits for missions.changed until `done` accepts the state; returns the last state seen.
nlohmann::json wait_missions(stellar::RemoteClient& client, const std::function<bool(const nlohmann::json&)>& done, int seconds = 20) {
    nlohmann::json state;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (std::chrono::steady_clock::now() < deadline) {
        for (const auto& message : client.drain()) {
            if (message.method == "missions.changed") state = message.params;
            if (!state.is_null() && done(state)) return state;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return state;
}

void scheduler_lock_tests(const std::filesystem::path& root) {
    std::filesystem::create_directories(root / "locked");
    stellar::SchedulerLock first(root / "locked", "first holder");
    stellar::SchedulerLock second(root / "locked", "second holder");
    expect(first.try_acquire() && first.held(), "a free scheduler lock was not taken");
    expect(!second.try_acquire(), "two holders took the same scheduler lock");
    expect(second.holder().find("first holder") == 0, "the lock does not say who holds it");
    first.release();
    expect(second.try_acquire(), "a released scheduler lock could not be taken");
}

void mission_tests(const std::filesystem::path& root) {
    const auto workspace = root / "missions-workspace";
    std::filesystem::create_directories(workspace);
    stellar::EnduranceStore store(workspace);
    auto workflow = store.create_workflow("claude");
    // A second mission, scheduled every minute and already due, fires with no interface at all.
    auto scheduled = store.create_workflow("claude");
    scheduled.name = "Nightly check";
    scheduled.steps.resize(1);  // research only: no approval gate
    scheduled.steps[0].needs.clear();
    scheduled.recurrence.enabled = true;
    scheduled.recurrence.expression = "* * * * *";
    store.save_workflow(scheduled);

    stellar::ServerOptions options;
    options.workspace = workspace;
    options.port = 0;
    options.token = "mission-token-0123456789abcdef";
    auto server = std::make_unique<stellar::Server>();
    std::string error;
    expect(server->start(options, error), "the mission server did not start");
    std::atomic<bool> stop{false};
    std::thread serving([&] { server->run(stop); });
    struct Join {
        std::atomic<bool>& stop;
        std::thread& thread;
        ~Join() { stop = true; if (thread.joinable()) thread.join(); }
    } join{stop, serving};

    stellar::RemoteClient client;
    expect(client.connect({"Missions", "127.0.0.1", server->port(), options.token}, error), "the mission client could not pair");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    auto listed = client.wait(client.call("missions.list"), 3000);
    expect(listed && listed->error.empty() && listed->result["workflows"].size() == 2, "the server did not list the workspace's missions");
    expect(listed->result["scheduler"].value("here", false), "the server did not take the free scheduler role");

    auto started = client.wait(client.call("mission.start", {{"path", workflow.path.string()}, {"input", "Check the remote build"}}), 3000);
    expect(started && started->error.empty(), "a mission did not start on the server");
    auto state = wait_missions(client, [](const auto& value) { return !value["active"].is_null() && !value["active"]["approval"].is_null(); });
    expect(!state["active"].is_null() && !state["active"]["approval"].is_null(), "the mission did not stop at its approval gate");
    auto approved = client.wait(client.call("mission.approve", {{"approved", true}}), 3000);
    expect(approved && approved->error.empty(), "the approval was not accepted");
    state = wait_missions(client, [](const auto& value) {
        return !value["runs"].empty() && value["runs"][0].value("status", "") == "succeeded" && !value["runs"][0].value("scheduled", true);
    });
    expect(!state["runs"].empty() && state["runs"][0].value("status", "") == "succeeded", "the approved mission did not finish on the server");

    // Make the scheduled mission due now; the server reads the schedule when it takes the role.
    const auto key = scheduled.path.generic_string();
    stellar::write_file(workspace / ".stellar" / "endurance" / "schedule.json",
                        nlohmann::json{{key, {{"next_at", static_cast<std::int64_t>(std::time(nullptr)) - 1}, {"last_at", 0}, {"queued", false}}}}.dump());
    stop = true;
    serving.join();
    client.disconnect();
    server.reset();  // releases its scheduler lock, as a stopped server does
    stellar::Server again;
    options.port = 0;
    expect(again.start(options, error), "the mission server did not restart");
    std::atomic<bool> stop_again{false};
    std::thread serving_again([&] { again.run(stop_again); });
    Join join_again{stop_again, serving_again};
    stellar::RemoteClient follower;
    expect(follower.connect({"Missions", "127.0.0.1", again.port(), options.token}, error), "the follower could not pair");
    state = wait_missions(follower, [](const auto& value) {
        for (const auto& run : value["runs"]) if (run.value("scheduled", false) && run.value("status", "") == "succeeded") return true;
        return false;
    });
    bool fired = false;
    for (const auto& run : state["runs"]) fired = fired || (run.value("scheduled", false) && run.value("workflow", "") == "Nightly check");
    expect(fired, "the due scheduled mission did not fire on the headless server");
}


void device_tests(const std::filesystem::path& root) {
    // An old server.json (one shared token) keeps its pairing as a device.
    const auto legacy_file = root / "legacy-server.json";
    stellar::write_file(legacy_file, R"({"token":"legacy-token-0123456789abcdef","port":47821})");
    stellar::DeviceRegistry legacy(legacy_file);
    legacy.load();
    expect(legacy.devices().size() == 1 && legacy.match("legacy-token-0123456789abcdef"), "the shared token was not kept as a device");

    const auto file = root / "devices.json";
    stellar::DeviceRegistry registry(file);
    const auto phone = registry.pair("Phone");
    const auto laptop = registry.pair("Phone");  // a taken name gets a number
    expect(laptop.name == "Phone 2" && phone.token != laptop.token, "a second device did not get its own name and token");
    expect(registry.match(phone.token)->name == "Phone" && !registry.match("nope-0123456789abcdef"), "a device token did not match");

    const auto workspace = root / "devices-workspace";
    std::filesystem::create_directories(workspace);
    stellar::ServerOptions options;
    options.workspace = workspace;
    options.port = 0;
    options.devices = file;
    options.missions = false;
    stellar::Server server;
    std::string error;
    expect(server.start(options, error), "the device server did not start");
    std::atomic<bool> stop{false};
    std::thread serving([&] { server.run(stop); });
    struct Join {
        std::atomic<bool>& stop;
        std::thread& thread;
        ~Join() { stop = true; if (thread.joinable()) thread.join(); }
    } join{stop, serving};

    stellar::RemoteClient first, second, late;
    expect(first.connect({"S", "127.0.0.1", server.port(), phone.token}, error), "the first device could not connect");
    expect(second.connect({"S", "127.0.0.1", server.port(), laptop.token}, error), "the second device could not connect");
    // A device paired while the server runs connects at once.
    const auto tablet = stellar::DeviceRegistry(file).pair("Tablet");
    expect(late.connect({"S", "127.0.0.1", server.port(), tablet.token}, error), "a device paired after start could not connect");

    expect(stellar::DeviceRegistry(file).unpair("Phone"), "unpairing failed");
    bool closed = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    while (!closed && std::chrono::steady_clock::now() < deadline) {
        for (const auto& message : first.drain()) closed = closed || message.method == "connection.closed";
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    expect(closed, "an unpaired device kept its connection");
    auto hello = second.wait(second.call("hello"), 3000);
    expect(hello && hello->error.empty(), "unpairing one device disconnected another");
    stellar::RemoteClient again;
    expect(!again.connect({"S", "127.0.0.1", server.port(), phone.token}, error), "an unpaired device could connect again");
    stellar::DeviceRegistry seen(file);
    seen.load();
    expect(seen.devices().size() == 2 && seen.devices()[0].last_seen > 0, "connecting did not record when a device was last seen");
}

// The server counts its clients on its own thread: wait for the count, at most five seconds.
bool wait_for_clients(const stellar::Server& server, std::size_t count) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (server.clients() != count && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return server.clients() == count;
}

void abuse_tests(const std::filesystem::path& root) {
    const auto workspace = root / "abuse-workspace";
    std::filesystem::create_directories(workspace);
    stellar::ServerOptions options;
    options.workspace = workspace;
    options.port = 0;
    options.token = "abuse-token-0123456789abcdef";
    options.devices = root / "abuse-devices.json";
    options.missions = false;
    options.max_clients = 2;
    options.max_failures_per_minute = 3;
    stellar::Server server;
    std::string error;
    expect(server.start(options, error), "the abuse server did not start");
    std::atomic<bool> stop{false};
    std::thread serving([&] { server.run(stop); });
    struct Join {
        std::atomic<bool>& stop;
        std::thread& thread;
        ~Join() { stop = true; if (thread.joinable()) thread.join(); }
    } join{stop, serving};
    const stellar::RemoteServer good{"S", "127.0.0.1", server.port(), options.token};
    stellar::RemoteClient a, b, c;
    expect(a.connect(good, error) && b.connect(good, error), "two clients could not connect");
    expect(!c.connect(good, error), "a client past the connection limit was served");
    a.disconnect();
    wait_for_clients(server, 1);
    expect(c.connect(good, error), "a freed slot was not offered again");
    c.disconnect();
    b.disconnect();
    wait_for_clients(server, 0);
    // Connections that close before a handshake (a browser's speculative ones) do not count.
    for (int i = 0; i < 6; ++i) {
        const int fd = stellar::ws::connect_tcp("127.0.0.1", server.port(), 2000, error);
        if (fd >= 0) ::close(fd);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    stellar::RemoteClient after_empty;
    expect(after_empty.connect(good, error), "connections without a handshake blocked the address");
    after_empty.disconnect();
    wait_for_clients(server, 0);
    // Three wrong tokens block the address, even for the right token, for a minute.
    stellar::RemoteServer wrong = good;
    wrong.token = "wrong-token-0123456789abcdef";
    for (int i = 0; i < 3; ++i) {
        stellar::RemoteClient guess;
        expect(!guess.connect(wrong, error), "a wrong token was accepted");
    }
    stellar::RemoteClient late;
    expect(!late.connect(good, error, 1500), "an address that kept failing was still heard");
}

void liveness_tests(const std::filesystem::path& root) {
    const auto workspace = root / "live-workspace";
    std::filesystem::create_directories(workspace);
    stellar::ServerOptions options;
    options.workspace = workspace;
    options.port = 0;
    options.token = "live-token-0123456789abcdef";
    options.devices = root / "live-devices.json";
    options.missions = false;
    options.ping_interval_seconds = 0.2;
    options.idle_timeout_seconds = 1.0;
    stellar::Server server;
    std::string error;
    expect(server.start(options, error), "the liveness server did not start");
    std::atomic<bool> stop{false};
    std::thread serving([&] { server.run(stop); });
    struct Join {
        std::atomic<bool>& stop;
        std::thread& thread;
        ~Join() { stop = true; if (thread.joinable()) thread.join(); }
    } join{stop, serving};
    // A client that answers pings (RemoteClient does) stays; one that never reads is dropped.
    stellar::RemoteClient alive;
    expect(alive.connect({"S", "127.0.0.1", server.port(), options.token}, error), "the live client could not connect");
    const int mute = stellar::ws::connect_tcp("127.0.0.1", server.port(), 2000, error);
    expect(mute >= 0 && stellar::ws::client_handshake(mute, "127.0.0.1", "/rpc?token=" + options.token, error), "the mute client could not connect");
    expect(wait_for_clients(server, 2), "the server did not register both clients");
    wait_for_clients(server, 1);
    expect(server.clients() == 1, "a client that never answered was not dropped, or a live one was");
    auto hello = alive.wait(alive.call("hello"), 2000);
    expect(hello && hello->error.empty(), "a client answering pings lost its connection");
    ::close(mute);
}

// A device that connects while a turn streams gets the rest of it whole (frames sent with the
// handshake's answer included), up to the turn's end.
void midstream_tests(const std::filesystem::path& root) {
    const auto bin = root / "stream-bin";
    const auto workspace = root / "stream-workspace";
    std::filesystem::create_directories(bin);
    std::filesystem::create_directories(workspace);
    std::string script = "#!/bin/sh\ncat >/dev/null\necho '{\"type\":\"system\",\"subtype\":\"init\",\"session_id\":\"s\"}'\n";
    for (int i = 0; i < 40; ++i) {
        script += "echo '{\"type\":\"stream_event\",\"event\":{\"type\":\"content_block_delta\",\"delta\":{\"type\":\"text_delta\",\"text\":\"" +
                  std::string(200, static_cast<char>('a' + i % 26)) + "\"}}}'\nsleep 0.03\n";
    }
    script += "echo '{\"type\":\"result\",\"subtype\":\"success\",\"result\":\"done\",\"is_error\":false}'\n";
    stellar::write_file(bin / "claude", script);
    std::filesystem::permissions(bin / "claude", std::filesystem::perms::owner_all);
    const std::string old_path = std::getenv("PATH") ? std::getenv("PATH") : "";
    setenv("PATH", (bin.string() + ":" + old_path).c_str(), 1);

    stellar::ServerOptions options;
    options.workspace = workspace;
    options.port = 0;
    options.token = "stream-token-0123456789abcdef";
    options.devices = root / "stream-devices.json";
    options.missions = false;
    stellar::Server server;
    std::string error;
    expect(server.start(options, error), "the stream server did not start");
    std::atomic<bool> stop{false};
    std::thread serving([&] { server.run(stop); });
    struct Join {
        std::atomic<bool>& stop;
        std::thread& thread;
        ~Join() { stop = true; if (thread.joinable()) thread.join(); }
    } join{stop, serving};
    const stellar::RemoteServer remote{"S", "127.0.0.1", server.port(), options.token};
    stellar::RemoteClient starter, late;
    expect(starter.connect(remote, error), "the starter could not connect");
    auto started = starter.wait(starter.call("turn.start", {{"prompt", "Stream a lot"}, {"mode", "ask"}, {"harness", "claude"}}), 3000);
    expect(started && started->error.empty(), "the streaming turn did not start");
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    expect(late.connect(remote, error), "a device could not connect mid-stream");
    int deltas = 0;
    bool ended = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!ended && std::chrono::steady_clock::now() < deadline) {
        for (const auto& message : late.drain()) {
            if (message.method == "turn.event" && message.params.value("kind", "") == "delta") {
                expect(message.params.value("text", "").size() == 200, "a delta arrived damaged");
                ++deltas;
            }
            if (message.method == "turn.ended") ended = true;
            expect(message.method != "connection.closed", "the mid-stream connection broke");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    expect(ended && deltas > 0, "a device that joined mid-stream did not follow the turn to its end");
    setenv("PATH", old_path.c_str(), 1);
}

void link_and_service_tests() {
    stellar::RemoteServer server{"Dev box", "dev.tail1234.ts.net", 47821, "abc0123456789abcdef"};
    expect(stellar::web_link(server) == "http://dev.tail1234.ts.net:47821/#token=abc0123456789abcdef&name=Dev%20box",
           "the web link is not in the documented form");
    // The service's command keeps every option's value (it lost them once and restarted in a loop).
    stellar::ServerOptions parsed;
    parsed.port = 9000;
    parsed.name = "Dev box";
    const auto tailnet = stellar::service_command("/opt/stellar/stellar-ide", "/Users/me/My Project", parsed, true, "dev.ts.net");
    expect(tailnet == std::vector<std::string>{"/opt/stellar/stellar-ide", "serve", "--workspace", "/Users/me/My Project", "--port", "9000",
                                               "--tailscale", "--name", "Dev box"}, "the tailnet service command");
    parsed.bind = "0.0.0.0";
    const auto lan = stellar::service_command("/usr/bin/stellar-ide-server", "/srv/p", parsed, false, "box.local");
    expect(lan == std::vector<std::string>{"/usr/bin/stellar-ide-server", "--workspace", "/srv/p", "--port", "9000", "--bind", "0.0.0.0",
                                           "--pairing-address", "box.local", "--name", "Dev box"}, "the bound service command");
    const std::vector<std::string> command{"/opt/stellar/stellar-ide", "serve", "--workspace", "/Users/me/My Project", "--tailscale"};
    const auto mac = stellar::service_definition(command, "/Users/me/My Project", true);
    expect(mac.label.rfind("dev.stellar.serve.my-project-", 0) == 0, "the service label does not name the workspace");
    expect(mac.file.extension() == ".plist" && mac.file.parent_path().filename() == "LaunchAgents", "the launchd agent is not in LaunchAgents");
    expect(mac.content.find("<string>/Users/me/My Project</string>") != std::string::npos &&
           mac.content.find("<key>KeepAlive</key>") != std::string::npos, "the launchd agent is incomplete");
    const auto linux_unit = stellar::service_definition(command, "/Users/me/My Project", false);
    expect(linux_unit.content.find("ExecStart=\"/opt/stellar/stellar-ide\" \"serve\" \"--workspace\" \"/Users/me/My Project\" \"--tailscale\"") != std::string::npos &&
           linux_unit.content.find("Restart=on-failure") != std::string::npos, "the systemd unit is incomplete");
}

void tailscale_network_tests() {
    // A network that is someone else's: one device of this account's, two of other people (one tagged).
    const auto shared = stellar::tailscale_status_from(R"({"BackendState":"Running",
        "CurrentTailnet":{"Name":"owner@example.com"},
        "Self":{"HostName":"box","DNSName":"box.tail1.ts.net.","UserID":7,"TailscaleIPs":["100.64.0.1"]},
        "User":{"7":{"LoginName":"me@example.org"},"9":{"LoginName":"owner@example.com"}},
        "Peer":{"a":{"UserID":7},"b":{"UserID":9},"c":{"UserID":0}}})");
    expect(shared.running && shared.tailnet == "owner@example.com" && shared.login == "me@example.org", "the network and the account are read");
    expect(shared.own_devices == 1 && shared.other_devices == 2, "devices are counted by whose they are");
    expect(stellar::tailscale_network_line(shared).find("signed in as me@example.org") != std::string::npos, "the line names the account");
    expect(stellar::tailscale_network_warning(shared).find("2 devices") != std::string::npos, "other people's devices are warned about");
    // A network of one's own: nothing to warn about, and the account is not said twice.
    const auto own = stellar::tailscale_status_from(R"({"BackendState":"Running","CurrentTailnet":{"Name":"me@example.org"},
        "Self":{"UserID":7,"TailscaleIPs":["100.64.0.1"]},"User":{"7":{"LoginName":"me@example.org"}},"Peer":{"a":{"UserID":7},"b":{"UserID":7}}})");
    expect(stellar::tailscale_network_warning(own).empty(), "a network of one's own has no warning");
    expect(stellar::tailscale_network_line(own).find("signed in") == std::string::npos && own.own_devices == 2, "one's own network is said once");
    expect(stellar::tailscale_network_line(stellar::tailscale_status_from("not json")).empty(), "no network, no line");
}

} // namespace

int main() {
    try {
        const auto root = std::filesystem::temp_directory_path() / ("stellar-remote-tests-" + std::to_string(getpid()));
        std::filesystem::remove_all(root);
        setenv("XDG_CONFIG_HOME", (root / "config").c_str(), 1);
        link_tests();
        server_tests(root);
        scheduler_lock_tests(root);
        mission_tests(root);
        device_tests(root);
        abuse_tests(root);
        liveness_tests(root);
        midstream_tests(root);
        link_and_service_tests();
        tailscale_network_tests();
        std::filesystem::remove_all(root);
        std::cout << "All remote tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
