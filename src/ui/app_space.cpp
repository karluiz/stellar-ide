// Spaces that are not programs: the ideas a new one can begin from (a slider in the Captain's panel), and
// what such a space ends in, beside its chat: a page to look at, a list of moves the person accepts, or
// what changed at each look. What a plan is and how files are moved is in src/core (new_project, spaces).
#include "app.hpp"
#include "controls.hpp"

#include <raven_web.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

namespace stellar {
namespace fs = std::filesystem;
namespace {

std::string cut(const std::string& text, size_t bytes) {
    if (text.size() <= bytes) return text;
    while (bytes > 0 && (static_cast<unsigned char>(text[bytes]) & 0xC0) == 0x80) --bytes;
    return text.substr(0, bytes) + "…";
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

void show(Rid widget, bool on) {
    if ((Rwidget_get_visibility(widget) == R_VISIBLE) != on) Rwidget_set_visibility(widget, on ? R_VISIBLE : R_COLLAPSED);
}

void set_label(Rid label, const std::string& text) {
    const char* shown = Rlabel_get_text(label);
    if (!shown || text != shown) Rlabel_set_text(label, text.c_str());
}

// What a space can be for. Each idea writes a sentence, whose gaps (…) the person fills.
struct Idea { const char *sign, *title, *detail, *sentence; };
struct Ideas { const char *kind, *title, *detail; Idea ideas[4]; };
constexpr Ideas kIdeas[] = {
    {"build", "Build something", "Software, set up the way you already work", {}},
    {"game", "Make a game", "Nebula: a studio crew, and it plays from the first step", {
        {"game", "A game from one idea", "Its verb, its feeling, its first playable", "A game where you …"},
        {"game-jump", "A platformer", "Jumps that feel good, levels that teach", "A platformer where you …"},
        {"game-puzzle", "A puzzle game", "One rule, then every way to turn it", "A puzzle game about …"},
        {"game-cozy", "A cozy game", "Calm loops, small rewards, no rush", "A cozy game about …"}}},
    {"ready", "Get something ready", "It ends as slides or a document you can hand over", {
        {"space-talk", "A workshop or a talk", "Slides, what you say, what people take home", "A two-hour workshop about … for …"},
        {"space-proposal", "A proposal", "From your notes, with the numbers checked", "A proposal for … to …"},
        {"space-report", "A report", "Written only from the files you give me", "A report on … for …"},
        {"space-join", "One document from many notes", "What does not fit is listed, never lost", "One document from my notes about …"}}},
    {"find", "Find something out", "It ends with an answer, and where each part comes from", {
        {"nav-compare", "Compare options", "A table with a source in every row", "Compare … and … for …"},
        {"space-papers", "Read a pile of papers", "Where they agree, and where they do not", "What these papers say about …"},
        {"space-code", "Understand someone else’s code", "How it works, before anyone touches it", "How … works, explained to me"},
        {"space-decision", "A decision to make", "Both sides argued, then it is your call", "Whether to … or …"}}},
    {"order", "Put something in order", "You see every change before it happens", {
        {"space-move", "A messy folder", "Names and places proposed, moved when you agree", "Put my … folder in order"},
        {"space-sheet", "A spreadsheet nobody trusts", "Errors found, the original left alone", "Check the spreadsheet of … and tell me what is wrong"},
        {"space-picture", "Photos and screenshots", "Grouped by what their names and dates say", "Sort my pictures of …"},
        {"space-join", "The same thing in three places", "One good copy, the rest set aside", "Find what is repeated in …"}}},
    {"watch", "Keep an eye on something", "It looks on its own days, and speaks when something changed", {
        {"space-look", "A web page", "What changed since the last look", "Every morning, tell me what changed on …"},
        {"nav-worktrees", "My repositories", "Each Monday: what moved, what is stuck", "Every Monday, what happened in …"},
        {"space-news", "A topic", "A word only when there is news", "Tell me when there is news about …"},
        {"nav-files", "A folder that fills up", "What is new in it, and what needs you", "Every day, tell me what is new in …"}}},
};
constexpr Idea kPlainBuilds[] = {
    {"nav-canvas", "A website", "Pages people can visit and share", "A website for …"},
    {"space-sheet", "A place to keep track", "A list you add to, search and look back on", "An app to keep track of …"},
    {"space-code", "A small tool", "One command that saves you a chore", "A command-line tool that …"},
};
constexpr int kPages = static_cast<int>(std::size(kIdeas));


std::string place_words(size_t count, const char* one, const char* many) { return std::to_string(count) + " " + (count == 1 ? one : many); }

// The dots of the slider: the page shown is a longer one, and the space between any two is the same.
constexpr float kDot = 7.0f, kDotLong = 22.0f, kDotGap = 10.0f, kDotsSide = 6.0f;
constexpr float kDotsWidth = kDotsSide * 2.0f + kDotLong + (kDot + kDotGap) * (kPages - 1);

int dot_under(float x, int page) {
    float right = kDotsSide - kDotGap * 0.5f;
    for (int i = 0; i < kPages; ++i) if (x < (right += (i == page ? kDotLong : kDot) + kDotGap)) return i;
    return kPages - 1;
}
} // namespace

// ---- The ideas -----------------------------------------------------------------------------------

// The field takes a sentence, and its first gap is selected: what is typed next fills it.
void App::write_idea(const std::string& sentence) {
    const auto field = id("captain.ask");
    new_project_.idea = sentence;
    ideas_writing_ = true;
    Rtext_input_set_text(field, sentence.c_str());
    ideas_writing_ = false;
    render_captain();
    Rwidget_focus(field);
    const std::string gap = "…";
    if (const auto at = sentence.find(gap); at != std::string::npos) Rtext_input_select(field, static_cast<int>(at), static_cast<int>(at + gap.size()));
}

void App::render_ideas(Rid body) {
    static_assert(std::tuple_size_v<decltype(ideas_rows_)> == static_cast<size_t>(kPages), "a row list for each page of ideas");
    static_assert(std::tuple_size_v<decltype(ideas_springs_)> == static_cast<size_t>(kPages), "a dot for each page of ideas");
    auto& made = new_project_;
    made.page = std::clamp(made.page, 0, kPages - 1);
    const auto section = box(body, true, 12.0f);
    const auto head = box(section, false, 4.0f);
    const auto words = box(head, true, 2.0f);
    Rslot_set_fill(words, 1.0f);
    ideas_title_ = label(words, kIdeas[made.page].title, nullptr, 16.0f);
    ideas_detail_ = label(words, kIdeas[made.page].detail, "muted", 13.0f);
    const auto arrow = [&](const char* sign, const char* name, int step) {
        const auto made = Rwidget_add_child(head, controls::icon_button(icon_texture(sign), name, controls::Button::Flat));
        const auto button = Rwidget_get_child(made, 0);
        Rslot_set_valign(made, R_VALIGN_CENTER);
        Rwidget_set_tooltip(button, name);
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(captain_callback([this, step] { turn_ideas(new_project_.page + step); })));
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (at > 0 && at <= app.captain_callbacks_.size()) app.encore_pending_.push_back(app.captain_callbacks_[at - 1]);
        }, this);
    };
    // One control turns the pages: the dots stand between the arrows, so nothing hangs under the cards.
    arrow("chevron-left", "Ideas before", -1);
    ideas_dots_ = Rwidget_add_child(head, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(ideas_dots_, kDotsWidth, 32.0f);
    Rslot_set_valign(ideas_dots_, R_VALIGN_CENTER);
    Rwidget_set_accessible_hidden(ideas_dots_, R_TRUE);   // the slider itself says its page
    Rwidget_set_cursor(ideas_dots_, R_CURSOR_HAND);
    ideas_pointed_ = -1;
    Rcustom_set_paint_callback(ideas_dots_, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_ideas_dots(widget, painter, width, height);
    }, this);
    Rwidget_set_event_callback(ideas_dots_, [](Rid widget, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        const auto point = [&](int page) { if (page != app.ideas_pointed_) { app.ideas_pointed_ = page; Rwidget_invalidate(widget); } };
        switch (event->type) {
        case R_EVENT_MOUSE_MOVE: point(dot_under(event->local_x, app.new_project_.page)); return R_TRUE;
        case R_EVENT_MOUSE_LEAVE: point(-1); return R_FALSE;
        case R_EVENT_MOUSE_DOWN:
            if (event->button != R_MOUSE_LEFT) return R_FALSE;
            app.turn_ideas(dot_under(event->local_x, app.new_project_.page));
            return R_TRUE;
        default: return R_FALSE;
        }
    }, this);
    arrow("chevron-right", "More ideas", 1);
    Rslot_set_padding(head, 0, 0, -10, 0);   // the last arrow's sign stands on the edge of the cards

    ideas_ = Rwidget_add_child(section, Rcarousel_create());
    Rwidget_set_size(ideas_, -1.0f, 62.0f * 2.0f + 8.0f);
    Rcarousel_set_indicators_visible(ideas_, R_FALSE);
    Rcarousel_set_arrows_visible(ideas_, R_FALSE);
    Rcarousel_set_loop(ideas_, R_TRUE);
    Rwidget_set_accessible_name(ideas_, "What a space can be for");
    for (auto& rows : ideas_rows_) rows.clear();
    for (int page = 0; page < kPages; ++page) {
        const auto holder = box(ideas_, true, 0.0f);
        Rwidget_set_accessible_name(holder, kIdeas[page].title);
        const auto grid = Rwidget_add_child(holder, Rwidget_create(R_WIDGET_UNIFORM_GRID));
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
            Rwidget_set_accessible_role(button, R_ROLE_RADIO_BUTTON);
            Rwidget_set_accessible_checked(button, chosen ? 1 : 0);
            Rwidget_set_user_handle(button, reinterpret_cast<void*>(captain_callback(act)));
            Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
                auto& app = *static_cast<App*>(user);
                const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
                if (at > 0 && at <= app.captain_callbacks_.size()) app.encore_pending_.push_back(app.captain_callbacks_[at - 1]);
            }, this);
            const auto content = box(button, false, 14.0f);
            Rwidget_set_hit_testable(content, R_FALSE);
            Rslot_set_halign(content, R_HALIGN_FILL);
            Rslot_set_valign(content, R_VALIGN_CENTER);
            icon(content, icon_texture(sign), 20.0f);
            const auto words = box(content, true, 2.0f);
            Rslot_set_fill(words, 1.0f);
            Rslot_set_valign(words, R_VALIGN_CENTER);
            Rlabel_set_ellipsis(label(words, title), R_TRUE);
            Rlabel_set_ellipsis(label(words, detail, "muted", 13.0f), R_TRUE);
            ideas_rows_[static_cast<size_t>(page)].push_back({button, std::move(act), false});
        };
        // An idea writes over an idea, and over nothing: never over the person's own words.
        const auto take = [this, page](int which, const std::string& sentence) {
            auto& made = new_project_;
            const std::string now = Rtext_input_get_text(id("captain.ask"));
            const bool own = !now.empty() && now != made.written;
            made.idea = now;
            made.picked = which;
            made.kind = kIdeas[page].kind;
            if (own) return render_captain(), Rwidget_focus(id("captain.ask"));
            made.written = sentence;
            write_idea(sentence);
        };
        const bool mine = made.picked >= 0 && made.kind == kIdeas[page].kind;
        if (page == 0) {
            int shown = 0;
            for (const auto& one : made.neighbours) {
                if (one.stack.empty() || shown >= 3) continue;
                const int which = shown++;
                tile("worlds", "The setup of " + one.name, one.stack, mine && made.like == one.name, [this, take, which, name = one.name] {
                    new_project_.like = name;
                    take(which, "An app that …, set up like " + name);
                });
            }
            tile("compass", "Something new", "I choose what fits, and say why", mine && made.picked == 3, [this, take] {
                new_project_.like.clear();
                take(3, "A page to …");
            });
            // With few projects open, plain ideas fill the page: every page is as full as the next.
            for (int i = 0; shown + 1 + i < 4; ++i) {
                const auto& idea = kPlainBuilds[i];
                tile(idea.sign, idea.title, idea.detail, mine && made.picked == 4 + i, [this, take, i, sentence = std::string(idea.sentence)] {
                    new_project_.like.clear();
                    take(4 + i, sentence);
                });
            }
        } else for (int i = 0; i < 4; ++i) {
            const auto& idea = kIdeas[page].ideas[i];
            tile(idea.sign, idea.title, idea.detail, mine && made.picked == i, [this, take, i, sentence = std::string(idea.sentence)] {
                new_project_.like.clear();
                take(i, sentence);
            });
        }
    }
    Rcarousel_set_page(ideas_, made.page, R_FALSE);
    captain_rows_ = ideas_rows_[static_cast<size_t>(made.page)];
    Rcarousel_set_page_changed_callback(ideas_, [](Rid, int page, void* user) { static_cast<App*>(user)->ideas_turned(page); }, this);
}

