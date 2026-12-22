// Nebula's two instruments beside a game (studio.hpp has their files):
// - the feel dial: each value of the game's tuning.json as a slider, beside the running game in the
//   browser pane; a move writes the file and the game reads it again;
// - ghost runs: the playtester's tries drawn over a picture of the level, played back together as
//   ghosts, with the spots where tries end most often.
#include "app.hpp"

#include <sstream>
#include "controls.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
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

// "feel.squash_s" is squash_s, under Feel.
std::string leaf_of(const std::string& name) { const auto dot = name.rfind('.'); return dot == std::string::npos ? name : name.substr(dot + 1); }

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
    look_signature_.clear();
    balance_signature_.clear();
    balance_sims_.clear();
    if (ghosts_open()) close_ghosts();
    show(id("feel.panel"), false);
    direction_workspace_changed();
}

// Once a frame; the files are looked at twice a second.
void App::pump_studio() {
    const bool game = project_store_.game;
    leave_stage_docks();
    show(id("browse.feel.box"), game);
    show(id("header.ghosts"), game);
    if (!game) {
        if (feel_open_) feel_open_ = false, show(id("feel.panel"), false);
        return;
    }
    controls::set_segment(id("browse.feel"), feel_open_);
    // The Stage's round button, as every composer's: the accent to send or queue, Stop with a run and nothing written.
    {
        const bool busy = lead_process_ && lead_process_->running();
        const char* typed = Rtext_editor_get_text(id("stage.prompt"));
        const bool written = typed && std::string_view(typed).find_first_not_of(" \t\r\n") != std::string_view::npos;
        paint_send("stage", written ? (busy ? 2 : 1) : (busy ? 3 : 0), busy ? "Queue for the studio (Enter)" : "Send to the studio (Enter)", "Stop the run");
    }
    if (ghosts_open() && studio_tab_ == 0 && !ghosts_paused_ && !Raccessibility_get_reduce_motion()) Rwidget_invalidate(id("ghosts.view")), Rwindow_request_redraw(window_);
    // While a run works the pane's action stops it; once it ends, it is the tab's own again.
    if (ghosts_open() && pane_run_working() != ghosts_stopping_) {
        ghosts_stopping_ = pane_run_working();
        if (ghosts_stopping_) set_studio_action("stop", "Stop the run");
        else set_studio_tab(studio_tab_);
    }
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
        refresh_studio_tab(false);
    }
}

// ---- The feel dial ------------------------------------------------------------------------------

// A widget of the studio moves between its home beside the chat and the Stage. Its slot is said
// again each time, since a slot belongs to the place a widget stands in.
void App::dock_on_stage(Docked& dock, Rid widget, bool on_stage) {
    if (!Rwidget_is_valid(dock.home)) {
        dock.home = Rwidget_get_parent(widget);
        for (int i = 0; i < Rwidget_get_child_count(dock.home); ++i) if (Rwidget_get_child(dock.home, i) == widget) dock.index = i;
    }
    if (dock.on_stage == on_stage) return;
    const bool studio = &dock == &studio_dock_;
    const auto to = on_stage ? id(studio ? "stage.row" : "stage.play") : dock.home;
    Rwidget_remove_child(Rwidget_get_parent(widget), widget);
    Rwidget_insert_child(to, widget, on_stage ? 1 : dock.index);
    dock.on_stage = on_stage;
    Rslot_set_valign(widget, R_VALIGN_FILL);
    if (studio) {
        // On the Stage the game keeps the larger half; beside the chat the pane does.
        ghosts_grow_.fill = on_stage ? 0.85f : 1.2f;
        Rslot_set_fill(widget, ghosts_grow_.fill);
        Rslot_set_padding(widget, 0, 12, 12, 12);
    } else {
        Rslot_set_padding(widget, 0, on_stage ? 20.0f : 0.0f, on_stage ? 22.0f : 0.0f, on_stage ? 20.0f : 0.0f);
    }
}

// What stands on the Stage leaves with it: another place, or a workspace that is no game.
void App::leave_stage_docks() {
    const bool here = project_store_.game && stage_shown();
    const auto pane = id("ghosts.pane");
    const bool docked = studio_dock_.on_stage && Rwidget_get_visibility(pane) == R_VISIBLE;
    if (docked && !here) {
        show(pane, false);
        ghosts_grow_.to = false;
        ghosts_grow_.value = 0.0f;
        Rwidget_set_opacity(pane, 1.0f);
    }
    // While the studio pane stands on the Stage, the side column steps aside: the pane has the four tabs itself.
    const bool aside = docked && here;
    show(id("stage.side"), !aside);
    show(id("stage.side.line"), !aside);
    if (feel_open_ && feel_dock_.on_stage && !here) {
        feel_open_ = false;
        show(id("feel.panel"), false);
    }
}

// A request the studio pane or the feel dial makes: sent from where the person is, and the Stage stays.
bool App::studio_ask(const std::string& prompt, const std::string& label, const std::string& key) {
    const auto root = workspace_.root().string();
    if (run_working()) {
        // A run is at work: the job waits its turn, and says so where it was pressed and over the composer.
        if (!key.empty() && (key == studio_job_now_ || studio_job_waits(key))) return false;
        std::string named = label.empty() ? job_label(prompt) : label;
        studio_jobs_.push_back({named, prompt, key, root});
        const auto waiting = studio_jobs_here();
        set_status("Queued · " + named + " starts when the work in hand is done" + (waiting > 1 ? " (" + std::to_string(waiting) + " waiting)" : ""));
        studio_jobs_changed();
        return false;
    }
    studio_job_now_ = key;
    if (!(project_store_.game && stage_shown())) {
        start_with_prompt(prompt);
        studio_jobs_changed();
        return true;
    }
    Rtext_editor_set_text(id("composer"), prompt.c_str());
    composer_changed();
    start_run();
    place_run_ = "stage";
    show_stage();
    studio_jobs_changed();
    return true;
}

// A job with no name of its own is called by the start of what was asked.
std::string App::job_label(const std::string& prompt) {
    auto line = prompt.substr(0, prompt.find('\n'));
    if (line.size() > 44) line = line.substr(0, line.find_last_of(' ', 42)) + "…";
    return line;
}

size_t App::studio_jobs_here() const {
    const auto root = workspace_.root().string();
    return static_cast<size_t>(std::count_if(studio_jobs_.begin(), studio_jobs_.end(), [&](const StudioJob& job) { return job.root == root; }));
}

bool App::studio_job_waits(const std::string& key) const {
    return std::any_of(studio_jobs_.begin(), studio_jobs_.end(), [&](const StudioJob& job) { return job.key == key; });
}

// The buttons that hand work over say where their job is: they are made again when the line changes.
void App::studio_jobs_changed() {
    encore_pending_.push_back([this] { build_playtest_verdict(); if (project_store_.game) fill_milestone(); update_queue(); });
}

