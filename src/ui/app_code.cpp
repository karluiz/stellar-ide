// The code editor of Files beyond its text: folding (the menu, its floating button) and HTML shown as
// the page it is.
#include "app.hpp"
#include "code_outline.hpp"

#include <algorithm>
#include <cmath>
#include <raven_web.h>
#include <sstream>
#include <string>
#include <vector>

namespace stellar {
namespace {

enum FoldAction { kFoldHere, kUnfoldHere, kFoldAll, kUnfoldAll, kFoldMethods, kFoldLevel1, kFoldLevel2, kFoldLevel3, kSelectAll, kMentionFile, kFoldOthers };

std::vector<std::string> lines_of(Rid editor) {
    std::vector<std::string> lines;
    const int count = Rtext_editor_get_line_count(editor);
    lines.reserve(static_cast<size_t>(std::max(0, count)));
    for (int i = 0; i < count; ++i) {
        const char* line = Rtext_editor_get_line(editor, i);
        lines.emplace_back(line ? line : "");
    }
    return lines;
}

// Regions `level` deep (1: those inside no other), as they stand in the file.
std::vector<int> regions_at(Rid editor, int level) {
    std::vector<int> found, ends;
    const int count = Rtext_editor_get_line_count(editor);
    for (int i = 0; i < count; ++i) {
        while (!ends.empty() && ends.back() < i) ends.pop_back();
        const int end = Rtext_editor_get_fold_end(editor, i);
        if (end <= i) continue;
        if (static_cast<int>(ends.size()) + 1 == level) found.push_back(i);
        ends.push_back(end);
    }
    return found;
}

} // namespace

// ---- Folding

// The methods that can be folded: where their body opens, the outer ones only.
std::vector<int> App::foldable_methods() const {
    const auto editor = id("code.editor");
    std::vector<int> found;
    int inside = -1;
    for (const int line : method_lines(lines_of(editor))) {
        const int end = Rtext_editor_get_fold_end(editor, line);
        if (line <= inside || end <= line) continue;
        found.push_back(line);
        inside = end;
    }
    return found;
}

void App::open_fold_menu(float x, float y, int line) {
    const auto editor = id("code.editor");
    if (Rwidget_is_valid(fold_menu_)) Rwidget_destroy(fold_menu_);
    fold_menu_ = Rwidget_create(R_WIDGET_MENU);
    Rwidget_set_metric(fold_menu_, R_METRIC_ROW_HEIGHT, 28.0f);
    fold_menu_line_ = line;
    const auto add = [&](Rid menu, const char* text, int action, bool possible = true, const char* keys = nullptr) {
        const auto item = Rmenu_add_item(menu, text);
        if (keys) Rmenu_item_set_shortcut_text(item, keys);
        Rwidget_set_enabled(item, possible ? R_TRUE : R_FALSE);
        Rwidget_set_user_handle(item, reinterpret_cast<void*>(static_cast<std::intptr_t>(action)));
        Rmenu_item_set_clicked_callback(item, [](Rid chosen, void* user) {
            auto& app = *static_cast<App*>(user);
            const int action = static_cast<int>(reinterpret_cast<std::intptr_t>(Rwidget_get_user_handle(chosen)));
            app.encore_pending_.push_back([&app, action] { app.fold_action(action); });
        }, this);
    };
    const int count = Rtext_editor_get_line_count(editor);
    bool any = false, folded = false;
    for (int i = 0; i < count && !(any && folded); ++i) {
        any = any || Rtext_editor_get_fold_end(editor, i) > i;
        folded = folded || Rtext_editor_is_folded(editor, i);
    }
    const bool here_folded = line >= 0 && Rtext_editor_is_folded(editor, line);
    if (here_folded) add(fold_menu_, "Unfold this block", kUnfoldHere, true, "Ctrl+Shift+]");
    else add(fold_menu_, "Fold this block", kFoldHere, any, "Ctrl+Shift+[");
    add(fold_menu_, "Fold everything else", kFoldOthers, any);
    Rmenu_add_separator(fold_menu_);
    add(fold_menu_, "Fold all", kFoldAll, any);
    add(fold_menu_, "Fold methods", kFoldMethods, !foldable_methods().empty());
    const auto levels = Rmenu_add_menu(fold_menu_, "Fold level");
    Rwidget_set_metric(levels, R_METRIC_ROW_HEIGHT, 28.0f);
    add(levels, "1 · outer blocks", kFoldLevel1, any);
    add(levels, "2 · what they hold", kFoldLevel2, !regions_at(editor, 2).empty());
    add(levels, "3 · one deeper", kFoldLevel3, !regions_at(editor, 3).empty());
    add(fold_menu_, "Unfold all", kUnfoldAll, folded);
    Rmenu_add_separator(fold_menu_);
    add(fold_menu_, "Select all", kSelectAll, true, "Ctrl+A");
    add(fold_menu_, "Attach this file to the chat", kMentionFile);
    Rmenu_open(fold_menu_, window_, x, y);
}

void App::fold_action(int action) {
    const auto editor = id("code.editor");
    if (Rwidget_get_visibility(editor) != R_VISIBLE) return;
    const auto fold = [&](const std::vector<int>& lines) {
        // From the last up: folding one does not disturb those above it.
        for (auto at = lines.rbegin(); at != lines.rend(); ++at) Rtext_editor_fold(editor, *at);
        return lines.size();
    };
    const auto said = [&](size_t count, const char* what) {
        set_status(std::to_string(count) + " " + what + (count == 1 ? "" : "s") + " folded");
    };
    switch (action) {
    case kFoldHere:
        if (!Rtext_editor_fold(editor, fold_menu_line_)) set_status("Nothing to fold on this line");
        break;
    case kUnfoldHere: Rtext_editor_unfold(editor, fold_menu_line_); break;
    case kFoldAll: Rtext_editor_fold_all(editor); set_status("Everything is folded"); break;
    case kUnfoldAll: Rtext_editor_unfold_all(editor); set_status("Everything is unfolded"); break;
    case kFoldMethods: {
        Rtext_editor_unfold_all(editor);
        said(fold(foldable_methods()), "method");
        break;
    }
    case kFoldLevel1: case kFoldLevel2: case kFoldLevel3:
        Rtext_editor_unfold_all(editor);
        said(fold(regions_at(editor, action - kFoldLevel1 + 1)), "block");
        break;
    case kFoldOthers: {
        // The block around the line, and those that hold it, stay open.
        const int line = fold_menu_line_, count = Rtext_editor_get_line_count(editor);
        Rtext_editor_unfold_all(editor);
        std::vector<int> others;
        for (int i = 0; i < count; ++i) {
            const int end = Rtext_editor_get_fold_end(editor, i);
            if (end <= i || (line >= i && line <= end)) continue;
            others.push_back(i);
            i = end;   // (what is inside goes with it)
        }
        said(fold(others), "block");
        break;
    }
    case kSelectAll: Rwidget_focus(editor); Rtext_editor_select_all(editor); return;
    case kMentionFile: attach_open_file(); return;
    default: return;
    }
    Rwidget_focus(editor);
}

// (from editor_tab_key: a widget has one event callback)
bool App::code_right_click(const REvent* event) {
    if (event->type != R_EVENT_MOUSE_DOWN || event->button != R_MOUSE_RIGHT) return false;
    int margin = 0;
    const int line = Rtext_editor_get_line_at(id("code.editor"), event->x, event->y, &margin);
    encore_pending_.push_back([this, x = event->x, y = event->y, line] { open_fold_menu(x, y, line); });
    return true;
}

// Once a frame: the button floats in the top right corner of the code, while the code has anything to
// fold; and a page that is no longer shown gives its browser back.
void App::refresh_code_tools() {
    const auto button = id("code.fold.box"), editor = id("code.editor");
    const bool on_files = active_view(id("center.tabs")) == 1;
    bool wanted = on_files && !current_code_path_.empty() && Rwidget_get_visibility(editor) == R_VISIBLE;
    if (wanted) {
        const int lines = Rtext_editor_get_line_count(editor);
        if (fold_seen_path_ != current_code_path_ || fold_seen_lines_ != lines) {
            fold_seen_path_ = current_code_path_;
            fold_seen_lines_ = lines;
            fold_possible_ = false;
            for (int i = 0; i < lines && !fold_possible_; ++i) fold_possible_ = Rtext_editor_get_fold_end(editor, i) > i;
        }
        wanted = fold_possible_ && !Rwidget_is_valid(open_overlay()) && !Rtext_editor_is_find_shown(editor);
    }
    if (wanted) {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f, bx = 0.0f, by = 0.0f;
        Rwidget_get_rect(editor, &x, &y, &w, &h);
        Rwidget_get_rect(button, &bx, &by, nullptr, nullptr);
        const float left = std::round(x + w - 52.0f), top = std::round(y + 8.0f);
        if (std::abs(left - bx) > 0.5f || std::abs(top - by) > 0.5f) Rslot_set_padding(button, left, top, 0.0f, 0.0f);
    }
    if ((Rwidget_get_visibility(button) == R_VISIBLE) != wanted) Rwidget_set_visibility(button, wanted ? R_VISIBLE : R_COLLAPSED);
}

// ---- HTML as a page

namespace {

// Said to every page once it is loaded. Web links go out; full screen is the window's, since the browser
// that draws the page has no screen; and the files the page is made of are told, to be watched.
const char* kWebPage = R"js((() => {
  if (window.__stellarFull) return;
  const tell = (what) => window.raven.postMessage('stellar-' + what);
  document.addEventListener('click', (event) => {
    const link = event.target.closest && event.target.closest('a[href]');
    if (!link || event.defaultPrevented || !/^https?:$/.test(link.protocol)) return;
    event.preventDefault();
    tell('link:' + link.href);
  });
  let full = null;
  const set = (element) => { if (full === element) return; full = element; document.dispatchEvent(new Event('fullscreenchange', { bubbles: true })); };
  window.__stellarFull = (on) => set(on ? full || document.documentElement : null);
  Object.defineProperty(document, 'fullscreenElement', { get: () => full, configurable: true });
  Object.defineProperty(document, 'fullscreenEnabled', { get: () => true, configurable: true });
  Element.prototype.requestFullscreen = function () {
    if (!navigator.userActivation.isActive) return Promise.reject(new TypeError('Permissions check failed'));
    set(this);
    tell('full:on');
    return Promise.resolve();
  };
  document.exitFullscreen = () => { set(null); tell('full:off'); return Promise.resolve(); };
  const files = new Set();
  const add = (address) => { try { const url = new URL(address, document.baseURI); if (url.protocol === 'file:') files.add(decodeURIComponent(url.pathname)); } catch (error) {} };
  performance.getEntriesByType('resource').forEach((entry) => add(entry.name));
  document.querySelectorAll('[src]').forEach((element) => add(element.getAttribute('src')));
  document.querySelectorAll('link[href]').forEach((element) => add(element.getAttribute('href')));
  tell('files:' + [...files].slice(0, 200).join('\n'));
})())js";

