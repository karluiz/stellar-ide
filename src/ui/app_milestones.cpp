// Milestones (Nebula): six every game passes on its way to being shown, each with a gate Stellar
// checks from facts it already holds (core/milestone). The Stage shows the one the game is at, what
// its gate still asks and the move that closes it; and every Your call answered is kept, with what
// was chosen and why, in notes/decisions.md.
#include "app.hpp"

#include <ctime>
#include <fstream>

namespace stellar {

namespace fs = std::filesystem;

void App::read_game_facts(bool now) {
    const auto at = std::chrono::steady_clock::now();
    if (!now && at - facts_checked_ < std::chrono::seconds(3)) return;
    facts_checked_ = at;
    const auto root = workspace_.root();
    GameFacts facts;
    facts.has_run_command = !project_store_.run.empty();
    for (const auto& checkpoint : checkpoint_store_.checkpoints()) facts.builds += checkpoint.changes.empty() ? 0 : 1;
    const auto ghosts = read_ghost_runs(root);
    facts.playtests = ghosts.runs.empty() ? 0 : 1;
    facts.plays = static_cast<int>(ghosts.runs.size());
    facts.plays_reached_end = ghosts.won;
    facts.feel_touched = feel_dial_touched(root);
    facts.look_chosen = look_board_.pick() != nullptr;
    facts.look_verdict = look_review_.verdict == LookVerdict::There ? 3 : look_review_.verdict == LookVerdict::Close ? 2 : look_review_.verdict == LookVerdict::Prototype ? 1 : 0;
    sound_map_ = read_sound_map(root);
    facts.sound_moments = static_cast<int>(sound_map_.moments.size());
    facts.sound_silent = sound_map_.silent;
    ship_facts_ = {};
    ship_facts_.scan = scan_game(root);
    ship_facts_.weight = game_weight(root);
    ship_facts_.credits = asset_credits(root);
    ship_facts_.has_run_command = facts.has_run_command;
    if (game_runtime_known_) {
        ship_facts_.errors_seen = static_cast<int>(game_runtime_.errors.size());
        if (game_runtime_.fps_low > 0) ship_facts_.fps_low = game_runtime_.fps_low;
    }
    ship_checks_ = ready_to_show(ship_facts_);
    facts.has_start_screen = ship_facts_.scan.title.found;
    facts.has_end = ship_facts_.scan.end.found;
    facts.has_pause = ship_facts_.scan.pause.found;
    facts.has_how_to_play = ship_facts_.scan.howto.found;
    // (what Stellar could not measure yet is not held against the game)
    facts.ready_total = static_cast<int>(ship_checks_.size());
    facts.ready_failing = ship_checks_failing(ship_checks_) - ship_checks_unknown(ship_checks_);
    game_facts_ = facts;
    milestones_ = game_milestones(facts);
}

// The milestone the game is at: its name, how many of the six are behind it, what the gate asks
// (done first struck through by a check), and the move that closes the first open one.
void App::fill_milestone() {
    const auto box = id("stage.milestone.box");
    if (!project_store_.game) return Rwidget_set_visibility(box, R_COLLAPSED), void();
    read_game_facts();
    const auto* at = current_milestone(milestones_);
    const int reached = milestones_reached(milestones_);
    std::string key = std::to_string(reached) + "|" + std::to_string(theme_index_);
    if (at) for (const auto& item : at->items) key += "|" + item.words + (item.done ? "1" : "0");
    // (and where the gate's own job is: its button says so)
    if (at) key += std::string(run_working() ? "|w" : "|-") + studio_job_now_ + (studio_job_waits("gate:" + at->id + ":" + at->move) ? "|q" : "");
    if (key == milestone_painted_) return;
    milestone_painted_ = key;
    Rwidget_set_visibility(box, R_VISIBLE);
    const auto total = static_cast<int>(milestones_.size());
    Rlabel_set_text(id("stage.milestone"), at ? at->name.c_str() : "Ready to show");
    Rlabel_set_text(id("stage.milestone.count"), (at ? "milestone " + std::to_string(reached + 1) + " of " + std::to_string(total) : "all " + std::to_string(total) + " reached").c_str());
    Rlabel_set_text(id("stage.milestone.why"), at ? at->why.c_str() : "Every gate is closed. Ship holds the package and the store page.");
    Rwidget_set_tooltip(id("stage.milestone.steps"), "It plays · It feels good · It looks like itself · It sounds like itself · It is whole · Ready to show");
    Rcustom_set_paint_callback(id("stage.milestone.steps"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        const int total = std::max(1, static_cast<int>(app.milestones_.size())), reached = milestones_reached(app.milestones_);
        float accent[4], edge[4];
        Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
        Rwidget_get_color(widget, R_COLOR_BORDER, &edge[0], &edge[1], &edge[2], &edge[3]);
        const float gap = 4.0f, each = (width - gap * static_cast<float>(total - 1)) / static_cast<float>(total);
        for (int i = 0; i < total; ++i) {
            const float x = static_cast<float>(i) * (each + gap);
            if (i < reached) Rdraw_rect(painter, x, 0, each, height, height * 0.5f, accent[0], accent[1], accent[2], 1.0f);
            else if (i == reached) Rdraw_rect(painter, x, 0, each, height, height * 0.5f, accent[0], accent[1], accent[2], 0.4f);
            else Rdraw_rect(painter, x, 0, each, height, height * 0.5f, edge[0], edge[1], edge[2], edge[3]);
        }
    }, this);
    Rwidget_invalidate(id("stage.milestone.steps"));
    const auto items = id("stage.milestone.items");
    Rwidget_clear_children(items);
    if (at) for (const auto& item : at->items) {
        const auto row = Rwidget_add_child(items, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 10.0f);
        Rslot_set_padding(row, 0, 3, 0, 3);
        // (done carries a check, open an empty ring: read without colour)
        if (item.done) {
            const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(sign, 13.0f, 13.0f);
            Rimage_set_texture(sign, icon_texture("check"));
            Rimage_set_tint_role(sign, R_COLOR_SUCCESS, 1.0f);
            Rslot_set_valign(sign, R_VALIGN_TOP);
            Rslot_set_padding(sign, 0, 3, 0, 0);
            Rwidget_set_accessible_hidden(sign, R_TRUE);
        } else {
            const auto ring = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_size(ring, 9.0f, 9.0f);
            Rborder_set_corner_radius(ring, 5, 5, 5, 5);
            Rborder_set_outline_role(ring, 1, R_COLOR_TEXT_PLACEHOLDER, 1.0f);
            Rslot_set_valign(ring, R_VALIGN_TOP);
            Rslot_set_padding(ring, 2, 5, 2, 0);
        }
        const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_LABEL));
        Rlabel_set_text(words, item.words.c_str());
        Rlabel_set_text_size(words, 13.0f);
        Rlabel_set_wrap(words, R_TRUE);
        if (item.done) Rwidget_set_class(words, "muted");
        Rslot_set_fill(words, 1.0f);
        Rwidget_set_accessible_name(words, (item.words + (item.done ? ", done" : ", still open")).c_str());
    }
    const bool move = at && !at->move.empty();
    Rwidget_set_visibility(id("stage.milestone.move"), move ? R_VISIBLE : R_COLLAPSED);
    if (move) {
        // The button says where its job is, as Fix this does.
        const auto key = "gate:" + at->id + ":" + at->move;
        const bool at_work = run_working() && studio_job_now_ == key;
        const bool waits = studio_job_waits(key);
        const auto button = id("stage.milestone.move");
        Rbutton_set_text(button, at_work ? "Working on it" : waits ? "Queued" : "Close the gate");
        Rbutton_set_icon(button, icon_texture(waits ? "recall" : "check"), 0.0f);
        Rwidget_set_enabled(button, at_work ? R_FALSE : R_TRUE);
        Rwidget_set_tooltip(button, at_work ? "The crew is on the move that closes this gate"
            : waits ? "It starts when the work in hand is done · press to take it out of the line"
            : ((run_working() ? "Hand the crew the move that closes this gate · it waits for the work in hand: " : "Hand the crew the move that closes this gate: ") + at->move).c_str());
    }
    std::error_code error;
    Rwidget_set_visibility(id("stage.decisions"), fs::is_regular_file(workspace_.root() / "notes" / "decisions.md", error) ? R_VISIBLE : R_COLLAPSED);
}

