#include "local_pages.hpp"
#include "new_project.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace stellar {
namespace fs = std::filesystem;
namespace {

std::string trimmed(const std::string& text) {
    const auto from = text.find_first_not_of(" \t\r\n");
    return from == std::string::npos ? std::string() : text.substr(from, text.find_last_not_of(" \t\r\n") - from + 1);
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

int port_number(const std::string& digits) {
    if (digits.empty() || digits.size() > 5 || !std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return std::isdigit(c); })) return 0;
    const int port = std::atoi(digits.c_str());
    return port > 0 && port < 65536 ? port : 0;
}

// A port that databases and queues answer on is not a page, unless it is written as one.
bool data_port(int port) {
    static const std::set<int> ports{1433, 3306, 5432, 5672, 6379, 9092, 11211, 27017};
    return ports.count(port) > 0;
}

std::string encoded_path(const std::string& path) {
    std::string out;
    char code[4];
    for (const unsigned char c : path) {
        if (std::isalnum(c) || std::strchr("/-_.~", c)) out += static_cast<char>(c);
        else { std::snprintf(code, sizeof code, "%%%02X", c); out += code; }
    }
    return out;
}

std::string decoded(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size() && std::isxdigit(static_cast<unsigned char>(text[i + 1])) && std::isxdigit(static_cast<unsigned char>(text[i + 2]))) {
            out += static_cast<char>(std::strtol(text.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        } else out += text[i];
    }
    return out;
}

bool inside(const fs::path& root, const fs::path& path) {
    return std::mismatch(root.begin(), root.end(), path.begin(), path.end()).first == root.end();
}

// Connected, or -1. Never waits more than `wait` milliseconds.
int connect_to(int port, int family, int wait) {
    const int fd = ::socket(family, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    sockaddr_storage place{};
    socklen_t size = 0;
    if (family == AF_INET) {
        auto& in = reinterpret_cast<sockaddr_in&>(place);
        in.sin_family = AF_INET;
        in.sin_port = htons(static_cast<std::uint16_t>(port));
        in.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        size = sizeof in;
    } else {
        auto& in = reinterpret_cast<sockaddr_in6&>(place);
        in.sin6_family = AF_INET6;
        in.sin6_port = htons(static_cast<std::uint16_t>(port));
        in.sin6_addr = in6addr_loopback;
        size = sizeof in;
    }
    if (::connect(fd, reinterpret_cast<sockaddr*>(&place), size) != 0) {
        pollfd ready{fd, POLLOUT, 0};
        int error = errno == EINPROGRESS ? 0 : errno;
        socklen_t length = sizeof error;
        if (error == 0 && (::poll(&ready, 1, wait) <= 0 || ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length) != 0)) error = ETIMEDOUT;
        if (error != 0) { ::close(fd); return -1; }
    }
    return fd;
}

int connect_to(int port, int wait) {
    const int fd = connect_to(port, AF_INET, wait);
    return fd >= 0 ? fd : connect_to(port, AF_INET6, wait);
}

std::string word_for_shell(const std::string& word) {
    const bool plain = !word.empty() && std::all_of(word.begin(), word.end(), [](unsigned char c) { return std::isalnum(c) || std::strchr("-_./:=@%+,~", c); });
    return plain ? word : shell_quoted(word);
}

#ifdef __APPLE__
std::string said_by(const std::string& command) {
    std::string out;
    if (FILE* pipe = ::popen(command.c_str(), "r")) {
        char chunk[4096];
        while (const auto count = std::fread(chunk, 1, sizeof chunk, pipe)) out.append(chunk, count);
        ::pclose(pipe);
    }
    return out;
}
#endif

} // namespace

