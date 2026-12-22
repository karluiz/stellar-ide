// Story (Nebula): the words of a game with words are text under story/ (core/story), one scene a
// file. The room is offered only when the game has words. It shows the scenes as a branch map and
// each one as a script, the characters as sheets the narrative designer writes to, and checks them
// the way a player meets them: a scene nobody reaches, a choice that leads nowhere, a voice that
// drifts from its sheet, a path too long for the session the Bible promises, words left in the code.
#include "app.hpp"
#include "controls.hpp"

#include <cmath>

namespace stellar {

namespace fs = std::filesystem;

namespace {
std::string stamp_of(const fs::path& file) {
    std::error_code error;
    const auto time = fs::last_write_time(file, error);
    return error ? std::string("-") : std::to_string(static_cast<long long>(time.time_since_epoch().count()));
}
// "five minutes", "15 min", "an hour": the minutes of one sitting; 0 when the Bible says none.
double session_minutes(std::string words) {
    for (auto& c : words) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    double number = 0;
    if (const auto at = words.find_first_of("0123456789"); at != std::string::npos) number = std::atof(words.c_str() + at);
    else {
        static const std::pair<const char*, double> named[] = {{"fifteen", 15}, {"twenty", 20}, {"thirty", 30}, {"forty", 40}, {"sixty", 60}, {"ten", 10}, {"one", 1}, {"two", 2}, {"three", 3},
                                                               {"four", 4}, {"five", 5}, {"six", 6}, {"seven", 7}, {"eight", 8}, {"nine", 9}, {"an hour", 1}, {"a minute", 1}, {"half", 0.5}};
        for (const auto& [name, value] : named) if (words.find(name) != std::string::npos) { number = value; break; }
    }
    if (words.find("hour") != std::string::npos) number *= 60;
    return number;
}
} // namespace

void App::load_story() {
    const auto root = workspace_.root();
    std::string signature = root.string() + "|" + stamp_of(story_folder(root) / "characters.json") + "|" + stamp_of(root / "notes" / "studio-bible.md");
    for (const auto& file : story_files(root)) signature += "|" + file.string() + stamp_of(file);
    if (signature == story_signature_) return;
    story_signature_ = signature;
    story_ = read_whole_story(root);
    story_graph_ = story_graph(story_);
    story_strings_ = story_strings_in_code(root);
    story_checks_ = check_story(story_, session_minutes(read_studio_bible(root).session), story_strings_);
    if (story_open_.empty() || (story_open_.front() != '#' && !story_.scene(story_open_))) story_open_ = "#map";
    room_painted_.clear();
}

StoryContext App::story_context() {
    StoryContext context;
    if (!room_shown(Room::Story)) return context;
    std::error_code error;
    context.folder = fs::relative(story_.folder, workspace_.root(), error).generic_string();
    if (context.folder.empty()) context.folder = "story";
    if (!story_open_.empty() && story_open_.front() != '#') context.scene = story_open_;
    for (const auto& check : story_checks_) if (!check.passes) context.failing += "- " + check.title + ": " + check.words + "\n";
    return context;
}

void App::fill_story() {
    std::string key = "S|" + story_signature_ + "|" + story_open_ + "|" + std::to_string(theme_index_);
    if (key == room_painted_) return;
    room_painted_ = key;
    room_presses_.clear();
    const auto root = workspace_.root();
    const bool map = story_open_ == "#map", cast = story_open_ == "#cast";
    const auto* scene = map || cast ? nullptr : story_.scene(story_open_);
    const int failing = story_checks_failing(story_checks_);
    const int words = story_word_count(story_);

    Rlabel_set_text(id("place.rail.title"), "Story");
    Rlabel_set_text(id("place.count"), story_.scenes.empty() ? "" : std::to_string(story_.scenes.size()).c_str());
    Rwidget_set_visibility(id("place.empty"), R_COLLAPSED);
    Rwidget_set_visibility(id("place.canvas"), map ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("place.scroll"), map ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_accessible_name(id("place.canvas"), "The branch map: every scene and where its choices lead; press one to read it");

    const auto new_scene = [this] {
        const auto root = workspace_.root();
        try {
            const auto name = story_file_name(root, "New scene");
            fs::create_directories(story_folder(root));
            write_file(story_folder(root) / (name + ".story"), new_story_text("New scene"));
            story_open_ = name, story_signature_.clear(), room_checked_ = {};
            open_code_file(story_folder(root) / (name + ".story"), 0);
        } catch (const std::exception& problem) { set_status(std::string("The scene could not be made: ") + problem.what()); }
    };

    const auto list = id("place.list");
    Rwidget_clear_children(list);
    room_row(list, "Branch map", "", map, false, [this] { story_open_ = "#map", room_painted_.clear(); }, "Every scene and where its choices lead");
    room_row(list, "Characters", story_.characters.empty() ? "" : std::to_string(story_.characters.size()), cast, false, [this] { story_open_ = "#cast", room_painted_.clear(); }, "The sheets the lines are written to");
    if (!story_.scenes.empty()) Rslot_set_padding(room_words(list, "Scenes", "section", 11.0f), 8, 10, 8, 2);
    for (const auto& one : story_.scenes) {
        const auto* node = story_graph_.node(one.id);
        const bool lost = node && !node->reachable;
        const std::string id_of = one.id;
        room_row(list, one.title.empty() ? one.id : one.title, !one.problems.empty() ? std::to_string(one.problems.size()) : lost ? "not reached" : std::to_string(story_word_count(one)) + " words",
                 one.id == story_open_, !one.problems.empty() || lost, [this, id_of] { story_open_ = id_of, room_painted_.clear(); }, "story/" + one.file.filename().string());
    }
    const auto foot = id("place.rail.foot");
    Rwidget_clear_children(foot);
    Rslot_set_halign(room_button(foot, "New scene", new_scene, "A scene to write: its text opens"), R_HALIGN_FILL);

    const auto bar = id("place.bar");
    Rwidget_clear_children(bar);
    const auto side = id("place.side.box");
    Rwidget_clear_children(side);
    fill_crew_work(id("place.crew"), "story");
    Rwidget_clear_children(id("place.empty.bar"));
    Rwidget_set_visibility(id("place.rail"), R_VISIBLE), Rwidget_set_visibility(id("place.rail.line"), R_VISIBLE);
    Rwidget_set_visibility(id("place.side"), R_VISIBLE), Rwidget_set_visibility(id("place.side.line"), R_VISIBLE);
    const auto page = id("place.page");
    Rwidget_clear_children(page);

    room_button(bar, "Pack", [this] {
        const auto problem = export_story(workspace_.root(), story_);
        set_status(problem.empty() ? "Packed: story/story.json is the one file the game loads" : problem);
        story_signature_.clear(), room_checked_ = {};
    }, "Write the one file the game loads (story/story.json) from the scenes");
    if (scene) room_button(bar, "Text", [this, file = story_.folder / scene->file.filename()] { open_code_file(file, 0); }, "Open the scene's text");
    if (cast) room_button(bar, "Text", [this] { open_code_file(story_folder(workspace_.root()) / "characters.json", 0); }, "Open story/characters.json");

    if (story_.scenes.empty()) {
        Rlabel_set_text(id("place.title"), "Story");
        Rlabel_set_text(id("place.meta"), "");
        Rlabel_set_text(id("place.line"), "The game's words, and where each choice leads");
        room_empty("No scenes yet", "A scene is text in story/: who speaks, the line, the choices and where each leads. Describe one below for the narrative designer, or write the first yourself.");
        room_button(id("place.empty.bar"), "New scene", new_scene, "", 1);
        return;
    }
    Rlabel_set_text(id("place.title"), map ? "Branch map" : cast ? "Characters" : (scene->title.empty() ? scene->id : scene->title).c_str());
    const int minutes = static_cast<int>(std::ceil(story_reading_minutes(story_longest_words(story_))));
    Rlabel_set_text(id("place.meta"), map || cast ? (std::to_string(story_.scenes.size()) + " scenes · " + std::to_string(words) + " words · about " + std::to_string(minutes) + " min the longest way").c_str()
                                                  : (std::to_string(scene->line_count()) + " lines · " + std::to_string(scene->choice_count()) + " choices · " + std::to_string(story_word_count(*scene)) + " words").c_str());
    Rlabel_set_text(id("place.line"), ((failing ? std::to_string(failing) + (failing == 1 ? " check fails · " : " checks fail · ") : std::string()) + (scene ? "story/" + scene->file.filename().string() : map ? "Press a scene to read it" : "story/characters.json")
                                        + (story_export_stale(root) ? " · the game's file is older than the scenes" : "")).c_str());

    if (scene) {
        // The script: who speaks beside what is said; a choice is a card with what follows and where it leads.
        const auto line = [&](Rid parent, const StoryLine& said) {
            const auto row = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 14);
            Rslot_set_halign(row, R_HALIGN_FILL);
            const auto who = room_words(row, said.speaker, nullptr, 13.0f);
            Rwidget_set_size(who, 110.0f, -1.0f);
            Rlabel_set_ellipsis(who, R_TRUE);
            Rslot_set_valign(who, R_VALIGN_TOP);
            const auto* sheet = said.speaker.empty() ? nullptr : story_.character(said.speaker);
            Rwidget_set_color_role(who, R_COLOR_TEXT, sheet ? R_COLOR_ACCENT : R_COLOR_WARNING, 1.0f);
            if (!said.speaker.empty() && !sheet) Rwidget_set_tooltip(who, (said.speaker + " has no sheet in story/characters.json").c_str());
            const auto column = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(column, 2);
            Rslot_set_fill(column, 1.0f);
            room_words(column, said.words, said.speaker.empty() ? "muted" : nullptr, 15.0f, true);
            if (sheet) for (const auto& why : story_voice_breaks(*sheet, said.words)) Rwidget_set_color_role(room_words(column, "Off their sheet: " + why, nullptr, 12.0f, true), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        };
        const auto leads = [&](Rid parent, const std::string& to) {
            const bool end = to == "end", there = end || story_.scene(to) != nullptr;
            if (to.empty()) return;
            if (!there) { Rwidget_set_color_role(room_words(parent, "→ " + to + ", which is not a scene", nullptr, 13.0f), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f); return; }
            if (end) { room_words(parent, "→ the end", "muted", 13.0f); return; }
            const auto* other = story_.scene(to);
            Rslot_set_halign(room_button(parent, "→ " + (other->title.empty() ? to : other->title), [this, to] { story_open_ = to, room_painted_.clear(); }, "Read this scene", 2), R_HALIGN_LEFT);
        };
        for (const auto& problem : scene->problems) Rwidget_set_color_role(room_words(page, problem, nullptr, 13.0f, true), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        if (scene->start) Rwidget_set_color_role(room_words(page, "The story begins here", nullptr, 12.0f), R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
        for (const auto& beat : scene->beats) {
            if (beat.kind == StoryBeatKind::Line) { line(page, beat.line); continue; }
            const auto card = Rwidget_add_child(page, Rwidget_create(R_WIDGET_BORDER));
            Rborder_set_padding(card, 14, 10, 14, 10);
            Rborder_set_corner_radius(card, 12, 12, 12, 12);
            Rborder_set_outline_role(card, 1, R_COLOR_BORDER, 1.0f);
            Rslot_set_halign(card, R_HALIGN_FILL);
            Rslot_set_padding(card, 124, 0, 0, 0);
            const auto inner = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(inner, 8);
            room_words(inner, "Choice: " + beat.choice.label, nullptr, 14.0f, true);
            for (const auto& said : beat.choice.lines) line(inner, said);
            if (beat.choice.leads.empty() && scene->next.empty()) Rwidget_set_color_role(room_words(inner, "Leads nowhere", nullptr, 13.0f), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
            else leads(inner, beat.choice.leads.empty() ? scene->next : beat.choice.leads);
        }
        if (!scene->next.empty()) leads(page, scene->next);
    } else if (cast) {
        if (!story_.characters_problem.empty()) Rwidget_set_color_role(room_words(page, story_.characters_problem, nullptr, 13.0f, true), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        if (story_.characters.empty()) room_words(page, "No sheets yet. A sheet says a character's name, what they want, how they speak and the sprite that shows them (story/characters.json). Ask the narrative designer below: /story character and a name.", "muted", 14.0f, true);
        for (const auto& one : story_.characters) {
            const auto card = Rwidget_add_child(page, Rwidget_create(R_WIDGET_BORDER));
            Rborder_set_padding(card, 16, 14, 16, 14);
            Rborder_set_corner_radius(card, 12, 12, 12, 12);
            Rwidget_set_color_role(card, R_COLOR_PANEL, R_COLOR_CONTROL, 0.5f);
            Rslot_set_halign(card, R_HALIGN_FILL);
            const auto inner = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(inner, 6);
            Rlabel_set_font(room_words(inner, one.name, nullptr, 18.0f), display_font());
            const auto fact = [&](const char* name, const std::string& value) {
                if (value.empty()) return;
                const auto row = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_HBOX));
                Rpanel_set_spacing(row, 12);
                Rwidget_set_size(room_words(row, name, "muted", 12.0f), 70.0f, -1.0f);
                Rslot_set_fill(room_words(row, value, nullptr, 13.0f, true), 1.0f);
            };
            fact("Wants", one.wants);
            fact("Speaks", one.speaks);
            fact("Sprite", one.sprite);
        }
        const auto without = story_speakers_without_sheet(story_);
        if (!without.empty()) {
            std::string names;
            for (const auto& name : without) names += (names.empty() ? "" : ", ") + name;
            Rwidget_set_color_role(room_words(page, "They speak and have no sheet: " + names, nullptr, 13.0f, true), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        }
    }

    // The checks: failing first. A failing one opens its scene and writes its fix below.
    {
        const auto lines = room_section("Checks", failing ? std::to_string(failing) + " failing" : "all pass");
        for (int pass = 0; pass < 2; ++pass) for (const auto& check : story_checks_) {
            if (check.passes != (pass == 1)) continue;
            room_check(lines, check.passes, check.title, check.words, [this, id_of = check.id, title = check.title, scene_of = check.scene] {
                if (!scene_of.empty() && story_.scene(scene_of)) story_open_ = scene_of;
                Rtext_editor_set_text(id("place.prompt"), (id_of == "strings" ? std::string("/story strings") : id_of == "voices" ? std::string("/story voice") : id_of == "length" ? std::string("/story trim") : "/story fix " + title).c_str());
                Rwidget_focus(id("place.prompt"));
                room_painted_.clear();
            });
        }
    }
    if (story_strings_.scanned && story_strings_.count > 0) {
        const auto lines = room_section("Words still in the code", std::to_string(story_strings_.count));
        for (size_t i = 0; i < story_strings_.examples.size() && i < 4; ++i) room_words(lines, story_strings_.examples[i], "muted", 12.0f, true);
        room_words(lines, "Out of the code and into story/, a second language is a file and not a rewrite.", "muted", 12.0f, true);
    }
    Rwidget_invalidate(id("place.canvas"));
}

// The branch map: a card a scene, set by how far it is from the start; a line for every way out, the
// choice's words on it. A scene nobody reaches is dimmed and says so; a way to no scene is a warning.
void App::paint_story_map(Rid widget, RPainter* painter, float width, float height) {
    story_hits_.clear();
    if (story_open_ != "#map" || story_graph_.nodes.empty()) return;
    float ink[4], accent[4], edge[4], warning[4], success[4];
    Rwidget_get_color(widget, R_COLOR_TEXT, &ink[0], &ink[1], &ink[2], &ink[3]);
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    Rwidget_get_color(widget, R_COLOR_BORDER, &edge[0], &edge[1], &edge[2], &edge[3]);
    Rwidget_get_color(widget, R_COLOR_WARNING, &warning[0], &warning[1], &warning[2], &warning[3]);
    Rwidget_get_color(widget, R_COLOR_SUCCESS, &success[0], &success[1], &success[2], &success[3]);
    const int columns = std::max(1, story_graph_.columns), rows = std::max(1, story_graph_.rows);
    const float card_w = std::clamp((width - 56.0f) / static_cast<float>(columns) - 50.0f, 110.0f, 200.0f), card_h = 58.0f;
    const float step_x = card_w + 50.0f, step_y = std::clamp((height - 56.0f) / static_cast<float>(rows), card_h + 16.0f, card_h + 60.0f);
    const float left = std::max(28.0f, (width - (step_x * static_cast<float>(columns) - 50.0f)) * 0.5f), top = std::max(28.0f, (height - (step_y * static_cast<float>(rows) - (step_y - card_h))) * 0.5f);
    const auto place = [&](const StoryNode& node, float& x, float& y) { x = left + step_x * static_cast<float>(node.column), y = top + step_y * static_cast<float>(node.row); };
    // The words of a way are drawn after every line, each on a small plate of the page's colour: no line runs through them.
    struct WayWords { std::string words; float x, y; };
    std::vector<WayWords> labels;
    for (const auto& edge_of : story_graph_.edges) {
        const auto* from = story_graph_.node(edge_of.from);
        if (!from) continue;
        float ax, ay;
        place(*from, ax, ay);
        const auto* to = edge_of.broken ? nullptr : story_graph_.node(edge_of.to);
        float bx = ax + step_x, by = ay;
        if (to) place(*to, bx, by);
        const float* tone = edge_of.broken ? warning : accent;
        const float x0 = ax + card_w, y0 = ay + card_h * 0.5f, x1 = to ? bx : ax + card_w + 34.0f, y1 = by + card_h * 0.5f;
        Rdraw_line(painter, x0, y0, x1, y1, 1.6f, tone[0], tone[1], tone[2], edge_of.broken ? 0.95f : 0.55f);
        Rdraw_circle(painter, x1, y1, 3.0f, tone[0], tone[1], tone[2], 1.0f);
        std::string label = edge_of.broken ? edge_of.to + "?" : edge_of.label;
        if (label.size() > 22) label = label.substr(0, 20) + "…";
        if (edge_of.broken) Rdraw_text(painter, R_INVALID_ID, 11, x1 + 8.0f, y1 - 7.0f, (edge_of.to + " is not a scene").c_str(), tone[0], tone[1], tone[2], 1.0f);
        else if (!label.empty()) labels.push_back({label, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f - 14.0f});
    }
    {
        float page[4];
        Rwidget_get_color(widget, R_COLOR_WINDOW, &page[0], &page[1], &page[2], &page[3]);
        for (const auto& one : labels) {
            const float wide = static_cast<float>(one.words.size()) * 5.2f + 10.0f;
            Rdraw_rect(painter, one.x - wide * 0.5f, one.y - 2.0f, wide, 15.0f, 5, page[0], page[1], page[2], 1.0f);
            Rdraw_text(painter, R_INVALID_ID, 10, one.x - wide * 0.5f + 5.0f, one.y, one.words.c_str(), accent[0], accent[1], accent[2], 0.95f);
        }
    }
    for (const auto& node : story_graph_.nodes) {
        float x, y;
        place(node, x, y);
        const float alpha = node.reachable || node.end ? 1.0f : 0.5f;
        Rdraw_rect(painter, x, y, card_w, card_h, 12, 0.07f, 0.09f, 0.09f, 1.0f);
        Rdraw_rect(painter, x, y, card_w, card_h, 12, ink[0], ink[1], ink[2], 0.05f);
        const float* rim = node.start ? accent : node.end ? success : edge;
        Rdraw_rect_outline(painter, x, y, card_w, card_h, 12, node.start || node.end ? 1.5f : 1.0f, rim[0], rim[1], rim[2], node.start || node.end ? 1.0f : edge[3]);
        std::string title = node.end ? "The end" : node.title.empty() ? node.id : node.title;
        const size_t fits = static_cast<size_t>((card_w - 24.0f) / 7.4f);
        if (title.size() > fits) title = title.substr(0, fits > 1 ? fits - 1 : 1) + "…";
        Rdraw_text(painter, R_INVALID_ID, 13, x + 12, y + 10, title.c_str(), ink[0], ink[1], ink[2], alpha);
        const std::string under = node.end ? "where a way out says end" : !node.reachable ? "nobody reaches it" : node.start ? "start · " + std::to_string(node.words) + " words" : std::to_string(node.words) + " words";
        const float* tone = !node.end && !node.reachable ? warning : ink;
        Rdraw_text(painter, R_INVALID_ID, 11, x + 12, y + 33, under.c_str(), tone[0], tone[1], tone[2], !node.end && !node.reachable ? 1.0f : 0.6f);
        if (!node.end) story_hits_.push_back({x, y, card_w, card_h, node.id});
    }
}

} // namespace stellar
