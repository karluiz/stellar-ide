// Nebula Studio: a game's workspace has its own way. The sidebar opens with the studio (Stage, Studio
// Bible, Playtests, Data, Production) and the code-only places step aside; the Stage puts the game in
// the centre with its latest build, the crew at work and the game's health beside it, and one line
// to direct the studio. Files, Review, Knowledge, the crew's agents and the chat are Stellar's own.
#include "local_pages.hpp"
#include "app.hpp"

#include <cmath>
#include "controls.hpp"

#include <raven_web.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <string>

namespace stellar {
namespace fs = std::filesystem;
namespace {

constexpr int kStageView = 7;   // in center.tabs, after Compare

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
    Rslot_set_valign(item, R_VALIGN_CENTER);
    return item;
}

Rid row_box(Rid parent, float spacing) {
    const auto item = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(item, spacing);
    Rslot_set_halign(item, R_HALIGN_FILL);
    return item;
}

void clear(Rid box) { while (Rwidget_get_child_count(box) > 0) Rwidget_destroy(Rwidget_get_child(box, 0)); }

std::string ago(std::int64_t at) {
    if (at <= 0) return {};
    if (at > 100'000'000'000LL) at /= 1000;   // (milliseconds)
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const auto seconds = std::max<std::int64_t>(0, now - at);
    if (seconds < 60) return "just now";
    if (seconds < 3600) return std::to_string(seconds / 60) + " min ago";
    if (seconds < 86400) return std::to_string(seconds / 3600) + " h ago";
    return std::to_string(seconds / 86400) + " d ago";
}

constexpr RColorRole kTints[] = {R_COLOR_ACCENT, R_COLOR_SUCCESS, R_COLOR_WARNING, R_COLOR_DANGER};
} // namespace

bool App::stage_shown() const { return active_view(id("center.tabs")) == kStageView; }

void App::setup_stage() {
    Rwidget_set_color_role(id("stage.screen"), R_COLOR_PANEL, R_COLOR_WINDOW, 1.0f);
    Rborder_set_outline_role(id("stage.screen"), 1, R_COLOR_BORDER, 1.0f);
    Rwidget_set_color_role(id("stage.side"), R_COLOR_PANEL, R_COLOR_CONTROL, 0.18f);
    // While the game is not on stage, a picture of one stands there, so the stage is never a void.
    Rcustom_set_paint_callback(id("stage.empty.art"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        // Rounded as the game's screen is. Nothing here can cut a picture to a round corner, and covering
        // the corners with the window's colour shows as four squares on a theme whose ground is not flat
        // (a glass one). So the picture is drawn in bands that follow the curve: the middle whole, and each
        // two pixels of the top and bottom twelve as wide as the corner leaves them. A hairline finishes it.
        constexpr float kRadius = 12.0f, kBand = 2.0f;
        const auto content = Rwindow_get_content(app.window_);
        const auto band = [&](float x, float y, float w, float h) {
            Rdraw_push_clip_rect(painter, x, y, w, h);
            paint_game_scene(painter, width, height, 0, content);
            Rdraw_pop_clip_rect(painter);
        };
        band(0, kRadius, width, height - 2.0f * kRadius);
        for (float y = 0.0f; y < kRadius; y += kBand) {
            const float up = kRadius - (y + kBand * 0.5f), inset = kRadius - std::sqrt(std::max(0.0f, kRadius * kRadius - up * up));
            band(inset, y, width - 2.0f * inset, kBand);
            band(inset, height - y - kBand, width - 2.0f * inset, kBand);
        }
        float r, g, b, a;
        Rwidget_get_color(widget, R_COLOR_BORDER, &r, &g, &b, &a);
        Rdraw_rect_outline(painter, 0.5f, 0.5f, width - 1.0f, height - 1.0f, kRadius, 1.0f, r, g, b, a * 0.8f);
    }, this);
    // The studio's own commands, a click away: each writes itself into the line to direct the studio.
    // Said in plain words; each writes its command in the line, for the person to add to or send.
    struct Quick { const char* words; const char* line; };
    static const Quick quick[] = {{"New looks", "/look directions"}, {"Make it look better", "/look improve"}, {"Playtest it", "/playtest"},
                                  {"Make it feel better", "/juice the verb"}, {"Add a level", "/level a room that teaches the verb"}};
    for (size_t i = 0; i < std::size(quick); ++i) {
        const auto chip = Rwidget_add_child(id("stage.quick"), controls::button(quick[i].words, controls::Button::Quiet));
        Rwidget_set_user_handle(chip, reinterpret_cast<void*>(i + 1));
        Rwidget_set_size(chip, -1.0f, 28.0f);
        Rwidget_set_metric(chip, R_METRIC_CORNER_RADIUS, 14.0f);
        Rwidget_set_tooltip(chip, (std::string("Writes ") + quick[i].line + " in the line below").c_str());
        std::string word = quick[i].line + 1;
        Rbutton_set_icon(chip, icon_texture(command_icon(word.substr(0, word.find(' ')))), 0.0f);
        Rbutton_set_clicked_callback(chip, [](Rid sender, void* user) {
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (at > 0 && at <= std::size(quick)) static_cast<App*>(user)->direct_with(std::string(quick[at - 1].line) + " ");
        }, this);
    }
}

// Into a game's workspace: the studio's way. (Called when the workspace on screen changes.)
void App::studio_mode_changed() {
    const bool game = project_store_.game;
    // A game made before its skills were: they are given to it, and to the crew who use them.
    if (game) {
        try {
            const auto artists = install_studio_artists(workspace_.agents_root(), project_store_.name, project_store_.stack);
            const auto wrote = install_studio_skills(workspace_.root(), workspace_.agents_root());
            if (!artists.empty()) agents_ = workspace_.agents();
            if (!wrote.empty() || !artists.empty()) {
                composer_index_.refresh();
                set_status(!artists.empty() ? "Your game has its artists now: an art director and an asset smith" : "This game has its own skills now: /look, /sprite and /score, in .stellar/skills");
            }
        } catch (const std::exception&) {
        }
    }
    show(id("studio.nav"), game);
    // The places that are for code step aside; Files, Review, Knowledge and the crew stay.
    for (const char* name : {"nav.canvas", "nav.workflows", "nav.automata", "nav.compare", "nav.worktrees", "nav.remote"}) show(id(name), !game);
    show(id("nav.work.title"), !game);
    if (const auto label = Rwidget_get_child(Rwidget_get_child(id("nav.agents"), 0), 1); Rwidget_is_valid(label)) set_text(label, game ? "Crew" : "Agents");
    if (Rwidget_is_valid(stage_web_)) Rwidget_destroy(stage_web_);
    stage_web_ = R_INVALID_ID;
    stage_address_.clear();
    stage_checked_ = {};
    if (game) encore_pending_.push_back([this] { show_stage(); });
    else if (stage_shown()) set_active_view(id("center.tabs"), 0);
    refresh_navigation();
}

void App::show_stage() {
    if (!project_store_.game) return;
    set_active_view(id("center.tabs"), kStageView);
    refresh_navigation();
    stage_checked_ = {};
    refresh_stage();
}

// The game's own server, started as the project's page is, without opening the browser beside the chat.
// The address as the page is asked for. Once an earlier build has answered at the game's own address, the
// browser would show its kept copy of whichever came first: a mark on the address makes it ask again.
std::string App::stage_url(const std::string& address) const {
    if (!stage_turn_) return address;
    return address + (address.find('?') == std::string::npos ? "?" : "&") + "stellar-turn=" + std::to_string(stage_turn_);
}

void App::start_game() {
    // (an earlier build that plays alone gives the address back first)
    if (build_played_ && build_played_alone_) return play_build(0);
    if (project_store_.run.empty()) return set_status("This game says no command that starts it: ask the engine engineer for one");
    Served* served = nullptr;
    for (const auto& one : served_) if (one->project && one->root == workspace_.root()) served = one.get();
    if (!served) {
        served_.push_back(std::make_unique<Served>());
        served = served_.back().get();
        served->project = true;
        served->root = served->folder = workspace_.root();
    }
    if (served->process.running()) served->process.stop();
    served->command = project_store_.run;
    served->port = 0;
    served->error.clear();
    served->answered = served->stopped = false;
    served->since = std::chrono::steady_clock::now();
    stage_stopped_.clear();
    served->process.start(workspace_.root(), project_store_.run, served->error);
    stage_address_.clear();
    stage_checked_ = {};
    set_status("Starting the game · " + project_store_.run);
}

// Ends the game: its server, the page that showed it and its sound. A game Stellar did not start
// (found listening in this folder) is only taken off the Stage, and the status says so.
void App::stop_game() {
    const auto root = workspace_.root();
    bool ours = false;
    for (const auto& one : served_) if (one->project && one->root == root && one->process.running()) {
        one->process.stop();
        one->stopped = true;
        ours = true;
    }
    const int found = stage_found_;
    stage_stopped_ = root;
    stage_found_ = 0;
    if (stage_pointing_) set_stage_pointing(false);
    if (Rwidget_is_valid(stage_web_)) Rweb_view_load_url(stage_web_, "about:blank");   // (the page and its sound go with it)
    stage_address_.clear();
    stage_address_shown_.clear();
    stage_checked_ = {};
    refresh_stage();
    set_status(ours ? "The game is stopped · Start the game plays it again" :
               found ? "Off the Stage · it was started outside Stellar and still runs on port " + std::to_string(found) :
               "The game is stopped");
}

// More: what is not needed while playing.
void App::open_stage_menu() {
    if (Rwidget_is_valid(stage_menu_)) Rwidget_destroy(stage_menu_);
    stage_menu_ = Rwidget_create(R_WIDGET_MENU);
    Rwidget_set_metric(stage_menu_, R_METRIC_ROW_HEIGHT, 28.0f);
    const auto add = [&](const char* text, const char* icon, const char* action) {
        const auto item = Rmenu_add_item(stage_menu_, text);
        if (const auto texture = icon_texture(icon); Rtexture_is_valid(texture)) Rmenu_item_set_icon(item, texture, 0, 0, 1, 1, R_TRUE);
        Rwidget_set_user_handle(item, const_cast<char*>(action));
        Rmenu_item_set_clicked_callback(item, [](Rid pressed, void* user) {
            auto& app = *static_cast<App*>(user);
            const std::string action = static_cast<const char*>(Rwidget_get_user_handle(pressed));
            app.encore_pending_.push_back([&app, action] { app.stage_action(action); });
        }, this);
    };
    if (stage_has_build_) add("What changed in this build", "nav-review", "stage.review");
    if (!stage_address_shown_.empty()) add("Open the game in your browser", "open-out", "stage.outside");
    float x = 0, y = 0, w = 0, h = 0;
    Rwidget_get_rect(id("stage.more"), &x, &y, &w, &h);
    Rmenu_open(stage_menu_, window_, x, y + h + 4.0f);
}

// Once a frame while the Stage is on screen; the files and the server are looked at twice a second.
void App::refresh_stage() {
    if (!stage_shown()) return;
    const auto now = std::chrono::steady_clock::now();
    if (now - stage_checked_ < std::chrono::milliseconds(500)) return;
    stage_checked_ = now;
    const auto root = workspace_.root();

    // The latest build: the newest run that changed the game.
    int builds = 0;
    const TaskCheckpoint* latest = nullptr;
    for (const auto& checkpoint : checkpoint_store_.checkpoints()) {
        if (checkpoint.changes.empty()) continue;
        if (!latest) latest = &checkpoint;
        ++builds;
    }
    // The page is the game's: its name, the build on stage beside it, and under them what the game is
    // (the Bible's verb, feeling and session), so a change can be held to it.
    std::string game_name = project_store_.name.empty() ? root.filename().string() : project_store_.name;
    for (auto& c : game_name) if (c == '-' || c == '_') c = ' ';
    if (!game_name.empty()) game_name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(game_name[0])));
    set_text(id("stage.build"), game_name.empty() ? "Stage" : game_name);
    if (latest) {
        set_text(id("stage.build.meta"), "Build " + std::to_string(builds) + " · " + ago(latest->finished_at ? latest->finished_at : latest->created_at) +
                                         (latest->title.empty() ? std::string() : " · " + (latest->title.size() > 64 ? latest->title.substr(0, 60) + "…" : latest->title)) +
                                         // What plays before a look is chosen is the first sketch, and is said to be: nobody should take it for the game's look.
                                         (look_board_.pick() ? std::string() : look_board_.waits() ? " · a sketch · choose its look" : " · a sketch · its look comes next"));
        Rwidget_set_tooltip(id("stage.build.meta"), look_board_.pick() ? "" : "This build proves the rules. It is not how the game will look: the crew draws three pictures of it, and the one you choose replaces all of this");
    } else {
        set_text(id("stage.build.meta"), "No build yet");
    }
    {
        const auto bible = read_studio_bible(root);
        // One line under the name: each pillar by its first sentence, cut short. A Bible the crew
        // wrote at length stays whole in the tooltip and in notes/studio-bible.md.
        std::string pillars, whole;
        const auto add = [&](const char* name, const std::string& value) {
            if (value.empty()) return;
            whole += (whole.empty() ? "" : "\n\n") + std::string(name) + ": " + value;
            auto brief = value;
            if (const auto end = brief.find(". "); end != std::string::npos) brief.erase(end);
            while (!brief.empty() && (brief.back() == '.' || brief.back() == ' ')) brief.pop_back();
            if (brief.size() > 58) {
                brief.resize(56);
                while (!brief.empty() && (static_cast<unsigned char>(brief.back()) & 0xC0) == 0x80) brief.pop_back();   // (never half a letter)
                if (!brief.empty() && static_cast<unsigned char>(brief.back()) >= 0xC0) brief.pop_back();
                while (!brief.empty() && brief.back() == ' ') brief.pop_back();
                brief += "…";
            }
            pillars += (pillars.empty() ? "" : "  ·  ") + brief;
        };
        add("Verb", bible.verb);
        add("Feeling", bible.feeling);
        add("Session", bible.session);
        // (before the game has its pillars the line says what this place is for, and how they get written)
        set_text(id("stage.build.what"), pillars.empty() ? "Where the game runs and what is wrong with it · /pitch writes its verb, feeling and session" : pillars);
        Rwidget_set_tooltip(id("stage.build.what"), whole.c_str());
    }
    show(id("stage.feel"), true);
    // What changed can't act before build 1, so More does not offer it (DESIGN.md: an action that can't act isn't there)
    stage_has_build_ = latest != nullptr;
    if (latest) stage_build_checkpoint_ = latest->id;

    // The game itself: its server's address, then a page beside nothing but the studio.
    std::string address;
    bool running = false;
    for (const auto& one : served_) if (one->project && one->root == root && one->process.running()) {
        running = true;
        address = one->port ? "http://localhost:" + std::to_string(one->port) + "/" : local_address(one->process.output());
    }
    // An earlier build played again: its own server, in its own folder, at the game's left.
    std::string old_address;
    if (build_played_) {
        Served* old = nullptr;
        for (const auto& one : served_) if (!one->project && one->folder == build_played_folder_) old = one.get();
        if (old && old->process.running()) {
            if (old->port) { if (old->answered || (old->answered = port_answers(old->port))) old_address = "http://localhost:" + std::to_string(old->port) + "/"; }
            else old_address = local_address(old->process.output());
        } else if (!build_played_alone_ && running) {
            // Beside the game it could not get an address of its own: once more, the game stopped meanwhile.
            const int number = build_played_;
            encore_pending_.push_back([this, number] { play_build(number, true); builds_painted_.clear(); });
        } else {
            auto said = old ? old->process.output() : std::string();
            if (said.size() > 160) said = said.substr(said.size() - 160);
            const int number = build_played_;
            encore_pending_.push_back([this, number, said] { play_build(0); set_status("Build " + std::to_string(number) + " did not stay up" + (said.empty() ? "" : ": " + said)); builds_painted_.clear(); });
        }
    }
    find_stage_game(running);
    // Stopped by the person: a game someone else left running in this folder is not put back on the Stage.
    const bool stopped = !running && stage_stopped_ == root;
    if (running) stage_stopped_.clear();
    if (!stopped && !running && !(build_played_ && build_played_alone_) && stage_found_) address = "http://localhost:" + std::to_string(stage_found_) + "/";
    const bool web = Rweb_is_available();
    const bool playing = !address.empty() && web;
    const bool old_playing = !old_address.empty() && web;
    show(id("stage.empty"), !playing && !old_playing);
    show(id("stage.screen"), playing);
    show(id("stage.screen.old"), old_playing);
    if (old_playing && old_address != build_address_) {
        build_address_ = old_address;
        if (!Rwidget_is_valid(build_web_)) {
            build_web_ = Rwidget_add_child(id("stage.screen.old"), Rweb_view_create());
            Rslot_set_halign(build_web_, R_HALIGN_FILL);
            Rslot_set_valign(build_web_, R_VALIGN_FILL);
            Rwidget_set_accessible_name(build_web_, "The earlier build");
            Rweb_view_set_corner_radius(build_web_, 12.0f);
            Rweb_view_set_frames(build_web_, R_WEB_FRAMES_JPEG, 90);
            setup_stage_web();
        }
        Rweb_view_load_url(build_web_, stage_url(old_address).c_str());
    }
    show(id("stage.stop"), running || playing);
    show(id("stage.restart"), running);
    show(id("stage.more"), stage_has_build_ || !address.empty());
    stage_address_shown_ = address;
    if (!playing) {
        set_text(id("stage.empty.title"), project_store_.run.empty() ? "No way to start the game yet" : running ? "The game is starting…" : address.empty() && running ? "Waiting for the game's address…" : "The game is not running");
        set_text(id("stage.empty.words"), project_store_.run.empty() ? "Stellar does not know how to start it yet. The engine engineer can give it one command that starts it; then it plays here."
                                          : !web && running ? "It plays here with a Chromium browser (Chromium, Chrome, Edge or Brave). Until then, open it in your own browser."
                                          : "It runs with its own command, " + project_store_.run + ", and plays here, the studio around it.");
        if (stopped) {
            set_text(id("stage.empty.title"), "The game is stopped");
            set_text(id("stage.empty.words"), "Nothing of it is running. Start the game plays it again from the beginning.");
        }
        Rbutton_set_text(id("stage.start"), running ? "Restart it" : "Start the game");
        show(id("stage.start"), !project_store_.run.empty() && !(running && address.empty()));
        show(id("stage.make"), project_store_.run.empty() && !run_working());
    } else if (address != stage_address_) {
        stage_address_ = address;
        if (!Rwidget_is_valid(stage_web_)) {
            stage_web_ = Rwidget_add_child(id("stage.screen"), Rweb_view_create());
            Rslot_set_halign(stage_web_, R_HALIGN_FILL);
            Rslot_set_valign(stage_web_, R_VALIGN_FILL);
            Rwidget_set_accessible_name(stage_web_, "The game");
            Rweb_view_set_input_callback(stage_web_, [](Rid, const REvent* event, void* user) -> int { return static_cast<App*>(user)->stage_pointed(event) ? R_TRUE : R_FALSE; }, this);
            Rweb_view_set_corner_radius(stage_web_, 12.0f);
            // A game moves every frame: as PNG a full screen of it is three megabytes a frame and nine a second
            // reach the Stage; as JPEG they all do.
            Rweb_view_set_frames(stage_web_, R_WEB_FRAMES_JPEG, 90);
            setup_stage_web();
        }
        game_runtime_ = {}, game_runtime_known_ = false, stage_loaded_ = std::chrono::steady_clock::now();
        Rweb_view_load_url(stage_web_, stage_url(address).c_str());
        scene_at_ = {};
        scene_taken_ = false;
        stage_played_ = latest ? latest->id : std::string();
    } else if (latest && latest->id != stage_played_ && !run_working()) {
        // A newer build: the page on screen is the one before it.
        stage_played_ = latest->id;
        game_runtime_ = {}, game_runtime_known_ = false, stage_loaded_ = std::chrono::steady_clock::now();
        Rweb_view_reload(stage_web_);
        scene_at_ = {};
        scene_taken_ = false;
    }

    // The crew: the workspace's agents, the one at work first, with what it is doing.
    const auto crew = id("stage.crew");
    clear(crew);
    const bool working = lead_process_ && lead_process_->running();
    const std::string lead = lead_agent_.empty() ? std::string("orchestrator") : lead_agent_;
    const char* doing = Rlabel_get_text(id("composer.strip.action"));
    std::vector<const AgentDefinition*> order;
    for (const auto& agent : agents_) if (agent.name == lead) order.insert(order.begin(), &agent); else order.push_back(&agent);
    int shown = 0, tint = 0;
    // The crew is the studio's: Stellar's own helpers for code are not listed among it. The code reviewer is,
    // once the game asked for one: its Studio Bible names it among how the crew works.
    static std::string bible_key;
    static bool reviewer_asked = false;
    const auto bible_file = workspace_.root() / "notes" / "studio-bible.md";
    std::error_code stamp_error;
    const auto stamp = std::filesystem::last_write_time(bible_file, stamp_error);
    if (const auto key = bible_file.string() + (stamp_error ? std::string("-") : std::to_string(static_cast<long long>(stamp.time_since_epoch().count()))); key != bible_key) {
        bible_key = key;
        std::string words;
        try { words = read_file(bible_file); } catch (const std::exception&) {}   // (no Bible yet: nobody asked)
        std::transform(words.begin(), words.end(), words.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        reviewer_asked = words.find("code-reviewer") != std::string::npos || words.find("code reviewer") != std::string::npos;
    }
    for (const auto* agent : order) {
        if (agent->name == "wiki-curator" || (agent->name == "code-reviewer" && !reviewer_asked) || shown >= 9) continue;
        const bool busy = working && agent->name == lead;
        const auto line = row_box(crew, 10.0f);
        Rslot_set_padding(line, 0, 7, 0, 7);
        const auto ring = Rwidget_add_child(line, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(ring, 30.0f, 30.0f);
        Rborder_set_corner_radius(ring, 15, 15, 15, 15);
        Rslot_set_valign(ring, R_VALIGN_CENTER);
        Rwidget_set_color_role(ring, R_COLOR_PANEL, R_COLOR_WINDOW, 1.0f);
        Rborder_set_outline_role(ring, 1, kTints[tint % 4], busy ? 1.0f : 0.55f);
        // The agent's own sign, as on the Agents page and in Chat, not its initials.
        const auto sign = Rwidget_add_child(ring, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(sign, 15.0f, 15.0f);
        Rslot_set_halign(sign, R_HALIGN_CENTER);
        Rslot_set_valign(sign, R_VALIGN_CENTER);
        Rwidget_set_accessible_hidden(sign, R_TRUE);
        if (const auto texture = agent_sign(*agent); Rtexture_is_valid(texture)) Rimage_set_texture(sign, texture);
        Rimage_set_tint_role(sign, kTints[tint % 4], 1.0f);
        const auto words = Rwidget_add_child(line, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(words, 1);
        Rslot_set_fill(words, 1.0f);
        const auto role = studio_role(agent->name);
        const bool director = !role && agent->orchestrator;   // (in a game the lead is the studio's creative director)
        std::string named = role ? role->title : director ? "Creative director" : agent->name;
        if (!named.empty()) named[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(named[0])));
        for (auto& c : named) if (c == '-') c = ' ';
        text(words, named, nullptr, 13.0f);
        std::string now_doing = doing ? doing : "";
        while (!now_doing.empty() && (now_doing.front() == ' ' || now_doing.rfind("·", 0) == 0)) now_doing.erase(0, now_doing.front() == ' ' ? 1 : std::string("·").size());
        const auto what = text(words, busy ? (!now_doing.empty() ? now_doing : std::string("At work")) : role ? std::string(role->craft) : director ? std::string("Leads the crew · holds the game to its Bible") : agent->description, "muted", 12.0f);
        Rlabel_set_ellipsis(what, R_TRUE);
        const auto state = text(line, busy ? "now" : "ready", busy ? nullptr : "muted", 11.0f);
        if (busy) Rwidget_set_color_role(state, R_COLOR_TEXT, R_COLOR_SUCCESS, 1.0f);
        ++shown, ++tint;
    }
    set_text(id("stage.crew.count"), working ? "1 at work" : std::to_string(shown) + " ready");

    fill_milestone();
    fill_builds();

    // The game's health, each line opening its tab of the studio pane.
    const auto health = id("stage.health");
    clear(health);
    // Content is read from the files and a playtest may be older than this setup: next to "No way to start
    // the game yet" the verdicts say where they come from, so they do not read as a game that ran and broke.
    Rwidget_set_visibility(id("stage.health.source"), project_store_.run.empty() ? R_VISIBLE : R_COLLAPSED);
    const auto line = [&](const char* icon, const char* name, const std::string& state, RColorRole tone, int tab, const std::string& tip) {
        const auto button = Rwidget_add_child(health, controls::button("", controls::Button::Flat));
        Rslot_set_halign(button, R_HALIGN_FILL);
        Rwidget_set_size(button, -1.0f, 36.0f);
        Rwidget_set_metric(button, R_METRIC_PADDING_X, 6.0f);
        Rwidget_set_accessible_name(button, (std::string(name) + ": " + state).c_str());
        // the row's words are the studio's ("4-colour lock"); its tooltip says them plainly
        Rwidget_set_tooltip(button, tip.c_str());
        Rwidget_set_accessible_description(button, tip.c_str());
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(static_cast<std::uintptr_t>(tab + 1)));
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const int tab = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender))) - 1;
            app.encore_pending_.push_back([&app, tab] {
                // (the look opens on its pictures, when there are any)
                if (tab == 1 && !app.look_board_.options.empty()) app.show_looks(true);
                else app.open_studio_tab(tab);
            });
        }, this);
        const auto inner = row_box(button, 10.0f);
        Rwidget_set_hit_testable(inner, R_FALSE);
        Rslot_set_valign(inner, R_VALIGN_CENTER);
        const auto image = [&](const char* name, float size, RColorRole role) {
            const auto sign = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(sign, size, size);
            Rimage_set_texture(sign, icon_texture(name));
            Rimage_set_tint_role(sign, role, 1.0f);
            Rwidget_set_hit_testable(sign, R_FALSE);
            Rslot_set_valign(sign, R_VALIGN_CENTER);
        };
        // The place's own icon stays in the text colour; the verdict carries a shape as well as a
        // colour (check, alert, close), so it reads without colour; the chevron says it opens a tab.
        image(icon, 15.0f, R_COLOR_TEXT);
        Rslot_set_fill(text(inner, name, nullptr, 13.0f), 1.0f);
        const char* verdict = tone == R_COLOR_SUCCESS ? "check" : tone == R_COLOR_WARNING ? "alert" : tone == R_COLOR_DANGER ? "close" : nullptr;
        if (verdict) image(verdict, 13.0f, tone);
        const auto said = text(inner, state, nullptr, 12.0f);
        Rwidget_set_color_role(said, R_COLOR_TEXT, tone, 1.0f);
        image("chevron-right", 12.0f, R_COLOR_TEXT_PLACEHOLDER);
    };
    const auto content = validate_content(root);
    if (content.known) line("table", "Content", content.problems() ? std::to_string(content.problems()) + (content.problems() == 1 ? " problem" : " problems")
                                                 : content.findings.empty() ? "clean" : std::to_string(content.findings.size()) + " warnings",
                            content.problems() ? R_COLOR_DANGER : content.findings.empty() ? R_COLOR_SUCCESS : R_COLOR_WARNING, 3,
                            "The game's data (zones, quests, items) checked against each other");
    const auto ghosts = read_ghost_runs(root);
    // (the playtest's own verdict once the pane has read it: "Same 3 problems as last time")
    const bool judged = playtest_verdict_.plays > 0 && playtest_verdict_.plays == static_cast<int>(ghosts.runs.size());
    const int stuck = static_cast<int>(std::min<size_t>(ghosts.spots.size(), 3));
    line("ghost", "Playtest", ghosts.runs.empty() ? "no playtest yet" : judged ? playtest_verdict_.headline
                              : stuck == 0 ? "no place where players get stuck" : std::to_string(stuck) + (stuck == 1 ? " problem" : " problems"),
         ghosts.runs.empty() ? R_COLOR_TEXT_DISABLED : stuck == 0 ? R_COLOR_SUCCESS : judged && playtest_verdict_.tone == 1 ? R_COLOR_SUCCESS : R_COLOR_WARNING, 0,
         ghosts.runs.empty() ? "Nobody has played the game yet: a playtest shows where players get stuck"
                             : "Where players got stuck when the playtester played the game");
    // The look is judged by what is seen: a lock that exists says nothing of the picture.
    {
        const auto* chosen = look_board_.pick();
        std::string said;
        RColorRole tone = R_COLOR_WARNING;
        if (scene_taken_ && scene_.empty()) said = std::to_string(static_cast<int>(scene_.flat * 100.0f + 0.5f)) + "% one flat colour";
        else if (look_board_.waits()) said = "yours to choose", tone = R_COLOR_TEXT;
        else if (look_review_.verdict == LookVerdict::Prototype) said = "still a prototype";
        else if (look_review_.verdict == LookVerdict::Close) said = "close to your choice", tone = R_COLOR_TEXT;
        else if (look_review_.verdict == LookVerdict::There) said = "as you chose it", tone = R_COLOR_SUCCESS;
        else said = chosen ? "not built yet" : "no look chosen", tone = R_COLOR_TEXT_DISABLED;
        std::string tip = chosen ? "Held to the picture you chose: " + chosen->name : "Nobody has chosen what the game should look like yet";
        if (!look_review_.why.empty()) tip += ". " + look_review_.why;
        for (const auto& gap : look_review_.gaps) tip += "\n· " + gap;
        line("feel", "Look", said, tone, 1, tip);
    }
    const auto sims = read_balance_sims(root);
    int stretches = 0;
    for (const auto& sim : sims) stretches += static_cast<int>(sim.marks.size());
    line("activity", "Balance", sims.empty() ? "not simulated" : stretches ? std::to_string(stretches) + (stretches == 1 ? " stretch to look at" : " stretches to look at") : "on the curve",
         sims.empty() ? R_COLOR_TEXT_DISABLED : stretches ? R_COLOR_WARNING : R_COLOR_SUCCESS, 2,
         sims.empty() ? "Nobody has simulated how hard the game gets yet"
                      : "Stretches where the simulated game gets too hard or too easy");

    // Where the game is: the phase and its gate (a large game), or the tasks ahead (a small one).
    const auto gate = id("stage.gate");
    clear(gate);
    std::string phase, criteria;
    {
        std::ifstream in(root / "notes" / "production.md");
        for (std::string line_text; std::getline(in, line_text);) {
            if (line_text.find("← here") == std::string::npos) continue;
            if (const auto a = line_text.find("**"), b = line_text.find("**", line_text.find("**") + 2); a != std::string::npos && b != std::string::npos) phase = line_text.substr(a + 2, b - a - 2);
            std::string next;
            if (std::getline(in, next)) if (const auto at = next.find("Gate:"); at != std::string::npos) criteria = next.substr(at + 5);
            break;
        }
    }
    const auto item = [&](const std::string& words, bool first) {
        const auto row = row_box(gate, 10.0f);
        Rslot_set_padding(row, 0, 4, 0, 4);
        const auto dot = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(dot, 8.0f, 8.0f);
        Rborder_set_corner_radius(dot, 4, 4, 4, 4);
        Rslot_set_valign(dot, R_VALIGN_TOP);
        Rslot_set_padding(dot, 0, 6, 0, 0);
        if (first) Rwidget_set_color_role(dot, R_COLOR_PANEL, R_COLOR_ACCENT, 1.0f);
        else Rborder_set_outline_role(dot, 1, R_COLOR_BORDER, 1.0f);
        Rslot_set_fill(text(row, words, first ? nullptr : "muted", 13.0f, true), 1.0f);
    };
    if (!phase.empty()) {
        set_text(id("stage.phase"), phase);
        set_text(id("stage.phase.count"), "its gate");
        std::stringstream parts(criteria);
        bool first = true;
        for (std::string part; std::getline(parts, part, ';');) {
            while (!part.empty() && (part.front() == ' ')) part.erase(0, 1);
            while (!part.empty() && (part.back() == '.' || part.back() == ' ')) part.pop_back();
            if (!part.empty()) item(part, first), first = false;
        }
    } else {
        set_text(id("stage.phase"), "Next");
        set_text(id("stage.phase.count"), project_store_.next.empty() ? "" : std::to_string(project_store_.next.size()) + " ahead");
        bool first = true;
        for (const auto& task : project_store_.next) { item(task.title, first); first = false; }
        if (project_store_.next.empty()) item("Every task of the plan is done: say what comes next below", true);
    }
    // no plan at all (no phase, nothing done, nothing ahead): nothing to say there yet
    show(Rwidget_get_parent(gate), !(phase.empty() && project_store_.next.empty() && project_store_.first.empty()));
}