// A preview that was left is kept this long, with its page as it was: coming back to it is immediate.
constexpr auto kWebKept = std::chrono::minutes(2);

} // namespace

// The page is drawn by the browser that is installed (Chromium, Chrome, Edge, Brave), hidden and with
// an empty profile of its own: none of the person's accounts are in it. A file runs only when Preview
// is asked for, or stays the choice for the next ones.
void App::show_web_preview() {
    web_left_at_ = {};
    // One that failed (the browser stopped) starts again.
    if (Rwidget_is_valid(web_view_) && *Rweb_view_get_error(web_view_)) {
        set_web_full(false);
        Rwidget_destroy(web_view_);
        web_view_ = R_INVALID_ID;
    }
    if (!Rwidget_is_valid(web_view_)) {
        web_view_ = Rwidget_add_child(id("code.web"), Rweb_view_create());
        Rslot_set_halign(web_view_, R_HALIGN_FILL);
        Rslot_set_valign(web_view_, R_VALIGN_FILL);
        Rwidget_set_accessible_name(web_view_, "HTML preview");
        Rweb_view_set_corner_radius(web_view_, 14.0f);
        web_path_.clear();
        Rweb_view_set_event_callback(web_view_, [](Rid view, RWebEvent event, void* user) {
            auto& app = *static_cast<App*>(user);
            if (event == R_WEB_EVENT_FAILED) {
                app.set_web_full(false);
                return app.set_status(std::string("The page could not be shown · ") + Rweb_view_get_error(view));
            }
            if (event != R_WEB_EVENT_LOADED) return;
            Rweb_view_run_javascript(view, kWebPage, nullptr, nullptr);
            app.annotate_page();
            if (app.web_full_) Rweb_view_run_javascript(view, "__stellarFull(true)", nullptr, nullptr);
        }, this);
        Rweb_view_set_message_callback(web_view_, [](Rid, const char* message, void* user) {
            static_cast<App*>(user)->web_message(message ? message : "");
        }, this);
        Rweb_view_set_input_callback(web_view_, [](Rid, const REvent* event, void* user) -> int {
            return static_cast<App*>(user)->web_input(event) ? R_TRUE : R_FALSE;
        }, this);
    }
    if (!Rtimer_is_valid(web_timer_)) {
        web_timer_ = Rtimer_create(0.4, R_TRUE, [](Rid, void* user) { static_cast<App*>(user)->watch_web_files(); }, this);
    }
    // Shown already and not written since: it stays as it is, on the slide the person was on.
    std::error_code error;
    const auto written = std::filesystem::last_write_time(current_code_path_, error);
    if (web_path_ != current_code_path_) {
        web_parts_.clear();
        Rweb_view_load_file(web_view_, current_code_path_.c_str());
    } else if (written != web_written_) {
        Rweb_view_reload(web_view_);
    }
    web_path_ = current_code_path_;
    web_written_ = web_seen_ = written;
    web_changed_ = false;
}

