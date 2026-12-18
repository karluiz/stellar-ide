// Take it to the next message: Copy, Quote and Insert float over the piece of an answer under the
// pointer (a table's cell, code in a sentence, a code block, a link), after a short pause on it and
// never while the chat scrolls or an answer is being written. Quote keeps the piece on the composer
// as a chip with where it came from (its column and row, or "code"); several stack, and they go
// before the words as quotes when the message is sent. Insert puts the value where you write. On a
// cell, Row quotes the whole row; on a header, the actions take the whole column.
#include "app.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace stellar {
namespace {

constexpr float kTakePause = 0.30f;   // seconds on a piece before the icons come

bool spaced(const std::string& text) { return text.find_first_of(" \t\n") != std::string::npos; }

std::string one_line(std::string text, size_t size) {
    for (auto& c : text) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    return text.size() <= size ? text : text.substr(0, size - 1) + "…";
}

} // namespace

void App::setup_take() {
    const auto pill = id("take.pill");
    Rwidget_set_color_role(pill, R_COLOR_PANEL, R_COLOR_POPUP, 1.0f);
    Rborder_set_outline_role(pill, 1, R_COLOR_BORDER, 1.0f);
    const auto on = [this](const char* name, int what) {
        Rwidget_set_user_handle(id(name), reinterpret_cast<void*>(static_cast<intptr_t>(what)));
        Rbutton_set_clicked_callback(id(name), [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const int what = static_cast<int>(reinterpret_cast<intptr_t>(Rwidget_get_user_handle(button)));
            app.encore_pending_.push_back([&app, what] { app.take_action(what); });
        }, this);
    };
    on("take.copy", 0);
    on("take.quote", 1);
    on("take.insert", 2);
    on("take.row", 3);
}

void App::hide_take() {
    take_.key.clear();
    take_.shown = false;
    if (Rwidget_get_visibility(id("take.pill")) == R_VISIBLE) Rwidget_set_visibility(id("take.pill"), R_COLLAPSED);
}