// Each frame: when the run in hand has landed, the next job of the game on screen starts. A failed
// run holds the line (its strip says so), and a follow-up written in Chat goes first.
void App::pump_studio_jobs() {
    const bool working = run_working();
    if (studio_job_working_ && !working) {
        if (!studio_job_now_.empty() && !last_run_failed_) studio_jobs_done_.insert(studio_job_now_);
        studio_job_now_.clear();
        studio_job_ended_ = std::chrono::steady_clock::now();
        studio_jobs_changed();
    }
    studio_job_working_ = working;
    if (working || studio_jobs_.empty() || !queued_prompt_.empty() || last_run_failed_) return;
    if (std::chrono::steady_clock::now() - studio_job_ended_ < std::chrono::milliseconds(900)) return;
    const auto root = workspace_.root().string();
    const auto next = std::find_if(studio_jobs_.begin(), studio_jobs_.end(), [&](const StudioJob& job) { return job.root == root; });
    if (next == studio_jobs_.end()) return;
    const auto job = *next;
    studio_jobs_.erase(next);
    set_status("Starting · " + job.label);
    if (studio_ask(job.prompt, job.label, job.key) && job.key.rfind("fix:", 0) == 0) place_run_ = "pane";   // (the pane's own run: its foot stops it)
}

void App::toggle_feel() {
    const bool here = project_store_.game && stage_shown();
    if (feel_open_ && feel_dock_.on_stage != here) feel_open_ = false;   // (open in the other place: it comes here)
    feel_open_ = !feel_open_;
    if (feel_open_) dock_on_stage(feel_dock_, id("feel.panel"), here);
    show(id("feel.panel"), feel_open_);
    feel_file_.clear();
    feel_time_ = {};
    studio_checked_ = {};
    if (feel_open_) pump_studio();
}

void App::build_feel() {
    const auto rows = id("feel.rows");
    feel_values_ = feel_file_.empty() ? std::vector<TuningValue>{} : read_tuning(feel_file_);
    // A number the game never reads is no slider: turning it would do nothing.
    feel_unused_ = feel_file_.empty() ? std::vector<std::string>{} : unused_tuning(workspace_.root(), feel_values_);
    std::erase_if(feel_values_, [&](const auto& value) { return std::find(feel_unused_.begin(), feel_unused_.end(), value.name) != feel_unused_.end(); });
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
    std::string section;
    for (const auto& value : feel_values_) {
        // (the numbers of a section stand under its name)
        const auto dot = value.name.find('.');
        if (const auto now = dot == std::string::npos ? std::string() : value.name.substr(0, dot); now != section) {
            section = now;
            const auto title = Rwidget_add_child(rows, Rlabel_create(words_of(section).c_str()));
            Rwidget_set_class(title, "section");
            Rlabel_set_text_size(title, 12.0f);
            Rslot_set_padding(title, 0, 10, 0, 0);
        }
        const auto block = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(block, 2.0f);
        Rslot_set_halign(block, R_HALIGN_FILL);
        const auto head = Rwidget_add_child(block, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(head, 8.0f);
        const auto name = Rwidget_add_child(head, Rlabel_create(words_of(leaf_of(value.name)).c_str()));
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
        Rwidget_set_accessible_name(slider, words_of(leaf_of(value.name)).c_str());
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
                    mark_feel_touched(app.workspace_.root());   // (the "It feels good" gate asks that the dial was turned)
                    app.feel_time_ = written(app.feel_file_);
                    app.set_status(words_of(leaf_of(value.name)) + " · " + tuning_words(value, exact) + " · the game reads it again");
                } catch (const std::exception& error) {
                    app.set_status(error.what());
                }
            }
        }, this);
    }
    if (!feel_unused_.empty()) {
        std::string names;
        for (const auto& name : feel_unused_) names += (names.empty() ? "" : ", ") + words_of(leaf_of(name));
        const auto said = Rwidget_add_child(rows, Rlabel_create(("Left out, since the game does not read " + std::string(feel_unused_.size() == 1 ? "it" : "them") + ": " + names).c_str()));
        Rwidget_set_class(said, "muted");
        Rlabel_set_text_size(said, 12.0f);
        Rlabel_set_wrap(said, R_TRUE);
        Rslot_set_padding(said, 0, 8, 0, 0);
    }
}

// ---- Ghost runs ---------------------------------------------------------------------------------

bool App::ghosts_open() const { return ghosts_grow_.to && Rwidget_get_visibility(id("ghosts.pane")) == R_VISIBLE; }

void App::open_ghosts() {
    const bool here = project_store_.game && stage_shown();
    if (ghosts_open() && studio_dock_.on_stage == here) return;
    const auto pane = id("ghosts.pane");
    if (Rwidget_get_visibility(pane) == R_VISIBLE) {   // (open in the other place: it comes here)
        show(pane, false);
        ghosts_grow_.to = false;
        ghosts_grow_.value = 0.0f;
    }
    dock_on_stage(studio_dock_, pane, here);
    if (!here) {
        if (watch_open()) close_watch();
        if (browse_open()) close_browse();
    }
    ghosts_time_ = written(ghost_runs_file(workspace_.root()));
    load_ghosts();
    set_studio_tab(studio_tab_);
    keep_chat_end();
    grow_pane(ghosts_grow_, true);
}

void App::close_ghosts() {
    if (!ghosts_open()) return;
    keep_chat_end();
    grow_pane(ghosts_grow_, false);
}

