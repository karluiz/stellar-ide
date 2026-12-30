// A new project with the Captain: one sentence, a draft the person settles, then a folder that works
// in its own tab. The + menu opens it in the Captain's panel (Begin, Drawing, Plan, Clone); "Make it"
// opens the new workspace on its sky, where the first run lights what the project is made of; going
// in shows the chat with the running page beside it, and what comes next over the composer.
// What is read, drafted and made is in src/core/new_project.cpp; this is how it is shown and run.
#include "app.hpp"
#include "captain_mark.hpp"
#include "controls.hpp"
#include "empty_signs.hpp"

#include <regex>
#include <cstdio>
#include <map>
#include <functional>
#include <raven_web.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <unistd.h>
#include <vector>

namespace stellar {
namespace fs = std::filesystem;
namespace {

std::string cut(const std::string& text, size_t bytes) {
    if (text.size() <= bytes) return text;
    while (bytes > 0 && (static_cast<unsigned char>(text[bytes]) & 0xC0) == 0x80) --bytes;
    return text.substr(0, bytes) + "…";
}

std::string trimmed(const std::string& text) {
    const auto from = text.find_first_not_of(" \t\r\n");
    return from == std::string::npos ? std::string() : text.substr(from, text.find_last_not_of(" \t\r\n") - from + 1);
}

// "~/Sources"
std::string short_path(const fs::path& path) {
    auto text = path.string();
    if (const char* home = std::getenv("HOME"); home && *home && (text == home || text.rfind(std::string(home) + "/", 0) == 0)) text = "~" + text.substr(std::string(home).size());
    return text;
}

Rid label(Rid parent, const std::string& text, const char* style = nullptr, float size = 0.0f, bool wrap = false) {
    const auto item = Rwidget_add_child(parent, Rlabel_create(text.c_str()));
    if (style) Rwidget_set_class(item, style);
    if (size > 0.0f) Rlabel_set_text_size(item, size);
    if (wrap) Rlabel_set_wrap(item, R_TRUE);
    Rslot_set_valign(item, R_VALIGN_CENTER);
    return item;
}

Rid box(Rid parent, bool vertical, float spacing) {
    const auto item = Rwidget_add_child(parent, Rwidget_create(vertical ? R_WIDGET_VBOX : R_WIDGET_HBOX));
    Rpanel_set_spacing(item, spacing);
    return item;
}

Rid icon(Rid parent, Rid texture, float size) {
    const auto item = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(item, size, size);
    Rwidget_set_hit_testable(item, R_FALSE);
    Rwidget_set_accessible_hidden(item, R_TRUE);
    Rslot_set_valign(item, R_VALIGN_CENTER);
    Rimage_set_tint_text(item, R_TRUE);
    if (Rtexture_is_valid(texture)) Rimage_set_texture(item, texture);
    return item;
}

void set_label(Rid label, const std::string& text) {
    const char* shown = Rlabel_get_text(label);
    if (!shown || text != shown) Rlabel_set_text(label, text.c_str());
}

std::string crew_words(const ProjectPlan& plan) {
    std::string out = plan.kind == "build" ? "orchestrator, code-reviewer" : "orchestrator";
    if (plan.game) for (const auto& name : studio_core_crew())
        if (std::none_of(plan.agents.begin(), plan.agents.end(), [&](const auto& one) { return one.name == name; })) out += ", " + name;
    for (const auto& agent : plan.agents) out += ", " + agent.name;
    return out;
}

// Links that leave the running app open in the person's own browser; its own stay in the page.
const char* kAppPage = R"js((() => {
  if (window.__stellarApp) return;
  window.__stellarApp = true;
  document.addEventListener('click', (event) => {
    const link = event.target.closest && event.target.closest('a[href]');
    if (!link || event.defaultPrevented || !/^https?:$/.test(link.protocol) || link.origin === location.origin) return;
    event.preventDefault();
    window.raven.postMessage('link:' + link.href);
  });
})())js";

} // namespace

// ---- The doors: the + menu's "New project" and "Clone a repository" -----------------------------

void App::begin_project() {
    if (!captain_open()) open_captain();
    if (!captain_open()) return;
    auto& made = new_project_;
    if (made.parent.empty()) made.parent = project_home(session_.tabs());
    if (!made.working && !made.drafted) read_project_neighbours();
    project_go(made.working ? CaptainView::Drawing : made.drafted ? CaptainView::Plan : CaptainView::Begin);
}

void App::begin_clone() {
    if (!captain_open()) open_captain();
    if (!captain_open()) return;
    if (new_project_.parent.empty()) new_project_.parent = project_home(session_.tabs());
    new_project_.error.clear();
    project_go(CaptainView::Clone);
}

bool App::project_view() const {
    return captain_view_ == CaptainView::Begin || captain_view_ == CaptainView::Drawing || captain_view_ == CaptainView::Plan || captain_view_ == CaptainView::Clone ||
           captain_view_ == CaptainView::Game;
}

void App::project_go(CaptainView view) {
    captain_view_ = view;
    captain_selected_ = -1;
    const auto field = id("captain.ask");
    Rtext_input_set_text(field, view == CaptainView::Begin ? new_project_.idea.c_str() : view == CaptainView::Clone ? new_project_.address.c_str() : "");
    Rscroll_box_set_offset(id("captain.scroll"), 0.0f, 0.0f);
    render_captain();
    Rwidget_focus(field);
}

// How the projects open in tabs are built, read off the interface thread.
void App::read_project_neighbours() {
    if (new_project_.reading.valid()) return;
    std::vector<fs::path> roots{workspace_.root()};
    for (const auto& root : session_.tabs()) if (root != workspace_.root()) roots.push_back(root);
    for (const auto& root : new_project_.more) if (std::find(roots.begin(), roots.end(), root) == roots.end()) roots.push_back(root);
    new_project_.reading = std::async(std::launch::async, [roots] {
        std::vector<ProjectNeighbour> out;
        for (const auto& root : roots) out.push_back(project_neighbour(root));
        return out;
    });
}

std::string App::project_placeholder() const {
    switch (captain_view_) {
    case CaptainView::Begin: return "What is this space for?";
    case CaptainView::Plan: return "Change anything, in your own words";
    case CaptainView::Clone: return "owner/name, or a Git address";
    case CaptainView::Game: return "The game, in a sentence";
    default: return "";
    }
}

// Enter in the field.
void App::project_commit(const std::string& text) {
    if (captain_view_ == CaptainView::Begin && nebula_chosen()) begin_game_steps();   // a game goes through its steps first
    else if (captain_view_ == CaptainView::Begin) draw_project({});
    else if (captain_view_ == CaptainView::Game) game_step_to(new_project_.game_step + 1);
    else if (captain_view_ == CaptainView::Plan && !trimmed(text).empty()) draw_project(trimmed(text));
    else if (captain_view_ == CaptainView::Clone) clone_project();
}

// ---- Begin ---------------------------------------------------------------------------------------

