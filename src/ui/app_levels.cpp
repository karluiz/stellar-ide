// Levels (Nebula): the game's levels are text under levels/ (core/level). The room lists them, draws
// the open one with the game's own tiles, lets a person paint with a tile and place the start, the
// goal and the things, puts the playtest's marks on the level itself, and checks it the way the
// player will meet it, with the jump tuning.json gives. For a game of zones it also draws how they
// join (data/zones.json, which Content reads).
#include "app.hpp"
#include "controls.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>

namespace stellar {

namespace fs = std::filesystem;

namespace {
std::string stamp_of(const fs::path& file) {
    std::error_code error;
    const auto time = fs::last_write_time(file, error);
    return error ? std::string("-") : std::to_string(static_cast<long long>(time.time_since_epoch().count()));
}
} // namespace

Level* App::open_level() {
    for (auto& level : levels_) if (level.name == level_open_) return &level;
    return nullptr;
}

void App::load_levels() {
    const auto root = workspace_.root();
    std::string signature = root.string() + "|" + stamp_of(root / "tuning.json") + "|" + stamp_of(ghost_runs_file(root)) + "|" + stamp_of(root / "data" / "zones.json");
    for (const auto& file : level_files(root)) signature += "|" + file.string() + stamp_of(file);
    if (signature == levels_signature_) return;
    levels_signature_ = signature;
    levels_.clear();
    for (const auto& file : level_files(root)) levels_.push_back(read_level(file));
    if (level_open_ != "#zones" && !open_level()) level_open_ = levels_.empty() ? std::string() : levels_.front().name;
    level_checks_.clear();
    level_marks_.clear();
    if (auto* level = open_level()) {
        level_physics_ = level_physics(read_tuning(root / "tuning.json"), level->cell);
        level_checks_ = check_level(*level, level_physics_);
        level_marks_ = level_marks(*level, read_ghost_runs(root));
    }
    room_painted_.clear();
}

void App::save_level(Level& level) {
    try {
        write_file(level.file, level_text(level));
        export_level(level);
    } catch (const std::exception& problem) {
        set_status(std::string("The level could not be written: ") + problem.what());
    }
    levels_signature_.clear();
    room_checked_ = {};
}

LevelContext App::level_context() {
    LevelContext context;
    if (!room_shown(Room::Levels)) return context;
    const auto* level = open_level();
    if (!level) return context;
    std::error_code error;
    context.level = fs::relative(level->file, workspace_.root(), error).generic_string();
    context.folder = fs::relative(level->file.parent_path(), workspace_.root(), error).generic_string();
    for (const auto& check : level_checks_) if (!check.passes) context.failing += "- " + check.title + ": " + check.words + "\n";
    context.x = level_spot_x_;
    context.y = level_spot_y_;
    for (const auto& mark : level_marks_) if (mark.x == level_spot_x_ && mark.y == level_spot_y_) context.problem = std::to_string(mark.count) + " plays ended here" + (mark.why.empty() ? "" : ": " + mark.why);
    return context;
}

void App::fill_levels() {
    const auto root = workspace_.root();
    std::error_code error;
    const bool zones = fs::is_regular_file(root / "data" / "zones.json", error);
    std::string key = "L|" + levels_signature_ + "|" + level_open_ + "|" + std::string(1, level_brush_ ? level_brush_ : ' ') + "|" + std::to_string(level_spot_x_) + "," + std::to_string(level_spot_y_) + "|" + std::to_string(theme_index_);
    if (key == room_painted_) return;
    room_painted_ = key;
    room_presses_.clear();
    auto* level = open_level();
    const bool map = level_open_ == "#zones";

    Rlabel_set_text(id("place.rail.title"), "Levels");
    Rlabel_set_text(id("place.count"), levels_.empty() ? "" : std::to_string(levels_.size()).c_str());
    Rwidget_set_visibility(id("place.empty"), R_COLLAPSED);
    Rwidget_set_visibility(id("place.scroll"), R_COLLAPSED);
    Rwidget_set_visibility(id("place.canvas"), R_VISIBLE);
    Rwidget_set_accessible_name(id("place.canvas"), map ? "How the game's zones join" : "The level, a cell a letter: press to paint with the chosen tile");

    const auto new_level = [this] {
        const auto root = workspace_.root();
        try {
            const auto name = level_file_name(root, "New level");
            fs::create_directories(levels_folder(root));
            write_file(levels_folder(root) / (name + ".level"), new_level_text("New level", 40, 12));
            level_open_ = name;
            levels_signature_.clear(), room_checked_ = {};
            set_status("A level to paint: levels/" + name + ".level · choose a tile on the right and draw, or describe it below");
        } catch (const std::exception& problem) { set_status(std::string("The level could not be made: ") + problem.what()); }
    };
    const auto import_tiled = [this] {
        RFileDialogDesc desc{};
        desc.parent = window_;
        desc.title = "A Tiled map (.json or .tmj) to bring in";
        if (!Rfile_dialog_open(&desc) || Rfile_dialog_get_result_count() < 1) return;
        const fs::path file = Rfile_dialog_get_result(0);
        const auto root = workspace_.root();
        try {
            const auto made = import_tiled_json(file.stem().string(), read_file(file));
            if (!made.problem.empty()) return set_status("Not brought in: " + made.problem);
            const auto name = level_file_name(root, file.stem().string());
            fs::create_directories(levels_folder(root));
            write_file(levels_folder(root) / (name + ".level"), made.text);
            level_open_ = name;
            levels_signature_.clear(), room_checked_ = {};
            set_status("Brought in: " + std::to_string(made.width) + " by " + std::to_string(made.height) + " cells, " + std::to_string(made.tiles) + " tiles, " + std::to_string(made.things) + " things"
                       + (made.dropped ? " · " + std::to_string(made.dropped) + " left out" : "") + (made.notes.empty() ? "" : " · " + made.notes));
        } catch (const std::exception& problem) { set_status(std::string("The map could not be read: ") + problem.what()); }
    };

    // The list: every level with what fails in it, then the zones' map when the game has zones.
    const auto list = id("place.list");
    Rwidget_clear_children(list);
    for (const auto& one : levels_) {
        int failing = static_cast<int>(one.problems.size());
        if (one.name == level_open_) failing = level_checks_failing(level_checks_);
        const std::string name = one.name;
        room_row(list, one.title.empty() ? one.name : one.title, failing ? std::to_string(failing) : std::to_string(one.width) + "×" + std::to_string(one.height), one.name == level_open_, failing > 0,
                 [this, name] { level_open_ = name, level_spot_x_ = level_spot_y_ = -1, levels_signature_.clear(), room_checked_ = {}; }, "levels/" + one.name + ".level");
    }
    if (zones) {
        Rslot_set_padding(room_words(list, "The world", "section", 11.0f), 8, 10, 8, 2);
        room_row(list, "How the zones join", "", map, false, [this] { level_open_ = "#zones", room_painted_.clear(); }, "data/zones.json");
    }
    const auto foot = id("place.rail.foot");
    Rwidget_clear_children(foot);
    Rslot_set_halign(room_button(foot, "New level", new_level, "An empty level of 40 by 12 cells, to paint or to describe"), R_HALIGN_FILL);
    Rslot_set_halign(room_button(foot, "Bring in from Tiled", import_tiled, "A Tiled map saved as JSON becomes a .level file: Stellar's text stays the source", 2), R_HALIGN_FILL);
    Rwidget_set_visibility(id("place.rail"), levels_.empty() && !zones ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("place.rail.line"), levels_.empty() && !zones ? R_COLLAPSED : R_VISIBLE);

    const auto bar = id("place.bar");
    Rwidget_clear_children(bar);
    const auto side = id("place.side.box");
    Rwidget_clear_children(side);
    fill_crew_work(id("place.crew"), "level");
    Rwidget_clear_children(id("place.empty.bar"));

    if (map) {
        Rlabel_set_text(id("place.title"), "How the zones join");
        Rlabel_set_text(id("place.meta"), "data/zones.json");
        Rlabel_set_text(id("place.line"), "Each zone with the levels it is for, and the ways between them");
        room_button(bar, "Text", [this] { open_code_file(workspace_.root() / "data" / "zones.json", 0); }, "Open data/zones.json");
        const auto content = validate_content(root);
        const auto lines = room_section("Content", content.problems() ? std::to_string(content.problems()) + " problems" : "clean");
        room_words(lines, std::to_string(content.zones) + " zones · " + std::to_string(content.quests) + " quests · " + std::to_string(content.items) + " items. A zone says where it leads with \"joins\": the ids of its neighbours. Without it the zones are set in the order of their levels.", "muted", 12.0f, true);
        Rwidget_set_visibility(id("place.side"), R_VISIBLE), Rwidget_set_visibility(id("place.side.line"), R_VISIBLE);
        Rwidget_invalidate(id("place.canvas"));
        return;
    }
    if (!level) {
        Rlabel_set_text(id("place.title"), "Levels");
        Rlabel_set_text(id("place.meta"), "");
        Rlabel_set_text(id("place.line"), "The rooms the game is played in, and where plays end in them");
        room_empty("No levels yet", "A level is text in levels/: its size, a letter for each tile and thing, and the rows. Describe one below for the level designer, paint one yourself, or bring a Tiled map in.");
        room_button(id("place.empty.bar"), "New level", new_level, "", 1);
        room_button(id("place.empty.bar"), "Bring in from Tiled", import_tiled);
        Rwidget_set_visibility(id("place.side"), Rwidget_get_visibility(id("place.crew")) == R_VISIBLE ? R_VISIBLE : R_COLLAPSED);
        Rwidget_set_visibility(id("place.side.line"), Rwidget_get_visibility(id("place.side")));
        return;
    }
    Rwidget_set_visibility(id("place.side"), R_VISIBLE), Rwidget_set_visibility(id("place.side.line"), R_VISIBLE);
    const int failing = level_checks_failing(level_checks_);
    Rlabel_set_text(id("place.title"), (level->title.empty() ? level->name : level->title).c_str());
    Rlabel_set_text(id("place.meta"), (std::to_string(level->width) + " × " + std::to_string(level->height) + " cells · " + std::to_string(level->cell) + " px").c_str());
    Rlabel_set_text(id("place.line"), ((failing ? std::to_string(failing) + (failing == 1 ? " check fails · " : " checks fail · ") : std::string()) + "levels/" + level->name + ".level"
                                        + (level_export_stale(*level) ? " · the game's data is older than the text" : "")).c_str());
    room_button(bar, "Pack", [this] {
        if (auto* level = open_level()) {
            const auto problem = export_level(*level);
            set_status(problem.empty() ? "Packed: levels/" + level->name + ".json is what the game loads" : problem);
            levels_signature_.clear(), room_checked_ = {};
        }
    }, "Write the data the game loads (levels/<name>.json) from this text");
    room_button(bar, "Text", [this] { if (auto* level = open_level()) open_code_file(level->file, 0); }, "Open the level's text");
    room_button(bar, "Delete", [this] {
        if (auto* level = open_level()) {
            try { trash_file(level->file); set_status("Moved to the Trash: levels/" + level->name + ".level"); } catch (const std::exception& problem) { set_status(problem.what()); }
            level_open_.clear(), levels_signature_.clear(), room_checked_ = {};
        }
    }, "Move this level to the Trash");

    // The brush: nothing (point at a cell), erase, each tile, then the things.
    {
        const auto lines = room_section("Paint with", level_brush_ == 0 ? "pointing" : level_brush_ == '.' ? "erasing" : std::string(1, level_brush_));
        const auto brush = [&](char letter, const std::string& name, const std::string& what) {
            room_row(lines, name, what, level_brush_ == letter, false, [this, letter] { level_brush_ = letter, room_painted_.clear(); });
        };
        brush(0, "Point", "choose a cell to ask about");
        brush('.', "Erase", "");
        for (const auto& tile : level->tiles) brush(tile.letter, std::string(1, tile.letter) + "  " + tile.name, tile.deadly ? "ends a try" : tile.solid ? "solid" : "seen only");
        for (const auto& thing : level->things) brush(thing.letter, std::string(1, thing.letter) + "  " + thing.what, thing.what == "start" ? "one" : thing.what == "goal" ? "the end" : "a thing");
    }
    // What the text itself gets wrong.
    if (!level->problems.empty()) {
        const auto lines = room_section("The text", std::to_string(level->problems.size()) + " to fix");
        for (const auto& problem : level->problems) Rwidget_set_color_role(room_words(lines, problem, nullptr, 12.0f, true), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
    }
    // The checks: failing first. A failing one points at its cell and writes its fix below.
    {
        const auto lines = room_section("Checks", failing ? std::to_string(failing) + " failing" : "all pass");
        room_words(lines, level_physics_.topdown ? "Seen from above: walked, not jumped." : "With a jump of " + std::to_string(level_physics_.jump_cells_up) + " cells up and " + std::to_string(level_physics_.jump_cells_across)
                          + " across" + (level_physics_.from_tuning ? ", from tuning.json." : " (no jump in tuning.json yet)."), "muted", 12.0f, true);
        for (int pass = 0; pass < 2; ++pass) for (const auto& check : level_checks_) {
            if (check.passes != (pass == 1)) continue;
            room_check(lines, check.passes, check.title, check.words, [this, id = check.id, title = check.title, x = check.x, y = check.y] {
                level_spot_x_ = x, level_spot_y_ = y;
                Rtext_editor_set_text(this->id("place.prompt"), ("/level fix " + title).c_str());
                Rwidget_focus(this->id("place.prompt"));
                room_painted_.clear();
            });
        }
    }
    // Where plays ended, on this level: the playtest's marks, each one a press away from its fix.
    {
        const auto lines = room_section("Where plays ended", level_marks_.empty() ? "" : std::to_string(level_marks_.size()));
        if (level_marks_.empty()) room_words(lines, "No playtest has marked this level. After one, the places where plays end sit on the level itself.", "muted", 12.0f, true);
        int number = 0;
        for (const auto& mark : level_marks_) {
            ++number;
            if (number > 6) break;
            room_row(lines, "Problem " + std::to_string(number) + " · " + std::to_string(mark.count) + " plays", "Fix this", level_spot_x_ == mark.x && level_spot_y_ == mark.y, true, [this, mark, number] {
                level_spot_x_ = mark.x, level_spot_y_ = mark.y;
                Rtext_editor_set_text(id("place.prompt"), ("/level fix problem " + std::to_string(number) + ": " + std::to_string(mark.count) + " plays ended at column " + std::to_string(mark.x) + ", row " + std::to_string(mark.y)
                                                            + (mark.why.empty() ? "" : " (" + mark.why + ")")).c_str());
                Rwidget_focus(id("place.prompt"));
                room_painted_.clear();
            }, mark.why);
        }
    }
    Rwidget_invalidate(id("place.canvas"));
}

// The level: each cell its tile (the game's own picture when it has one, else the kind's colour and
// its letter), the things over them, the playtest's marks, and the cell that is pointed at.
void App::paint_level(Rid widget, RPainter* painter, float width, float height) {
    const auto* level = open_level();
    if (!level || level->width <= 0 || level->height <= 0) return;
    float ink[4], accent[4], warning[4], danger[4], success[4], edge[4];
    Rwidget_get_color(widget, R_COLOR_TEXT, &ink[0], &ink[1], &ink[2], &ink[3]);
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    Rwidget_get_color(widget, R_COLOR_WARNING, &warning[0], &warning[1], &warning[2], &warning[3]);
    Rwidget_get_color(widget, R_COLOR_DANGER, &danger[0], &danger[1], &danger[2], &danger[3]);
    Rwidget_get_color(widget, R_COLOR_SUCCESS, &success[0], &success[1], &success[2], &success[3]);
    Rwidget_get_color(widget, R_COLOR_BORDER, &edge[0], &edge[1], &edge[2], &edge[3]);
    const float margin = 28.0f;
    const float cell = std::floor(std::min((width - 2 * margin) / static_cast<float>(level->width), (height - 2 * margin) / static_cast<float>(level->height)));
    if (cell < 3.0f) return;
    const float w = cell * static_cast<float>(level->width), h = cell * static_cast<float>(level->height);
    const float left = std::floor((width - w) * 0.5f), top = std::floor((height - h) * 0.5f);
    level_x_ = left, level_y_ = top, level_cell_ = cell;
    Rdraw_rect(painter, left, top, w, h, 0, ink[0], ink[1], ink[2], 0.035f);
    Rdraw_rect_outline(painter, left - 1, top - 1, w + 2, h + 2, 2, 1, edge[0], edge[1], edge[2], edge[3]);
    if (cell >= 10.0f) {
        for (int x = 1; x < level->width; ++x) Rdraw_rect(painter, left + cell * static_cast<float>(x), top, 1, h, 0, ink[0], ink[1], ink[2], 0.04f);
        for (int y = 1; y < level->height; ++y) Rdraw_rect(painter, left, top + cell * static_cast<float>(y), w, 1, 0, ink[0], ink[1], ink[2], 0.04f);
    }
    const auto picture = [&](const std::string& name) -> Rid {
        const auto found = level_textures_.find(name);
        if (found != level_textures_.end()) return found->second;
        Rid texture = R_INVALID_ID;
        std::error_code error;
        for (const char* folder : {"assets/tiles", "assets/sprites", "public/assets/tiles", "public/assets/sprites"}) {
            const auto file = workspace_.root() / folder / (name + ".png");
            if (fs::is_regular_file(file, error)) { texture = Rtexture_create_from_file(file.string().c_str()); break; }
        }
        return level_textures_[name] = texture;
    };
    const float letter_size = std::clamp(cell * 0.6f, 9.0f, 16.0f);
    for (int y = 0; y < level->height; ++y) for (int x = 0; x < level->width; ++x) {
        const char c = level->at(x, y);
        if (c == '.') continue;
        const float px = left + cell * static_cast<float>(x), py = top + cell * static_cast<float>(y);
        if (const auto* tile = level->tile(c)) {
            const auto texture = picture(tile->name);
            if (Rtexture_is_valid(texture)) Rdraw_image(painter, texture, px, py, cell, cell, 1, 1, 1, 1);
            else if (tile->deadly) Rdraw_rect(painter, px, py, cell, cell, 0, danger[0], danger[1], danger[2], 0.55f);
            else if (tile->solid) Rdraw_rect(painter, px, py, cell, cell, 0, ink[0], ink[1], ink[2], 0.42f);
            else Rdraw_rect(painter, px, py, cell, cell, 0, ink[0], ink[1], ink[2], 0.14f);
        } else if (const auto* thing = level->thing(c)) {
            const bool start = thing->what == "start", goal = thing->what == "goal";
            const float* tone = start ? accent : goal ? success : warning;
            const auto texture = start || goal ? R_INVALID_ID : picture(thing->what);
            if (Rtexture_is_valid(texture)) Rdraw_image(painter, texture, px, py, cell, cell, 1, 1, 1, 1);
            else {
                Rdraw_circle(painter, px + cell * 0.5f, py + cell * 0.5f, cell * 0.42f, tone[0], tone[1], tone[2], start || goal ? 0.95f : 0.8f);
                if (cell >= 14.0f) Rdraw_text(painter, R_INVALID_ID, letter_size, px + cell * 0.5f - letter_size * 0.3f, py + cell * 0.5f - letter_size * 0.62f, std::string(1, c).c_str(), 0.05f, 0.07f, 0.07f, 1.0f);
            }
        } else {
            // (a letter the text never names)
            Rdraw_rect_outline(painter, px + 1, py + 1, cell - 2, cell - 2, 2, 1, warning[0], warning[1], warning[2], 0.9f);
        }
    }
    // The playtest's marks: a ring with the number of the problem, larger the more plays ended there.
    int number = 0;
    for (const auto& mark : level_marks_) {
        ++number;
        const float cx = left + cell * (static_cast<float>(mark.x) + 0.5f), cy = top + cell * (static_cast<float>(mark.y) + 0.5f);
        const float radius = std::clamp(cell * 0.7f + static_cast<float>(mark.count) * 0.6f, 10.0f, 34.0f);
        Rdraw_circle(painter, cx, cy, radius, warning[0], warning[1], warning[2], 0.22f);
        Rdraw_circle(painter, cx, cy, 9.0f, warning[0], warning[1], warning[2], 1.0f);
        Rdraw_text(painter, R_INVALID_ID, 11, cx - 3.5f, cy - 7.5f, std::to_string(number).c_str(), 0.05f, 0.05f, 0.05f, 1.0f);
    }
    if (level->inside(level_spot_x_, level_spot_y_)) {
        const float px = left + cell * static_cast<float>(level_spot_x_), py = top + cell * static_cast<float>(level_spot_y_);
        Rdraw_rect_outline(painter, px - 3, py - 3, cell + 6, cell + 6, 4, 2, accent[0], accent[1], accent[2], 1.0f);
    }
    const std::string hint = level_brush_ == 0 ? "Press a cell to point at it · choose a tile on the right to paint" : level_brush_ == '.' ? "Erasing · drag over cells" : "Painting " + std::string(1, level_brush_) + " · drag over cells";
    // (at the foot of the canvas: under the level it sat beneath the numbered marks of the failing checks)
    Rdraw_text(painter, R_INVALID_ID, 11, 22.0f, height - 24.0f, hint.c_str(), ink[0], ink[1], ink[2], 0.5f);
}

int App::level_event(Rid widget, const REvent* event) {
    auto* level = open_level();
    if (!level || level_open_ == "#zones") return R_FALSE;
    const auto touch = [&](float local_x, float local_y) {
        if (level_cell_ <= 0) return;
        const int x = static_cast<int>(std::floor((local_x - level_x_) / level_cell_)), y = static_cast<int>(std::floor((local_y - level_y_) / level_cell_));
        if (!level->inside(x, y)) return;
        if (level_brush_ == 0) {
            if (level_spot_x_ != x || level_spot_y_ != y) level_spot_x_ = x, level_spot_y_ = y, room_painted_.clear();
            return;
        }
        if (level->at(x, y) == level_brush_) return;
        if (set_level_cell(*level, x, y, level_brush_)) level_changed_ = true, Rwidget_invalidate(widget);
    };
    switch (event->type) {
    case R_EVENT_MOUSE_DOWN:
        Rwidget_focus(widget);
        if (event->button != R_MOUSE_LEFT) return R_TRUE;
        level_stroke_ = true, level_changed_ = false;
        touch(event->local_x, event->local_y);
        return R_TRUE;
    case R_EVENT_MOUSE_MOVE:
        if (level_stroke_ && level_brush_ != 0) touch(event->local_x, event->local_y);
        return level_stroke_ ? R_TRUE : R_FALSE;
    case R_EVENT_MOUSE_UP:
    case R_EVENT_MOUSE_LEAVE:
        if (level_stroke_ && level_changed_) save_level(*level);
        level_stroke_ = level_changed_ = false;
        return R_FALSE;
    default: return R_FALSE;
    }
}

// For a game of zones: each zone a card with the levels it is for, set in the order of those levels,
// and a line for every way between two (a zone's "joins", or its neighbour in that order when the
// data says none).
void App::paint_zones(Rid widget, RPainter* painter, float width, float height) {
    float ink[4], accent[4], edge[4], warning[4];
    Rwidget_get_color(widget, R_COLOR_TEXT, &ink[0], &ink[1], &ink[2], &ink[3]);
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    Rwidget_get_color(widget, R_COLOR_BORDER, &edge[0], &edge[1], &edge[2], &edge[3]);
    Rwidget_get_color(widget, R_COLOR_WARNING, &warning[0], &warning[1], &warning[2], &warning[3]);
    struct Zone { std::string id, name, levels; double from = 0; std::vector<std::string> joins; float x = 0, y = 0; };
    std::vector<Zone> zones;
    bool said = false;
    try {
        std::ifstream in(workspace_.root() / "data" / "zones.json");
        const auto data = nlohmann::json::parse(in, nullptr, true, true);
        const auto& list = data.is_array() ? data : data.value("zones", nlohmann::json::array());
        for (const auto& one : list) {
            if (!one.is_object()) continue;
            Zone zone;
            zone.id = one.value("id", std::string());
            zone.name = one.value("name", zone.id);
            if (one.contains("levels") && one["levels"].is_array() && one["levels"].size() >= 2 && one["levels"][0].is_number() && one["levels"][1].is_number()) {
                zone.from = one["levels"][0].get<double>();
                zone.levels = "levels " + std::to_string(one["levels"][0].get<int>()) + " to " + std::to_string(one["levels"][1].get<int>());
            }
            for (const char* field : {"joins", "connects", "exits", "neighbours", "neighbors"})
                if (one.contains(field) && one[field].is_array()) for (const auto& to : one[field]) if (to.is_string()) zone.joins.push_back(to.get<std::string>()), said = true;
            if (!zone.id.empty() && zones.size() < 60) zones.push_back(std::move(zone));
        }
    } catch (const std::exception&) {
        Rdraw_text(painter, R_INVALID_ID, 13, 28, 28, "data/zones.json could not be read", warning[0], warning[1], warning[2], 1.0f);
        return;
    }
    if (zones.empty()) return;
    std::stable_sort(zones.begin(), zones.end(), [](const Zone& a, const Zone& b) { return a.from < b.from; });
    const float card_w = 190.0f, card_h = 64.0f, gap_x = 56.0f, gap_y = 44.0f;
    const int columns = std::max(1, static_cast<int>((width - 56.0f + gap_x) / (card_w + gap_x)));
    const int rows = (static_cast<int>(zones.size()) + columns - 1) / columns;
    const float total_w = static_cast<float>(std::min<int>(columns, static_cast<int>(zones.size()))) * (card_w + gap_x) - gap_x;
    const float total_h = static_cast<float>(rows) * (card_h + gap_y) - gap_y;
    const float left = std::max(28.0f, (width - total_w) * 0.5f), top = std::max(28.0f, (height - total_h) * 0.5f);
    for (size_t i = 0; i < zones.size(); ++i) {
        const int row = static_cast<int>(i) / columns;
        int column = static_cast<int>(i) % columns;
        if (row % 2 == 1) column = columns - 1 - column;   // (the way winds back, so neighbours stay beside each other)
        zones[i].x = left + static_cast<float>(column) * (card_w + gap_x);
        zones[i].y = top + static_cast<float>(row) * (card_h + gap_y);
    }
    const auto find = [&](const std::string& id) -> const Zone* { for (const auto& zone : zones) if (zone.id == id) return &zone; return nullptr; };
    const auto way = [&](const Zone& a, const Zone& b, float alpha) {
        Rdraw_line(painter, a.x + card_w * 0.5f, a.y + card_h * 0.5f, b.x + card_w * 0.5f, b.y + card_h * 0.5f, 2.0f, accent[0], accent[1], accent[2], alpha);
    };
    if (said) { for (const auto& zone : zones) for (const auto& to : zone.joins) if (const auto* other = find(to)) way(zone, *other, 0.7f); }
    else for (size_t i = 1; i < zones.size(); ++i) way(zones[i - 1], zones[i], 0.35f);
    for (const auto& zone : zones) {
        Rdraw_rect(painter, zone.x, zone.y, card_w, card_h, 12, 0.07f, 0.09f, 0.09f, 1.0f);
        Rdraw_rect(painter, zone.x, zone.y, card_w, card_h, 12, ink[0], ink[1], ink[2], 0.05f);
        Rdraw_rect_outline(painter, zone.x, zone.y, card_w, card_h, 12, 1, edge[0], edge[1], edge[2], edge[3]);
        Rdraw_text(painter, R_INVALID_ID, 14, zone.x + 14, zone.y + 12, zone.name.c_str(), ink[0], ink[1], ink[2], 1.0f);
        Rdraw_text(painter, R_INVALID_ID, 11, zone.x + 14, zone.y + 36, (zone.levels.empty() ? zone.id : zone.levels).c_str(), ink[0], ink[1], ink[2], 0.6f);
        for (const auto& to : zone.joins) if (!find(to)) Rdraw_text(painter, R_INVALID_ID, 11, zone.x + 14, zone.y + card_h + 4, ("leads to " + to + ", which is not there").c_str(), warning[0], warning[1], warning[2], 1.0f);
    }
    if (!said) Rdraw_text(painter, R_INVALID_ID, 11, left, top + total_h + 18, "No zone says where it leads yet: they are set in the order of their levels.", ink[0], ink[1], ink[2], 0.5f);
}

} // namespace stellar
