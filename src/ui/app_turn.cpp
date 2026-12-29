// Two things of an automaton's own page. Giving it skills: the row of the ones it has ends in a plus that
// opens a picker (a line to search and three shelves: this workspace, the insignia switched on, this
// machine). And a turn, whole: the sheet that opens from the "Now" strip while a turn happens and from Read
// on a heartbeat once it has ended, read from the file the loop writes as the turn goes (automata.hpp).
#include "app.hpp"

#include "automata.hpp"
#include "empty_signs.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <fstream>

namespace stellar {
namespace {

Rid words(Rid parent, const std::string& text, float size, const char* cls = nullptr, bool wrap = true) {
    const auto made = Rwidget_add_child(parent, Rlabel_create(text.c_str()));
    Rlabel_set_text_size(made, size);
    if (cls) Rwidget_set_class(made, cls);
    if (wrap) Rlabel_set_wrap(made, R_TRUE);
    return made;
}

std::string lowered(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string money(double amount) {
    char text[32];
    std::snprintf(text, sizeof(text), "$%.2f", amount);
    return text;
}

// "20s", "1m 20s": how far into the turn something happened, or how long it took.
std::string span(std::int64_t seconds) {
    seconds = std::max<std::int64_t>(0, seconds);
    return seconds < 60 ? std::to_string(seconds) + "s" : std::to_string(seconds / 60) + "m " + std::to_string(seconds % 60) + "s";
}

// A text of at most `most` bytes, cut at a whole character.
std::string cut_at(const std::string& text, size_t most) {
    if (text.size() <= most) return text;
    size_t cut = most;
    while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;
    return text.substr(0, cut) + "…";
}

// The last `count` lines of a text that are not empty.
std::string last_lines(const std::string& text, int count) {
    std::vector<std::string> lines;
    size_t from = 0;
    while (from <= text.size()) {
        const auto end = text.find('\n', from);
        auto line = text.substr(from, end == std::string::npos ? std::string::npos : end - from);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty()) lines.push_back(cut_at(line, 220));
        if (end == std::string::npos) break;
        from = end + 1;
    }
    std::string out;
    for (size_t i = lines.size() > static_cast<size_t>(count) ? lines.size() - count : 0; i < lines.size(); ++i) out += (out.empty() ? "" : "\n") + lines[i];
    return out;
}

// A dashed capsule: what is asked for and not yet given.
void paint_dashed(Rid, RPainter* painter, float width, float height, void*) {
    float c[4];
    Rtheme_get_color(R_COLOR_ACCENT, &c[0], &c[1], &c[2], &c[3]);
    const float r = height * 0.5f - 0.5f, dash = 5.0f, gap = 4.0f;
    const float straight = std::max(0.0f, width - 2.0f * r - 1.0f), arc = 3.14159265f * r, whole = 2.0f * straight + 2.0f * arc;
    const auto point = [&](float at, float& x, float& y) {
        at = std::fmod(at, whole);
        if (at < straight) { x = 0.5f + r + at; y = 0.5f; return; }
        at -= straight;
        if (at < arc) { const float a = at / r; x = 0.5f + r + straight + r * std::sin(a); y = 0.5f + r - r * std::cos(a); return; }
        at -= arc;
        if (at < straight) { x = 0.5f + r + straight - at; y = 0.5f + 2.0f * r; return; }
        at -= straight;
        const float a = at / r;
        x = 0.5f + r - r * std::sin(a); y = 0.5f + r + r * std::cos(a);
    };
    for (float at = 0.0f; at < whole; at += dash + gap) {
        // (a dash on a bend is drawn in two pieces, so it follows the bend)
        float x0, y0, x1, y1, x2, y2;
        point(at, x0, y0), point(at + dash * 0.5f, x1, y1), point(at + dash, x2, y2);
        Rdraw_line(painter, x0, y0, x1, y1, 1.2f, c[0], c[1], c[2], 0.62f);
        Rdraw_line(painter, x1, y1, x2, y2, 1.2f, c[0], c[1], c[2], 0.62f);
    }
}

const char* shelf_title(const std::string& shelf) {
    return shelf == "workspace" ? "IN THIS WORKSPACE" : shelf == "insignia" ? "INSIGNIA · COME WITH STELLAR" : "ON THIS MACHINE";
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// Skills.

// One skill as a capsule: its sign and its name. The ones it has end in a small cross that takes them away;
// one it missed is dashed, and a press gives it.
Rid App::automaton_skill_chip(Rid parent, const std::string& name, bool has) {
    const auto stack = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_OVERLAY));
    if (!has) {
        const auto dashes = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_hit_testable(dashes, R_FALSE);
        Rwidget_set_accessible_hidden(dashes, R_TRUE);
        Rcustom_set_paint_callback(dashes, paint_dashed, nullptr);
    }
    const auto chip = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_BORDER));
    Rborder_set_corner_radius(chip, 15, 15, 15, 15);
    Rborder_set_padding(chip, 7, 3, has ? 3 : 4, 3);
    if (has) {
        Rwidget_set_color_role(chip, R_COLOR_PANEL, R_COLOR_ACCENT, 0.08f);
        Rborder_set_outline_role(chip, 1, R_COLOR_ACCENT, 0.34f);
    } else {
        Rwidget_set_color_role(chip, R_COLOR_PANEL, R_COLOR_ACCENT, 0.0f);
        Rborder_set_outline(chip, 0, 0, 0, 0, 0);
    }
    const auto row = Rwidget_add_child(chip, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(row, 6);
    if (const auto icon = skill_icon(name); icon != R_INVALID_ID) {
        const auto glyph = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(glyph, 16.0f, 16.0f);
        Rwidget_set_hit_testable(glyph, R_FALSE);
        Rslot_set_valign(glyph, R_VALIGN_CENTER);
        Rimage_set_texture(glyph, icon);
    }
    const auto text = words(row, name, 13, nullptr, false);
    Rwidget_set_hit_testable(text, R_FALSE);
    Rslot_set_valign(text, R_VALIGN_CENTER);
    if (name == automaton_toggled_) Rwidget_play_transition(stack, R_TRANSITION_POP, 0.0f);
    const auto toggle = [](Rid button, void* user) {
        auto& app = *static_cast<App*>(user);
        const std::string tag = Rwidget_get_name(button);
        // (the chips are drawn again at the next tick, not from inside this one's own callback)
        app.encore_pending_.push_back([&app, skill = tag.substr(tag.find(':') + 1)] { app.give_automaton_skill(skill); });
    };
    if (has) {
        const auto away = Rwidget_add_child(row, controls::button("", controls::Button::Glyph));
        if (const auto sign = icon_texture("close"); sign != R_INVALID_ID) Rbutton_set_icon(away, sign, 9.0f);
        Rwidget_set_size(away, 22.0f, 22.0f);
        Rwidget_set_metric(away, R_METRIC_CORNER_RADIUS, 11.0f);
        Rslot_set_valign(away, R_VALIGN_CENTER);
        Rwidget_set_name(away, ("automaton.skill:" + name).c_str());
        Rwidget_set_tooltip(away, "Take this skill away");
        Rwidget_set_accessible_name(away, ("Take away the skill " + name).c_str());
        Rbutton_set_clicked_callback(away, toggle, this);
    } else {
        const int times = automaton_missed_.count(name) ? automaton_missed_[name] : 0;
        const auto note = words(row, times == 2 ? "missed twice" : "missed " + std::to_string(times) + " times", 12, "muted", false);
        Rwidget_set_hit_testable(note, R_FALSE);
        Rslot_set_valign(note, R_VALIGN_CENTER);
        Rslot_set_padding(note, 2, 0, 6, 0);
        const auto press = Rwidget_add_child(stack, controls::button("", controls::Button::Flat));
        Rwidget_set_opacity(press, 0.0f);
        Rwidget_set_metric(press, R_METRIC_CORNER_RADIUS, 15.0f);
        Rwidget_set_name(press, ("automaton.skill.missed:" + name).c_str());
        Rwidget_set_tooltip(press, "It said it would have used this skill and went on without it · press to give it");
        Rwidget_set_accessible_name(press, ("Give it the skill " + name + ", which it missed").c_str());
        Rbutton_set_clicked_callback(press, toggle, this);
    }
    return stack;
}