void App::load_ghosts() {
    // Each playtest the playtester leaves is kept, and this one is read against the one before.
    std::vector<Playtest> history;
    try { history = keep_playtest(workspace_.root()); } catch (const std::exception&) {}
    ghosts_ = read_ghost_runs(workspace_.root());
    {
        GhostRuns before;
        const bool compared = history.size() >= 2;
        if (compared) before = read_ghost_runs(workspace_.root(), history[history.size() - 2].file);
        playtest_verdict_ = playtest_verdict(ghosts_, compared ? &before : nullptr, history.empty() ? 1 : history.back().number,
                                             history.empty() ? std::string() : history.back().when, compared ? history[history.size() - 2].number : 0);
    }
    // The person's own plays on the Stage are drawn among the playtester's, as theirs (the verdict
    // above is the playtester's alone: a person who knows the game plays it better than a new player).
    {
        const auto own = read_ghost_runs(workspace_.root(), own_runs_file(workspace_.root()));
        for (auto run : own.runs) if (run.points.size() >= 2) run.strategy = "you", ghosts_.runs.push_back(std::move(run));
    }
    ghosts_since_ = std::chrono::steady_clock::now();
    if (ghosts_.picture != ghosts_picture_ || (ghosts_.picture.empty() && Rtexture_is_valid(ghosts_texture_))) {
        if (Rtexture_is_valid(ghosts_texture_)) Rtexture_destroy(ghosts_texture_);
        ghosts_texture_ = ghosts_.picture.empty() ? R_INVALID_ID : Rtexture_create_from_file(ghosts_.picture.string().c_str());
        ghosts_picture_ = ghosts_.picture;
    }
    const auto count = ghosts_.runs.size();
    const bool none = count == 0;
    Rwidget_set_accessible_description(id("ghosts.view"), (std::to_string(count) + " tries").c_str());
    set_text(id("ghosts.message"), "No playtest yet. Playtest has the playtester play the game many times, and shows here where players get stuck and what to fix.");
    show(id("ghosts.message"), none);
    std::string stats;
    if (!none) {
        const auto seconds = static_cast<long long>(std::lround(ghosts_.median_seconds));
        stats = std::to_string(count) + (count == 1 ? " play · " : " plays · ") + std::to_string(ghosts_.won) + " reached the end · half took under " +
                (seconds >= 60 ? std::to_string(seconds / 60) + " min " + std::to_string(seconds % 60) + " s" : std::to_string(seconds) + " s");
    }
    if (studio_tab_ != 0) return Rwidget_invalidate(id("ghosts.view"));   // (the other tabs say their own)
    set_text(id("ghosts.stats"), stats);
    build_playtest_verdict();
    // (the foot says what the map shows)
    std::string legend = none ? std::string() : ghosts_all_ ? "Every play: green reached the end, amber did not" : "Numbered: where players got stuck";
    if (!none && ghosts_.picture.empty()) legend += " · no picture of the level";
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
        const double since = ghosts_paused_ ? ghosts_paused_at_ : std::chrono::duration<double>(std::chrono::steady_clock::now() - ghosts_since_).count();
        now = std::fmod(since, longest + kGhostPause);
    }
    for (const auto& run : ghosts_.runs) {
        const bool yours = run.strategy == "you";
        if (!ghosts_all_ && !yours) continue;   // (by default only where players got stuck, and your own plays; Show every play draws them all)
        const auto& tint = run.won() ? won : lost;
        // The whole trail, faint; the part already played, stronger.
        for (size_t i = 1; i < run.points.size(); ++i) {
            const auto [x0, y0] = at(run.points[i - 1][1], run.points[i - 1][2]);
            const auto [x1, y1] = at(run.points[i][1], run.points[i][2]);
            const bool played = run.points[i][0] <= now;
            Rdraw_line(painter, x0, y0, x1, y1, yours ? 2.4f : played ? 1.6f : 1.0f, tint[0], tint[1], tint[2], yours ? 0.9f : played ? 0.55f : 0.12f);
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
    // The problems of the verdict, numbered as it numbers them: a glow as large as how many got stuck, and a badge.
    const auto accent_text = colour(R_COLOR_ACCENT_TEXT);
    for (size_t n = 0; n < playtest_verdict_.problems.size(); ++n) {
        const auto& spot = playtest_verdict_.problems[n].spot;
        const auto [x, y] = at(spot.x, spot.y);
        const float radius = 12.0f + 3.0f * std::min(spot.count, 10);
        Rdraw_circle(painter, x, y, radius, danger[0], danger[1], danger[2], 0.16f);
        Rdraw_circle(painter, x, y, radius * 0.55f, danger[0], danger[1], danger[2], 0.22f);
        Rdraw_circle(painter, x, y, 11.0f, danger[0], danger[1], danger[2], 0.95f);
        const auto words = std::to_string(n + 1);
        float w = 0, h = 0;
        Rfont_measure_text(Rfont_get_default(), 13.0f, words.c_str(), &w, &h);
        Rdraw_text(painter, Rfont_get_default(), 13.0f, x - w * 0.5f, y - h * 0.5f, words.c_str(), accent_text[0], accent_text[1], accent_text[2], 1.0f);
    }
    (void)text;
    Rdraw_pop_clip_rect(painter);
}

bool App::studio_action(const std::string& name) {
    if (name == "browse.feel" || name == "stage.feel") toggle_feel();
    else if (name == "feel.ask") studio_ask("/juice the verb, and put every number that shapes the feel in tuning.json", "Make it feel better", "feel");
    else if (name == "ghosts.open") ghosts_open() ? close_ghosts() : open_ghosts();
    else if (name == "ghosts.close") close_ghosts();
    else if (name == "studio.side") studio_side_open_ = !studio_side_open_;   // (a narrow window: the column beside, in the list's place)
    else if (name == "studio.guide.toggle") {
        studio_guide_ = !studio_guide_;
        build_studio_guide();
        save_profile();
    }
    else if (name == "ghosts.all") {
        ghosts_all_ = !ghosts_all_;
        set_text(Rwidget_get_child(Rwidget_get_child(id("ghosts.all"), 0), 1), ghosts_all_ ? "Only where players get stuck" : "Show every play");
        Rwidget_set_accessible_name(id("ghosts.all"), ghosts_all_ ? "Only where players get stuck" : "Show every play");
        load_ghosts();
    }
    else if (name == "ghosts.pause") {
        // The replay holds where it is, and goes on from there.
        const auto now = std::chrono::steady_clock::now();
        if (ghosts_paused_) ghosts_since_ = now - std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(ghosts_paused_at_));
        else ghosts_paused_at_ = std::chrono::duration<double>(now - ghosts_since_).count();
        ghosts_paused_ = !ghosts_paused_;
        Rimage_set_texture(id("ghosts.pause.icon"), icon_texture(ghosts_paused_ ? "play" : "pause"));
        Rwidget_set_tooltip(id("ghosts.pause"), ghosts_paused_ ? "Play the tries again" : "Hold the replay where it is");
        Rwidget_set_accessible_name(id("ghosts.pause"), ghosts_paused_ ? "Play the replay" : "Pause the replay");
        Rwidget_invalidate(id("ghosts.view"));
    }
    else if (name == "ghosts.again") {
        // The foot's button does the tab's own next step; while the run it started works, it stops it
        // (a run from Chat is Chat's to stop: the pane does not offer it).
        const bool before = run_working();
        if (pane_run_working()) stop_run();
        // (with a run from elsewhere at work, the tab's step waits its turn: studio_ask)
        else if (studio_tab_ == 0) studio_ask("/playtest", "Playtest", "playtest");
        else if (studio_tab_ == 1 && !look_locked_) studio_ask("/lock", "Lock the look", "lock");
        else if (studio_tab_ == 1) {
            std::string names;
            for (const auto& one : look_failing_) names += (names.empty() ? "" : ", ") + one;
            studio_ask(look_failing_.empty() ? std::string("/asset the next picture the game needs most") : "/asset fix these pictures so they pass the style lock: " + names);
        } else if (studio_tab_ == 2) studio_ask("/balance", "Balance", "balance");
        else {
            // Every problem, to the crew member whose craft it is.
            std::string list;
            for (const auto& one : content_.findings) if (one.level >= 2 && list.size() < 6000)
                list += "\n- data/" + one.table + ".json" + (one.id.empty() ? "" : " " + one.id) + ": " + one.words + " (" + one.role + ")";
            studio_ask(list.empty() ? std::string("Fill data/ with the vertical slice's first zone, its quest line and its items, in the schema of data/README.md, so every check Stellar runs passes.")
                                           : "Fix these problems in the game's data so every check Stellar runs passes; hand each to the crew member named:" + list);
        }
        if (!before && run_working()) place_run_ = "pane";   // (this run is the pane's: its button may stop it)
    }
    else if (name.rfind("studio.fix.", 0) == 0) fix_problem(static_cast<size_t>(std::atoi(name.c_str() + 11)));
    else if (name == "studio.tab.ghosts") set_studio_tab(0);
    else if (name == "studio.tab.look") set_studio_tab(1);
    else if (name == "studio.tab.balance") set_studio_tab(2);
    else if (name == "studio.tab.content") set_studio_tab(3);
    else return false;
    return true;
}

// ---- The studio's tabs ---------------------------------------------------------------------------

bool App::run_working() const { return Rwidget_get_visibility(id("run.stop")) == R_VISIBLE; }
bool App::pane_run_working() const { return run_working() && place_run_ == "pane"; }

// The studio's one action, with its sign: what it does changes with the tab.
void App::set_studio_action(const char* icon, const char* words) {
    if (ghosts_stopping_ && std::string(icon) != "stop") return;   // (the run's Stop stays until it ends)
    Rimage_set_texture(id("ghosts.again.icon"), icon_texture(icon));
    Rlabel_set_text(id("ghosts.again.label"), words);
    Rwidget_set_accessible_name(id("ghosts.again"), words);
}

