// A new project with the Captain: one sentence, a draft the person settles, then a folder that works
// in its own tab. The + menu opens it in the Captain's panel (Begin, Drawing, Plan, Clone); "Make it"
// opens the new workspace on its sky, where the first run lights what the project is made of; going
// in shows the chat with the running page beside it, and what comes next over the composer.
// What is read, drafted and made is in src/core/new_project.cpp; this is how it is shown and run.
#include "app.hpp"
#include "captain_mark.hpp"
#include "controls.hpp"
#include "empty_signs.hpp"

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
    std::string out = "orchestrator, code-reviewer";
    for (const auto& agent : plan.agents) out += ", " + agent.name;
    return out;
}

// The project as a system: its name in the middle and what it is made of on its orbits. `lit` worlds
// are there; the others are still to come.
void paint_system(Rid widget, RPainter* painter, float width, float height, const std::string& name, const std::vector<std::string>& parts, int lit, bool drafted, Rid font, const SceneView& view) {
    float accent[4], text[4], ground[4];
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    Rwidget_get_color(widget, R_COLOR_TEXT, &text[0], &text[1], &text[2], &text[3]);
    Rwidget_get_color(widget, R_COLOR_WINDOW, &ground[0], &ground[1], &ground[2], &ground[3]);
    const auto under = [&](float strength, float* out) { for (int i = 0; i < 3; ++i) out[i] = ground[i] + (accent[i] - ground[i]) * strength; };
    constexpr float kTilt = -0.24f;
    const float size = std::min(width, height * 1.36f), cx = width * 0.5f, cy = height * 0.47f;
    const float tc = std::cos(kTilt), ts = std::sin(kTilt), time = view.still ? 0.0f : view.time;
    const auto place = [&](int ring, float angle, float& x, float& y) {
        static constexpr float rx[] = {0.20f, 0.31f, 0.42f}, ry[] = {0.10f, 0.17f, 0.25f};
        const float a = std::cos(angle) * rx[ring] * size, b = std::sin(angle) * ry[ring] * size;
        x = cx + a * tc - b * ts;
        y = cy + a * ts + b * tc;
    };
    for (int ring = 0; ring < 3; ++ring) {
        float px = 0.0f, py = 0.0f;
        place(ring, 0.0f, px, py);
        constexpr int kSteps = 72;
        for (int i = 1; i <= kSteps; ++i) {
            float x, y;
            place(ring, 6.2831853f * static_cast<float>(i) / kSteps, x, y);
            Rdraw_line(painter, px, py, x, y, 1.0f, accent[0], accent[1], accent[2], 0.26f);
            px = x;
            py = y;
        }
    }
    float fill[3];
    const float core = size * 0.055f;
    under(0.18f, fill);
    Rdraw_circle(painter, cx, cy, core + 1.5f, accent[0], accent[1], accent[2], 1.0f);
    Rdraw_circle(painter, cx, cy, core, fill[0], fill[1], fill[2], 1.0f);
    const auto write = [&](const std::string& words, Rid face, float points, float x, float y, float strength) {
        if (words.empty()) return;
        float w = 0.0f, h = 0.0f;
        Rfont_measure_text(face, points, words.c_str(), &w, &h);
        // A quiet patch keeps the orbits off the words.
        Rdraw_rect(painter, x - w * 0.5f - 4.0f, y, w + 8.0f, h, 4.0f, ground[0], ground[1], ground[2], 0.72f);
        Rdraw_text(painter, face, points, std::round(std::clamp(x - w * 0.5f, 4.0f, std::max(4.0f, width - w - 4.0f))), std::round(y), words.c_str(), text[0], text[1], text[2], text[3] * strength);
    };
    const bool large = size > 420.0f;
    write(name, font, large ? 24.0f : 19.0f, cx, cy + core + 7.0f, 1.0f);
    static constexpr float start[] = {3.58f, -0.66f, 2.06f}, pace[] = {0.030f, -0.021f, 0.014f};
    for (size_t i = 0; i < parts.size() && i < 3; ++i) {
        float x, y;
        place(static_cast<int>(i), start[i] + std::sin(time * std::abs(pace[i]) * 6.0f) * 0.22f * (pace[i] > 0 ? 1.0f : -1.0f), x, y);
        const float radius = (large ? 9.0f : 6.5f) + static_cast<float>(i) * 1.3f;
        const bool there = static_cast<int>(i) < lit;
        if (there) for (int halo = 3; halo > 0; --halo) Rdraw_circle(painter, x, y, radius + static_cast<float>(halo) * 4.0f, accent[0], accent[1], accent[2], 0.07f);
        Rdraw_circle(painter, x, y, radius + 1.5f, accent[0], accent[1], accent[2], 1.0f);
        under(there ? 1.0f : drafted ? 0.36f : 0.14f, fill);
        Rdraw_circle(painter, x, y, radius, fill[0], fill[1], fill[2], 1.0f);
        write(parts[i], R_INVALID_ID, 13.0f, x, y + radius + 5.0f, there || drafted ? 0.95f : 0.72f);
    }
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
    return captain_view_ == CaptainView::Begin || captain_view_ == CaptainView::Drawing || captain_view_ == CaptainView::Plan || captain_view_ == CaptainView::Clone;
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
    case CaptainView::Begin: return "What do you want to build?";
    case CaptainView::Plan: return "Change anything: the name, the stack, the order";
    case CaptainView::Clone: return "owner/name, or a Git address";
    default: return "";
    }
}