// Turning a page, its dot grows as the last one shrinks: also from the fifth to the first.
void App::paint_ideas_dots(Rid widget, RPainter* painter, float width, float height) {
    float ink[4], accent[4], share[kPages], all = kDotGap * (kPages - 1);
    Rwidget_get_color(widget, R_COLOR_TEXT, &ink[0], &ink[1], &ink[2], &ink[3]);
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    for (int i = 0; i < kPages; ++i) {
        const float wanted = i == new_project_.page ? 1.0f : 0.0f;
        auto& spring = ideas_springs_[static_cast<size_t>(i)];
        if (Raccessibility_get_reduce_motion()) Rspring_set(&spring, wanted);
        share[i] = std::clamp(Rdraw_spring(painter, &spring, wanted, R_MOTION_SMOOTH), 0.0f, 1.0f);
        all += kDot + (kDotLong - kDot) * share[i];
    }
    float x = (width - all) * 0.5f;
    for (int i = 0; i < kPages; ++i) {
        const float length = kDot + (kDotLong - kDot) * share[i], rest = i == ideas_pointed_ ? 0.85f : 0.5f;
        float c[4];
        for (int k = 0; k < 3; ++k) c[k] = ink[k] + (accent[k] - ink[k]) * share[i];
        c[3] = rest + (1.0f - rest) * share[i];
        Rdraw_rect(painter, x, (height - kDot) * 0.5f, length, kDot, kDot * 0.5f, c[0], c[1], c[2], c[3]);
        x += length + kDotGap;
    }
}

