#include "terminal.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#if defined(__unix__) || defined(__APPLE__)
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <util.h>
#else
#include <pty.h>
#endif
#define STELLAR_TERMINAL_UNIX 1
#endif

namespace stellar {

namespace {
constexpr std::size_t kKept = 4000;   // lines that scrolled away and can still be read

void utf8(std::string& out, char32_t c) {
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) { out += static_cast<char>(0xC0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { out += static_cast<char>(0xE0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    else { out += static_cast<char>(0xF0 | (c >> 18)); out += static_cast<char>(0x80 | ((c >> 12) & 0x3F)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
}
}  // namespace

Terminal::~Terminal() { stop(); }

bool Terminal::start(const std::string& directory, int columns, int rows) {
    stop();
    columns_ = std::max(columns, 2);
    rows_ = std::max(rows, 2);
    directory_ = directory;
    screen_.assign(static_cast<std::size_t>(rows_), std::vector<TerminalCell>(static_cast<std::size_t>(columns_)));
    gone_.clear();
    x_ = y_ = 0;
    top_ = 0;
    bottom_ = rows_ - 1;
    pen_ = {};
    reading_ = Reading::Text;
    exited_ = false;
#if defined(STELLAR_TERMINAL_UNIX)
    struct winsize size{};
    size.ws_col = static_cast<unsigned short>(columns_);
    size.ws_row = static_cast<unsigned short>(rows_);
    int master = -1;
    const pid_t child = forkpty(&master, nullptr, nullptr, &size);
    if (child < 0) return false;
    if (child == 0) {
        if (!directory.empty() && chdir(directory.c_str()) != 0) { /* the shell starts where it can */ }
        // The app may itself have been started with signals ignored or held (from a script, a service):
        // what is ignored stays ignored through exec, and Ctrl+C would then stop nothing in this shell.
        for (const int one : {SIGINT, SIGQUIT, SIGTSTP, SIGTTIN, SIGTTOU, SIGCHLD, SIGPIPE, SIGHUP, SIGTERM, SIGWINCH}) signal(one, SIG_DFL);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, nullptr);
        setenv("TERM", "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);
        const char* shell = std::getenv("SHELL");
        if (!shell || !*shell) shell = "/bin/sh";
        execl(shell, shell, "-i", static_cast<char*>(nullptr));
        _exit(127);
    }
    master_ = master;
    child_ = child;
    fcntl(master_, F_SETFL, fcntl(master_, F_GETFL) | O_NONBLOCK);
    fcntl(master_, F_SETFD, fcntl(master_, F_GETFD) | FD_CLOEXEC);
    return true;
#else
    return false;
#endif
}

void Terminal::stop() {
#if defined(STELLAR_TERMINAL_UNIX)
    if (child_ > 0 && !exited_) {
        kill(static_cast<pid_t>(child_), SIGHUP);
        int status = 0;
        // (a shell that ignores the hang-up is not waited for: it is killed)
        for (int i = 0; i < 20 && waitpid(static_cast<pid_t>(child_), &status, WNOHANG) == 0; ++i) usleep(5000);
        if (waitpid(static_cast<pid_t>(child_), &status, WNOHANG) == 0) { kill(static_cast<pid_t>(child_), SIGKILL); waitpid(static_cast<pid_t>(child_), &status, 0); }
    }
    if (master_ >= 0) close(master_);
#endif
    master_ = -1;
    child_ = -1;
    exited_ = true;
}

bool Terminal::alive() {
#if defined(STELLAR_TERMINAL_UNIX)
    if (child_ <= 0 || exited_) return false;
    int status = 0;
    if (waitpid(static_cast<pid_t>(child_), &status, WNOHANG) == static_cast<pid_t>(child_)) exited_ = true;
    return !exited_;
#else
    return false;
#endif
}

bool Terminal::pump() {
#if defined(STELLAR_TERMINAL_UNIX)
    if (master_ < 0) return false;
    bool changed = false;
    char block[16384];
    // (a bound, so a program that prints without end does not hold the window's frame)
    for (int turn = 0; turn < 16; ++turn) {
        const auto got = read(master_, block, sizeof block);
        if (got <= 0) break;
        feed(block, static_cast<std::size_t>(got));
        changed = true;
    }
    return changed;
#else
    return false;
#endif
}

void Terminal::send(const std::string& bytes) {
#if defined(STELLAR_TERMINAL_UNIX)
    if (master_ < 0 || bytes.empty()) return;
    std::size_t done = 0;
    for (int tries = 0; done < bytes.size() && tries < 200; ++tries) {
        const auto wrote = write(master_, bytes.data() + done, bytes.size() - done);
        if (wrote > 0) done += static_cast<std::size_t>(wrote);
        else if (errno == EAGAIN || errno == EINTR) usleep(1000);
        else break;
    }
#else
    (void)bytes;
#endif
}

void Terminal::resize(int columns, int rows) {
    columns = std::max(columns, 2);
    rows = std::max(rows, 2);
    if (columns == columns_ && rows == rows_) return;
    // Rows taken from the top go to what scrolled away; rows added come back from it.
    while (static_cast<int>(screen_.size()) > rows) {
        if (y_ < static_cast<int>(screen_.size()) - 1 && static_cast<int>(screen_.size()) - 1 > y_) {
            // (an empty row under the cursor is dropped before a written one above it is pushed away)
            bool empty = true;
            for (const auto& cell : screen_.back()) if (cell.letter != U' ') { empty = false; break; }
            if (empty) { screen_.pop_back(); continue; }
        }
        if (!other_screen_) { gone_.push_back(std::move(screen_.front())); if (gone_.size() > kKept) gone_.pop_front(); }
        screen_.erase(screen_.begin());
        y_ = std::max(0, y_ - 1);
    }
    while (static_cast<int>(screen_.size()) < rows) {
        if (!gone_.empty() && !other_screen_) { screen_.insert(screen_.begin(), std::move(gone_.back())); gone_.pop_back(); ++y_; }
        else screen_.emplace_back();
    }
    for (auto& one : screen_) one.resize(static_cast<std::size_t>(columns));
    for (auto& one : gone_) one.resize(static_cast<std::size_t>(columns));
    for (auto& one : kept_screen_) one.resize(static_cast<std::size_t>(columns));
    kept_screen_.resize(kept_screen_.empty() ? 0 : static_cast<std::size_t>(rows), std::vector<TerminalCell>(static_cast<std::size_t>(columns)));
    columns_ = columns;
    rows_ = rows;
    top_ = 0;
    bottom_ = rows_ - 1;
    x_ = std::clamp(x_, 0, columns_ - 1);
    y_ = std::clamp(y_, 0, rows_ - 1);
    wrap_next_ = false;
#if defined(STELLAR_TERMINAL_UNIX)
    if (master_ >= 0) {
        struct winsize size{};
        size.ws_col = static_cast<unsigned short>(columns_);
        size.ws_row = static_cast<unsigned short>(rows_);
        ioctl(master_, TIOCSWINSZ, &size);
    }
#endif
}

const std::vector<TerminalCell>& Terminal::line(int index) const {
    static const std::vector<TerminalCell> none;
    if (index < 0) return none;
    if (index < static_cast<int>(gone_.size())) return gone_[static_cast<std::size_t>(index)];
    index -= static_cast<int>(gone_.size());
    if (index >= static_cast<int>(screen_.size())) return none;
    return screen_[static_cast<std::size_t>(index)];
}

std::string Terminal::text(int index) const {
    const auto& cells = line(index);
    std::size_t end = cells.size();
    while (end > 0 && cells[end - 1].letter == U' ') --end;
    std::string out;
    for (std::size_t i = 0; i < end; ++i) utf8(out, cells[i].letter);
    return out;
}

// ---- What the shell wrote ------------------------------------------------------------------------

void Terminal::scroll_up(int top, int bottom, int count) {
    for (int n = 0; n < count; ++n) {
        if (top == 0 && !other_screen_) { gone_.push_back(std::move(row(0))); if (gone_.size() > kKept) gone_.pop_front(); }
        screen_.erase(screen_.begin() + top);
        screen_.insert(screen_.begin() + bottom, std::vector<TerminalCell>(static_cast<std::size_t>(columns_)));
    }
}

void Terminal::scroll_down(int top, int bottom, int count) {
    for (int n = 0; n < count; ++n) {
        screen_.erase(screen_.begin() + bottom);
        screen_.insert(screen_.begin() + top, std::vector<TerminalCell>(static_cast<std::size_t>(columns_)));
    }
}

void Terminal::line_feed() {
    if (y_ == bottom_) scroll_up(top_, bottom_, 1);
    else if (y_ < rows_ - 1) ++y_;
}

void Terminal::reverse_feed() {
    if (y_ == top_) scroll_down(top_, bottom_, 1);
    else if (y_ > 0) --y_;
}

void Terminal::put(char32_t letter) {
    if (wrap_next_) { x_ = 0; line_feed(); wrap_next_ = false; }
    auto& cell = row(y_)[static_cast<std::size_t>(x_)];
    cell = pen_;
    cell.letter = letter;
    if (x_ >= columns_ - 1) wrap_next_ = true;
    else ++x_;
}

void Terminal::erase_cells(int at, int from, int to) {
    if (at < 0 || at >= rows_) return;
    TerminalCell blank;
    blank.paper = pen_.paper;
    for (int i = std::max(from, 0); i < std::min(to, columns_); ++i) row(at)[static_cast<std::size_t>(i)] = blank;
}

void Terminal::clear_screen() {
    for (int i = 0; i < rows_; ++i) erase_cells(i, 0, columns_);
}

int Terminal::value(std::size_t index, int otherwise) const {
    return index < values_.size() && values_[index] > 0 ? values_[index] : otherwise;
}

void Terminal::colours() {
    if (values_.empty()) values_.push_back(0);
    for (std::size_t i = 0; i < values_.size(); ++i) {
        const int v = values_[i];
        if (v == 0) pen_ = {};
        else if (v == 1) pen_.bold = true;
        else if (v == 2) pen_.faint = true;
        else if (v == 3) pen_.italic = true;
        else if (v == 23) pen_.italic = false;
        else if (v == 4) pen_.underline = true;
        else if (v == 7) pen_.inverse = true;
        else if (v == 22) pen_.bold = pen_.faint = false;
        else if (v == 24) pen_.underline = false;
        else if (v == 27) pen_.inverse = false;
        else if (v >= 30 && v <= 37) pen_.ink = v - 30;
        else if (v == 39) pen_.ink = -1;
        else if (v >= 40 && v <= 47) pen_.paper = v - 40;
        else if (v == 49) pen_.paper = -1;
        else if (v >= 90 && v <= 97) pen_.ink = v - 90 + 8;
        else if (v >= 100 && v <= 107) pen_.paper = v - 100 + 8;
        else if ((v == 38 || v == 48) && i + 1 < values_.size()) {
            std::int32_t colour = -1;
            if (values_[i + 1] == 5 && i + 2 < values_.size()) { colour = std::clamp(values_[i + 2], 0, 255); i += 2; }
            else if (values_[i + 1] == 2 && i + 4 < values_.size()) {
                colour = 0x1000000 | (std::clamp(values_[i + 2], 0, 255) << 16) | (std::clamp(values_[i + 3], 0, 255) << 8) | std::clamp(values_[i + 4], 0, 255);
                i += 4;
            } else break;
            (v == 38 ? pen_.ink : pen_.paper) = colour;
        }
    }
}

void Terminal::control(char final) {
    const int n = value(0, 1);
    wrap_next_ = false;
    if (private_) {
        if (final != 'h' && final != 'l') return;
        const bool on = final == 'h';
        for (const int mode : values_) {
            if (mode == 1) application_keys_ = on;
            else if (mode == 25) cursor_shown_ = on;
            else if (mode == 2004) bracketed_paste_ = on;
            else if (mode == 1049 || mode == 47 || mode == 1047) {
                // The other screen: a full-screen program writes there, and what was shown comes back when it ends.
                if (on && !other_screen_) { kept_screen_ = screen_; saved_x_ = x_; saved_y_ = y_; other_screen_ = true; clear_screen(); x_ = y_ = 0; }
                else if (!on && other_screen_) { screen_ = kept_screen_; kept_screen_.clear(); other_screen_ = false; x_ = saved_x_; y_ = saved_y_; }
                top_ = 0;
                bottom_ = rows_ - 1;
            }
        }
        return;
    }
    switch (final) {
        case 'A': y_ = std::max(y_ - n, 0); break;
        case 'B': case 'e': y_ = std::min(y_ + n, rows_ - 1); break;
        case 'C': case 'a': x_ = std::min(x_ + n, columns_ - 1); break;
        case 'D': x_ = std::max(x_ - n, 0); break;
        case 'E': y_ = std::min(y_ + n, rows_ - 1); x_ = 0; break;
        case 'F': y_ = std::max(y_ - n, 0); x_ = 0; break;
        case 'G': case '`': x_ = std::clamp(n - 1, 0, columns_ - 1); break;
        case 'd': y_ = std::clamp(n - 1, 0, rows_ - 1); break;
        case 'H': case 'f': y_ = std::clamp(n - 1, 0, rows_ - 1); x_ = std::clamp(value(1, 1) - 1, 0, columns_ - 1); break;
        case 'J': {
            const int what = values_.empty() ? 0 : values_[0];
            if (what == 0) { erase_cells(y_, x_, columns_); for (int i = y_ + 1; i < rows_; ++i) erase_cells(i, 0, columns_); }
            else if (what == 1) { for (int i = 0; i < y_; ++i) erase_cells(i, 0, columns_); erase_cells(y_, 0, x_ + 1); }
            else if (what == 2) clear_screen();
            else if (what == 3) gone_.clear();
            break;
        }
        case 'K': {
            const int what = values_.empty() ? 0 : values_[0];
            if (what == 0) erase_cells(y_, x_, columns_);
            else if (what == 1) erase_cells(y_, 0, x_ + 1);
            else erase_cells(y_, 0, columns_);
            break;
        }
        case 'X': erase_cells(y_, x_, x_ + n); break;
        case 'P': {
            auto& cells = row(y_);
            const int count = std::min(n, columns_ - x_);
            cells.erase(cells.begin() + x_, cells.begin() + x_ + count);
            cells.resize(static_cast<std::size_t>(columns_));
            break;
        }
        case '@': {
            auto& cells = row(y_);
            const int count = std::min(n, columns_ - x_);
            cells.insert(cells.begin() + x_, static_cast<std::size_t>(count), TerminalCell{});
            cells.resize(static_cast<std::size_t>(columns_));
            break;
        }
        case 'L': if (y_ >= top_ && y_ <= bottom_) scroll_down(y_, bottom_, std::min(n, bottom_ - y_ + 1)); break;
        case 'M': if (y_ >= top_ && y_ <= bottom_) { const bool keep = other_screen_; other_screen_ = true; scroll_up(y_, bottom_, std::min(n, bottom_ - y_ + 1)); other_screen_ = keep; } break;
        case 'S': scroll_up(top_, bottom_, std::min(n, rows_)); break;
        case 'T': scroll_down(top_, bottom_, std::min(n, rows_)); break;
        case 'm': colours(); break;
        case 'r': {
            top_ = std::clamp(value(0, 1) - 1, 0, rows_ - 1);
            bottom_ = std::clamp(value(1, rows_) - 1, 0, rows_ - 1);
            if (top_ >= bottom_) { top_ = 0; bottom_ = rows_ - 1; }
            x_ = y_ = 0;
            break;
        }
        case 's': saved_x_ = x_; saved_y_ = y_; break;
        case 'u': x_ = std::clamp(saved_x_, 0, columns_ - 1); y_ = std::clamp(saved_y_, 0, rows_ - 1); break;
        case 'n':
            // Where the cursor is, when a program asks.
            if (!values_.empty() && values_[0] == 6) send("\x1b[" + std::to_string(y_ + 1) + ";" + std::to_string(x_ + 1) + "R");
            else if (!values_.empty() && values_[0] == 5) send("\x1b[0n");
            break;
        case 'c': if (values_.empty() || values_[0] == 0) send("\x1b[?6c"); break;
        default: break;
    }
}

void Terminal::feed(const char* bytes, std::size_t count) {
    if (screen_.empty()) screen_.assign(static_cast<std::size_t>(rows_), std::vector<TerminalCell>(static_cast<std::size_t>(columns_)));
    for (std::size_t at = 0; at < count; ++at) {
        const auto byte = static_cast<unsigned char>(bytes[at]);
        switch (reading_) {
            case Reading::Text:
                if (letter_left_ > 0) {
                    if ((byte & 0xC0) == 0x80) {
                        letter_ = (letter_ << 6) | (byte & 0x3F);
                        if (--letter_left_ == 0) put(letter_);
                        break;
                    }
                    letter_left_ = 0;   // (a letter cut short: what follows is read for itself)
                }
                if (byte == 0x1B) { reading_ = Reading::Escape; }
                else if (byte == '\r') { x_ = 0; wrap_next_ = false; }
                else if (byte == '\n' || byte == 0x0B || byte == 0x0C) { line_feed(); wrap_next_ = false; }
                else if (byte == '\b') { if (x_ > 0) --x_; wrap_next_ = false; }
                else if (byte == '\t') { x_ = std::min((x_ / 8 + 1) * 8, columns_ - 1); wrap_next_ = false; }
                else if (byte < 0x20 || byte == 0x7F) { /* a bell, and the rest that shows nothing */ }
                else if (byte < 0x80) put(byte);
                else if ((byte & 0xE0) == 0xC0) { letter_ = byte & 0x1F; letter_left_ = 1; }
                else if ((byte & 0xF0) == 0xE0) { letter_ = byte & 0x0F; letter_left_ = 2; }
                else if ((byte & 0xF8) == 0xF0) { letter_ = byte & 0x07; letter_left_ = 3; }
                break;
            case Reading::Escape:
                reading_ = Reading::Text;
                if (byte == '[') { reading_ = Reading::Control; values_.clear(); private_ = false; value_open_ = false; }
                else if (byte == ']') { reading_ = Reading::System; sequence_.clear(); }
                else if (byte == '(' || byte == ')' || byte == '*' || byte == '+' || byte == '#') reading_ = Reading::Charset;
                else if (byte == 'M') reverse_feed();
                else if (byte == 'D') line_feed();
                else if (byte == 'E') { x_ = 0; line_feed(); }
                else if (byte == '7') { saved_x_ = x_; saved_y_ = y_; }
                else if (byte == '8') { x_ = std::clamp(saved_x_, 0, columns_ - 1); y_ = std::clamp(saved_y_, 0, rows_ - 1); }
                else if (byte == 'c') { pen_ = {}; clear_screen(); x_ = y_ = 0; top_ = 0; bottom_ = rows_ - 1; }
                break;
            case Reading::Charset:
                reading_ = Reading::Text;
                break;
            case Reading::Control:
                if (byte >= '0' && byte <= '9') {
                    if (!value_open_) { values_.push_back(0); value_open_ = true; }
                    values_.back() = std::min(values_.back() * 10 + (byte - '0'), 100000);
                } else if (byte == ';' || byte == ':') {
                    if (!value_open_) values_.push_back(0);
                    value_open_ = false;
                } else if (byte == '?' || byte == '>' || byte == '<' || byte == '=') {
                    private_ = true;
                } else if (byte >= 0x20 && byte <= 0x2F) {
                    /* a mark between the numbers and the letter: not used by what is understood here */
                } else if (byte >= 0x40 && byte <= 0x7E) {
                    reading_ = Reading::Text;
                    control(static_cast<char>(byte));
                } else if (byte == 0x1B) {
                    reading_ = Reading::Escape;
                } else if (byte == '\r') { x_ = 0; } else if (byte == '\n') { line_feed(); }
                break;
            case Reading::System:
            case Reading::SystemEscape:
                if (byte == 0x07 || (reading_ == Reading::SystemEscape && byte == '\\')) {
                    // 0 and 2 name the window: the shell's own word for where it is.
                    if (sequence_.rfind("0;", 0) == 0 || sequence_.rfind("2;", 0) == 0) title_ = sequence_.substr(2);
                    reading_ = Reading::Text;
                } else if (byte == 0x1B) {
                    reading_ = Reading::SystemEscape;
                } else {
                    if (reading_ == Reading::SystemEscape) reading_ = Reading::System;
                    if (sequence_.size() < 4096) sequence_ += static_cast<char>(byte);
                }
                break;
        }
    }
}

}  // namespace stellar