// Enter in the field.
void App::project_commit(const std::string& text) {
    if (captain_view_ == CaptainView::Begin) draw_project({});
    else if (captain_view_ == CaptainView::Plan && !trimmed(text).empty()) draw_project(trimmed(text));
    else if (captain_view_ == CaptainView::Clone) clone_project();
}

// ---- Begin ---------------------------------------------------------------------------------------

void App::render_project_begin(Rid body) {
    auto& made = new_project_;
    const auto head = box(body, true, 6.0f);
    Rlabel_set_font(label(head, "Say it in a sentence.", "title display", 26.0f), display_font());
    std::string known;
    size_t built = 0;
    for (const auto& one : made.neighbours) if (!one.stack.empty()) { known += (known.empty() ? "" : ", ") + one.name; ++built; }
    label(head, built ? "I know how you built your other projects (" + cut(known, 80) + "), so I only ask what I cannot guess." : "I draft the whole project from it, and ask only what I cannot guess.", "muted", 0.0f, true);
    if (!made.error.empty()) set_label_danger(label(head, made.error, nullptr, 13.0f, true), true);

    const auto section = box(body, true, 8.0f);
    label(section, "Or begin with", "section", 12.0f);
    const auto grid = Rwidget_add_child(section, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(grid, 2);
    Rpanel_set_spacing(grid, 8.0f);
    const auto tile = [&](const char* sign, const std::string& title, const std::string& detail, bool chosen, std::function<void()> act) {
        const auto button = Rwidget_add_child(grid, controls::button("", chosen ? controls::Button::Secondary : controls::Button::Quiet));
        if (chosen) Rwidget_set_class(button, "row-chosen");
        Rwidget_set_size(button, -1.0f, 62.0f);
        Rwidget_set_metric(button, R_METRIC_CORNER_RADIUS, 12.0f);
        Rwidget_set_metric(button, R_METRIC_PADDING_X, 14.0f);
        Rslot_set_halign(button, R_HALIGN_FILL);
        Rwidget_set_accessible_name(button, (title + ", " + detail).c_str());
        Rwidget_set_accessible_role(button, R_ROLE_CHECKBOX);
        Rwidget_set_accessible_checked(button, chosen ? 1 : 0);
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(captain_callback(act)));
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (at > 0 && at <= app.captain_callbacks_.size()) app.encore_pending_.push_back(app.captain_callbacks_[at - 1]);
        }, this);
        const auto content = box(button, false, 13.0f);
        Rwidget_set_hit_testable(content, R_FALSE);
        Rslot_set_halign(content, R_HALIGN_FILL);
        Rslot_set_valign(content, R_VALIGN_CENTER);
        icon(content, icon_texture(chosen ? "check" : sign), 17.0f);
        const auto words = box(content, true, 2.0f);
        Rslot_set_fill(words, 1.0f);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        Rlabel_set_ellipsis(label(words, title), R_TRUE);
        Rlabel_set_ellipsis(label(words, detail, "muted", 13.0f), R_TRUE);
        captain_rows_.push_back({button, std::move(act), false});
    };
    // A choice stays in the field's company: the words typed so far are kept.
    const auto again = [this] {
        new_project_.idea = Rtext_input_get_text(id("captain.ask"));
        render_captain();
        Rwidget_focus(id("captain.ask"));
    };
    size_t shown = 0;
    for (const auto& one : made.neighbours) {
        if (one.stack.empty() || shown++ >= 3) continue;
        tile("worlds", "The setup of " + one.name, one.stack, made.like == one.name, [this, again, name = one.name] {
            new_project_.like = new_project_.like == name ? "" : name;
            again();
        });
    }
    if (!transcript_text_.empty() && !current_thread_id_.empty()) tile("nav-chat", "This chat: " + cut(run_title_.empty() ? "untitled" : run_title_, 40), "Its words move into the project", made.chat, [this, again] {
        new_project_.chat = !new_project_.chat;
        again();
    });
    if (!tesseract_.empty()) tile("nav-canvas", "The design in Tesseract", "Its screens become the first task", made.design, [this, again] {
        new_project_.design = !new_project_.design;
        again();
    });
    std::string files;
    for (const auto& file : made.files) files += (files.empty() ? "" : ", ") + file.filename().string();
    tile("files", made.files.empty() ? "Notes, a PDF or pictures" : std::to_string(made.files.size()) + (made.files.size() == 1 ? " file" : " files"), made.files.empty() ? "I read them first, and they move along" : files, !made.files.empty(), [this, again] {
        auto& files = new_project_.files;
        if (!files.empty()) { files.clear(); return again(); }
        RFileDialogDesc desc{};
        desc.parent = window_;
        desc.title = "What the project begins with";
        desc.flags = R_FILE_DIALOG_MULTIPLE;
        if (Rfile_dialog_open(&desc)) for (int i = 0; i < Rfile_dialog_get_result_count() && files.size() < 12; ++i) {
            std::error_code error;
            const fs::path file = Rfile_dialog_get_result(i);
            if (fs::is_regular_file(file, error) && fs::file_size(file, error) < 30u * 1024u * 1024u) files.push_back(file);
        }
        again();
    });
    const auto row = box(section, false, 4.0f);
    Rwidget_add_child(row, captain_button("Look at another project…", controls::Button::Flat, [this, again] {
        RFileDialogDesc desc{};
        desc.parent = window_;
        desc.title = "A project whose setup you like";
        const auto start = new_project_.parent.string();
        desc.directory = start.c_str();
        if (const char* chosen = Rfile_dialog_select_folder(&desc)) {
            const fs::path root = SessionStore::normalize(chosen);
            new_project_.more.push_back(root);
            new_project_.like = root.filename().string();
            read_project_neighbours();
        }
        again();
    }, "It is read, never changed"));
}