void App::turn_ideas(int page) {
    page = (page % kPages + kPages) % kPages;
    if (!Rwidget_is_valid(ideas_)) return;
    Rcarousel_set_page(ideas_, page, Raccessibility_get_reduce_motion() ? R_FALSE : R_TRUE);
    ideas_turned(page);
}

void App::ideas_turned(int page) {
    if (page < 0 || page >= kPages) return;
    if (!ideas_following_) ideas_followed_from_ = -1;   // (the person turned it: it stays)
    new_project_.page = page;
    if (Rwidget_is_valid(ideas_dots_)) Rwidget_invalidate(ideas_dots_);
    captain_selected_ = -1;
    captain_rows_ = ideas_rows_[static_cast<size_t>(page)];
    if (Rwidget_is_valid(ideas_title_)) set_label(ideas_title_, kIdeas[page].title);
    if (Rwidget_is_valid(ideas_detail_)) set_label(ideas_detail_, kIdeas[page].detail);
    show_nebula_head();
}

// On the game page (or from a game's idea) the Captain's door becomes Nebula's: the words above the
// field say what a game's studio does, and the crew that comes along shows under them.
bool App::nebula_chosen() const {
    const auto& made = new_project_;
    return made.kind == "game" || (made.picked < 0 && made.page >= 0 && made.page < kPages && std::string(kIdeas[made.page].kind) == "game");
}