// A skill is given, or taken away: in the form, as its other fields. Save writes it.
void App::give_automaton_skill(const std::string& name) {
    if (name.empty()) return;
    const bool had = automaton_skills_.erase(name) > 0;
    if (!had) automaton_skills_.insert(name);
    automaton_toggled_ = name;
    automaton_skills_shown_.clear();
    if (Rwidget_is_valid(automaton_skill_popup_) && Rpopup_is_open(automaton_skill_popup_)) fill_automaton_skills();
    refresh_automaton_page();
    set_status(had ? "Took " + name + " away · Save writes it" : "Gave it " + name + " · Save writes it, and it reads it at its next heartbeat");
}

void App::open_automaton_skills() {
    if (Rwidget_is_valid(automaton_skill_popup_) && Rpopup_is_open(automaton_skill_popup_)) return Rpopup_close(automaton_skill_popup_, 0);
    automaton_shelves_ = skills_on_shelves(workspace_.root(), true);
    automaton_skill_at_ = 0;
    automaton_skill_popup_ = Rwidget_create(R_WIDGET_BORDER);
    Rborder_set_corner_radius(automaton_skill_popup_, 14, 14, 14, 14);
    Rborder_set_padding(automaton_skill_popup_, 8, 8, 8, 8);
    Rborder_set_shadow(automaton_skill_popup_, 28.0f, 0.0f, 10.0f);
    Rwidget_set_color_role(automaton_skill_popup_, R_COLOR_PANEL, R_COLOR_WINDOW, 1.0f);
    Rwidget_set_accessible_name(automaton_skill_popup_, "Give it a skill");
    Rwidget_set_size(automaton_skill_popup_, 540.0f, -1.0f);
    const auto column = Rwidget_add_child(automaton_skill_popup_, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(column, 6);
    const auto field = Rwidget_add_child(column, Rwidget_create(R_WIDGET_BORDER));
    Rwidget_set_color_role(field, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
    Rborder_set_outline_role(field, 1, R_COLOR_ACCENT, 0.7f);
    Rborder_set_corner_radius(field, 10, 10, 10, 10);
    Rborder_set_padding(field, 12, 3, 8, 3);
    const auto line = Rwidget_add_child(field, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(line, 8);
    if (const auto sign = icon_texture("search"); sign != R_INVALID_ID) {
        const auto glyph = Rwidget_add_child(line, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(glyph, 14.0f, 14.0f);
        Rimage_set_texture(glyph, sign);
        Rimage_set_tint_text(glyph, R_TRUE);
        Rwidget_set_opacity(glyph, 0.62f);
        Rwidget_set_hit_testable(glyph, R_FALSE);
        Rslot_set_valign(glyph, R_VALIGN_CENTER);
    }
    automaton_skill_find_ = Rwidget_add_child(line, Rwidget_create(R_WIDGET_TEXT_INPUT));
    Rwidget_set_class(automaton_skill_find_, "captain-ask");
    Rwidget_set_size(automaton_skill_find_, -1.0f, 34.0f);
    Rslot_set_fill(automaton_skill_find_, 1);
    Rwidget_set_name(automaton_skill_find_, "automaton.skill.find");
    Rtext_input_set_placeholder(automaton_skill_find_, "Find a skill by name or by what it does");
    Rwidget_set_accessible_name(automaton_skill_find_, "Find a skill: arrows move, Enter gives or takes away, Escape closes");
    Rtext_input_set_changed_callback(automaton_skill_find_, [](Rid, const char*, void* user) {
        auto& app = *static_cast<App*>(user);
        app.automaton_skill_at_ = 0;
        app.fill_automaton_skills();
    }, this);
    Rtext_input_set_committed_callback(automaton_skill_find_, [](Rid, const char*, void* user) {
        auto& app = *static_cast<App*>(user);
        if (app.automaton_skill_at_ < 0 || app.automaton_skill_at_ >= static_cast<int>(app.automaton_skill_rows_.size())) return;
        app.encore_pending_.push_back([&app, skill = app.automaton_skill_rows_[app.automaton_skill_at_]] { app.give_automaton_skill(skill); });
    }, this);
    Rwidget_set_event_callback(automaton_skill_find_, [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
        if (event->key == R_KEY_ESCAPE) {
            app.encore_pending_.push_back([&app] { if (Rwidget_is_valid(app.automaton_skill_popup_) && Rpopup_is_open(app.automaton_skill_popup_)) Rpopup_close(app.automaton_skill_popup_, 0); });
            return R_TRUE;
        }
        if (event->key != R_KEY_UP && event->key != R_KEY_DOWN) return R_FALSE;
        const int rows = static_cast<int>(app.automaton_skill_rows_.size());
        if (rows == 0) return R_TRUE;
        app.automaton_skill_at_ = (app.automaton_skill_at_ + (event->key == R_KEY_DOWN ? 1 : rows - 1)) % rows;
        app.encore_pending_.push_back([&app] { app.fill_automaton_skills(); });
        return R_TRUE;
    }, this);
    const auto scroll = Rwidget_add_child(column, Rwidget_create(R_WIDGET_SCROLL_BOX));
    Rwidget_set_size(scroll, -1.0f, 388.0f);
    automaton_skill_list_ = Rwidget_add_child(scroll, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(automaton_skill_list_, 1);
    Rwidget_set_accessible_name(automaton_skill_list_, "Skills, by where they are kept");
    Rwidget_add_child(column, Rwidget_create(R_WIDGET_SEPARATOR));
    automaton_skill_foot_ = words(column, "", 12, "muted", false);
    Rslot_set_padding(automaton_skill_foot_, 12, 4, 12, 4);
    fill_automaton_skills();
    // Under the row of its skills, from its left edge; over it when there is no room below.
    float x = 0, y = 0, w = 0, h = 0;
    Rwidget_get_rect(id("automaton.skills"), &x, &y, &w, &h);
    int wide = 0, tall = 0;
    Rwindow_get_size(window_, &wide, &tall);
    const float need = 500.0f;
    const float top = y + h + 8.0f + need > static_cast<float>(tall) ? std::max(8.0f, y - need - 8.0f) : y + h + 8.0f;
    Rpopup_open(window_, automaton_skill_popup_, std::max(8.0f, x - 8.0f), top, nullptr, nullptr);
    Rwidget_play_transition(automaton_skill_popup_, R_TRANSITION_POP, 0.0f);
    Rwidget_focus(automaton_skill_find_);
}

// The picker's rows: each shelf's nearest few, or everything that answers to what was typed.
void App::fill_automaton_skills() {
    if (!Rwidget_is_valid(automaton_skill_list_)) return;
    const auto list = automaton_skill_list_;
    Rwidget_clear_children(list);
    automaton_skill_rows_.clear();
    const std::string asked = lowered(Rtext_input_get_text(automaton_skill_find_) ? Rtext_input_get_text(automaton_skill_find_) : "");
    const auto missed = [&](const std::string& name) {
        const auto found = automaton_missed_.find(name);
        return found != automaton_missed_.end() && !automaton_skills_.count(name) ? found->second : 0;
    };
    // (a skill it was given and that is on no shelf any more is still listed, so it can be taken away)
    auto shelves = automaton_shelves_;
    for (const auto& name : automaton_skills_) {
        if (std::none_of(shelves.begin(), shelves.end(), [&](const ShelfSkill& one) { return one.name == name; })) shelves.push_back({name, "Not found on this machine any more", "workspace", {}, {}});
    }
    int more = 0;
    for (const char* shelf : {"workspace", "insignia", "machine"}) {
        std::vector<const ShelfSkill*> here;
        for (const auto& one : shelves) {
            if (one.shelf != shelf) continue;
            if (!asked.empty() && lowered(one.name).find(asked) == std::string::npos && lowered(one.description).find(asked) == std::string::npos) continue;
            here.push_back(&one);
        }
        // What it missed leads its shelf, then what it has, then the rest by name.
        std::stable_sort(here.begin(), here.end(), [&](const ShelfSkill* a, const ShelfSkill* b) {
            const int ma = missed(a->name), mb = missed(b->name);
            if ((ma > 0) != (mb > 0)) return ma > 0;
            const bool ha = automaton_skills_.count(a->name) > 0, hb = automaton_skills_.count(b->name) > 0;
            return ha != hb ? ha : false;
        });
        const size_t most = !asked.empty() ? 40 : std::string(shelf) == "machine" ? 6 : 12;
        if (here.size() > most) {
            more += static_cast<int>(here.size() - most);
            here.resize(most);
        }
        if (here.empty()) continue;
        const auto title = words(list, shelf_title(shelf), 11, "section", false);
        Rslot_set_padding(title, 12, 10, 12, 4);
        for (const auto* one : here) {
            const int at = static_cast<int>(automaton_skill_rows_.size());
            automaton_skill_rows_.push_back(one->name);
            const bool has = automaton_skills_.count(one->name) > 0, on = at == automaton_skill_at_;
            const int times = missed(one->name);
            const auto stack = Rwidget_add_child(list, Rwidget_create(R_WIDGET_OVERLAY));
            const auto press = Rwidget_add_child(stack, controls::row_button(on ? -1.0f : 42.0f, 10.0f, on));
            Rwidget_set_name(press, ("automaton.skill.row:" + one->name).c_str());
            Rwidget_set_accessible_name(press, ((has ? "It has: " : "Give it: ") + one->name + (one->description.empty() ? "" : ", " + one->description)).c_str());
            Rwidget_set_tooltip(press, has ? "It has this skill · press to take it away" : "Press to give it this skill");
            Rbutton_set_clicked_callback(press, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string tag = Rwidget_get_name(button);
                app.encore_pending_.push_back([&app, skill = tag.substr(tag.find(':') + 1)] {
                    for (size_t i = 0; i < app.automaton_skill_rows_.size(); ++i) if (app.automaton_skill_rows_[i] == skill) app.automaton_skill_at_ = static_cast<int>(i);
                    app.give_automaton_skill(skill);
                });
            }, this);
            const auto row = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_HBOX));
            Rwidget_set_hit_testable(row, R_FALSE);
            Rpanel_set_spacing(row, 10);
            Rslot_set_padding(row, 12, on ? 9 : 0, 12, on ? 9 : 0);
            Rslot_set_valign(row, R_VALIGN_CENTER);
            const auto glyph = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(glyph, 20.0f, 20.0f);
            Rslot_set_valign(glyph, on ? R_VALIGN_TOP : R_VALIGN_CENTER);
            if (const auto icon = skill_icon(one->name); icon != R_INVALID_ID) Rimage_set_texture(glyph, icon);
            // The row the keys are on reads in full; the others keep to one line.
            const auto text = Rwidget_add_child(row, Rwidget_create(on ? R_WIDGET_VBOX : R_WIDGET_HBOX));
            Rpanel_set_spacing(text, on ? 2 : 10);
            Rslot_set_fill(text, 1);
            Rslot_set_valign(text, R_VALIGN_CENTER);
            const auto head = on ? Rwidget_add_child(text, Rwidget_create(R_WIDGET_HBOX)) : text;
            if (on) Rpanel_set_spacing(head, 10);
            Rslot_set_valign(words(head, one->name, 13.5f, nullptr, false), R_VALIGN_CENTER);
            if (times > 0) {
                const auto mark = words(head, times == 1 ? "it missed this once" : times == 2 ? "it missed this twice" : "it missed this " + std::to_string(times) + " times", 11, nullptr, false);
                Rwidget_set_color_role(mark, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
                Rslot_set_valign(mark, R_VALIGN_CENTER);
            }
            const auto told = words(text, one->description.empty() ? "No description" : one->description, 12.5f, "muted", on);
            if (!on) {
                Rlabel_set_ellipsis(told, R_TRUE);
                Rslot_set_fill(told, 1);
                Rslot_set_valign(told, R_VALIGN_CENTER);
            }
            const auto state = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(state, 13.0f, 13.0f);
            Rslot_set_valign(state, on ? R_VALIGN_TOP : R_VALIGN_CENTER);
            if (on) Rslot_set_padding(state, 0, 4, 0, 0);
            if (const auto sign = icon_texture(has ? "check" : "plus"); sign != R_INVALID_ID) Rimage_set_texture(state, sign);
            if (has) Rimage_set_tint_role(state, R_COLOR_ACCENT, 1.0f);
            else {
                Rimage_set_tint_text(state, R_TRUE);
                Rwidget_set_opacity(state, 0.5f);
            }
        }
    }
    if (automaton_skill_rows_.empty()) {
        const auto none = words(list, asked.empty() ? "No skills here yet: none in this workspace (.stellar/skills, .claude/skills), none on this machine (~/.claude/skills), and no insignia switched on." : "No skill answers to that.", 13, "muted");
        Rslot_set_padding(none, 12, 14, 12, 14);
    }
    automaton_skill_at_ = std::clamp(automaton_skill_at_, 0, std::max(0, static_cast<int>(automaton_skill_rows_.size()) - 1));
    if (Rwidget_is_valid(automaton_skill_foot_)) {
        const size_t given = automaton_skills_.size();
        std::string foot = given == 0 ? "None given yet" : std::to_string(given) + " given · Save writes them, and it reads them from its next heartbeat";
        if (more > 0) foot += " · " + std::to_string(more) + " more as you type";
        Rlabel_set_text(automaton_skill_foot_, foot.c_str());
    }
}

// ---------------------------------------------------------------------------------------------------------
// A turn, whole.

void App::setup_turn_sheet() {
    Rcustom_set_paint_callback(id("turn.scrim"), &controls::paint_scrim, nullptr);
    Rwidget_set_event_callback(id("turn.scrim"), [](Rid, const REvent* event, void* user) -> int {
        if (event->type == R_EVENT_MOUSE_DOWN) static_cast<App*>(user)->close_turn_sheet();
        return event->type == R_EVENT_MOUSE_DOWN || event->type == R_EVENT_MOUSE_WHEEL ? R_TRUE : R_FALSE;
    }, this);
    Rwidget_set_user_handle(id("turn.heart"), nullptr);
    Rcustom_set_paint_callback(id("turn.heart"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        paint_heart_mark(widget, painter, width, height, app.scene_view(widget), Rwidget_get_user_handle(widget) != nullptr);
    }, this);
    // Reading back stops the following: the wheel, turned up, says the person looks at something.
    Rwidget_set_event_callback(id("turn.scroll"), [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type == R_EVENT_MOUSE_WHEEL && event->wheel_y > 0.0f && app.turn_follow_) {
            app.turn_follow_ = false;
            app.turn_rail_shown_.clear();
        }
        return R_FALSE;
    }, this);
}

bool App::turn_action(const std::string& name) {
    if (name == "turn.close") close_turn_sheet();
    else if (name == "turn.follow") {
        turn_follow_ = true;
        turn_rail_shown_.clear();
        Rscroll_box_scroll_to_end(id("turn.scroll"));
        refresh_turn_sheet();
    } else if (name == "turn.stop") {
        try {
            Automata(workspace_.root()).ask_stop();
            set_status("Stopping this turn");
        } catch (const std::exception& failed) {
            set_status(std::string("Could not stop it: ") + failed.what());
        }
    } else if (name == "turn.chat") {
        if (lead_process_->running() || wiki_process_->running()) {
            set_status("A chat is working · open the turn's chat when it ends");
            return true;
        }
        thread_store_.load();
        if (turn_thread_.empty() || !thread_store_.find(turn_thread_)) {
            set_status("That turn's chat is no longer kept");
            return true;
        }
        const auto thread = turn_thread_;
        close_turn_sheet();
        set_active_view(id("center.tabs"), 0);
        open_thread(thread);
    } else {
        return false;
    }
    return true;
}

void App::open_turn_sheet(const std::string& slug, const std::string& name, const std::string& log, const std::string& thread) {
    const auto folder = workspace_.root() / ".stellar" / "automata";
    turn_file_ = (log.empty() ? automaton_turn_file(folder, thread) : folder / "turns" / log).string();
    turn_slug_ = slug;
    turn_name_ = name;
    turn_thread_ = thread;
    turn_shown_.clear();
    turn_rail_shown_.clear();
    turn_unfolded_.clear();
    turn_follow_ = true;
    int width = 0, height = 0;
    Rwindow_get_size(window_, &width, &height);
    Rwidget_set_size(id("turn.sheet"), std::max(420.0f, std::min(1040.0f, static_cast<float>(width) - 80.0f)), std::max(320.0f, std::min(760.0f, static_cast<float>(height) - 110.0f)));
    const auto say = id("turn.say");
    Rwidget_clear_children(say);
    if (!slug.empty()) automaton_say_input(say, slug, name);
    Rwidget_set_visibility(say, slug.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("turn.scrim"), R_VISIBLE);
    Rwidget_set_visibility(id("turn.sheet"), R_VISIBLE);
    refresh_turn_sheet();
    Rwidget_focus(id("turn.close"));
}

bool App::close_turn_sheet() {
    if (Rwidget_get_visibility(id("turn.scrim")) != R_VISIBLE) return false;
    Rwidget_set_visibility(id("turn.scrim"), R_COLLAPSED);
    Rwidget_set_visibility(id("turn.sheet"), R_COLLAPSED);
    Rwidget_clear_children(id("turn.stream"));
    Rwidget_clear_children(id("turn.rail"));
    Rwidget_clear_children(id("turn.say"));
    turn_file_.clear();
    return true;
}

// The sheet as the file now is. It is drawn again only when something was added to the file, or when what it
// thinks now moved on; the time in its head is its own, and moves by itself.
void App::refresh_turn_sheet() {
    if (turn_file_.empty() || Rwidget_get_visibility(id("turn.sheet")) != R_VISIBLE) return;
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    const std::filesystem::path file(turn_file_);
    const auto lines = automaton_turn(file);
    // Whether it is the turn under way: what the loop last wrote of it names this file.
    nlohmann::json live = nullptr;
    try {
        live = nlohmann::json::parse(read_file(file.parent_path().parent_path() / "now.json"));
        if (!live.is_object() || live.value("log", "") != file.filename().string()) live = nullptr;
    } catch (const std::exception&) {
        live = nullptr;
    }
    const bool ended = !lines.empty() && lines.back().type == "end";
    const bool alive = !live.is_null() && !ended;
    std::int64_t since = lines.empty() ? now : lines.front().at, until = alive ? now : lines.empty() ? now : lines.back().at;
    std::string kind, title;
    int steps = 0;
    double cost = alive ? live.value("cost_usd", 0.0) : 0.0;
    std::vector<std::string> files;
    std::map<std::string, const AutomatonTurnLine*> outs;
    for (const auto& line : lines) {
        if (line.type == "start") kind = line.kind, title = line.text.empty() ? line.line : line.text;
        else if (line.type == "step") {
            ++steps;
            if (!line.file.empty() && std::find(files.begin(), files.end(), line.file) == files.end()) files.push_back(line.file);
        } else if (line.type == "out" && !line.id.empty()) outs[line.id] = &line;
        else if (line.type == "end") cost = std::max(cost, line.cost);
    }

    // Its head: whose turn, of what kind, and how long.
    const char* what = kind == "beat" ? "HEARTBEAT" : kind == "talk" ? "ANSWERING YOU" : kind == "mend" ? "BRINGING IT UP TO DATE" : kind == "answer" ? "ANSWERING A REVIEW"
        : kind == "check" ? "STELLAR CHECKS IT" : kind == "read" ? "A SECOND READER" : kind == "judge" ? "THE CAPTAIN READS IT" : kind == "learn" ? "GOING OVER WHAT IT LEARNED"
        : kind == "birth" ? "A BIRTH" : "A STEP";
    std::string upper = turn_name_;
    std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    const auto set = [&](const char* name, const std::string& text) {
        if (const char* shown = Rlabel_get_text(id(name)); !shown || text != shown) Rlabel_set_text(id(name), text.c_str());
    };
    set("turn.kind", (upper.empty() ? "" : upper + " · ") + (alive ? "NOW · " : "") + what);
    Rwidget_set_color_role(id("turn.kind"), R_COLOR_TEXT, alive ? R_COLOR_ACCENT : R_COLOR_TEXT_PLACEHOLDER, 1.0f);
    set("turn.title", lines.empty() ? "Nothing was kept of this turn" : title.empty() ? "A turn of its own" : title);
    set("turn.meta", lines.empty() ? "" : span(until - since) + " · " + std::to_string(steps) + (steps == 1 ? " step" : " steps"));
    if (const auto heart = id("turn.heart"); (Rwidget_get_user_handle(heart) != nullptr) != alive) {
        Rwidget_set_user_handle(heart, alive ? this : nullptr);
        Rwidget_invalidate(heart);
    }
    Rwidget_set_visibility(id("turn.stop"), alive ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("turn.chat"), turn_thread_.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("turn.follow"), alive && !turn_follow_ ? R_VISIBLE : R_COLLAPSED);

    // Beside it: what it spent, how far it went, the files it changed.
    {
        const double cap = alive ? live.value("cap_usd", 0.0) : 0.0;
        std::string shown = money(cost) + "|" + std::to_string(cap) + "|" + std::to_string(steps) + "|" + (alive ? "a" : ended ? "e" : "?");
        for (const auto& one : files) shown += "|" + one;
        if (shown != turn_rail_shown_) {
            turn_rail_shown_ = shown;
            const auto rail = id("turn.rail");
            Rwidget_clear_children(rail);
            words(rail, alive ? "SPENT ON THIS TURN" : "WHAT IT COST", 11, "section", false);
            const auto spent = Rwidget_add_child(rail, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(spent, 6);
            const auto amount = words(spent, cost > 0.0 ? money(cost) : alive ? "$0.00" : "Nothing", 20, nullptr, false);
            Rlabel_set_font(amount, Rfont_get_monospace());
            if (cap > 0.0) Rslot_set_valign(words(spent, "of " + money(cap) + " at most", 12, "muted", false), R_VALIGN_BOTTOM);
            if (cap > 0.0) {
                // (how much of the most one such turn may: the stamina cell, small)
                const auto bar = Rwidget_add_child(rail, Rwidget_create(R_WIDGET_CUSTOM));
                Rwidget_set_size(bar, -1.0f, 12.0f);
                Rwidget_set_hit_testable(bar, R_FALSE);
                Rwidget_set_accessible_name(bar, (std::to_string(static_cast<int>(std::min(1.0, cost / cap) * 100.0)) + " percent of the most this turn may spend").c_str());
                Rwidget_set_user_handle(bar, reinterpret_cast<void*>(static_cast<std::intptr_t>(std::min(1.0, cost / cap) * 1000.0)));
                Rcustom_set_paint_callback(bar, [](Rid widget, RPainter* painter, float width, float height, void*) {
                    const float part = static_cast<float>(reinterpret_cast<std::intptr_t>(Rwidget_get_user_handle(widget))) / 1000.0f;
                    float track[4], accent[4];
                    Rtheme_get_color(R_COLOR_INPUT, &track[0], &track[1], &track[2], &track[3]);
                    Rtheme_get_color(R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
                    Rdraw_rect(painter, 0, 0, width, height, height * 0.5f, track[0], track[1], track[2], 1.0f);
                    Rdraw_rect_outline(painter, 0.5f, 0.5f, width - 1.0f, height - 1.0f, height * 0.5f, 1.0f, accent[0], accent[1], accent[2], 0.28f);
                    const float fill = std::max(height - 4.0f, (width - 4.0f) * part);
                    if (part > 0.0f) Rdraw_rect(painter, 2.0f, 2.0f, fill, height - 4.0f, (height - 4.0f) * 0.5f, accent[0], accent[1], accent[2], 1.0f);
                }, nullptr);
            }
            Rslot_set_padding(words(rail, "FILES IT CHANGED", 11, "section", false), 0, 12, 0, 0);
            if (files.empty()) words(rail, alive ? "None yet." : "None.", 12.5f, "muted", false);
            for (const auto& one : files) {
                const auto name = words(rail, one, 12, nullptr, false);
                Rlabel_set_font(name, Rfont_get_monospace());
                Rlabel_set_ellipsis(name, R_TRUE);
                Rwidget_set_tooltip(name, one.c_str());
            }
            if (!alive && !lines.empty()) {
                Rslot_set_padding(words(rail, "HOW IT ENDED", 11, "section", false), 0, 12, 0, 0);
                words(rail, ended ? "By itself, after " + span(until - since) + "." : "Nothing says how: Stellar was closed, or the turn was cut, before its end was written.", 12.5f, "muted");
            }
        }
    }

    // What it did, in order.
    const std::string thought = alive ? live.value("thought", "") : "", saying = alive ? live.value("saying", "") : "";
    std::error_code error;
    std::string shown = std::to_string(std::filesystem::file_size(file, error)) + "|" + (alive ? "a" : "e") + "|" + thought + "|" + saying;
    for (const auto& one : turn_unfolded_) shown += "|" + one;
    if (shown == turn_shown_) return;
    const bool first = turn_shown_.empty();
    turn_shown_ = shown;
    const auto stream = id("turn.stream"), scroll = id("turn.scroll");
    float keep_x = 0, keep_y = 0;
    Rscroll_box_get_offset(scroll, &keep_x, &keep_y);
    Rwidget_clear_children(stream);
    if (lines.empty()) {
        words(stream, "This turn was made before Stellar kept each turn as it happened, or its file is gone: only the newest hundred and twenty are kept. Its chat may still be there.", 13.5f, "muted");
        return;
    }
    // One line of the turn: when, its sign, and its body, which the caller fills.
    const auto entry = [&](std::int64_t at, const char* sign, bool lit) {
        const auto row = Rwidget_add_child(stream, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 12);
        const auto when = words(row, span(at - since), 11, "muted", false);
        Rlabel_set_font(when, Rfont_get_monospace());
        Rlabel_set_text_align(when, R_TEXT_ALIGN_RIGHT);
        Rwidget_set_min_size(when, 46, 0);
        Rslot_set_padding(when, 0, 5, 0, 0);
        const auto tile = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(tile, 24.0f, 24.0f);
        Rborder_set_corner_radius(tile, 7, 7, 7, 7);
        Rborder_set_outline(tile, 0, 0, 0, 0, 0);
        Rborder_set_padding(tile, 0, 0, 0, 0);
        Rwidget_set_color_role(tile, R_COLOR_PANEL, lit ? R_COLOR_ACCENT : R_COLOR_TEXT, lit ? 0.16f : 0.06f);
        Rslot_set_valign(tile, R_VALIGN_TOP);
        if (const auto texture = icon_texture(sign); texture != R_INVALID_ID) {
            const auto glyph = Rwidget_add_child(tile, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(glyph, 13.0f, 13.0f);
            Rimage_set_texture(glyph, texture);
            if (lit) Rimage_set_tint_role(glyph, R_COLOR_ACCENT, 1.0f);
            else {
                Rimage_set_tint_text(glyph, R_TRUE);
                Rwidget_set_opacity(glyph, 0.7f);
            }
            Rwidget_set_hit_testable(glyph, R_FALSE);
            Rslot_set_halign(glyph, R_HALIGN_CENTER);
            Rslot_set_valign(glyph, R_VALIGN_CENTER);
        }
        const auto body = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(body, 5);
        Rslot_set_fill(body, 1);
        return body;
    };
    // A block in the fixed face: a command's output, as it came.
    const auto block = [&](Rid body, const std::string& text, bool danger) {
        const auto frame = Rwidget_add_child(body, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_color_role(frame, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
        Rborder_set_outline_role(frame, 1, danger ? R_COLOR_DANGER : R_COLOR_BORDER, danger ? 0.5f : 0.6f);
        Rborder_set_corner_radius(frame, 8, 8, 8, 8);
        Rborder_set_padding(frame, 12, 8, 12, 8);
        const auto out = words(frame, text, 12, "muted");
        Rlabel_set_font(out, Rfont_get_monospace());
        Rlabel_set_selectable(out, R_TRUE);
        return frame;
    };
    const auto sign_of = [](const std::string& sign) {
        return sign == "run" ? "terminal" : sign == "read" ? "read" : sign == "edit" ? "pencil" : sign == "find" ? "search"
             : sign == "web" ? "open-out" : sign == "list" ? "check" : sign == "help" ? "delegate" : "tool";
    };
    const AutomatonTurnLine* last_step = nullptr;
    for (const auto& line : lines) if (line.type == "step") last_step = &line;
    for (const auto& line : lines) {
        if (line.type == "think" || line.type == "say") {
            const auto body = entry(line.at, line.type == "think" ? "quote" : "nav-chat", false);
            const auto text = words(body, cut_at(line.text, 2400), 13.5f, line.type == "think" ? "muted" : nullptr);
            Rlabel_set_selectable(text, R_TRUE);
            Rwidget_set_accessible_name(text, ((line.type == "think" ? "It thought: " : "It said: ") + cut_at(line.text, 600)).c_str());
        } else if (line.type == "step") {
            const auto out = outs.find(line.id);
            const bool done = !line.id.empty() && out != outs.end();
            const bool running = alive && !done && &line == last_step;
            const bool failed = done && out->second->error;
            const auto body = entry(line.at, sign_of(line.sign), running);
            const auto head = Rwidget_add_child(body, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(head, 8);
            const auto said = words(head, line.line, 13.5f, nullptr);
            Rslot_set_fill(said, 1);
            if (running) Rwidget_set_color_role(words(head, "· " + span(now - line.at) + " so far", 12, nullptr, false), R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
            if (failed) Rwidget_set_color_role(words(head, "did not work", 12, nullptr, false), R_COLOR_TEXT, R_COLOR_DANGER, 1.0f);
            // The thing itself, small, when the words are not already it.
            if (!line.detail.empty() && line.line.find(cut_at(line.detail, 60).substr(0, 40)) == std::string::npos) {
                const auto detail = words(body, cut_at(line.detail, 700), 12, "muted");
                Rlabel_set_font(detail, Rfont_get_monospace());
                Rlabel_set_selectable(detail, R_TRUE);
            }
            if (!done || out->second->text.empty() || line.sign == "read" || line.sign == "edit" || line.sign == "list") continue;
            // What came of it: its last line once it is done, five of them for the newest, all of it when unfolded.
            const bool open = turn_unfolded_.count(line.id) > 0, newest = &line == last_step;
            const auto frame = block(body, open ? cut_at(out->second->text, 6000) : last_lines(out->second->text, failed || newest ? 5 : 1), failed);
            const auto whole = last_lines(out->second->text, 1000);
            if (std::count(whole.begin(), whole.end(), '\n') >= (failed || newest ? 5 : 1)) {
                const auto more = Rwidget_add_child(body, controls::button(open ? "Fold" : "All of it", controls::Button::Inline));
                Rslot_set_halign(more, R_HALIGN_LEFT);
                Rwidget_set_name(more, ("turn.out:" + line.id).c_str());
                Rwidget_set_tooltip(more, open ? "Back to its last lines" : "Everything this step gave back");
                Rbutton_set_clicked_callback(more, [](Rid button, void* user) {
                    auto& app = *static_cast<App*>(user);
                    const std::string tag = Rwidget_get_name(button);
                    app.encore_pending_.push_back([&app, step = tag.substr(tag.find(':') + 1)] {
                        if (!app.turn_unfolded_.erase(step)) app.turn_unfolded_.insert(step);
                        app.turn_follow_ = false;
                        app.refresh_turn_sheet();
                    });
                }, this);
            }
            (void)frame;
        } else if (line.type == "end") {
            const auto body = entry(line.at, "check", false);
            words(body, "The turn ended" + (line.cost > 0.0 ? " · " + money(line.cost) : std::string()), 13.5f, "muted");
        }
    }
    // What it thinks or says right now, as it comes: the end of it.
    if (alive && (!thought.empty() || !saying.empty())) {
        const auto body = entry(now, thought.empty() ? "nav-chat" : "quote", true);
        const auto text = words(body, (thought.empty() ? saying : thought) + " …", 13.5f, thought.empty() ? nullptr : "muted");
        Rwidget_set_accessible_name(text, ((thought.empty() ? "It is saying: " : "It is thinking: ") + (thought.empty() ? saying : thought)).c_str());
    } else if (alive && steps == 0) {
        words(entry(now, "live", true), live.value("line", "Starting"), 13.5f);
    }
    if (alive && turn_follow_) Rscroll_box_scroll_to_end(scroll);
    else if (!first) {
        Rscroll_box_set_offset(scroll, keep_x, keep_y);
        Rscroll_box_skip_motion(scroll);
    } else {
        Rscroll_box_set_offset(scroll, 0.0f, 0.0f);
    }
}

} // namespace stellar