// ---- Drawing the plan ----------------------------------------------------------------------------

void App::draw_project(const std::string& change) {
    auto& made = new_project_;
    if (captain_view_ == CaptainView::Begin) made.idea = trimmed(Rtext_input_get_text(id("captain.ask")));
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
        paint_system(widget, painter, width, height, "", {"", "", ""}, 0, false, app.display_font(), view);
    }, this);
    made.sky = sky;
}

// ---- The plan ------------------------------------------------------------------------------------

void App::render_project_plan(Rid body) {
    auto& made = new_project_;
    const auto plan = project_settled(made.draft);
    const auto columns = box(body, false, 24.0f);
    const auto left = box(columns, true, 18.0f);
    Rslot_set_fill(left, 1.0f);
    const auto head = box(left, true, 6.0f);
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
            if (const char* chosen = Rfile_dialog_select_folder(&desc)) new_project_.parent = chosen;
            render_captain();
        }, "Choose the folder it goes in"));
        made.place = label(content, "", "muted", 13.0f);
        Rlabel_set_ellipsis(made.place, R_TRUE);
        show_project_place();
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
    const auto two = [&](const char* name, const std::string& first, const std::string& second) {
        const auto content = fact(name);
        label(content, first, nullptr, 0.0f, true);
        if (!second.empty()) label(content, second, "muted", 13.0f, true);
    };
    two("Built with", plan.stack, plan.stack_why);
    if (!plan.run.empty()) two("Starts with", plan.run, "Stellar runs it here to show you the page");
    std::string from;
    for (const auto& agent : plan.agents) if (!agent.from.empty() && from.find(agent.from) == std::string::npos) from += (from.empty() ? "" : " and ") + agent.from;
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
        paint_system(widget, painter, width, height, project_folder_name(app.new_project_.draft.name), app.new_project_.shown.parts, 0, true, app.display_font(), view);
    }, this);
    made.sky = sky;
    Rslot_set_padding(label(right, "Tasks, one after the other", "section", 12.0f), 0, 4, 0, 0);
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
    label(right, plan.tasks.size() > 2 ? "The first two start at once. The rest wait for your word." : "Both start at once.", "muted", 12.0f, true);
}