void App::show_nebula_head() {
    const bool game = nebula_chosen();
    if (Rwidget_is_valid(begin_eyebrow_)) show(begin_eyebrow_, game);
    if (Rwidget_is_valid(begin_stepper_)) show(begin_stepper_, game);
    // (read again: the door may have become a game's after the words were)
    if (Rwidget_is_valid(begin_understood_) && Rwidget_is_valid(id("captain.ask"))) show_understanding(Rtext_input_get_text(id("captain.ask")));
    // (the door's button and keys say what Enter does: continue to a game's steps, or draw the plan)
    if (captain_view_ == CaptainView::Begin && captain_open()) render_project_edges(), render_captain_foot();
    if (Rwidget_is_valid(begin_crew_)) show(begin_crew_, game);
    if (Rwidget_is_valid(begin_title_)) set_label(begin_title_, game ? "Say the game in a sentence." : "Say it in a sentence.");
    if (Rwidget_is_valid(begin_detail_)) set_label(begin_detail_, game
        ? "The Captain finds its verb and its feeling, gathers a studio crew, and makes it playable before anything else. You need no experience making games."
        : "A project to build, a talk to give, a question to settle. Or take one of these and finish the sentence.");
}

// The ideas that go with the words being written come on by themselves.
// What the words turned, they turn back: once they no longer say that kind (deleted, or changed),
// the page the person was on comes back. A page the person turned themselves stays.
void App::ideas_follow(const std::string& words) {
    show_understanding(words);
    if (ideas_writing_ || !Rwidget_is_valid(ideas_)) return;
    auto& made = new_project_;
    const auto back = [&] {
        if (ideas_followed_from_ < 0) return;
        const int page = ideas_followed_from_;
        ideas_followed_from_ = -1;
        ideas_following_ = true;
        if (page != made.page) turn_ideas(page);
        ideas_following_ = false;
    };
    if (words.empty()) { made.picked = -1; made.kind.clear(); made.written.clear(); return back(); }
    if (made.picked >= 0) return;   // it began from one of them
    const auto kind = space_kind_of(words);
    for (int page = 0; page < kPages; ++page) if (kind == kIdeas[page].kind && page != made.page) {
        if (ideas_followed_from_ < 0) ideas_followed_from_ = made.page;
        ideas_following_ = true;
        turn_ideas(page);
        ideas_following_ = false;
        return;
    }
    if (kind.empty()) back();
}

// ---- Beside the chat: what the space ends in -----------------------------------------------------

bool App::space_pane() const {
    const auto& store = project_store_;
    return store.known() && store.entered && space_shown_ && (store.ends == "file" || store.ends == "moves" || store.ends == "looks");
}

void App::space_changed() {
    space_shown_ = project_store_.known() && project_store_.entered;
    space_signature_.clear();
    space_file_written_ = {};
    space_looks_size_ = 0;
    space_looks_.clear();
    space_callbacks_.clear();
    space_moves_ = SpaceMoves(workspace_.root());
    if (project_store_.ends == "moves") space_moves_.load();
    if (project_store_.ends == "looks") {
        space_looks_ = read_space_looks(workspace_.root());
        std::error_code error;
        const auto size = fs::file_size(space_looks_file(workspace_.root()), error);
        space_looks_size_ = error ? 0 : size;
    }
    nav_unfolded_ = false;
    fold_code_places();
}