// Once a frame.
void App::update_take() {
    const auto pill = id("take.pill");
    if (active_view(id("center.tabs")) != 0 || answer_bodies_.empty()) return hide_take();
    float mx = 0.0f, my = 0.0f;
    Rwindow_get_mouse_position(window_, &mx, &my);
    // On the icons themselves: they stay.
    const bool on_pill = Rwidget_get_visibility(pill) == R_VISIBLE &&
        (Rwidget_is_hovered(pill) || Rwidget_is_hovered(id("take.copy")) || Rwidget_is_hovered(id("take.quote")) ||
         Rwidget_is_hovered(id("take.insert")) || Rwidget_is_hovered(id("take.row")));
    if (on_pill) return;
    // On the way from the piece to its icons (over a neighbour, a header): still the same piece.
    if (take_.shown) {
        const float left = std::min(take_.x, take_.pill_x), right = std::max(take_.x + take_.w, take_.pill_x + take_.pill_w);
        const float top = std::min(take_.y, take_.pill_y), bottom = std::max(take_.y + take_.h, take_.pill_y + take_.pill_h);
        const bool between = mx >= left && mx < right && my >= top && my < bottom &&
            (my < take_.y || my >= take_.y + take_.h || (mx >= take_.x && mx < take_.x + take_.w));
        if (between) return;
    }
    // Not while the chat scrolls: the piece would move under the icons.
    float sx = 0.0f, sy = 0.0f;
    Rscroll_box_get_offset(id("transcript.scroll"), &sx, &sy);
    const bool scrolled = std::abs(sy - take_.scroll) > 0.5f;
    take_.scroll = sy;
    if (scrolled) return hide_take();
    Rid body = R_INVALID_ID;
    for (const auto candidate : answer_bodies_) {
        if (!Rwidget_is_valid(candidate) || candidate == current_message_) continue;
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        Rwidget_get_rect(candidate, &x, &y, &w, &h);
        if (mx >= x && mx < x + w && my >= y && my < y + h) { body = candidate; break; }
    }
    RLabelPiece piece{};
    if (!Rwidget_is_valid(body) || !Rlabel_get_piece_at(body, mx, my, &piece) || !piece.text || !*piece.text) return hide_take();
    const auto key = std::to_string(body) + ":" + std::to_string(piece.kind) + ":" + std::to_string(piece.row) + ":" +
        std::to_string(piece.column) + ":" + std::to_string(static_cast<int>(piece.x)) + ":" + std::to_string(static_cast<int>(piece.y));
    const auto now = std::chrono::steady_clock::now();
    if (key != take_.key) {
        hide_take();
        take_.key = key;
        take_.since = now;
        take_.kind = piece.kind;
        take_.row = piece.row;
        take_.rows = piece.rows;
        take_.text = piece.text ? piece.text : "";
        take_.row_text = piece.row_text ? piece.row_text : "";
        take_.column_name = piece.column_name ? piece.column_name : "";
        take_.row_name = piece.row_name ? piece.row_name : "";
        take_.column_text = piece.column_text ? piece.column_text : "";
        take_.table_text = piece.table_text ? piece.table_text : "";
        take_.x = piece.x; take_.y = piece.y; take_.w = piece.width; take_.h = piece.height;
    }
    if (take_.shown) return;
    if (std::chrono::duration<float>(now - take_.since).count() < kTakePause && !Raccessibility_get_reduce_motion()) {
        Rwindow_request_redraw(window_);
        return;
    }
    // Above the piece's right end, or under it when there is no room above.
    // A cell's fourth: its row; a header's: the whole table.
    const bool cell = take_.kind == R_LABEL_PIECE_CELL;
    const bool header = cell && take_.row == 0;
    Rwidget_set_visibility(id("take.row.box"), cell ? R_VISIBLE : R_COLLAPSED);
    // A code block has Copy in its own band, always there: the bar leaves it out.
    const bool block = take_.kind == R_LABEL_PIECE_CODE_BLOCK;
    Rwidget_set_visibility(id("take.copy.box"), block ? R_COLLAPSED : R_VISIBLE);
    Rimage_set_texture(id("take.row.icon"), icon_texture(header ? "table" : "row"));
    const char* fourth = header ? "Quote the whole table" : "Quote the whole row";
    Rwidget_set_tooltip(id("take.row"), fourth);
    Rwidget_set_accessible_name(id("take.row"), fourth);
    float ox = 0.0f, oy = 0.0f, ow = 0.0f, oh = 0.0f;
    Rwidget_get_rect(id("transcript.overlay"), &ox, &oy, &ow, &oh);
    const float width = cell ? 132.0f : block ? 72.0f : 102.0f, height = 36.0f;
    float left = take_.x + take_.w - width - ox;
    float top = take_.y - height - 4.0f - oy;
    if (top < 4.0f) top = take_.y + take_.h + 4.0f - oy;
    left = std::clamp(left, 4.0f, std::max(4.0f, ow - width - 4.0f));
    Rslot_set_padding(pill, std::round(left), std::round(top), 0.0f, 0.0f);
    take_.pill_x = ox + left;
    take_.pill_y = oy + top;
    take_.pill_w = width;
    take_.pill_h = height;
    Rimage_set_texture(id("take.copy.icon"), icon_texture("copy"));
    Rwidget_set_visibility(pill, R_VISIBLE);
    take_.shown = true;
}