// A Your call answered is kept: the log the crew reads (notes/decisions-log.json) and the same as a
// page a person reads (notes/decisions.md), newest first.
void App::log_decision(const std::string& question, const std::string& chose, const std::string& why) {
    const auto root = workspace_.root();
    DecisionEntry entry;
    entry.question = question;
    entry.chose = chose;
    entry.why = why;
    entry.by = "you";
    if (!append_decision(root, entry).empty()) return;
    const auto log = read_decisions_log(root);
    std::ofstream out(root / "notes" / "decisions.md", std::ios::trunc);
    out << "# Decisions\n\nEvery call that was answered on this game: what was asked, what was chosen, and why. The crew holds its work to these.\n";
    for (auto it = log.rbegin(); it != log.rend(); ++it) {
        char day[32] = "";
        const std::time_t when = static_cast<std::time_t>(it->when);
        if (const auto* local = std::localtime(&when)) std::strftime(day, sizeof day, "%Y-%m-%d", local);
        out << "\n## " << it->question << "\n\n- **Chosen:** " << it->chose << "\n";
        if (!it->why.empty()) out << "- **Why:** " << it->why << "\n";
        out << "- **By:** " << it->by << (day[0] ? std::string(", ") + day : std::string()) << "\n";
    }
    milestone_painted_.clear();
}

bool App::milestone_action(const std::string& name) {
    if (name == "stage.milestone.move") {
        const auto* at = current_milestone(milestones_);
        if (!at || at->move.empty()) return true;
        if (at->id == "show") return show_room(Room::Ship), true;
        // The move is handed to the crew, or joins the studio's line behind the work in hand; pressed
        // while it waits, it leaves the line.
        const auto key = "gate:" + at->id + ":" + at->move;
        if (studio_job_waits(key)) {
            std::erase_if(studio_jobs_, [&](const StudioJob& job) { return job.key == key; });
            set_status("Taken out of the line · the move that closes the gate");
            studio_jobs_changed();
        } else studio_ask(at->move, "Close the gate · " + at->name, key);
    } else if (name == "stage.decisions") {
        open_code_file(workspace_.root() / "notes" / "decisions.md", 0);
    } else return false;
    return true;
}

} // namespace stellar