void App::pump_space_pane() {
    const auto& store = project_store_;
    const bool file = store.ends == "file";
    for (const char* name : {"project.full", "project.browser", "project.annotate"}) show(id(name), file);
    show(id("project.list.scroll"), !file);
    Rwidget_set_accessible_name(id("project.pane"), file ? "What it makes" : store.ends == "moves" ? "What would move" : "What changed");
    Rwidget_set_tooltip(id("project.close"), "Close it");
    if (!file) {
        show(id("project.pane.message"), false);
        if (Rwidget_is_valid(project_web_)) { Rwidget_destroy(project_web_); project_web_ = R_INVALID_ID; project_web_address_.clear(); }
        return store.ends == "moves" ? render_space_moves() : render_space_looks();
    }
    const auto path = workspace_.root() / store.show;
    std::error_code error;
    const bool there = fs::is_regular_file(path, error);
    const bool working = lead_process_->running();
    set_label(id("project.pane.title"), store.show);
    set_label(id("project.pane.note"), !there ? "" : working ? "refreshes as the agents work" : "");
    Rwidget_set_color_role(id("project.pane.dot"), R_COLOR_PANEL, !there ? R_COLOR_WARNING : R_COLOR_SUCCESS, 1.0f);
    for (const char* name : {"project.full", "project.browser", "project.annotate"}) if ((Rwidget_is_enabled(id(name)) != 0) != there) Rwidget_set_enabled(id(name), there);
    std::string message;
    if (!Rweb_is_available()) message = "Showing it here needs a Chromium browser: Chromium, Chrome, Edge or Brave. Open it in your browser instead.";
    else if (!there) message = working ? store.show + " is on its way…" : store.show + " is not there yet.";
    else {
        const auto address = file_url(path);
        const auto written = fs::last_write_time(path, error);
        if (!Rwidget_is_valid(project_web_) || project_web_address_ != address) {
            make_project_web();
            Rweb_view_load_file(project_web_, path.c_str());
            project_web_address_ = address;
        } else if (written != space_file_written_) Rweb_view_reload(project_web_);
        space_file_written_ = written;
        if (*Rweb_view_get_error(project_web_)) message = std::string("It cannot be shown here: ") + Rweb_view_get_error(project_web_) + "\n\nOpen it in your browser instead.";
    }
    if (Rwidget_is_valid(project_web_) && !project_full_) show(project_web_, message.empty());
    set_label(id("project.pane.message"), message);
    show(id("project.pane.message"), !message.empty());
}

// ---- Moves

void App::take_moves(std::string& answer) {
    if (project_store_.ends != "moves" || current_thread_id_ != project_store_.thread) return;
    std::vector<SpaceMove> moves;
    int refused = 0;
    if (!take_space_moves(answer, workspace_.root(), moves, refused)) return;
    space_moves_.proposed = std::move(moves);
    space_refused_ = refused;
    space_signature_.clear();
    space_shown_ = true;
    try { space_moves_.save(); } catch (const std::exception& error) { set_status(std::string("The list could not be kept · ") + error.what()); }
}

Rid App::space_button(Rid parent, const std::string& text, bool primary, std::function<void()> run) {
    const auto button = Rwidget_add_child(parent, controls::button(text.c_str(), primary ? controls::Button::Primary : controls::Button::Secondary));
    Rslot_set_valign(button, R_VALIGN_CENTER);
    space_callbacks_.push_back(std::move(run));
    Rwidget_set_user_handle(button, reinterpret_cast<void*>(space_callbacks_.size()));
    Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
        if (at > 0 && at <= app.space_callbacks_.size()) app.encore_pending_.push_back(app.space_callbacks_[at - 1]);
    }, this);
    return button;
}

