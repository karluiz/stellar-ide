#include "websocket.hpp"

#include "claude.hpp"

#include <arpa/inet.h>
#include <cctype>
#include <chrono>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <random>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

namespace stellar::ws {
namespace {

constexpr std::size_t max_message = 32u * 1024u * 1024u;

std::uint32_t rotate(std::uint32_t value, int bits) { return (value << bits) | (value >> (32 - bits)); }

bool send_all(int fd, std::string_view data, int wait_ms = 5000) {
    while (!data.empty()) {
#ifdef MSG_NOSIGNAL
        const auto sent = ::send(fd, data.data(), data.size(), MSG_NOSIGNAL);
#else
        const auto sent = ::send(fd, data.data(), data.size(), 0);
#endif
        if (sent < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                pollfd wait{fd, POLLOUT, 0};
                if (::poll(&wait, 1, wait_ms) <= 0) return false;
                continue;
            }
            return false;
        }
        data.remove_prefix(static_cast<std::size_t>(sent));
    }
    return true;
}

// Reads an HTTP head (up to the blank line), waiting at most five seconds.
// Reads an HTTP head; bytes received past its blank line stay in `head` after it (callers split).
bool read_head(int fd, std::string& head, std::string& error, int timeout_ms = 5000) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    head.clear();
    char chunk[1024];
    while (head.find("\r\n\r\n") == std::string::npos) {
        pollfd wait{fd, POLLIN, 0};
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (left <= 0 || ::poll(&wait, 1, static_cast<int>(left)) <= 0) {
            error = "No WebSocket handshake arrived";
            return false;
        }
        const auto got = ::recv(fd, chunk, sizeof(chunk), 0);
        if (got <= 0) {
            error = "The connection closed during the handshake";
            return false;
        }
        head.append(chunk, static_cast<std::size_t>(got));
        if (head.size() > 16384) {
            error = "The handshake is too large";
            return false;
        }
    }
    return true;
}

std::string header(const std::string& head, const std::string& name) {
    std::size_t at = 0;
    while ((at = head.find("\r\n", at)) != std::string::npos) {
        at += 2;
        const auto colon = head.find(':', at);
        const auto end = head.find("\r\n", at);
        if (colon == std::string::npos || end == std::string::npos || colon > end) continue;
        std::string key = head.substr(at, colon - at);
        for (auto& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (key != name) continue;
        auto value = head.substr(colon + 1, end - colon - 1);
        while (!value.empty() && value.front() == ' ') value.erase(value.begin());
        while (!value.empty() && (value.back() == ' ' || value.back() == '\r')) value.pop_back();
        return value;
    }
    return {};
}

void set_nonblocking(int fd) { ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }

} // namespace

