#include "live.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <thread>

#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace stellar {
namespace fs = std::filesystem;

namespace {

bool blank(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

std::string trimmed(std::string_view text) {
    while (!text.empty() && blank(text.front())) text.remove_prefix(1);
    while (!text.empty() && blank(text.back())) text.remove_suffix(1);
    return std::string(text);
}

bool starts(std::string_view text, std::string_view with) { return text.substr(0, with.size()) == with; }

// A word that ends in a period without ending the sentence.
bool abbreviation(std::string_view before) {
    static const char* const kShort[] = {"e.g.", "i.e.", "etc.", "vs.", "Dr.", "Mr.", "Mrs.", "Ms.", "Sr.", "Sra.", "p.ej.", "No.", "approx."};
    for (const char* word : kShort) {
        const std::string_view tail(word);
        if (before.size() >= tail.size() && before.substr(before.size() - tail.size()) == tail
            && (before.size() == tail.size() || blank(before[before.size() - tail.size() - 1]) || before[before.size() - tail.size() - 1] == '('))
            return true;
    }
    // A list number ("1."): a piece always starts where the last one ended, so it is the whole of it.
    const auto number = before.substr(0, before.size() - 1);
    return !number.empty() && number.size() <= 2 && std::all_of(number.begin(), number.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

} // namespace

std::string live_for_ear(std::string_view text) {
    std::string line = trimmed(text);
    // The marks that open a line: a heading, a bullet, a list number, a quote.
    for (bool again = true; again;) {
        again = false;
        size_t at = 0;
        while (at < line.size() && line[at] == '#') ++at;
        if (at > 0 && at < line.size() && line[at] == ' ') line.erase(0, at + 1), again = true;
        if (starts(line, "- ") || starts(line, "* ") || starts(line, "> ") || starts(line, "+ ")) line.erase(0, 2), again = true;
        if (starts(line, "[ ] ") || starts(line, "[x] ")) line.erase(0, 4), again = true;
        at = 0;
        while (at < line.size() && std::isdigit(static_cast<unsigned char>(line[at]))) ++at;
        if (at > 0 && at <= 2 && at + 1 < line.size() && (line[at] == '.' || line[at] == ')') && line[at + 1] == ' ') line.erase(0, at + 2), again = true;
    }
    std::string out;
    for (size_t at = 0; at < line.size(); ++at) {
        const char c = line[at];
        // A link is said by its words; its address is not.
        if (c == '[') {
            const auto close = line.find(']', at);
            if (close != std::string::npos && close + 1 < line.size() && line[close + 1] == '(') {
                const auto end = line.find(')', close);
                if (end != std::string::npos) {
                    out += line.substr(at + 1, close - at - 1);
                    at = end;
                    continue;
                }
            }
        }
        if (c == '*' || c == '`' || c == '~') continue;
        if (c == '_' && (at + 1 < line.size() && line[at + 1] == '_' || at > 0 && line[at - 1] == '_')) continue;
        if (c == '\n' || c == '\r' || c == '\t') { out += ' '; continue; }
        out += c;
    }
    // Word by word: an address is "a link", a path is its file name.
    std::string said;
    size_t at = 0;
    while (at < out.size()) {
        while (at < out.size() && out[at] == ' ') ++at;
        auto end = out.find(' ', at);
        if (end == std::string::npos) end = out.size();
        if (end == at) break;
        std::string word = out.substr(at, end - at);
        at = end;
        std::string tail;
        while (!word.empty() && std::strchr(".,;:!?)", word.back())) tail.insert(tail.begin(), word.back()), word.pop_back();
        if (starts(word, "http://") || starts(word, "https://")) word = "a link";
        else if (const auto slash = word.find_last_of('/'); slash != std::string::npos && slash + 1 < word.size() && word.find('.', slash) != std::string::npos)
            word = word.substr(slash + 1);
        if (word.empty() && tail.empty()) continue;
        if (!said.empty()) said += ' ';
        said += word + tail;
    }
    if (std::none_of(said.begin(), said.end(), [](unsigned char c) { return std::isalnum(c) != 0 || c >= 0x80; })) return {};
    return said;
}

bool live_spanish(std::string_view text) {
    static const char* const kWords[] = {"el", "la", "los", "las", "que", "de", "en", "un", "una", "es", "está", "para", "con", "por", "pero", "como",
        "ya", "hay", "lo", "se", "su", "al", "del", "y", "esto", "esta", "eso", "qué", "cómo", "muy", "más", "sí", "tu", "mi", "te", "me"};
    int words = 0, hits = 0;
    std::string word;
    const auto close = [&] {
        if (word.empty()) return;
        ++words;
        for (const char* known : kWords) if (word == known) { ++hits; break; }
        word.clear();
    };
    for (size_t at = 0; at < text.size(); ++at) {
        const unsigned char c = static_cast<unsigned char>(text[at]);
        if (c == 0xC2 && at + 1 < text.size() && (static_cast<unsigned char>(text[at + 1]) == 0xBF || static_cast<unsigned char>(text[at + 1]) == 0xA1)) hits += 2;   // ¿ ¡
        if (c == 0xC3 && at + 1 < text.size() && static_cast<unsigned char>(text[at + 1]) == 0xB1) hits += 2;                                                     // ñ
        if (std::isalpha(c) || c >= 0x80) word += static_cast<char>(c < 0x80 ? std::tolower(c) : c);
        else close();
    }
    close();
    return words > 0 && hits * 100 / words >= 18;
}

void LiveCutter::reset() {
    pending_.clear();
    said_.clear();
    in_code_ = told_code_ = told_table_ = team_ = false;
}

void LiveCutter::push(std::vector<std::string>& out, std::string_view piece) {
    auto words = live_for_ear(piece);
    // The closing note for the other agents ("For the team: ...") is shown under the turn, not said.
    if (words.rfind("For the team", 0) == 0) team_ = true;
    if (words.empty() || team_) return;
    said_ += words + " ";
    out.push_back(std::move(words));
}

std::vector<std::string> LiveCutter::cut(bool end) {
    std::vector<std::string> out;
    for (;;) {
        if (in_code_) {
            const auto close = pending_.find("```");
            if (close == std::string::npos) {
                if (end) pending_.clear();
                else if (pending_.size() > 2) pending_.erase(0, pending_.size() - 2);   // (a fence may be half here)
                break;
            }
            pending_.erase(0, close + 3);
            in_code_ = false;
            continue;
        }
        size_t lead = 0;
        while (lead < pending_.size() && blank(pending_[lead])) ++lead;
        pending_.erase(0, lead);
        if (pending_.empty()) break;
        // A row of a table is shown and not read.
        if (pending_.front() == '|') {
            const auto line = pending_.find('\n');
            if (line == std::string::npos && !end) break;
            pending_.erase(0, line == std::string::npos ? pending_.size() : line + 1);
            if (!told_table_) {
                told_table_ = true;
                out.push_back(live_spanish(said_) ? "La tabla está en el chat." : "The table is in the chat.");
            }
            continue;
        }
        if (starts(pending_, "```")) {
            pending_.erase(0, 3);
            in_code_ = true;
            // (not when the answer has just said so itself)
            if (!told_code_ && said_.find("in the chat") == std::string::npos && said_.find("en el chat") == std::string::npos) {
                told_code_ = true;
                out.push_back(live_spanish(said_) ? "El código está en el chat." : "The code is in the chat.");
            }
            continue;
        }
        // The first place this piece ends: the end of a sentence, a line, or the start of code.
        size_t stop = std::string::npos;
        bool fence = false;
        for (size_t at = 0; at < pending_.size(); ++at) {
            const char c = pending_[at];
            if (c == '\n') { stop = at + 1; break; }
            if (c == '`' && starts(std::string_view(pending_).substr(at), "```")) { stop = at; fence = true; break; }
            if ((c == '.' || c == '!' || c == '?') && at + 1 < pending_.size() && blank(pending_[at + 1])) {
                if (c == '.' && abbreviation(std::string_view(pending_).substr(0, at + 1))) continue;
                stop = at + 1;
                break;
            }
        }
        if (stop == std::string::npos) {
            // (two backticks at the end may be the start of a fence: they wait for the next text)
            if (!end) break;
            stop = pending_.size();
        }
        if (fence && stop == 0) continue;
        push(out, std::string_view(pending_).substr(0, stop));
        pending_.erase(0, stop);
    }
    return out;
}

std::vector<std::string> LiveCutter::feed(std::string_view text) {
    pending_ += text;
    return cut(false);
}

std::vector<std::string> LiveCutter::finish() {
    auto out = cut(true);
    pending_.clear();
    in_code_ = false;
    return out;
}

std::string live_vocabulary(const std::vector<std::string>& names, const std::vector<std::string>& texts, size_t limit) {
    std::vector<std::string> list;
    const auto add = [&](std::string word) {
        while (!word.empty() && std::string(".,;:!?()[]{}<>\"'*_-/").find(word.back()) != std::string::npos) word.pop_back();
        size_t start = 0;
        while (start < word.size() && std::string("([{<\"'*_-./@#").find(word[start]) != std::string::npos) ++start;
        word.erase(0, start);
        if (const auto slash = word.find_last_of('/'); slash != std::string::npos) word.erase(0, slash + 1);   // a path: its file
        if (word.size() < 3 || word.size() > 40 || list.size() >= limit) return;
        const auto same = [&](const std::string& other) {
            return other.size() == word.size() && std::equal(other.begin(), other.end(), word.begin(), [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
        };
        if (std::none_of(list.begin(), list.end(), same)) list.push_back(word);
    };
    for (const auto& name : names) add(name);
    // A name, in running text: it has a capital inside or after a small letter, a digit, an underscore,
    // or a dot between letters (a file); or it stands between `code` marks.
    const auto name_like = [](const std::string& word) {
        bool lower = false, letter = false;
        for (size_t i = 0; i < word.size(); ++i) {
            const auto c = static_cast<unsigned char>(word[i]);
            if (c >= 0x80) return false;   // plain words with accents are not names
            if (std::isalpha(c)) letter = true;
            if (std::isdigit(c) || c == '_') return letter || i + 1 < word.size();
            if (std::isupper(c) && lower) return true;
            if (c == '.' && i > 0 && i + 1 < word.size() && std::isalpha(static_cast<unsigned char>(word[i + 1])) && std::isalnum(static_cast<unsigned char>(word[i - 1]))) return true;
            if (std::islower(c)) lower = true;
        }
        return false;
    };
    for (const auto& text : texts) {
        bool code = false, fence = false;
        std::string word;
        const auto end = [&] {
            if (!word.empty() && word.find("://") == std::string::npos && (code || name_like(word))) {
                // (a word in code marks is a name when it has a letter: `ls`, `-la` and `42` are not worth the room)
                if (std::any_of(word.begin(), word.end(), [](unsigned char c) { return std::isalpha(c); })) add(word);
            }
            word.clear();
        };
        for (size_t i = 0; i < text.size() && list.size() < limit; ++i) {
            if (text.compare(i, 3, "```") == 0) { end(); fence = !fence; i += 2; continue; }
            if (fence) continue;   // a block of code is not vocabulary: it is never spoken about word by word
            const char c = text[i];
            if (c == '`') { end(); code = !code; continue; }
            if (std::isspace(static_cast<unsigned char>(c)) || c == ',' || c == '(' || c == ')' || c == '=' || c == '"') { end(); continue; }
            word += c;
        }
        end();
    }
    std::string out;
    for (const auto& word : list) out += (out.empty() ? "" : ", ") + word;
    return out;
}

std::string live_guide() {
    return "\n\nLIVE TALK\n"
        "The user is talking with you by voice, and your answer is read aloud to them a sentence at a time. Answer the way you would speak: "
        "two or three short sentences, plain words, in the language they spoke. Say nothing as a list or under a heading. Code, paths, commands, "
        "diffs and tables are shown in the chat but never read aloud, so put them after the spoken part and only when they are needed, and say in "
        "a few words that they are in the chat. Before work that takes a while, say in one sentence what you are starting; when it ends, say the "
        "result in one or two sentences. Their words reach you through speech recognition: when a word looks wrong, take the likely meaning, and "
        "ask when the difference would change what you do. Never delete, push, send or stop anything on a spoken order alone: say in one sentence "
        "what you would do and ask for a yes first.\n";
}

struct Speaker::Impl {
    pid_t child = -1;
    int in = -1, out = -1;
    std::string buffer;
    bool gone = false;
};

Speaker::Speaker() : impl_(std::make_unique<Impl>()) {}
Speaker::~Speaker() { quit(); }

fs::path Speaker::program() {
    if (const char* own = std::getenv("STELLAR_LIVE_VOICE"); own && *own) return own;
    if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data) return fs::path(data) / "stellar" / "live" / "voice";
    if (const char* home = std::getenv("HOME"); home && *home) return fs::path(home) / ".local" / "share" / "stellar" / "live" / "voice";
    return {};
}

bool Speaker::installed() {
    const auto path = program();
    return !path.empty() && ::access(path.c_str(), X_OK) == 0;
}

bool Speaker::running() const { return impl_->child > 0 && !impl_->gone; }

bool Speaker::start(std::string& error) {
    if (running()) return true;
    quit();
    const auto path = program();
    if (path.empty() || ::access(path.c_str(), X_OK) != 0) {
        error = "Stellar's voice is not set up";
        return false;
    }
    int to[2], from[2];
    if (::pipe(to) != 0) { error = std::strerror(errno); return false; }
    if (::pipe(from) != 0) { error = std::strerror(errno); ::close(to[0]); ::close(to[1]); return false; }
    const pid_t child = ::fork();
    if (child < 0) {
        error = std::strerror(errno);
        for (int fd : {to[0], to[1], from[0], from[1]}) ::close(fd);
        return false;
    }
    if (child == 0) {
        ::dup2(to[0], STDIN_FILENO);
        ::dup2(from[1], STDOUT_FILENO);
        if (const int null = ::open("/dev/null", O_WRONLY); null >= 0) ::dup2(null, STDERR_FILENO);
        for (int fd = 3; fd < 256; ++fd) ::close(fd);
        ::execl(path.c_str(), path.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    ::close(to[0]);
    ::close(from[1]);
    ::fcntl(to[1], F_SETFD, FD_CLOEXEC);
    ::fcntl(from[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(from[0], F_SETFL, ::fcntl(from[0], F_GETFL) | O_NONBLOCK);
    *impl_ = Impl{child, to[1], from[0], {}, false};
    return true;
}

void Speaker::send(const std::string& line) {
    if (!running()) return;
    const auto data = line + "\n";
    // (the voice may have left: a closed pipe must not end Stellar)
    struct sigaction ignore {}, before {};
    ignore.sa_handler = SIG_IGN;
    ::sigaction(SIGPIPE, &ignore, &before);
    size_t done = 0;
    while (done < data.size()) {
        const auto wrote = ::write(impl_->in, data.data() + done, data.size() - done);
        if (wrote < 0 && errno == EINTR) continue;
        if (wrote <= 0) { impl_->gone = true; break; }
        done += static_cast<size_t>(wrote);
    }
    ::sigaction(SIGPIPE, &before, nullptr);
}

void Speaker::say(int id, const std::string& text, const std::string& language) {
    nlohmann::json order = {{"say", text}, {"id", id}};
    if (!language.empty()) order["lang"] = language;
    send(order.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
}

void Speaker::hush() { send(R"({"stop":true})"); }

void Speaker::listen(bool on, int barge, double silence) {
    nlohmann::json order = {{"listen", on}, {"silence", silence}};
    if (barge < 0) order["barge"] = "auto";
    else order["barge"] = barge != 0;
    send(order.dump());
}

void Speaker::words(const std::string& vocabulary) { send(nlohmann::json{{"words", vocabulary}}.dump()); }

void Speaker::unmute() { send(R"({"unmute":true})"); }

void Speaker::chime(const std::string& name) { send(nlohmann::json{{"chime", name}}.dump()); }

void Speaker::part() {
    if (impl_->child <= 0) return;
    if (!impl_->gone) send(R"({"chime":"end","quit":true})");
    if (impl_->in >= 0) ::close(impl_->in);
    if (impl_->out >= 0) ::close(impl_->out);
    // It plays its last sound and leaves by itself; a thread of its own waits for it, so the window does not.
    std::thread([child = impl_->child] {
        for (int tries = 0; tries < 60; ++tries) {
            if (::waitpid(child, nullptr, WNOHANG) != 0) return;
            ::usleep(50 * 1000);
        }
        ::kill(child, SIGKILL);
        ::waitpid(child, nullptr, 0);
    }).detach();
    *impl_ = Impl{};
}

void Speaker::quit() {
    if (impl_->child <= 0) return;
    if (!impl_->gone) send(R"({"quit":true})");
    if (impl_->in >= 0) ::close(impl_->in);
    if (impl_->out >= 0) ::close(impl_->out);
    // It leaves on the closed input; one that does not within a second is ended.
    for (int tries = 0; tries < 20; ++tries) {
        if (::waitpid(impl_->child, nullptr, WNOHANG) != 0) { impl_->child = -1; break; }
        ::usleep(50 * 1000);
    }
    if (impl_->child > 0) {
        ::kill(impl_->child, SIGKILL);
        ::waitpid(impl_->child, nullptr, 0);
    }
    *impl_ = Impl{};
}

std::vector<LiveEvent> Speaker::poll() {
    std::vector<LiveEvent> events;
    if (impl_->child <= 0 || impl_->out < 0) return events;
    char chunk[4096];
    for (;;) {
        const auto got = ::read(impl_->out, chunk, sizeof(chunk));
        if (got > 0) { impl_->buffer.append(chunk, static_cast<size_t>(got)); continue; }
        if (got < 0 && errno == EINTR) continue;
        if (got == 0 && !impl_->gone) {
            impl_->gone = true;
            events.push_back({LiveEvent::Kind::Gone, 0, "The voice stopped", {}});
        }
        break;
    }
    size_t line;
    std::vector<LiveEvent> read;
    while ((line = impl_->buffer.find('\n')) != std::string::npos) {
        const auto json = nlohmann::json::parse(impl_->buffer.substr(0, line), nullptr, false);
        impl_->buffer.erase(0, line + 1);
        if (!json.is_object()) continue;
        if (json.value("ready", false)) read.push_back({LiveEvent::Kind::Ready, 0, json.value("on", std::string()), {}});
        else if (json.contains("speaking")) read.push_back({LiveEvent::Kind::Speaking, json.value("speaking", 0), {}, {}});
        else if (json.contains("spoken")) read.push_back({LiveEvent::Kind::Spoken, json.value("spoken", 0), {}, {}});
        else if (json.value("stopped", false)) read.push_back({LiveEvent::Kind::Stopped, 0, {}, {}});
        else if (json.contains("ears")) read.push_back({LiveEvent::Kind::Ears, json.value("ears", false) ? 1 : 0, json.value("error", std::string()), {}});
        else if (json.contains("mic")) read.push_back({LiveEvent::Kind::Mic, json.value("mic", std::string()) == "muted" ? 1 : 0, {}, {}});
        else if (json.contains("voice")) read.push_back({LiveEvent::Kind::Voice, json.value("voice", false) ? 1 : 0, {}, {}});
        else if (json.contains("hearing")) read.push_back({LiveEvent::Kind::Hearing, 0, json.value("hearing", std::string()), {}});
        else if (json.contains("heard")) read.push_back({LiveEvent::Kind::Heard, 0, json.value("heard", std::string()), json.value("lang", std::string())});
        else if (json.contains("error")) read.push_back({LiveEvent::Kind::Error, json.value("id", 0), json.value("error", std::string()), {}});
    }
    read.insert(read.end(), events.begin(), events.end());
    return read;
}

} // namespace stellar
