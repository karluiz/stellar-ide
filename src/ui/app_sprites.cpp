// Nebula's sprite workshop: the Sprites place of a game's workspace. A sprite is a text file under
// assets/sprites/ (core/sprite); here it is shown at the size of its pixels, a person draws on it
// with the lock's colours, the checks say what the game will trip on, and Stellar packs the sheet
// and atlas the engine loads whenever the text changes. Its composer is the Chat's own: what is sent
// goes to the studio as /sprite, with what is open here.
#include "app.hpp"
#include "controls.hpp"

#include <algorithm>
#include <iterator>
#include <chrono>
#include <cmath>
#include <string>

namespace stellar {
namespace fs = std::filesystem;
namespace {

constexpr int kSpritesView = 8;   // in center.tabs, after the Stage
constexpr float kTile = 72.0f, kTileGap = 8.0f, kTilesLeft = 18.0f, kTilesTop = 8.0f;   // the frames strip
constexpr float kSwatch = 26.0f, kSwatchGap = 6.0f, kSwatchInset = 3.0f;   // (the inset: room for the chosen one's ring)                                     // the colours

void show(Rid widget, bool on) {
    if ((Rwidget_get_visibility(widget) == R_VISIBLE) != on) Rwidget_set_visibility(widget, on ? R_VISIBLE : R_COLLAPSED);
}

void set_text(Rid label, const std::string& text) {
    const char* shown = Rlabel_get_text(label);
    if (!shown || text != shown) Rlabel_set_text(label, text.c_str());
}

Rid text(Rid parent, const std::string& words, const char* style, float size, bool wrap = false) {
    const auto item = Rwidget_add_child(parent, Rlabel_create(words.c_str()));
    if (style) Rwidget_set_class(item, style);
    Rlabel_set_text_size(item, size);
    if (wrap) Rlabel_set_wrap(item, R_TRUE);
    Rwidget_set_hit_testable(item, R_FALSE);
    Rslot_set_valign(item, R_VALIGN_CENTER);
    return item;
}

void clear(Rid box) { while (Rwidget_get_child_count(box) > 0) Rwidget_destroy(Rwidget_get_child(box, 0)); }

std::string stamp(const fs::path& file) {
    std::error_code error;
    const auto time = fs::last_write_time(file, error);
    return error ? std::string("-") : std::to_string(static_cast<long long>(time.time_since_epoch().count()));
}

struct Colour { float r = 0, g = 0, b = 0, a = 1; };
Colour role(Rid widget, RColorRole which, float alpha = 1.0f) {
    Colour out;
    Rwidget_get_color(widget, which, &out.r, &out.g, &out.b, &out.a);
    out.a *= alpha;
    return out;
}

std::string timing_words(const SpriteState& state, const std::vector<TuningValue>& tuning) {
    std::string out = state.play == SpritePlay::Once ? "once" : state.play == SpritePlay::Holds ? "holds" : "loops";
    if (!state.from.empty()) {
        const double ms = sprite_frame_ms(state, tuning) * static_cast<double>(std::max<size_t>(1, state.frames.size()));
        out += " · " + state.from + (ms > 0 ? " " + std::to_string(static_cast<int>(std::lround(ms))) + " ms" : " (not in tuning.json)");
    } else if (state.ms > 0) out += " · " + std::to_string(static_cast<int>(std::lround(state.ms))) + " ms";
    else if (state.fps > 0) out += " · " + std::to_string(static_cast<int>(std::lround(state.fps))) + " fps";
    return out + " · " + std::to_string(state.frames.size()) + (state.frames.size() == 1 ? " frame" : " frames");
}

// One frame, its pixels `scale` wide, from (left, top): a run of one colour is one rectangle.
void draw_frame(RPainter* painter, const Sprite& sprite, const SpriteFrame& frame, float left, float top, float scale, float alpha = 1.0f) {
    for (int y = 0; y < sprite.height && y < static_cast<int>(frame.rows.size()); ++y) {
        const auto& row = frame.rows[static_cast<size_t>(y)];
        const int width = std::min(sprite.width, static_cast<int>(row.size()));
        for (int x = 0; x < width;) {
            const char letter = row[static_cast<size_t>(x)];
            int end = x + 1;
            while (end < width && row[static_cast<size_t>(end)] == letter) ++end;
            if (letter != '.') {
                const auto* colour = sprite.colour(letter);
                // (a letter with no colour shows, loud, rather than hide)
                if (colour && colour->known) Rdraw_rect(painter, left + x * scale, top + y * scale, (end - x) * scale, scale, 0, colour->r / 255.0f, colour->g / 255.0f, colour->b / 255.0f, alpha);
                else Rdraw_rect(painter, left + x * scale, top + y * scale, (end - x) * scale, scale, 0, 1.0f, 0.0f, 0.8f, 0.6f * alpha);
            }
            x = end;
        }
    }
}

} // namespace

bool App::sprites_shown() const { return active_view(id("center.tabs")) == kSpritesView; }

App::SpriteRow* App::open_sprite() {
    for (auto& row : sprites_) if (row.sprite.name == sprites_open_) return &row;
    return nullptr;
}

void App::setup_sprites() {
    Rwidget_set_color_role(id("sprites.rail"), R_COLOR_PANEL, R_COLOR_CONTROL, 0.18f);
    Rwidget_set_color_role(id("sprites.side"), R_COLOR_PANEL, R_COLOR_CONTROL, 0.18f);
    Rwidget_set_color_role(id("sprites.tools"), R_COLOR_PANEL, R_COLOR_POPUP, 0.96f);   // (it floats over the canvas)
    Rborder_set_outline_role(id("sprites.tools"), 1, R_COLOR_BORDER, 1.0f);
    // The tools past the pencil, the eraser and the dropper were letters (L, X, R, H…): each is drawn as
    // what it does now, and its letter stays small in the corner as the key it is.
    {
        static constexpr const char* kSigns[] = {"fill", "line", "rect", "select", "move", "mirror", "flip", "onion", "beside"};
        for (size_t i = 0; i < std::size(kSigns); ++i) {
            const auto sign = id((std::string("sprites.sign.") + kSigns[i]).c_str());
            Rwidget_set_user_handle(sign, reinterpret_cast<void*>(i + 1));
            Rcustom_set_paint_callback(sign, [](Rid widget, RPainter* p, float, float, void*) {
                float c[4];
                Rwidget_get_color(widget, R_COLOR_TEXT, &c[0], &c[1], &c[2], &c[3]);
                const float r = c[0], g = c[1], b = c[2], a = 0.92f, t = 1.5f;
                const auto line = [&](float x0, float y0, float x1, float y1, float alpha = 0.92f) { Rdraw_line(p, x0, y0, x1, y1, t, r, g, b, alpha); };
                const char* key = "";
                switch (reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget))) {
                case 1:   // fill: a shape with its lower part poured in
                    Rdraw_rect_outline(p, 9, 8, 14, 14, 3, t, r, g, b, a);
                    Rdraw_rect(p, 10.5f, 14, 11, 6.5f, 1.5f, r, g, b, a);
                    key = "G"; break;
                case 2:   // line: two ends and what joins them
                    line(10, 21, 22, 9);
                    Rdraw_circle(p, 10, 21, 2.2f, r, g, b, a), Rdraw_circle(p, 22, 9, 2.2f, r, g, b, a);
                    key = "L"; break;
                case 3:   // rectangle: its outline
                    Rdraw_rect_outline(p, 8, 9, 16, 12, 1, t, r, g, b, a);
                    key = "R"; break;
                case 4:   // select: a rectangle of dashes
                    for (float x = 8; x < 23; x += 6) line(x, 9, x + 3.5f, 9), line(x, 21, x + 3.5f, 21);
                    for (float y = 9; y < 20; y += 6) line(8, y, 8, y + 3.5f), line(24, y, 24, y + 3.5f);
                    key = "S"; break;
                case 5:   // move: four ways
                    line(8, 15, 24, 15), line(16, 7, 16, 23);
                    Rdraw_triangle(p, 6, 15, 10, 12, 10, 18, r, g, b, a), Rdraw_triangle(p, 26, 15, 22, 12, 22, 18, r, g, b, a);
                    Rdraw_triangle(p, 16, 5, 13, 9, 19, 9, r, g, b, a), Rdraw_triangle(p, 16, 25, 13, 21, 19, 21, r, g, b, a);
                    key = "M"; break;
                case 6:   // mirror: the same on both sides of a line
                    for (float y = 7; y < 23; y += 5) line(16, y, 16, y + 3);
                    Rdraw_triangle(p, 13, 9, 13, 21, 6, 21, r, g, b, a);
                    line(19, 9, 19, 21), line(19, 21, 26, 21), line(19, 9, 26, 21);
                    key = "X"; break;
                case 7:   // flip: left for right
                    line(8, 15, 24, 15);
                    Rdraw_triangle(p, 6, 15, 11, 11, 11, 19, r, g, b, a), Rdraw_triangle(p, 26, 15, 21, 11, 21, 19, r, g, b, a);
                    key = "H"; break;
                case 8:   // onion skin: the frame before, faint, under this one
                    Rdraw_rect_outline(p, 7, 7, 13, 13, 2, t, r, g, b, 0.42f);
                    Rdraw_rect_outline(p, 12, 11, 13, 13, 2, t, r, g, b, a);
                    key = "O"; break;
                default:  // beside: two sprites standing next to each other
                    Rdraw_rect(p, 8, 13, 7, 10, 1.5f, r, g, b, a);
                    Rdraw_rect(p, 18, 8, 7, 15, 1.5f, r, g, b, 0.55f);
                    break;
                }
                if (*key) Rdraw_text(p, R_INVALID_ID, 8, 26, 23, key, r, g, b, 0.5f);
            }, nullptr);
        }
    }
    Rcustom_set_paint_callback(id("sprites.canvas"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_sprite_canvas(widget, painter, width, height);
    }, this);
    Rcustom_set_paint_callback(id("sprites.frames"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_sprite_frames(widget, painter, width, height);
    }, this);
    Rcustom_set_paint_callback(id("sprites.palette"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_sprite_palette(widget, painter, width, height);
    }, this);
    Rwidget_set_focusable(id("sprites.canvas"), R_TRUE);
    Rwidget_set_event_callback(id("sprites.canvas"), [](Rid widget, const REvent* event, void* user) -> int {
        return static_cast<App*>(user)->sprite_canvas_event(widget, event);
    }, this);
    // A frame of the strip: a click opens it; the tile after the last one adds a frame like the open one.
    Rwidget_set_event_callback(id("sprites.frames"), [](Rid widget, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type != R_EVENT_MOUSE_DOWN || event->button != R_MOUSE_LEFT) return R_FALSE;
        auto* row = app.open_sprite();
        if (!row || row->sprite.states.empty()) return R_TRUE;
        auto& state = row->sprite.states[static_cast<size_t>(std::clamp(app.sprites_state_, 0, static_cast<int>(row->sprite.states.size()) - 1))];
        const int at = static_cast<int>(std::floor((event->local_x - kTilesLeft) / (kTile + kTileGap)));
        if (at < 0 || event->local_x - kTilesLeft - at * (kTile + kTileGap) > kTile) return R_TRUE;
        if (at < static_cast<int>(state.frames.size())) {
            app.sprites_frame_ = at;
            app.sprites_playing_ = false;
        } else if (at == static_cast<int>(state.frames.size()) && row->sprite.width > 0 && row->sprite.frame_count() < 256) {
            app.sprites_undo_.push_back(sprite_text(row->sprite));
            SpriteFrame added;
            if (state.frames.empty()) added.rows.assign(static_cast<size_t>(row->sprite.height), std::string(static_cast<size_t>(row->sprite.width), '.'));
            else added = state.frames[static_cast<size_t>(std::clamp(app.sprites_frame_, 0, static_cast<int>(state.frames.size()) - 1))], added.moment.clear();
            state.frames.push_back(added);
            app.sprites_frame_ = static_cast<int>(state.frames.size()) - 1;
            app.save_sprite(*row);
        }
        app.sprites_painted_.clear();
        Rwidget_invalidate(widget);
        Rwidget_invalidate(app.id("sprites.canvas"));
        return R_TRUE;
    }, this);
    Rwidget_set_event_callback(id("sprites.palette"), [](Rid widget, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type != R_EVENT_MOUSE_DOWN || event->button != R_MOUSE_LEFT) return R_FALSE;
        const auto* row = app.open_sprite();
        if (!row) return R_TRUE;
        const int across = std::max(1, app.sprites_across_);   // (as it was last painted)
        const int column = static_cast<int>((event->local_x - kSwatchInset) / (kSwatch + kSwatchGap)), line = static_cast<int>((event->local_y - kSwatchInset) / (kSwatch + kSwatchGap));
        const int at = line * across + column;
        if (column >= across || at < 0 || at >= static_cast<int>(row->sprite.colours.size())) return R_TRUE;
        app.sprites_letter_ = row->sprite.colours[static_cast<size_t>(at)].letter;
        if (app.sprites_tool_ != 0) app.sprites_tool_ = 0, app.sprites_painted_.clear();
        Rwidget_invalidate(widget);
        return R_TRUE;
    }, this);
}