// The page wrote this, so each thing it may ask for is checked here.
void App::web_message(const std::string& said) {
    const auto after = [&](const char* mark, std::string& rest) {
        const std::string start = mark;
        if (said.rfind(start, 0) != 0) return false;
        rest = said.substr(start.size());
        return true;
    };
    std::string rest;
    if (after("stellar-link:", rest)) {
        // Only a web address goes out, and one a second at most.
        if (rest.size() > 4096 || (rest.rfind("http://", 0) != 0 && rest.rfind("https://", 0) != 0)) return;
        const auto now = std::chrono::steady_clock::now();
        if (now - web_link_at_ < std::chrono::seconds(1)) return;
        web_link_at_ = now;
        set_status(Ropen_url(rest.c_str()) ? "Opened " + rest : "No browser answered · " + rest);
    } else if (after("stellar-full:", rest)) {
        // Only from the page the person is in.
        if (rest == "off") set_web_full(false);
        else if (rest == "on" && Rwidget_is_focused(web_view_)) set_web_full(true);
    } else if (after("stellar-note:", rest)) {
        if (rest.size() < 32768) encore_pending_.push_back([this, rest] { note_message(rest); });
    } else if (after("stellar-files:", rest)) {
        // Only looked at (when they were written), and only those of this workspace.
        web_parts_.clear();
        std::istringstream lines(rest);
        const auto root = workspace_.root();
        for (std::string line; std::getline(lines, line) && web_parts_.size() < 200;) {
            std::error_code error;
            const auto path = std::filesystem::weakly_canonical(line, error);
            if (error || path == web_path_ || std::mismatch(root.begin(), root.end(), path.begin(), path.end()).first != root.end()) continue;
            const auto written = std::filesystem::last_write_time(path, error);
            if (!error) web_parts_.emplace_back(path, written);
        }
    }
}

