#include "memory.hpp"
#include "opening_audio.hpp"
#include "splash.hpp"
#include "tesseract.hpp"
#include "theme_gallery.hpp"
#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <unistd.h>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void memory_universe_tests() {
    const stellar::GraphOperation episode{stellar::GraphOpKind::UpsertEntity, "run:one", "episode", "First run", "", "", "run:one", 1.0,
        {{"transcript", "remembered"}}};
    const stellar::GraphOperation entity{stellar::GraphOpKind::UpsertEntity, "repo:stellar", "repository", "Stellar", "", "", "wiki/Home.md", 1.0, {}};
    const stellar::GraphOperation relation{stellar::GraphOpKind::Relate, "run:one|mentions|repo:stellar", "mentions", "", "run:one", "repo:stellar", "wiki/Home.md", 1.0, {}};
    stellar::MemoryUniverse universe;
    universe.set_data({episode, entity}, {relation});
    const auto stats = universe.stats();
    expect(stats.entities == 2 && stats.episodes == 1 && stats.relations == 1, "Memory Universe counts are incorrect");
    expect(universe.selected_id().empty(), "Memory Universe invented an initial selection");
    universe.select("repo:stellar");
    expect(universe.selected_id() == "repo:stellar", "Memory Universe did not select a record");
    universe.search("first");
    expect(universe.searching() && universe.matches().size() == 1 && universe.selected_id().empty(), "Memory Universe did not search");
    universe.search("");
    universe.fit();
    universe.set_data({}, {});
    const auto empty = universe.stats();
    expect(empty.entities == 0 && empty.episodes == 0 && empty.relations == 0, "Memory Universe retained cleared data");
    expect(!universe.advance(0.1, true), "Memory Universe animated with reduced motion enabled");
    expect(universe.advance(0.04, false), "Memory Universe did not reach its animation frame");
    expect(universe.advance(0.004, false), "Memory Universe skipped a frame of a fast display");
    stellar::ThemeGallery gallery;
    expect(!gallery.advance(0.1, true), "Theme gallery animated with reduced motion enabled");
    expect(gallery.advance(0.04, false), "Theme gallery did not reach its animation frame");
    expect(!gallery.advance(0.01, false), "Theme gallery exceeded its animation frame rate");
    expect(gallery.move(-1, false) == 5, "Theme gallery did not wrap back to the Wormhole");
    expect(gallery.move(1, false) == 0, "Theme gallery did not wrap from the Wormhole to Earth");
    gallery.set_family(5, false);
    expect(gallery.family() == 5, "Theme gallery could not select the sixth world");
    gallery.set_family(0, false);
    REvent wheel{};
    wheel.type = R_EVENT_MOUSE_WHEEL;
    wheel.wheel_y = 1.0f;
    expect(gallery.event(R_INVALID_ID, &wheel) == -1, "Theme gallery did not navigate a complete wheel step");
    expect(gallery.event(R_INVALID_ID, &wheel) == 0, "Theme gallery navigated twice during one wheel gesture");
    wheel.wheel_y = -1.0f;
    expect(gallery.event(R_INVALID_ID, &wheel) == 0, "Theme gallery reversed during the wheel cooldown");
    REvent mouse{};
    mouse.type = R_EVENT_MOUSE_MOVE;
    expect(gallery.event(R_INVALID_ID, &mouse) == 0, "Theme gallery treated pointer movement as navigation");
    mouse.type = R_EVENT_MOUSE_DOWN;
    mouse.button = R_MOUSE_LEFT;
    expect(gallery.event(R_INVALID_ID, &mouse) == 0, "Theme gallery treated pointer press as navigation");
    mouse.type = R_EVENT_MOUSE_UP;
    expect(gallery.event(R_INVALID_ID, &mouse) == 0, "Theme gallery navigated without a side-preview hit");
}