void App::show_project_place() {
    const auto& made = new_project_;
    if (!Rwidget_is_valid(made.place)) return;
    const auto name = project_folder_name(made.draft.name);
    std::error_code error;
    const bool taken = !name.empty() && fs::exists(made.parent / name, error);
    Rlabel_set_text(made.place, name.empty() ? "It needs a name of letters or digits" : taken ? (short_path(made.parent / name) + " is taken").c_str() : (short_path(made.parent / name) + ", with its own Git repository").c_str());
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
    if (captain_view_ == CaptainView::Begin) Rwidget_add_child(act, captain_button("Draw the plan", controls::Button::Primary, [this] { draw_project({}); }));
    else if (captain_view_ == CaptainView::Drawing) Rwidget_add_child(act, captain_button("Stop", controls::Button::Danger, [this] { stop_project_draft(); }));
    else if (captain_view_ == CaptainView::Plan) Rwidget_add_child(act, captain_button("Start over", controls::Button::Flat, [this] {
        new_project_.drafted = false;
        read_project_neighbours();
        project_go(CaptainView::Begin);
    }, "Back to your sentence"));
    else if (made.clone.running()) Rwidget_add_child(act, captain_button("Stop", controls::Button::Danger, [this] { new_project_.clone_stopped = true; new_project_.clone.stop(); }));
    else Rwidget_add_child(act, captain_button("Clone", controls::Button::Primary, [this] { clone_project(); }));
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
    if (captain_view_ == CaptainView::Begin) {
        key("Enter", "draw the plan");
        space();
        label(foot, "Makes nothing until you approve", "muted", 12.0f);
    } else if (captain_view_ == CaptainView::Drawing) {
        key("Esc", "leave it working");
        space();
        label(foot, std::string(harness_label(captain_harness())) + " · reads only", "muted", 12.0f);
    } else if (captain_view_ == CaptainView::Clone) {
        key("Enter", "clone");
        space();
        label(foot, "Into " + short_path(made.parent), "muted", 12.0f);
    } else {
        label(foot, "Makes the folder and its repository, and starts one chat. Commits and publishes nothing.", "muted", 12.0f);
        space();
        key("Ctrl+Enter", "");
        Rwidget_add_child(foot, captain_button("Make it", controls::Button::Primary, [this] { make_project(); }));
    }
}