void App::set_studio_tab(int tab) {
    studio_tab_ = std::clamp(tab, 0, 3);
    controls::set_segment(id("studio.tab.ghosts"), studio_tab_ == 0);
    controls::set_segment(id("studio.tab.look"), studio_tab_ == 1);
    controls::set_segment(id("studio.tab.balance"), studio_tab_ == 2);
    controls::set_segment(id("studio.tab.content"), studio_tab_ == 3);
    show(id("ghosts.frame"), studio_tab_ == 0);
    show(Rwidget_get_parent(id("ghosts.pause")), studio_tab_ == 0);
    show(id("ghosts.verdict"), false);   // (the playtest's tab builds it)
    show(id("ghosts.all"), studio_tab_ == 0);
    build_studio_guide();
    show(id("look.scroll"), false);
    show(id("balance.scroll"), false);
    show(id("content.scroll"), false);
    show(id("studio.message"), false);
    if (studio_tab_ == 0) {
        load_ghosts();
        set_studio_action("play", "Playtest again");
        Rwidget_set_tooltip(id("ghosts.again"), "/playtest: the playtester plays the build and leaves its tries here");
    }
    refresh_studio_tab(true);
}

// What a tab shows is read again when its files change (looked at twice a second).
void App::refresh_studio_tab(bool force) {
    const auto root = workspace_.root();
    const auto stamp = [](const fs::path& file) { return std::to_string(static_cast<long long>(written(file).time_since_epoch().count())); };
    if (studio_tab_ == 1) {
        std::string signature = stamp(style_lock_file(root));
        for (const auto& file : style_assets(root)) signature += "|" + file.string() + stamp(file);
        if (force || signature != look_signature_) look_signature_ = signature, build_look();
    } else if (studio_tab_ == 2) {
        std::string signature;
        std::error_code error;
        if (fs::is_directory(root / "notes" / "balance", error))
            for (const auto& entry : fs::directory_iterator(root / "notes" / "balance", error)) signature += entry.path().filename().string() + stamp(entry.path()) + "|";
        if (force || signature != balance_signature_) balance_signature_ = signature, build_balance();
    } else if (studio_tab_ == 3) {
        std::string signature;
        for (const char* table : {"zones.json", "quests.json", "items.json"}) signature += stamp(root / "data" / table) + "|";
        if (force || signature != content_signature_) content_signature_ = signature, build_content();
    }
}

namespace {
Rid studio_label(Rid parent, const std::string& text, const char* style, float size, bool wrap = false) {
    const auto item = Rwidget_add_child(parent, Rlabel_create(text.c_str()));
    if (style) Rwidget_set_class(item, style);
    if (size > 0) Rlabel_set_text_size(item, size);
    if (wrap) Rlabel_set_wrap(item, R_TRUE);
    Rslot_set_valign(item, R_VALIGN_CENTER);
    return item;
}
Rid studio_box(Rid parent, bool vertical, float spacing) {
    const auto item = Rwidget_add_child(parent, Rwidget_create(vertical ? R_WIDGET_VBOX : R_WIDGET_HBOX));
    Rpanel_set_spacing(item, spacing);
    return item;
}
void clear(Rid box) { while (Rwidget_get_child_count(box) > 0) Rwidget_destroy(Rwidget_get_child(box, 0)); }
} // namespace

// The look: the lock (its palette as swatches, its grid, light and outline), then every picture
// under assets/ with what it fails, the ones that fail first.
// The playtest's verdict, for someone who has never made a game: which playtest, what it found
// against the one before, each problem in plain words with how it changed and Fix this, and what a
// playtest cannot see. The map under it numbers the same problems.
// "Fix this" on a problem of the playtest (also the actions studio.fix.1 and on).
void App::fix_problem(size_t at) {
    auto& app = *this;
    if (at == 0 || at > app.playtest_verdict_.problems.size()) return;
    const auto problem = app.playtest_verdict_.problems[at - 1];
    const int number = app.playtest_verdict_.number;
    // Pressed while it waits: it leaves the line.
    if (const auto key = "fix:" + std::to_string(number) + ":" + std::to_string(at); app.studio_job_waits(key)) {
        std::erase_if(app.studio_jobs_, [&](const StudioJob& job) { return job.key == key; });
        app.set_status("Taken out of the line · problem " + std::to_string(at));
        return app.studio_jobs_changed();
    }
    app.encore_pending_.push_back([&app, problem, number, at] {
        // With levels in the game, the level opens at that spot, the level designer's composer under it
        // with the problem written and nothing sent yet: the person sees where before they ask.
        app.load_levels();
        if (auto* level = app.open_level(); level && level->cell > 0) {
            const int cx = static_cast<int>(problem.spot.x) / level->cell, cy = static_cast<int>(problem.spot.y) / level->cell;
            app.level_spot_x_ = cx;
            app.level_spot_y_ = cy;
            // (the marks on the level are numbered as the problems are, most plays first)
            if (at - 1 < app.level_marks_.size()) app.level_spot_x_ = app.level_marks_[at - 1].x, app.level_spot_y_ = app.level_marks_[at - 1].y;
            app.show_room(Room::Levels);
            Rtext_editor_set_text(app.id("place.prompt"), ("/level fix problem " + std::to_string(at) + " of playtest " + std::to_string(number) + ": " + problem.words +
                ". Make the way clearer here without making the game easier than it should be.").c_str());
            Rwidget_focus(app.id("place.prompt"));
            return;
        }
        std::ostringstream asked;
        asked << "/level Players get stuck in the game: " << problem.words << " (problem " << at << " of playtest " << number
              << ", near x " << static_cast<int>(problem.spot.x) << ", y " << static_cast<int>(problem.spot.y) << " in notes/playtests/runs.jsonl). "
              << "Find why from the level and the rules, make the way clearer there without making the game easier than it should be, and say what you changed. "
              << "Then I will playtest again to check.";
        const auto key = "fix:" + std::to_string(number) + ":" + std::to_string(at);
        if (app.studio_ask(asked.str(), "Fix problem " + std::to_string(at), key)) app.place_run_ = "pane";
    });
}