std::vector<std::string> local_addresses(const std::string& text) {
    static const std::regex address(R"(([A-Za-z][A-Za-z0-9+.-]*://)?(localhost|127\.0\.0\.1|0\.0\.0\.0|\[::1?\]):([0-9]{2,5})(/[^\s"'<>()\[\]`*|\\]*)?)");
    std::vector<std::string> out;
    std::set<int> ports;
    // (an answer that names forty is a log, and a long one is not searched whole)
    const auto words = text.size() > 200000 ? text.substr(0, 200000) : text;
    for (auto at = std::sregex_iterator(words.begin(), words.end(), address); at != std::sregex_iterator() && out.size() < 4; ++at) {
        const auto& match = *at;
        const auto scheme = lower(match[1].str());
        const int port = port_number(match[3].str());
        if (!port || (!scheme.empty() && scheme != "http://" && scheme != "https://") || (scheme.empty() && data_port(port))) continue;
        // ("my-localhost:80" and "user@localhost:22" are something else)
        if (const auto from = static_cast<size_t>(match.position(0)); from > 0 && (std::isalnum(static_cast<unsigned char>(words[from - 1])) || std::strchr("-_.@/", words[from - 1]))) continue;
        if (!ports.insert(port).second) continue;
        auto path = match[4].matched ? match[4].str() : std::string("/");
        while (path.size() > 1 && std::strchr(".,;:!?…", path.back())) path.pop_back();
        out.push_back((scheme.empty() ? "http://" : scheme) + "localhost:" + std::to_string(port) + path);
    }
    return out;
}

int local_port(const std::string& address) {
    static const std::regex local(R"(^(https?)://(localhost|127\.0\.0\.1|0\.0\.0\.0|\[::1?\])(?::([0-9]{1,5}))?(?:[/?#].*)?$)", std::regex::icase);
    std::smatch match;
    // (only its start says it: an address can be very long, and this expression is tried on each letter)
    const auto head = address.substr(0, address.find_first_of("/?#", std::min(address.size(), address.find("://") == std::string::npos ? size_t{0} : address.find("://") + 3)));
    if (!std::regex_match(head, match, local)) return 0;
    if (match[3].matched) return port_number(match[3].str());
    return lower(match[1].str()) == "https" ? 443 : 80;
}

std::string browse_address(const std::string& typed, const fs::path& root) {
    auto text = trimmed(typed);
    if (text.empty() || text.size() > 4000 || text.find_first_of("\r\n\t") != std::string::npos) return {};
    if (text[0] == ':' && port_number(text.substr(1))) text.erase(0, 1);
    if (const int port = port_number(text)) return "http://localhost:" + std::to_string(port) + "/";
    const auto file = [&](fs::path path) -> std::string {
        std::error_code error;
        if (path.is_relative()) path = root / path;
        path = fs::weakly_canonical(path, error);
        const auto home = fs::weakly_canonical(root, error);
        if (error || !inside(home, path) || !fs::is_regular_file(path, error)) return {};
        return "file://" + encoded_path(path.string());
    };
    if (const auto scheme = text.find("://"); scheme != std::string::npos) {
        const auto name = lower(text.substr(0, scheme));
        if (name == "file") return file(decoded(text.substr(scheme + 3)));
        return (name == "http" || name == "https") && text.size() > scheme + 3 && text.find(' ') == std::string::npos ? name + text.substr(scheme) : std::string();
    }
    if (const auto page = file(text); !page.empty()) return page;
    if (text.find(' ') != std::string::npos) return {};
    static const std::regex here(R"(^(localhost|127\.0\.0\.1|0\.0\.0\.0|\[::1?\])(:[0-9]{1,5})?([/?#].*)?$)", std::regex::icase);
    static const std::regex site(R"(^([A-Za-z0-9](?:[A-Za-z0-9-]*[A-Za-z0-9])?\.)+[A-Za-z]{2,24}(:[0-9]{1,5})?$)");
    static const std::regex machine(R"(^[0-9]{1,3}(\.[0-9]{1,3}){3}(:[0-9]{1,5})?$)");
    const auto host = text.substr(0, text.find_first_of("/?#"));
    const auto rest = text.substr(host.size());
    if (std::regex_match(host, here) || std::regex_match(host, machine)) return "http://" + host + (rest.empty() ? "/" : rest);
    if (std::regex_match(host, site)) return "https://" + host + (rest.empty() ? "/" : rest);
    return {};
}

std::string address_words(const std::string& address, const fs::path& root) {
    if (address.rfind("file://", 0) == 0) {
        const auto path = fs::path(decoded(address.substr(7, address.find_first_of("?#") == std::string::npos ? std::string::npos : address.find_first_of("?#") - 7)));
        std::error_code error;
        const auto home = fs::weakly_canonical(root, error);
        return !error && inside(home, path) ? path.lexically_relative(home).generic_string() : path.filename().string();
    }
    auto text = address;
    if (text.rfind("https://", 0) == 0) text.erase(0, 8);
    else if (text.rfind("http://", 0) == 0) text.erase(0, 7);
    if (text.rfind("www.", 0) == 0) text.erase(0, 4);
    if (!text.empty() && text.back() == '/' && text.find('/') == text.size() - 1) text.pop_back();
    return text;
}

bool port_answers(int port) {
    const int fd = port > 0 ? connect_to(port, 250) : -1;
    if (fd >= 0) ::close(fd);
    return fd >= 0;
}

PortLook look_at_port(int port) {
    PortLook look;
    const int fd = connect_to(port, 250);
    if (fd < 0) return look;
    const auto ask = "GET / HTTP/1.1\r\nHost: localhost:" + std::to_string(port) + "\r\nAccept: text/html\r\nConnection: close\r\n\r\n";
#ifdef MSG_NOSIGNAL
    const int quiet = MSG_NOSIGNAL;
#else
    const int quiet = 0;
    const int yes = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
#endif
    std::string said;
    if (::send(fd, ask.data(), ask.size(), quiet) == static_cast<ssize_t>(ask.size())) {
        char chunk[4096];
        pollfd ready{fd, POLLIN, 0};
        while (said.size() < 65536 && ::poll(&ready, 1, 1500) > 0) {
            const auto count = ::recv(fd, chunk, sizeof chunk, 0);
            if (count <= 0) break;
            said.append(chunk, static_cast<size_t>(count));
            if (lower(said.substr(said.size() - std::min<size_t>(said.size(), 4104))).find("</title>") != std::string::npos) break;
        }
    }
    ::close(fd);
    look.page = said.rfind("HTTP/", 0) == 0;
    const auto small = lower(said);
    const auto from = small.find("<title"), open = from == std::string::npos ? from : small.find('>', from), to = open == std::string::npos ? open : small.find("</title>", open);
    if (look.page && to != std::string::npos) {
        auto title = said.substr(open + 1, to - open - 1);
        for (const auto& [code, sign] : {std::pair{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&#39;", "'"}, {"&middot;", "·"}, {"&mdash;", "—"}})
            for (size_t at = 0; (at = title.find(code, at)) != std::string::npos; at += std::strlen(sign)) title.replace(at, std::strlen(code), sign);
        static const std::regex gaps(R"(\s+)");
        title = trimmed(std::regex_replace(title.substr(0, 400), gaps, " "));
        if (title.size() > 120) { title.resize(120); while (!title.empty() && (static_cast<unsigned char>(title.back()) & 0xC0) == 0x80) title.pop_back(); if (!title.empty() && static_cast<unsigned char>(title.back()) >= 0x80) title.pop_back(); }
        look.title = title;
    }
    return look;
}

#ifdef __APPLE__
std::vector<Listener> local_listeners() {
    std::vector<Listener> out;
    std::istringstream lines(said_by("/usr/sbin/lsof -nP -a -u " + std::to_string(::getuid()) + " -iTCP -sTCP:LISTEN -Fpn 2>/dev/null"));
    int pid = 0;
    std::set<int> ports;
    for (std::string line; std::getline(lines, line) && out.size() < 64;) {
        if (line.size() < 2) continue;
        if (line[0] == 'p') pid = std::atoi(line.c_str() + 1);
        else if (line[0] == 'n') if (const int port = port_number(line.substr(line.rfind(':') + 1)); port && ports.insert(port).second) out.push_back({port, pid, {}, {}});
    }
    for (auto& one : out) {
        const auto id = std::to_string(one.pid);
        one.command = trimmed(said_by("/bin/ps -o command= -p " + id + " 2>/dev/null"));
        std::istringstream folder(said_by("/usr/sbin/lsof -a -p " + id + " -d cwd -Fn 2>/dev/null"));
        for (std::string line; std::getline(folder, line);) if (line.size() > 1 && line[0] == 'n') one.folder = line.substr(1);
    }
    return out;
}
#else
std::vector<Listener> local_listeners() {
    std::map<std::string, int> sockets;   // the inode of one that listens, and its port
    const auto me = std::to_string(::getuid());
    for (const char* table : {"/proc/net/tcp", "/proc/net/tcp6"}) {
        std::ifstream file(table);
        std::string line;
        std::getline(file, line);
        while (std::getline(file, line)) {
            std::istringstream words(line);
            std::array<std::string, 10> word;
            for (auto& one : word) words >> one;
            if (word[3] != "0A" || word[7] != me) continue;
            if (const auto colon = word[1].rfind(':'); colon != std::string::npos) sockets[word[9]] = static_cast<int>(std::strtol(word[1].c_str() + colon + 1, nullptr, 16));
        }
    }
    std::vector<Listener> out;
    if (sockets.empty()) return out;
    std::set<int> found;
    std::error_code error;
    for (auto process = fs::directory_iterator("/proc", error); !error && process != fs::directory_iterator(); process.increment(error)) {
        const auto name = process->path().filename().string();
        if (!std::isdigit(static_cast<unsigned char>(name[0]))) continue;
        struct stat owner{};
        if (::stat(process->path().c_str(), &owner) != 0 || owner.st_uid != ::getuid()) continue;
        std::error_code closed;
        for (auto file = fs::directory_iterator(process->path() / "fd", closed); !closed && file != fs::directory_iterator(); file.increment(closed)) {
            char target[64];
            const auto size = ::readlink(file->path().c_str(), target, sizeof target - 1);
            if (size < 10 || std::strncmp(target, "socket:[", 8) != 0) continue;
            const auto socket = sockets.find(std::string(target + 8, static_cast<size_t>(size) - 9));
            if (socket == sockets.end() || !found.insert(socket->second).second) continue;
            Listener one;
            one.port = socket->second;
            one.pid = std::atoi(name.c_str());
            std::error_code gone;
            one.folder = fs::read_symlink(process->path() / "cwd", gone);
            std::ifstream words(process->path() / "cmdline", std::ios::binary);
            for (std::string word; std::getline(words, word, '\0') && one.command.size() < 2000;) one.command += (one.command.empty() ? "" : " ") + word_for_shell(word);
            out.push_back(std::move(one));
        }
        if (found.size() == sockets.size()) break;
    }
    return out;
}
#endif

ServeCommand serve_command(const std::string& line, int port, const fs::path& folder) {
    if (line.empty() || line.size() > 8000 || line.find("<<") != std::string::npos) return {};
    // The line in its parts: where the shell ends a command, outside quotes ("2>&1" ends none).
    std::vector<std::string> parts(1);
    char quote = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (quote) { if (c == quote) quote = 0; parts.back() += c; continue; }
        if (c == '\'' || c == '"') { quote = c; parts.back() += c; continue; }
        if (c == '\\' && i + 1 < line.size()) { parts.back() += c; parts.back() += line[++i]; continue; }
        const bool redirect = c == '&' && ((i > 0 && line[i - 1] == '>') || (i + 1 < line.size() && line[i + 1] == '>'));
        if (c == '\n' || c == ';' || c == '|' || c == '(' || c == ')' || (c == '&' && !redirect)) { parts.emplace_back(); continue; }
        parts.back() += c;
    }
    static const std::regex redirects(R"re(\s*(?:[0-9]?>>?(?:&[0-9-])?|&>>?|[0-9]?<)\s*(?:"[^"]*"|'[^']*'|[^\s]*))re");
    static const std::regex lead(R"re(^\s*(?:nohup|setsid(?:\s+-[a-z]+)*|exec|time)\s+)re");
    static const std::regex move(R"re(^\s*cd\s+(?:"([^"]+)"|'([^']+)'|(\S+))\s*$)re");
    static const std::regex other(R"re(^\s*(?:[A-Za-z_][A-Za-z0-9_]*=\S*\s+)*(?:curl|wget|echo|printf|lsof|ss|netstat|fuser|kill|pkill|pgrep|ps|sleep|grep|rg|cat|tail|head|test|nc|xdg-open|open|ssh|git|for|while|until|if|timeout|sed|awk|export|jq|\[)(?:\s|$))re");
    const std::regex names("(^|[^0-9])" + std::to_string(port) + "([^0-9]|$)");
    ServeCommand found;
    auto here = folder;
    for (auto part : parts) {
        std::smatch match;
        if (std::regex_match(part, match, move)) {
            const fs::path to = match[1].matched ? match[1].str() : match[2].matched ? match[2].str() : match[3].str();
            here = to.is_absolute() ? to : (here / to).lexically_normal();
            continue;
        }
        part = std::regex_replace(part, redirects, " ");
        for (std::string before; before != part;) { before = part; part = std::regex_replace(part, lead, ""); }
        part = trimmed(part);
        if (part.empty() || std::regex_search(part, other) || !std::regex_search(part, names)) continue;
        // (a variable or a substitution of that shell would say nothing to another one)
        if (part.find('$') != std::string::npos || part.find('`') != std::string::npos) continue;
        found = {part, here};
    }
    return found;
}

std::string page_problem(const std::string& kind, const std::string& what, const std::string& where) {
    const auto name = [](std::string address) {
        address = address.substr(0, address.find_first_of("?#"));
        const auto slash = address.rfind('/');
        const auto last = slash == std::string::npos || slash + 1 == address.size() ? address_words(address, {}) : decoded(address.substr(slash + 1));
        return last.substr(0, 120);
    };
    if (kind == "missing" || where == "404") return name(what) + " was not found";
    if (kind == "status") return name(what) + " answered " + where.substr(0, 3);
    const auto line = where.rfind(':');
    const auto at = line == std::string::npos || line == 0 ? std::string() : name(where.substr(0, line)) + where.substr(line);
    return (at.empty() || at[0] == ':' ? "" : at + " · ") + (what.rfind("Uncaught ", 0) == 0 ? what.substr(9) : what);
}

} // namespace stellar