// ---- Clone ---------------------------------------------------------------------------------------

void App::render_project_clone(Rid body) {
    auto& made = new_project_;
    const auto head = box(body, true, 6.0f);
    const bool working = made.clone.running();
    Rlabel_set_font(label(head, working ? "Cloning " + made.clone_to.filename().string() : "Which repository?", "title display", 26.0f), display_font());
    made.doing = label(head, working ? "Asking for it" : "From GitHub as owner/name, or any address Git understands.", "muted", 0.0f, true);
    if (!made.error.empty()) set_label_danger(label(head, made.error, nullptr, 13.0f, true), true);
    if (working) return;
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
        else made.cloning = true;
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
    const auto root = SessionStore::normalize(made.parent / name);
    const auto plan = project_settled(made.draft);
    ProjectStore store(root);
    try {
        project_make(root, made.idea, plan, made.neighbours, project_materials());
        // It opens as this workspace looks and works: the theme, the harness, the models.
        share_profile(root);
        store.idea = made.idea;
        store.name = plan.name;
        store.stack = plan.stack;
        store.run = plan.run;
        store.crew = crew_words(plan);
        store.parts = plan.parts;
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
        set_status(plan.name + " is made in " + short_path(made.parent) + " · open it from the + menu");
        return;
    }
    const auto idea = made.idea;
    // The next one starts from nothing; where they go and what was looked at stay.
    made.drafted = made.chat = made.design = false;
    made.idea.clear();
    made.like.clear();
    made.files.clear();
    made.draft = {};
    run_mode_ = RunMode::Build;
    Rcombo_box_set_selected(id("run.mode"), static_cast<int>(run_mode_));
    const bool started = send_words(project_first_prompt(idea, plan)) && lead_process_->running();
    if (started) {
        run_title_ = "First page";
        Rlabel_set_text(id("run.title"), run_title_.c_str());
        save_thread();
    }
    project_store_.thread = current_thread_id_;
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
        paint_system(widget, painter, width, height, app.project_store_.name, app.project_store_.parts, app.project_store_.state == "ready" ? 1 : 0, false, app.display_font(), app.scene_view(widget));
    }, this);
    Rcustom_set_paint_callback(id("project.stars"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        paint_star_field(widget, painter, width, height, static_cast<App*>(user)->scene_view(widget));
    }, this);
    project_store_ = ProjectStore(workspace_.root());
    project_store_.load();
    show_project_page();
}