void opening_audio_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-opening-audio-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    const auto path = root / "opening.wav";
    std::ofstream output(path, std::ios::binary);
    const auto write16 = [&](int value) {
        output.put(static_cast<char>(value & 0xff));
        output.put(static_cast<char>((value >> 8) & 0xff));
    };
    const auto write32 = [&](std::uint32_t value) {
        write16(static_cast<int>(value & 0xffff));
        write16(static_cast<int>((value >> 16) & 0xffff));
    };
    output.write("RIFF", 4);
    write32(36 + 16000);
    output.write("WAVEfmt ", 8);
    write32(16);
    write16(1);
    write16(1);
    write32(8000);
    write32(16000);
    write16(2);
    write16(16);
    output.write("data", 4);
    write32(16000);
    for (int i = 0; i < 8000; ++i) write16(0);
    output.close();

    SDL_SetHint(SDL_HINT_AUDIODRIVER, "dummy");
    {
        stellar::OpeningAudio audio;
        expect(audio.load(path) && audio.available(), "opening audio could not load a PCM WAV");
        audio.play();
        expect(audio.playing(), "opening audio did not start");
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        audio.stop();
        for (int i = 0; i < 200 && audio.playing(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        expect(!audio.playing(), "opening audio did not finish its fade-out");
        audio.play();
        expect(audio.playing(), "opening audio did not resume after muting");
    }
    std::filesystem::remove_all(root);
}

// Dragging helpers for the canvas, in screen pixels at the default zoom (0.85, pan 40).
void canvas_drag(stellar::TesseractCanvas& canvas, float x0, float y0, float x1, float y1, unsigned move_modifiers = 0) {
    REvent event{};
    event.button = R_MOUSE_LEFT;
    event.clicks = 1;
    event.local_x = x0;
    event.local_y = y0;
    event.type = R_EVENT_MOUSE_DOWN;
    canvas.event(R_INVALID_ID, &event);
    event.local_x = x1;
    event.local_y = y1;
    event.modifiers = move_modifiers;
    event.type = R_EVENT_MOUSE_MOVE;
    canvas.event(R_INVALID_ID, &event);
    event.type = R_EVENT_MOUSE_UP;
    canvas.event(R_INVALID_ID, &event);
}

void tesseract_editing_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-tesseract-editing-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    const auto file = root / "tesseract.json";
    stellar::write_file(file, R"({"version":"stellar-tesseract/1","children":[
      {"type":"frame","id":"a","name":"A","x":0,"y":0,"width":200,"height":100,"layout":"vertical","children":[
        {"type":"text","id":"label","content":"Hello world","width":80}
      ]},
      {"type":"frame","id":"b","name":"B","x":400,"y":0,"width":100,"height":100,"children":[]}
    ]})");
    stellar::TesseractCanvas canvas;
    canvas.open(file);
    const auto json = [&] { return nlohmann::json::parse(stellar::read_file(file)); };
    // Screen = 40 + world * 0.85. Frame A spans x 40..210, y 40..125.

    canvas.select("a");
    canvas_drag(canvas, 40.0f, 82.0f, 23.0f, 82.0f);  // left side, 20 world px outward
    auto doc = json();
    expect(doc["children"][0]["width"] == 220 && doc["children"][0]["x"] == -20 && doc["children"][0]["height"] == 100,
           "left-edge resize did not grow leftward while keeping the right side");

    canvas.select("a");
    const auto a = canvas.screen_bounds("a");
    canvas_drag(canvas, a.x + a.width * 0.5f, a.y, a.x + a.width * 0.5f, a.y - 17.0f);  // top side, 20 up
    doc = json();
    expect(doc["children"][0]["height"] == 120 && doc["children"][0]["y"] == -20 && doc["children"][0]["width"] == 220,
           "top-edge resize changed the width or did not move the top");

    canvas.select("b");
    auto b = canvas.screen_bounds("b");
    canvas_drag(canvas, b.x + b.width, b.y + b.height, b.x + b.width + 85.0f, b.y + b.height + 17.0f, R_MOD_SHIFT);
    doc = json();
    expect(doc["children"][1]["width"] == 200 && doc["children"][1]["height"] == 200,
           "Shift corner resize did not keep the proportions");

    canvas.select("b");
    b = canvas.screen_bounds("b");
    canvas_drag(canvas, b.x + b.width, b.y + b.height * 0.5f, b.x + b.width + 8.5f, b.y + b.height * 0.5f, R_MOD_ALT);
    doc = json();
    expect(doc["children"][1]["width"] == 220 && doc["children"][1]["x"] == 390,
           "Alt resize did not grow around the center");

    // Text resizes sideways only and switches to fixed-width wrapping; inside a vertical layout it
    // keeps its place in the flow.
    canvas.select("label");
    const auto label = canvas.screen_bounds("label");
    canvas_drag(canvas, label.x + label.width, label.y + label.height * 0.5f,
                label.x + label.width + 17.0f, label.y + label.height * 0.5f);
    doc = json();
    const auto& text = doc["children"][0]["children"][0];
    expect(text["width"] == 100 && text["textGrowth"] == "fixed-width" && !text.contains("x") && !text.contains("height"),
           "text resize did not set a fixed width in the flow");

    // A root frame dragged near another frame's edge snaps onto it.
    canvas.select("b");
    b = canvas.screen_bounds("b");
    const auto a_now = canvas.screen_bounds("a");
    canvas_drag(canvas, b.x + 10.0f, b.y + 10.0f, b.x + 10.0f + (a_now.x + a_now.width + 3.0f - b.x), b.y + 10.0f);
    doc = json();
    expect(doc["children"][1]["x"] == 200, "a dragged frame did not snap to its neighbour's edge");

    // Arrows nudge the selection, Shift by ten; each nudge is undoable.
    canvas.select("b");
    REvent key{};
    key.type = R_EVENT_KEY_DOWN;
    key.key = R_KEY_RIGHT;
    canvas.event(R_INVALID_ID, &key);
    key.key = R_KEY_DOWN;
    key.modifiers = R_MOD_SHIFT;
    canvas.event(R_INVALID_ID, &key);
    doc = json();
    expect(doc["children"][1]["x"] == 201 && doc["children"][1]["y"] == 10, "arrow keys did not nudge the selection");
    expect(canvas.undo() && json()["children"][1]["y"] == 0, "a nudge could not be undone");

    // Ctrl/Cmd+D duplicates with fresh ids and selects the copy.
    canvas.select("a");
    key = REvent{};
    key.type = R_EVENT_KEY_DOWN;
    key.key = R_KEY_D;
    key.modifiers = R_MOD_CTRL;
    canvas.event(R_INVALID_ID, &key);
    doc = json();
    expect(doc["children"].size() == 3 && doc["children"][1]["id"] == "a-copy" &&
           doc["children"][1]["children"][0]["id"] == "label-copy" && canvas.selected_id() == "a-copy",
           "duplicate did not copy the frame with fresh ids");

    // Duplicate then undo leaves nothing behind and keeps every frame where it was.
    {
        const auto before = json();
        canvas.select("b");
        REvent dup{};
        dup.type = R_EVENT_KEY_DOWN;
        dup.key = R_KEY_D;
        dup.modifiers = R_MOD_CTRL;
        canvas.event(R_INVALID_ID, &dup);
        REvent undo_key{};
        undo_key.type = R_EVENT_KEY_DOWN;
        undo_key.key = R_KEY_Z;
        undo_key.modifiers = R_MOD_CTRL;
        canvas.event(R_INVALID_ID, &undo_key);
        const auto after = json();
        expect(after == before, ("duplicate + undo changed the document: " + after.dump()).c_str());
        canvas.event(R_INVALID_ID, &dup);
        const auto again = json();
        for (std::size_t i = 0; i < before["children"].size(); ++i) {
            expect(again["children"][i].value("y", 0.0) == before["children"][i].value("y", 0.0),
                   "duplicating after an undo moved an existing frame");
        }
        canvas.undo();
    }

    // A click selects the root's direct child under the pointer; a click on a sibling moves the
    // selection there; a double-click goes one level in; empty space in the root selects the root.
    {
        stellar::TesseractCanvas scoped;
        const auto scoped_file = root / "scoped.json";
        stellar::write_file(scoped_file, R"({"version":"stellar-tesseract/1","children":[
          {"type":"frame","id":"card","x":0,"y":0,"width":300,"height":300,"layout":"vertical","padding":20,"gap":20,"children":[
            {"type":"frame","id":"group","width":"fill_container","height":100,"layout":"vertical","children":[
              {"type":"frame","id":"field","width":"fill_container","height":60,"children":[]}
            ]},
            {"type":"frame","id":"other","width":"fill_container","height":60,"children":[]}
          ]}
        ]})");
        scoped.open(scoped_file);
        const auto click_at = [&](float x, float y, int clicks) {
            REvent e{};
            e.button = R_MOUSE_LEFT;
            e.clicks = clicks;
            e.local_x = x;
            e.local_y = y;
            e.type = R_EVENT_MOUSE_DOWN;
            scoped.event(R_INVALID_ID, &e);
            e.type = R_EVENT_MOUSE_UP;
            scoped.event(R_INVALID_ID, &e);
        };
        const auto field = scoped.screen_bounds("field");
        click_at(field.x + 10.0f, field.y + 10.0f, 1);
        expect(scoped.selected_id() == "group", ("a click inside a frame selected '" + scoped.selected_id() + "', not its direct child").c_str());
        click_at(field.x + 10.0f, field.y + 10.0f, 2);
        expect(scoped.selected_id() == "field", "a double-click did not go one level in");
        const auto other = scoped.screen_bounds("other");
        click_at(other.x + 10.0f, other.y + 10.0f, 1);
        expect(scoped.selected_id() == "other", "a click on another element did not select it");
        const auto card = scoped.screen_bounds("card");
        click_at(card.x + card.width * 0.5f, card.y + card.height - 20.0f, 1);
        expect(scoped.selected_id() == "card", "a click on the frame's empty space did not select the frame");
    }

    // Escape during a drag puts the element back.
    canvas.select("b");
    b = canvas.screen_bounds("b");
    REvent drag{};
    drag.button = R_MOUSE_LEFT;
    drag.clicks = 1;
    drag.local_x = b.x + 20.0f;
    drag.local_y = b.y + 20.0f;
    drag.type = R_EVENT_MOUSE_DOWN;
    canvas.event(R_INVALID_ID, &drag);
    drag.local_x += 60.0f;
    drag.type = R_EVENT_MOUSE_MOVE;
    canvas.event(R_INVALID_ID, &drag);
    key = REvent{};
    key.type = R_EVENT_KEY_DOWN;
    key.key = R_KEY_ESCAPE;
    canvas.event(R_INVALID_ID, &key);
    expect(canvas.screen_bounds("b").x == b.x, "Escape did not cancel the drag");
    std::filesystem::remove_all(root);
}