std::string sha1(std::string_view data) {
    std::uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    std::string message(data);
    const std::uint64_t bits = static_cast<std::uint64_t>(data.size()) * 8u;
    message.push_back(static_cast<char>(0x80));
    while (message.size() % 64 != 56) message.push_back('\0');
    for (int i = 7; i >= 0; --i) message.push_back(static_cast<char>((bits >> (i * 8)) & 0xFF));
    for (std::size_t chunk = 0; chunk < message.size(); chunk += 64) {
        std::uint32_t w[80];
        for (int i = 0; i < 16; ++i) {
            const auto* p = reinterpret_cast<const unsigned char*>(message.data() + chunk + static_cast<std::size_t>(i) * 4);
            w[i] = (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) | std::uint32_t(p[3]);
        }
        for (int i = 16; i < 80; ++i) w[i] = rotate(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            std::uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            const std::uint32_t next = rotate(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rotate(b, 30); b = a; a = next;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::string digest;
    for (const auto value : h) for (int i = 3; i >= 0; --i) digest.push_back(static_cast<char>((value >> (i * 8)) & 0xFF));
    return digest;
}

std::string accept_key(const std::string& key) {
    return base64_encode(sha1(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"));
}

int listen_tcp(const std::string& address, int port, int& bound_port, std::string& error) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE | AI_NUMERICHOST;
    addrinfo* found = nullptr;
    const auto service = std::to_string(port);
    if (const int status = ::getaddrinfo(address.c_str(), service.c_str(), &hints, &found); status != 0) {
        error = "Cannot listen on " + address + ": " + gai_strerror(status);
        return -1;
    }
    int fd = -1;
    for (auto* item = found; item; item = item->ai_next) {
        fd = ::socket(item->ai_family, item->ai_socktype, item->ai_protocol);
        if (fd < 0) continue;
        int yes = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
        if (::bind(fd, item->ai_addr, item->ai_addrlen) == 0 && ::listen(fd, 16) == 0) break;
        error = std::string("Cannot listen on ") + address + ":" + service + ": " + std::strerror(errno);
        ::close(fd);
        fd = -1;
    }
    ::freeaddrinfo(found);
    if (fd < 0) return -1;
    sockaddr_storage local{};
    socklen_t length = sizeof(local);
    ::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &length);
    bound_port = local.ss_family == AF_INET6 ? ntohs(reinterpret_cast<sockaddr_in6*>(&local)->sin6_port)
                                             : ntohs(reinterpret_cast<sockaddr_in*>(&local)->sin_port);
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    // A connection reset between poll and accept leaves accept waiting for the next one: never wait.
    set_nonblocking(fd);
    return fd;
}

int connect_tcp(const std::string& host, int port, int timeout_ms, std::string& error) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    const auto service = std::to_string(port);
    if (const int status = ::getaddrinfo(host.c_str(), service.c_str(), &hints, &found); status != 0) {
        error = "Cannot find " + host + ": " + gai_strerror(status);
        return -1;
    }
    int fd = -1;
    for (auto* item = found; item; item = item->ai_next) {
        fd = ::socket(item->ai_family, item->ai_socktype, item->ai_protocol);
        if (fd < 0) continue;
        ::fcntl(fd, F_SETFD, FD_CLOEXEC);
        set_nonblocking(fd);
        if (::connect(fd, item->ai_addr, item->ai_addrlen) == 0) break;
        if (errno == EINPROGRESS) {
            pollfd wait{fd, POLLOUT, 0};
            int failure = 0;
            socklen_t size = sizeof(failure);
            if (::poll(&wait, 1, timeout_ms) == 1 && ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &failure, &size) == 0 && failure == 0) break;
            error = "Cannot reach " + host + ":" + service + (failure ? std::string(": ") + std::strerror(failure) : " in time");
        } else {
            error = "Cannot reach " + host + ":" + service + ": " + std::strerror(errno);
        }
        ::close(fd);
        fd = -1;
    }
    ::freeaddrinfo(found);
    if (fd >= 0) {
        int yes = 1;
        ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
#ifdef SO_NOSIGPIPE
        ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
    }
    return fd;
}

std::string peer_address(int fd) {
    sockaddr_storage peer{};
    socklen_t length = sizeof(peer);
    if (::getpeername(fd, reinterpret_cast<sockaddr*>(&peer), &length) != 0) return {};
    char text[INET6_ADDRSTRLEN] = {};
    if (peer.ss_family == AF_INET) {
        ::inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(&peer)->sin_addr, text, sizeof(text));
    } else if (peer.ss_family == AF_INET6) {
        const auto& v6 = reinterpret_cast<sockaddr_in6*>(&peer)->sin6_addr;
        // An IPv4 peer on a dual-stack socket arrives as ::ffff:a.b.c.d.
        if (IN6_IS_ADDR_V4MAPPED(&v6)) ::inet_ntop(AF_INET, reinterpret_cast<const unsigned char*>(&v6) + 12, text, sizeof(text));
        else ::inet_ntop(AF_INET6, &v6, text, sizeof(text));
    }
    return text;
}