void App::build_playtest_verdict() {
    const auto card = id("ghosts.verdict");
    const auto rows = id("ghosts.verdict.rows");
    if (!Rwidget_is_valid(card)) return;
    clear(rows);
    const auto& verdict = playtest_verdict_;
    show(card, studio_tab_ == 0 && verdict.plays > 0);
    if (studio_tab_ != 0 || verdict.plays == 0) return;
    Rwidget_set_color_role(card, R_COLOR_PANEL, R_COLOR_CONTROL, 0.35f);
    Rborder_set_outline_role(card, 1, R_COLOR_BORDER, 1.0f);
    const auto head = studio_box(rows, false, 10.0f);
    Rslot_set_halign(head, R_HALIGN_FILL);
    std::string title = "Playtest " + std::to_string(verdict.number);
    if (!verdict.when.empty()) title += " · " + verdict.when.substr(11);
    const auto named = studio_label(head, title, nullptr, 15.0f);
    Rslot_set_fill(named, 1.0f);
    studio_label(head, verdict.compared ? "against playtest " + std::to_string(verdict.compared_number) : "the first one kept", "muted", 12.0f);
    const auto said = studio_label(rows, verdict.headline, nullptr, 14.0f, true);
    static constexpr RColorRole tones[] = {R_COLOR_TEXT, R_COLOR_SUCCESS, R_COLOR_WARNING};
    Rwidget_set_color_role(said, R_COLOR_TEXT, tones[std::clamp(verdict.tone, 0, 2)], 1.0f);
    for (size_t n = 0; n < verdict.problems.size(); ++n) {
        const auto& problem = verdict.problems[n];
        const auto row = studio_box(rows, false, 10.0f);
        Rslot_set_halign(row, R_HALIGN_FILL);
        // its number, as on the map
        const auto badge = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(badge, 22.0f, 22.0f);
        Rborder_set_corner_radius(badge, 11, 11, 11, 11);
        Rwidget_set_color_role(badge, R_COLOR_PANEL, R_COLOR_DANGER, 0.9f);
        Rslot_set_valign(badge, R_VALIGN_CENTER);
        const auto number = Rwidget_add_child(badge, Rlabel_create(std::to_string(n + 1).c_str()));
        Rlabel_set_text_size(number, 12);
        Rwidget_set_color_role(number, R_COLOR_TEXT, R_COLOR_ACCENT_TEXT, 1.0f);
        Rslot_set_halign(number, R_HALIGN_CENTER);
        Rslot_set_valign(number, R_VALIGN_CENTER);
        const auto words = studio_label(row, problem.words, nullptr, 13.0f, true);
        Rslot_set_fill(words, 1.0f);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        // how it changed since the playtest before
        if (verdict.compared) {
            std::string change;
            RColorRole role = R_COLOR_TEXT_DISABLED;
            if (problem.before < 0) change = "new", role = R_COLOR_WARNING;
            else if (problem.spot.count < problem.before) change = std::to_string(problem.before) + " → " + std::to_string(problem.spot.count) + " better", role = R_COLOR_SUCCESS;
            else if (problem.spot.count > problem.before) change = std::to_string(problem.before) + " → " + std::to_string(problem.spot.count) + " worse", role = R_COLOR_WARNING;
            else change = "same";
            const auto chip = studio_label(row, change, nullptr, 12.0f);
            Rwidget_set_color_role(chip, R_COLOR_TEXT, role, 1.0f);
            Rslot_set_valign(chip, R_VALIGN_CENTER);
        }
        // The button says where its job is: handed over and at work, waiting its turn, or not asked yet.
        const auto job = "fix:" + std::to_string(verdict.number) + ":" + std::to_string(n + 1);
        const bool at_work = run_working() && studio_job_now_ == job;
        const bool waits = studio_job_waits(job);
        const auto fix = at_work ? run_action(row, "check", "Working on it", "The crew has this problem now · follow it in the line over the composer", 28.0f)
                       : waits ? run_action(row, "recall", "Queued", "It starts when the work in hand is done · press to take it out of the line", 28.0f)
                       : studio_jobs_done_.count(job) ? run_action(row, "check", "Fix again", "The crew worked on this · Playtest again to see whether it is gone", 28.0f)
                               : run_action(row, "tool", "Fix this", run_working() ? "Hand this problem to the crew · it waits for the work in hand" : "Hand this problem to the crew, with what the playtest saw", 28.0f);
        if (at_work) Rwidget_set_enabled(fix, R_FALSE);
        if (at_work || waits) Rwidget_set_color_role(fix, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
        Rwidget_set_user_handle(fix, reinterpret_cast<void*>(n + 1));
        Rbutton_set_clicked_callback(fix, [](Rid sender, void* user) {
            static_cast<App*>(user)->fix_problem(reinterpret_cast<size_t>(Rwidget_get_user_handle(sender)));
        }, this);
    }
    if (verdict.gone > 0) {
        const auto gone = studio_label(rows, std::to_string(verdict.gone) + (verdict.gone == 1 ? " problem of last time is gone" : " problems of last time are gone"), nullptr, 13.0f);
        Rwidget_set_color_role(gone, R_COLOR_TEXT, R_COLOR_SUCCESS, 1.0f);
    }
    studio_label(rows, "A playtest plays the game's rules many times; it does not see its graphics or sound.", "muted", 12.0f, true);
}

// Beside a studio place's work while the crew does it, and a while after it lands: who is at work,
// and its last steps as plain lines, the one under way in the accent.
void App::fill_crew_work(Rid box, const char* place) {
    if (!Rwidget_is_valid(box)) return;
    const bool working = lead_process_ && lead_process_->running() && !place_run_.empty();
    const bool landed = !working && place_run_ == place && place_landed_recently();
    clear(box);
    show(box, (working || landed) && !recent_actions_.empty());
    if (!(working || landed) || recent_actions_.empty()) return;
    const std::string who = std::string(place) == "score" ? "The sound designer" : std::string(place) == "sprite" ? "The asset smith" : "The crew";
    const auto head = studio_box(box, false, 8.0f);
    Rslot_set_halign(head, R_HALIGN_FILL);
    studio_label(head, working ? who + " at work" : "What the crew did", nullptr, 14.0f);
    const auto root = workspace_.root().string() + "/";
    for (size_t i = 0; i < recent_actions_.size(); ++i) {
        const bool now = working && i + 1 == recent_actions_.size();
        auto said = recent_actions_[i];
        for (auto at = said.find(root); root.size() > 1 && at != std::string::npos; at = said.find(root)) said.erase(at, root.size());
        const auto row = studio_box(box, false, 8.0f);
        Rslot_set_halign(row, R_HALIGN_FILL);
        const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(sign, 13.0f, 13.0f);
        Rimage_set_texture(sign, icon_texture(now ? "pencil" : "check"));
        Rimage_set_tint_role(sign, now ? R_COLOR_ACCENT : R_COLOR_SUCCESS, 1.0f);
        Rslot_set_valign(sign, R_VALIGN_TOP);
        Rslot_set_padding(sign, 0, 2, 0, 0);
        const auto line = studio_label(row, said, now ? nullptr : "muted", 12.0f, true);
        Rslot_set_fill(line, 1.0f);
        if (now) Rwidget_set_color_role(line, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    }
}

// The guide on top of each tab, for someone who has never made a game: what it is, how to read
// it, and what can be done there, each line with its sign. Folded with the i in the bar.
void App::build_studio_guide() {
    struct Line { const char* icon; const char* head; const char* words; };
    static const Line guides[4][3] = {
        {{"ghost", "What this is", "The playtester plays your game many times, the way new players would. Each number on the map is a place where players got stuck."},
         {"watch", "How to read it", "The card says what got better or worse since the last playtest. Show every play draws all the plays: green reached the end, amber did not."},
         {"tool", "What you can do", "Fix this hands a problem to the crew with what the playtest saw; then Playtest again, to see that it got better."}},
        {{"palette", "What this is", "The style lock: the few colours, the pixel grid, the light and the outline every picture shares, so the whole game looks like one game."},
         {"watch", "How to read it", "Each picture under assets/ is checked against it. A colour outside the palette or a size off the grid is named in amber; Passes means it fits."},
         {"tool", "What you can do", "Press a picture to open it (a sprite opens in Sprites, to draw on). Fix what fails sends the failing pictures to the asset smith; with no lock yet, the art director writes one."}},
        {{"scales", "What this is", "The systems designer's simulations: a system (difficulty, rewards, the economy) played many times by simple strategies, drawn as curves."},
         {"watch", "How to read it", "Each line is a strategy, as a new player or a skilled one. A shaded band is a stretch to look at: a spike is too hard, a flat stretch is where players get stuck, a runaway is too easy."},
         {"tool", "What you can do", "Simulate again runs /balance. In Chat, ask for a number in tuning.json to change and simulate again: the curve moves with it."}},
        {{"table", "What this is", "The game's content as data: zones, quests and items in data/*.json, so a large game stays whole as it grows."},
         {"watch", "How to read it", "Every check Stellar runs on it: a red dot is a problem (an item nobody can get, a quest nobody can reach), amber a warning. Each names the crew member whose craft it is."},
         {"tool", "What you can do", "Fix the problems hands each one to its crew member. With no data yet, Start the data has them write the first zone, its quest line and its items."}},
    };
    Rimage_set_texture(id("studio.guide.icon"), knowledge_kind_icon(1));
    Rwidget_set_color_role(id("studio.guide.toggle"), R_COLOR_TEXT, studio_guide_ ? R_COLOR_ACCENT : R_COLOR_TEXT, 1.0f);
    const auto card = id("studio.guide");
    show(card, studio_guide_);
    Rwidget_set_color_role(card, R_COLOR_PANEL, R_COLOR_ACCENT, 0.07f);
    const auto rows = id("studio.guide.rows");
    clear(rows);
    if (!studio_guide_) return;
    for (const auto& line : guides[std::clamp(studio_tab_, 0, 3)]) {
        const auto row = studio_box(rows, false, 10.0f);
        Rslot_set_halign(row, R_HALIGN_FILL);
        const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(sign, 15.0f, 15.0f);
        Rimage_set_texture(sign, icon_texture(line.icon));
        Rimage_set_tint_role(sign, R_COLOR_ACCENT, 1.0f);
        Rslot_set_valign(sign, R_VALIGN_TOP);
        Rslot_set_padding(sign, 0, 2, 0, 0);
        const auto words = studio_box(row, true, 2.0f);
        Rslot_set_fill(words, 1.0f);
        studio_label(words, line.head, nullptr, 12.0f);
        studio_label(words, line.words, "muted", 12.0f, true);
    }
}

void App::build_look() {
    const auto rows = id("look.rows");
    clear(rows);
    for (const auto texture : look_textures_) if (Rtexture_is_valid(texture)) Rtexture_destroy(texture);
    look_textures_.clear();
    look_files_.clear();
    look_failing_.clear();
    const auto root = workspace_.root();
    const auto lock = read_style_lock(root);
    look_locked_ = lock.known;
    const auto assets = style_assets(root);
    set_studio_action(!lock.known ? "palette" : "tool", !lock.known ? "Write the style lock" : "Fix what fails");
    Rwidget_set_tooltip(id("ghosts.again"), !lock.known ? "/lock: the art director writes the palette, grid, light and outline" : "/asset: the asset smith fixes the pictures that fail the lock");
    if (!lock.known) {
        set_text(id("studio.message"), "No style lock yet. The art director writes one (a palette, a grid, the light, the outline) to style-lock.json, and every picture under assets/ is checked against it here.");
        show(id("studio.message"), true);
        set_text(id("ghosts.stats"), assets.empty() ? "" : std::to_string(assets.size()) + (assets.size() == 1 ? " picture" : " pictures") + " · no lock");
        set_text(id("ghosts.legend"), "");
        return;
    }
    show(id("look.scroll"), true);
    // The lock itself.
    const auto card = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_BORDER));
    Rborder_set_padding(card, 14, 12, 14, 12);
    Rborder_set_corner_radius(card, 12, 12, 12, 12);
    Rwidget_set_color_role(card, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
    Rborder_set_outline_role(card, 1, R_COLOR_BORDER, 1.0f);
    Rslot_set_halign(card, R_HALIGN_FILL);
    const auto inner = studio_box(card, true, 10.0f);
    studio_label(inner, "Style lock", nullptr, 14.0f);
    const auto swatches = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_WRAP_BOX));
    Rpanel_set_spacing(swatches, 8.0f);
    Rwidget_set_accessible_name(swatches, "The palette");
    for (const auto& colour : lock.palette) {
        const auto one = studio_box(swatches, true, 4.0f);
        const auto chip = Rwidget_add_child(one, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(chip, 40.0f, 28.0f);
        Rborder_set_corner_radius(chip, 7, 7, 7, 7);
        // (the game's own colour, from its file: no role of the theme)
        Rwidget_set_color(chip, R_COLOR_PANEL, colour.r / 255.0f, colour.g / 255.0f, colour.b / 255.0f, 1.0f);
        Rborder_set_outline_role(chip, 1, R_COLOR_BORDER, 1.0f);
        Rwidget_set_tooltip(chip, colour.name.c_str());
        Rwidget_set_accessible_name(chip, colour.name.c_str());
        const auto name = studio_label(one, colour.name, "muted", 11.0f);
        Rwidget_set_size(name, 40.0f, -1.0f);
        Rlabel_set_ellipsis(name, R_TRUE);
    }
    std::string facts;
    const auto add = [&](const std::string& words) { if (!words.empty()) facts += (facts.empty() ? "" : " · ") + words; };
    if (lock.grid) add("Grid " + std::to_string(lock.grid));
    if (!lock.light.empty()) add("Light " + lock.light);
    if (!lock.outline.empty()) add("Outline " + lock.outline);
    if (lock.scale) add("Shown ×" + std::to_string(lock.scale));
    if (!facts.empty()) studio_label(inner, facts, "muted", 13.0f, true);

    // The pictures.
    struct Seen { fs::path file; int width = 0, height = 0; StyleVerdict verdict; bool read = false; };
    std::vector<Seen> seen;
    for (const auto& file : assets) {
        Seen one{file};
        std::error_code error;
        if (fs::file_size(file, error) < 8u * 1024u * 1024u) {
            std::ifstream in(file, std::ios::binary);
            const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (auto* pixels = Rimage_decode_frame(bytes.data(), bytes.size(), 0, &one.width, &one.height, nullptr)) {
                one.verdict = check_style(lock, pixels, one.width, one.height);
                one.read = true;
                Rpixels_free(pixels);
            }
        }
        seen.push_back(std::move(one));
    }
    std::stable_sort(seen.begin(), seen.end(), [](const Seen& a, const Seen& b) { return !a.verdict.passes() && b.verdict.passes(); });
    int passing = 0;
    for (const auto& one : seen) if (one.read && one.verdict.passes()) ++passing;
    const auto count = seen.size();
    set_text(id("ghosts.stats"), count == 0 ? "No pictures under assets/ yet" : std::to_string(count) + (count == 1 ? " picture · " : " pictures · ") + std::to_string(passing) + " pass");
    if (!seen.empty()) Rslot_set_padding(studio_label(rows, "Pictures under assets/", "section", 12.0f), 0, 4, 0, 0);
    for (const auto& one : seen) {
        const auto relative = fs::relative(one.file, root).generic_string();
        // Each picture opens where it is made: a sprite in the workshop, any other in the file viewer.
        const auto pressed = Rwidget_add_child(rows, controls::row_button(56.0f, 6.0f));
        Rslot_set_halign(pressed, R_HALIGN_FILL);
        const bool sprite = one.file.parent_path().filename() == "sprites" && fs::exists(fs::path(one.file).replace_extension(".sprite"));
        Rwidget_set_tooltip(pressed, sprite ? "Open it in Sprites, where it is drawn" : "Open the picture");
        Rwidget_set_accessible_name(pressed, (relative + (sprite ? ", open in Sprites" : ", open")).c_str());
        look_files_.push_back(one.file);
        Rwidget_set_user_handle(pressed, reinterpret_cast<void*>(look_files_.size()));
        Rbutton_set_clicked_callback(pressed, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<size_t>(Rwidget_get_user_handle(button));
            if (at == 0 || at > app.look_files_.size()) return;
            const auto file = app.look_files_[at - 1];
            app.encore_pending_.push_back([&app, file] {
                if (file.parent_path().filename() == "sprites" && fs::exists(fs::path(file).replace_extension(".sprite"))) {
                    app.sprites_open_ = file.stem().string();
                    app.sprites_state_ = app.sprites_frame_ = 0;
                    app.show_sprites();
                } else app.open_code_file(file, 0);
            });
        }, this);
        const auto row = studio_box(pressed, false, 12.0f);
        Rwidget_set_hit_testable(row, R_FALSE);
        Rslot_set_halign(row, R_HALIGN_FILL);
        const auto frame = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(frame, 44.0f, 44.0f);
        Rborder_set_corner_radius(frame, 8, 8, 8, 8);
        Rborder_set_padding(frame, 4, 4, 4, 4);
        Rwidget_set_color_role(frame, R_COLOR_PANEL, R_COLOR_CONTROL, 0.6f);
        const auto picture = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_accessible_hidden(picture, R_TRUE);
        Rwidget_set_size(picture, 36.0f, 36.0f);
        Rwidget_set_hit_testable(picture, R_FALSE);
        const auto texture = Rtexture_create_from_file(one.file.string().c_str());
        // (pixel art stays crisp when it is made larger)
        if (Rtexture_is_valid(texture)) Rtexture_set_filter(texture, R_FILTER_NEAREST), Rimage_set_texture(picture, texture), look_textures_.push_back(texture);
        const auto words = studio_box(row, true, 2.0f);
        Rslot_set_fill(words, 1.0f);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        Rlabel_set_ellipsis(studio_label(words, relative + (one.read ? "  " + std::to_string(one.width) + "×" + std::to_string(one.height) : ""), nullptr, 13.0f), R_TRUE);
        const bool passes = one.read && one.verdict.passes();
        const auto verdict = studio_label(words, one.read ? one.verdict.words(one.width, one.height, lock.grid) : "Could not be read", passes ? "muted" : nullptr, 12.0f, true);
        if (!passes) {
            Rwidget_set_color_role(verdict, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
            look_failing_.push_back(relative);
        }
    }
    set_text(id("ghosts.legend"), look_failing_.empty() ? (count ? "Every picture follows the lock" : "") :
        std::to_string(look_failing_.size()) + (look_failing_.size() == 1 ? " picture fails the lock" : " pictures fail the lock"));
}