void App::show_sprites() {
    if (!project_store_.game) return;
    set_active_view(id("center.tabs"), kSpritesView);
    refresh_navigation();
    sprites_checked_ = {};
    refresh_sprites();
}

// Reads the folder again: every sprite, its checks, and the sheet of each one whose text is newer.
void App::load_sprites() {
    const auto root = workspace_.root();
    sprites_lock_ = read_style_lock(root);
    sprites_grounds_ = sprite_grounds(root, sprites_lock_);
    sprites_tuning_.clear();
    if (const auto tuning = find_tuning(root)) sprites_tuning_ = read_tuning(*tuning);
    sprites_.clear();
    std::vector<std::string> names;
    for (const auto& file : sprite_files(root)) {
        SpriteRow row;
        row.sprite = read_sprite(file);
        resolve_sprite(row.sprite, sprites_lock_);
        names.push_back(row.sprite.name);
        sprites_.push_back(std::move(row));
    }
    const auto asked = sprite_states_asked(root, names);
    for (auto& row : sprites_) {
        const auto found = asked.find(row.sprite.name);
        row.checks = check_sprite(row.sprite, sprites_lock_, sprites_grounds_, found == asked.end() ? std::set<std::string>{} : found->second);
        // The sheet the game loads follows the text. (A file that does not read is left as it was.)
        if (row.sprite.problems.empty() && row.sprite.frame_count() > 0 && sprite_sheet_stale(row.sprite)) export_sprite(row.sprite, sprites_tuning_);
    }
    // The sprite the crew is writing opens, once: it fills in as it is written.
    if (lead_process_ && lead_process_->running() && place_written_.size() > 7 && place_written_.ends_with(".sprite") && place_written_ != sprites_followed_) {
        const auto name = place_written_.substr(0, place_written_.size() - 7);
        if (std::any_of(sprites_.begin(), sprites_.end(), [&](const auto& row) { return row.sprite.name == name; }))
            sprites_followed_ = place_written_, sprites_open_ = name, sprites_state_ = sprites_frame_ = 0, sprites_undo_.clear();
    }
    if (!open_sprite()) {
        sprites_open_ = sprites_.empty() ? std::string() : sprites_.front().sprite.name;
        sprites_state_ = sprites_frame_ = 0;
        sprites_undo_.clear();
    }
    if (const auto* row = open_sprite()) {
        sprites_state_ = std::clamp(sprites_state_, 0, std::max(0, static_cast<int>(row->sprite.states.size()) - 1));
        const int frames = row->sprite.states.empty() ? 0 : static_cast<int>(row->sprite.states[static_cast<size_t>(sprites_state_)].frames.size());
        sprites_frame_ = std::clamp(sprites_frame_, 0, std::max(0, frames - 1));
        if (!row->sprite.colour(sprites_letter_)) sprites_letter_ = row->sprite.colours.empty() ? 0 : row->sprite.colours.front().letter;
    }
    sprites_painted_.clear();
}