// Another workspace came on screen.
void App::project_workspace_changed() {
    set_project_full(false);
    if (Rwidget_is_valid(project_web_)) Rwidget_destroy(project_web_);
    project_web_ = R_INVALID_ID;
    project_web_address_.clear();
    project_next_aside_ = project_changing_ = false;
    project_signature_.clear();
    project_store_ = ProjectStore(workspace_.root());
    project_store_.load();
    show_project_page();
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
    if (store.state == "making" && current_thread_id_ == store.thread && !lead_process_->running()) {
        // The process is gone a moment before its last word is read: how it ended is in that word.
        const auto ended = std::find_if(run_events_.rbegin(), run_events_.rend(), [](const auto& event) { return event.kind == EventKind::RunFinished; });
        const bool said = ended != run_events_.rend();
        if (said || now - project_quiet_since_ > std::chrono::seconds(3)) {
            store.state = (said ? !ended->is_error : captain_order_state(store.thread) == "landed") ? "ready" : "failed";
            save_project();
        }
    }
    const int done = project_progress();
    const bool failed = store.state == "failed";
    auto doing = store.state == "making" && lead_process_->running() ? captain_doing(run_events_) : std::string();
    // (a command said in words of its own: "Run the tests")
    if (doing.rfind("Running ", 0) == 0 && doing.size() > 8 && std::isupper(static_cast<unsigned char>(doing[8]))) doing.erase(0, 8);
    const auto signature = std::to_string(done) + store.state + doing;
    if (signature == project_signature_) return;
    project_signature_ = signature;
    const auto body = id("project.words");
    const auto focused = Rwindow_get_focused_widget(window_);
    const bool had_focus = Rwidget_is_valid(focused) && Rwidget_is_valid(project_button_) && focused == project_button_;
    Rwidget_clear_children(body);
    project_button_ = R_INVALID_ID;
    const auto head = box(body, true, 10.0f);
    Rslot_set_padding(head, 0, 0, 0, 22);
    Rlabel_set_font(label(head, done == 5 ? (store.run.empty() ? store.name + " has its first part." : store.name + " has its first page.") : failed ? store.name + " stopped on the way." : store.name + " is taking shape.", "title display", 32.0f, true), display_font());
    const auto ahead = store.next.size();
    label(head, done == 5 ? (ahead == 0 ? std::string("That was the whole plan.") : ahead == 1 ? std::string("One task is still ahead. It starts when you say so.") : (ahead == 2 ? "Two" : ahead == 3 ? "Three" : std::to_string(ahead)) + " tasks are still ahead. Each starts when you say so.")
        : failed ? std::string("Its chat says why. Tell the agent how to go on, or try again there.")
        : std::string("You can go on with something else: it keeps working here, and its tab tells you when there is something to see."), "muted", 0.0f, true);
    const auto step = [&](int at, const std::string& title, const std::string& detail) {
        Rwidget_set_accessible_hidden(Rwidget_add_child(body, Rwidget_create(R_WIDGET_SEPARATOR)), R_TRUE);
        const auto row = box(body, false, 14.0f);
        Rslot_set_padding(row, 0, 11, 0, 11);
        const bool here = at == done + 1;
        const auto sign = label(row, done >= at ? "✓" : here && failed ? "!" : here ? "●" : "○", nullptr, done >= at ? 15.0f : 13.0f);
        Rwidget_set_size(sign, 16.0f, -1.0f);
        Rslot_set_valign(sign, R_VALIGN_TOP);
        Rwidget_set_color_role(sign, R_COLOR_TEXT, done >= at ? R_COLOR_SUCCESS : here && failed ? R_COLOR_DANGER : here ? R_COLOR_ACCENT : R_COLOR_TEXT_DISABLED, 1.0f);
        const auto words = box(row, true, 2.0f);
        Rslot_set_fill(words, 1.0f);
        const auto name = label(words, title, done + 1 < at ? "muted" : nullptr, 0.0f, true);
        Rwidget_set_accessible_description(name, done >= at ? "Done" : here ? (failed ? "Stopped here" : "Under way") : "Ahead");
        Rlabel_set_ellipsis(label(words, here && !doing.empty() ? doing : detail, "muted", 13.0f), R_TRUE);
    };
    step(1, "Folder and Git repository", short_path(workspace_.root()));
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
    if (done == 5) project_button_ = button(store.run.empty() ? "Go in" : "See the first page", controls::Button::Primary, "project.enter");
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
    if (page && !project_store_.run.empty()) run_project();
    Rwidget_focus(id("composer"));
}

// ---- The running page beside the chat ------------------------------------------------------------

void App::run_project() {
    if (project_store_.run.empty()) return set_status("This project says no command that starts it");
    auto& server = project_servers_[workspace_.root()];
    if (!server) server = std::make_unique<ProjectServer>();
    server->open = true;
    if (!server->command.running()) {
        std::string why;
        server->error.clear();
        server->since = std::chrono::steady_clock::now();
        if (!server->command.start(workspace_.root(), project_store_.run, why)) server->error = why;
    }
    close_watch();
    set_active_view(id("center.tabs"), 0);
    keep_chat_end();
    pump_project_pane();
}