// Content: the game's data counted, and every check on it, problems first, each with who fixes it.
void App::build_content() {
    const auto rows = id("content.rows");
    clear(rows);
    content_ = validate_content(workspace_.root());
    const int problems = content_.problems(), warnings = static_cast<int>(content_.findings.size()) - problems;
    set_studio_action(content_.known && problems > 0 ? "tool" : "plus", content_.known && problems == 0 ? "Add content" : content_.known ? "Fix the problems" : "Start the data");
    Rwidget_set_tooltip(id("ghosts.again"), problems ? "Each problem goes to the crew member whose craft it is" : "The quest and systems designers fill data/, in its schema");
    if (!content_.known) {
        set_text(id("studio.message"), "No game data yet. A large game keeps its zones, quests and items in data/ (zones.json, quests.json, items.json), which Stellar checks: what drops from nowhere, what nobody can reach, what points at nothing.");
        show(id("studio.message"), true);
        set_text(id("ghosts.stats"), "");
        set_text(id("ghosts.legend"), "");
        return;
    }
    show(id("content.scroll"), true);
    set_text(id("ghosts.stats"), std::to_string(content_.zones) + (content_.zones == 1 ? " zone · " : " zones · ") + std::to_string(content_.quests) + (content_.quests == 1 ? " quest · " : " quests · ") +
                                 std::to_string(content_.items) + (content_.items == 1 ? " item" : " items"));
    set_text(id("ghosts.legend"), problems ? std::to_string(problems) + (problems == 1 ? " problem" : " problems") + (warnings ? " · " + std::to_string(warnings) + (warnings == 1 ? " warning" : " warnings") : "")
                                  : warnings ? std::to_string(warnings) + (warnings == 1 ? " warning, no problem" : " warnings, no problem") : "Every check passes");
    // The tables, one line each, in the data face.
    const auto tables = studio_box(rows, false, 18.0f);
    Rslot_set_padding(tables, 0, 0, 0, 8);
    for (const auto& [name, count] : {std::pair{"data/zones.json", content_.zones}, {"data/quests.json", content_.quests}, {"data/items.json", content_.items}}) {
        const auto one = studio_box(tables, false, 6.0f);
        Rlabel_set_font(studio_label(one, name, "muted", 12.0f), Rfont_get_monospace());
        Rlabel_set_font(studio_label(one, std::to_string(count), nullptr, 12.0f), Rfont_get_monospace());
    }
    if (content_.findings.empty()) {
        const auto row = studio_box(rows, false, 10.0f);
        const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(sign, 15.0f, 15.0f);
        Rimage_set_texture(sign, icon_texture("check"));
        Rimage_set_tint_role(sign, R_COLOR_SUCCESS, 1.0f);
        Rslot_set_valign(sign, R_VALIGN_CENTER);
        studio_label(row, "Every zone, quest and item checks out: ids, references, reachability, level bands and the power curve.", nullptr, 13.0f, true);
        return;
    }
    for (const auto& one : content_.findings) {
        const auto row = studio_box(rows, false, 10.0f);
        Rslot_set_halign(row, R_HALIGN_FILL);
        Rslot_set_padding(row, 0, 6, 0, 6);
        const auto dot = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(dot, 8.0f, 8.0f);
        Rborder_set_corner_radius(dot, 4, 4, 4, 4);
        Rslot_set_valign(dot, R_VALIGN_TOP);
        Rslot_set_padding(dot, 0, 6, 0, 0);
        Rwidget_set_color_role(dot, R_COLOR_PANEL, one.level >= 2 ? R_COLOR_DANGER : R_COLOR_WARNING, 1.0f);
        const auto words = studio_box(row, true, 2.0f);
        Rslot_set_fill(words, 1.0f);
        const auto where = studio_box(words, false, 8.0f);
        Rlabel_set_font(studio_label(where, one.table + (one.id.empty() ? "" : " · " + one.id), "muted", 12.0f), Rfont_get_monospace());
        studio_label(where, one.level >= 2 ? "problem" : "warning", nullptr, 11.0f);
        Rwidget_set_color_role(Rwidget_get_child(where, 1), R_COLOR_TEXT, one.level >= 2 ? R_COLOR_DANGER : R_COLOR_WARNING, 1.0f);
        studio_label(words, one.words, nullptr, 13.0f, true);
        if (const auto* role = studio_role(one.role)) studio_label(row, role->title, "muted", 12.0f);
        Rwidget_set_accessible_name(row, ((one.level >= 2 ? "Problem in " : "Warning in ") + one.table + " " + one.id + ": " + one.words).c_str());
    }
}