void App::save_sprite(SpriteRow& row) {
    try {
        write_file(row.sprite.file, sprite_text(row.sprite));
    } catch (const std::exception& error) {
        set_status(std::string("The sprite could not be saved: ") + error.what());
        return;
    }
    if (sprites_undo_.size() > 60) sprites_undo_.erase(sprites_undo_.begin());
    sprites_signature_.clear();   // (read again at once: the checks and the sheet follow)
    sprites_checked_ = {};
}

void App::refresh_sprites() {
    if (!project_store_.game) return;
    const bool shown = sprites_shown();
    const auto now = std::chrono::steady_clock::now();
    // The folder is looked at twice a second while the workshop is open, and every few seconds
    // otherwise: the crew writes sprites from the chat, and their sheets must be there for the game.
    if (now - sprites_checked_ >= (shown ? std::chrono::milliseconds(500) : std::chrono::milliseconds(3000)) && !sprites_stroke_) {
        sprites_checked_ = now;
        const auto root = workspace_.root();
        std::string signature = root.string() + "|" + stamp(style_lock_file(root));
        if (const auto tuning = find_tuning(root)) signature += "|" + stamp(*tuning);
        for (const auto& file : sprite_files(root)) signature += "|" + file.string() + stamp(file);
        if (signature != sprites_signature_) {
            sprites_signature_ = signature;
            load_sprites();
        }
    }
    if (!shown) return;
    // A state playing: the frame follows the clock, at the state's own time (an eighth of a second when it says none).
    if (sprites_playing_) {
        const auto* row = open_sprite();
        const SpriteState* state = row && !row->sprite.states.empty() ? &row->sprite.states[static_cast<size_t>(sprites_state_)] : nullptr;
        if (!state || state->frames.size() < 2) sprites_playing_ = false, sprites_painted_.clear();
        else {
            double each = sprite_frame_ms(*state, sprites_tuning_);
            if (each <= 0) each = 125;
            if (std::chrono::duration<double, std::milli>(now - sprites_played_).count() >= each) {
                sprites_played_ = now;
                const int next = sprites_frame_ + 1;
                if (next < static_cast<int>(state->frames.size())) sprites_frame_ = next;
                else if (state->play == SpritePlay::Loops) sprites_frame_ = 0;
                else sprites_playing_ = false, sprites_painted_.clear();
                Rwidget_invalidate(id("sprites.frames"));
            }
            Rwidget_invalidate(id("sprites.canvas"));
        }
    }
    fill_sprites();
    const bool busy = lead_process_ && lead_process_->running();
    const char* typed = Rtext_editor_get_text(id("sprite.prompt"));
    const bool written = typed && std::string_view(typed).find_first_not_of(" \t\r\n") != std::string_view::npos;
    paint_send("sprite", written ? (busy ? 2 : 1) : (busy ? 3 : 0), busy ? "Queue for the asset smith (Enter)" : "Send to the asset smith (Enter)", "Stop the run");
}