void App::render_project_begin(Rid body) {
    auto& made = new_project_;
    begin_stepper_ = render_game_stepper(body, 0);   // (a game's: shown on the game page)
    const auto head = box(body, true, 6.0f);
    begin_eyebrow_ = label(head, "NEBULA · STELLAR CREATIVE", "section", 12.0f);
    Rwidget_set_color_role(begin_eyebrow_, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    begin_title_ = label(head, "Say it in a sentence.", "title display", 26.0f);
    Rlabel_set_font(begin_title_, display_font());
    begin_detail_ = label(head, "", "muted", 0.0f, true);
    // The studio crew that comes with a game: its three first, the rest on call.
    begin_crew_ = Rwidget_add_child(head, Rwidget_create(R_WIDGET_WRAP_BOX));
    Rpanel_set_spacing(begin_crew_, 6.0f);
    Rslot_set_padding(begin_crew_, 0, 4, 0, 0);
    Rwidget_set_accessible_name(begin_crew_, "The studio crew that comes along");
    for (const auto& name : studio_core_crew()) {
        const auto* role = studio_role(name);
        const auto chip = Rwidget_add_child(begin_crew_, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_padding(chip, 10, 4, 10, 4);
        Rborder_set_corner_radius(chip, 10, 10, 10, 10);
        Rwidget_set_color_role(chip, R_COLOR_PANEL, R_COLOR_CONTROL, 0.8f);
        Rwidget_set_tooltip(chip, (std::string(role->does) + " · " + role->craft).c_str());
        label(chip, role->title, nullptr, 13.0f);
    }
    Rslot_set_padding(label(begin_crew_, "and " + std::to_string(studio_crew().size() - studio_core_crew().size()) + " more on call: levels, systems, story, art, sound, engine, trailer", "muted", 13.0f), 2, 5, 0, 0);
    // The game understood so far, under the crew: it builds itself as the sentence is typed.
    begin_understood_ = Rwidget_add_child(head, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(begin_understood_, 8.0f);
    Rslot_set_padding(begin_understood_, 0, 10, 0, 0);
    Rwidget_set_accessible_name(begin_understood_, "What Stellar understands of the game");
    understood_shown_.clear();
    understood_keys_.clear();
    show_nebula_head();
    show_understanding(Rtext_input_get_text(id("captain.ask")));
    if (!made.error.empty()) set_label_danger(label(head, made.error, nullptr, 13.0f, true), true);
    render_ideas(body);

    // What goes along, whatever the space is for. A choice keeps the words typed so far.
    const auto again = [this] {
        new_project_.idea = Rtext_input_get_text(id("captain.ask"));
        render_captain();
        Rwidget_focus(id("captain.ask"));
    };
    Rwidget_set_accessible_hidden(Rwidget_add_child(body, Rwidget_create(R_WIDGET_SEPARATOR)), R_TRUE);
    const auto along = Rwidget_add_child(body, Rwidget_create(R_WIDGET_WRAP_BOX));
    Rpanel_set_spacing(along, 8.0f);
    Rslot_set_padding(label(along, "Take along", "muted", 13.0f), 0, 8, 6, 0);
    const auto chip = [&](const char* sign, const std::string& text, bool chosen, std::function<void()> act, const char* tip) {
        const auto button = captain_button("", chosen ? controls::Button::Secondary : controls::Button::Quiet, std::move(act), tip);
        Rwidget_add_child(along, button);
        if (chosen) Rwidget_set_class(button, "row-chosen");
        Rwidget_set_accessible_name(button, text.c_str());
        Rwidget_set_accessible_role(button, R_ROLE_CHECKBOX);
        Rwidget_set_accessible_checked(button, chosen ? 1 : 0);
        const auto row = box(button, false, 8.0f);
        Rwidget_set_hit_testable(row, R_FALSE);
        Rslot_set_valign(row, R_VALIGN_CENTER);
        icon(row, icon_texture(chosen ? "check" : sign), 15.0f);
        label(row, text);
    };
    std::string names;
    for (const auto& file : made.files) names += (names.empty() ? "" : "\n") + file.filename().string();
    chip("attach", made.files.empty() ? "Notes, a PDF or pictures" : std::to_string(made.files.size()) + (made.files.size() == 1 ? " file" : " files"), !made.files.empty(), [this, again] {
        auto& files = new_project_.files;
        if (!files.empty()) { files.clear(); return again(); }
        RFileDialogDesc desc{};
        desc.parent = window_;
        desc.title = "What the space begins with";
        desc.flags = R_FILE_DIALOG_MULTIPLE;
        if (Rfile_dialog_open(&desc)) for (int i = 0; i < Rfile_dialog_get_result_count() && files.size() < 12; ++i) {
            std::error_code error;
            const fs::path file = Rfile_dialog_get_result(i);
            if (fs::is_regular_file(file, error) && fs::file_size(file, error) < 30u * 1024u * 1024u) files.push_back(file);
        }
        again();
    }, names.empty() ? "They are read first, and copied in" : names.c_str());
    if (!transcript_text_.empty() && !current_thread_id_.empty()) chip("nav-chat", "This chat", made.chat, [this, again] {
        new_project_.chat = !new_project_.chat;
        again();
    }, "Its words move into the space");
    if (!tesseract_.empty()) chip("nav-canvas", "The design in Tesseract", made.design, [this, again] {
        new_project_.design = !new_project_.design;
        again();
    }, "Its screens become the first task");
    chip("worlds", "The setup of another project…", false, [this, again] {
        RFileDialogDesc desc{};
        desc.parent = window_;
        desc.title = "A project whose setup you like";
        const auto start = new_project_.parent.string();
        desc.directory = start.c_str();
        if (const char* chosen = Rfile_dialog_select_folder(&desc)) {
            const fs::path root = SessionStore::normalize(chosen);
            new_project_.more.push_back(root);
            new_project_.like = root.filename().string();
            new_project_.kind = "build";
            new_project_.picked = 0;
            new_project_.page = 0;
            read_project_neighbours();
        }
        again();
    }, "It is read, never changed");
    // What is there already is opened, not planned.
    const auto there = Rwidget_add_child(body, Rwidget_create(R_WIDGET_WRAP_BOX));
    Rpanel_set_spacing(there, 8.0f);
    Rslot_set_padding(label(there, "Or open", "muted", 13.0f), 0, 8, 6, 0);
    const auto open = [&](const char* sign, const char* words, std::function<void()> act, const char* tip) {
        const auto button = captain_button(words, controls::Button::Quiet, std::move(act), tip);
        Rbutton_set_icon(button, icon_texture(sign), 0.0f);
        Rwidget_add_child(there, button);
    };
    open("files", "A folder on this computer", [this] { close_captain(); open_workspace(); }, "An agent works in it with you");
    open("clone", "A repository from its address", [this] { begin_clone(); }, "It is cloned, then opened");
}

// A first launch has nowhere to work yet: once the opening is over, the door of a new space stands open.
void App::offer_first_space() {
    if (first_space_offered_ || splash_.active()) return;
    first_space_offered_ = true;
    if (workspace_.root() == SessionStore::normalize(SessionStore::start_place())) begin_project();
}

// ---- Drawing the plan ----------------------------------------------------------------------------

void App::draw_project(const std::string& change) {
    auto& made = new_project_;
    if (captain_view_ == CaptainView::Begin || captain_view_ == CaptainView::Game) made.idea = trimmed(Rtext_input_get_text(id("captain.ask")));
    made.error.clear();
    if (made.idea.empty()) {
        made.error = "Say what it is first: a few words are enough.";
        render_captain();
        return Rwidget_focus(id("captain.ask"));
    }
    made.change = change;
    made.wanted = true;
    made.working = true;
    made.turn = {};
    made.turn.doing = change.empty() ? "Looking at how you build things" : "Reading the plan again";
    made.since = std::chrono::steady_clock::now();
    made.scene = {};
    project_go(CaptainView::Drawing);
}

// Once the neighbours are read. The run works in a folder of its own that holds only what it was
// given, and it may only read.
void App::start_project_draft() {
    auto& made = new_project_;
    made.wanted = false;
    const auto fail = [&](const std::string& why) {
        made.working = false;
        made.error = why;
        if (project_view() && captain_open()) project_go(made.drafted ? CaptainView::Plan : CaptainView::Begin);
    };
    std::error_code error;
    made.folder = fs::temp_directory_path(error) / ("stellar-project-" + std::to_string(getpid()));
    fs::remove_all(made.folder, error);
    if (!fs::create_directories(made.folder, error)) return fail("There is no room for a temporary folder: " + error.message());
    ProjectAsk ask;
    ask.idea = made.idea;
    ask.change = made.change;
    ask.draft = made.drafted ? &made.draft : nullptr;
    ask.like = made.like;
    ask.kind = made.kind;
    if (made.stepped && made.kind == "game") ask.studio = &made.studio;   // (the steps of a game, not of a space chosen after)
    ask.neighbours = made.neighbours;
    ask.materials = project_materials();
    for (auto& one : ask.materials) for (auto& file : one.files) {
        fs::copy_file(file, made.folder / file.filename(), fs::copy_options::overwrite_existing, error);
        if (error) return fail(file.filename().string() + " could not be read: " + error.message());
    }
    for (const auto& entry : fs::directory_iterator(made.parent, fs::directory_options::skip_permission_denied, error)) if (entry.is_directory(error)) ask.taken.push_back(entry.path().filename().string());
    RunOptions options;
    options.working_directory = made.folder;
    options.prompt = project_prompt(ask);
    options.read_only = true;
    options.harness = made.turn.harness = captain_harness();
    const auto& profile = profile_store_.data;
    const auto models = harness_models(options.harness), efforts = harness_efforts(options.harness);
    if (std::find(models.begin(), models.end(), profile.captain_model) != models.end()) options.model = profile.captain_model;
    if (std::find(efforts.begin(), efforts.end(), profile.captain_effort) != efforts.end()) options.effort = profile.captain_effort;
    if (!made.process) made.process = std::make_unique<HostedRun>(*core_);
    std::string why;
    if (!made.process->start(options, why)) fail("The Captain could not be reached: " + why);
}

std::vector<ProjectMaterial> App::project_materials() const {
    std::vector<ProjectMaterial> out;
    const auto& made = new_project_;
    if (made.chat && !transcript_text_.empty()) out.push_back({"The chat “" + (run_title_.empty() ? std::string("untitled") : run_title_) + "”", transcript_text_, {}, {}});
    if (made.design && !tesseract_.empty()) {
        ProjectMaterial design;
        design.title = "A design made in Tesseract, Stellar's own canvas";
        design.design = workspace_.root() / ".stellar" / "tesseract.json";
        try { design.text = "Its document (it moves into the project as .stellar/tesseract.json):\n" + read_file(design.design); } catch (const std::exception&) {}
        out.push_back(std::move(design));
    }
    if (!made.files.empty()) {
        ProjectMaterial files{"Files the person chose", {}, made.files, {}};
        for (const auto& file : made.files) {
            std::error_code error;
            if (fs::file_size(file, error) > 24000 || error) continue;
            try {
                const auto text = read_file(file);
                if (is_valid_utf8(text) && text.find('\0') == std::string::npos) files.text += "\n### " + file.filename().string() + "\n" + text + "\n";
            } catch (const std::exception&) {}
        }
        out.push_back(std::move(files));
    }
    return out;
}

void App::stop_project_draft() {
    auto& made = new_project_;
    if (made.process && made.process->running()) made.process->stop();
    if (made.process) made.process->drain();
    made.working = made.wanted = false;
    project_go(made.drafted ? CaptainView::Plan : CaptainView::Begin);
}

void App::render_project_drawing(Rid body) {
    auto& made = new_project_;
    const auto head = box(body, true, 6.0f);
    label(head, "“" + cut(made.change.empty() ? made.idea : made.change, 220) + "”", "muted", 13.0f, true);
    Rlabel_set_font(label(head, made.change.empty() ? "Drawing the plan" : "Changing the plan", "title display", 26.0f), display_font());
    made.doing = label(head, made.turn.doing, "muted");
    const auto sky = Rwidget_add_child(body, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(sky, -1.0f, 230.0f);
    Rwidget_set_accessible_hidden(sky, R_TRUE);
    Rcustom_set_paint_callback(sky, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto view = app.scene_view(widget);
        paint_star_field(widget, painter, width, height, view);
        paint_project_scene(widget, painter, width, height, {}, view, app.new_project_.scene);
    }, this);
    made.sky = sky;
}

// ---- The plan ------------------------------------------------------------------------------------

void App::render_project_plan(Rid body) {
    auto& made = new_project_;
    const auto plan = project_settled(made.draft);
    made.shown = plan;
    if (plan.game && made.stepped) render_game_stepper(body, 6);
    const auto columns = box(body, false, 24.0f);
    const auto left = box(columns, true, 18.0f);
    Rslot_set_fill(left, 1.0f);
    const auto head = box(left, true, 6.0f);
    if (plan.game) Rwidget_set_color_role(label(head, "NEBULA · A GAME", "section", 12.0f), R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    label(head, "“" + cut(made.idea, 220) + "”", "muted", 13.0f, true);
    auto words = made.draft.headline;
    if (!words.empty() && words.back() != '.' && words.back() != '!' && words.back() != '?') words += ".";
    const auto open = made.draft.questions.size();
    if (open) words += open == 1 ? " One thing to settle." : open == 2 ? " Two things to settle." : " Three things to settle.";
    Rlabel_set_font(label(head, words, "title display", 25.0f, true), display_font());
    if (!made.error.empty()) set_label_danger(label(head, made.error, nullptr, 13.0f, true), true);

    for (size_t q = 0; q < made.draft.questions.size(); ++q) {
        const auto& question = made.draft.questions[q];
        const auto block = box(left, true, 7.0f);
        label(block, question.ask, nullptr, 0.0f, true);
        const auto frame = Rwidget_add_child(block, Rwidget_create(R_WIDGET_BORDER));
        Rslot_set_halign(frame, R_HALIGN_LEFT);
        Rborder_set_padding(frame, 3, 3, 3, 3);
        Rborder_set_corner_radius(frame, 9, 9, 9, 9);
        Rwidget_set_color_role(frame, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
        Rborder_set_outline_role(frame, 1, R_COLOR_BORDER, 1.0f);
        Rwidget_set_accessible_name(frame, question.ask.c_str());
        const auto row = box(frame, false, 2.0f);
        for (size_t o = 0; o < question.options.size(); ++o) {
            const auto button = captain_button(question.options[o].label.c_str(), controls::Button::Flat, [this, q, o] {
                auto& questions = new_project_.draft.questions;
                if (q >= questions.size() || o >= questions[q].options.size()) return;
                questions[q].chosen = o;
                render_captain();
            });
            controls::set_segment(button, question.chosen == o);
            Rwidget_add_child(row, button);
        }
    }

    const auto facts = box(left, true, 0.0f);
    const auto fact = [&](const char* name) {
        const auto line = Rwidget_add_child(facts, Rwidget_create(R_WIDGET_SEPARATOR));
        Rwidget_set_accessible_hidden(line, R_TRUE);
        const auto row = box(facts, false, 14.0f);
        Rslot_set_padding(row, 0, 10, 0, 10);
        const auto title = label(row, name, "muted", 13.0f);
        Rwidget_set_size(title, 86.0f, -1.0f);
        Rslot_set_valign(title, R_VALIGN_TOP);
        Rslot_set_padding(title, 0, 1, 0, 0);
        const auto content = box(row, true, 2.0f);
        Rslot_set_fill(content, 1.0f);
        return content;
    };
    {
        const auto content = fact("Place");
        const auto row = box(content, false, 8.0f);
        if (plan.ends == "moves") {
            // It works where the files are.
            const auto there = label(row, made.folder_there.empty() ? "Which folder?" : short_path(made.folder_there));
            Rslot_set_padding(there, 0, 0, 4, 0);
            Rwidget_add_child(row, captain_button(made.folder_there.empty() ? "Choose it…" : "Another…", controls::Button::Secondary, [this] {
                RFileDialogDesc desc{};
                desc.parent = window_;
                desc.title = "The folder to put in order";
                const auto start = new_project_.folder_there.string();
                desc.directory = start.c_str();
                if (const char* chosen = Rfile_dialog_select_folder(&desc)) new_project_.folder_there = SessionStore::normalize(chosen);
                render_captain();
            }));
            made.place = label(content, "Where it is: nothing is copied. Stellar keeps its own notes in a .stellar folder there", "muted", 13.0f, true);
        } else {
        const auto name = Rwidget_add_child(row, Rwidget_create(R_WIDGET_TEXT_INPUT));
        Rwidget_set_size(name, 220.0f, -1.0f);
        Rwidget_set_accessible_name(name, "Name of the project and its folder");
        Rtext_input_set_text(name, made.draft.name.c_str());
        Rwidget_add_child(row, captain_button("Elsewhere…", controls::Button::Flat, [this] {
            RFileDialogDesc desc{};
            desc.parent = window_;
            desc.title = "Where the project's folder goes";
            const auto start = new_project_.parent.string();
            desc.directory = start.c_str();
            if (const char* chosen = Rfile_dialog_select_folder(&desc)) new_project_.parent = chosen, new_project_.placed = true;
            render_captain();
        }, "Choose the folder it goes in"));
        made.place = label(content, "", "muted", 13.0f);
        Rlabel_set_ellipsis(made.place, R_TRUE);
        show_project_place();
        // A game is called something: three names from the words of its idea, a press takes one.
        if (made.kind == "game") {
            if (const auto ideas = studio_name_ideas(made.idea); !ideas.empty()) {
                const auto offers = Rwidget_add_child(content, Rwidget_create(R_WIDGET_WRAP_BOX));
                Rpanel_set_spacing(offers, 6.0f);
                Rwidget_set_accessible_name(offers, "Names for the game");
                const auto lead = label(offers, "Or call it", "muted", 13.0f);
                Rslot_set_valign(lead, R_VALIGN_CENTER);
                for (const auto& idea : ideas) {
                    const auto chip = captain_button(idea.c_str(), controls::Button::Quiet, [this, name, idea] {
                        new_project_.draft.name = project_folder_name(idea);
                        Rtext_input_set_text(name, new_project_.draft.name.c_str());
                        show_project_place();
                    }, "Take this name: the folder is named after it");
                    Rwidget_add_child(offers, chip);
                    Rwidget_set_size(chip, -1.0f, 28.0f);
                    Rwidget_set_metric(chip, R_METRIC_CORNER_RADIUS, 14.0f);
                }
            }
        }
        Rtext_input_set_changed_callback(name, [](Rid input, const char*, void* user) {
            auto& app = *static_cast<App*>(user);
            app.new_project_.draft.name = Rtext_input_get_text(input);
            app.show_project_place();
        }, this);
        Rwidget_set_event_callback(name, [](Rid, const REvent* event, void* user) -> int {
            if (event->type != R_EVENT_KEY_DOWN || event->key != R_KEY_ESCAPE) return R_FALSE;
            static_cast<App*>(user)->close_captain();
            return R_TRUE;
        }, this);
        }
    }
    const auto two = [&](const char* name, const std::string& first, const std::string& second) {
        const auto content = fact(name);
        label(content, first, nullptr, 0.0f, true);
        if (!second.empty()) label(content, second, "muted", 13.0f, true);
    };
    // A game: its Bible first, the answers the crew builds from.
    if (plan.game && !plan.bible.empty()) {
        const auto content = fact("The game");
        for (const auto& [name, value] : {std::pair{"Verb", plan.bible.verb}, {"Feeling", plan.bible.feeling}, {"Loss", plan.bible.loss},
                                          {"Reward", plan.bible.reward}, {"Session", plan.bible.session}, {"Look", plan.bible.look}}) {
            if (value.empty()) continue;
            const auto row = box(content, false, 10.0f);
            Rslot_set_padding(row, 0, 1, 0, 1);
            Rwidget_set_size(label(row, name, "muted", 13.0f), 64.0f, -1.0f);
            Rslot_set_fill(label(row, value, nullptr, 0.0f, true), 1.0f);
        }
        label(content, "Kept in notes/studio-bible.md: every agent of the crew reads it first", "muted", 13.0f, true);
    }
    if (plan.kind == "build") two("Built with", plan.stack, plan.stack_why);
    else if (!plan.reads.empty()) two(plan.ends == "looks" ? "Looks at" : "Reads", plan.reads, plan.reads_note);
    if (plan.ends == "looks") two("Looks", endurance_times_words(endurance_times(plan.when)), "While this space is open here. What was missed runs once when you come back");
    if (plan.web && plan.reads.find("eb") == std::string::npos) two("Web", "Its agents may read the web", "They sign in nowhere, and send nothing");
    if (!plan.run.empty()) two("Starts with", plan.run, "Stellar runs it here to show you the page");
    std::string from;
    for (const auto& agent : plan.agents) if (!agent.from.empty() && from.find(agent.from) == std::string::npos) from += (from.empty() ? "" : " and ") + agent.from;
    if (plan.kind != "build") two("Ends with", plan.leaves, plan.leaves_note);
    two("Crew", crew_words(plan), from.empty() ? "Agents you can edit" : "Agents you can edit, copied from " + from);
    std::string kept;
    for (const auto& one : plan.decisions) kept += (kept.empty() ? "" : " · ") + one.text;
    if (!kept.empty()) two("Remembers", kept, "Every agent reads this before it starts");

    const auto right = box(columns, true, 10.0f);
    Rwidget_set_size(right, 372.0f, -1.0f);
    const auto stage = Rwidget_add_child(right, Rwidget_create(R_WIDGET_BORDER));
    Rwidget_set_color_role(stage, R_COLOR_PANEL, R_COLOR_WINDOW, 1.0f);
    Rborder_set_corner_radius(stage, 12, 12, 12, 12);
    Rwidget_set_size(stage, -1.0f, 244.0f);
    const auto sky = Rwidget_add_child(stage, Rwidget_create(R_WIDGET_CUSTOM));
    std::string made_of;
    for (const auto& part : plan.parts) made_of += (made_of.empty() ? "" : ", ") + part;
    Rwidget_set_accessible_name(sky, ("Made of " + made_of).c_str());
    made.shown = plan;
    Rcustom_set_paint_callback(sky, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto view = app.scene_view(widget);
        paint_star_field(widget, painter, width, height, view);
        ProjectScene scene;
        scene.moment = ProjectScene::Moment::Plan;
        scene.name = project_folder_name(app.new_project_.draft.name);
        scene.parts = app.new_project_.shown.parts;
        scene.font = app.display_font();
        paint_project_scene(widget, painter, width, height, scene, view, app.new_project_.scene);
    }, this);
    made.sky = sky;
    Rslot_set_padding(label(right, plan.game ? "Milestones, one after the other" : "Tasks, one after the other", "section", 12.0f), 0, 4, 0, 0);
    for (size_t i = 0; i < plan.tasks.size(); ++i) {
        const auto frame = Rwidget_add_child(right, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_padding(frame, 12, 9, 12, 9);
        Rborder_set_corner_radius(frame, 10, 10, 10, 10);
        Rwidget_set_color_role(frame, R_COLOR_PANEL, R_COLOR_CONTROL, i < 2 ? 0.8f : 0.45f);
        Rwidget_set_tooltip(frame, cut(plan.tasks[i].task, 600).c_str());
        const auto row = box(frame, false, 11.0f);
        const auto number = label(row, std::to_string(i + 1));
        Rslot_set_valign(number, R_VALIGN_TOP);
        Rwidget_set_color_role(number, R_COLOR_TEXT, i < 2 ? R_COLOR_ACCENT : R_COLOR_TEXT_DISABLED, 1.0f);
        const auto text = box(row, true, 1.0f);
        Rslot_set_fill(text, 1.0f);
        label(text, plan.tasks[i].title, nullptr, 0.0f, true);
        if (!plan.tasks[i].note.empty()) label(text, plan.tasks[i].note, "muted", 13.0f, true);
    }
    label(right, plan.tasks.size() > 2 ? plan.ends == "moves" ? "They only read. You choose what moves." : "The first two start at once. The rest wait for your word." : plan.ends == "moves" ? "They only read. You choose what moves." : plan.ends == "looks" ? "Both start at once. Then it looks by itself." : "Both start at once.", "muted", 12.0f, true);
}

// A program goes beside the others; the rest goes with the documents, and what is to be put in order is
// where it is. What the person chose stays.
void App::place_project() {
    auto& made = new_project_;
    const char* home = std::getenv("HOME");
    const fs::path house = home ? home : "";
    std::error_code error;
    if (made.draft.kind != "build" && !made.placed && !house.empty())
        for (const char* name : {"Documents", "Documentos"}) if (fs::is_directory(house / name, error)) { made.parent = house / name; break; }
    if (made.draft.ends != "moves" || !made.folder_there.empty() || made.draft.folder.empty()) return;
    auto said = made.draft.folder;
    if (said.rfind("~/", 0) == 0) said.erase(0, 2);
    const fs::path path = fs::path(said).is_absolute() ? fs::path(said) : house / said;
    if (fs::is_directory(path, error)) made.folder_there = SessionStore::normalize(path);
}

void App::show_project_place() {
    const auto& made = new_project_;
    if (!Rwidget_is_valid(made.place) || made.draft.ends == "moves") return;
    const auto name = project_folder_name(made.draft.name);
    std::error_code error;
    const bool taken = !name.empty() && fs::exists(made.parent / name, error);
    Rlabel_set_text(made.place, name.empty() ? "It needs a name of letters or digits" : taken ? (short_path(made.parent / name) + " is taken").c_str() : (short_path(made.parent / name) + (made.shown.kind == "build" ? ", with its own Git repository" : ", a plain folder")).c_str());
    set_label_danger(made.place, name.empty() || taken);
    if (!name.empty() && !taken) Rwidget_set_class(made.place, "muted");
    if (Rwidget_is_valid(made.sky)) Rwidget_invalidate(made.sky);
}

// ---- The panel's own edges: the action beside the field, and the foot ----------------------------

void App::render_project_edges() {
    const auto act = id("captain.act");
    Rwidget_clear_children(act);
    if (!project_view()) return;
    auto& made = new_project_;
    if (captain_view_ == CaptainView::Begin && nebula_chosen()) Rwidget_add_child(act, captain_button("Continue", controls::Button::Primary, [this] { begin_game_steps(); }));
    else if (captain_view_ == CaptainView::Begin) Rwidget_add_child(act, captain_button("Draw the plan", controls::Button::Primary, [this] { draw_project({}); }));
    else if (captain_view_ == CaptainView::Game) {
        const int step = made.game_step;
        Rwidget_add_child(act, captain_button("Back", controls::Button::Flat, [this, step] { game_step_to(step - 1); }));
        // Someone who wants to play first and decide after: the plan can be drawn from any step, with what is chosen so far.
        if (step < 5) Rwidget_add_child(act, captain_button("Draw the plan now", controls::Button::Flat, [this] { game_step_to(6); }, "Skip the steps that are left: what the sentence said stands for them"));
        Rwidget_add_child(act, captain_button(step >= 5 ? "Draw the plan" : "Continue", controls::Button::Primary, [this, step] { game_step_to(step + 1); }));
    }
    else if (captain_view_ == CaptainView::Drawing) Rwidget_add_child(act, captain_button("Stop", controls::Button::Danger, [this] { stop_project_draft(); }));
    else if (captain_view_ == CaptainView::Plan) Rwidget_add_child(act, captain_button("Start over", controls::Button::Flat, [this] {
        new_project_.drafted = false;
        read_project_neighbours();
        project_go(CaptainView::Begin);
    }, "Back to your sentence"));
    else if (made.clone.running()) Rwidget_add_child(act, captain_button("Stop", controls::Button::Danger, [this] { new_project_.clone_stopped = true; new_project_.clone.stop(); }));
    else if (made.arrived && made.arrived_game.known()) {
        Rwidget_add_child(act, captain_button("Open as a project", controls::Button::Flat, [this] { open_arrival(false); }, "Chat, Files and Review, without the studio"));
        Rwidget_add_child(act, captain_button("Open in Nebula", controls::Button::Primary, [this] { open_arrival(true); }));
    }
    else if (made.arrived) {
        // (not told as a game by its files: it is still the person's to say)
        Rwidget_add_child(act, captain_button("It is a game: open in Nebula", controls::Button::Flat, [this] { open_arrival(true); }, "Give it the studio crew and the game's pages; its files are not touched"));
        Rwidget_add_child(act, captain_button("Open it", controls::Button::Primary, [this] { open_arrival(false); }));
    }
    else Rwidget_add_child(act, captain_button("Clone", controls::Button::Primary, [this] { clone_project(); }));
}

// The clone that landed opens in its tab. As a game it goes straight into Nebula: the page already said what that does.
void App::open_arrival(bool nebula) {
    auto& made = new_project_;
    if (!made.arrived) return;
    made.arrived = false;
    made.address.clear();
    const auto root = made.clone_to;
    const bool game = made.arrived_game.known();
    if (captain_open() && project_view()) close_captain();
    try { share_profile(root); } catch (const std::exception&) {}
    open_workspace_tab(root);
    if (workspace_.root() != SessionStore::normalize(root)) return;
    // (chosen on the page: it is not asked a second time)
    import_due_ = false;
    import_offered_.insert(workspace_.root().string());
    if (nebula) offer_game_import(true, true);
    else set_status(game ? root.filename().string() + " is open as a project · the command palette brings it into Nebula" : "Cloned " + root.filename().string() + " into " + short_path(made.parent));
}

void App::render_project_foot(Rid foot) {
    auto& made = new_project_;
    const auto key = [&](const char* keys, const char* does) {
        const auto pair = box(foot, false, 7.0f);
        Rslot_set_valign(pair, R_VALIGN_CENTER);
        Rwidget_add_child(pair, controls::keycaps(window_, keys));
        label(pair, does, "muted", 12.0f);
    };
    const auto space = [&] { Rslot_set_fill(Rwidget_add_child(foot, Rwidget_create(R_WIDGET_SPACER)), 1.0f); };
    if (captain_view_ == CaptainView::Game) {
        key("↑↓", "choose");
        key("Enter", made.game_step >= 5 ? "draw the plan" : "continue");
        space();
        label(foot, "Nothing is made until you create it", "muted", 12.0f);
    } else if (captain_view_ == CaptainView::Begin) {
        key("Enter", nebula_chosen() ? "continue" : "draw the plan");
        key("←→", "more ideas, while the field is empty");
        space();
        label(foot, "Makes nothing until you approve", "muted", 12.0f);
    } else if (captain_view_ == CaptainView::Drawing) {
        key("Esc", "leave it working");
        space();
        label(foot, std::string(harness_label(captain_harness())) + " · reads only", "muted", 12.0f);
    } else if (captain_view_ == CaptainView::Clone && made.arrived) {
        key("Enter", made.arrived_game.known() ? "open in Nebula" : "open it");
        space();
        label(foot, "In " + short_path(made.clone_to), "muted", 12.0f);
    } else if (captain_view_ == CaptainView::Clone && made.clone.running()) {
        key("Esc", "leave it cloning: it opens when it is here");
        space();
        label(foot, "Into " + short_path(made.parent), "muted", 12.0f);
    } else if (captain_view_ == CaptainView::Clone) {
        key("Enter", "clone");
        space();
        label(foot, "Into " + short_path(made.parent), "muted", 12.0f);
    } else {
        label(foot, (made.draft.kind == "build" ? "Makes the folder and its repository, and starts one chat. Commits and publishes nothing."
            : made.draft.ends == "moves" ? "Starts one chat in that folder. Nothing moves until you choose it." : made.draft.ends == "looks" ? "Makes the folder, one chat, and one mission you can stop. Sends nothing to anyone."
            : "Makes the folder and starts one chat. Nothing is sent to anyone."), "muted", 12.0f);
        space();
        key("Ctrl+Enter", "");
        Rwidget_add_child(foot, captain_button("Make it", controls::Button::Primary, [this] { make_project(); }));
    }
}

// ---- Clone ---------------------------------------------------------------------------------------

namespace {
// The clone, drawn: stars, the theme's world growing inside a ring that fills as the repository
// arrives, and what git is doing as motion (a call going out, objects falling in, pieces circling
// into place). Once it is here the ring is whole and the world settles once.
struct CloneScene {
    float whole = 0.0f;      // 0..1, eased
    int stage = 0;
    float speed = 0.0f;      // MiB a second
    bool arrived = false;
    float landed = 0.0f;     // seconds since it arrived
};

float clone_hash(int i, float k) {
    const float value = std::sin(static_cast<float>(i) * 12.9898f + k * 78.233f) * 43758.5453f;
    return value - std::floor(value);
}

void clone_arc(RPainter* painter, float cx, float cy, float radius, float from, float to, float thickness, const float* c, float alpha) {
    const int steps = std::max(2, static_cast<int>(std::fabs(to - from) * 28.0f));
    float px = cx + std::cos(from) * radius, py = cy + std::sin(from) * radius;
    for (int i = 1; i <= steps; ++i) {
        const float angle = from + (to - from) * static_cast<float>(i) / static_cast<float>(steps);
        const float x = cx + std::cos(angle) * radius, y = cy + std::sin(angle) * radius;
        Rdraw_line(painter, px, py, x, y, thickness, c[0], c[1], c[2], alpha);
        px = x, py = y;
    }
}

void paint_clone_scene(Rid widget, RPainter* painter, float width, float height, const SceneView& view, const CloneScene& scene,
                       const std::function<void(float, float, float, float)>& world) {
    float accent[4], ink[4];
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    Rwidget_get_color(widget, R_COLOR_TEXT, &ink[0], &ink[1], &ink[2], &ink[3]);
    const float pi = 3.14159265f, time = view.still ? 0.0f : view.time;
    const float whole = std::clamp(scene.whole, 0.0f, 1.0f);
    const float eased = 1.0f - (1.0f - whole) * (1.0f - whole);
    const float cx = width * 0.77f + view.lean_x * 4.0f, cy = height * 0.5f + view.lean_y * 3.0f;
    const float full = std::min(height * 0.33f, 86.0f), ring = full + 20.0f;
    // The world is there from the first moment, small, and grows into its ring; landing, it settles once.
    const float settle = scene.arrived ? 1.0f + 0.05f * std::exp(-scene.landed * 2.4f) * std::cos(scene.landed * 10.0f) : 1.0f;
    const float radius = full * (0.5f + 0.5f * eased) * settle;
    // A call going out, while git has not answered.
    if (scene.stage == 0 && !scene.arrived && !view.still)
        for (int wave = 0; wave < 3; ++wave) {
            const float t = std::fmod(time * 0.42f + static_cast<float>(wave) / 3.0f, 1.0f);
            clone_arc(painter, cx, cy, ring + t * 110.0f, 0.0f, 2.0f * pi, 1.0f, accent, (1.0f - t) * (1.0f - t) * 0.38f);
        }
    // Objects falling in along a spiral, more of them the faster it comes; each leaves a tail that thins out.
    if (scene.stage == 1 && !scene.arrived && !view.still) {
        const int count = 14 + static_cast<int>(std::clamp(scene.speed, 0.0f, 8.0f) * 4.0f);
        for (int i = 0; i < count; ++i) {
            const float t = std::fmod(time * (0.16f + 0.14f * clone_hash(i, 1.0f)) + clone_hash(i, 2.0f), 1.0f);
            const float base = clone_hash(i, 3.0f) * 2.0f * pi, turn = 1.1f + 0.9f * clone_hash(i, 4.0f);
            const auto at = [&](float u, float& x, float& y) {
                u = std::clamp(u, 0.0f, 1.0f);
                const float reach = ring * 2.5f + (radius * 0.8f - ring * 2.5f) * std::pow(u, 1.35f);
                const float angle = base + u * turn;
                x = cx + std::cos(angle) * reach;
                y = cy + std::sin(angle) * reach * 0.92f;
            };
            const float alpha = std::min(1.0f, t * 4.0f) * std::min(1.0f, (1.0f - t) * 7.0f) * (0.4f + 0.6f * clone_hash(i, 5.0f));
            float x = 0.0f, y = 0.0f, px = 0.0f, py = 0.0f;
            at(t, x, y);
            px = x, py = y;
            for (int tail = 1; tail <= 4; ++tail) {
                float tx = 0.0f, ty = 0.0f;
                at(t - 0.022f * static_cast<float>(tail), tx, ty);
                Rdraw_line(painter, px, py, tx, ty, 1.4f - 0.25f * static_cast<float>(tail), accent[0], accent[1], accent[2], alpha * (0.55f - 0.12f * static_cast<float>(tail)));
                px = tx, py = ty;
            }
            Rdraw_circle(painter, x, y, 1.2f + 1.2f * clone_hash(i, 6.0f), accent[0], accent[1], accent[2], alpha);
        }
    }
    // The ring: what is left, faint; what has come, lit, with a head that leads it.
    clone_arc(painter, cx, cy, ring, 0.0f, 2.0f * pi, 1.5f, ink, 0.12f);
    const float from = -pi / 2.0f, to = from + 2.0f * pi * whole;
    if (whole > 0.002f) {
        clone_arc(painter, cx, cy, ring, from, to, 8.0f, accent, 0.10f);
        clone_arc(painter, cx, cy, ring, from, to, 2.6f, accent, 0.96f);
    }
    if (!scene.arrived && whole > 0.002f) {
        const float hx = cx + std::cos(to) * ring, hy = cy + std::sin(to) * ring;
        Rdraw_circle(painter, hx, hy, 10.0f + (view.still ? 0.0f : 1.6f * std::sin(time * 4.0f)), accent[0], accent[1], accent[2], 0.16f);
        Rdraw_circle(painter, hx, hy, 4.0f, accent[0], accent[1], accent[2], 1.0f);
    }
    // Pieces circling into place while git puts it together, and closing in as the files are written.
    if (scene.stage >= 2 && !scene.arrived && !view.still)
        for (int i = 0; i < 18; ++i) {
            const float loose = scene.stage == 3 ? 0.3f : 1.0f;
            const float orbit = ring - 7.0f - 15.0f * clone_hash(i, 7.0f) * loose;
            const float angle = time * (0.6f + 0.8f * clone_hash(i, 8.0f)) + clone_hash(i, 9.0f) * 2.0f * pi;
            Rdraw_circle(painter, cx + std::cos(angle) * orbit, cy + std::sin(angle) * orbit, 1.5f, accent[0], accent[1], accent[2], 0.3f + 0.4f * clone_hash(i, 10.0f));
        }
    if (scene.arrived) {
        // One wave leaves the world as it lands, and a moon stays to say it is alive.
        const float out = 1.0f - std::exp(-scene.landed * 1.6f);
        if (!view.still && out < 0.985f) clone_arc(painter, cx, cy, ring + out * 120.0f, 0.0f, 2.0f * pi, 1.4f, accent, (1.0f - out) * 0.5f);
        Rdraw_circle(painter, cx, cy, ring + 10.0f, accent[0], accent[1], accent[2], 0.05f);
        const float angle = time * 0.45f + 0.6f;
        Rdraw_circle(painter, cx + std::cos(angle) * (ring + 22.0f), cy + std::sin(angle) * (ring + 22.0f) * 0.34f, 2.6f, ink[0], ink[1], ink[2], 0.75f);
    }
    world(cx, cy, radius, time);
}

// What landed, read from the folder: how much, in what, and who touched it last.
std::vector<std::string> clone_facts(const fs::path& root, std::string& last) {
    std::vector<std::string> out;
    std::error_code error;
    size_t files = 0;
    std::uintmax_t bytes = 0;
    std::map<std::string, size_t> kinds;
    static const std::map<std::string, const char*> names = {{".gd", "GDScript"}, {".cs", "C#"}, {".ts", "TypeScript"}, {".tsx", "TypeScript"}, {".js", "JavaScript"}, {".jsx", "JavaScript"}, {".py", "Python"},
        {".rs", "Rust"}, {".go", "Go"}, {".cpp", "C++"}, {".cc", "C++"}, {".hpp", "C++"}, {".c", "C"}, {".h", "C"}, {".java", "Java"}, {".kt", "Kotlin"}, {".swift", "Swift"}, {".lua", "Lua"}, {".rb", "Ruby"},
        {".php", "PHP"}, {".html", "HTML"}, {".css", "CSS"}, {".scss", "CSS"}, {".vue", "Vue"}, {".svelte", "Svelte"}, {".dart", "Dart"}, {".sh", "Shell"}, {".tscn", "Godot scenes"}, {".unity", "Unity scenes"},
        {".md", "Markdown"}, {".gdshader", "Shaders"}, {".glsl", "Shaders"}, {".png", "pictures"}, {".jpg", "pictures"}, {".webp", "pictures"}, {".wav", "sounds"}, {".ogg", "sounds"}, {".mp3", "sounds"}};
    for (fs::recursive_directory_iterator at(root, fs::directory_options::skip_permission_denied, error), end; !error && at != end && files < 40000; at.increment(error)) {
        const auto name = at->path().filename().string();
        if (at->is_directory(error)) { if (name == ".git" || name == "node_modules" || name == ".godot") at.disable_recursion_pending(); continue; }
        if (!at->is_regular_file(error)) continue;
        ++files;
        const auto size = at->file_size(error);
        if (!error) bytes += size;
        error.clear();
        if (const auto known = names.find(at->path().extension().string()); known != names.end()) ++kinds[known->second];
    }
    const auto grouped = [](size_t number) {
        auto digits = std::to_string(number);
        for (int at = static_cast<int>(digits.size()) - 3; at > 0; at -= 3) digits.insert(static_cast<size_t>(at), ",");
        return digits;
    };
    char size[32];
    if (bytes >= 1024ull * 1024ull * 1024ull) std::snprintf(size, sizeof size, "%.1f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    else if (bytes >= 1024ull * 1024ull) std::snprintf(size, sizeof size, "%.0f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    else std::snprintf(size, sizeof size, "%.0f KB", std::max(1.0, static_cast<double>(bytes) / 1024.0));
    out.push_back(grouped(files) + (files == 1 ? " file" : " files"));
    out.push_back(size);
    std::vector<std::pair<size_t, std::string>> most;
    for (const auto& [name, count] : kinds) most.push_back({count, name});
    std::sort(most.rbegin(), most.rend());
    for (size_t i = 0; i < most.size() && i < 3; ++i) out.push_back(grouped(most[i].first) + " " + most[i].second);
    // (the last commit, in git's own words; a folder git cannot read says nothing)
    if (FILE* pipe = ::popen(("git -C " + shell_quoted(root.string()) + " log -1 --format='%an|%ar|%s' 2>/dev/null").c_str(), "r")) {
        char line[512] = {0};
        if (std::fgets(line, sizeof line, pipe)) {
            std::string text = trimmed(line);
            const auto first = text.find('|'), second = first == std::string::npos ? first : text.find('|', first + 1);
            if (second != std::string::npos) last = "Last change " + text.substr(first + 1, second - first - 1) + ", by " + text.substr(0, first) + ": “" + cut(text.substr(second + 1), 70) + "”";
        }
        ::pclose(pipe);
    }
    return out;
}
} // namespace

void App::render_project_clone(Rid body) {
    auto& made = new_project_;
    const bool working = made.clone.running();
    made.clone_sky = made.clone_percent = made.clone_doing = made.clone_left = made.clone_bars = R_INVALID_ID;
    made.clone_stage = -1;
    for (auto& step : made.clone_steps) step = R_INVALID_ID;
    if (working || made.arrived) {
        // One scene, the words over its left: the name, how far, what git is doing, and the four
        // stages as bars. Nothing is said twice: where it comes from is in the field above, where
        // it goes in the line below.
        const auto stage = Rwidget_add_child(body, Rwidget_create(R_WIDGET_OVERLAY));
        Rslot_set_halign(stage, R_HALIGN_FILL);
        const auto sky = Rwidget_add_child(stage, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(sky, -1.0f, 280.0f);
        Rwidget_set_accessible_hidden(sky, R_TRUE);
        Rcustom_set_paint_callback(sky, [](Rid widget, RPainter* painter, float width, float height, void* user) {
            auto& app = *static_cast<App*>(user);
            auto& made = app.new_project_;
            const auto view = app.scene_view(widget);
            paint_star_field(widget, painter, width, height, view);
            CloneScene scene;
            scene.whole = made.arrived ? 1.0f : made.clone_shown;
            scene.stage = std::max(0, made.clone_stage);
            scene.speed = made.clone_speed;
            scene.arrived = made.arrived;
            scene.landed = std::chrono::duration<float>(std::chrono::steady_clock::now() - made.clone_landed).count();
            // (the theme's own world, as the gallery paints it)
            Rwidget_set_user_handle(widget, reinterpret_cast<void*>(static_cast<intptr_t>(app.theme_index_ + 1)));
            paint_clone_scene(widget, painter, width, height, view, scene, [&](float x, float y, float radius, float time) { app.theme_gallery_.paint_planet_only(widget, painter, x, y, radius, time); });
        }, this);
        made.clone_sky = sky;
        const auto words = box(stage, true, 0.0f);
        Rslot_set_halign(words, R_HALIGN_LEFT);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        Rwidget_set_hit_testable(words, R_FALSE);
        Rwidget_set_size(words, 500.0f, -1.0f);
        const bool moves = !Raccessibility_get_reduce_motion();
        if (made.arrived) {
            const bool game = made.arrived_game.known();
            const auto eyebrow = label(words, game ? "A GAME HAS LANDED" : "IT IS HERE", "section", 12.0f);
            Rwidget_set_color_role(eyebrow, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
            const auto name = label(words, game && !made.arrived_game.name.empty() ? made.arrived_game.name : made.clone_to.filename().string(), "title display", 38.0f, true);
            Rlabel_set_font(name, display_font());
            Rslot_set_padding(name, 0, 6, 0, 0);
            Rid what = R_INVALID_ID;
            if (game) what = label(words, made.arrived_game.stack, nullptr, 15.0f, true), Rslot_set_padding(what, 0, 4, 0, 0);
            const auto chips = Rwidget_add_child(words, Rwidget_create(R_WIDGET_WRAP_BOX));
            Rpanel_set_spacing(chips, 6.0f);
            Rslot_set_padding(chips, 0, 16, 0, 0);
            float wait = 0.22f;
            for (const auto& fact : made.arrived_facts) {
                const auto chip = Rwidget_add_child(chips, Rwidget_create(R_WIDGET_BORDER));
                Rborder_set_padding(chip, 10, 5, 10, 5);
                Rborder_set_corner_radius(chip, 9, 9, 9, 9);
                Rwidget_set_color_role(chip, R_COLOR_PANEL, R_COLOR_CONTROL, 0.8f);
                label(chip, fact, nullptr, 12.0f);
                if (moves) Rwidget_set_transition(chip, R_TRANSITION_POP, wait), wait += 0.06f;
            }
            Rid last = R_INVALID_ID;
            if (!made.arrived_last.empty()) last = label(words, made.arrived_last, "muted", 13.0f, true), Rslot_set_padding(last, 0, 14, 0, 0);
            Rid promise = R_INVALID_ID;
            if (game) {
                promise = label(words, "Nebula gives it a studio crew and the game's pages. Nothing of the game is changed, and the studio's own files stay out of this repository's commits.", "muted", 12.0f, true);
                Rslot_set_padding(promise, 0, 10, 0, 0);
            }
            if (moves) {
                Rwidget_set_transition(eyebrow, R_TRANSITION_FADE, 0.0f);
                Rwidget_set_transition(name, R_TRANSITION_FLY_UP, 0.05f);
                if (Rwidget_is_valid(what)) Rwidget_set_transition(what, R_TRANSITION_FADE, 0.16f);
                if (Rwidget_is_valid(last)) Rwidget_set_transition(last, R_TRANSITION_FADE, wait + 0.05f);
                if (Rwidget_is_valid(promise)) Rwidget_set_transition(promise, R_TRANSITION_FADE, wait + 0.12f);
            }
            return;
        }
        Rwidget_set_color_role(label(words, "CLONING", "section", 12.0f), R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
        const auto name = label(words, made.clone_to.filename().string(), "title display", 24.0f, true);
        Rlabel_set_font(name, display_font());
        Rslot_set_padding(name, 0, 6, 0, 0);
        // The number leads; beside it, what git is doing and how long still.
        const auto hero = box(words, false, 16.0f);
        Rslot_set_padding(hero, 0, 4, 0, 0);
        made.clone_percent = label(hero, "0%", "title display", 72.0f);
        Rlabel_set_font(made.clone_percent, display_font());
        Rwidget_set_size(made.clone_percent, 172.0f, -1.0f);   // (as wide as 100%: what is beside it does not move)
        const auto beside = box(hero, true, 3.0f);
        Rslot_set_valign(beside, R_VALIGN_CENTER);
        made.clone_doing = label(beside, "Asking for it", nullptr, 16.0f);
        Rwidget_set_color_role(made.clone_doing, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
        made.clone_left = label(beside, "Reaching the repository", "muted", 13.0f);
        made.doing = label(words, "Waiting for the first answer", "muted", 13.0f, true);
        Rslot_set_padding(made.doing, 0, 2, 0, 0);
        // The four stages: a bar each, full when done, filling while in hand.
        const auto bars = Rwidget_add_child(words, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(bars, 440.0f, 4.0f);
        Rslot_set_halign(bars, R_HALIGN_LEFT);
        Rslot_set_padding(bars, 0, 22, 0, 0);
        Rwidget_set_accessible_hidden(bars, R_TRUE);
        Rcustom_set_paint_callback(bars, [](Rid widget, RPainter* painter, float width, float height, void* user) {
            const auto& made = static_cast<App*>(user)->new_project_;
            float accent[4], ink[4];
            Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
            Rwidget_get_color(widget, R_COLOR_TEXT, &ink[0], &ink[1], &ink[2], &ink[3]);
            const float gap = 8.0f, one = (width - 3.0f * gap) / 4.0f;
            for (int at = 0; at < 4; ++at) {
                const float x = static_cast<float>(at) * (one + gap);
                Rdraw_rect(painter, x, 0.0f, one, height, height / 2.0f, ink[0], ink[1], ink[2], 0.14f);
                const float filled = at < made.clone_stage ? 1.0f : at == made.clone_stage ? std::clamp(made.clone_part, 0.0f, 1.0f) : 0.0f;
                if (filled > 0.0f) Rdraw_rect(painter, x, 0.0f, std::max(height, one * filled), height, height / 2.0f, accent[0], accent[1], accent[2], 1.0f);
            }
        }, this);
        made.clone_bars = bars;
        const auto names = box(words, false, 8.0f);
        Rslot_set_padding(names, 0, 8, 0, 0);
        static const char* const stages[] = {"Ask", "Receive", "Assemble", "Write files"};
        for (int at = 0; at < 4; ++at) {
            made.clone_steps[at] = label(names, stages[at], "muted", 12.0f);
            Rwidget_set_size(made.clone_steps[at], (440.0f - 24.0f) / 4.0f, -1.0f);
        }
        return;
    }
    const auto head = box(body, true, 6.0f);
    Rlabel_set_font(label(head, "Which repository?", "title display", 26.0f), display_font());
    made.doing = label(head, "From GitHub as owner/name, or any address Git understands.", "muted", 0.0f, true);
    if (!made.error.empty()) set_label_danger(label(head, made.error, nullptr, 13.0f, true), true);
    const auto row = box(body, false, 8.0f);
    Rslot_set_fill(label(row, "It goes in " + short_path(made.parent), "muted", 13.0f), 1.0f);
    Rwidget_add_child(row, captain_button("Elsewhere…", controls::Button::Secondary, [this] {
        RFileDialogDesc desc{};
        desc.parent = window_;
        desc.title = "Where the repository goes";
        const auto start = new_project_.parent.string();
        desc.directory = start.c_str();
        if (const char* chosen = Rfile_dialog_select_folder(&desc)) new_project_.parent = chosen;
        new_project_.address = Rtext_input_get_text(id("captain.ask"));
        render_captain();
    }));
}

void App::clone_project() {
    auto& made = new_project_;
    if (made.clone.running()) return;
    if (made.arrived) return open_arrival(made.arrived_game.known());   // (Enter on what landed)
    made.address = trimmed(Rtext_input_get_text(id("captain.ask")));
    made.error.clear();
    made.clone_stopped = false;
    const auto [address, name] = clone_source(made.address);
    std::error_code error;
    if (address.empty()) made.error = "That is no repository I can clone. Write owner/name, or its whole address.";
    else if (fs::exists(made.parent / name, error)) made.error = short_path(made.parent / name) + " is already there. Open it with “Open a folder”, or choose another place.";
    else {
        made.clone_to = made.parent / name;
        std::string why;
        if (!made.clone.start(made.parent, "git clone --progress -- " + shell_quoted(address) + " " + shell_quoted(name), why)) made.error = "Git could not be started: " + why;
        else {
            made.cloning = true;
            made.arrived = false;
            made.clone_whole = made.clone_shown = made.clone_speed = 0.0f;
            made.clone_began = std::chrono::steady_clock::now();
        }
    }
    render_captain();
}

// ---- Make it -------------------------------------------------------------------------------------

void App::make_project() {
    auto& made = new_project_;
    if (!made.drafted || made.working) return;
    const auto say = [&](const std::string& why) {
        made.error = why;
        render_captain();
        Rscroll_box_set_offset(id("captain.scroll"), 0.0f, 0.0f);
    };
    const auto name = project_folder_name(made.draft.name);
    if (name.empty()) return say("Give it a name first.");
    if (session_.tabs().size() >= SessionStore::max_tabs) return say("Close a workspace tab first: there is no room for another.");
    if (compare_.busy() || endurance_.busy()) return say("A comparison or a mission is under way here. Let it land first.");
    made.draft.name = name;
    auto plan = project_settled(made.draft);
    if (plan.game && made.stepped && made.kind == "game") plan.chosen = made.studio;
    if (plan.chosen && studio_in_blood(*plan.chosen)) plan.run = kStudioBloodRun;   // (the start in the folder is played with it, whatever the draft said)
    const bool here = plan.ends == "moves";
    if (here && made.folder_there.empty()) return say("Choose the folder to put in order first.");
    const auto root = SessionStore::normalize(here ? made.folder_there : made.parent / name);
    if (here) {
        const char* home = std::getenv("HOME");
        if (root == root.root_path() || (home && root == SessionStore::normalize(home))) return say("That is too much at once. Choose one folder inside it.");
    }
    ProjectStore store(root);
    try {
        project_make(root, made.idea, plan, made.neighbours, project_materials());
        // It opens as this workspace looks and works: the theme, the harness, the models.
        share_profile(root);
        store.idea = made.idea;
        store.name = here ? root.filename().string() : plan.name;
        store.stack = plan.stack;
        store.run = plan.run;
        store.crew = crew_words(plan);
        store.parts = plan.parts;
        store.kind = plan.kind;
        store.game = plan.game;
        store.ends = plan.ends;
        store.show = plan.show;
        store.when = plan.when;
        store.look = plan.look;
        store.web = plan.web;
        store.first = {plan.tasks[0], plan.tasks[1]};
        store.next.assign(plan.tasks.begin() + 2, plan.tasks.end());
        store.state = "making";
        store.save();
    } catch (const std::exception& error) {
        return say(error.what());
    }
    close_captain();
    open_workspace_tab(root);
    if (workspace_.root() != root) {
        set_status(plan.name + " is made in " + short_path(root.parent_path()) + " · open it from the + menu");
        return;
    }
    const auto idea = made.idea;
    // The next one starts from nothing; where they go and what was looked at stay.
    made.drafted = made.chat = made.design = false;
    made.idea.clear();
    made.like.clear();
    made.files.clear();
    made.draft = {};
    made.kind.clear();
    made.written.clear();
    made.picked = -1;
    made.studio = {};
    made.stepped = false;
    made.game_step = 1;
    made.folder_there.clear();
    made.placed = false;
    made.parent.clear();
    // (who puts in order only reads: Stellar moves what is chosen)
    run_mode_ = here ? RunMode::Ask : RunMode::Build;
    Rcombo_box_set_selected(id("run.mode"), static_cast<int>(run_mode_));
    const bool started = send_words(project_first_prompt(idea, plan)) && lead_process_->running();
    if (started) {
        run_title_ = plan.game ? "First playable" : plan.ends == "page" ? "First page" : plan.ends == "moves" ? "What would move" : plan.ends == "looks" ? "The first look" : "First part";
        Rlabel_set_text(id("run.title"), run_title_.c_str());
        save_thread();
    }
    project_store_.thread = current_thread_id_;
    space_changed();
    project_store_.state = started ? "making" : "failed";
    save_project();
    show_project_page();
}

// A workspace that never was open here begins with the look and the harness of the one on screen.
void App::share_profile(const fs::path& root) {
    std::error_code error;
    if (fs::exists(root / ".stellar" / "profile.json", error)) return;
    WorkspaceProfileStore profile(root);
    profile.data = profile_store_.data;
    profile.data.run_mode = static_cast<int>(RunMode::Build);
    profile.data.lead_agent.clear();
    profile.data.left_sidebar = true;
    profile.data.right_sidebar = false;
    profile.data.watch_code = false;
    profile.save();
}

void App::save_project() {
    try { project_store_.save(); } catch (const std::exception& error) { set_status(std::string("The project's progress could not be saved · ") + error.what()); }
}

// ---- Its sky, while the first run works ----------------------------------------------------------

void App::setup_project() {
    const auto sky = id("project.sky");
    Rcustom_set_paint_callback(sky, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        using Moment = ProjectScene::Moment;
        const auto& store = app.project_store_;
        ProjectScene scene;
        scene.moment = store.state == "ready" ? Moment::Ready : store.state == "failed" ? Moment::Stopped : Moment::Making;
        scene.name = store.name;
        scene.parts = store.parts;
        // A step is worth a share of the world, and the work inside it a little more.
        scene.built = app.project_done_ >= 5 ? 1.0f : (app.project_done_ >= 4 ? 0.68f : 0.34f) + 0.22f * (1.0f - std::exp(-0.10f * static_cast<float>(app.project_deeds_)));
        scene.deeds = app.project_deeds_;
        scene.font = app.display_font();
        Rwidget_set_user_handle(widget, reinterpret_cast<void*>(static_cast<intptr_t>(app.theme_index_ + 1)));
        scene.world = [&](float x, float y, float radius, float time) { app.theme_gallery_.paint_planet_only(widget, painter, x, y, radius, time); };
        paint_project_scene(widget, painter, width, height, scene, app.scene_view(widget), app.project_sky_);
    }, this);
    Rcustom_set_paint_callback(id("project.stars"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        paint_star_field(widget, painter, width, height, static_cast<App*>(user)->scene_view(widget));
    }, this);
    project_store_ = ProjectStore(workspace_.root());
    project_store_.load();
    space_changed();
    show_project_page();
    studio_mode_changed();   // (a game opens on its Stage)
    import_due_ = !project_store_.game;
}

// Another workspace came on screen.
void App::project_workspace_changed() {
    set_project_full(false);
    if (Rwidget_is_valid(project_web_)) Rwidget_destroy(project_web_);
    project_web_ = R_INVALID_ID;
    project_web_address_.clear();
    project_next_aside_ = project_changing_ = false;
    project_signature_.clear();
    project_sky_ = {};
    project_read_ = {};
    project_store_ = ProjectStore(workspace_.root());
    project_store_.load();
    studio_workspace_changed();
    studio_mode_changed();
    space_changed();
    show_project_page();
    // A folder that holds a game and is not one in Nebula yet: asked once, when the frame is done.
    import_due_ = !project_store_.game;
}

// A game goes back to being a plain project. Nothing is deleted: the crew, the Bible and the game's
// pages' files stay where they are, and Nebula takes it back whenever it is asked.
void App::leave_nebula() {
    if (!project_store_.game) { set_status(workspace_.name() + " is not a game in Nebula"); return; }
    if (run_working()) { set_status("Wait for the run to finish first"); return; }
    try {
        project_store_.game = false;
        project_store_.save();
        std::error_code error;
        // (it was decided: opening it again does not ask)
        write_file(workspace_.root() / ".stellar" / "nebula-declined", "Taken out of Nebula by hand; the tab's menu and the command palette bring it back.\n");
        project_store_ = ProjectStore(workspace_.root());
        project_store_.load();
        refresh_workspace();
        studio_workspace_changed();
        studio_mode_changed();
        space_changed();
        workspace_tabs_dirty_ = true;
        set_status(workspace_.name() + " is a plain project again · what the studio wrote is still there");
    } catch (const std::exception& problem) {
        set_status(std::string("It could not leave Nebula · ") + problem.what());
    }
}

void App::open_workspace_tab_menu(int index, float x, float y) {
    const auto& tabs = session_.tabs();
    if (index < 0 || index >= static_cast<int>(tabs.size())) return;
    if (Rwidget_is_valid(workspace_tab_menu_)) Rwidget_destroy(workspace_tab_menu_);
    workspace_tab_menu_ = Rwidget_create(R_WIDGET_MENU);
    workspace_tab_menu_index_ = index;
    Rwidget_set_metric(workspace_tab_menu_, R_METRIC_ROW_HEIGHT, 28.0f);
    ProjectStore store(tabs[static_cast<size_t>(index)]);
    try { store.load(); } catch (const std::exception&) {}
    const auto add = [&](const char* text, const char* icon, RMenuItemClickedCallback clicked) {
        const auto item = Rmenu_add_item(workspace_tab_menu_, text);
        if (const auto texture = icon_texture(icon); texture != R_INVALID_ID) Rmenu_item_set_icon(item, texture, 0.0f, 0.0f, 1.0f, 1.0f, R_TRUE);
        Rmenu_item_set_clicked_callback(item, clicked, this);
    };
    // (the tab is brought forward first: what it becomes is seen as it happens)
    if (store.game) add("Back to a plain project", "files", [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        if (app.workspace_tab_menu_index_ != app.session_.active()) app.activate_workspace_tab(app.workspace_tab_menu_index_);
        app.leave_nebula();
    });
    else add("Open as a game in Nebula", "game", [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        if (app.workspace_tab_menu_index_ != app.session_.active()) app.activate_workspace_tab(app.workspace_tab_menu_index_);
        app.offer_game_import(true);
    });
    Rmenu_add_separator(workspace_tab_menu_);
    add("Close tab", "close", [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        app.close_workspace_tab(app.workspace_tab_menu_index_);
    });
    Rmenu_open(workspace_tab_menu_, window_, x, y);
}

void App::offer_game_import(bool asked, bool sure) {
    const auto root = workspace_.root();
    if (project_store_.game) { if (asked) set_status(workspace_.name() + " is already a game in Nebula"); return; }
    std::error_code error;
    const auto declined = root / ".stellar" / "nebula-declined";
    if (!asked && (project_store_.known() || !import_offered_.insert(root.string()).second || fs::exists(declined, error))) return;
    auto found = detect_game(root);
    // Not told as a game by its files: the person says it is one, and that is enough. The crew learns the engine by reading.
    const bool told = found.known();
    if (!told) {
        if (!asked) return;
        found.engine = "an engine Stellar did not recognise";
        found.stack = "engine to be read from the project";
    }
    if (run_working()) { if (asked) set_status("Wait for the run to finish first"); return; }
    const bool repository = fs::exists(root / ".git", error);
    const auto text = (told ? "Stellar found " + found.sign + ": " + found.stack + "." : std::string("Stellar did not recognise a game engine here, so this is your call.")) + "\n\nNebula gives it a studio crew and the game's pages: Stage, Sprites, Levels, Sound, Story and Ship. "
        "It writes only its own files (.stellar and notes/studio-bible.md)" + std::string(repository ? ", and keeps them out of this repository's commits" : "") + ". The game's files are not touched, and nothing runs until you ask.";
    if (!sure && !confirm("Open " + workspace_.name() + " as a game in Nebula?", text, "Open in Nebula", false)) {
        // (asked once: the command palette still offers it)
        if (!asked) { fs::create_directories(root / ".stellar", error); write_file(declined, "Asked once; the command palette's “Bring this game into Nebula” still does it.\n"); }
        return;
    }
    try {
        const auto wrote = import_game(root, found);
        fs::remove(declined, error);
        project_store_ = ProjectStore(root);
        project_store_.load();
        refresh_workspace();
        studio_workspace_changed();
        studio_mode_changed();   // (a game opens on its Stage)
        space_changed();
        show_project_page();
        workspace_tabs_dirty_ = true;
        // The crew's first job waits in the Stage's line: read the game, fill its Bible, change nothing.
        if (Rwidget_is_valid(id("stage.prompt"))) Rtext_editor_set_text(id("stage.prompt"), import_first_prompt(found).c_str());
        set_status(project_store_.name + " is in Nebula · " + (told ? found.stack + " · " : std::string()) + "press Enter on the Stage to have the crew read it");
    } catch (const std::exception& problem) {
        set_status(std::string("It could not be brought into Nebula · ") + problem.what());
    }
}

void App::show_project_page() {
    const bool on = project_store_.known() && !project_store_.entered;
    Rwidget_set_visibility(id("project.page"), on ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("workspace.splitter"), on ? R_COLLAPSED : R_VISIBLE);
    project_signature_.clear();
    if (on) refresh_project_page();
}

// What the first run has done: 3 while it sets the project up (the folder, the crew and what was
// decided are made before it starts), 4 once a check of it passed, 5 when it landed.
int App::project_progress() {
    if (project_store_.state == "ready") return 5;
    const auto* events = &run_events_;
    if (current_thread_id_ != project_store_.thread) return 3;
    if (!project_store_.builds()) {
        // No checks to tell by: the first task is behind it once it wrote something, or read for a while.
        std::set<std::string> writes;
        int landed = 0;
        for (const auto& event : *events) {
            if (event.kind == EventKind::ToolStarted && (event.name == "Write" || event.name == "Edit")) writes.insert(event.tool_id);
            else if (event.kind == EventKind::ToolFinished && !event.is_error) {
                ++landed;
                if (project_store_.ends == "file" ? writes.count(event.tool_id) > 0 : landed >= 3) return 4;
            }
        }
        return 3;
    }
    std::set<std::string> checks;
    for (const auto& event : *events) {
        if (event.kind == EventKind::ToolStarted) {
            auto command = tool_command(event.text);
            if (command.empty()) command = event.detail;
            std::replace(command.begin(), command.end(), '\n', ' ');
            if (!verification_command_kind(command).empty()) checks.insert(event.tool_id);
        } else if (event.kind == EventKind::ToolFinished && !event.is_error && checks.count(event.tool_id)) return 4;
    }
    return 3;
}

void App::refresh_project_page() {
    auto& store = project_store_;
    if (!store.known() || store.entered) return;
    const auto now = std::chrono::steady_clock::now();
    if (lead_process_->running()) project_quiet_since_ = now;
    if (store.state == "failed" && current_thread_id_ == store.thread && lead_process_->running()) store.state = "making";   // tried again
    // (one that has no chat yet has not begun: what ran before it here says nothing about it)
    if (store.state == "making" && !store.thread.empty() && current_thread_id_ == store.thread && !lead_process_->running()) {
        // The process is gone a moment before its last word is read: how it ended is in that word.
        const auto ended = std::find_if(run_events_.rbegin(), run_events_.rend(), [](const auto& event) { return event.kind == EventKind::RunFinished; });
        const bool said = ended != run_events_.rend();
        if (said || now - project_quiet_since_ > std::chrono::seconds(3)) {
            store.state = (said ? !ended->is_error : captain_order_state(store.thread) == "landed") ? "ready" : "failed";
            if (store.state == "ready") {
                make_look_mission();
                // (it landed while another space was on screen: its list is still in its words)
                if (store.ends == "moves" && space_moves_.proposed.empty() && space_moves_.done.empty())
                    for (auto message = thread_messages_.rbegin(); message != thread_messages_.rend() && !message->user; ++message) if (!message->has_close) take_moves(message->text);
            }
            save_project();
        }
    }
    const bool failed = store.state == "failed", running = lead_process_->running();
    // The run is read again when it has said something, not at every frame.
    const auto heard = store.state + (running ? "+" : "-") + current_thread_id_ + ":" + std::to_string(run_events_.size());
    if (heard == project_read_.heard && !project_signature_.empty() && now - project_read_.at < std::chrono::seconds(1)) return;
    project_read_ = {heard, now};
    const int done = project_progress();
    if (current_thread_id_ == store.thread) project_deeds_ = static_cast<int>(std::count_if(run_events_.begin(), run_events_.end(), [](const auto& event) { return event.kind == EventKind::ToolStarted; }));
    auto doing = store.state == "making" && running ? captain_doing(run_events_) : std::string();
    // (a command said in words of its own: "Run the tests")
    if (doing.rfind("Running ", 0) == 0 && doing.size() > 8 && std::isupper(static_cast<unsigned char>(doing[8]))) doing.erase(0, 8);
    const auto signature = std::to_string(done) + store.state;
    if (signature == project_signature_) {
        // Only what it is doing changed: the list stays, and the button under the pointer with it.
        if (Rwidget_is_valid(project_doing_)) set_label(project_doing_, doing.empty() ? project_doing_rest_ : doing);
        return;
    }
    // The steps that were just done draw their check, one after the other.
    for (int at = 1; at <= 5; ++at) if (at > done) project_checked_[at] = {};
        else if (project_signature_.empty() || at > project_done_) project_checked_[at] = now + std::chrono::milliseconds(project_signature_.empty() ? 250 + 170 * at : 60 * (at - project_done_));
    project_done_ = done;
    project_signature_ = signature;
    project_doing_ = R_INVALID_ID;
    const auto body = id("project.words");
    const auto focused = Rwindow_get_focused_widget(window_);
    const bool had_focus = Rwidget_is_valid(focused) && Rwidget_is_valid(project_button_) && focused == project_button_;
    Rwidget_clear_children(body);
    project_button_ = R_INVALID_ID;
    const auto head = box(body, true, 10.0f);
    Rslot_set_padding(head, 0, 0, 0, 22);
    Rlabel_set_font(label(head, done == 5 ? store.name + (store.ends == "page" ? " has its first page." : store.ends == "moves" ? " has a list of moves." : store.ends == "looks" ? " has had its first look." : store.ends == "file" ? " has something to look at." : " has its first part.") : failed ? store.name + " stopped on the way." : store.name + " is taking shape.", "title display", 32.0f, true), display_font());
    const auto ahead = store.next.size();
    label(head, done == 5 ? (store.ends == "moves" ? std::string("Nothing has moved yet: you choose what does.") : store.ends == "looks" ? std::string("From here on it looks by itself, and speaks when something changed.") : ahead == 0 ? std::string("That was the whole plan.") : ahead == 1 ? std::string("One task is still ahead. It starts when you say so.") : (ahead == 2 ? "Two" : ahead == 3 ? "Three" : std::to_string(ahead)) + " tasks are still ahead. Each starts when you say so.")
        : failed ? std::string("Its chat says why. Tell the agent how to go on, or try again there.")
        : std::string("You can go on with something else: it keeps working here, and its tab tells you when there is something to see."), "muted", 0.0f, true);
    const auto step = [&](int at, const std::string& title, const std::string& detail) {
        Rwidget_set_accessible_hidden(Rwidget_add_child(body, Rwidget_create(R_WIDGET_SEPARATOR)), R_TRUE);
        const auto row = box(body, false, 14.0f);
        Rslot_set_padding(row, 0, 11, 0, 11);
        const bool here = at == done + 1;
        const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(sign, 18.0f, 20.0f);
        Rslot_set_valign(sign, R_VALIGN_TOP);
        Rwidget_set_hit_testable(sign, R_FALSE);
        Rwidget_set_accessible_hidden(sign, R_TRUE);
        Rwidget_set_user_handle(sign, reinterpret_cast<void*>(static_cast<intptr_t>(at)));
        Rcustom_set_paint_callback(sign, [](Rid widget, RPainter* painter, float width, float height, void* user) {
            auto& app = *static_cast<App*>(user);
            const int at = static_cast<int>(reinterpret_cast<intptr_t>(Rwidget_get_user_handle(widget)));
            const bool here = at == app.project_done_ + 1;
            const auto look = at <= app.project_done_ ? StepSign::Done : here && app.project_store_.state == "failed" ? StepSign::Stopped : here ? StepSign::Here : StepSign::Ahead;
            paint_step_sign(widget, painter, width, height, look, std::chrono::duration<float>(std::chrono::steady_clock::now() - app.project_checked_[static_cast<size_t>(std::clamp(at, 0, 5))]).count(), app.scene_view(widget));
        }, this);
        const auto words = box(row, true, 2.0f);
        Rslot_set_fill(words, 1.0f);
        const auto name = label(words, title, done + 1 < at ? "muted" : nullptr, 0.0f, true);
        Rwidget_set_accessible_description(name, done >= at ? "Done" : here ? (failed ? "Stopped here" : "Under way") : "Ahead");
        const auto under = label(words, here && !doing.empty() ? doing : detail, "muted", 13.0f);
        Rlabel_set_ellipsis(under, R_TRUE);
        if (here && !failed) {
            project_doing_ = under;
            project_doing_rest_ = detail;
        }
    };
    step(1, store.builds() ? "Folder and Git repository" : store.ends == "moves" ? "The folder, as it is" : "Its folder", short_path(workspace_.root()));
    step(2, "Its crew", store.crew);
    step(3, "What you decided", "Kept in Knowledge, with the reasons");
    if (store.first.size() > 1) {
        step(4, store.first[0].title, store.first[0].note.empty() ? store.stack : store.first[0].note);
        step(5, store.first[1].title, store.first[1].note);
    }
    const auto row = box(body, false, 8.0f);
    Rslot_set_padding(row, 0, 22, 0, 0);
    const auto button = [&](const char* words, controls::Button kind, const char* action) {
        const auto made = Rwidget_add_child(row, controls::button(words, kind));
        Rwidget_set_action(made, action);
        return made;
    };
    if (done == 5) project_button_ = button(store.game ? "Play it on the Stage" : store.ends == "page" ? "See the first page" : store.ends == "file" ? "Look at it" : store.ends == "moves" ? "See what would move" : store.ends == "looks" ? "See what it found" : "Go in", controls::Button::Primary, "project.enter");
    else project_button_ = button(failed ? "Open its chat" : "Follow it in its chat", failed ? controls::Button::Primary : controls::Button::Secondary, "project.chat");
    if (had_focus || done == 5) Rwidget_focus(project_button_);
    Rwidget_invalidate(id("project.sky"));
}

void App::enter_project(bool page) {
    project_store_.entered = true;
    save_project();
    show_project_page();
    set_active_view(id("center.tabs"), 0);
    refresh_navigation();
    // A game is played on the Stage: its first screen, the crew's questions and the next move are there,
    // not in a pane beside a chat full of the crew's report.
    if (page && project_store_.game) {
        encore_pending_.push_back([this] { show_stage(); if (!project_store_.run.empty()) start_game(); });
    } else if (page && project_store_.ends == "page" && !project_store_.run.empty()) run_project();
    space_shown_ = true;
    space_signature_.clear();
    Rwidget_focus(id("composer"));
}

// ---- The running page beside the chat ------------------------------------------------------------

void App::close_project_pane() {
    set_project_full(false);
    space_shown_ = false;
    if (Rwidget_is_valid(project_web_)) Rwidget_destroy(project_web_);
    project_web_ = R_INVALID_ID;
    project_web_address_.clear();
    keep_chat_end();
    pump_project_pane();
    Rwidget_focus(id("composer"));
}

void App::make_project_web() {
    if (Rwidget_is_valid(project_web_)) return;
    project_web_ = Rwidget_add_child(id("project.view"), Rweb_view_create());
    Rslot_set_halign(project_web_, R_HALIGN_FILL);
    Rslot_set_valign(project_web_, R_VALIGN_FILL);
    Rwidget_set_accessible_name(project_web_, "The running page");
    Rweb_view_set_corner_radius(project_web_, 10.0f);
    Rweb_view_set_event_callback(project_web_, [](Rid view, RWebEvent event, void*) {
        if (event == R_WEB_EVENT_LOADED) Rweb_view_run_javascript(view, kAppPage, nullptr, nullptr);
    }, this);
    Rweb_view_set_message_callback(project_web_, [](Rid, const char* said, void*) {
        const std::string words = said ? said : "";
        if (words.rfind("link:http://", 0) == 0 || words.rfind("link:https://", 0) == 0) Ropen_url(words.substr(5).c_str());
    }, this);
    Rweb_view_set_input_callback(project_web_, [](Rid view, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
        if (event->key == R_KEY_ESCAPE && app.project_full_) return app.set_project_full(false), R_TRUE;
        if (event->key == R_KEY_F11) return app.set_project_full(!app.project_full_), R_TRUE;
        if (event->key == R_KEY_F5) return Rweb_view_reload(view), R_TRUE;
        return R_FALSE;
    }, this);
}

void App::pump_project_pane() {
    const auto pane = id("project.pane");
    const bool on = space_pane() && !encore_.on && !browse_open();
    if ((Rwidget_get_visibility(pane) == R_VISIBLE) != on) Rwidget_set_visibility(pane, on ? R_VISIBLE : R_COLLAPSED);
    if (on) pump_space_pane();
}

// Over the whole window, in the place an HTML preview uses.
void App::set_project_full(bool on) {
    if (on == project_full_ || !Rwidget_is_valid(project_web_)) return;
    project_full_ = on;
    Rwidget_add_child(id(on ? "web.full.page" : "project.view"), project_web_);
    Rweb_view_set_corner_radius(project_web_, on ? 0.0f : 10.0f);
    Rslot_set_halign(project_web_, R_HALIGN_FILL);
    Rslot_set_valign(project_web_, R_VALIGN_FILL);
    Rwidget_set_visibility(id("web.full"), on ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("web.full.hint"), on ? R_VISIBLE : R_COLLAPSED);
    Rwindow_set_fullscreen(window_, on ? R_TRUE : R_FALSE);
    Rwidget_focus(project_web_);
    project_hint_until_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(2500);
}

// ---- What comes next, over the composer ----------------------------------------------------------

void App::refresh_project_next() {
    auto& store = project_store_;
    const bool busy = lead_process_->running();
    // A task put in the composer to be changed is done with once it is sent, and offered again if its words are taken out.
    if (project_changing_ && busy && current_thread_id_ == store.thread) {
        project_changing_ = false;
        if (!store.next.empty()) store.next.erase(store.next.begin());
        save_project();
    } else if (project_changing_ && !busy && current_thread_id_ == store.thread && trimmed(Rtext_editor_get_text(id("composer"))).empty()) project_changing_ = false;
    const bool pane = space_pane() || browse_open();
    const bool next = store.known() && store.entered && !store.next.empty() && !project_next_aside_ && !project_changing_;
    const bool on = next && !busy && !encore_.on && question_.text.empty() && current_thread_id_ == store.thread;
    const auto row = id("project.next.row");
    if ((Rwidget_get_visibility(row) == R_VISIBLE) != on) {
        keep_chat_end();
        Rwidget_set_visibility(row, on ? R_VISIBLE : R_COLLAPSED);
    }
    if (!on) return;
    set_label(id("project.next.title"), store.next.front().title);
    set_label(id("project.next.note"), store.next.front().note);
    const auto show = id("project.next.show");
    const bool offer = !pane && store.ends != "part";
    if ((Rwidget_get_visibility(show) == R_VISIBLE) != offer) Rwidget_set_visibility(show, offer ? R_VISIBLE : R_COLLAPSED);
}

void App::start_project_task(bool change_first) {
    if (project_store_.next.empty() || lead_process_->running()) return;
    const auto task = project_store_.next.front();
    const auto composer = id("composer");
    if (run_mode_ != RunMode::Build) return set_status("Switch the run setup to Build first: the task changes files");
    if (!change_first) {
        if (!send_words(project_next_prompt(task, project_store_.kind, project_store_.show))) return;   // refused: the words stay in the composer
    } else {
        const std::string draft = Rtext_editor_get_text(composer);
        Rtext_editor_set_text(composer, (project_next_prompt(task, project_store_.kind, project_store_.show) + (trimmed(draft).empty() ? "" : "\n\n" + draft)).c_str());
        composer_changed();   // as tall as what was put in it
        Rwidget_focus(composer);
        project_changing_ = true;
        return;
    }
    project_store_.next.erase(project_store_.next.begin());
    save_project();
}

bool App::project_action(const std::string& name) {
    if (name == "nav.more") return space_action(name);
    if (name.rfind("project.", 0) != 0) return false;
    if (name == "project.new") begin_project();
    else if (name == "project.clone") begin_clone();
    else if (name == "project.import") offer_game_import(true);
    else if (name == "project.plain") leave_nebula();
    else if (name == "project.enter") enter_project(true);
    else if (name == "project.chat") enter_project(false);
    else if (space_action(name)) {}
    else if (name == "project.run") { if (project_store_.ends == "page") run_project(); else space_action("project.show"); }
    else if (name == "project.close") close_project_pane();
    else if (name == "project.full") set_project_full(!project_full_);
    else if (name == "project.browser") { if (!project_web_address_.empty()) Ropen_url(project_web_address_.c_str()); }
    else if (name == "project.next.start") encore_pending_.push_back([this] { start_project_task(false); });
    else if (name == "project.next.change") encore_pending_.push_back([this] { start_project_task(true); });
    else if (name == "project.next.aside") project_next_aside_ = true;
    else if (name == "project.make") { if (captain_open() && captain_view_ == CaptainView::Plan) make_project(); }
    return true;
}

// ---- Every frame ---------------------------------------------------------------------------------

void App::pump_project() {
    auto& made = new_project_;
    if (pending_tab_menu_ >= 0) open_workspace_tab_menu(std::exchange(pending_tab_menu_, -1), pending_tab_menu_x_, pending_tab_menu_y_);
    if (made.reading.valid() && made.reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try { made.neighbours = made.reading.get(); } catch (const std::exception&) { made.neighbours.clear(); }
        if (captain_open() && captain_view_ == CaptainView::Begin) {
            made.idea = Rtext_input_get_text(id("captain.ask"));
            captain_dirty_ = true;
        }
    }
    if (made.wanted && !made.reading.valid()) start_project_draft();
    if (made.working && !made.wanted && made.process) {
        const bool exited = !made.process->running();
        for (const auto& event : made.process->drain()) if (!made.turn.finished) handle_captain_event(event, made.turn, made.folder);
        if (exited && !made.turn.finished) {
            made.turn.finished = true;
            if (made.turn.text.empty() && made.turn.error.empty()) made.turn.error = "It ended without a plan.";
        }
        if (captain_view_ == CaptainView::Drawing && Rwidget_is_valid(made.doing)) {
            const auto seconds = static_cast<int>(std::chrono::duration<double>(std::chrono::steady_clock::now() - made.since).count());
            const auto what = !made.turn.text.empty() ? std::string("Writing it down") : made.turn.doing;
            set_label(made.doing, what + (seconds > 3 ? " · " + std::to_string(seconds) + " s" : ""));
        }
        if (made.turn.finished) {
            made.working = false;
            ProjectPlan draft;
            std::string why = made.turn.error;
            if (why.empty() && project_read(made.turn.text, made.neighbours, draft, why)) {
                made.draft = std::move(draft);
                place_project();
                made.draft.name = project_free_name(made.parent, made.draft.name);
                made.drafted = true;
                made.error.clear();
            } else made.error = why.empty() ? "The plan did not arrive." : why;
            std::error_code error;
            fs::remove_all(made.folder, error);
            if (captain_open() && captain_view_ == CaptainView::Drawing) project_go(made.drafted ? CaptainView::Plan : CaptainView::Begin);
            else {
                CaptainHail hail;
                hail.key = "project" + std::to_string(made.since.time_since_epoch().count());
                hail.failed = !made.error.empty();
                hail.title = hail.failed ? "The plan could not be drawn." : "The plan for " + made.draft.name + " is ready.";
                hail.detail = hail.failed ? cut(made.error, 200) : made.draft.headline;
                hail.yes = hail.failed ? "Try again" : "See the plan";
                hail.no = "Later";
                hail.accept = [this] { begin_project(); };
                captain_hail(std::move(hail));
            }
        }
    }
    if (made.arrived) {
        // (the panel was closed on what landed: it opens as it is, and a game is asked about there)
        if (!(captain_open() && captain_view_ == CaptainView::Clone)) {
            const auto root = made.clone_to;
            open_arrival(false);
            import_offered_.erase(SessionStore::normalize(root).string());
            import_due_ = !project_store_.game;
        }
        else if (Rwidget_is_valid(made.clone_sky)) Rwidget_invalidate(made.clone_sky);
    }
    // (asked from here, not from the switch itself: a dialog in the middle of a workspace change would stop it half done)
    if (import_due_ && !splash_.active() && !made.cloning) {
        import_due_ = false;
        offer_game_import(false);
    }
    if (made.cloning) {
        if (made.clone.running()) {
            // Git writes its progress over one line.
            auto said = made.clone.output();
            while (!said.empty() && (said.back() == '\r' || said.back() == '\n')) said.pop_back();
            if (const auto at = said.find_last_of("\r\n"); at != std::string::npos) said.erase(0, at + 1);
            const auto progress = clone_progress(made.clone.output());
            made.clone_whole = std::max(made.clone_whole, progress.whole);
            // (the ring moves toward where git is, never in jumps)
            made.clone_shown += (made.clone_whole - made.clone_shown) * 0.12f;
            if (progress.stage != made.clone_stage) made.clone_part = 0.0f;
            made.clone_part += (static_cast<float>(std::max(progress.percent, 0)) / 100.0f - made.clone_part) * 0.18f;
            static const std::regex rate(R"(([\d.]+) (KiB|MiB|GiB)/s)");
            if (std::smatch match; std::regex_search(progress.detail, match, rate)) made.clone_speed = std::stof(match[1].str()) * (match[2] == "KiB" ? 1.0f / 1024.0f : match[2] == "GiB" ? 1024.0f : 1.0f);
            if (captain_view_ == CaptainView::Clone && Rwidget_is_valid(made.clone_sky)) {
                Rwidget_invalidate(made.clone_sky);
                if (Rwidget_is_valid(made.clone_bars)) Rwidget_invalidate(made.clone_bars);
                static const char* const names[] = {"Asking for it", "Receiving", "Putting it together", "Writing the files"};
                if (progress.stage != made.clone_stage) {
                    made.clone_stage = progress.stage;
                    set_label(made.clone_doing, names[progress.stage]);
                    for (int at = 0; at < 4; ++at) {
                        if (!Rwidget_is_valid(made.clone_steps[at])) continue;
                        // (done: said plainly; in hand: in the accent; ahead: quiet)
                        Rwidget_set_color_role(made.clone_steps[at], R_COLOR_TEXT, at == progress.stage ? R_COLOR_ACCENT : at < progress.stage ? R_COLOR_TEXT : R_COLOR_TEXT_PLACEHOLDER, 1.0f);
                    }
                }
                set_label(made.clone_percent, std::to_string(static_cast<int>(made.clone_shown * 100.0f + 0.5f)) + "%");
                // (git's own lines are never shown raw: before its numbers come, how much there is to bring)
                static const std::regex counted(R"(Enumerating objects: (\d+))");
                std::string waiting = "Waiting for the first answer";
                const auto heard = made.clone.output();
                if (std::smatch match; std::regex_search(heard, match, counted)) {
                    auto count = match[1].str();
                    for (int at = static_cast<int>(count.size()) - 3; at > 0; at -= 3) count.insert(static_cast<size_t>(at), ",");
                    waiting = count + " objects to bring";
                }
                set_label(made.doing, progress.percent < 0 || progress.stage == 0 ? waiting : progress.detail);
                // How long still, from how it has gone so far; said once there is enough to go by.
                const float elapsed = std::chrono::duration<float>(std::chrono::steady_clock::now() - made.clone_began).count();
                if (made.clone_whole > 0.12f && elapsed > 2.0f) {
                    const int left = static_cast<int>(elapsed * (1.0f - made.clone_whole) / made.clone_whole);
                    set_label(made.clone_left, left < 5 ? (made.clone_whole > 0.9f ? "Almost here" : "A few seconds left") : left < 90 ? "About " + std::to_string((left + 4) / 5 * 5) + " seconds left" : "About " + std::to_string((left + 30) / 60) + " minutes left");
                }
            }
        } else {
            made.cloning = false;
            if (made.clone.status() == 0) {
                // Still watching: the page says what landed, and the person chooses how it opens.
                // Left to clone by itself: it opens in its tab, and a game is asked about there.
                if (captain_open() && captain_view_ == CaptainView::Clone) {
                    made.arrived = true;
                    made.clone_landed = std::chrono::steady_clock::now();
                    made.arrived_game = detect_game(made.clone_to);
                    made.arrived_last.clear();
                    made.arrived_facts = clone_facts(made.clone_to, made.arrived_last);
                    render_captain();
                } else {
                    const auto root = made.clone_to;
                    made.arrived = true;
                    made.arrived_game = {};
                    open_arrival(false);
                    import_offered_.erase(SessionStore::normalize(root).string());
                    import_due_ = !project_store_.game;
                }
            } else {
                auto why = trimmed(made.clone.output());
                for (const char* mark : {"fatal: ", "ERROR: ", "error: "}) if (const auto at = why.find(mark); at != std::string::npos) { why = why.substr(at + std::string(mark).size()); break; }
                made.error = made.clone_stopped ? "Stopped. Nothing was kept." : "It could not be cloned: " + cut(why.substr(0, why.find('\n')), 200);
                if (captain_open() && captain_view_ == CaptainView::Clone) project_go(CaptainView::Clone);
                else set_status(made.error);
            }
        }
    }
    follow_looks();
    refresh_project_page();
    refresh_project_next();
    pump_project_pane();
    if (project_full_ && std::chrono::steady_clock::now() > project_hint_until_ && Rwidget_get_visibility(id("web.full.hint")) == R_VISIBLE) Rwidget_set_visibility(id("web.full.hint"), R_COLLAPSED);
}

} // namespace stellar