void App::take_action(int what) {
    if (take_.key.empty()) return;
    const bool header = take_.kind == R_LABEL_PIECE_CELL && take_.row == 0;
    std::string value = what == 3 ? (header ? take_.table_text : take_.row_text) : header ? take_.column_text : take_.text;
    std::string source;
    switch (take_.kind) {
    case R_LABEL_PIECE_CELL:
        if (header && what == 3) source = "table · " + std::to_string(std::max(0, take_.rows - 1)) + (take_.rows == 2 ? " row" : " rows");
        else if (header) source = "column " + take_.column_name;
        else if (what == 3) source = "row · " + take_.row_name;
        else source = take_.column_name + (take_.row_name.empty() || take_.row_name == take_.text ? std::string() : " · " + take_.row_name);
        break;
    case R_LABEL_PIECE_CODE: source = "code"; break;
    case R_LABEL_PIECE_CODE_BLOCK: source = "code block"; break;
    case R_LABEL_PIECE_LINK: source = take_.row_text.empty() ? std::string("link") : take_.row_text; break;
    default: break;
    }
    if (value.empty()) return;
    if (what == 0) {
        Rclipboard_set_text(value.c_str());
        Rimage_set_texture(id("take.copy.icon"), icon_texture("check"));
        set_status("Copied · " + one_line(value, 60));
        return;
    }
    if (what == 2) {
        // A value with no space goes in as code, so it stays one piece in the sentence.
        const bool code = take_.kind != R_LABEL_PIECE_LINK && !spaced(value) && value.find('`') == std::string::npos;
        // (a space before it when it would touch a word, and one after so the sentence goes on)
        int line = 0, column = 0;
        Rtext_editor_get_cursor(id("composer"), &line, &column);
        const char* text = Rtext_editor_get_line(id("composer"), line);
        const bool touches = text && column > 0 && column <= static_cast<int>(std::strlen(text)) && !std::isspace(static_cast<unsigned char>(text[column - 1]));
        Rtext_editor_insert_text(id("composer"), ((touches ? " " : "") + (code ? "`" + value + "`" : value) + " ").c_str());
        Rwidget_focus(id("composer"));
        composer_changed();
        hide_take();
        return;
    }
    // Quote and Row: a chip on the composer.
    if (taken_pieces_.size() >= 8) taken_pieces_.erase(taken_pieces_.begin());
    // A table's chip says its columns; the agent gets the table itself.
    std::string shown;
    if (header && what == 3) {
        shown = take_.table_text.substr(0, take_.table_text.find('\n'));
        std::string names;
        size_t at = 0;
        while ((at = shown.find('|', at)) != std::string::npos) {
            const auto next = shown.find('|', at + 1);
            if (next == std::string::npos) break;
            auto cell = shown.substr(at + 1, next - at - 1);
            cell.erase(0, cell.find_first_not_of(' '));
            cell.erase(cell.find_last_not_of(' ') + 1);
            if (!cell.empty()) names += (names.empty() ? "" : " · ") + cell;
            at = next;
        }
        shown = names;
    }
    taken_pieces_.push_back({value, source, shown});
    refresh_taken_pieces();
    set_status("On the composer · it goes with your next message");
    hide_take();
}