// The line under the game: what is said goes to the studio as a message, and the Stage stays.
void App::direct_studio() {
    const std::string said = Rtext_editor_get_text(id("stage.prompt"));
    if (said.find_first_not_of(" \t\n") == std::string::npos) return;
    Rtext_editor_set_text(id("stage.prompt"), "");
    Rtext_editor_set_text(id("composer"), said.c_str());
    composer_changed();
    start_run();
    place_run_ = "stage";
    show_stage();
    set_status("Sent to the studio · the crew's work shows here, the conversation in Chat");
}

// A health line: the studio pane at that tab, on the Stage when it is asked from there (the Stage
// stays), beside the chat otherwise.
void App::open_studio_tab(int tab) {
    if (!stage_shown()) {
        set_active_view(id("center.tabs"), 0);
        refresh_navigation();
    }
    open_ghosts();
    set_studio_tab(tab);
}

bool App::stage_action(const std::string& name) {
    if (name == "nav.stage") show_stage();
    // (the Studio Bible and the production notes are files, Files has them; playtests, data and the
    //  rest of the game's health open from the Stage's Health)
    else if (name == "stage.start" || name == "stage.restart") start_game();
    else if (name == "stage.stop") stop_game();
    else if (name == "stage.more") open_stage_menu();
    else if (name == "stage.make") {
        // the empty Stage's one action: the studio sets up the command that starts the game
        Rtext_editor_set_text(id("stage.prompt"), "Set the game up so one command starts it and prints its address (like `npm run dev`, or a static server for a web export), check that it starts, then write that command as \"run\" in .stellar/project.json so it plays on the Stage.");
        direct_studio();
    }
    else if (name == "stage.outside") { if (!stage_address_shown_.empty()) Ropen_url(stage_address_shown_.c_str()); }
    else if (name == "stage.review") {
        if (stage_build_checkpoint_.empty()) return true;
        run_close_checkpoint_id_ = stage_build_checkpoint_;
        Raction_fire("checkpoint.review", id("stage.more.button"));
    } else if (name == "stage.send") submit_place(9);
    else return false;
    return true;
}

} // namespace stellar