// The lists beside the canvas, rebuilt only when what they say changes.
void App::fill_sprites() {
    const auto* open = open_sprite();
    std::string key = sprites_open_ + "|" + std::to_string(sprites_state_) + "|" + std::to_string(sprites_tool_) + (sprites_mirror_ ? "m" : "") + (sprites_onion_ ? "o" : "") + sprites_beside_ + "|" + (sprites_playing_ ? "p" : "") + "|" + std::to_string(theme_index_) + "|" + std::to_string(sprites_undo_.size()) +
        "|" + (lead_process_ && lead_process_->running() ? "r" : "") + place_written_ + "|" + std::to_string(recent_actions_.size()) + (place_landed_recently() ? "l" : "");
    for (const auto& row : sprites_) key += "|" + row.sprite.name + std::to_string(sprite_checks_failing(row.checks));
    if (open) for (const auto& check : open->checks) key += "|" + check.words;
    if (open) for (const auto& state : open->sprite.states) key += "|" + state.name + timing_words(state, sprites_tuning_);
    if (key == sprites_painted_) return;
    sprites_painted_ = key;

    show(id("sprites.empty"), sprites_.empty());
    show(id("sprites.canvas"), !sprites_.empty());
    show(id("sprites.frames"), !sprites_.empty());
    set_text(id("sprites.count"), sprites_.empty() ? std::string() : std::to_string(sprites_.size()));
    for (const char* name : {"sprites.tools", "sprites.play", "sprites.text"}) Rwidget_set_enabled(id(name), open ? R_TRUE : R_FALSE);
    show(id("sprites.tools"), open != nullptr);
    sprites_keys_wanted_ = open != nullptr;   // (a short canvas has no room for the line: App::fit_studio)
    show(id("sprites.keys"), sprites_keys_wanted_ && !sprites_short_);
    // with nothing open there is nothing to play, read or delete; the empty page offers New and Import itself
    for (const char* name : {"sprites.play", "sprites.text", "sprites.delete"}) show(id(name), open != nullptr);
    show(id("sprites.add"), !sprites_.empty());
    // no sprite, no list: the rail would be a heading with nothing under it
    show(id("sprites.rail"), !sprites_.empty());
    show(id("sprites.rail.line"), !sprites_.empty());
    Rwidget_set_enabled(id("sprites.undo"), open && !sprites_undo_.empty() ? R_TRUE : R_FALSE);
    Rwidget_set_enabled(id("sprites.delete"), open ? R_TRUE : R_FALSE);
    controls::set_segment(id("sprites.tool.draw"), sprites_tool_ == 0);
    controls::set_segment(id("sprites.tool.erase"), sprites_tool_ == 1);
    controls::set_segment(id("sprites.tool.pick"), sprites_tool_ == 2);
    controls::set_segment(id("sprites.tool.fill"), sprites_tool_ == 3);
    controls::set_segment(id("sprites.tool.line"), sprites_tool_ == 4);
    controls::set_segment(id("sprites.tool.rect"), sprites_tool_ == 5);
    controls::set_segment(id("sprites.tool.move"), sprites_tool_ == 6);
    controls::set_segment(id("sprites.tool.select"), sprites_tool_ == 7);
    controls::set_segment(id("sprites.mirror"), sprites_mirror_);
    controls::set_segment(id("sprites.onion"), sprites_onion_);
    controls::set_segment(id("sprites.beside"), !sprites_beside_.empty());
    Rlabel_set_text(id("sprites.play.label"), sprites_playing_ ? "Pause" : "Play");
    Rimage_set_texture(id("sprites.play.icon"), icon_texture(sprites_playing_ ? "pause" : "play"));
    Rwidget_set_accessible_name(id("sprites.play"), sprites_playing_ ? "Pause" : "Play");

    // What the crew is doing here, beside the sprite.
    fill_crew_work(id("sprites.crew"), "sprite");
    // the column beside: the open sprite's states, colours and checks, or the crew at work; else nothing
    show(id("sprites.side"), open != nullptr || Rwidget_get_visibility(id("sprites.crew")) == R_VISIBLE);
    show(id("sprites.side.line"), Rwidget_get_visibility(id("sprites.side")) == R_VISIBLE);
    // The sprites of the game; the one the crew is writing says so.
    const bool crew_working = lead_process_ && lead_process_->running() && !place_run_.empty();
    const auto list = id("sprites.list");
    clear(list);
    for (size_t i = 0; i < sprites_.size(); ++i) {
        const auto& row = sprites_[i];
        const int failing = sprite_checks_failing(row.checks);
        const auto button = Rwidget_add_child(list, controls::row_button(36.0f, 8.0f, row.sprite.name == sprites_open_));
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(i + 1));
        Rwidget_set_tooltip(button, ("assets/sprites/" + row.sprite.name + ".sprite").c_str());
        const auto line = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(line, 8);
        Rwidget_set_hit_testable(line, R_FALSE);
        const auto name = text(line, row.sprite.title, nullptr, 13);
        Rslot_set_fill(name, 1.0f);
        Rlabel_set_ellipsis(name, R_TRUE);
        // Two sprites called alike are told apart by their file's name.
        if (std::count_if(sprites_.begin(), sprites_.end(), [&](const auto& other) { return other.sprite.title == row.sprite.title; }) > 1) {
            const auto file = text(line, row.sprite.name, "muted", 11);
            Rwidget_set_font(file, Rfont_get_monospace());
        }
        if (crew_working && place_written_ == row.sprite.name + ".sprite") {
            const auto drawing = text(line, "drawing", nullptr, 11);
            Rwidget_set_color_role(drawing, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
        }
        const auto count = text(line, failing ? std::to_string(failing) : std::string(), nullptr, 12);
        if (failing) Rwidget_set_color_role(count, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (at == 0 || at > app.sprites_.size()) return;
            app.sprites_open_ = app.sprites_[at - 1].sprite.name;
            app.sprites_state_ = app.sprites_frame_ = 0;
            app.sprites_playing_ = false;
            app.sprites_undo_.clear();
            const auto& colours = app.sprites_[at - 1].sprite.colours;
            app.sprites_letter_ = colours.empty() ? 0 : colours.front().letter;
            app.sprites_painted_.clear();
        }, this);
    }

    // The open one: what it is, and whether its sheet is packed.
    if (!open) {
        // with nothing open the header names the page and says what it is for (the middle says what to do)
        set_text(id("sprites.title"), "Sprites");
        set_text(id("sprites.meta"), "");
        set_text(id("sprites.sheet"), "The game's pictures, drawn as text");
    } else {
        const auto& sprite = open->sprite;
        set_text(id("sprites.title"), sprite.title);
        set_text(id("sprites.meta"), std::to_string(sprite.width) + "×" + std::to_string(sprite.height) + " · " + sprite.name + ".sprite");
        const int failing = sprite_checks_failing(open->checks);
        std::string sheet = !sprite.problems.empty() ? "The file does not read: its sheet is left as it was"
                          : sprite.frame_count() == 0 ? "No frames yet: nothing to pack"
                          : sprite_sheet_stale(sprite) ? "The sheet could not be written"
                          : "Packed as " + sprite.name + ".png and " + sprite.name + ".json · the game plays " + sprite.name + "-<state>";
        if (failing) sheet = std::to_string(failing) + (failing == 1 ? " check fails · " : " checks fail · ") + sheet;
        set_text(id("sprites.sheet"), sheet);
    }

    // Its states.
    const auto states = id("sprites.states");
    clear(states);
    set_text(id("sprites.states.count"), open && !open->sprite.states.empty() ? std::to_string(open->sprite.states.size()) : std::string());
    if (open) for (size_t i = 0; i < open->sprite.states.size(); ++i) {
        const auto& state = open->sprite.states[i];
        const auto button = Rwidget_add_child(states, controls::row_button(44.0f, 8.0f, static_cast<int>(i) == sprites_state_));
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(i + 1));
        const auto column = Rwidget_add_child(button, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(column, 1);
        Rwidget_set_hit_testable(column, R_FALSE);
        text(column, state.name, nullptr, 13);
        text(column, timing_words(state, sprites_tuning_), "muted", 11);
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            app.sprites_state_ = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender))) - 1;
            app.sprites_frame_ = 0;
            app.sprites_played_ = std::chrono::steady_clock::now();
            app.sprites_painted_.clear();
        }, this);
    }
    if (open && open->sprite.states.empty()) text(states, "No states yet", "muted", 12);

    // Its colours: as many lines of swatches as they take.
    {
        const size_t count = open ? open->sprite.colours.size() : 0;
        const int across = std::max(1, static_cast<int>((264.0f - 2.0f * kSwatchInset + kSwatchGap) / (kSwatch + kSwatchGap)));
        const int lines = std::max(1, static_cast<int>((count + static_cast<size_t>(across) - 1) / static_cast<size_t>(across)));
        Rwidget_set_size(id("sprites.palette"), -1.0f, lines * (kSwatch + kSwatchGap) + 2.0f * kSwatchInset);
    }

    // Its checks: what fails first. A failing one writes its fix into the prompt.
    const auto checks = id("sprites.checks");
    clear(checks);
    const int failing = open ? sprite_checks_failing(open->checks) : 0;
    set_text(id("sprites.checks.count"), !open ? std::string() : failing ? std::to_string(failing) + " failing" : "all pass");
    if (open) for (int pass = 0; pass < 2; ++pass) for (size_t i = 0; i < open->checks.size(); ++i) {
        const auto& check = open->checks[i];
        if (check.passes != (pass == 1)) continue;
        const auto button = Rwidget_add_child(checks, controls::row_button(-1.0f, 8.0f));
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(i + 1));
        Rwidget_set_tooltip(button, check.passes ? "It passes" : "Write its fix in the prompt");
        const auto line = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(line, 10);
        Rwidget_set_hit_testable(line, R_FALSE);
        Rslot_set_padding(line, 0, 7, 0, 7);
        check_mark(line, check.passes);
        const auto column = Rwidget_add_child(line, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(column, 1);
        Rslot_set_fill(column, 1.0f);
        text(column, check.title, nullptr, 13);
        text(column, check.words, "muted", 12, true);
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto* row = app.open_sprite();
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (!row || at == 0 || at > row->checks.size()) return;
            const auto& check = row->checks[at - 1];
            if (check.state >= 0) {
                app.sprites_state_ = check.state;
                app.sprites_frame_ = std::max(0, check.frame);
                app.sprites_playing_ = false;
                app.sprites_painted_.clear();
            }
            if (check.passes) return;
            const auto prompt = app.id("sprite.prompt");
            Rtext_editor_set_text(prompt, ("/sprite fix " + (check.id == "text" ? std::string("the file so it reads") : check.id)).c_str());
            Rwidget_focus(prompt);
        }, this);
    }
    for (const char* name : {"sprites.canvas", "sprites.frames", "sprites.palette"}) Rwidget_invalidate(id(name));
}

// ---- Painting ---------------------------------------------------------------------------------------

