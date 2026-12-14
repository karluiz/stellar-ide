// Stellar as a server: pairing links, the tailnet filter, the WebSocket layer, and a client that
// pairs, runs a chat turn on the server and follows it, all over loopback.
#include "remote.hpp"
#include "websocket.hpp"
#include "workspace.hpp"

#include <atomic>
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
    expect(detail && detail->result["messages"].size() == 2 && detail->result["messages"][1].value("text", "") == "Hi from the remote workspace",
           "the remote chat's conversation is wrong");
    auto unknown = client.wait(client.call("files.delete"), 3000);
    expect(unknown && !unknown->error.empty(), "an unknown method did not fail");
    // The chat is the workspace's own: the desktop app opening it sees the same thread.
    expect(stellar::read_file(workspace / ".stellar" / "threads.json").find("Greet the remote user") != std::string::npos,
           "the remote chat was not stored in the workspace");
}

} // namespace

int main() {
    try {
        const auto root = std::filesystem::temp_directory_path() / "stellar-remote-tests";
        std::filesystem::remove_all(root);
        setenv("XDG_CONFIG_HOME", (root / "config").c_str(), 1);
        link_tests();
        server_tests(root);
        std::filesystem::remove_all(root);
        std::cout << "All remote tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