void App::render_space_moves() {
    auto& moves = space_moves_;
    const bool working = lead_process_->running();
    const auto chosen = static_cast<size_t>(std::count_if(moves.proposed.begin(), moves.proposed.end(), [](const auto& one) { return one.chosen; }));
    set_label(id("project.pane.title"), "What would move");
    set_label(id("project.pane.note"), moves.proposed.empty() ? "" : std::to_string(chosen) + " of " + std::to_string(moves.proposed.size()) + " chosen");
    Rwidget_set_color_role(id("project.pane.dot"), R_COLOR_PANEL, working ? R_COLOR_ACCENT : R_COLOR_SUCCESS, 1.0f);
    const auto signature = "m" + std::to_string(moves.proposed.size()) + "/" + std::to_string(chosen) + "/" + std::to_string(moves.done.size()) + (working ? "w" : "") + space_said_;
    if (signature == space_signature_) return;
    space_signature_ = signature;
    const auto list = id("project.list");
    Rwidget_clear_children(list);
    space_callbacks_.clear();
    if (!moves.proposed.empty()) {
        const auto groups = group_space_moves(moves.proposed);
        std::set<std::string> places;
        for (const auto& one : moves.proposed) if (one.sure) places.insert(fs::path(one.to).parent_path().generic_string());
        const auto head = box(list, false, 12.0f);
        Rslot_set_padding(head, 6, 4, 6, 14);
        const auto title = label(head, (places.empty() ? place_words(moves.proposed.size(), "thing", "things") + " I could not place" : place_words(moves.proposed.size(), "move", "moves") + ", " + place_words(places.size(), "place", "places")), "title display", 22.0f, true);
        Rlabel_set_font(title, display_font());
        Rslot_set_fill(title, 1.0f);
        if (chosen) {
            const auto go = space_button(head, "Move the " + std::to_string(chosen) + " chosen", true, [this] { apply_space_moves(); });
            if (working) Rwidget_set_enabled(go, R_FALSE);
        }
        for (const auto& group : groups) {
            Rwidget_set_accessible_hidden(Rwidget_add_child(list, Rwidget_create(R_WIDGET_SEPARATOR)), R_TRUE);
            const auto row = box(list, false, 12.0f);
            Rslot_set_padding(row, 6, 10, 6, 10);
            const auto check = Rwidget_add_child(row, Rwidget_create(R_WIDGET_CHECKBOX));
            Rslot_set_valign(check, R_VALIGN_CENTER);
            Rcheckbox_set_checked(check, std::all_of(group.moves.begin(), group.moves.end(), [&](size_t i) { return moves.proposed[i].chosen; }) ? R_TRUE : R_FALSE);
            Rwidget_set_accessible_name(check, (group.title + " to " + group.place).c_str());
            space_callbacks_.push_back([this, which = group.moves] {
                auto& proposed = space_moves_.proposed;
                const bool all = std::all_of(which.begin(), which.end(), [&](size_t i) { return i < proposed.size() && proposed[i].chosen; });
                for (const auto i : which) if (i < proposed.size()) proposed[i].chosen = !all;
                try { space_moves_.save(); } catch (const std::exception&) {}
            });
            Rwidget_set_user_handle(check, reinterpret_cast<void*>(space_callbacks_.size()));
            Rcheckbox_set_changed_callback(check, [](Rid sender, int, void* user) {
                auto& app = *static_cast<App*>(user);
                const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
                if (at > 0 && at <= app.space_callbacks_.size()) app.encore_pending_.push_back(app.space_callbacks_[at - 1]);
            }, this);
            const auto from = box(row, true, 1.0f);
            Rslot_set_fill(from, 1.0f);
            Rslot_set_valign(from, R_VALIGN_CENTER);
            const auto name = label(from, group.title);
            Rlabel_set_ellipsis(name, R_TRUE);
            std::string all;
            for (size_t i = 0; i < group.moves.size() && i < 24; ++i) all += (i ? "\n" : "") + moves.proposed[group.moves[i]].from;
            if (group.moves.size() > 24) all += "\n…";
            Rwidget_set_hit_testable(name, R_TRUE);
            Rwidget_set_tooltip(name, all.c_str());
            if (!group.why.empty()) Rlabel_set_wrap(label(from, group.why, "muted", 13.0f), R_TRUE);
            Rwidget_set_color_role(label(row, "→", "muted"), R_COLOR_TEXT, R_COLOR_TEXT_DISABLED, 1.0f);
            const auto to = label(row, group.place, nullptr, 0.0f, true);
            Rslot_set_fill(to, 1.0f);
            if (!group.sure) Rwidget_set_color_role(to, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        }
    } else if (moves.done.empty()) {
        Rslot_set_padding(label(list, working ? "Reading what is there. The list comes here, and nothing moves until you choose." : "Nothing to move. Ask in the chat for another order, and the list comes here.", "muted", 14.0f, true), 6, 12, 6, 12);
    }
    if (!moves.done.empty()) {
        if (!moves.proposed.empty()) Rwidget_set_accessible_hidden(Rwidget_add_child(list, Rwidget_create(R_WIDGET_SEPARATOR)), R_TRUE);
        const auto row = box(list, false, 12.0f);
        Rslot_set_padding(row, 6, 14, 6, 14);
        const auto words = box(row, true, 2.0f);
        Rslot_set_fill(words, 1.0f);
        const auto title = label(words, place_words(moves.done.size(), "thing is", "things are") + " in place.", moves.proposed.empty() ? "title display" : nullptr, moves.proposed.empty() ? 22.0f : 0.0f, true);
        if (moves.proposed.empty()) Rlabel_set_font(title, display_font());
        label(words, "Nothing was deleted, and all of it can go back.", "muted", 13.0f, true);
        const auto back = space_button(row, "Put it all back", false, [this] { undo_space_moves(); });
        if (working) Rwidget_set_enabled(back, R_FALSE);
    }
    if (!space_said_.empty()) Rslot_set_padding(label(list, space_said_, "muted", 13.0f, true), 6, 6, 6, 10);
    else if (space_refused_ && !moves.proposed.empty())
        Rslot_set_padding(label(list, place_words(static_cast<size_t>(space_refused_), "move was", "moves were") + " left out: something is already there, or the file is not.", "muted", 13.0f, true), 6, 6, 6, 10);
}

void App::apply_space_moves() {
    if (lead_process_->running()) return set_status("The agent is working · move them when it lands");
    std::string problem;
    try {
        const int went = space_moves_.apply(problem);
        write_space_listing(workspace_.root(), workspace_.root() / ".stellar" / "listing.txt");
        set_status(place_words(static_cast<size_t>(went), "move made", "moves made") + (problem.empty() ? "" : " · " + problem));
    } catch (const std::exception& error) { problem = error.what(); }
    space_said_ = problem.empty() ? "" : problem + ". What could not move is still in the list.";
    space_refused_ = 0;
    space_signature_.clear();
    files_changed({});
}

void App::undo_space_moves() {
    if (lead_process_->running()) return set_status("The agent is working · put them back when it lands");
    std::string problem;
    try {
        const int went = space_moves_.undo(problem);
        write_space_listing(workspace_.root(), workspace_.root() / ".stellar" / "listing.txt");
        set_status(place_words(static_cast<size_t>(went), "thing is", "things are") + " back where " + (went == 1 ? "it was" : "they were") + (problem.empty() ? "" : " · " + problem));
    } catch (const std::exception& error) { problem = error.what(); }
    space_said_ = problem.empty() ? "" : problem + ". It stays where it is.";
    space_signature_.clear();
    files_changed({});
}

// ---- Looks

// The first look landed: from here on a mission looks, on the days the plan says.
void App::make_look_mission() {
    auto& store = project_store_;
    if (store.ends != "looks" || !store.mission.empty()) return;
    EnduranceWorkflow mission;
    mission.name = "Look again · " + store.name;
    mission.description = cut(store.idea, 200);
    mission.default_harness = harness_key(harness_);
    mission.input_default = "Look, and say what changed.";
    mission.recurrence = {true, store.when.empty() ? "0 8 * * 1-5" : store.when, "local", "skip", "run_once"};
    EnduranceStep step;
    step.id = "look";
    step.type = "agent";
    step.agent = "orchestrator";
    step.mode = "build";   // it writes what it saw; the plan says what it leaves alone
    step.prompt = space_look_prompt(store.look);
    step.x = 60.0f;
    step.y = 70.0f;
    step.timeout_seconds = 1800;
    mission.steps = {step};
    mission.path = "look-again.yaml";
    for (int n = 2; fs::exists(endurance_store_.workflows_root() / mission.path); ++n) mission.path = "look-again-" + std::to_string(n) + ".yaml";
    try {
        endurance_store_.save_workflow(mission);
        store.mission = mission.path.generic_string();
        endurance_.update_schedule(mission);
        refresh_endurance_workflows(-1);
    } catch (const std::exception& error) { set_status(std::string("The mission that looks again could not be made · ") + error.what()); }
}

void App::look_now() {
    std::string why;
    const auto found = std::find_if(endurance_workflows_.begin(), endurance_workflows_.end(), [&](const auto& one) { return one.path.generic_string() == project_store_.mission; });
    if (found == endurance_workflows_.end()) return set_status("The mission that looks is no longer there");
    if (lead_process_->running()) return set_status("The agent is working · look when it lands");
    if (!endurance_.start(*found, found->input_default, false, why)) return set_status(why);
    set_status("Looking");
    space_signature_.clear();
}

void App::render_space_looks() {
    const auto& store = project_store_;
    const auto found = std::find_if(endurance_workflows_.begin(), endurance_workflows_.end(), [&](const auto& one) { return one.path.generic_string() == store.mission; });
    const auto* mission = found == endurance_workflows_.end() ? nullptr : &*found;
    const auto* run = endurance_.active_run();
    const bool looking = lead_process_->running() || (run && mission && run->workflow_path == store.mission && run->status == "running");
    const auto now = endurance_now();
    std::string title = "Only when you ask", next;
    if (mission && mission->recurrence.enabled) {
        title = endurance_times_words(endurance_times(mission->recurrence.expression));
        if (const auto* schedule = endurance_.schedule(mission->path)) next = "Next look " + launch_words(schedule->next_at, now, mission->recurrence.timezone) + ", while this space is open";
    } else if (!mission) title = looking ? "The first look" : "It does not look by itself";
    set_label(id("project.pane.title"), "What changed");
    set_label(id("project.pane.note"), looking ? "looking now" : "");
    Rwidget_set_color_role(id("project.pane.dot"), R_COLOR_PANEL, looking ? R_COLOR_ACCENT : R_COLOR_SUCCESS, 1.0f);
    const auto signature = "l" + std::to_string(space_looks_.size()) + title + next + (looking ? "w" : "") + (mission ? "m" : "");
    if (signature == space_signature_) return;
    space_signature_ = signature;
    const auto list = id("project.list");
    Rwidget_clear_children(list);
    space_callbacks_.clear();
    const auto head = box(list, false, 10.0f);
    Rslot_set_padding(head, 6, 4, 6, 14);
    const auto words = box(head, true, 3.0f);
    Rslot_set_fill(words, 1.0f);
    Rlabel_set_font(label(words, title, "title display", 22.0f, true), display_font());
    if (!next.empty()) label(words, next, "muted", 14.0f, true);
    if (mission) {
        space_button(head, "Change it", false, [this] {
            for (size_t i = 0; i < endurance_workflows_.size(); ++i) if (endurance_workflows_[i].path.generic_string() == project_store_.mission) select_endurance_workflow(static_cast<int>(i));
            set_active_view(id("center.tabs"), 2);
            refresh_navigation();
            if (Rwidget_get_visibility(id("endurance.schedule")) != R_VISIBLE) toggle_endurance_recurrence();
        });
        const auto go = space_button(head, "Look now", false, [this] { look_now(); });
        if (looking) Rwidget_set_enabled(go, R_FALSE);
    }
    if (space_looks_.empty()) {
        Rwidget_set_accessible_hidden(Rwidget_add_child(list, Rwidget_create(R_WIDGET_SEPARATOR)), R_TRUE);
        Rslot_set_padding(label(list, looking ? "The first look is under way. What it finds is where the next ones start from." : "It has not looked yet.", "muted", 14.0f, true), 6, 14, 6, 14);
    }
    const auto day_words = [&](std::int64_t at) {
        const auto raw = static_cast<std::time_t>(at), today = static_cast<std::time_t>(now);
        std::tm then{}, here{};
        localtime_r(&raw, &then);
        localtime_r(&today, &here);
        char text[40];
        std::strftime(text, sizeof text, "%H:%M", &then);
        std::string clock = text;
        std::tm a = then, b = here;
        for (auto* date : {&a, &b}) date->tm_hour = date->tm_min = date->tm_sec = 0;
        const auto days = (timegm(&b) - timegm(&a)) / 86400;
        if (days <= 0) return "Today, " + clock;
        if (days == 1) return "Yesterday, " + clock;
        std::strftime(text, sizeof text, days < 7 ? "%A, %H:%M" : "%d %b, %H:%M", &then);
        return std::string(text);
    };
    size_t shown = 0;
    for (auto look = space_looks_.rbegin(); look != space_looks_.rend() && shown < 60; ++look, ++shown) {
        Rwidget_set_accessible_hidden(Rwidget_add_child(list, Rwidget_create(R_WIDGET_SEPARATOR)), R_TRUE);
        const auto row = box(list, false, 14.0f);
        Rslot_set_padding(row, 6, 12, 6, 12);
        const auto dot = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(dot, 10.0f, 10.0f);
        Rborder_set_corner_radius(dot, 5, 5, 5, 5);
        Rborder_set_padding(dot, 0, 0, 0, 0);
        Rwidget_set_color_role(dot, R_COLOR_PANEL, R_COLOR_ACCENT, look->changed ? 1.0f : 0.0f);
        Rborder_set_outline_role(dot, 1.5f, look->changed ? R_COLOR_ACCENT : R_COLOR_TEXT_DISABLED, 1.0f);
        Rslot_set_valign(dot, R_VALIGN_TOP);
        Rslot_set_padding(dot, 0, 5, 0, 0);
        const auto when = label(row, look->at ? day_words(look->at) : "", "muted", 13.0f);
        Rwidget_set_size(when, 128.0f, -1.0f);
        Rslot_set_valign(when, R_VALIGN_TOP);
        Rslot_set_padding(when, 0, 1, 0, 0);
        const auto said = box(row, true, 3.0f);
        Rslot_set_fill(said, 1.0f);
        label(said, look->title, look->changed ? nullptr : "muted", 0.0f, true);
        if (!look->detail.empty()) label(said, look->detail, "muted", 13.0f, true);
    }
}

// Every two seconds: a look that found something is told, wherever the person is in Stellar.
void App::follow_looks() {
    if (project_store_.ends != "looks") return;
    const auto now = std::chrono::steady_clock::now();
    if (now < space_looks_at_) return;
    space_looks_at_ = now + std::chrono::seconds(2);
    std::error_code error;
    const auto size = fs::file_size(space_looks_file(workspace_.root()), error);
    if (error || size == space_looks_size_) return;
    space_looks_size_ = size;
    const auto before = space_looks_.size();
    space_looks_ = read_space_looks(workspace_.root());
    space_signature_.clear();
    if (before > 0 && space_looks_.size() > before && space_looks_.back().changed)
        notify_event(project_store_.name + " · " + space_looks_.back().title, space_looks_.back().detail, false, "project", "project.show");
}

// ---- What only code needs -------------------------------------------------------------------------

// A space without code keeps four places out of the way, behind one line; the one on screen never hides.
void App::fold_code_places() {
    static const char* places[] = {"nav.canvas", "nav.compare", "nav.review", "nav.worktrees"};
    // A game's studio has its own way: the places for code stay out (studio_mode_changed), Review stays.
    if (project_store_.game) {
        show(id("nav.more"), false);
        for (const char* name : places) show(id(name), std::string(name) == "nav.review");
        return;
    }
    const bool spare = project_store_.known() && !project_store_.builds();
    const auto more = id("nav.more");
    show(more, spare);
    if (spare) {
        set_label(id("nav.more.label"), nav_unfolded_ ? "Fewer" : "4 more, for code");
        Rwidget_set_accessible_name(more, nav_unfolded_ ? "Hide the places for code" : "Show the four places for code");
    }
    for (const char* name : places) show(id(name), !spare || nav_unfolded_ || Rwidget_is_focused(id(name)));
}

bool App::space_action(const std::string& name) {
    if (name == "nav.more") {
        nav_unfolded_ = !nav_unfolded_;
        fold_code_places();
    } else if (name == "project.show") {
        if (!project_store_.known()) return true;
        if (!project_store_.entered) return enter_project(true), true;
        if (project_store_.ends == "page") return run_project(), true;
        space_shown_ = true;
        close_watch();
        set_active_view(id("center.tabs"), 0);
        refresh_navigation();
        keep_chat_end();
        pump_project_pane();
    } else if (name == "project.annotate") {
        const auto path = workspace_.root() / project_store_.show;
        open_code_file(path, 0);
        if (current_code_path_.filename() != path.filename()) return true;
        if (!code_preview_) set_code_preview(true);
        refresh_navigation();
        notes_shown_page_ = noted_page();   // (annotating ends when the page it began on is another)
        set_annotating(true);
    } else return false;
    return true;
}

} // namespace stellar