void App::paint_sprite_canvas(Rid widget, RPainter* painter, float width, float height) {
    const auto* row = open_sprite();
    sprites_canvas_scale_ = 0;
    if (!row || row->sprite.width < 1 || row->sprite.height < 1) return;
    const auto& sprite = row->sprite;
    const float scale = std::max(1.0f, std::floor(std::min((width - 292.0f) / sprite.width, (height - 96.0f) / sprite.height)));
    const float w = sprite.width * scale, h = sprite.height * scale;
    // (room at the left for the tools, at the right for the life-size view, under it for the frame's moment and the keys)
    const float left = std::floor((width - w) * 0.5f), top = std::floor((height - 24.0f - h) * 0.5f);
    sprites_canvas_x_ = left, sprites_canvas_y_ = top, sprites_canvas_scale_ = scale;
    const auto ink = role(widget, R_COLOR_TEXT), edge = role(widget, R_COLOR_BORDER), accent = role(widget, R_COLOR_ACCENT);

    // The paper: the lock's first ground when it names one, else a quiet checker that says "nothing here".
    if (!sprites_grounds_.empty()) {
        const auto& ground = sprites_grounds_.front();
        Rdraw_rect(painter, left, top, w, h, 0, ground.r / 255.0f, ground.g / 255.0f, ground.b / 255.0f, 1);
    } else {
        Rdraw_rect(painter, left, top, w, h, 0, ink.r, ink.g, ink.b, 0.05f);
        if (scale >= 4 && sprite.width * sprite.height <= 4096)
            for (int y = 0; y < sprite.height; ++y) for (int x = (y & 1); x < sprite.width; x += 2)
                Rdraw_rect(painter, left + x * scale, top + y * scale, scale, scale, 0, ink.r, ink.g, ink.b, 0.045f);
    }
    const SpriteFrame* frame = nullptr;
    if (!sprite.states.empty()) {
        const auto& state = sprite.states[static_cast<size_t>(std::clamp(sprites_state_, 0, static_cast<int>(sprite.states.size()) - 1))];
        if (!state.frames.empty()) frame = &state.frames[static_cast<size_t>(std::clamp(sprites_frame_, 0, static_cast<int>(state.frames.size()) - 1))];
    }
    // Onion skin: the frame before (cooler) and the frame after, faint, under this one.
    if (frame && sprites_onion_ && !sprites_playing_ && !sprite.states.empty()) {
        const auto& state = sprite.states[static_cast<size_t>(std::clamp(sprites_state_, 0, static_cast<int>(sprite.states.size()) - 1))];
        const int count = static_cast<int>(state.frames.size()), at = std::clamp(sprites_frame_, 0, std::max(0, count - 1));
        if (count > 1) {
            draw_frame(painter, sprite, state.frames[static_cast<size_t>((at + count - 1) % count)], left, top, scale, 0.28f);
            if (count > 2) draw_frame(painter, sprite, state.frames[static_cast<size_t>((at + 1) % count)], left, top, scale, 0.16f);
        }
    }
    if (frame) draw_frame(painter, sprite, *frame, left, top, scale);
    // The selection: what Select marked, and carries when dragged from inside.
    if (sprites_tool_ == 7 && sprites_sel_[0] >= 0 && !sprites_playing_ && sprites_sel_[2] < sprite.width && sprites_sel_[3] < sprite.height) {
        const float sx = left + sprites_sel_[0] * scale, sy = top + sprites_sel_[1] * scale, sw = (sprites_sel_[2] - sprites_sel_[0] + 1) * scale, sh = (sprites_sel_[3] - sprites_sel_[1] + 1) * scale;
        Rdraw_rect(painter, sx, sy, sw, sh, 0, accent.r, accent.g, accent.b, 0.12f);
        Rdraw_rect_outline(painter, sx - 1, sy - 1, sw + 2, sh + 2, 0, 1, 0, 0, 0, 0.7f);
        Rdraw_rect_outline(painter, sx, sy, sw, sh, 0, 1.5f, accent.r, accent.g, accent.b, 1);
    }
    // Mirror: the line both halves are drawn about.
    if (sprites_mirror_ && !sprites_playing_) Rdraw_rect(painter, left + w * 0.5f - 0.5f, top, 1.5f, h, 0, accent.r, accent.g, accent.b, 0.7f);
    // The pixel grid, once a pixel is big enough to want one; the lock's cells a little stronger.
    if (scale >= 8 && !sprites_playing_) {
        for (int x = 1; x < sprite.width; ++x) Rdraw_rect(painter, left + x * scale, top, 1, h, 0, ink.r, ink.g, ink.b, sprites_lock_.grid > 0 && x % sprites_lock_.grid == 0 ? 0.16f : 0.06f);
        for (int y = 1; y < sprite.height; ++y) Rdraw_rect(painter, left, top + y * scale, w, 1, 0, ink.r, ink.g, ink.b, sprites_lock_.grid > 0 && y % sprites_lock_.grid == 0 ? 0.16f : 0.06f);
    }
    Rdraw_rect_outline(painter, left - 1, top - 1, w + 2, h + 2, 0, 1, edge.r, edge.g, edge.b, edge.a);
    // The body the game collides with.
    if (sprite.has_hitbox && sprite.hit_w > 0 && sprite.hit_h > 0)
        Rdraw_rect_outline(painter, left + sprite.hit_x * scale, top + sprite.hit_y * scale, sprite.hit_w * scale, sprite.hit_h * scale, 0, 1.5f, accent.r, accent.g, accent.b, 0.85f);
    // Life size: the sprite as large as the game shows it, over each ground the lock names (a tile laid
    // three by three, to see its seams), and another sprite beside it when one is chosen.
    if (frame) {
        const float life = static_cast<float>(std::max(1, sprites_lock_.scale));
        const Sprite* beside = nullptr;
        for (const auto& other : sprites_) if (!sprites_beside_.empty() && other.sprite.name == sprites_beside_ && !other.sprite.states.empty() && !other.sprite.states.front().frames.empty()) beside = &other.sprite;
        const int repeat = sprite.tile ? 3 : 1;
        const float sw = sprite.width * life * repeat, sh = sprite.height * life * repeat;
        const float bw = beside ? beside->width * life + 8.0f : 0.0f, bh = beside ? beside->height * life : 0.0f;
        const float box_w = std::max(64.0f, sw + bw + 20.0f), box_h = std::max(sh, bh) + 20.0f;
        const size_t grounds = std::max<size_t>(1, std::min<size_t>(sprites_grounds_.size(), 4));
        // (beside the canvas when there is room at its right; else in its lower right corner, over the paper)
        float x = width - 8.0f - box_w, y = height - 34.0f - box_h;
        {
            for (size_t g = 0; g < grounds && x > 60.0f; ++g, x -= box_w + 8.0f) {
                if (sprites_grounds_.empty()) Rdraw_rect(painter, x, y, box_w, box_h, 8, ink.r, ink.g, ink.b, 0.08f);
                else Rdraw_rect(painter, x, y, box_w, box_h, 8, sprites_grounds_[g].r / 255.0f, sprites_grounds_[g].g / 255.0f, sprites_grounds_[g].b / 255.0f, 1);
                Rdraw_rect_outline(painter, x, y, box_w, box_h, 8, 1, edge.r, edge.g, edge.b, edge.a);
                const float floor_y = y + box_h - 10.0f;
                for (int ry = 0; ry < repeat; ++ry) for (int rx = 0; rx < repeat; ++rx)
                    draw_frame(painter, sprite, *frame, x + 10.0f + rx * sprite.width * life, floor_y - sh + ry * sprite.height * life, life);
                if (beside) draw_frame(painter, *beside, beside->states.front().frames.front(), x + 10.0f + sw + 8.0f, floor_y - bh, life);
                if (!sprites_grounds_.empty() && !sprites_grounds_[g].name.empty()) Rdraw_text(painter, R_INVALID_ID, 10, x + 2, y + box_h + 4, sprites_grounds_[g].name.c_str(), ink.r, ink.g, ink.b, 0.55f);
            }
            const std::string said = sprite.tile ? "Laid three by three, at the size the game shows it" : beside ? "Life size, beside " + beside->title : "Life size, over each ground";
            // (said only where it does not lie over the sprite being drawn)
            const float said_x = std::max(8.0f, std::min(x + box_w + 8.0f, width - 8.0f - static_cast<float>(said.size()) * 5.6f));
            if (said_x > left + w + 8.0f || y - 16.0f > top + h + 4.0f) Rdraw_text(painter, R_INVALID_ID, 10, said_x, y - 16.0f, said.c_str(), ink.r, ink.g, ink.b, 0.55f);
        }
    }
    if (!frame) {
        const auto muted = role(widget, R_COLOR_TEXT, 0.6f);
        Rdraw_text(painter, R_INVALID_ID, 13, left + 10, top + 10, "This state has no frames yet", muted.r, muted.g, muted.b, muted.a);
    } else if (!frame->moment.empty()) {
        const auto muted = role(widget, R_COLOR_TEXT, 0.7f);
        Rdraw_text(painter, R_INVALID_ID, 12, left, top + h + 8, frame->moment.c_str(), muted.r, muted.g, muted.b, muted.a);
    }
}

void App::paint_sprite_frames(Rid widget, RPainter* painter, float, float) {
    const auto* row = open_sprite();
    if (!row || row->sprite.states.empty() || row->sprite.width < 1) return;
    const auto& sprite = row->sprite;
    const auto& state = sprite.states[static_cast<size_t>(std::clamp(sprites_state_, 0, static_cast<int>(sprite.states.size()) - 1))];
    const auto ink = role(widget, R_COLOR_TEXT), edge = role(widget, R_COLOR_BORDER), accent = role(widget, R_COLOR_ACCENT);
    const float scale = std::max(1.0f, std::floor(std::min((kTile - 12.0f) / sprite.width, (kTile - 12.0f) / sprite.height)));
    for (size_t i = 0; i <= state.frames.size(); ++i) {
        const float left = kTilesLeft + static_cast<float>(i) * (kTile + kTileGap);
        const bool chosen = static_cast<int>(i) == sprites_frame_ && i < state.frames.size();
        Rdraw_rect(painter, left, kTilesTop, kTile, kTile, 8, ink.r, ink.g, ink.b, chosen ? 0.09f : 0.04f);
        if (chosen) Rdraw_rect_outline(painter, left, kTilesTop, kTile, kTile, 8, 1.5f, accent.r, accent.g, accent.b, 1);
        else Rdraw_rect_outline(painter, left, kTilesTop, kTile, kTile, 8, 1, edge.r, edge.g, edge.b, edge.a * 0.7f);
        if (i == state.frames.size()) {
            // (one more: a frame like the open one)
            const float cx = left + kTile * 0.5f, cy = kTilesTop + kTile * 0.5f;
            Rdraw_line(painter, cx - 7, cy, cx + 7, cy, 1.6f, ink.r, ink.g, ink.b, 0.6f);
            Rdraw_line(painter, cx, cy - 7, cx, cy + 7, 1.6f, ink.r, ink.g, ink.b, 0.6f);
            break;
        }
        const float w = sprite.width * scale, h = sprite.height * scale;
        Rdraw_push_clip_rect(painter, left + 2, kTilesTop + 2, kTile - 4, kTile - 4);
        draw_frame(painter, sprite, state.frames[i], std::floor(left + (kTile - w) * 0.5f), std::floor(kTilesTop + (kTile - h) * 0.5f), scale);
        Rdraw_pop_clip_rect(painter);
        const auto number = std::to_string(i + 1);
        Rdraw_text(painter, R_INVALID_ID, 10, left + 6, kTilesTop + 4, number.c_str(), ink.r, ink.g, ink.b, 0.55f);
    }
}

