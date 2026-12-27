// The agent as a crew card: its sign, its name in the display face, what it does, then its tools,
// skills and instructions. Built from the definition in the editor (unsaved text included), so the
// file stays the one source of truth; a click on any part opens Source with the caret on its line.
#include "app.hpp"
#include "controls.hpp"
#include "../core/agent_maker.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace stellar {
namespace {

std::string trim(const std::string& value) {
    const auto start = value.find_first_not_of(" \t\r");
    if (start == std::string::npos) return {};
    const auto end = value.find_last_not_of(" \t\r");
    auto out = value.substr(start, end - start + 1);
    if (out.size() >= 2 && (out.front() == '"' || out.front() == '\'') && out.back() == out.front()) out = out.substr(1, out.size() - 2);
    return out;
}

struct Field {
    std::string value;
    std::vector<std::string> items;  // a list, inline ("a, b") or as "- a" lines
    int line = -1;
};

struct Definition {
    std::vector<std::pair<std::string, Field>> fields;
    std::string body;
    int body_line = 0;
    bool valid = false;

    const Field* find(const std::string& key) const {
        for (const auto& [name, field] : fields) if (name == key) return &field;
        return nullptr;
    }
};

Definition parse(const std::string& text) {
    Definition out;
    std::vector<std::string> lines;
    std::istringstream stream(text);
    for (std::string line; std::getline(stream, line);) lines.push_back(line);
    if (lines.empty() || trim(lines[0]) != "---") {
        out.body = text;
        return out;
    }
    size_t i = 1;
    for (; i < lines.size(); ++i) {
        const auto& line = lines[i];
        if (trim(line) == "---") { out.valid = true; break; }
        const auto stripped = trim(line);
        if (stripped.rfind("- ", 0) == 0 && !out.fields.empty()) {
            out.fields.back().second.items.push_back(trim(stripped.substr(2)));
            continue;
        }
        const auto colon = line.find(':');
        if (colon == std::string::npos || std::isspace(static_cast<unsigned char>(line[0]))) continue;
        Field field;
        field.value = trim(line.substr(colon + 1));
        field.line = static_cast<int>(i);
        if (field.value.size() >= 2 && field.value.front() == '[' && field.value.back() == ']') field.value = field.value.substr(1, field.value.size() - 2);
        if (field.value.find(',') != std::string::npos) {
            std::istringstream parts(field.value);
            for (std::string part; std::getline(parts, part, ',');) if (!trim(part).empty()) field.items.push_back(trim(part));
        }
        out.fields.push_back({trim(line.substr(0, colon)), field});
    }
    if (!out.valid) {
        out.body = text;
        return out;
    }
    out.body_line = static_cast<int>(i + 1);
    for (size_t k = i + 1; k < lines.size(); ++k) out.body += lines[k] + "\n";
    out.body = trim(out.body);
    return out;
}

// A part of the card that opens Source at its line when clicked.
void jump_to(Rid widget, int line, App* app) {
    Rwidget_set_user_handle(widget, reinterpret_cast<void*>(static_cast<intptr_t>(line + 1)));
    Rwidget_set_tooltip(widget, "Edit in Source");
    Rwidget_set_tooltip_beside(widget, R_TRUE);
    Rwidget_set_event_callback(widget, [](Rid target, const REvent* event, void* user) -> int {
        if (event->type != R_EVENT_MOUSE_DOWN) return R_FALSE;
        static_cast<App*>(user)->edit_agent_at(static_cast<int>(reinterpret_cast<intptr_t>(Rwidget_get_user_handle(target))) - 1);
        return R_TRUE;
    }, app);
}

} // namespace

void App::set_agent_card(bool card) {
    agent_card_ = card;
    refresh_agent_card(true);
    if (!card) Rwidget_focus(id("agent.editor"));
}

