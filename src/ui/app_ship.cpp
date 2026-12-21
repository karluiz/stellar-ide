// Ship (Nebula): the door out. Ready to show is a list Stellar checks from the game's own files and
// from what it said while it ran; the package is the zip a web host takes, made on this computer
// (Stellar publishes nowhere: it says where the file is and what to do with it); the store page is
// the name, the line, three photographs from the builds and the words; and a friend's notes come
// back as Your call cards. The game's own interface and who can play it are checked here too.
#include "app.hpp"
#include "controls.hpp"

#include <cmath>

namespace stellar {

namespace fs = std::filesystem;

void App::fill_ship() {
    const auto root = workspace_.root();
    ship_page_ = read_store_page(root, project_store_.name);
    ship_notes_ = read_friend_notes(root);
    interface_scan_ = scan_interface(root);
    const auto lock = read_style_lock(root);
    const auto confusions = palette_confusions(lock.palette);
    const int failing = ship_checks_failing(ship_checks_), unknown = ship_checks_unknown(ship_checks_);
    std::string key = "P|" + ship_open_ + "|" + std::to_string(theme_index_) + "|" + ship_package_.zip.string() + ship_package_.error + "|" + ship_page_.name + ship_page_.line + ship_page_.words + ship_page_.trailer
                      + "|" + std::to_string(ship_notes_.size()) + "|" + std::to_string(interface_scan_.families.size()) + std::to_string(interface_scan_.smallest_px) + "|" + std::to_string(interface_scan_.hud_texts) + "." + std::to_string(interface_scan_.hud_close.size()) + "|" + std::to_string(confusions.size());
    for (const auto& check : ship_checks_) key += "|" + check.id + (check.passes ? "1" : check.unknown ? "?" : "0") + check.words;
    for (const auto& picture : ship_page_.pictures) key += "|" + picture;
    if (key == room_painted_) return;
    room_painted_ = key;
    room_presses_.clear();

    Rlabel_set_text(id("place.rail.title"), "Ship");
    Rlabel_set_text(id("place.count"), "");
    Rwidget_set_visibility(id("place.empty"), R_COLLAPSED);
    Rwidget_set_visibility(id("place.canvas"), R_COLLAPSED);
    Rwidget_set_visibility(id("place.scroll"), R_VISIBLE);
    Rwidget_set_visibility(id("place.rail"), R_VISIBLE), Rwidget_set_visibility(id("place.rail.line"), R_VISIBLE);
    Rwidget_set_visibility(id("place.side"), R_VISIBLE), Rwidget_set_visibility(id("place.side.line"), R_VISIBLE);

    const auto ask = [this](const std::string& words) {
        Rtext_editor_set_text(id("place.prompt"), words.c_str());
        Rwidget_focus(id("place.prompt"));
    };
    const auto open = [this](const char* what) { return [this, what] { ship_open_ = what, room_painted_.clear(); }; };
    const auto list = id("place.list");
    Rwidget_clear_children(list);
    const int closed = failing - unknown;
    room_row(list, "Ready to show", closed > 0 ? std::to_string(closed) + " open" : unknown ? std::to_string(unknown) + " to measure" : "ready", ship_open_ == "ready", closed > 0, open("ready"), "The list a game passes before someone else plays it");
    room_row(list, "Package", ship_package_.zip.empty() ? "" : "made", ship_open_ == "package", false, open("package"), "The zip a web host takes, made on this computer");
    room_row(list, "Store page", ship_page_.known ? "written" : "", ship_open_ == "page", false, open("page"), "The name, the line, three photographs and the words");
    room_row(list, "A friend's notes", ship_notes_.empty() ? "" : std::to_string(ship_notes_.size()), ship_open_ == "notes", false, open("notes"), "What someone who played it said, as calls for you");
    Rwidget_clear_children(id("place.rail.foot"));
    const auto bar = id("place.bar");
    Rwidget_clear_children(bar);
    const auto side = id("place.side.box");
    Rwidget_clear_children(side);
    fill_crew_work(id("place.crew"), "ship");
    const auto page = id("place.page");
    Rwidget_clear_children(page);
    const auto title = [&](const std::string& words, const std::string& under) {
        // (the page's header already says its name: it is not said again as a heading under it)
        const char* named = Rlabel_get_text(id("place.title"));
        if (!named || words != named) Rlabel_set_font(room_words(page, words, "title display", 24.0f), display_font());
        if (!under.empty()) room_words(page, under, "muted", 14.0f, true);
    };
    const auto card = [&]() {
        const auto border = Rwidget_add_child(page, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_padding(border, 16, 14, 16, 14);
        Rborder_set_corner_radius(border, 12, 12, 12, 12);
        Rwidget_set_color_role(border, R_COLOR_PANEL, R_COLOR_CONTROL, 0.5f);
        Rslot_set_halign(border, R_HALIGN_FILL);
        Rwidget_set_max_size(border, 860.0f, -1.0f);
        const auto inner = Rwidget_add_child(border, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(inner, 8);
        return inner;
    };

    if (ship_open_ == "ready") {
        Rlabel_set_text(id("place.title"), "Ready to show");
        Rlabel_set_text(id("place.meta"), (std::to_string(static_cast<int>(ship_checks_.size()) - failing) + " of " + std::to_string(ship_checks_.size()) + " pass").c_str());
        Rlabel_set_text(id("place.line"), closed > 0 ? "What still stands between the game and someone else playing it" : unknown ? "Nothing fails. Play the game on the Stage so Stellar can measure the rest." : "Every check passes: make the package");
        title("Ready to show", "Each line is read from the game's files, or from what the game said while it ran on the Stage. A failing one writes its fix in the line below.");
        const auto group = card();
        for (int pass = 0; pass < 3; ++pass) for (const auto& check : ship_checks_) {
            const int kind = check.passes ? 2 : check.unknown ? 1 : 0;
            if (kind != pass) continue;
            room_check(group, check.passes, check.title, check.words, [ask, fix = check.fix] { if (!fix.empty()) ask(fix); }, check.unknown);
        }
        // The game's own interface, and who can play it (what no other check reads).
        title("The game's interface, and who can play it", "The menus, the HUD and the font are pictures and words too.");
        const auto access = card();
        std::string families;
        for (const auto& family : interface_scan_.families) families += (families.empty() ? "" : ", ") + family.name;
        room_check(access, !interface_scan_.many_families, "One font family", interface_scan_.families.empty() ? "The code names no font yet" : interface_scan_.many_families ? "It uses " + families + ": one family reads as one game" : families,
                   [ask, families] { ask("The game uses several font families (" + families + "). Keep one, the one the Studio Bible's look asks for, everywhere."); });
        const int scale = std::max(1, lock.scale);
        const std::string smallest = interface_scan_.smallest_px > 0 ? std::to_string(static_cast<int>(std::lround(interface_scan_.smallest_px))) + " px in " + interface_scan_.smallest_place : std::string();
        room_check(access, !interface_scan_.small_text, "Text large enough", smallest.empty() ? "The code names no text size yet" : interface_scan_.small_text ? "The smallest text is " + smallest + ": under 12 px it is not read" : "The smallest text is " + smallest
                   + (scale > 1 ? ", shown " + std::to_string(scale) + " times larger" : ""), [ask, smallest] { ask("The game's smallest text is " + smallest + ". Make no text smaller than 12 px at the size the game is shown."); });
        {
            const auto& scan = interface_scan_;
            const std::string view = scan.view_w > 0 ? std::to_string(scan.view_w) + " × " + std::to_string(scan.view_h) : std::string();
            const int safe = static_cast<int>(std::lround(scan.safe_px));
            std::string close;
            for (size_t i = 0; i < scan.hud_close.size() && i < 3; ++i) close += (close.empty() ? "" : "; ") + scan.hud_close[i].place + (scan.hud_close[i].edge == "outside the picture" ? " is " : " is at ") + scan.hud_close[i].edge;
            if (scan.hud_close.size() > 3) close += "; and " + std::to_string(scan.hud_close.size() - 3) + " more";
            std::string all;
            for (const auto& one : scan.hud_close) all += (all.empty() ? "" : "; ") + one.place + " (" + std::to_string(static_cast<int>(one.x)) + ", " + std::to_string(static_cast<int>(one.y)) + ": " + one.edge + ")";
            room_check(access, scan.hud_close.empty(), "The HUD inside the safe area",
                       scan.hud_texts == 0 ? "The code draws no words at a place it says in numbers, so there is nothing to measure"
                       : scan.hud_close.empty() ? std::to_string(scan.hud_texts) + (scan.hud_texts == 1 ? " word stands " : " words stand ") + std::to_string(safe) + " px or more inside the picture" + (view.empty() ? " (its size is not said, so only the left and top are judged)" : " of " + view)
                       : close + ": a screen can cut what is nearer than " + std::to_string(safe) + " px to the rim",
                       [ask, all, safe, view] { ask("The game's HUD has words too near the rim of the picture" + (view.empty() ? std::string() : " (" + view + ")") + ": " + all + ". Keep every word of the HUD at least " + std::to_string(safe) + " px inside every edge, counting the width of the words themselves, and keep the HUD's places in one spot of the code."); });
        }
        room_check(access, confusions.empty(), "Colours a colour-blind player can tell apart", !lock.known ? "No palette yet (style-lock.json)" : confusions.empty() ? "No two colours of the palette fall together" :
                   std::to_string(confusions.size()) + (confusions.size() == 1 ? " pair falls" : " pairs fall") + " together: see them beside this list", [ask, confusions] {
                       std::string pairs;
                       for (const auto& pair : confusions) pairs += (pairs.empty() ? "" : "; ") + pair.a_name + " and " + pair.b_name;
                       ask("/look improve: a colour-blind player cannot tell these palette colours apart: " + pairs + ". Where the game tells two things apart by these colours alone, add a shape, a pattern or a brighter value.");
                   });
        // Ways to play that the genre can make matter: asked of the person, as a call.
        const auto offer = [&](const ShipFound& found, const char* name, const std::string& question, const std::string& why, const std::string& yes, const std::string& effect) {
            const bool there = found.found;
            room_check(access, there, name, there ? "The game has it (" + found.place() + ")" : "Not in the game: press to make it your call on the Stage", [this, question, why, yes, effect] {
                Decision one;
                one.question = question;
                one.why = why;
                one.options = {{yes, effect, true, false}, {"Not for this game", "It stays as it is", false, true}};
                try {
                    set_status(offer_decision(workspace_.root(), one) ? "It is your call now: answer it on the Stage" : "That call is already on the Stage");
                    direction_checked_ = {};
                } catch (const std::exception& problem) { set_status(problem.what()); }
            });
        };
        offer(interface_scan_.keys, "Keys that can be changed", "Should players be able to change the keys?", "Not every hand reaches the same keys", "Let them change the keys", "A settings screen where each action takes a new key");
        offer(interface_scan_.text_size, "Text that can be made larger", "Should players be able to make the text larger?", "Small text shuts out players who read with difficulty", "Add a larger text size", "A setting that makes every text half as large again");
        offer(interface_scan_.no_pressure, "A way to play without time pressure", "Should there be a way to play without time pressure?", "A timer shuts out players who need longer", "Add a mode without the clock", "The same game, with the timers off");

        // Beside the list: the palette as a colour-blind player sees it, the weight, the credits.
        if (lock.known && !lock.palette.empty()) {
            const auto lines = room_section("The palette, three ways", confusions.empty() ? "tells apart" : std::to_string(confusions.size()) + " fall together");
            const auto strip = Rwidget_add_child(lines, Rwidget_create(R_WIDGET_CUSTOM));
            Rwidget_set_size(strip, -1.0f, 92.0f);
            Rslot_set_halign(strip, R_HALIGN_FILL);
            Rwidget_set_accessible_name(strip, "The palette as most players see it, without green cones, and without red ones");
            Rcustom_set_paint_callback(strip, [](Rid widget, RPainter* painter, float width, float, void* user) {
                auto& app = *static_cast<App*>(user);
                const auto palette = read_style_lock(app.workspace_.root()).palette;
                float ink[4];
                Rwidget_get_color(widget, R_COLOR_TEXT, &ink[0], &ink[1], &ink[2], &ink[3]);
                const char* names[] = {"As most see it", "Without green cones", "Without red cones"};
                const size_t count = std::min<size_t>(palette.size(), 12);
                const float label = 118.0f, each = count ? std::min(26.0f, (width - label) / static_cast<float>(count)) : 0.0f;
                for (int row = 0; row < 3; ++row) {
                    const float y = static_cast<float>(row) * 30.0f + 2.0f;
                    Rdraw_text(painter, R_INVALID_ID, 11, 0, y + 5, names[row], ink[0], ink[1], ink[2], 0.65f);
                    for (size_t i = 0; i < count; ++i) {
                        const auto colour = row == 0 ? palette[i] : row == 1 ? as_deuteranopia(palette[i]) : as_protanopia(palette[i]);
                        Rdraw_rect(painter, label + static_cast<float>(i) * each, y, each - 3.0f, 22.0f, 5, colour.r / 255.0f, colour.g / 255.0f, colour.b / 255.0f, 1.0f);
                    }
                }
            }, this);
            for (size_t i = 0; i < confusions.size() && i < 4; ++i)
                Rwidget_set_color_role(room_words(lines, confusions[i].a_name + " and " + confusions[i].b_name + (confusions[i].deutan && confusions[i].protan ? ": both kinds" : confusions[i].deutan ? ": without green cones" : ": without red cones"), nullptr, 12.0f, true), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        }
        {
            const auto& weight = ship_facts_.weight;
            const auto lines = room_section("What it weighs", weight.folder.empty() ? "" : weight_words(weight.bytes));
            if (weight.folder.empty()) room_words(lines, "Nothing ships yet: the game has no index.html a web host could take.", "muted", 12.0f, true);
            else room_words(lines, std::to_string(weight.files) + " files from " + (weight.folder == "." ? std::string("the game's folder") : weight.folder + "/") + ", against " + weight_words(weight.budget) + " for a game played in the browser.", "muted", 12.0f, true);
            for (const auto& file : weight.heaviest) room_row(lines, fs::path(file.place).filename().string(), weight_words(file.bytes), false, false, [this, place = file.place] { open_code_file(workspace_.root() / place, 0); }, file.place);
        }
        {
            const auto& credits = ship_facts_.credits;
            const auto lines = room_section("Credits", credits.missing ? std::to_string(credits.missing) + " missing" : credits.assets.empty() ? "" : "all credited");
            int shown = 0;
            for (const auto& asset : credits.assets) if (!asset.credited && shown++ < 5) Rwidget_set_color_role(room_words(lines, asset.place, nullptr, 12.0f, true), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
            if (credits.assets.empty()) room_words(lines, "The game has no pictures or sounds to credit yet.", "muted", 12.0f, true);
            else if (!credits.missing) room_words(lines, "Every picture and sound says where it came from.", "muted", 12.0f, true);
        }
    } else if (ship_open_ == "package") {
        Rlabel_set_text(id("place.title"), "Package");
        Rlabel_set_text(id("place.meta"), ship_package_.zip.empty() ? "" : weight_words(ship_package_.bytes).c_str());
        Rlabel_set_text(id("place.line"), "The zip a web host takes, made on this computer. Stellar publishes nowhere.");
        title("Package", "One zip with index.html at its top: what itch.io, Netlify, GitHub Pages or any web host takes. Stellar makes it here and sends it nowhere.");
        const auto make = [this] {
            ship_package_ = package_game(workspace_.root(), project_store_.name);
            set_status(ship_package_.error.empty() ? "Packed " + std::to_string(ship_package_.files) + " files into " + ship_package_.zip.filename().string() : "Not packed: " + ship_package_.error);
            room_painted_.clear();
        };
        const auto inner = card();
        if (closed > 0) Rwidget_set_color_role(room_words(inner, std::to_string(closed) + (closed == 1 ? " check of Ready to show still fails." : " checks of Ready to show still fail.") + " The package can be made anyway, for a friend.", nullptr, 13.0f, true), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        if (!ship_package_.error.empty()) Rwidget_set_color_role(room_words(inner, ship_package_.error, nullptr, 14.0f, true), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        if (!ship_package_.zip.empty() && ship_package_.error.empty()) {
            std::error_code error;
            room_words(inner, fs::relative(ship_package_.zip, root, error).generic_string(), nullptr, 16.0f, true);
            room_words(inner, std::to_string(ship_package_.files) + " files · " + weight_words(ship_package_.bytes) + " · from " + (ship_package_.folder == "." ? std::string("the game's folder") : ship_package_.folder + "/"), "muted", 13.0f);
            room_words(inner, ship_instructions(ship_package_), nullptr, 14.0f, true);
        } else if (ship_package_.error.empty()) room_words(inner, "Nothing is packed yet.", "muted", 14.0f);
        const auto row = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 8);
        room_button(row, ship_package_.zip.empty() ? "Make the package" : "Make it again", make, "Pack what a web host takes into ship/", 1);
        if (!ship_package_.zip.empty() && ship_package_.error.empty())
            room_button(row, "Show the folder", [this] { Ropen_url(("file://" + ship_package_.zip.parent_path().string()).c_str()); }, "Open the folder the zip is in");
        const auto lines = room_section("For a friend");
        room_words(lines, "Send the zip, or put it on a host and send the link. What they say goes in notes/feedback/ as a text file (a first line \"From: their name\"), and comes back here as calls for you.", "muted", 12.0f, true);
    } else if (ship_open_ == "page") {
        Rlabel_set_text(id("place.title"), "Store page");
        Rlabel_set_text(id("place.meta"), ship_page_.known ? "notes/store/page.json" : "");
        Rlabel_set_text(id("place.line"), "What someone reads before they play: the name, the line, three photographs, the words");
        room_button(bar, "Text", [this] {
            const auto file = store_page_file(workspace_.root());
            std::error_code error;
            if (!fs::is_regular_file(file, error)) write_store_page(workspace_.root(), ship_page_);
            open_code_file(file, 0);
        }, "Open notes/store/page.json");
        std::string name = ship_page_.name;
        for (auto& c : name) if (c == '-' || c == '_') c = ' ';
        if (!name.empty()) name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        title(name.empty() ? "Your game" : name, ship_page_.line.empty() ? "No line yet: one sentence that makes someone want to play." : ship_page_.line);
        // Three photographs, from the builds Stellar has photographed.
        const auto pictures = Rwidget_add_child(page, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(pictures, 10);
        for (size_t i = 0; i < 3; ++i) {
            const auto frame = Rwidget_add_child(pictures, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_size(frame, 264.0f, 150.0f);
            Rborder_set_corner_radius(frame, 10, 10, 10, 10);
            Rborder_set_outline_role(frame, 1, R_COLOR_BORDER, 1.0f);
            std::error_code error;
            if (i < ship_page_.pictures.size() && fs::is_regular_file(root / ship_page_.pictures[i], error)) {
                const auto image = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_IMAGE));
                Rimage_set_texture(image, Rtexture_create_from_file((root / ship_page_.pictures[i]).string().c_str()));
                Rwidget_set_size(image, 264.0f, 150.0f);
                Rwidget_set_accessible_name(image, ("Photograph " + std::to_string(i + 1) + " of the store page").c_str());
            } else {
                const auto none = room_words(frame, "Photograph " + std::to_string(i + 1), "muted", 12.0f);
                Rslot_set_halign(none, R_HALIGN_CENTER), Rslot_set_valign(none, R_VALIGN_CENTER);
            }
        }
        const auto row = Rwidget_add_child(page, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 8);
        room_button(row, "Take the three latest builds' photographs", [this] {
            const auto root = workspace_.root();
            auto page = read_store_page(root, project_store_.name);
            page.pictures.clear();
            const auto builds = read_builds(root);
            std::error_code error;
            for (auto it = builds.rbegin(); it != builds.rend() && page.pictures.size() < 3; ++it) {
                const auto photo = build_photo_path(root, *it);
                if (!photo.empty() && it->flat < 0.9) page.pictures.push_back(fs::relative(photo, root, error).generic_string());
            }
            if (page.pictures.empty()) return set_status("No build has a photograph yet: the game is photographed when it plays on the Stage");
            const auto problem = write_store_page(root, page);
            set_status(problem.empty() ? std::to_string(page.pictures.size()) + " photographs taken from the builds" : problem);
            room_painted_.clear();
        }, "The newest builds that are not a blank screen");
        room_button(row, "Write the words", [ask] { ask("Write the game's store page into notes/store/page.json (name, line: one sentence that makes someone want to play, words: three short paragraphs on what you do, what it feels like and how long it lasts), from the Studio Bible. Keep the pictures it names."); },
                    "Ask the crew for the line and the description");
        room_button(row, "Make the trailer", [ask] { ask("/trailer"); }, "Ask the trailer editor");
        const auto inner = card();
        room_words(inner, ship_page_.words.empty() ? "No description yet." : ship_page_.words, ship_page_.words.empty() ? "muted" : nullptr, 15.0f, true);
        if (!ship_page_.trailer.empty()) room_row(inner, "Trailer", ship_page_.trailer, false, false, [this] { Ropen_url(("file://" + (workspace_.root() / ship_page_.trailer).string()).c_str()); }, "Play it with your own player");
        const auto lines = room_section("Where it goes");
        room_words(lines, "Stellar has no store to publish to. The page is yours to copy into itch.io, Steam or your own site; its pictures are files in the game's folder.", "muted", 12.0f, true);
    } else {
        Rlabel_set_text(id("place.title"), "A friend's notes");
        Rlabel_set_text(id("place.meta"), ship_notes_.empty() ? "" : std::to_string(ship_notes_.size()).c_str());
        Rlabel_set_text(id("place.line"), "What someone who played the game said: notes/feedback/");
        title("A friend's notes", "Put what a friend says in notes/feedback/ as a text file, a first line \"From: their name\". Each one can be made your call, and the crew does what you decide.");
        if (ship_notes_.empty()) room_words(card(), "No notes yet. Make the package, send it, and write down what comes back.", "muted", 14.0f, true);
        for (const auto& note : ship_notes_) {
            const auto inner = card();
            room_words(inner, note.who.empty() ? note.file : note.who, nullptr, 15.0f);
            room_words(inner, note.words.size() > 700 ? note.words.substr(0, 700) + "…" : note.words, "muted", 14.0f, true);
            const auto row = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 8);
            room_button(row, "Make it my call", [this, note] {
                Decision one;
                one.id = "friend:" + note.file;
                std::string words = note.words;
                for (auto& c : words) if (c == '\n' || c == '\r') c = ' ';
                one.question = (note.who.empty() ? std::string("A friend") : note.who) + " said: " + (words.size() > 110 ? words.substr(0, 108) + "…" : words);
                one.why = "A note from someone who played the game (notes/feedback/" + note.file + ")";
                one.options = {{"Change the game for it", "The crew reads the note and does what it asks", true, false}, {"Keep the game as it is", "The note is kept and nothing changes", false, true}};
                try {
                    set_status(offer_decision(workspace_.root(), one) ? "It is your call now: answer it on the Stage" : "That note is already a call on the Stage");
                    direction_checked_ = {};
                } catch (const std::exception& problem) { set_status(problem.what()); }
            }, "It waits on the Stage as a Your call card", 1);
            room_button(row, "Read it", [this, file = note.file] { open_code_file(workspace_.root() / "notes" / "feedback" / file, 0); });
        }
    }
}

} // namespace stellar