void App::close_project_pane() {
    set_project_full(false);
    if (const auto server = project_servers_.find(workspace_.root()); server != project_servers_.end()) {
        server->second->open = false;
        server->second->command.stop();   // nobody looks at it: it does not go on working
    }
    if (Rwidget_is_valid(project_web_)) Rwidget_destroy(project_web_);
    project_web_ = R_INVALID_ID;
    project_web_address_.clear();
    keep_chat_end();
    pump_project_pane();
    Rwidget_focus(id("composer"));
}

void App::pump_project_pane() {
    const auto pane = id("project.pane");
    const auto found = project_servers_.find(workspace_.root());
    auto* server = found == project_servers_.end() ? nullptr : found->second.get();
    const bool on = server && server->open && !encore_.on;
    if ((Rwidget_get_visibility(pane) == R_VISIBLE) != on) Rwidget_set_visibility(pane, on ? R_VISIBLE : R_COLLAPSED);
    if (!on) return;
    const bool running = server->command.running();
    const auto output = server->command.output();
    const auto address = running ? local_address(output) : std::string();
    const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - server->since).count();
    std::string title = "Running", note = address, message;
    if (!running) {
        title = "Stopped";
        note = project_store_.run;
        auto tail = trimmed(output);
        if (tail.size() > 700) tail = "…" + tail.substr(tail.size() - 700);
        while (tail.size() > 3 && (static_cast<unsigned char>(tail[3]) & 0xC0) == 0x80) tail.erase(3, 1);
        message = !server->error.empty() ? server->error : project_store_.run + " ended." + (tail.empty() ? "" : "\n\n" + tail);
    } else if (address.empty()) {
        title = "Starting";
        note = project_store_.run;
        message = waited > 25.0 ? "It started, but has not said where it answers yet." : "Waiting for the page…";
    }
    set_label(id("project.pane.title"), title);
    set_label(id("project.pane.note"), note);
    Rwidget_set_color_role(id("project.pane.dot"), R_COLOR_PANEL, !running ? R_COLOR_DANGER : address.empty() ? R_COLOR_WARNING : R_COLOR_SUCCESS, 1.0f);
    for (const char* name : {"project.full", "project.browser"}) if ((Rwidget_is_enabled(id(name)) != 0) != !address.empty()) Rwidget_set_enabled(id(name), !address.empty());
    const auto again = id("project.again");
    if ((Rwidget_get_visibility(again) == R_VISIBLE) == running) Rwidget_set_visibility(again, running ? R_COLLAPSED : R_VISIBLE);
    if (!address.empty() && address != project_web_address_) {
        if (!Rwidget_is_valid(project_web_)) {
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
        Rweb_view_load_url(project_web_, address.c_str());
        project_web_address_ = address;
    }
    if (Rwidget_is_valid(project_web_) && *Rweb_view_get_error(project_web_)) message = std::string("The page cannot be shown here: ") + Rweb_view_get_error(project_web_) + "\n\nOpen it in your browser instead.";
    const bool page = message.empty() && Rwidget_is_valid(project_web_);
    if (Rwidget_is_valid(project_web_) && !project_full_ && (Rwidget_get_visibility(project_web_) == R_VISIBLE) != page) Rwidget_set_visibility(project_web_, page ? R_VISIBLE : R_COLLAPSED);
    set_label(id("project.pane.message"), message);
    const auto words = id("project.pane.message");
    if ((Rwidget_get_visibility(words) == R_VISIBLE) == page) Rwidget_set_visibility(words, page ? R_COLLAPSED : R_VISIBLE);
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
    const bool pane = project_servers_.count(workspace_.root()) && project_servers_[workspace_.root()]->open;
    const bool next = store.known() && store.entered && !store.next.empty() && !project_next_aside_ && !project_changing_;
    const bool on = next && !busy && !encore_.on && current_thread_id_ == store.thread;
    const auto row = id("project.next.row");
    if ((Rwidget_get_visibility(row) == R_VISIBLE) != on) {
        keep_chat_end();
        Rwidget_set_visibility(row, on ? R_VISIBLE : R_COLLAPSED);
    }
    if (!on) return;
    set_label(id("project.next.title"), store.next.front().title);
    set_label(id("project.next.note"), store.next.front().note);
    const auto show = id("project.next.show");
    const bool offer = !pane && !store.run.empty();
    if ((Rwidget_get_visibility(show) == R_VISIBLE) != offer) Rwidget_set_visibility(show, offer ? R_VISIBLE : R_COLLAPSED);
}