void App::paint_sprite_palette(Rid widget, RPainter* painter, float width, float) {
    const auto* row = open_sprite();
    if (!row) return;
    const auto edge = role(widget, R_COLOR_BORDER), accent = role(widget, R_COLOR_ACCENT), warning = role(widget, R_COLOR_WARNING);
    const int across = sprites_across_ = std::max(1, static_cast<int>((width - 2.0f * kSwatchInset + kSwatchGap) / (kSwatch + kSwatchGap)));
    std::string said;
    for (size_t i = 0; i < row->sprite.colours.size(); ++i) {
        const auto& colour = row->sprite.colours[i];
        const float left = kSwatchInset + static_cast<float>(static_cast<int>(i) % across) * (kSwatch + kSwatchGap), top = kSwatchInset + static_cast<float>(static_cast<int>(i) / across) * (kSwatch + kSwatchGap);
        if (colour.known) Rdraw_rect(painter, left, top, kSwatch, kSwatch, 6, colour.r / 255.0f, colour.g / 255.0f, colour.b / 255.0f, 1);
        // Off the lock (or not a colour at all): it wears the warning, as its check says.
        const bool off = sprites_lock_.known && !colour.locked;
        if (off || !colour.known) Rdraw_rect_outline(painter, left, top, kSwatch, kSwatch, 6, 1.5f, warning.r, warning.g, warning.b, 1);
        else Rdraw_rect_outline(painter, left, top, kSwatch, kSwatch, 6, 1, edge.r, edge.g, edge.b, edge.a);
        if (colour.letter == sprites_letter_) {
            Rdraw_rect_outline(painter, left - 2, top - 2, kSwatch + 4, kSwatch + 4, 8, 2, accent.r, accent.g, accent.b, 1);
            said = std::string(1, colour.letter) + " · " + (colour.name.empty() ? colour.hex : colour.name) + (off ? " · not in the lock" : "");
        }
    }
    set_text(id("sprites.colour"), said);
}

// ---- Drawing on it ----------------------------------------------------------------------------------