void App::edit_agent_at(int line) {
    // A part of a draft is edited in the draft: it goes to the Markdown first.
    if (std::string shown; agent_maker_shows(shown) == 1 && !maker_draft_.empty()) return agent_maker_take(true);
    set_agent_card(false);
    if (line >= 0) Rtext_editor_set_cursor(id("agent.editor"), line, 0);
}

// The signs open under the card's head, and close with a choice, Escape or the sign itself.
void App::open_agent_icons(bool open) {
    agent_icons_open_ = open;
    refresh_agent_card(true);
    if (Rwidget_is_valid(agent_sign_button_)) Rwidget_focus(agent_sign_button_);
}

// Written in the definition as `icon:`, like everything else of the agent; "" goes back to its kind's.
void App::pick_agent_icon(const std::string& icon) {
    if (current_agent_ < 0 || current_agent_ >= static_cast<int>(agents_.size())) return;
    const std::string text = Rtext_editor_get_text(id("agent.editor"));
    const auto made = with_agent_icon(text, icon);
    agent_icons_open_ = false;
    if (made != text) {
        Rtext_editor_set_text(id("agent.editor"), made.c_str());
        current_agent_modified_ = true;
        if (save_agent(true)) set_status(icon.empty() ? "It wears the icon of its kind again" : "Its icon is saved in " + agents_[static_cast<size_t>(current_agent_)].path.filename().string());
    }
    refresh_agent_card(true);
    if (Rwidget_is_valid(agent_sign_button_)) Rwidget_focus(agent_sign_button_);
}

