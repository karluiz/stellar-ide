// The agent as a crew card: its sign, its name in the display face, what it does, then its tools,
// skills and instructions. Built from the definition in the editor (unsaved text included), so the
// file stays the one source of truth; a click on any part opens Source with the caret on its line.
#include "app.hpp"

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
    Rwidget_set_tooltip(widget, "Click to edit in Source");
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
    set_agent_card(false);
    if (line >= 0) Rtext_editor_set_cursor(id("agent.editor"), line, 0);
}

void App::refresh_agent_card(bool force) {
    const bool open = current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size());
    const std::string text = open ? Rtext_editor_get_text(id("agent.editor")) : "";
    const auto definition = parse(text);
    // A file the card cannot read stays in Source, where the problem can be fixed.
    const bool card = agent_card_ && open && definition.valid;
    Rwidget_set_visibility(id("agent.mode"), open ? R_VISIBLE : R_COLLAPSED);
    Rbutton_set_style(id("agent.mode.card"), card ? R_BUTTON_DEFAULT : R_BUTTON_FLAT);
    Rbutton_set_style(id("agent.mode.source"), card ? R_BUTTON_FLAT : R_BUTTON_DEFAULT);
    Rwidget_set_enabled(id("agent.mode.card"), open && definition.valid);
    Rwidget_set_tooltip(id("agent.mode.card"), open && !definition.valid
        ? "The card needs the definition's attributes between two --- lines" : "The agent as its crew sees it");
    Rwidget_set_visibility(id("agent.editor"), card ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("agent.card.scroll"), card ? R_VISIBLE : R_COLLAPSED);
    // The card lists the skills itself; the line beside the switch is for Source.
    Rwidget_set_opacity(id("agent.skills"), card ? 0.0f : 1.0f);
    if (!card || (!force && text == agent_card_text_)) return;
    agent_card_text_ = text;

    const auto root = id("agent.card");
    Rwidget_clear_children(root);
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
        float edge[4];
        Rwidget_get_color(root, R_COLOR_BORDER, &edge[0], &edge[1], &edge[2], &edge[3]);
        Rborder_set_outline(border, 1, edge[0], edge[1], edge[2], edge[3]);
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
    const auto sign_box = Rwidget_add_child(head, Rwidget_create(R_WIDGET_BORDER));
    Rwidget_set_size(sign_box, 64.0f, 64.0f);
    Rborder_set_corner_radius(sign_box, 16, 16, 16, 16);
    float accent[4];
    Rwidget_get_color(root, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    Rborder_set_background(sign_box, accent[0], accent[1], accent[2], 0.12f);
    Rborder_set_outline(sign_box, 1, accent[0], accent[1], accent[2], 0.35f);
    Rslot_set_valign(sign_box, R_VALIGN_CENTER);
    const auto orchestrator = value("orchestrator") == "true";
    const auto category = value("category");
    if (const auto sign = agent_kind_icon(orchestrator, category); Rtexture_is_valid(sign)) {
        const auto glyph = Rwidget_add_child(sign_box, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(glyph, 30.0f, 30.0f);
        Rslot_set_halign(glyph, R_HALIGN_CENTER);
        Rslot_set_valign(glyph, R_VALIGN_CENTER);
        Rimage_set_texture(glyph, sign);
        Rwidget_set_color(glyph, R_COLOR_TEXT, accent[0], accent[1], accent[2], accent[3]);
        Rimage_set_tint_text(glyph, R_TRUE);
    }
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
        } else {
            const auto wrap = Rwidget_add_child(root, Rwidget_create(R_WIDGET_WRAP_BOX));
            Rpanel_set_spacing(wrap, 8);
            const int line = line_of("skills");
            for (const auto& skill : names) chip(wrap, skill, skill_icon(skill), line);
        }
    }

    // Instructions, as they read.
    section("Instructions");
    const auto body = Rwidget_add_child(root, Rlabel_create(definition.body.empty() ? "No instructions yet" : definition.body.c_str()));
    Rlabel_set_markdown(body, definition.body.empty() ? R_FALSE : R_TRUE);
    Rlabel_set_wrap(body, R_TRUE);
    Rlabel_set_text_size(body, 14);
    if (definition.body.empty()) Rwidget_set_class(body, "muted");
    jump_to(body, definition.body_line, this);
}

} // namespace stellar
