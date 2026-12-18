// Nebula's two instruments beside a game (studio.hpp has their files):
// - the feel dial: each value of the game's tuning.json as a slider, beside the running game in the
//   browser pane; a move writes the file and the game reads it again;
// - ghost runs: the playtester's tries drawn over a picture of the level, played back together as
//   ghosts, with the spots where tries end most often.
#include "app.hpp"
#include "controls.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace stellar {
namespace fs = std::filesystem;
namespace {

void show(Rid widget, bool on) {
    if ((Rwidget_get_visibility(widget) == R_VISIBLE) != on) Rwidget_set_visibility(widget, on ? R_VISIBLE : R_COLLAPSED);
}

void set_text(Rid label, const std::string& text) {
    const char* shown = Rlabel_get_text(label);
    if (!shown || text != shown) Rlabel_set_text(label, text.c_str());
}

fs::file_time_type written(const fs::path& file) {
    std::error_code error;
    const auto time = fs::last_write_time(file, error);
    return error ? fs::file_time_type{} : time;
}

std::string words_of(const std::string& name) {
    std::string out;
    for (const char c : name) out += c == '_' || c == '-' ? ' ' : c;
    if (!out.empty()) out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    return out;
}

constexpr float kGhostPause = 1.2f;   // between two replays, seconds
} // namespace