void App::refresh_agent_card(bool force) {
    const bool open = current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size());
    const std::string on_file = open ? Rtext_editor_get_text(id("agent.editor")) : "";
    // The Captain's draft stands where the file's text would, until it is kept or dropped.
    std::string text = on_file;
    const int draft = open ? agent_maker_shows(text) : 0;
    const auto definition = parse(text);
    // A new agent with no words asks what it is for, in place of an empty card.
    const bool asking = open && agent_card_ && !draft && agent_blank(on_file) && agent_maker_asks();
    // A file the card cannot read stays in Source, where the problem can be fixed.
    const bool card = !asking && (draft == 2 || ((agent_card_ || draft) && open && definition.valid));
    Rwidget_set_visibility(id("agent.mode"), open ? R_VISIBLE : R_COLLAPSED);
    controls::set_segment(id("agent.mode.card"), card || asking);
    controls::set_segment(id("agent.mode.source"), !card && !asking);
    Rwidget_set_enabled(id("agent.mode.card"), open && definition.valid);
    Rwidget_set_tooltip(id("agent.mode.card"), open && !definition.valid
        ? "The card needs the definition's attributes between two --- lines" : "Card: the agent as its crew sees it");
    Rwidget_set_visibility(id("agent.editor"), card || asking ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("agent.card.scroll"), card ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("agent.build"), asking ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("agent.captain.toggle"), open && !asking ? R_VISIBLE : R_COLLAPSED);
    // The card lists the skills itself; the line beside the switch is for Source.
    Rwidget_set_opacity(id("agent.skills"), card || asking ? 0.0f : 1.0f);
    const std::string key = std::to_string(draft) + (maker_draft_.empty() ? "~" : "=") + std::to_string(maker_talk_.size()) + (maker_running_ ? "r" : "s") + text;
    if (!card || (!force && key == agent_card_text_)) return;
    agent_card_text_ = key;

    const auto root = id("agent.card");
    Rwidget_clear_children(root);
    maker_card_calls_.clear();
    if (draft == 2) return render_agent_changes(root);
    if (draft == 1) render_agent_draft_bar(root, !maker_draft_.empty());
    else if (maker_fresh_ && !maker_talk_.empty() && agent_blank(on_file)) render_agent_draft_bar(root, false);
    const auto& agent = agents_[current_agent_];
    const auto value = [&](const char* key) { const auto* field = definition.find(key); return field ? field->value : std::string(); };
    const auto line_of = [&](const char* key) { const auto* field = definition.find(key); return field ? field->line : -1; };
    const auto section = [&](const char* title) {
        const auto label = Rwidget_add_child(root, Rlabel_create(title));
        Rwidget_set_class(label, "section");
        Rslot_set_padding(label, 0, 28, 0, 10);
        return label;
    };
    const auto chip = [&](Rid parent, const std::string& text, Rid icon, int line) {
        const auto border = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_class(border, "chip");
        Rborder_set_padding(border, icon != R_INVALID_ID ? 6 : 10, 4, 10, 4);
        Rborder_set_corner_radius(border, 8, 8, 8, 8);
        Rborder_set_outline_role(border, 1, R_COLOR_BORDER, 1.0f);
        const auto row = Rwidget_add_child(border, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 6);
        Rwidget_set_hit_testable(row, R_FALSE);
        if (icon != R_INVALID_ID) {
            const auto glyph = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(glyph, 16.0f, 16.0f);
            Rslot_set_valign(glyph, R_VALIGN_CENTER);
            Rimage_set_texture(glyph, icon);
        }
        const auto label = Rwidget_add_child(row, Rlabel_create(text.c_str()));
        Rlabel_set_text_size(label, 13);
        Rslot_set_valign(label, R_VALIGN_CENTER);
        jump_to(border, line, this);
        return border;
    };

    // Who: the sign, the name in the display face, then what it does.
    const auto head = Rwidget_add_child(root, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(head, 18);
    const auto orchestrator = value("orchestrator") == "true";
    const auto category = value("category");
    AgentDefinition shown;
    shown.orchestrator = orchestrator;
    shown.category = category;
    for (const auto& known : agent_icons()) if (value("icon") == known.name) shown.icon = known.name;
    // The sign is a button: pressed, it shows the others.
    const auto glyph_on = [&](Rid parent, Rid texture, float size, bool accent) {
        const auto glyph = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(glyph, size, size);
        Rslot_set_halign(glyph, R_HALIGN_CENTER);
        Rslot_set_valign(glyph, R_VALIGN_CENTER);
        Rwidget_set_hit_testable(glyph, R_FALSE);
        if (Rtexture_is_valid(texture)) Rimage_set_texture(glyph, texture);
        if (accent) Rwidget_set_color_role(glyph, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
        Rimage_set_tint_text(glyph, R_TRUE);
        return glyph;
    };
    // A sign of the library, drawn: it makes its move while its button is pointed at. One the library does not
    // have stays its picture.
    const auto sign_on = [&](Rid button, const std::string& name, float size, bool accent, const std::string& key) {
        if (!moving_icon_known(name)) return glyph_on(button, icon_texture(name), size, accent);
        const auto drawn = Rwidget_add_child(button, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(drawn, size, size);
        Rslot_set_halign(drawn, R_HALIGN_CENTER);
        Rslot_set_valign(drawn, R_VALIGN_CENTER);
        bind_moving_icon(drawn, button, key, name.c_str());
        moving_icons_[key].accent = accent;
        return drawn;
    };
    const auto escape = [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type != R_EVENT_KEY_DOWN || event->key != R_KEY_ESCAPE || !app.agent_icons_open_) return R_FALSE;
        app.encore_pending_.push_back([&app] { app.open_agent_icons(false); });
        return R_TRUE;
    };
    const auto sign_frame = Rwidget_add_child(head, Rwidget_create(R_WIDGET_OVERLAY));
    Rwidget_set_size(sign_frame, 68.0f, 68.0f);
    Rslot_set_valign(sign_frame, R_VALIGN_CENTER);
    const auto sign_box = Rwidget_add_child(sign_frame, Rwidget_create(R_WIDGET_BUTTON));
    agent_sign_button_ = sign_box;
    Rwidget_set_size(sign_box, 64.0f, 64.0f);
    Rslot_set_halign(sign_box, R_HALIGN_LEFT);
    Rslot_set_valign(sign_box, R_VALIGN_TOP);
    Rwidget_set_metric(sign_box, R_METRIC_CORNER_RADIUS, 16.0f);
    Rwidget_set_color_role(sign_box, R_COLOR_CONTROL, R_COLOR_ACCENT, 0.12f);
    Rwidget_set_color_role(sign_box, R_COLOR_CONTROL_HOVERED, R_COLOR_ACCENT, 0.22f);
    Rwidget_set_color_role(sign_box, R_COLOR_CONTROL_PRESSED, R_COLOR_ACCENT, 0.28f);
    Rwidget_set_color_role(sign_box, R_COLOR_CONTROL_BORDER, R_COLOR_ACCENT, agent_icons_open_ ? 0.8f : 0.35f);
    Rwidget_set_tooltip(sign_box, agent_icons_open_ ? "Close the icons (Esc)" : "Choose its icon");
    Rwidget_set_accessible_name(sign_box, "Choose its icon");
    Rwidget_set_event_callback(sign_box, escape, this);
    Rbutton_set_clicked_callback(sign_box, [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        app.encore_pending_.push_back([&app] { app.open_agent_icons(!app.agent_icons_open_); });
    }, this);
    sign_on(sign_box, agent_sign_name(shown), 30.0f, true, "agent.sign");
    // A small pencil on its corner says it can be changed.
    const auto badge = Rwidget_add_child(sign_frame, Rwidget_create(R_WIDGET_BORDER));
    Rwidget_set_size(badge, 24.0f, 24.0f);
    Rborder_set_padding(badge, 0, 0, 0, 0);
    Rborder_set_corner_radius(badge, 12, 12, 12, 12);
    Rwidget_set_color_role(badge, R_COLOR_PANEL, R_COLOR_ACCENT, 1.0f);
    Rwidget_set_hit_testable(badge, R_FALSE);
    Rwidget_set_accessible_hidden(badge, R_TRUE);
    Rslot_set_halign(badge, R_HALIGN_RIGHT);
    Rslot_set_valign(badge, R_VALIGN_BOTTOM);
    Rwidget_set_color_role(glyph_on(badge, icon_texture("edit"), 12.0f, false), R_COLOR_TEXT, R_COLOR_ACCENT_TEXT, 1.0f);
    const auto who = Rwidget_add_child(head, Rwidget_create(R_WIDGET_VBOX));
    Rslot_set_fill(who, 1.0f);
    Rpanel_set_spacing(who, 6);
    // The header above already names the agent in the display face: the card leads with what it does.
    const auto description = value("description");
    const auto about = Rwidget_add_child(who, Rlabel_create(description.empty() ? "No description yet · say what this agent is for, so the lead knows when to hand it work" : description.c_str()));
    Rlabel_set_text_size(about, 20);
    Rlabel_set_wrap(about, R_TRUE);
    if (description.empty()) Rwidget_set_class(about, "muted");
    jump_to(about, line_of(description.empty() ? "name" : "description"), this);
    // Facts, quietly: its kind, whether it leads, its model.
    std::string facts = !category.empty() ? category : orchestrator ? std::string() : std::string("No category");
    if (orchestrator) facts += facts.empty() ? "Leads a team" : " · leads a team";
    if (const auto model = value("model"); !model.empty()) facts += " · " + model;
    const auto facts_label = Rwidget_add_child(who, Rlabel_create(facts.c_str()));
    Rwidget_set_class(facts_label, "muted");
    Rlabel_set_text_size(facts_label, 13);
    jump_to(facts_label, line_of(category.empty() ? "name" : "category"), this);
    (void)agent;

    if (agent_icons_open_) {
        const auto tray = Rwidget_add_child(root, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_class(tray, "activity");
        Rborder_set_padding(tray, 12, 12, 12, 8);
        Rborder_set_corner_radius(tray, 14, 14, 14, 14);
        Rborder_set_outline_role(tray, 1, R_COLOR_BORDER, 1.0f);
        Rslot_set_padding(tray, 0, 16, 0, 0);
        Rslot_set_halign(tray, R_HALIGN_LEFT);
        Rwidget_set_accessible_name(tray, "Icons");
        const auto rows = Rwidget_add_child(tray, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(rows, 8);
        const auto grid = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_UNIFORM_GRID));
        Runiform_grid_set_columns(grid, 8);
        Rpanel_set_spacing(grid, 4);
        for (size_t i = 0; i < agent_icons().size(); ++i) {
            const auto& one = agent_icons()[i];
            const bool chosen = shown.icon == one.name;
            const auto tile = Rwidget_add_child(grid, controls::button("", controls::Button::Flat));
            controls::set_segment(tile, chosen);
            Rwidget_set_size(tile, 44.0f, 44.0f);
            Rwidget_set_metric(tile, R_METRIC_CORNER_RADIUS, 10.0f);
            Rwidget_set_tooltip(tile, one.words);
            Rwidget_set_accessible_name(tile, one.words);
            Rwidget_set_user_handle(tile, reinterpret_cast<void*>(i));
            Rwidget_set_event_callback(tile, escape, this);
            Rbutton_set_clicked_callback(tile, [](Rid sender, void* user) {
                auto& app = *static_cast<App*>(user);
                const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
                app.encore_pending_.push_back([&app, at] { app.pick_agent_icon(agent_icons()[at].name); });
            }, this);
            sign_on(tile, one.name, 22.0f, chosen, "agent.icon:" + std::to_string(i));
        }
        if (!shown.icon.empty()) {
            const auto back = Rwidget_add_child(rows, controls::button(category.empty() && !orchestrator ? "Back to the plain one" : "Back to the one of its kind", controls::Button::Flat));
            Rslot_set_halign(back, R_HALIGN_LEFT);
            Rwidget_set_event_callback(back, escape, this);
            Rbutton_set_clicked_callback(back, [](Rid, void* user) {
                auto& app = *static_cast<App*>(user);
                app.encore_pending_.push_back([&app] { app.pick_agent_icon({}); });
            }, this);
        }
    }

    // Tools.
    if (const auto* tools = definition.find("tools")) {
        section("Tools");
        const auto wrap = Rwidget_add_child(root, Rwidget_create(R_WIDGET_WRAP_BOX));
        Rpanel_set_spacing(wrap, 8);
        auto items = tools->items;
        if (items.empty() && !tools->value.empty()) items.push_back(tools->value);
        for (const auto& tool : items) chip(wrap, tool, R_INVALID_ID, tools->line);
        if (items.empty()) chip(wrap, "Every tool the harness allows", R_INVALID_ID, tools->line);
    }

    // Skills, with their brand's tile.
    {
        const auto names = attached_skills(text);
        section("Skills");
        if (names.empty()) {
            const auto none = Rwidget_add_child(root, Rlabel_create("No skills attached · Attach skills gives this agent a method to follow"));
            Rwidget_set_class(none, "muted");
            Rlabel_set_text_size(none, 13);
            Rlabel_set_wrap(none, R_TRUE);
        } else {
            const auto wrap = Rwidget_add_child(root, Rwidget_create(R_WIDGET_WRAP_BOX));
            Rpanel_set_spacing(wrap, 8);
            const int line = line_of("skills");
            for (const auto& skill : names) chip(wrap, skill, skill_icon(skill), line);
        }
    }

    // Instructions, as they read. The block itself opens Source at them: under the pointer it gets a
    // faint ground and a pencil in its corner, so it says it can be edited without a line of its own.
    section("Instructions");
    // The mark Stellar leaves in a definition it keeps itself ("<!-- stellar:automaton 1 -->") is not prose:
    // it is said as what it means, and the instructions read without it.
    std::string body_text = definition.body;
    if (const auto from = body_text.find("<!-- stellar:"); from != std::string::npos) {
        if (const auto to = body_text.find("-->", from); to != std::string::npos) {
            std::istringstream mark(body_text.substr(from + 13, to - from - 13));
            std::string what, version;
            mark >> what >> version;
            body_text.erase(from, to + 3 - from);
            while (from < body_text.size() && (body_text[from] == '\n' || body_text[from] == ' ')) body_text.erase(from, 1);
            const auto kept = Rwidget_add_child(root, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(kept, 10);
            Rslot_set_padding(kept, 0, 0, 0, 12);
            const auto tag = chip(kept, "Kept by Stellar · version " + (version.empty() ? std::string("1") : version), icon_texture("lock"), definition.body_line);
            Rwidget_set_tooltip(tag, "Stellar wrote this definition for Automata and writes it again when a newer version of the app has a newer one. What you change here lasts until then.");
            const auto why = Rwidget_add_child(kept, Rlabel_create(what == "automata" ? "The talk in which an automaton is born. Opened from Automata, not chosen for a chat."
                                                                   : what == "automaton" ? "Who an automaton's own turns run as. Not chosen for a chat."
                                                                   : "A part of Stellar, not chosen for a chat."));
            Rwidget_set_class(why, "muted");
            Rlabel_set_text_size(why, 13);
            Rslot_set_valign(why, R_VALIGN_CENTER);
        }
    }
    const auto frame = Rwidget_add_child(root, Rwidget_create(R_WIDGET_OVERLAY));
    Rslot_set_padding(frame, -10, 0, -10, 0);
    const auto box = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_BORDER));
    Rborder_set_padding(box, 10, 8, 34, 8);
    Rborder_set_corner_radius(box, 8, 8, 8, 8);
    Rwidget_set_color_role(box, R_COLOR_PANEL, R_COLOR_CONTROL_HOVERED, 0.0f);
    const auto body = Rwidget_add_child(box, Rlabel_create(definition.body.empty() ? "No instructions yet" : body_text.c_str()));
    Rlabel_set_markdown(body, definition.body.empty() ? R_FALSE : R_TRUE);
    Rlabel_set_wrap(body, R_TRUE);
    Rlabel_set_text_size(body, 14);
    Rwidget_set_hit_testable(body, R_FALSE);
    if (definition.body.empty()) Rwidget_set_class(body, "muted");
    const auto pencil = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(pencil, 14.0f, 14.0f);
    Rimage_set_texture(pencil, icon_texture("pencil"));
    Rimage_set_tint_text(pencil, R_TRUE);
    Rwidget_set_opacity(pencil, 0.0f);
    Rwidget_set_hit_testable(pencil, R_FALSE);
    Rwidget_set_accessible_hidden(pencil, R_TRUE);
    Rslot_set_halign(pencil, R_HALIGN_RIGHT);
    Rslot_set_valign(pencil, R_VALIGN_TOP);
    Rslot_set_padding(pencil, 0, 10, 12, 0);
    jump_to(box, definition.body_line, this);
    Rwidget_set_tooltip(box, "");   // (the pencil says it; a tooltip under a long block sat apart from its words)
    Rwidget_set_accessible_name(box, "Instructions · edit in Source");
    Rwidget_set_event_callback(box, [](Rid target, const REvent* event, void* user) -> int {
        const auto pencil = Rwidget_get_child(Rwidget_get_parent(target), 1);
        if (event->type == R_EVENT_MOUSE_ENTER || event->type == R_EVENT_MOUSE_LEAVE) {
            const bool over = event->type == R_EVENT_MOUSE_ENTER;
            Rwidget_set_color_role(target, R_COLOR_PANEL, R_COLOR_CONTROL_HOVERED, over ? 1.0f : 0.0f);
            Rwidget_set_opacity(pencil, over ? 0.8f : 0.0f);
            return R_FALSE;
        }
        if (event->type != R_EVENT_MOUSE_DOWN) return R_FALSE;
        static_cast<App*>(user)->edit_agent_at(static_cast<int>(reinterpret_cast<intptr_t>(Rwidget_get_user_handle(target))) - 1);
        return R_TRUE;
    }, this);
}

} // namespace stellar