void App::refresh_taken_pieces() {
    const auto bar = id("composer.pieces");
    Rwidget_clear_children(bar);
    taken_piece_buttons_.clear();
    for (size_t i = 0; i < taken_pieces_.size(); ++i) {
        const auto& piece = taken_pieces_[i];
        const auto chip = Rwidget_add_child(bar, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_color_role(chip, R_COLOR_PANEL, R_COLOR_CONTROL, 0.45f);
        Rborder_set_outline_role(chip, 1, R_COLOR_BORDER, 1.0f);
        Rborder_set_corner_radius(chip, 8, 8, 8, 8);
        Rborder_set_padding(chip, 8, 0, 3, 0);
        Rwidget_set_size(chip, -1.0f, 26.0f);
        Rwidget_set_tooltip(chip, (piece.source + "\n" + one_line(piece.text, 600)).c_str());
        if (!Raccessibility_get_reduce_motion()) Rwidget_play_transition(chip, R_TRANSITION_POP, 0.0f);
        const auto row = Rwidget_add_child(chip, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 6);
        const auto mark = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(mark, 12.0f, 12.0f);
        Rimage_set_tint_text(mark, R_TRUE);
        Rwidget_set_opacity(mark, 0.7f);
        Rwidget_set_accessible_hidden(mark, R_TRUE);
        Rslot_set_valign(mark, R_VALIGN_CENTER);
        Rimage_set_texture(mark, icon_texture("quote"));
        const auto& words = piece.shown.empty() ? piece.text : piece.shown;
        const auto value = Rwidget_add_child(row, Rlabel_create(one_line(words, 44).c_str()));
        Rlabel_set_text_size(value, 12);
        if (!spaced(words)) Rlabel_set_font(value, Rfont_get_monospace());
        Rslot_set_valign(value, R_VALIGN_CENTER);
        const auto from = Rwidget_add_child(row, Rlabel_create(one_line(piece.source, 32).c_str()));
        Rwidget_set_class(from, "muted");
        Rlabel_set_text_size(from, 12);
        Rslot_set_valign(from, R_VALIGN_CENTER);
        // (the X beside its button in an overlay, as the quote chip's: a button draws no image inside it)
        const auto holder = Rwidget_add_child(row, Rwidget_create(R_WIDGET_OVERLAY));
        Rwidget_set_size(holder, 20.0f, 20.0f);
        Rslot_set_valign(holder, R_VALIGN_CENTER);
        const auto clear = Rwidget_add_child(holder, Rwidget_create(R_WIDGET_BUTTON));
        Rbutton_set_style(clear, R_BUTTON_FLAT);
        Rwidget_set_size(clear, 20.0f, 20.0f);
        Rwidget_set_metric(clear, R_METRIC_CORNER_RADIUS, 6.0f);
        Rwidget_set_tooltip(clear, "Leave it out");
        Rwidget_set_accessible_name(clear, "Remove this piece");
        const auto x = Rwidget_add_child(holder, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(x, 10.0f, 10.0f);
        Rimage_set_tint_text(x, R_TRUE);
        Rwidget_set_opacity(x, 0.7f);
        Rwidget_set_hit_testable(x, R_FALSE);
        Rwidget_set_accessible_hidden(x, R_TRUE);
        Rslot_set_halign(x, R_HALIGN_CENTER);
        Rslot_set_valign(x, R_VALIGN_CENTER);
        Rimage_set_texture(x, icon_texture("close"));
        taken_piece_buttons_[clear] = i;
        Rbutton_set_clicked_callback(clear, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto found = app.taken_piece_buttons_.find(button);
            if (found == app.taken_piece_buttons_.end()) return;
            const auto index = found->second;
            app.encore_pending_.push_back([&app, index] {
                if (index < app.taken_pieces_.size()) app.taken_pieces_.erase(app.taken_pieces_.begin() + static_cast<long>(index));
                app.refresh_taken_pieces();
            });
        }, this);
    }
    Rwidget_set_visibility(bar, taken_pieces_.empty() ? R_COLLAPSED : R_VISIBLE);
}

// What the pieces say to the agent, before the words: each a quote of its own answer, with its source.
std::string App::taken_pieces_block() {
    if (taken_pieces_.empty()) return {};
    std::string block = "From your earlier answer:\n";
    for (const auto& piece : taken_pieces_) {
        bool first = true;
        std::string line;
        std::istringstream lines(piece.text);
        while (std::getline(lines, line)) {
            // (a table goes as itself, its source on a line of its own, so it stays a table)
            if (first && piece.source.rfind("table", 0) == 0) block += "> " + piece.source + ":\n";
            else if (first && !piece.source.empty()) { block += "> " + piece.source + ": " + line + "\n"; first = false; continue; }
            block += "> " + line + "\n";
            first = false;
        }
        block += "\n";
    }
    taken_pieces_.clear();
    refresh_taken_pieces();
    return block;
}

} // namespace stellar