void App::setup_studio() {
    Rcustom_set_paint_callback(id("ghosts.view"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_ghosts(widget, painter, width, height);
    }, this);
    Rwidget_set_color_role(id("ghosts.frame"), R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
    Rborder_set_outline_role(id("ghosts.frame"), 1, R_COLOR_BORDER, 1.0f);
    Rwidget_set_color_role(id("feel.panel"), R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
    Rborder_set_outline_role(id("feel.panel"), 1, R_COLOR_BORDER, 1.0f);
}

// Another workspace: its own game, or none.
void App::studio_workspace_changed() {
    feel_open_ = false;
    feel_file_.clear();
    feel_time_ = {};
    feel_values_.clear();
    feel_rows_.clear();
    ghosts_ = {};
    ghosts_time_ = {};
    if (Rtexture_is_valid(ghosts_texture_)) Rtexture_destroy(ghosts_texture_);
    ghosts_texture_ = R_INVALID_ID;
    ghosts_picture_.clear();
    if (ghosts_open()) close_ghosts();
    show(id("feel.panel"), false);
}

// Once a frame; the files are looked at twice a second.
void App::pump_studio() {
    const bool game = project_store_.game;
    show(id("browse.feel.box"), game);
    show(id("header.ghosts"), game);
    if (!game) {
        if (feel_open_) feel_open_ = false, show(id("feel.panel"), false);
        return;
    }
    controls::set_segment(id("browse.feel"), feel_open_);
    if (ghosts_open() && !Raccessibility_get_reduce_motion()) Rwidget_invalidate(id("ghosts.view")), Rwindow_request_redraw(window_);
    const auto now = std::chrono::steady_clock::now();
    if (now - studio_checked_ < std::chrono::milliseconds(500)) return;
    studio_checked_ = now;
    if (feel_open_) {
        const auto file = find_tuning(workspace_.root());
        const auto path = file ? *file : fs::path();
        const auto time = file ? written(*file) : fs::file_time_type{};
        // (what the dial wrote itself does not rebuild it under the pointer)
        if (path != feel_file_ || time != feel_time_) {
            feel_file_ = path;
            feel_time_ = time;
            build_feel();
        }
    }
    if (ghosts_open()) {
        const auto time = written(ghost_runs_file(workspace_.root()));
        if (time != ghosts_time_) {
            ghosts_time_ = time;
            load_ghosts();
        }
    }
}

// ---- The feel dial ------------------------------------------------------------------------------

void App::toggle_feel() {
    feel_open_ = !feel_open_;
    show(id("feel.panel"), feel_open_);
    feel_file_.clear();
    feel_time_ = {};
    studio_checked_ = {};
    if (feel_open_) pump_studio();
}

void App::build_feel() {
    const auto rows = id("feel.rows");
    feel_values_ = feel_file_.empty() ? std::vector<TuningValue>{} : read_tuning(feel_file_);
    // The same values as before: only their numbers change, and a slider being moved keeps its place.
    bool same = feel_values_.size() == feel_rows_.size();
    for (size_t i = 0; same && i < feel_values_.size(); ++i) same = feel_values_[i].name == feel_rows_[i].name;
    if (same && !feel_rows_.empty()) {
        for (size_t i = 0; i < feel_values_.size(); ++i) {
            auto& row = feel_rows_[i];
            if (Rwidget_is_hovered(row.slider) && Rwindow_is_mouse_button_down(window_, R_MOUSE_LEFT)) continue;   // being moved
            Rslider_set_value(row.slider, static_cast<float>(feel_values_[i].value));
            set_text(row.number, tuning_words(feel_values_[i], feel_values_[i].value));
        }
        return;
    }
    while (Rwidget_get_child_count(rows) > 0) Rwidget_destroy(Rwidget_get_child(rows, 0));
    feel_rows_.clear();
    const bool none = feel_values_.empty();
    set_text(id("feel.file"), feel_file_.empty() ? "" : fs::relative(feel_file_, workspace_.root()).generic_string());
    set_text(id("feel.empty"), feel_file_.empty()
        ? "This game keeps no tuning.json yet. The feel engineer puts its numbers there (speeds, gravity, timings), and they show here as sliders you turn while you play."
        : "tuning.json holds no numbers to turn yet.");
    show(id("feel.empty"), none);
    show(id("feel.ask"), none);
    show(id("feel.scroll"), !none);
    for (const auto& value : feel_values_) {
        const auto block = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(block, 2.0f);
        Rslot_set_halign(block, R_HALIGN_FILL);
        const auto head = Rwidget_add_child(block, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(head, 8.0f);
        const auto name = Rwidget_add_child(head, Rlabel_create(words_of(value.name).c_str()));
        Rlabel_set_text_size(name, 13.0f);
        Rlabel_set_ellipsis(name, R_TRUE);
        Rslot_set_fill(name, 1.0f);
        const auto number = Rwidget_add_child(head, Rlabel_create(tuning_words(value, value.value).c_str()));
        Rwidget_set_class(number, "data");
        Rlabel_set_font(number, Rfont_get_monospace());
        Rlabel_set_text_size(number, 12.0f);
        const auto slider = Rwidget_add_child(block, Rwidget_create(R_WIDGET_SLIDER));
        Rslot_set_halign(slider, R_HALIGN_FILL);
        Rslider_set_range(slider, static_cast<float>(value.min), static_cast<float>(value.max));
        if (value.step > 0) Rslider_set_step(slider, static_cast<float>(value.step));
        Rslider_set_value(slider, static_cast<float>(value.value));
        Rwidget_set_accessible_name(slider, words_of(value.name).c_str());
        if (!value.note.empty()) {
            Rwidget_set_tooltip(slider, value.note.c_str());
            const auto note = Rwidget_add_child(block, Rlabel_create(value.note.c_str()));
            Rwidget_set_class(note, "muted");
            Rlabel_set_text_size(note, 12.0f);
            Rlabel_set_wrap(note, R_TRUE);
        }
        feel_rows_.push_back({value.name, slider, number});
        Rslider_set_changed_callback(slider, [](Rid sender, float number, void* user) {
            auto& app = *static_cast<App*>(user);
            for (size_t i = 0; i < app.feel_rows_.size() && i < app.feel_values_.size(); ++i) {
                if (app.feel_rows_[i].slider != sender) continue;
                auto& value = app.feel_values_[i];
                double exact = number;
                if (value.step > 0) exact = value.min + std::round((exact - value.min) / value.step) * value.step;   // on the step
                value.value = exact;
                set_text(app.feel_rows_[i].number, tuning_words(value, exact));
                try {
                    write_tuning(app.feel_file_, value.name, exact);
                    app.feel_time_ = written(app.feel_file_);
                    app.set_status(words_of(value.name) + " · " + tuning_words(value, exact) + " · the game reads it again");
                } catch (const std::exception& error) {
                    app.set_status(error.what());
                }
            }
        }, this);
    }
}

// ---- Ghost runs ---------------------------------------------------------------------------------

bool App::ghosts_open() const { return ghosts_grow_.to && Rwidget_get_visibility(id("ghosts.pane")) == R_VISIBLE; }

void App::open_ghosts() {
    if (ghosts_open()) return;
    if (watch_open()) close_watch();
    if (browse_open()) close_browse();
    ghosts_time_ = written(ghost_runs_file(workspace_.root()));
    load_ghosts();
    keep_chat_end();
    grow_pane(ghosts_grow_, true);
}

void App::close_ghosts() {
    if (!ghosts_open()) return;
    keep_chat_end();
    grow_pane(ghosts_grow_, false);
}

void App::load_ghosts() {
    ghosts_ = read_ghost_runs(workspace_.root());
    ghosts_since_ = std::chrono::steady_clock::now();
    if (ghosts_.picture != ghosts_picture_ || (ghosts_.picture.empty() && Rtexture_is_valid(ghosts_texture_))) {
        if (Rtexture_is_valid(ghosts_texture_)) Rtexture_destroy(ghosts_texture_);
        ghosts_texture_ = ghosts_.picture.empty() ? R_INVALID_ID : Rtexture_create_from_file(ghosts_.picture.string().c_str());
        ghosts_picture_ = ghosts_.picture;
    }
    const auto count = ghosts_.runs.size();
    const bool none = count == 0;
    set_text(id("ghosts.message"), "No ghost runs yet. /playtest has the playtester play the build many times and leave every try here, over the level.");
    show(id("ghosts.message"), none);
    std::string stats;
    if (!none) {
        const auto seconds = static_cast<long long>(std::lround(ghosts_.median_seconds));
        stats = std::to_string(count) + (count == 1 ? " try" : " tries") + " · " + std::to_string(ghosts_.won) + " won · median " +
                (seconds >= 60 ? std::to_string(seconds / 60) + " min " + std::to_string(seconds % 60) + " s" : std::to_string(seconds) + " s");
        if (!ghosts_.spots.empty()) stats += " · " + std::to_string(ghosts_.spots.size()) + (ghosts_.spots.size() == 1 ? " drop spot" : " drop spots");
    }
    set_text(id("ghosts.stats"), stats);
    std::string legend;
    if (!ghosts_.spots.empty()) {
        const auto& worst = ghosts_.spots.front();
        legend = std::to_string(worst.count) + " tries ended at the same spot (" + worst.why + ")";
    } else if (!none) legend = ghosts_.won == static_cast<int>(count) ? "Every try won" : "No spot where tries end together";
    if (!none && ghosts_.picture.empty()) legend += legend.empty() ? "No picture of the level" : " · no picture of the level";
    set_text(id("ghosts.legend"), legend);
    Rwidget_set_accessible_description(id("ghosts.view"), (stats + (legend.empty() ? "" : ". " + legend)).c_str());
    Rwidget_invalidate(id("ghosts.view"));
}

// The level fits the view; each try is a trail that grows as its ghost moves along it, all of them at
// once, at the speed they were played, then again after a pause. Tries that won are in the success
// colour, the others in the warning one; where several ended together, a red glow and their number.
void App::paint_ghosts(Rid, RPainter* painter, float width, float height) {
    if (ghosts_.runs.empty() || ghosts_.width <= 0 || ghosts_.height <= 0) return;
    const auto content = Rwindow_get_content(window_);
    const auto colour = [&](RColorRole role) {
        std::array<float, 4> out{};
        Rwidget_get_color(content, role, &out[0], &out[1], &out[2], &out[3]);
        return out;
    };
    const auto won = colour(R_COLOR_SUCCESS), lost = colour(R_COLOR_WARNING), danger = colour(R_COLOR_DANGER), text = colour(R_COLOR_TEXT), line = colour(R_COLOR_BORDER);
    const float margin = 14.0f;
    const float scale = std::min((width - margin * 2) / ghosts_.width, (height - margin * 2) / ghosts_.height);
    if (scale <= 0) return;
    const float left = (width - ghosts_.width * scale) * 0.5f, top = (height - ghosts_.height * scale) * 0.5f;
    const auto at = [&](float x, float y) { return std::pair{left + x * scale, top + y * scale}; };
    Rdraw_push_clip_rect(painter, 0, 0, width, height);
    if (Rtexture_is_valid(ghosts_texture_)) Rdraw_image_rounded(painter, ghosts_texture_, left, top, ghosts_.width * scale, ghosts_.height * scale, 6.0f, 1, 1, 1, 0.82f);
    else {
        Rdraw_rect_outline(painter, left, top, ghosts_.width * scale, ghosts_.height * scale, 6.0f, 1.0f, line[0], line[1], line[2], 0.8f);
        for (int i = 1; i < 10; ++i) {
            const float x = left + ghosts_.width * scale * static_cast<float>(i) / 10.0f;
            Rdraw_line(painter, x, top, x, top + ghosts_.height * scale, 1.0f, line[0], line[1], line[2], 0.25f);
        }
    }
    // Where the replay is: every try from its start, at the speed it was played.
    double longest = 0;
    for (const auto& run : ghosts_.runs) longest = std::max(longest, static_cast<double>(run.points.back()[0]));
    double now = longest;
    if (!Raccessibility_get_reduce_motion() && longest > 0) {
        const double since = std::chrono::duration<double>(std::chrono::steady_clock::now() - ghosts_since_).count();
        now = std::fmod(since, longest + kGhostPause);
    }
    for (const auto& run : ghosts_.runs) {
        const auto& tint = run.won() ? won : lost;
        // The whole trail, faint; the part already played, stronger.
        for (size_t i = 1; i < run.points.size(); ++i) {
            const auto [x0, y0] = at(run.points[i - 1][1], run.points[i - 1][2]);
            const auto [x1, y1] = at(run.points[i][1], run.points[i][2]);
            const bool played = run.points[i][0] <= now;
            Rdraw_line(painter, x0, y0, x1, y1, played ? 1.6f : 1.0f, tint[0], tint[1], tint[2], played ? 0.55f : 0.12f);
        }
        // The ghost, where it is now; at its end once its try is over.
        size_t i = 0;
        while (i + 1 < run.points.size() && run.points[i + 1][0] <= now) ++i;
        auto [x, y] = at(run.points[i][1], run.points[i][2]);
        if (i + 1 < run.points.size()) {
            const auto& a = run.points[i];
            const auto& b = run.points[i + 1];
            const float share = b[0] > a[0] ? static_cast<float>((now - a[0]) / (b[0] - a[0])) : 0.0f;
            std::tie(x, y) = at(a[1] + (b[1] - a[1]) * share, a[2] + (b[2] - a[2]) * share);
            Rdraw_circle(painter, x, y, 4.5f, tint[0], tint[1], tint[2], 0.9f);
            Rdraw_circle(painter, x, y, 8.0f, tint[0], tint[1], tint[2], 0.18f);
        } else if (!run.won()) {
            Rdraw_line(painter, x - 4, y - 4, x + 4, y + 4, 1.8f, danger[0], danger[1], danger[2], 0.85f);
            Rdraw_line(painter, x - 4, y + 4, x + 4, y - 4, 1.8f, danger[0], danger[1], danger[2], 0.85f);
        } else Rdraw_circle(painter, x, y, 3.5f, won[0], won[1], won[2], 0.9f);
    }
    for (const auto& spot : ghosts_.spots) {
        const auto [x, y] = at(spot.x, spot.y);
        const float radius = 10.0f + 3.0f * std::min(spot.count, 10);
        Rdraw_circle(painter, x, y, radius, danger[0], danger[1], danger[2], 0.16f);
        Rdraw_circle(painter, x, y, radius * 0.55f, danger[0], danger[1], danger[2], 0.18f);
        const auto words = std::to_string(spot.count);
        Rdraw_text(painter, Rfont_get_monospace(), 12.0f, x + radius * 0.7f, y - radius - 4.0f, words.c_str(), text[0], text[1], text[2], 0.9f);
    }
    Rdraw_pop_clip_rect(painter);
}

bool App::studio_action(const std::string& name) {
    if (name == "browse.feel") toggle_feel();
    else if (name == "feel.ask") start_with_prompt("/juice the verb, and put every number that shapes the feel in tuning.json");
    else if (name == "ghosts.open") ghosts_open() ? close_ghosts() : open_ghosts();
    else if (name == "ghosts.close") close_ghosts();
    else if (name == "ghosts.again") start_with_prompt("/playtest");
    else return false;
    return true;
}

} // namespace stellar