int App::sprite_canvas_event(Rid widget, const REvent* event) {
    auto* row = open_sprite();
    const auto frame_at = [&]() -> SpriteFrame* {
        if (!row || row->sprite.states.empty()) return nullptr;
        auto& state = row->sprite.states[static_cast<size_t>(std::clamp(sprites_state_, 0, static_cast<int>(row->sprite.states.size()) - 1))];
        return state.frames.empty() ? nullptr : &state.frames[static_cast<size_t>(std::clamp(sprites_frame_, 0, static_cast<int>(state.frames.size()) - 1))];
    };
    const auto touch = [&](float local_x, float local_y) {
        auto* frame = frame_at();
        if (!frame || sprites_canvas_scale_ <= 0) return;
        const int x = static_cast<int>(std::floor((local_x - sprites_canvas_x_) / sprites_canvas_scale_));
        const int y = static_cast<int>(std::floor((local_y - sprites_canvas_y_) / sprites_canvas_scale_));
        if (x < 0 || y < 0 || x >= row->sprite.width || y >= row->sprite.height || y >= static_cast<int>(frame->rows.size())) return;
        auto& pixel = frame->rows[static_cast<size_t>(y)][static_cast<size_t>(x)];
        if (sprites_tool_ == 2) {
            if (pixel != '.') sprites_letter_ = pixel, Rwidget_invalidate(id("sprites.palette"));
            return;
        }
        const int w = row->sprite.width, h = row->sprite.height, other = w - 1 - x;
        if (sprites_tool_ == 7) {
            // Select: a press outside the selection marks a new one; a press inside it carries its pixels.
            auto& sel = sprites_sel_;
            if (sel[2] >= w || sel[3] >= h) sel[0] = -1;   // (left from a larger sprite)
            if (sprites_from_x_ < 0) {
                sprites_from_x_ = x, sprites_from_y_ = y;
                sprites_sel_moving_ = sel[0] >= 0 && x >= sel[0] && x <= sel[2] && y >= sel[1] && y <= sel[3];
                if (sprites_sel_moving_) {
                    sprites_undo_.push_back(sprite_text(row->sprite)), sprites_stroke_changed_ = true, sprites_before_ = frame->rows;
                    std::copy(sel, sel + 4, sprites_sel_from_);
                }
            }
            if (!sprites_sel_moving_) {
                sel[0] = std::min(sprites_from_x_, x), sel[1] = std::min(sprites_from_y_, y), sel[2] = std::max(sprites_from_x_, x), sel[3] = std::max(sprites_from_y_, y);
            } else {
                const auto& from = sprites_sel_from_;
                const int dx = std::clamp(x - sprites_from_x_, -from[0], w - 1 - from[2]), dy = std::clamp(y - sprites_from_y_, -from[1], h - 1 - from[3]);
                frame->rows = sprites_before_;
                for (auto& line : frame->rows) line.resize(static_cast<size_t>(w), '.');
                frame->rows.resize(static_cast<size_t>(h), std::string(static_cast<size_t>(w), '.'));
                auto lifted = sprites_before_;
                lifted.resize(static_cast<size_t>(h), std::string(static_cast<size_t>(w), '.'));
                for (auto& line : lifted) line.resize(static_cast<size_t>(w), '.');
                for (int sy = from[1]; sy <= from[3]; ++sy) for (int sx = from[0]; sx <= from[2]; ++sx) frame->rows[static_cast<size_t>(sy)][static_cast<size_t>(sx)] = '.';
                // (what is carried covers what it lands on; its own empty pixels cover nothing)
                for (int sy = from[1]; sy <= from[3]; ++sy) for (int sx = from[0]; sx <= from[2]; ++sx)
                    if (const char c = lifted[static_cast<size_t>(sy)][static_cast<size_t>(sx)]; c != '.') frame->rows[static_cast<size_t>(sy + dy)][static_cast<size_t>(sx + dx)] = c;
                sel[0] = from[0] + dx, sel[1] = from[1] + dy, sel[2] = from[2] + dx, sel[3] = from[3] + dy;
                Rwidget_invalidate(id("sprites.frames"));
            }
            Rwidget_invalidate(widget);
            return;
        }
        if (sprites_tool_ >= 3) {
            // Fill, line, rectangle and move work from where the press began, over the frame as it was then.
            if (!sprites_letter_ && sprites_tool_ != 6) return;
            if (!sprites_stroke_changed_) sprites_undo_.push_back(sprite_text(row->sprite)), sprites_stroke_changed_ = true, sprites_before_ = frame->rows, sprites_from_x_ = x, sprites_from_y_ = y;
            frame->rows = sprites_before_;
            const int fx = sprites_from_x_, fy = sprites_from_y_;
            if (sprites_tool_ == 3) {
                sprite_fill(*frame, w, h, fx, fy, sprites_letter_);
                if (sprites_mirror_) sprite_fill(*frame, w, h, w - 1 - fx, fy, sprites_letter_);
            } else if (sprites_tool_ == 4) {
                sprite_line(*frame, w, h, fx, fy, x, y, sprites_letter_);
                if (sprites_mirror_) sprite_line(*frame, w, h, w - 1 - fx, fy, other, y, sprites_letter_);
            } else if (sprites_tool_ == 5) {
                sprite_rect(*frame, w, h, fx, fy, x, y, sprites_letter_);
                if (sprites_mirror_) sprite_rect(*frame, w, h, w - 1 - fx, fy, other, y, sprites_letter_);
            } else sprite_shift(*frame, w, h, x - fx, y - fy);
            Rwidget_invalidate(widget);
            Rwidget_invalidate(id("sprites.frames"));
            return;
        }
        const char wanted = sprites_tool_ == 1 ? '.' : sprites_letter_;
        auto* twin = sprites_mirror_ && other != x && other >= 0 && other < static_cast<int>(frame->rows[static_cast<size_t>(y)].size()) ? &frame->rows[static_cast<size_t>(y)][static_cast<size_t>(other)] : nullptr;
        if (!wanted || (pixel == wanted && (!twin || *twin == wanted))) return;
        if (!sprites_stroke_changed_) sprites_undo_.push_back(sprite_text(row->sprite)), sprites_stroke_changed_ = true;
        pixel = wanted;
        if (twin) *twin = wanted;
        Rwidget_invalidate(widget);
        Rwidget_invalidate(id("sprites.frames"));
    };
    const auto finish = [&] {
        if (!sprites_stroke_) return;
        sprites_stroke_ = false;
        if (sprites_stroke_changed_ && row) save_sprite(*row);
        sprites_stroke_changed_ = false;
    };
    switch (event->type) {
    case R_EVENT_MOUSE_DOWN:
        Rwidget_focus(widget);
        if (event->button != R_MOUSE_LEFT || !row) return R_TRUE;
        sprites_playing_ = false;
        sprites_stroke_ = sprites_tool_ != 2;
        sprites_stroke_changed_ = false;
        sprites_from_x_ = sprites_from_y_ = -1;
        touch(event->local_x, event->local_y);
        return R_TRUE;
    case R_EVENT_MOUSE_MOVE:
        if (sprites_stroke_) touch(event->local_x, event->local_y);
        return sprites_stroke_ ? R_TRUE : R_FALSE;
    case R_EVENT_MOUSE_UP:
    case R_EVENT_MOUSE_LEAVE:
        finish();
        return R_FALSE;
    case R_EVENT_KEY_DOWN: {
        if (!row) return R_FALSE;
        const bool control = (event->modifiers & (R_MOD_CTRL | R_MOD_SUPER)) != 0;
        if (control && event->key == R_KEY_Z) return undo_sprite(), R_TRUE;
        if (control) return R_FALSE;
        const int frames = row->sprite.states.empty() ? 0 : static_cast<int>(row->sprite.states[static_cast<size_t>(std::clamp(sprites_state_, 0, static_cast<int>(row->sprite.states.size()) - 1))].frames.size());
        // A selection: Escape lets it go, Delete empties it.
        if (sprites_sel_[0] >= 0 && event->key == R_KEY_ESCAPE) { sprites_sel_[0] = -1; Rwidget_invalidate(widget); return R_TRUE; }
        if (sprites_sel_[0] >= 0 && (event->key == R_KEY_DELETE || event->key == R_KEY_BACKSPACE)) {
            if (auto* frame = frame_at()) {
                sprites_undo_.push_back(sprite_text(row->sprite));
                for (int y = sprites_sel_[1]; y <= sprites_sel_[3] && y < static_cast<int>(frame->rows.size()); ++y)
                    for (int x = sprites_sel_[0]; x <= sprites_sel_[2] && x < static_cast<int>(frame->rows[static_cast<size_t>(y)].size()); ++x) frame->rows[static_cast<size_t>(y)][static_cast<size_t>(x)] = '.';
                save_sprite(*row);
            }
            sprites_painted_.clear();
            return R_TRUE;
        }
        // Shift and an arrow: the frame moves one pixel.
        if ((event->modifiers & R_MOD_SHIFT) && (event->key == R_KEY_LEFT || event->key == R_KEY_RIGHT || event->key == R_KEY_UP || event->key == R_KEY_DOWN)) {
            if (auto* frame = frame_at()) {
                sprites_undo_.push_back(sprite_text(row->sprite));
                sprite_shift(*frame, row->sprite.width, row->sprite.height, event->key == R_KEY_LEFT ? -1 : event->key == R_KEY_RIGHT ? 1 : 0, event->key == R_KEY_UP ? -1 : event->key == R_KEY_DOWN ? 1 : 0);
                save_sprite(*row);
            }
            sprites_painted_.clear();
            return R_TRUE;
        }
        if (event->key == R_KEY_B) sprites_tool_ = 0;
        else if (event->key == R_KEY_E) sprites_tool_ = 1;
        else if (event->key == R_KEY_I) sprites_tool_ = 2;
        else if (event->key == R_KEY_G) sprites_tool_ = 3;
        else if (event->key == R_KEY_L) sprites_tool_ = 4;
        else if (event->key == R_KEY_R) sprites_tool_ = 5;
        else if (event->key == R_KEY_M) sprites_tool_ = 6;
        else if (event->key == R_KEY_S) sprites_tool_ = 7;
        else if (event->key == R_KEY_X) sprites_mirror_ = !sprites_mirror_;
        else if (event->key == R_KEY_O) sprites_onion_ = !sprites_onion_;
        else if (event->key == R_KEY_H) sprites_action("sprites.flip");
        else if (event->key == R_KEY_SPACE) sprites_playing_ = !sprites_playing_, sprites_played_ = std::chrono::steady_clock::now();
        else if (event->key == R_KEY_LEFT && frames > 0) sprites_frame_ = (sprites_frame_ + frames - 1) % frames, sprites_playing_ = false;
        else if (event->key == R_KEY_RIGHT && frames > 0) sprites_frame_ = (sprites_frame_ + 1) % frames, sprites_playing_ = false;
        else return R_FALSE;
        sprites_painted_.clear();
        return R_TRUE;
    }
    default: return R_FALSE;
    }
}

// ---- Asking the studio ------------------------------------------------------------------------------

// What /sprite is told about the workshop: the sprite open, where it is, what fails, and the workspace's skill.
SpriteContext App::sprite_context() {
    SpriteContext context;
    std::error_code error;
    for (const char* place : {".stellar/skills/sprite/SKILL.md", ".agents/skills/sprite/SKILL.md", ".claude/skills/sprite/SKILL.md"})
        if (context.skill_file.empty() && fs::is_regular_file(workspace_.root() / place, error)) context.skill_file = place;
    // (only while the workshop is the place on screen: from the chat, /sprite speaks of the game's sprites)
    const auto* row = sprites_shown() ? open_sprite() : nullptr;
    if (!row) return context;
    context.sprite = row->sprite.name;
    if (!row->sprite.states.empty()) {
        context.state = row->sprite.states[static_cast<size_t>(std::clamp(sprites_state_, 0, static_cast<int>(row->sprite.states.size()) - 1))].name;
        context.frame = sprites_frame_;
    }
    for (const auto& check : row->checks) if (!check.passes) context.failing += "- " + check.title + ": " + check.words + "\n";
    return context;
}

// Enter in the workshop's composer: the words go to the studio as /sprite (another skill or command
// goes as it is written), through the chat, and the workshop stays on screen while the crew draws.
void App::sprite_send() {
    const char* typed = Rtext_editor_get_text(id("sprite.prompt"));
    std::string said = typed ? typed : "";
    const auto first = said.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return;
    said = said.substr(first);
    Rtext_editor_set_text(id("sprite.prompt"), "");
    if (said.front() != '/') said = "/sprite " + said;
    Rtext_editor_set_text(id("composer"), said.c_str());
    composer_changed();
    start_run();   // (reads sprite_context() while the workshop is still the place on screen)
    place_run_ = "sprite";
    show_sprites();
    set_status("Sent to the asset smith · new sprites show here as they are written, the conversation in Chat");
}

