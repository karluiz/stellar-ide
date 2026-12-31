// The terminal: a drawer that rises from the status bar over the foot of the centre, with the
// person's own shells in it. Each shell runs in the workspace it was opened from and keeps running
// while the drawer is lowered. The view is a grid of cells drawn in code (Terminal, in
// src/core/terminal.cpp, understands what the shell prints); while it has the keys, the window's
// event hook gives them to the shell before any widget sees them.
#include "app.hpp"
#include "controls.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace stellar {

namespace {
constexpr float kTextSize = 14.0f;
constexpr float kDrawer = 300.0f;

// The sixteen named colours, chosen to read on a dark panel and on a light one's dark terminal ground.
const float kNamed[16][3] = {
    {0.28f, 0.30f, 0.34f}, {0.94f, 0.42f, 0.42f}, {0.45f, 0.82f, 0.52f}, {0.92f, 0.76f, 0.38f},
    {0.45f, 0.66f, 0.98f}, {0.78f, 0.58f, 0.96f}, {0.38f, 0.82f, 0.86f}, {0.80f, 0.82f, 0.84f},
    {0.50f, 0.53f, 0.58f}, {1.00f, 0.56f, 0.56f}, {0.58f, 0.93f, 0.64f}, {1.00f, 0.86f, 0.52f},
    {0.60f, 0.78f, 1.00f}, {0.88f, 0.72f, 1.00f}, {0.54f, 0.92f, 0.96f}, {0.96f, 0.97f, 0.98f}};

void colour_of(std::int32_t colour, const float* otherwise, float* out) {
    if (colour < 0) { out[0] = otherwise[0]; out[1] = otherwise[1]; out[2] = otherwise[2]; return; }
    if (colour & 0x1000000) {
        out[0] = static_cast<float>((colour >> 16) & 0xFF) / 255.0f;
        out[1] = static_cast<float>((colour >> 8) & 0xFF) / 255.0f;
        out[2] = static_cast<float>(colour & 0xFF) / 255.0f;
    } else if (colour < 16) {
        out[0] = kNamed[colour][0]; out[1] = kNamed[colour][1]; out[2] = kNamed[colour][2];
    } else if (colour < 232) {
        const int c = colour - 16;
        const int parts[3] = {c / 36, (c / 6) % 6, c % 6};
        for (int i = 0; i < 3; ++i) out[i] = parts[i] == 0 ? 0.0f : static_cast<float>(55 + parts[i] * 40) / 255.0f;
    } else {
        out[0] = out[1] = out[2] = static_cast<float>(8 + (colour - 232) * 10) / 255.0f;
    }
}

void show(Rid widget, bool on) {
    if ((Rwidget_get_visibility(widget) == R_VISIBLE) != on) Rwidget_set_visibility(widget, on ? R_VISIBLE : R_COLLAPSED);
}

void set_label(Rid label, const std::string& text) {
    if (const char* shown = Rlabel_get_text(label); !shown || text != shown) Rlabel_set_text(label, text.c_str());
}

void append_utf8(std::string& out, char32_t c) {
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) { out += static_cast<char>(0xC0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { out += static_cast<char>(0xE0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    else { out += static_cast<char>(0xF0 | (c >> 18)); out += static_cast<char>(0x80 | ((c >> 12) & 0x3F)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
}
}  // namespace

void App::setup_terminal() {
    const auto view = id("terminal.view");
    Rwidget_set_focusable(view, R_TRUE);
    Rslot_set_halign(view, R_HALIGN_FILL);
    Rcustom_set_paint_callback(view, paint_terminal, this);
    // As tall as every line it holds, so the box around it scrolls back through what went by.
    Rcustom_set_measure_callback(view, [](Rid, float* width, float* height, void* user) {
        auto& app = *static_cast<App*>(user);
        *width = 80.0f;
        int lines = 1;
        if (app.shell_at_ >= 0 && app.shell_at_ < static_cast<int>(app.shells_.size())) lines = app.shells_[static_cast<std::size_t>(app.shell_at_)].terminal->lines();
        *height = static_cast<float>(lines) * std::max(app.terminal_cell_h_, 1.0f);
    }, this);
    // The font is the one the system gives for "monospace", the one the person's own terminal most
    // likely uses: a prompt's signs (branch, folder, the arrows of a prompt theme) are letters of a
    // patched font, and Stellar's code font does not have them. Stellar's stays behind it for what it lacks.
    const auto system_font = [](const char* pattern) -> Rid {
#if defined(__linux__)
        std::string file;
        if (FILE* pipe = popen((std::string("fc-match -f '%{file}' '") + pattern + "' 2>/dev/null").c_str(), "r")) {
            char block[512];
            while (const auto got = fread(block, 1, sizeof block, pipe)) file.append(block, got);
            pclose(pipe);
        }
        std::error_code missing;
        if (file.empty() || !std::filesystem::exists(file, missing)) return R_INVALID_ID;
        const auto font = Rfont_create_from_file(file.c_str());
        return Rfont_is_valid(font) ? font : R_INVALID_ID;
#else
        (void)pattern;
        return R_INVALID_ID;
#endif
    };
    terminal_font_ = system_font("monospace");
    terminal_bold_ = system_font("monospace:bold");
    if (Rfont_is_valid(terminal_font_)) Rfont_set_fallback(terminal_font_, Rfont_get_monospace());
    else terminal_font_ = Rfont_get_monospace();
    if (Rfont_is_valid(terminal_bold_)) Rfont_set_fallback(terminal_bold_, terminal_font_);
    else terminal_bold_ = Rfont_is_valid(Rfont_get_variant(terminal_font_, R_FONT_BOLD)) ? Rfont_get_variant(terminal_font_, R_FONT_BOLD) : terminal_font_;
    terminal_italic_ = system_font("monospace:italic");
    terminal_bold_italic_ = system_font("monospace:bold:italic");
    if (Rfont_is_valid(terminal_italic_)) Rfont_set_fallback(terminal_italic_, terminal_font_); else terminal_italic_ = terminal_font_;
    if (Rfont_is_valid(terminal_bold_italic_)) Rfont_set_fallback(terminal_bold_italic_, terminal_bold_); else terminal_bold_italic_ = terminal_bold_;
    // One cell: the width of a letter of that font, and a line a little taller than it.
    float wide = 0.0f, tall = 0.0f;
    Rfont_measure_text(terminal_font_, kTextSize, "MMMMMMMMMMMMMMMMMMMM", &wide, &tall);
    terminal_cell_w_ = std::max(wide / 20.0f, 4.0f);
    terminal_cell_h_ = std::round(kTextSize * 1.45f);
    // The same grid in a chat's own pane, for its harness.
    const auto harness = id("harness.view");
    Rwidget_set_focusable(harness, R_TRUE);
    Rslot_set_halign(harness, R_HALIGN_FILL);
    Rcustom_set_paint_callback(harness, paint_terminal, this);
    Rcustom_set_measure_callback(harness, [](Rid, float* width, float* height, void* user) {
        auto& app = *static_cast<App*>(user);
        *width = 80.0f;
        const auto* terminal = app.harness_terminal();
        *height = static_cast<float>(terminal ? terminal->lines() : 1) * std::max(app.terminal_cell_h_, 1.0f);
    }, this);
    bind_moving_icon(id("status.terminal.sign"), id("status.terminal"), "status.terminal", "terminal");
    refresh_terminal();
}

void App::show_terminal(bool open) {
    if (open && shells_.empty()) open_shell(workspace_.root());
    if (open && shells_.empty()) { set_status("No shell could be started here"); return; }
    terminal_open_ = open;
    const auto drawer = id("terminal.drawer");
    show(drawer, open);
    if (open) {
        Rwidget_set_size(drawer, -1.0f, kDrawer);
        if (!Raccessibility_get_reduce_motion()) Rwidget_play_transition(drawer, R_TRANSITION_FLY_UP, 0.0f);
        terminal_focused_ = true;
        Rwidget_focus(id("terminal.view"));
        Rscroll_box_scroll_to_end(id("terminal.scroll"));
    } else {
        terminal_focused_ = false;
        Rwidget_focus(id("composer"));
    }
    refresh_terminal();
}

void App::open_shell(const std::string& directory) {
    Shell shell;
    shell.terminal = std::make_unique<Terminal>();
    shell.root = directory;
    shell.name = std::filesystem::path(directory).filename().string();
    if (shell.name.empty()) shell.name = "shell";
    if (!shell.terminal->start(directory, 100, 14)) return;
    shells_.push_back(std::move(shell));
    shell_at_ = static_cast<int>(shells_.size()) - 1;
}

// A chat's harness itself: its own program (`claude --resume …`) in a terminal that takes the place
// of the talk in the chat's pane, so the person has that program whole (its commands, its screens,
// its own way of asking) where the chat is. The program is started from the person's own shell, for
// their PATH and settings, and leaving it (/exit) ends the shell too, which brings the talk back.
std::string App::harness_place(const std::string& thread) const {
    return workspace_.root().string() + "\n" + thread;
}

bool App::harness_open(const std::string& thread) const {
    return !thread.empty() && harness_shells_.count(harness_place(thread)) > 0;
}

Terminal* App::harness_terminal() {
    const auto found = harness_at_.empty() ? harness_shells_.end() : harness_shells_.find(harness_at_);
    return found == harness_shells_.end() ? nullptr : found->second.terminal.get();
}

// Shows the chat's terminal, starting it the first time, or goes back to its talk (the terminal
// keeps running behind). 1 when the terminal is now shown, 0 the talk, -1 when it could not start.
int App::toggle_harness(const std::string& thread, const std::string& directory, const std::string& command, const std::filesystem::path& state_file, const std::filesystem::path& settings_file) {
    const auto key = harness_place(thread);
    if (const auto found = harness_shells_.find(key); found != harness_shells_.end()) {
        found->second.shown = !found->second.shown;
        return found->second.shown ? 1 : 0;
    }
    HarnessShell shell;
    shell.terminal = std::make_unique<Terminal>();
    // As wide and tall as the pane it will take, so its first screen is drawn once and at its size.
    int columns = 100, rows = 30;
    float x = 0, y = 0, w = 0, h = 0;
    Rwidget_get_rect(id("chat.stage"), &x, &y, &w, &h);
    if (w > 80.0f && h > 60.0f) {
        columns = std::clamp(static_cast<int>((w - 20.0f - 14.0f) / terminal_cell_w_), 20, 400);
        rows = std::clamp(static_cast<int>((h - 20.0f) / terminal_cell_h_), 3, 200);
    }
    if (!shell.terminal->start(directory, columns, rows)) return -1;
    shell.state_file = state_file;
    shell.settings_file = settings_file;
    shell.arriving = true;
    shell.started = shell.wrote = std::chrono::steady_clock::now();
    // (a failed start leaves the shell there, with what went wrong in sight)
    shell.terminal->send(" clear && " + command + " && exit\n");
    shell.shown = true;
    harness_shells_[key] = std::move(shell);
    return 1;
}

// Every frame: what the harnesses wrote is read, one that ended is gone, and the pane of the chat
// in focus shows its terminal or its talk, with the grid following the pane's size.
void App::pump_harness() {
    if (harness_shells_.empty() && harness_at_.empty()) return;
    bool changed = false;
    for (auto it = harness_shells_.begin(); it != harness_shells_.end();) {
        const bool wrote = it->second.terminal->pump();
        if (wrote && it->first == harness_at_) changed = true;
        if (auto& one = it->second; one.arriving) {
            // The shell's own start and the line that starts the program are cleared away; what is
            // drawn after that is the program's first screen. It comes into sight once that has
            // settled (or after three seconds, whatever is there).
            const auto now = std::chrono::steady_clock::now();
            if (wrote) one.wrote = now;
            bool blank = true;
            const auto& terminal = *one.terminal;
            for (int at = terminal.lines() - terminal.rows(); at < terminal.lines() && blank; ++at) blank = terminal.text(at).empty();
            // (the start and its clearing often come in one read, so a blank screen after anything was written counts)
            if (!blank) one.seen = true;
            if (blank && (one.seen || one.wrote != one.started)) one.cleared = true;
            if ((one.cleared && !blank && now - one.wrote > std::chrono::milliseconds(140) && now - one.started > std::chrono::milliseconds(400)) || now - one.started > std::chrono::seconds(3)) one.arriving = false;
            Rwindow_request_redraw(window_);
        }
        if (!wrote && !it->second.terminal->alive()) {
            if (it->first == harness_at_) set_status("The harness was left · the chat goes on from the same session");
            std::error_code gone;
            if (!it->second.state_file.empty()) std::filesystem::remove(it->second.state_file, gone);
            if (!it->second.settings_file.empty()) std::filesystem::remove(it->second.settings_file, gone);
            it = harness_shells_.erase(it);
            refresh_encore_sidebar();
            continue;
        }
        ++it;
    }
    // How each stands, as its hooks last wrote it; a "done" that is in sight has been seen.
    if (const auto now = std::chrono::steady_clock::now(); now - harness_looked_ > std::chrono::milliseconds(300)) {
        harness_looked_ = now;
        for (auto& [key, one] : harness_shells_) {
            auto state = one.state;
            if (!one.state_file.empty()) {
                const auto word = solo_harness_state(one.state_file);
                if (word != one.word) one.word = state = word;
            }
            if (state == "done" && one.shown && key == harness_at_) state = "seen";
            if (state == one.state) continue;
            one.state = state;
            refresh_encore_sidebar();
            Rwindow_request_redraw(window_);
        }
    }
    std::string want;
    if (const auto found = harness_shells_.find(harness_place(current_thread_id_)); !current_thread_id_.empty() && found != harness_shells_.end() && found->second.shown && !found->second.arriving) want = found->first;
    if (want != harness_at_) {
        const bool on = !want.empty(), was = !harness_at_.empty();
        harness_at_ = want;
        show(id("chat.body"), !on);
        show(id("chat.harness"), on);
        if (on != was && !Raccessibility_get_reduce_motion()) Rwidget_play_transition(id(on ? "chat.harness" : "chat.body"), on ? R_TRANSITION_SLIDE_LEFT : R_TRANSITION_SLIDE_RIGHT, 0.0f);
        harness_focused_ = on;
        Rwidget_focus(id(on ? "harness.view" : "composer"));
        changed = true;
    }
    if (Terminal* terminal = harness_terminal()) {
        float x = 0, y = 0, w = 0, h = 0;
        Rwidget_get_rect(id("harness.scroll"), &x, &y, &w, &h);
        if (w > 40.0f && h > 20.0f) {
            const int columns = std::clamp(static_cast<int>((w - 14.0f) / terminal_cell_w_), 20, 400);
            const int rows = std::clamp(static_cast<int>(h / terminal_cell_h_), 3, 200);
            if (columns != terminal->columns() || rows != terminal->rows()) { terminal->resize(columns, rows); changed = true; }
        }
        // The keys are the harness's only while the chat is the view on screen and nothing was opened over it.
        if (harness_focused_ && (Rwindow_has_popup(window_) || active_view(id("center.tabs")) != 0)) harness_focused_ = false;
    }
    if (changed) {
        Rwidget_invalidate(id("harness.view"));
        Rscroll_box_scroll_to_end(id("harness.scroll"));
        Rwindow_request_redraw(window_);
    }
}

void App::close_shell(int index) {
    if (index < 0 || index >= static_cast<int>(shells_.size())) return;
    shells_.erase(shells_.begin() + index);
    if (shell_at_ >= static_cast<int>(shells_.size())) shell_at_ = static_cast<int>(shells_.size()) - 1;
    else if (index < shell_at_) --shell_at_;
    if (shells_.empty()) { shell_at_ = -1; show_terminal(false); }
    refresh_terminal();
}

bool App::terminal_action(const std::string& name) {
    if (name == "terminal.toggle") {
        encore_pending_.push_back([this] { show_terminal(!terminal_open_); });
    } else if (name == "terminal.new") {
        encore_pending_.push_back([this] {
            open_shell(workspace_.root());
            if (!terminal_open_) show_terminal(true);
            terminal_focused_ = true;
            Rwidget_focus(id("terminal.view"));
            refresh_terminal();
        });
    } else return false;
    Rwindow_request_redraw(window_);
    return true;
}

// The tabs (one per shell, with a way to end it) and the capsule in the status bar.
void App::refresh_terminal() {
    std::string key = std::to_string(shell_at_) + (terminal_open_ ? "o" : "c");
    for (const auto& shell : shells_) key += "|" + shell.name;
    if (key == terminal_shown_) return;
    terminal_shown_ = key;
    set_label(id("status.terminal.label"), shells_.empty() ? std::string("Terminal") : shells_.size() == 1 ? std::string("Terminal · 1") : "Terminal · " + std::to_string(shells_.size()));
    Rwidget_set_color_role(id("status.terminal.label"), R_COLOR_TEXT, terminal_open_ ? R_COLOR_ACCENT : R_COLOR_TEXT, 1.0f);
    Rwidget_set_opacity(id("status.terminal.sign"), terminal_open_ ? 1.0f : 0.7f);
    const char* says = terminal_open_ ? "Lower the terminal · its shells keep running" : shells_.empty() ? "Terminal · a shell in this workspace" : "Raise the terminal";
    Rwidget_set_tooltip(id("status.terminal"), says);
    Rwidget_set_accessible_name(id("status.terminal"), says);
    const auto tabs = id("terminal.tabs");
    Rwidget_clear_children(tabs);
    for (int i = 0; i < static_cast<int>(shells_.size()); ++i) {
        const bool here = i == shell_at_;
        const auto tab = Rwidget_add_child(tabs, controls::button(shells_[static_cast<std::size_t>(i)].name.c_str(), here ? controls::Button::Secondary : controls::Button::Flat));
        Rwidget_set_size(tab, -1.0f, 28.0f);
        Rwidget_set_name(tab, ("terminal.tab:" + std::to_string(i)).c_str());
        Rwidget_set_tooltip(tab, shells_[static_cast<std::size_t>(i)].root.c_str());
        Rwidget_set_accessible_name(tab, ((here ? "Shown: shell in " : "Show the shell in ") + shells_[static_cast<std::size_t>(i)].name).c_str());
        Rbutton_set_clicked_callback(tab, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const int index = std::atoi(std::string(Rwidget_get_name(button)).substr(std::string("terminal.tab:").size()).c_str());
            app.encore_pending_.push_back([&app, index] {
                if (index < 0 || index >= static_cast<int>(app.shells_.size())) return;
                app.shell_at_ = index;
                app.terminal_focused_ = true;
                Rwidget_focus(app.id("terminal.view"));
                app.refresh_terminal();
                Rwidget_invalidate(app.id("terminal.view"));
                Rscroll_box_scroll_to_end(app.id("terminal.scroll"));
            });
            Rwindow_request_redraw(app.window_);
        }, this);
        if (here) {
            const auto end = Rwidget_add_child(tabs, controls::button("", controls::Button::Flat));
            if (const auto sign = icon_texture("close"); sign != R_INVALID_ID) Rbutton_set_icon(end, sign, 10.0f);
            Rwidget_set_size(end, 24.0f, 24.0f);
            Rwidget_set_metric(end, R_METRIC_CORNER_RADIUS, 12.0f);
            Rwidget_set_metric(end, R_METRIC_PADDING_X, 0.0f);
            Rslot_set_valign(end, R_VALIGN_CENTER);
            Rwidget_set_name(end, ("terminal.end:" + std::to_string(i)).c_str());
            Rwidget_set_tooltip(end, "End this shell");
            Rwidget_set_accessible_name(end, ("End the shell in " + shells_[static_cast<std::size_t>(i)].name).c_str());
            Rbutton_set_clicked_callback(end, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const int index = std::atoi(std::string(Rwidget_get_name(button)).substr(std::string("terminal.end:").size()).c_str());
                app.encore_pending_.push_back([&app, index] { app.close_shell(index); });
                Rwindow_request_redraw(app.window_);
            }, this);
        }
    }
}

// Every frame: what the shells wrote is read, the grid follows the drawer's size, and a shell that ended is gone.
void App::pump_terminal() {
    pump_harness();
    if (shells_.empty()) return;
    bool changed = false;
    for (int i = 0; i < static_cast<int>(shells_.size()); ++i) {
        auto& shell = shells_[static_cast<std::size_t>(i)];
        const bool wrote = shell.terminal->pump();
        if (wrote && i == shell_at_) changed = true;
        if (!wrote && !shell.terminal->alive()) {
            // `exit`, or the shell was ended from outside: its tab goes.
            close_shell(i);
            Rwidget_invalidate(id("terminal.view"));
            Rwindow_request_redraw(window_);
            return;
        }
    }
    if (!terminal_open_ || shell_at_ < 0 || shell_at_ >= static_cast<int>(shells_.size())) return;
    auto& terminal = *shells_[static_cast<std::size_t>(shell_at_)].terminal;
    float x = 0, y = 0, w = 0, h = 0;
    Rwidget_get_rect(id("terminal.scroll"), &x, &y, &w, &h);
    if (w > 40.0f && h > 20.0f) {
        const int columns = std::clamp(static_cast<int>((w - 14.0f) / terminal_cell_w_), 20, 400);
        const int rows = std::clamp(static_cast<int>(h / terminal_cell_h_), 3, 200);
        if (columns != terminal.columns() || rows != terminal.rows()) { terminal.resize(columns, rows); changed = true; }
    }
    // (the tab says where the shell is, when the shell names its window)
    if (changed) {
        Rwidget_invalidate(id("terminal.view"));
        Rscroll_box_scroll_to_end(id("terminal.scroll"));
        Rwindow_request_redraw(window_);
    }
    // The keys are the terminal's only while it is in view and nothing was opened over it.
    if (terminal_focused_ && (Rwindow_has_popup(window_) || active_view(id("center.tabs")) < 0)) terminal_focused_ = false;
}

void App::paint_terminal(Rid widget, RPainter* painter, float width, float height, void* user) {
    (void)height;
    auto& app = *static_cast<App*>(user);
    // The drawer's shell, or the harness in a chat's pane: the same grid in either.
    const bool tile = widget == app.id("harness.view");
    const Terminal* shown = tile ? app.harness_terminal() : app.shell_at_ >= 0 && app.shell_at_ < static_cast<int>(app.shells_.size()) ? app.shells_[static_cast<std::size_t>(app.shell_at_)].terminal.get() : nullptr;
    if (!shown) return;
    const auto& terminal = *shown;
    const auto scroll = app.id(tile ? "harness.scroll" : "terminal.scroll");
    const bool focused = tile ? app.harness_focused_ : app.terminal_focused_;
    const float cw = app.terminal_cell_w_, ch = app.terminal_cell_h_;
    float ink[4], accent[4], ground[4];
    Rtheme_get_color(R_COLOR_TEXT, &ink[0], &ink[1], &ink[2], &ink[3]);
    Rtheme_get_color(R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    Rtheme_get_color(R_COLOR_WINDOW, &ground[0], &ground[1], &ground[2], &ground[3]);
    const auto font = app.terminal_font_;
    // Only the lines in view are drawn: the box says how far it was scrolled.
    float off_x = 0.0f, off_y = 0.0f, bx = 0, by = 0, bw = 0, bh = 0;
    Rscroll_box_get_offset(scroll, &off_x, &off_y);
    Rwidget_get_rect(scroll, &bx, &by, &bw, &bh);
    const int lines = terminal.lines();
    const int first = std::clamp(static_cast<int>(off_y / ch) - 1, 0, lines);
    const int last = std::clamp(static_cast<int>((off_y + bh) / ch) + 2, 0, lines);
    std::string run;
    for (int at = first; at < last; ++at) {
        const auto& cells = terminal.line(at);
        const float y = static_cast<float>(at) * ch;
        const int count = static_cast<int>(cells.size());
        for (int from = 0; from < count;) {
            const auto& lead = cells[static_cast<std::size_t>(from)];
            int to = from + 1;
            while (to < count) {
                const auto& next = cells[static_cast<std::size_t>(to)];
                if (next.ink != lead.ink || next.paper != lead.paper || next.bold != lead.bold || next.inverse != lead.inverse || next.faint != lead.faint || next.underline != lead.underline || next.italic != lead.italic) break;
                ++to;
            }
            float fore[3], back[3];
            colour_of(lead.ink, ink, fore);
            colour_of(lead.paper, ground, back);
            const bool paper = lead.paper >= 0 || lead.inverse;
            if (lead.inverse) std::swap_ranges(fore, fore + 3, back);
            const float x = static_cast<float>(from) * cw;
            if (paper && x < width) Rdraw_rect(painter, x, y, static_cast<float>(to - from) * cw, ch, 0.0f, back[0], back[1], back[2], 1.0f);
            run.clear();
            bool any = false;
            for (int i = from; i < to; ++i) {
                const auto letter = cells[static_cast<std::size_t>(i)].letter;
                any = any || letter != U' ';
                append_utf8(run, letter);
            }
            if (any) {
                Rdraw_text(painter, lead.bold && lead.italic ? app.terminal_bold_italic_ : lead.bold ? app.terminal_bold_ : lead.italic ? app.terminal_italic_ : font,
                           kTextSize, x, y + std::round((ch - kTextSize * 1.2f) / 2.0f), run.c_str(), fore[0], fore[1], fore[2], lead.faint ? 0.6f : 1.0f);
                if (lead.underline) Rdraw_rect(painter, x, y + ch - 2.0f, static_cast<float>(to - from) * cw, 1.0f, 0.0f, fore[0], fore[1], fore[2], 0.8f);
            }
            from = to;
        }
    }
    // The cursor: a block in the accent while the keys are the terminal's, its outline when they are not.
    if (terminal.cursor_shown()) {
        const float x = static_cast<float>(terminal.cursor_column()) * cw;
        const float y = static_cast<float>(lines - terminal.rows() + terminal.cursor_row()) * ch;
        if (focused) Rdraw_rect(painter, x, y, cw, ch, 2.0f, accent[0], accent[1], accent[2], 0.62f);
        else Rdraw_rect_outline(painter, x + 0.5f, y + 0.5f, cw - 1.0f, ch - 1.0f, 2.0f, 1.0f, ink[0], ink[1], ink[2], 0.5f);
    }
}

// The keys, before any widget: while the terminal has them they go to the shell as the bytes a terminal sends.
bool App::terminal_key(const REvent* event) {
    Terminal* tile = harness_terminal();
    const bool drawer = terminal_open_ && shell_at_ >= 0 && shell_at_ < static_cast<int>(shells_.size());
    if (!tile && !drawer) return false;
    if (event->type == R_EVENT_MOUSE_DOWN) {
        // A press in a grid gives it the keys; a press anywhere else takes them away.
        const auto press = [&](const char* box, const char* grid, bool& focused) {
            float x = 0, y = 0, w = 0, h = 0;
            Rwidget_get_rect(id(box), &x, &y, &w, &h);
            const bool inside = event->x >= x && event->x < x + w && event->y >= y && event->y < y + h;
            if (inside == focused) return;
            focused = inside;
            if (inside) Rwidget_focus(id(grid));
            Rwidget_invalidate(id(grid));
            Rwindow_request_redraw(window_);
        };
        if (drawer) press("terminal.scroll", "terminal.view", terminal_focused_);
        if (tile) press("harness.scroll", "harness.view", harness_focused_);
        return false;
    }
    if (Rwindow_has_popup(window_)) return false;
    const bool in_drawer = drawer && terminal_focused_;
    const bool in_tile = !in_drawer && tile && harness_focused_;
    if (!in_drawer && !in_tile) return false;
    // In a chat's pane Alt is still the wall's: Alt+T goes back to the talk, and the other keys of a
    // wall of chats (the chat beside, a new one, the one that waits) work from inside the harness.
    if (in_tile && event->type == R_EVENT_KEY_DOWN && (event->modifiers & R_MOD_ALT) && !(event->modifiers & R_MOD_CTRL) && event->key != R_KEY_BACKSPACE && event->key != R_KEY_ENTER) {
        if (event->key != R_KEY_T) return false;
        encore_pending_.push_back([this] { solo_open_harness(current_thread_id_); });
        return true;
    }
    auto& terminal = in_tile ? *tile : *shells_[static_cast<std::size_t>(shell_at_)].terminal;
    const auto said = [&](const std::string& bytes) {
        terminal.send(bytes);
        Rscroll_box_scroll_to_end(id(in_tile ? "harness.scroll" : "terminal.scroll"));
        Rwindow_request_redraw(window_);
        return true;
    };
    if (event->type == R_EVENT_TEXT) {
        if (event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER)) return true;
        if (event->codepoint < 0x20 || event->codepoint == 0x7F) return true;
        std::string bytes;
        append_utf8(bytes, static_cast<char32_t>(event->codepoint));
        return said(bytes);
    }
    if (event->type == R_EVENT_KEY_UP) return true;
    if (event->type != R_EVENT_KEY_DOWN) return false;
    const bool ctrl = event->modifiers & R_MOD_CTRL, shift = event->modifiers & R_MOD_SHIFT, alt = event->modifiers & R_MOD_ALT;
    if (event->modifiers & R_MOD_SUPER) return false;
    // Ctrl+Shift+V pastes and Ctrl+Shift+C copies what is on screen's last lines: plain Ctrl+C is the shell's (it stops what runs).
    if (ctrl && shift && event->key == R_KEY_V) {
        if (!Rclipboard_has_text()) return true;
        std::string text = Rclipboard_get_text() ? Rclipboard_get_text() : "";
        std::replace(text.begin(), text.end(), '\n', '\r');
        return said(terminal.bracketed_paste() ? "\x1b[200~" + text + "\x1b[201~" : text);
    }
    if (ctrl && shift) return false;   // (the app's own shortcuts with both held still work)
    const char* arrow = terminal.application_keys() ? "\x1bO" : "\x1b[";
    switch (event->key) {
        case R_KEY_ENTER: case R_KEY_KP_ENTER: return said("\r");
        case R_KEY_BACKSPACE: return said(alt ? "\x1b\x7f" : "\x7f");
        case R_KEY_TAB: return said(shift ? "\x1b[Z" : "\t");
        case R_KEY_ESCAPE: return said("\x1b");
        case R_KEY_UP: return said(std::string(arrow) + "A");
        case R_KEY_DOWN: return said(std::string(arrow) + "B");
        case R_KEY_RIGHT: return said(ctrl ? "\x1b[1;5C" : std::string(arrow) + "C");
        case R_KEY_LEFT: return said(ctrl ? "\x1b[1;5D" : std::string(arrow) + "D");
        case R_KEY_HOME: return said("\x1b[H");
        case R_KEY_END: return said("\x1b[F");
        case R_KEY_DELETE: return said("\x1b[3~");
        case R_KEY_INSERT: return said("\x1b[2~");
        case R_KEY_PAGE_UP: return said("\x1b[5~");
        case R_KEY_PAGE_DOWN: return said("\x1b[6~");
        default: break;
    }
    if (ctrl && event->key >= R_KEY_A && event->key <= R_KEY_Z) return said(std::string(1, static_cast<char>(event->key - R_KEY_A + 1)));
    if (ctrl && event->key == R_KEY_SPACE) return said(std::string(1, '\0'));
    if (alt && event->key >= R_KEY_A && event->key <= R_KEY_Z) return said(std::string("\x1b") + static_cast<char>('a' + (event->key - R_KEY_A)));
    // A letter: its text comes as its own event. The key is taken so no widget acts on it.
    return true;
}

}  // namespace stellar
