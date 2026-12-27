// A shell in a pseudo-terminal, and what it printed as a grid of cells.
//
// The shell runs in a folder; what it writes is read here (Terminal::pump, never blocking) and
// understood: letters, line ends, the cursor's moves, erasing, colours. What it shows is `rows`
// lines of `columns` cells, with the lines that scrolled away kept above them. Programs that take
// the whole screen (an editor, a pager) are given the same grid: the common moves work, and
// what a full-screen program does beyond them is not promised.
//
// Unix only (Linux, macOS): elsewhere start() says no.
#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace stellar {

struct TerminalCell {
    char32_t letter = U' ';
    // -1: the terminal's own colour. 0..255: the palette. 0x1000000 | RRGGBB: a colour said whole.
    std::int32_t ink = -1, paper = -1;
    bool bold = false, inverse = false, underline = false, faint = false, italic = false;
};

class Terminal {
public:
    Terminal() = default;
    ~Terminal();
    Terminal(const Terminal&) = delete;
    Terminal& operator=(const Terminal&) = delete;

    // Starts the person's shell ($SHELL, or /bin/sh) in `directory`. False when it could not.
    bool start(const std::string& directory, int columns, int rows);
    // Reads what the shell wrote since the last call. True when the grid changed.
    bool pump();
    // What the person typed, as the bytes a terminal sends.
    void send(const std::string& bytes);
    void resize(int columns, int rows);
    // The shell is still there (false after `exit`, or when it was killed).
    bool alive();
    void stop();

    // Understands bytes as if the shell had written them (also how the tests speak to it).
    void feed(const char* bytes, std::size_t count);

    int columns() const { return columns_; }
    int rows() const { return rows_; }
    int cursor_column() const { return x_; }
    int cursor_row() const { return y_; }
    bool cursor_shown() const { return cursor_shown_; }
    // The lines that scrolled away, the oldest first, then the screen's rows: lines() of them.
    int lines() const { return static_cast<int>(gone_.size()) + rows_; }
    const std::vector<TerminalCell>& line(int index) const;
    // A line as text, without the spaces at its end.
    std::string text(int index) const;
    const std::string& title() const { return title_; }
    const std::string& directory() const { return directory_; }
    // Arrow keys are asked for as application keys (ESC O A) and not as cursor keys (ESC [ A).
    bool application_keys() const { return application_keys_; }
    bool bracketed_paste() const { return bracketed_paste_; }

private:
    void put(char32_t letter);
    void line_feed();
    void reverse_feed();
    void scroll_up(int top, int bottom, int count);
    void scroll_down(int top, int bottom, int count);
    void control(char final);
    void colours();
    void erase_cells(int row, int from, int to);
    void clear_screen();
    int value(std::size_t index, int otherwise) const;
    std::vector<TerminalCell>& row(int index) { return screen_[static_cast<std::size_t>(index)]; }

    int master_ = -1;
    long child_ = -1;
    bool exited_ = false;
    int columns_ = 80, rows_ = 24;
    int x_ = 0, y_ = 0, saved_x_ = 0, saved_y_ = 0;
    int top_ = 0, bottom_ = 23;        // the rows that scroll
    bool wrap_next_ = false, cursor_shown_ = true, application_keys_ = false, bracketed_paste_ = false, other_screen_ = false;
    TerminalCell pen_;
    std::vector<std::vector<TerminalCell>> screen_, kept_screen_;
    std::deque<std::vector<TerminalCell>> gone_;
    std::string title_, directory_;
    // What is being read: a letter of several bytes, or an escape sequence not ended yet.
    enum class Reading { Text, Escape, Control, System, SystemEscape, Charset } reading_ = Reading::Text;
    std::string sequence_;
    std::vector<int> values_;
    bool private_ = false, value_open_ = false;
    char32_t letter_ = 0;
    int letter_left_ = 0;
};

}  // namespace stellar