// The open sprite, after a confirmation: its .sprite and what it was packed into (.png and .json)
// go to the Trash, from where they can be put back; the next sprite opens.
void App::delete_sprite() {
    const auto* row = open_sprite();
    if (!row) return;
    const auto root = workspace_.root();
    const auto text = sprites_folder(root) / (row->sprite.name + ".sprite");
    std::vector<fs::path> files{text};
    for (const char* packed : {".png", ".json"}) {
        auto file = text;
        file.replace_extension(packed);
        std::error_code error;
        if (fs::exists(file, error)) files.push_back(file);
    }
    std::string named;
    for (const auto& file : files) named += (named.empty() ? "" : ", ") + file.filename().string();
    if (!confirm("Delete " + row->sprite.title + "?", named + " go to the Trash, where you can put them back. The game stops finding this sprite.", "Delete sprite", true)) return;
    try {
        for (const auto& file : files) trash_file(file);
    } catch (const std::exception& problem) {
        set_status(std::string("The sprite could not be moved to the Trash: ") + problem.what());
        return;
    }
    set_status(row->sprite.title + " is in the Trash · " + named);
    sprites_open_.clear();
    sprites_state_ = sprites_frame_ = 0;
    sprites_undo_.clear();
    sprites_signature_.clear();
    sprites_checked_ = {};
}

// The stroke before the last one back (Ctrl+Z, or Undo in the palette).
void App::undo_sprite() {
    const auto* row = open_sprite();
    if (!row || sprites_undo_.empty()) return;
    try { write_file(row->sprite.file, sprites_undo_.back()); } catch (const std::exception&) {}
    sprites_undo_.pop_back();
    sprites_signature_.clear();
    sprites_checked_ = {};
}

bool App::sprites_action(const std::string& name) {
    if (name == "nav.sprites") show_sprites();
    else if (name == "sprites.send") submit_place(7);
    else if (name == "sprites.tool.fill" || name == "sprites.tool.line" || name == "sprites.tool.rect" || name == "sprites.tool.move" || name == "sprites.tool.select") {
        sprites_tool_ = name == "sprites.tool.fill" ? 3 : name == "sprites.tool.line" ? 4 : name == "sprites.tool.rect" ? 5 : name == "sprites.tool.move" ? 6 : 7;
        sprites_painted_.clear();
    } else if (name == "sprites.mirror") sprites_mirror_ = !sprites_mirror_, sprites_painted_.clear();
    else if (name == "sprites.onion") sprites_onion_ = !sprites_onion_, sprites_painted_.clear();
    else if (name == "sprites.flip") {
        if (auto* row = open_sprite(); row && !row->sprite.states.empty()) {
            auto& state = row->sprite.states[static_cast<size_t>(std::clamp(sprites_state_, 0, static_cast<int>(row->sprite.states.size()) - 1))];
            if (!state.frames.empty()) {
                sprites_undo_.push_back(sprite_text(row->sprite));
                sprite_flip(state.frames[static_cast<size_t>(std::clamp(sprites_frame_, 0, static_cast<int>(state.frames.size()) - 1))], row->sprite.width);
                save_sprite(*row);
            }
        }
        sprites_painted_.clear();
    } else if (name == "sprites.beside") {
        // Each press takes the next of the game's other sprites; after the last, none.
        std::vector<std::string> others;
        for (const auto& other : sprites_) if (other.sprite.name != sprites_open_ && !other.sprite.states.empty()) others.push_back(other.sprite.name);
        const auto at = std::find(others.begin(), others.end(), sprites_beside_);
        sprites_beside_ = others.empty() ? std::string() : at == others.end() ? others.front() : at + 1 == others.end() ? std::string() : *(at + 1);
        set_status(sprites_beside_.empty() ? (others.empty() ? "There is no other sprite to stand beside this one yet" : "Alone again") : "Beside " + sprites_beside_ + ", at life size, on the same floor");
        sprites_painted_.clear();
    } else if (name == "sprites.tool.draw" || name == "sprites.tool.erase" || name == "sprites.tool.pick") {
        sprites_tool_ = name == "sprites.tool.draw" ? 0 : name == "sprites.tool.erase" ? 1 : 2;
        sprites_painted_.clear();
    } else if (name == "sprites.play") {
        sprites_playing_ = !sprites_playing_;
        sprites_played_ = std::chrono::steady_clock::now();
        sprites_painted_.clear();
    } else if (name == "sprites.text") {
        if (const auto* row = open_sprite()) open_code_file(row->sprite.file, 0);
    } else if (name == "sprites.skill") {
        // The skill is the workspace's to change: its copy is written the first time it is opened.
        const auto file = workspace_.root() / ".stellar" / "skills" / "sprite" / "SKILL.md";
        std::error_code error;
        try {
            if (!fs::is_regular_file(file, error)) {
                fs::create_directories(file.parent_path());
                write_file(file, sprite_skill_text());
                set_status("The sprite skill is this game's now: .stellar/skills/sprite/SKILL.md · write the studio's rules under Our style");
            }
            open_code_file(file, 0);
        } catch (const std::exception& problem) {
            set_status(std::string("The skill could not be written: ") + problem.what());
        }
    } else if (name == "sprites.undo") {
        undo_sprite();
    } else if (name == "sprites.delete") {
        encore_pending_.push_back([this] { delete_sprite(); });   // (the confirmation is not opened inside the click)
    } else if (name == "sprites.new") {
        // Named by the words in the prompt, if there are any.
        const char* typed = Rtext_editor_get_text(id("sprite.prompt"));
        std::string title = typed ? typed : "";
        if (!title.empty() && title.front() == '/') title.clear();
        if (const auto line = title.find('\n'); line != std::string::npos) title.resize(line);
        if (title.size() > 40) title.resize(40);
        if (title.find_first_not_of(" \t") == std::string::npos) title = "New sprite";
        const auto root = workspace_.root();
        const auto lock = read_style_lock(root);
        const int side = lock.grid >= 8 && lock.grid <= 64 ? lock.grid : 16;
        const auto file = sprites_folder(root) / (sprite_file_name(root, title) + ".sprite");
        try {
            fs::create_directories(file.parent_path());
            write_file(file, new_sprite_text(title, side, side, lock));
        } catch (const std::exception& problem) {
            set_status(std::string("The sprite could not be made: ") + problem.what());
            return true;
        }
        sprites_open_ = file.stem().string();
        sprites_state_ = sprites_frame_ = 0;
        sprites_undo_.clear();
        sprites_signature_.clear();
        sprites_checked_ = {};
        set_status("assets/sprites/" + file.filename().string() + " · draw on it, or say what it should be");
    } else if (name == "sprites.import") {
        RFileDialogDesc desc{};
        desc.parent = window_;
        desc.title = "A PNG to bring in as a sprite";
        const char* chosen = Rfile_dialog_open(&desc);
        if (!chosen) return true;
        const fs::path picture = chosen;
        const auto root = workspace_.root();
        try {
            const auto bytes = read_file(picture);
            int width = 0, height = 0;
            auto* pixels = Rimage_decode(bytes.data(), bytes.size(), &width, &height);
            if (!pixels) { set_status("That file is not a picture Stellar reads"); return true; }
            // A strip of square frames is cut into them; anything else comes in whole.
            const int cell = height > 0 && width > height && width % height == 0 ? height : 0;
            auto title = picture.stem().string();
            std::replace(title.begin(), title.end(), '-', ' ');
            std::replace(title.begin(), title.end(), '_', ' ');
            const auto in = import_sprite_pixels(title, pixels, width, height, cell, read_style_lock(root));
            Rpixels_free(pixels);
            if (in.text.empty()) { set_status("Too large for a sprite: a frame is at most 256 pixels a side"); return true; }
            const auto file = sprites_folder(root) / (sprite_file_name(root, title) + ".sprite");
            fs::create_directories(file.parent_path());
            write_file(file, in.text);
            sprites_open_ = file.stem().string();
            sprites_state_ = sprites_frame_ = 0;
            sprites_undo_.clear();
            sprites_signature_.clear();
            sprites_checked_ = {};
            set_status("Brought in as " + file.filename().string() + " · " + std::to_string(in.colours_before) + (in.colours_before == 1 ? " colour" : " colours") + " became " + std::to_string(in.colours_after) +
                       " · " + std::to_string(in.frames) + (in.frames == 1 ? " frame" : " frames") + " · record its source in assets/CREDITS.md");
        } catch (const std::exception& problem) {
            set_status(std::string("The picture could not be brought in: ") + problem.what());
        }
    } else return false;
    return true;
}

} // namespace stellar