void App::start_project_task(bool change_first) {
    if (project_store_.next.empty() || lead_process_->running()) return;
    const auto task = project_store_.next.front();
    const auto composer = id("composer");
    if (run_mode_ != RunMode::Build) return set_status("Switch the run setup to Build first: the task changes files");
    if (!change_first) {
        if (!send_words(project_next_prompt(task))) return;   // refused: the words stay in the composer
    } else {
        const std::string draft = Rtext_editor_get_text(composer);
        Rtext_editor_set_text(composer, (project_next_prompt(task) + (trimmed(draft).empty() ? "" : "\n\n" + draft)).c_str());
        composer_changed();   // as tall as what was put in it
        Rwidget_focus(composer);
        project_changing_ = true;
        return;
    }
    project_store_.next.erase(project_store_.next.begin());
    save_project();
}

bool App::project_action(const std::string& name) {
    if (name.rfind("project.", 0) != 0) return false;
    if (name == "project.new") begin_project();
    else if (name == "project.clone") begin_clone();
    else if (name == "project.enter") enter_project(true);
    else if (name == "project.chat") enter_project(false);
    else if (name == "project.run" || name == "project.again") run_project();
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
                draft.name = project_free_name(made.parent, draft.name);
                made.draft = std::move(draft);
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
    if (made.cloning) {
        if (made.clone.running()) {
            // Git writes its progress over one line.
            auto said = made.clone.output();
            while (!said.empty() && (said.back() == '\r' || said.back() == '\n')) said.pop_back();
            if (const auto at = said.find_last_of("\r\n"); at != std::string::npos) said.erase(0, at + 1);
            if (captain_view_ == CaptainView::Clone && Rwidget_is_valid(made.doing) && !said.empty()) set_label(made.doing, cut(said, 90));
        } else {
            made.cloning = false;
            if (made.clone.status() == 0) {
                made.address.clear();
                if (captain_open() && project_view()) close_captain();
                try { share_profile(made.clone_to); } catch (const std::exception&) {}
                open_workspace_tab(made.clone_to);
            } else {
                auto why = trimmed(made.clone.output());
                for (const char* mark : {"fatal: ", "ERROR: ", "error: "}) if (const auto at = why.find(mark); at != std::string::npos) { why = why.substr(at + std::string(mark).size()); break; }
                made.error = made.clone_stopped ? "Stopped. Nothing was kept." : "It could not be cloned: " + cut(why.substr(0, why.find('\n')), 200);
                if (captain_open() && captain_view_ == CaptainView::Clone) project_go(CaptainView::Clone);
                else set_status(made.error);
            }
        }
    }
    refresh_project_page();
    refresh_project_next();
    pump_project_pane();
    if (project_full_ && std::chrono::steady_clock::now() > project_hint_until_ && Rwidget_get_visibility(id("web.full.hint")) == R_VISIBLE) Rwidget_set_visibility(id("web.full.hint"), R_COLLAPSED);
    // Servers of workspaces whose tab was closed end with it.
    for (auto it = project_servers_.begin(); it != project_servers_.end();) {
        if (it->first != workspace_.root() && session_.find(it->first) < 0) it = project_servers_.erase(it);
        else ++it;
    }
}

} // namespace stellar
