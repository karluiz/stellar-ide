#include "remote_internal.hpp"

namespace stellar {

using namespace remote_detail;
using json = nlohmann::json;

// ------------------------------------------------------------------------------------------------
// Client

struct RemoteClient::Impl {
    std::unique_ptr<ws::Connection> connection;
    std::thread reader;
    std::atomic<bool> stopping{false};
    mutable std::mutex mutex;
    std::condition_variable arrived;
    std::deque<Message> inbox;
    int next_id = 0;

    void read_loop() {
        bool first = true;  // frames that came with the handshake's answer are read at once
        while (!stopping.load()) {
            pollfd wait{connection->fd(), POLLIN, 0};
            if (!std::exchange(first, false) && ::poll(&wait, 1, 200) <= 0) {
                // The server pings every 20 s: a minute without a byte means it is gone.
                if (std::chrono::steady_clock::now() - connection->last_received() > std::chrono::seconds(60)) {
                    connection->close();
                    Message closed;
                    closed.method = "connection.closed";
                    {
                        std::lock_guard lock(mutex);
                        inbox.push_back(closed);
                    }
                    arrived.notify_all();
                    wake();
                    break;
                }
                continue;
            }
            std::vector<std::string> texts;
            const bool open = connection->read(texts);
            std::vector<Message> parsed;
            for (const auto& text : texts) {
                try {
                    const auto value = json::parse(text);
                    Message message;
                    if (value.contains("id") && !value.contains("method")) {
                        message.response = true;
                        message.id = value["id"].is_number_integer() ? value["id"].get<int>() : 0;
                        if (value.contains("error")) message.error = value["error"].value("message", "The server reported an error");
                        else message.result = value.value("result", json());
                    } else {
                        message.method = value.value("method", "");
                        message.params = value.value("params", json::object());
                    }
                    parsed.push_back(std::move(message));
                } catch (const std::exception&) {
                }
            }
            if (!open) {
                Message closed;
                closed.method = "connection.closed";
                parsed.push_back(closed);
            }
            if (!parsed.empty()) {
                {
                    std::lock_guard lock(mutex);
                    for (auto& message : parsed) inbox.push_back(std::move(message));
                }
                arrived.notify_all();
                wake();
            }
            if (!open) break;
        }
    }
};

RemoteClient::RemoteClient() : impl_(std::make_unique<Impl>()) {}
RemoteClient::~RemoteClient() { disconnect(); }

bool RemoteClient::connect(const RemoteServer& server, std::string& error, int timeout_ms) {
    disconnect();
    const int fd = ws::connect_tcp(server.host, server.port, timeout_ms, error);
    if (fd < 0) return false;
    // The handshake reads with poll(), so the socket may stay non-blocking.
    std::string leftover;
    if (!ws::client_handshake(fd, server.host, "/rpc?token=" + percent_encode(server.token), error, &leftover)) {
        ::close(fd);
        return false;
    }
    impl_->connection = std::make_unique<ws::Connection>(fd, true, std::move(leftover));
    impl_->stopping = false;
    impl_->reader = std::thread([this] { impl_->read_loop(); });
    return true;
}

void RemoteClient::disconnect() {
    impl_->stopping = true;
    if (impl_->connection) impl_->connection->close();
    if (impl_->reader.joinable()) impl_->reader.join();
    impl_->connection.reset();
    std::lock_guard lock(impl_->mutex);
    impl_->inbox.clear();
}

bool RemoteClient::connected() const { return impl_->connection && impl_->connection->open(); }

int RemoteClient::call(const std::string& method, const json& params) {
    if (!connected()) return 0;
    int id;
    {
        std::lock_guard lock(impl_->mutex);
        id = ++impl_->next_id;
    }
    impl_->connection->send_text(json{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}}.dump());
    return id;
}

std::vector<RemoteClient::Message> RemoteClient::drain() {
    std::lock_guard lock(impl_->mutex);
    std::vector<Message> messages(std::make_move_iterator(impl_->inbox.begin()), std::make_move_iterator(impl_->inbox.end()));
    impl_->inbox.clear();
    return messages;
}

std::optional<RemoteClient::Message> RemoteClient::wait(int id, int timeout_ms) {
    std::unique_lock lock(impl_->mutex);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
        for (auto it = impl_->inbox.begin(); it != impl_->inbox.end(); ++it) {
            if (it->response && it->id == id) {
                auto message = std::move(*it);
                impl_->inbox.erase(it);
                return message;
            }
        }
        if (impl_->arrived.wait_until(lock, deadline) == std::cv_status::timeout) return std::nullopt;
    }
}

} // namespace stellar