// The page larger or smaller, in tenths; 0 puts it back (App::zoom_editors brings the keys here).
void App::zoom_web(float amount) {
    if (!Rwidget_is_valid(web_view_)) return;
    const float value = amount == 0.0f ? 1.0f : std::clamp(std::round((Rweb_view_get_zoom(web_view_) + amount) * 10.0f) / 10.0f, 0.5f, 3.0f);
    Rweb_view_set_zoom(web_view_, value);
    set_status("Page zoom · " + std::to_string(static_cast<int>(std::lround(value * 100.0f))) + "%");
}

// What the keyboard and the wheel do to the preview itself. The rest is the page's.
bool App::web_input(const REvent* event) {
    const auto mods = event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SHIFT | R_MOD_SUPER);
    if (event->type == R_EVENT_MOUSE_WHEEL && mods == R_MOD_CTRL) return zoom_web(event->wheel_y > 0.0f ? 0.1f : -0.1f), true;
    if (event->type != R_EVENT_KEY_DOWN) return false;
    if (event->key == R_KEY_ESCAPE && annotating_) return encore_pending_.push_back([this] { set_annotating(false); }), true;
    if (event->key == R_KEY_ESCAPE && web_full_) return set_web_full(false), true;
    if (event->key == R_KEY_F11 && !mods) return set_web_full(!web_full_), true;
    if (event->key == R_KEY_F5 && !mods) return Rweb_view_reload(web_view_), true;
    return false;
}

