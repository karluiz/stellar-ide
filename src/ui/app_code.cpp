// The code editor of Files beyond its text: folding (the menu, its floating button) and HTML shown as
// the page it is.
#include "app.hpp"
#include "code_outline.hpp"

#include <algorithm>
#include <cmath>
#include <raven_web.h>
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

// The page is drawn by the browser that is installed (Chromium, Chrome, Edge, Brave), hidden and with
// an empty profile of its own: none of the person's accounts are in it. A file runs only when Preview
// is asked for, or stays the choice for the next ones.
void App::show_web_preview() {
    const auto host = id("code.web");
    if (!Rwidget_is_valid(web_view_)) {
        web_view_ = Rwidget_add_child(host, Rweb_view_create());
        Rslot_set_halign(web_view_, R_HALIGN_FILL);
        Rslot_set_valign(web_view_, R_VALIGN_FILL);
        Rwidget_set_accessible_name(web_view_, "HTML preview");
        web_path_.clear();
        Rweb_view_set_event_callback(web_view_, [](Rid view, RWebEvent event, void* user) {
            auto& app = *static_cast<App*>(user);
            if (event == R_WEB_EVENT_FAILED) return app.set_status(std::string("The page could not be shown · ") + Rweb_view_get_error(view));
            // A link out of the files opens where links do; the preview stays on the file.
            if (event == R_WEB_EVENT_LOADED) Rweb_view_run_javascript(view, R"js((() => {
  if (window.__stellarLinks) return;
  window.__stellarLinks = true;
  document.addEventListener('click', (event) => {
    const link = event.target.closest && event.target.closest('a[href]');
    if (!link || event.defaultPrevented || !/^https?:$/.test(link.protocol)) return;
    event.preventDefault();
    window.raven.postMessage('stellar-link:' + link.href);
  });
})())js", nullptr, nullptr);
        }, this);
        Rweb_view_set_message_callback(web_view_, [](Rid, const char* message, void* user) {
            // The page wrote this: only a web address goes out, and one a second at most.
            auto& app = *static_cast<App*>(user);
            const std::string said = message ? message : "", mark = "stellar-link:";
            if (said.rfind(mark, 0) != 0 || said.size() > 4096) return;
            const auto url = said.substr(mark.size());
            if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) return;
            const auto now = std::chrono::steady_clock::now();
            if (now - app.web_link_at_ < std::chrono::seconds(1)) return;
            app.web_link_at_ = now;
            app.set_status(Ropen_url(url.c_str()) ? "Opened " + url : "No browser answered · " + url);
        }, this);
    }
    // Shown already and not written since: it stays as it is, on the slide the person was on.
    std::error_code error;
    const auto written = std::filesystem::last_write_time(current_code_path_, error);
    if (web_path_ != current_code_path_) Rweb_view_load_file(web_view_, current_code_path_.c_str());
    else if (written != web_written_) Rweb_view_reload(web_view_);
    web_path_ = current_code_path_;
    web_written_ = written;
}

void App::close_web_preview() {
    if (Rwidget_is_valid(web_view_)) Rwidget_destroy(web_view_);
    web_view_ = R_INVALID_ID;
    web_path_.clear();
}

} // namespace stellar
