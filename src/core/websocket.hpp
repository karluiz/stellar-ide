#pragma once

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

// A small WebSocket (RFC 6455) layer over POSIX sockets: enough for Stellar's server and its
// remote clients to exchange JSON text messages. No TLS: Stellar listens on loopback or on a
// Tailscale address, where the tailnet already encrypts and authenticates the machines.
namespace stellar::ws {

// The 20-byte SHA-1 digest of `data`.
std::string sha1(std::string_view data);
// The Sec-WebSocket-Accept value for a client's Sec-WebSocket-Key.
std::string accept_key(const std::string& key);

// A listening TCP socket on `address` ("0.0.0.0", "127.0.0.1", a Tailscale IP) and `port`
// (0: any free port); -1 with `error` on failure. `bound_port` receives the port in use.
int listen_tcp(const std::string& address, int port, int& bound_port, std::string& error);
// A connected TCP socket to `host`:`port`, waiting at most `timeout_ms`; -1 with `error`.
int connect_tcp(const std::string& host, int port, int timeout_ms, std::string& error);
// The peer's numeric address, e.g. "100.101.102.103".
std::string peer_address(int fd);

// Reads the client's HTTP upgrade request on a freshly accepted socket and answers it. `target`
// receives the request target ("/rpc?token=…"). On a refusal, `status` is sent instead (for
// example "401 Unauthorized") when `accept` returns false for the target.
//
// A plain GET for "/" (no upgrade) is answered with `page` when one is given, an HTML page served
// with a strict Content-Security-Policy; the call then returns false with `served` set.
bool server_handshake(int fd, std::string& target, std::string& error, bool (*accept)(const std::string& target, void* user), void* user,
                      const std::string& page = {}, bool* served = nullptr, int timeout_ms = 5000,
                      const std::string& health = {});
// Sends the upgrade request for `target` to `host` and checks the server's answer.
// `leftover` receives any bytes the server sent after its answer (the first frames), for Connection.
bool client_handshake(int fd, const std::string& host, const std::string& target, std::string& error,
                      std::string* leftover = nullptr);

// One end of an open WebSocket. The client side masks its frames, as the protocol requires.
class Connection {
public:
    // `initial`: bytes already read past the handshake. `send_wait_ms`: how long a send may wait for
    // room in a full socket buffer before the connection is given up (servers keep it short: a
    // stalled peer must not stall everyone else).
    Connection(int fd, bool client, std::string initial = {}, int send_wait_ms = 5000);
    ~Connection();
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    int fd() const { return fd_; }
    bool open() const { return open_.load(); }
    bool send_text(const std::string& text);
    // Reads what the socket has (without waiting) and appends every complete text message.
    // Returns false once the connection is closed.
    bool read(std::vector<std::string>& messages);
    void close();
    // A ping frame; the other end answers with a pong (browsers do so by themselves).
    bool ping();
    // When bytes last arrived (frames of any kind), or when the connection opened.
    std::chrono::steady_clock::time_point last_received() const { return last_received_; }

private:
    std::mutex send_mutex_;  // the reader answers pings while the owner sends messages
    std::chrono::steady_clock::time_point last_received_ = std::chrono::steady_clock::now();
    int fd_ = -1;
    bool client_ = false;
    std::atomic<bool> open_{true};  // the reader thread and the owner both close
    int send_wait_ms_ = 5000;
    std::string buffer_;
    std::string fragments_;
    bool send_frame(int opcode, std::string_view payload);
};

} // namespace stellar::ws