// Only the page, over the window, and the window over the screen where the desktop allows it. The page
// itself moves: it stays on its slide.
void App::set_web_full(bool on) {
    if (on == web_full_ || !Rwidget_is_valid(web_view_)) return;
    if (on) set_annotating(false);
    web_full_ = on;
    Rwidget_add_child(id(on ? "web.full.page" : "code.web"), web_view_);
    Rweb_view_set_corner_radius(web_view_, on ? 0.0f : 14.0f);
    Rslot_set_halign(web_view_, R_HALIGN_FILL);
    Rslot_set_valign(web_view_, R_VALIGN_FILL);
    Rwidget_set_visibility(id("web.full"), on ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("web.full.hint"), on ? R_VISIBLE : R_COLLAPSED);
    Rwindow_set_fullscreen(window_, on);
    Rweb_view_run_javascript(web_view_, on ? "window.__stellarFull && __stellarFull(true)" : "window.__stellarFull && __stellarFull(false)", nullptr, nullptr);
    if (Rwidget_get_visibility(id("code.web")) == R_VISIBLE) Rwidget_focus(web_view_);
    if (Rtimer_is_valid(web_hint_timer_)) Rtimer_destroy(web_hint_timer_);
    web_hint_timer_ = R_INVALID_ID;
    if (on) web_hint_timer_ = Rtimer_create(2.5, R_FALSE, [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        app.web_hint_timer_ = R_INVALID_ID;
        Rwidget_set_visibility(app.id("web.full.hint"), R_COLLAPSED);
    }, this);
}

// While a page is previewed: what it is made of was written, by an agent or in another editor, and the
// page is read again, where it was. A file still being written is waited for.
void App::watch_web_files() {
    const auto now = std::chrono::steady_clock::now();
    if (web_left_at_ != std::chrono::steady_clock::time_point{}) {
        if (now - web_left_at_ < kWebKept) return;
        if (Rwidget_is_valid(web_view_)) Rwidget_destroy(web_view_);
        web_view_ = R_INVALID_ID;
        web_path_.clear();
        web_parts_.clear();
        Rtimer_destroy(web_timer_);
        web_timer_ = R_INVALID_ID;
        return;
    }
    if (!Rwidget_is_valid(web_view_) || active_view(id("center.tabs")) != 1) return set_web_full(false);
    bool fresh = false;
    std::error_code error;
    const auto own = std::filesystem::last_write_time(web_path_, error);
    if (!error && own != web_seen_) web_seen_ = own, fresh = true;
    for (auto& [path, written] : web_parts_) {
        const auto at = std::filesystem::last_write_time(path, error);
        if (!error && at != written) written = at, fresh = true;
    }
    if (fresh) {
        web_changed_ = true;
        return;
    }
    if (!web_changed_) return;
    web_changed_ = false;
    if (web_seen_ == web_written_) return Rweb_view_reload(web_view_);
    open_file_written();   // the editor behind has it too, and shows the page again
    if (web_seen_ != web_written_) show_web_preview();
}

void App::close_web_preview() {
    if (!Rwidget_is_valid(web_view_)) return;
    set_web_full(false);
    if (web_left_at_ == std::chrono::steady_clock::time_point{}) web_left_at_ = std::chrono::steady_clock::now();
}

} // namespace stellar