void tesseract_tests() {
    const auto root = std::filesystem::temp_directory_path() / ("stellar-ide-tesseract-tests-" + std::to_string(getpid()));
    std::filesystem::remove_all(root);
    const auto file = root / ".stellar" / "tesseract.json";
    stellar::write_file(file, R"({
      "version":"stellar-tesseract/1",
      "variables":{"accent":"#65C18C","ink":"#131714"},
      "children":[
        {"type":"frame","id":"login","name":"Login","x":0,"y":0,"width":420,"height":280,
         "layout":"vertical","padding":24,"gap":12,"fill":"#FFFFFF","children":[
           {"id":"title","content":"Welcome back","width":160,"fontSize":28,"fontWeight":"bold","fill":"$ink"},
           {"type":"frame","id":"actions","width":"fill_container","height":44,"layout":"horizontal","gap":8,"children":[
             {"type":"rect","id":"primary","width":"fill_container","height":44,"fill":"$accent","cornerRadius":8},
             {"type":"text","id":"hint","content":"Continue","fill":"$ink"}
           ]}
         ]},
        {"type":"frame","id":"next","name":"Next","width":300,"height":200,"children":[]}
      ]
    })");
    stellar::TesseractCanvas canvas;
    canvas.open(file);
    expect(canvas.roots().size() == 2 && canvas.error().empty(), "valid Tesseract document did not load");
    const auto* login = canvas.find("login");
    const auto* next = canvas.find("next");
    expect(login && next && login->bounds.width == 420 && login->bounds.height == 280, "root frame dimensions are wrong");
    expect(next->bounds.x >= login->bounds.x + login->bounds.width + 40, "automatic root placement overlaps another frame");
    expect(login->children.size() == 2 && login->children[0].bounds.y == 24, "vertical frame padding was not applied");
    expect(login->children[1].children[0].bounds.width > 0 && login->children[1].children[0].bounds.height == 44,
           "fill_container child did not receive its allocated size");

    canvas.select("login");
    expect(canvas.selection_context().find("login") != std::string::npos, "selected frame is not shared with the agent");
    expect(canvas.agent_guide().find(".stellar/tesseract.json") != std::string::npos &&
           canvas.agent_guide().find("USER TASK") == std::string::npos, "agent guide does not describe the shared document");
    expect(canvas.agent_guide().find("your next tool call must Write a complete first version") != std::string::npos,
           "agent guide does not prioritize an immediate first render");
    const auto frozen = canvas.selection_context();
    canvas.select("next");
    const auto frozen_guide = canvas.agent_guide(frozen);
    expect(frozen_guide.find("root frame 'login'") != std::string::npos &&
           frozen_guide.find("root frame 'next'") == std::string::npos, "queued selection context changed with the active selection");

    canvas.clear_selection();
    REvent click{};
    click.button = R_MOUSE_LEFT;
    click.local_x = click.local_y = 100.0f;
    click.type = R_EVENT_MOUSE_DOWN;
    canvas.event(R_INVALID_ID, &click);
    click.type = R_EVENT_MOUSE_UP;
    canvas.event(R_INVALID_ID, &click);
    expect(canvas.selected_id() == "login", "canvas hit-testing did not select the clicked root frame");

    REvent key{};
    key.type = R_EVENT_KEY_DOWN;
    key.key = R_KEY_ENTER;
    canvas.event(R_INVALID_ID, &key);
    expect(canvas.selected_id() == "title", "Enter did not select the first nested element");
    key.modifiers = R_MOD_SHIFT;
    canvas.event(R_INVALID_ID, &key);
    expect(canvas.selected_id() == "login", "Shift+Enter did not select the parent frame");

    click = REvent{};
    click.button = R_MOUSE_LEFT;
    click.modifiers = R_MOD_CTRL;
    click.clicks = 1;
    click.local_x = click.local_y = 70.0f;
    click.type = R_EVENT_MOUSE_DOWN;
    canvas.event(R_INVALID_ID, &click);
    click.type = R_EVENT_MOUSE_UP;
    canvas.event(R_INVALID_ID, &click);
    const auto title_bounds = canvas.screen_bounds("title");
    expect(canvas.selected_id() == "title", ("Ctrl+click selected '" + canvas.selected_id() + "'; title bounds " +
        std::to_string(title_bounds.x) + "," + std::to_string(title_bounds.y) + " " +
        std::to_string(title_bounds.width) + "x" + std::to_string(title_bounds.height)).c_str());
    expect(canvas.selection_context().find("inside root frame 'login'") != std::string::npos,
           "nested selection context does not identify its root frame");
    click.clicks = 2;
    click.type = R_EVENT_MOUSE_DOWN;
    canvas.event(R_INVALID_ID, &click);
    expect(canvas.consume_text_edit_request(), "double-click did not request inline text editing");
    expect(!canvas.consume_text_edit_request(), "text edit request was consumed more than once");
    expect(canvas.update_selected_text("Welcome, Commander"), "inline text edit did not save");
    auto document = nlohmann::json::parse(stellar::read_file(file));
    expect(document["children"][0]["children"][0]["content"] == "Welcome, Commander" &&
           document["children"][0]["children"][0]["fill"] == "$ink",
           "inline text edit damaged unrelated node properties");
    {
        const auto edited = stellar::read_file(file);
        expect(canvas.can_undo() && canvas.undo(), "a canvas edit could not be undone");
        auto undone = nlohmann::json::parse(stellar::read_file(file));
        expect(undone["children"][0]["children"][0]["content"] != "Welcome, Commander", "undo did not restore the previous text");
        expect(canvas.redo() && stellar::read_file(file) == edited, "redo did not reapply the edit");
    }
    {
        const auto before = stellar::read_file(file);
        const auto selected = canvas.selected_id();
        expect(!selected.empty() && canvas.delete_selected(), "the selected element could not be deleted");
        expect(canvas.find(selected) == nullptr && canvas.selected_id().empty(), "a deleted element stayed in the document");
        expect(canvas.undo() && stellar::read_file(file) == before && canvas.find(selected) != nullptr,
               "undo did not restore a deleted element");
    }

    canvas.select("login");
    click = REvent{};
    click.button = R_MOUSE_LEFT;
    click.clicks = 1;
    click.local_x = 397.0f;
    click.local_y = 278.0f;
    click.type = R_EVENT_MOUSE_DOWN;
    canvas.event(R_INVALID_ID, &click);
    click.local_x = 437.0f;
    click.local_y = 318.0f;
    click.type = R_EVENT_MOUSE_MOVE;
    canvas.event(R_INVALID_ID, &click);
    click.type = R_EVENT_MOUSE_UP;
    canvas.event(R_INVALID_ID, &click);
    document = nlohmann::json::parse(stellar::read_file(file));
    expect(document["children"][0]["width"] == 467 && document["children"][0]["height"] == 327,
           "bottom-right resize did not persist fixed frame dimensions");

    click = REvent{};
    click.button = R_MOUSE_LEFT;
    click.clicks = 1;
    click.local_x = click.local_y = 100.0f;
    click.type = R_EVENT_MOUSE_DOWN;
    canvas.event(R_INVALID_ID, &click);
    click.local_x = 120.0f;
    click.local_y = 130.0f;
    click.modifiers = R_MOD_CTRL;  // precise placement: no snapping
    click.type = R_EVENT_MOUSE_MOVE;
    canvas.event(R_INVALID_ID, &click);
    click.modifiers = 0;
    click.type = R_EVENT_MOUSE_UP;
    canvas.event(R_INVALID_ID, &click);
    document = nlohmann::json::parse(stellar::read_file(file));
    expect(document["children"][0]["x"] == 24 && document["children"][0]["y"] == 35,
           "frame drag did not persist pixel-snapped coordinates");

    click = REvent{};
    click.button = R_MOUSE_LEFT;
    click.modifiers = R_MOD_CTRL;
    click.clicks = 1;
    click.local_x = 90.0f;
    click.local_y = 100.0f;
    click.type = R_EVENT_MOUSE_DOWN;
    canvas.event(R_INVALID_ID, &click);
    click.modifiers = 0;
    // Dragging a child of the vertical layout below its sibling reorders it; it stays in the flow.
    const auto actions = canvas.screen_bounds("actions");
    click.local_x = actions.x + 20.0f;
    click.local_y = actions.y + actions.height + 4.0f;
    click.type = R_EVENT_MOUSE_MOVE;
    canvas.event(R_INVALID_ID, &click);
    click.type = R_EVENT_MOUSE_UP;
    canvas.event(R_INVALID_ID, &click);
    document = nlohmann::json::parse(stellar::read_file(file));
    expect(canvas.selected_id() == "title" && document["children"][0]["children"][1]["id"] == "title" &&
           !document["children"][0]["children"][1].contains("x"),
           "dragging a child in an automatic layout did not reorder it");
    REvent up{};
    up.type = R_EVENT_KEY_DOWN;
    up.key = R_KEY_UP;
    canvas.event(R_INVALID_ID, &up);
    document = nlohmann::json::parse(stellar::read_file(file));
    expect(document["children"][0]["children"][0]["id"] == "title", "the up arrow did not move the child back in the flow");

    tesseract_editing_tests();

    stellar::write_file(file, "{\"children\":[");
    expect(canvas.reload_if_changed(), "modified Tesseract document was not observed");
    expect(canvas.roots().size() == 2 && !canvas.error().empty(), "invalid JSON destroyed the last valid design");

    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    stellar::write_file(file, R"({"version":"stellar-tesseract/1","children":[
      {"type":"frame","id":"replacement","name":"Replacement","width":320,"height":180,"children":[]}
    ]})");
    expect(canvas.reload_if_changed(), "corrected Tesseract document was not reloaded");
    expect(canvas.roots().size() == 1 && canvas.find("replacement") && canvas.error().empty(),
           "valid correction did not replace the document");
    expect(canvas.selected_id().empty(), "selection survived deletion of its frame");

    stellar::TesseractCanvas empty_canvas;
    empty_canvas.open(root / "empty.json");
    expect(empty_canvas.empty(), "new Tesseract document is not empty");
    expect(empty_canvas.advance(1.0, false), "empty-state animation did not advance");
    expect(!empty_canvas.advance(1.0, true), "reduced motion did not stop the empty-state animation");
    expect(!canvas.advance(1.0, false), "nonempty canvas kept the empty-state animation active");
    std::filesystem::remove_all(root);
}