bool server_handshake(int fd, std::string& target, std::string& error, bool (*accept)(const std::string&, void*), void* user,
                      const std::string& page, bool* served, int timeout_ms, const std::string& health) {
    if (served) *served = false;
    std::string head;
    if (!read_head(fd, head, error, timeout_ms)) return false;
    const auto line_end = head.find("\r\n");
    const auto request = head.substr(0, line_end);
    const auto first = request.find(' ');
    const auto second = request.find(' ', first + 1);
    if (request.rfind("GET ", 0) != 0 || second == std::string::npos) {
        send_all(fd, "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        error = "Not a WebSocket request";
        return false;
    }
    target = request.substr(first + 1, second - first - 1);
    const auto key = header(head, "sec-websocket-key");
    const auto path = target.substr(0, target.find_first_of("?#"));
    if (key.empty() && !page.empty() && (path == "/" || path == "/index.html")) {
        // The web client. It holds no secret: the token stays in the link's fragment, on the device.
        send_all(fd, "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " + std::to_string(page.size()) +
            "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\n"
            "Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self' ws: wss:; img-src data:; base-uri 'none'; form-action 'none'\r\n"
            "Connection: close\r\n\r\n" + page);
        if (served) *served = true;
        error = "served the web client";
        return false;
    }
    if (key.empty() && !health.empty() && path == "/health") {
        // What a status check or a supervisor reads: no secret, no workspace path.
        send_all(fd, "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(health.size()) +
            "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + health);
        if (served) *served = true;
        error = "served health";
        return false;
    }
    if (key.empty() && (path == "/favicon.ico" || path == "/robots.txt")) {
        send_all(fd, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        error = "not found";
        return false;
    }
    if (key.empty()) {
        send_all(fd, "HTTP/1.1 426 Upgrade Required\r\nSec-WebSocket-Version: 13\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        error = "Not a WebSocket request";
        return false;
    }
    if (accept && !accept(target, user)) {
        send_all(fd, "HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        error = "Refused: the pairing token does not match";
        return false;
    }
    const auto response = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " +
        accept_key(key) + "\r\n\r\n";
    if (!send_all(fd, response)) {
        error = "The connection closed during the handshake";
        return false;
    }
    int yes = 1;
    ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
#ifdef SO_NOSIGPIPE
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
    set_nonblocking(fd);
    return true;
}

bool client_handshake(int fd, const std::string& host, const std::string& target, std::string& error, std::string* leftover) {
    std::random_device random;
    std::string nonce(16, '\0');
    for (auto& c : nonce) c = static_cast<char>(random() & 0xFF);
    const auto key = base64_encode(nonce);
    const auto request = "GET " + target + " HTTP/1.1\r\nHost: " + host + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
        "Sec-WebSocket-Key: " + key + "\r\nSec-WebSocket-Version: 13\r\n\r\n";
    if (!send_all(fd, request)) {
        error = "The server closed the connection";
        return false;
    }
    std::string head;
    if (!read_head(fd, head, error)) return false;
    if (head.rfind("HTTP/1.1 101", 0) != 0) {
        error = head.rfind("HTTP/1.1 401", 0) == 0 ? "The server refused the pairing token; pair again with a fresh link"
                                                   : "The server did not accept the connection: " + head.substr(0, head.find("\r\n"));
        return false;
    }
    if (header(head, "sec-websocket-accept") != accept_key(key)) {
        error = "The server answered the handshake incorrectly";
        return false;
    }
    // The server may send its first frames (a broadcast, a ping) in the same read as its answer.
    if (leftover) *leftover = head.substr(head.find("\r\n\r\n") + 4);
    return true;
}

Connection::Connection(int fd, bool client, std::string initial, int send_wait_ms)
    : fd_(fd), client_(client), buffer_(std::move(initial)), send_wait_ms_(send_wait_ms) {}

Connection::~Connection() {
    if (fd_ >= 0) ::close(fd_);
}

void Connection::close() {
    if (open_ && fd_ >= 0) send_frame(0x8, {});
    open_ = false;
    if (fd_ >= 0) ::shutdown(fd_, SHUT_RDWR);
}

bool Connection::ping() {
    if (!open_) return false;
    if (!send_frame(0x9, {})) open_ = false;  // a partial frame would corrupt what follows
    return open_;
}

bool Connection::send_frame(int opcode, std::string_view payload) {
    std::lock_guard lock(send_mutex_);
    std::string frame;
    frame.push_back(static_cast<char>(0x80 | opcode));
    const char mask_bit = client_ ? static_cast<char>(0x80) : 0;
    if (payload.size() < 126) {
        frame.push_back(static_cast<char>(mask_bit | static_cast<char>(payload.size())));
    } else if (payload.size() <= 0xFFFF) {
        frame.push_back(static_cast<char>(mask_bit | 126));
        frame.push_back(static_cast<char>((payload.size() >> 8) & 0xFF));
        frame.push_back(static_cast<char>(payload.size() & 0xFF));
    } else {
        frame.push_back(static_cast<char>(mask_bit | 127));
        for (int i = 7; i >= 0; --i) frame.push_back(static_cast<char>((static_cast<std::uint64_t>(payload.size()) >> (i * 8)) & 0xFF));
    }
    if (client_) {
        static thread_local std::mt19937 random{std::random_device{}()};
        char mask[4];
        for (auto& c : mask) c = static_cast<char>(random() & 0xFF);
        frame.append(mask, 4);
        const auto start = frame.size();
        frame.append(payload);
        for (std::size_t i = 0; i < payload.size(); ++i) frame[start + i] = static_cast<char>(frame[start + i] ^ mask[i % 4]);
    } else {
        frame.append(payload);
    }
    return send_all(fd_, frame, send_wait_ms_);
}

bool Connection::send_text(const std::string& text) {
    if (!open_) return false;
    if (!send_frame(0x1, text)) open_ = false;
    return open_;
}

bool Connection::read(std::vector<std::string>& messages) {
    if (!open_) return false;
    char chunk[16384];
    for (;;) {
        const auto got = ::recv(fd_, chunk, sizeof(chunk), 0);
        if (got > 0) {
            last_received_ = std::chrono::steady_clock::now();
            buffer_.append(chunk, static_cast<std::size_t>(got));
            continue;
        }
        if (got == 0) open_ = false;
        else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) open_ = false;
        break;
    }
    for (;;) {
        if (buffer_.size() < 2) break;
        const auto* bytes = reinterpret_cast<const unsigned char*>(buffer_.data());
        const bool fin = bytes[0] & 0x80;
        const int opcode = bytes[0] & 0x0F;
        const bool masked = bytes[1] & 0x80;
        std::uint64_t length = bytes[1] & 0x7F;
        std::size_t at = 2;
        if (length == 126) {
            if (buffer_.size() < 4) break;
            length = (std::uint64_t(bytes[2]) << 8) | bytes[3];
            at = 4;
        } else if (length == 127) {
            if (buffer_.size() < 10) break;
            length = 0;
            for (int i = 0; i < 8; ++i) length = (length << 8) | bytes[2 + i];
            at = 10;
        }
        if (length > max_message) {
            open_ = false;
            break;
        }
        const std::size_t mask_at = at;
        if (masked) at += 4;
        if (buffer_.size() < at + length) break;
        std::string payload = buffer_.substr(at, static_cast<std::size_t>(length));
        if (masked) for (std::size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<char>(payload[i] ^ buffer_[mask_at + i % 4]);
        buffer_.erase(0, at + static_cast<std::size_t>(length));
        if (opcode == 0x8) {
            if (open_) send_frame(0x8, {});
            open_ = false;
            break;
        }
        if (opcode == 0x9) {
            send_frame(0xA, payload);
            continue;
        }
        if (opcode == 0xA) continue;
        if (opcode == 0x1 || opcode == 0x2 || opcode == 0x0) {
            fragments_ += payload;
            if (fragments_.size() > max_message) {
                open_ = false;
                break;
            }
            if (fin) {
                messages.push_back(std::move(fragments_));
                fragments_.clear();
            }
        }
    }
    return open_ || !messages.empty();
}

} // namespace stellar::ws
