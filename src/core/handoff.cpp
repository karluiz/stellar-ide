#include "handoff.hpp"

#include <cerrno>
#include <utility>
#include <cstdlib>
#include <cstring>

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

namespace stellar {
namespace {

constexpr char kOpen[] = "open\n";

bool address_of(const std::filesystem::path& path, sockaddr_un& address) {
    const auto text = path.string();
    address = {};
    address.sun_family = AF_UNIX;
    if (text.size() >= sizeof address.sun_path) return false;
    std::memcpy(address.sun_path, text.c_str(), text.size() + 1);
    return true;
}

void guard(int socket) {
    fcntl(socket, F_SETFD, FD_CLOEXEC);   // agents started later do not inherit it
    const timeval wait{2, 0};
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
#ifdef SO_NOSIGPIPE
    const int on = 1;
    setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
}

ssize_t send_all(int socket, const std::string& text) {
#ifdef MSG_NOSIGNAL
    constexpr int flags = MSG_NOSIGNAL;
#else
    constexpr int flags = 0;
#endif
    size_t sent = 0;
    while (sent < text.size()) {
        const auto count = send(socket, text.data() + sent, text.size() - sent, flags);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return -1;
        sent += static_cast<size_t>(count);
    }
    return static_cast<ssize_t>(sent);
}

int connect_to(const std::filesystem::path& path) {
    sockaddr_un address;
    if (!address_of(path, address)) return -1;
    const int client = socket(AF_UNIX, SOCK_STREAM, 0);
    if (client < 0) return -1;
    guard(client);
    if (connect(client, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0) {
        close(client);
        return -1;
    }
    return client;
}

// Only the same user may open folders here.
bool same_user(int client) {
#ifdef SO_PEERCRED
    ucred who{};
    socklen_t size = sizeof who;
    return getsockopt(client, SOL_SOCKET, SO_PEERCRED, &who, &size) == 0 && who.uid == getuid();
#else
    uid_t user = 0;
    gid_t group = 0;
    return getpeereid(client, &user, &group) == 0 && user == getuid();
#endif
}

} // namespace

std::filesystem::path handoff_socket() {
    if (const char* runtime = std::getenv("XDG_RUNTIME_DIR"); runtime && *runtime) return std::filesystem::path(runtime) / "stellar-ide.sock";
    std::error_code error;
    auto folder = std::filesystem::temp_directory_path(error);
    if (error) folder = "/tmp";
    return folder / ("stellar-ide-" + std::to_string(getuid()) + ".sock");
}

bool handoff_ready(const std::filesystem::path& path) {
    const int client = connect_to(path);
    if (client < 0) return false;
    close(client);
    return true;
}

bool hand_off(const std::filesystem::path& folder, const std::filesystem::path& path) {
    const int client = connect_to(path);
    if (client < 0) return false;
    bool taken = same_user(client) && send_all(client, kOpen + folder.string()) > 0;
    shutdown(client, SHUT_WR);
    char answer[2] = {};
    ssize_t count = 0;
    if (taken) do count = recv(client, answer, sizeof answer, 0); while (count < 0 && errno == EINTR);
    taken = taken && count >= 1 && answer[0] == 'o';
    close(client);
    return taken;
}

HandoffListener::~HandoffListener() {
    if (!thread_.joinable()) return;
    close(stop_[1]);   // the listening thread sees the other end close
    thread_.join();
    close(stop_[0]);
    close(socket_);
    std::error_code error;
    std::filesystem::remove(path_, error);
}

bool HandoffListener::start(std::function<void()> arrived, std::filesystem::path path) {
    if (thread_.joinable() || handoff_ready(path)) return false;
    sockaddr_un address;
    if (!address_of(path, address)) return false;
    // Nobody answers on it: what is there was left by a window that did not close cleanly.
    struct stat left{};
    if (lstat(path.c_str(), &left) == 0) {
        if (!S_ISSOCK(left.st_mode) || left.st_uid != getuid()) return false;
        unlink(path.c_str());
    }
    socket_ = socket(AF_UNIX, SOCK_STREAM, 0);
    if (socket_ < 0) return false;
    fcntl(socket_, F_SETFD, FD_CLOEXEC);
    if (bind(socket_, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 || chmod(path.c_str(), 0600) != 0 || ::listen(socket_, 8) != 0 || pipe(stop_) != 0) {
        close(socket_);
        socket_ = -1;
        return false;
    }
    for (const int end : stop_) fcntl(end, F_SETFD, FD_CLOEXEC);
    path_ = std::move(path);
    arrived_ = std::move(arrived);
    thread_ = std::thread([this] { listen(); });
    return true;
}

void HandoffListener::listen() {
    for (;;) {
        pollfd waiting[2] = {{socket_, POLLIN, 0}, {stop_[0], POLLIN, 0}};
        if (poll(waiting, 2, -1) < 0) {
            if (errno == EINTR) continue;
            return;
        }
        if (waiting[1].revents) return;
        if (!waiting[0].revents) continue;
        const int client = accept(socket_, nullptr, nullptr);
        if (client < 0) continue;
        guard(client);
        std::string text;
        char buffer[4096];
        if (same_user(client)) while (text.size() < 16384) {
            const auto count = recv(client, buffer, sizeof buffer, 0);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) break;
            text.append(buffer, static_cast<size_t>(count));
        }
        const std::string open = kOpen;
        if (text.rfind(open, 0) == 0) {
            {
                const std::lock_guard lock(mutex_);
                received_.push_back(text.substr(open.size()));
            }
            send_all(client, "ok");
            if (arrived_) arrived_();
        }
        close(client);
    }
}

std::vector<std::string> HandoffListener::take() {
    const std::lock_guard lock(mutex_);
    return std::exchange(received_, {});
}

std::optional<ShellRequest> shell_request(const std::vector<std::string>& arguments, const std::filesystem::path& here) {
    if (arguments.empty()) return ShellRequest{};
    ShellRequest request;
    request.solo = arguments.front() == "solo" && arguments.size() <= 2;
    const std::string first = request.solo ? (arguments.size() == 2 ? arguments[1] : std::string(".")) : arguments.front();
    if ((!request.solo && arguments.size() > 1) || first.empty() || first[0] == '-' || first == "serve") return std::nullopt;
    std::error_code error;
    const auto folder = std::filesystem::weakly_canonical(here / first, error);
    if (error || !std::filesystem::exists(folder, error)) request.error = first + " does not exist";
    else if (!std::filesystem::is_directory(folder, error)) request.error = first + " is a file; Stellar opens folders";
    else request.folder = folder;
    return request;
}

} // namespace stellar