void splash_tests() {
    stellar::SplashScreen splash;
    splash.begin();
    expect(splash.active(), "splash did not begin");
    // The fall is five seconds, however long a frame takes (one frame counts for a tenth of a second at most).
    for (int i = 0; i < 40; ++i) splash.advance(0.1, false);
    expect(splash.active() && !splash.landed(), "the fall landed before its time");
    splash.advance(20.0, false);
    splash.advance(0.1, false);
    expect(splash.active() && splash.landed() && !splash.landed(), "the interface's arrival was not told once");
    for (int i = 0; i < 9; ++i) splash.advance(0.1, false);
    expect(!splash.active() && splash.finished() && !splash.animating(), "the fall did not end by itself");
    expect(!splash.advance(1.0, false), "an opening that ended kept asking to be drawn");
    splash.begin();
    expect(splash.active() && !splash.finished(), "a second fall did not begin anew");
    splash.advance(0.1, true);
    expect(!splash.active() && !splash.finished(), "with reduced motion the fall was not left out");
    splash.begin();
    REvent event{};
    event.type = R_EVENT_KEY_DOWN;
    event.key = R_KEY_ENTER;
    expect(splash.event(&event) && !splash.active(), "keyboard did not dismiss splash");
}

} // namespace

int main() {
    try {
        memory_universe_tests();
        opening_audio_tests();
        tesseract_tests();
        splash_tests();
        std::cout << "All UI tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