// Balance: each simulation as a chart, its series in the theme's colours, the stretches where a
// player gets rich, stuck or bored as bands with their words.
void App::build_balance() {
    const auto rows = id("balance.rows");
    clear(rows);
    balance_sims_ = read_balance_sims(workspace_.root());
    set_studio_action("scales", "Simulate again");
    Rwidget_set_tooltip(id("ghosts.again"), "/balance: the systems designer simulates a system and leaves its curves here");
    const auto count = balance_sims_.size();
    set_text(id("ghosts.stats"), count ? std::to_string(count) + (count == 1 ? " simulation" : " simulations") : "");
    if (balance_sims_.empty()) {
        set_text(id("studio.message"), "No balance sims yet. /balance has the systems designer play a system many times with simple strategies, and draw where players get rich, stuck or bored here.");
        show(id("studio.message"), true);
        set_text(id("ghosts.legend"), "");
        return;
    }
    show(id("balance.scroll"), true);
    int marks = 0;
    for (size_t i = 0; i < balance_sims_.size(); ++i) {
        const auto& sim = balance_sims_[i];
        marks += static_cast<int>(sim.marks.size());
        const auto block = studio_box(rows, true, 6.0f);
        Rslot_set_halign(block, R_HALIGN_FILL);
        studio_label(block, sim.title, nullptr, 14.0f);
        if (!sim.y.empty() || !sim.x.empty()) studio_label(block, sim.y + (sim.x.empty() ? "" : " over " + sim.x) + " · " + fs::path(sim.file).filename().string(), "muted", 12.0f);
        const auto chart = Rwidget_add_child(block, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(chart, -1.0f, 220.0f);
        Rslot_set_halign(chart, R_HALIGN_FILL);
        Rwidget_set_user_handle(chart, reinterpret_cast<void*>(i + 1));
        std::string described = sim.title;
        for (const auto& mark : sim.marks) described += ". " + mark.label;
        Rwidget_set_accessible_name(chart, described.c_str());
        Rcustom_set_paint_callback(chart, [](Rid widget, RPainter* painter, float width, float height, void* user) {
            static_cast<App*>(user)->paint_balance(widget, painter, width, height);
        }, this);
    }
    set_text(id("ghosts.legend"), marks ? std::to_string(marks) + (marks == 1 ? " stretch to look at" : " stretches to look at") : "No stretch marked");
}

void App::paint_balance(Rid widget, RPainter* painter, float width, float height) {
    const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget));
    if (at == 0 || at > balance_sims_.size()) return;
    const auto& sim = balance_sims_[at - 1];
    const auto content = Rwindow_get_content(window_);
    const auto colour = [&](RColorRole role) {
        std::array<float, 4> out{};
        Rwidget_get_color(content, role, &out[0], &out[1], &out[2], &out[3]);
        return out;
    };
    const auto ground = colour(R_COLOR_INPUT), line = colour(R_COLOR_BORDER), muted = colour(R_COLOR_TEXT_DISABLED), warning = colour(R_COLOR_WARNING), text = colour(R_COLOR_TEXT);
    // (told apart by lightness too, and none in the warning colour the bands wear; success is the
    // accent's green in many themes, so it is left out)
    const std::array<std::array<float, 4>, 4> tints{colour(R_COLOR_ACCENT), colour(R_COLOR_TEXT), colour(R_COLOR_DANGER), colour(R_COLOR_TEXT_DISABLED)};
    Rdraw_rect(painter, 0, 0, width, height, 10.0f, ground[0], ground[1], ground[2], 1.0f);
    Rdraw_rect_outline(painter, 0, 0, width, height, 10.0f, 1.0f, line[0], line[1], line[2], 1.0f);
    const float left = 52.0f, right = width - 14.0f, top = 34.0f, bottom = height - 26.0f;
    if (right <= left || bottom <= top) return;
    const auto x_of = [&](double x) { return left + static_cast<float>((x - sim.min_x) / (sim.max_x - sim.min_x)) * (right - left); };
    const auto y_of = [&](double y) { return bottom - static_cast<float>((y - sim.min_y) / (sim.max_y - sim.min_y)) * (bottom - top); };
    const auto mono = Rfont_get_monospace();
    const auto number = [](double value) {
        char words[32];
        std::snprintf(words, sizeof words, std::abs(value) >= 100 || value == std::round(value) ? "%.0f" : "%.1f", value);
        return std::string(words);
    };
    // The bands first, under the curves.
    for (const auto& mark : sim.marks) {
        const float x0 = std::max(left, x_of(mark.from)), x1 = std::min(right, x_of(mark.to));
        if (x1 <= x0) continue;
        Rdraw_rect(painter, x0, top, x1 - x0, bottom - top, 0.0f, warning[0], warning[1], warning[2], 0.12f);
        Rdraw_text(painter, R_INVALID_ID, 11.0f, x0 + 4.0f, top + 4.0f, mark.label.c_str(), warning[0], warning[1], warning[2], 0.95f);
    }
    // Floor, top, and the axes' ends.
    Rdraw_line(painter, left, bottom, right, bottom, 1.0f, line[0], line[1], line[2], 1.0f);
    Rdraw_line(painter, left, top, right, top, 1.0f, line[0], line[1], line[2], 0.4f);
    Rdraw_text(painter, mono, 11.0f, 8.0f, bottom - 8.0f, number(sim.min_y).c_str(), muted[0], muted[1], muted[2], 1.0f);
    Rdraw_text(painter, mono, 11.0f, 8.0f, top - 6.0f, number(sim.max_y).c_str(), muted[0], muted[1], muted[2], 1.0f);
    Rdraw_text(painter, mono, 11.0f, left, bottom + 6.0f, number(sim.min_x).c_str(), muted[0], muted[1], muted[2], 1.0f);
    const auto end = number(sim.max_x) + (sim.x.empty() ? "" : " " + sim.x);
    Rdraw_text(painter, mono, 11.0f, right - 7.0f * static_cast<float>(end.size()), bottom + 6.0f, end.c_str(), muted[0], muted[1], muted[2], 1.0f);
    // The series, each in its colour, and their names along the top.
    float legend = left;
    for (size_t i = 0; i < sim.series.size(); ++i) {
        const auto& series = sim.series[i];
        const auto& tint = tints[i % tints.size()];
        for (size_t k = 1; k < series.points.size(); ++k)
            Rdraw_line(painter, x_of(series.points[k - 1][0]), y_of(series.points[k - 1][1]), x_of(series.points[k][0]), y_of(series.points[k][1]), 2.0f, tint[0], tint[1], tint[2], 0.95f);
        if (series.name.empty()) continue;
        Rdraw_rect(painter, legend, 12.0f, 10.0f, 3.0f, 1.5f, tint[0], tint[1], tint[2], 1.0f);
        Rdraw_text(painter, R_INVALID_ID, 12.0f, legend + 14.0f, 6.0f, series.name.c_str(), text[0], text[1], text[2], 0.9f);
        legend += 14.0f + 7.0f * static_cast<float>(series.name.size()) + 18.0f;
    }
}

} // namespace stellar
