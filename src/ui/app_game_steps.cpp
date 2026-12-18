// Nebula's door for a new game, step by step (studio.hpp has what each step means): after the idea,
// a genre, a core verb, the crew and the feel; then the Captain draws the plan from all of it. Every
// step is in the Captain's panel, reached with the arrows and Enter as its other rows are, and
// every picture is drawn here in the theme's colours (the feel's preview in the game's own palette).
#include "app.hpp"
#include "controls.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace stellar {
namespace {

using Colour = std::array<float, 4>;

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

// A card on the field's ground with the theme's border.
Rid card(Rid parent, float pad = 16.0f) {
    const auto item = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_BORDER));
    Rborder_set_padding(item, pad, pad, pad, pad);
    Rborder_set_corner_radius(item, 14, 14, 14, 14);
    Rwidget_set_color_role(item, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
    Rborder_set_outline_role(item, 1, R_COLOR_BORDER, 1.0f);
    return item;
}

// The window's content, whose colours are the theme's (set when the steps are drawn).
Rid g_content = R_INVALID_ID;

Colour role(RColorRole which) {
    Colour out{};
    // (read at paint time, so a picture follows the theme)
    Rwidget_get_color(g_content, which, &out[0], &out[1], &out[2], &out[3]);
    return out;
}

Colour mix(const Colour& a, const Colour& b, float t) { return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t, 1.0f}; }

Colour hex(const char* text) {
    if (!text || text[0] != '#') return {0, 0, 0, 1};
    const auto value = std::stoul(text + 1, nullptr, 16);
    return {((value >> 16) & 255) / 255.0f, ((value >> 8) & 255) / 255.0f, (value & 255) / 255.0f, 1.0f};
}

// The colours a picture is drawn in: the theme's, or a game's palette.
struct Ink { Colour sky, far, ground, top, hero, visor, light, accent, line; };

Ink theme_ink(RColorRole accent) {
    const auto window = role(R_COLOR_WINDOW), text = role(R_COLOR_TEXT), tint = role(accent);
    return {mix(window, tint, 0.08f), mix(window, tint, 0.18f), mix(window, tint, 0.38f), tint, text, role(R_COLOR_ACCENT), role(R_COLOR_WARNING), tint, mix(window, text, 0.25f)};
}

Ink palette_ink(const StudioPalette& palette) {
    const auto a = hex(palette.hex[0]), b = hex(palette.hex[1]), c = hex(palette.hex[2]), d = hex(palette.hex[3]), e = hex(palette.hex[4]);
    return {a, mix(a, b, 0.5f), b, c, e, c, d, c, mix(a, e, 0.3f)};
}

void glow(RPainter* painter, float x, float y, float r, const Colour& c) {
    Rdraw_circle(painter, x, y, r * 3.0f, c[0], c[1], c[2], 0.06f);
    Rdraw_circle(painter, x, y, r * 2.0f, c[0], c[1], c[2], 0.1f);
    Rdraw_circle(painter, x, y, r, c[0], c[1], c[2], 1.0f);
}

void figure(RPainter* painter, float x, float y, float s, const Ink& ink) {
    Rdraw_rect(painter, x - 9 * s, y - 26 * s, 18 * s, 24 * s, 6 * s, ink.hero[0], ink.hero[1], ink.hero[2], 1.0f);
    Rdraw_rect(painter, x - 6 * s, y - 21 * s, 12 * s, 7 * s, 3 * s, ink.visor[0], ink.visor[1], ink.visor[2], 1.0f);
    Rdraw_rect(painter, x - 7 * s, y - 3 * s, 5 * s, 8 * s, 2 * s, ink.line[0], ink.line[1], ink.line[2], 1.0f);
    Rdraw_rect(painter, x + 2 * s, y - 3 * s, 5 * s, 8 * s, 2 * s, ink.line[0], ink.line[1], ink.line[2], 1.0f);
}

// One scene a genre, drawn in a 320×150 world scaled to the box.
void paint_scene(RPainter* painter, float width, float height, int genre, const Ink& ink) {
    Rdraw_rect(painter, 0, 0, width, height, 10.0f, ink.sky[0], ink.sky[1], ink.sky[2], 1.0f);
    Rdraw_push_clip_rect(painter, 0, 0, width, height);
    const float sx = width / 320.0f, sy = height / 150.0f, s = std::min(sx, sy);
    const auto X = [&](float x) { return x * sx; };
    const auto Y = [&](float y) { return y * sy; };
    const auto rect = [&](float x, float y, float w, float h, float r, const Colour& c, float a = 1.0f) { Rdraw_rect(painter, X(x), Y(y), w * sx, h * sy, r * s, c[0], c[1], c[2], a); };
    const auto line = [&](float x0, float y0, float x1, float y1, float t, const Colour& c, float a = 1.0f) { Rdraw_line(painter, X(x0), Y(y0), X(x1), Y(y1), t * s, c[0], c[1], c[2], a); };
    switch (genre) {
    case 0:   // a platformer: hills, platforms over gaps, a jump's arc, a light to reach
        Rdraw_triangle(painter, X(0), Y(150), X(70), Y(80), X(150), Y(150), ink.far[0], ink.far[1], ink.far[2], 1.0f);
        Rdraw_triangle(painter, X(120), Y(150), X(220), Y(70), X(320), Y(150), ink.far[0], ink.far[1], ink.far[2], 1.0f);
        for (const auto& [x, y, w] : {std::array<float, 3>{10, 116, 80}, {118, 96, 60}, {204, 80, 60}, {280, 108, 40}}) {
            rect(x, y, w, 9, 4, ink.ground);
            rect(x, y, w, 3, 1.5f, ink.top);
        }
        Rdraw_curve(painter, X(58), Y(114), X(80), Y(52), X(112), Y(52), X(140), Y(94), 1.5f * s, ink.top[0], ink.top[1], ink.top[2], 0.75f);
        glow(painter, X(232), Y(52), 5 * s, ink.light);
        figure(painter, X(56), Y(116), s, ink);
        break;
    case 1:   // a puzzle: a board of tiles, one lit
        for (int i = 0; i < 5; ++i) for (int j = 0; j < 3; ++j) {
            const bool lit = i == 2 && j == 1;
            rect(70 + i * 38, 20 + j * 38, 32, 32, 6, lit ? ink.accent : ink.far);
        }
        glow(painter, X(161), Y(77), 3 * s, ink.hero);
        break;
    case 2:   // a shooter: a ship, its shots, what comes
        for (const auto& [x, y] : {std::array<float, 2>{30, 20}, {90, 46}, {200, 26}, {270, 66}, {60, 120}, {300, 118}}) Rdraw_circle(painter, X(x), Y(y), 1.2f * s, ink.line[0], ink.line[1], ink.line[2], 1.0f);
        Rdraw_triangle(painter, X(150), Y(132), X(162), Y(106), X(174), Y(132), ink.hero[0], ink.hero[1], ink.hero[2], 1.0f);
        for (int k = 0; k < 3; ++k) line(162, 96 - k * 22.0f, 162, 86 - k * 22.0f, 2, ink.light);
        for (const auto& [x, y] : {std::array<float, 2>{118, 34}, {205, 26}, {240, 56}}) glow(painter, X(x), Y(y), 6 * s, ink.accent);
        break;
    case 3:   // a runner: a road to the horizon, speed
        Rdraw_triangle(painter, X(0), Y(150), X(150), Y(62), X(170), Y(62), ink.far[0], ink.far[1], ink.far[2], 1.0f);
        Rdraw_triangle(painter, X(0), Y(150), X(170), Y(62), X(320), Y(150), ink.far[0], ink.far[1], ink.far[2], 1.0f);
        for (int k = 0; k < 5; ++k) line(160 + (k - 2) * 6.0f, 62, 160 + (k - 2) * 80.0f, 150, 1, ink.ground);
        glow(painter, X(160), Y(46), 6 * s, ink.accent);
        figure(painter, X(160), Y(136), 1.15f * s, ink);
        for (int k = 0; k < 3; ++k) line(122 - k * 14.0f, 114 + k * 6.0f, 104 - k * 14.0f, 114 + k * 6.0f, 1, ink.accent, 0.7f);
        break;
    case 4:   // cozy: a low sun, a house, plants
        glow(painter, X(250), Y(40), 12 * s, ink.light);
        rect(0, 118, 320, 32, 0, ink.far);
        rect(110, 86, 60, 32, 3, ink.ground);
        Rdraw_triangle(painter, X(104), Y(88), X(140), Y(64), X(176), Y(88), ink.ground[0], ink.ground[1], ink.ground[2], 1.0f);
        rect(133, 98, 14, 20, 3, ink.light);
        for (const auto& [x, y, r] : {std::array<float, 3>{60, 112, 13}, {80, 116, 9}, {210, 114, 11}, {230, 117, 8}}) Rdraw_circle(painter, X(x), Y(y), r * s, ink.top[0], ink.top[1], ink.top[2], 0.85f);
        break;
    case 5: {   // a roguelike: rooms joined by corridors, one lit
        const std::array<std::array<float, 4>, 6> rooms{{{40, 22, 60, 38}, {130, 18, 50, 32}, {210, 30, 70, 46}, {60, 86, 70, 44}, {160, 84, 50, 46}, {240, 96, 50, 38}}};
        for (const auto& [a, b] : {std::pair{0, 1}, {1, 2}, {0, 3}, {3, 4}, {4, 5}, {2, 5}})
            line(rooms[a][0] + rooms[a][2] / 2, rooms[a][1] + rooms[a][3] / 2, rooms[b][0] + rooms[b][2] / 2, rooms[b][1] + rooms[b][3] / 2, 3, ink.far);
        for (size_t i = 0; i < rooms.size(); ++i) rect(rooms[i][0], rooms[i][1], rooms[i][2], rooms[i][3], 6, i == 4 ? ink.accent : ink.ground);
        break;
    }
    case 6:   // rhythm: lanes, notes coming down, the line to hit them on
        for (int k = 0; k < 4; ++k) rect(70 + k * 48.0f, 0, 40, 150, 0, ink.far);
        rect(60, 118, 200, 3, 1, ink.top);
        for (const auto& [k, y] : {std::array<float, 2>{0, 30}, {1, 74}, {2, 110}, {3, 50}, {0, 96}}) rect(74 + k * 48, y, 32, 9, 4.5f, y > 100 ? ink.top : ink.ground);
        break;
    default: {   // your own: a constellation
        const std::array<std::array<float, 2>, 5> stars{{{60, 104}, {110, 52}, {170, 80}, {220, 36}, {270, 90}}};
        for (size_t i = 1; i < stars.size(); ++i) line(stars[i - 1][0], stars[i - 1][1], stars[i][0], stars[i][1], 1, ink.line);
        for (const auto& [x, y] : stars) glow(painter, X(x), Y(y), 3 * s, ink.hero);
        break;
    }
    }
    Rdraw_pop_clip_rect(painter);
}

// One diagram a verb: how it moves, in a 220×110 world scaled to the box.
void paint_verb(RPainter* painter, float width, float height, int verb, const Colour& tint) {
    const auto ground = role(R_COLOR_WINDOW), line_colour = role(R_COLOR_BORDER), muted = role(R_COLOR_TEXT_DISABLED), text = role(R_COLOR_TEXT);
    Rdraw_rect(painter, 0, 0, width, height, 10.0f, ground[0], ground[1], ground[2], 1.0f);
    const float sx = width / 220.0f, sy = height / 110.0f, s = std::min(sx, sy);
    const auto X = [&](float x) { return x * sx; };
    const auto Y = [&](float y) { return y * sy; };
    Rdraw_line(painter, X(16), Y(92), X(204), Y(92), 1.0f, line_colour[0], line_colour[1], line_colour[2], 1.0f);
    const auto words = [&](float x, float y, const char* what) { Rdraw_text(painter, R_INVALID_ID, 10.0f, X(x), Y(y), what, muted[0], muted[1], muted[2], 1.0f); };
    switch (verb) {
    case 0:
        Rdraw_curve(painter, X(30), Y(92), X(70), Y(4), X(130), Y(4), X(190), Y(92), 2.0f * s, tint[0], tint[1], tint[2], 1.0f);
        Rdraw_circle(painter, X(106), Y(27), 3.0f * s, tint[0], tint[1], tint[2], 1.0f);
        words(114, 16, "apex");
        words(158, 52, "fall x1.4");
        break;
    case 1:
        Rdraw_line(painter, X(30), Y(64), X(180), Y(64), 2.0f * s, tint[0], tint[1], tint[2], 1.0f);
        for (int k = 0; k < 6; ++k) Rdraw_line(painter, X(30 + k * 12.0f), Y(56 + (k % 2) * 16.0f), X(44 + k * 12.0f), Y(56 + (k % 2) * 16.0f), 1.0f, tint[0], tint[1], tint[2], 0.4f);
        Rdraw_circle(painter, X(182), Y(64), 4.0f * s, tint[0], tint[1], tint[2], 1.0f);
        words(120, 44, "burst, then ease");
        break;
    case 2:
        Rdraw_circle(painter, X(110), Y(14), 3.0f * s, muted[0], muted[1], muted[2], 1.0f);
        Rdraw_curve(painter, X(40), Y(62), X(80), Y(110), X(140), Y(110), X(180), Y(62), 1.5f * s, tint[0], tint[1], tint[2], 0.7f);
        Rdraw_line(painter, X(110), Y(14), X(150), Y(84), 1.0f, muted[0], muted[1], muted[2], 1.0f);
        Rdraw_circle(painter, X(150), Y(86), 4.0f * s, tint[0], tint[1], tint[2], 1.0f);
        break;
    case 3:
        Rdraw_circle(painter, X(40), Y(74), 5.0f * s, text[0], text[1], text[2], 1.0f);
        Rdraw_triangle(painter, X(45), Y(72), X(200), Y(24), X(200), Y(64), tint[0], tint[1], tint[2], 0.15f);
        Rdraw_line(painter, X(45), Y(73), X(200), Y(44), 2.0f * s, tint[0], tint[1], tint[2], 1.0f);
        break;
    default:
        Rdraw_circle(painter, X(60), Y(56), 12.0f * s, tint[0], tint[1], tint[2], 0.25f);
        Rdraw_circle(painter, X(160), Y(56), 12.0f * s, tint[0], tint[1], tint[2], 0.8f);
        Rdraw_curve(painter, X(78), Y(48), X(100), Y(28), X(120), Y(28), X(142), Y(48), 1.0f, muted[0], muted[1], muted[2], 1.0f);
        Rdraw_curve(painter, X(142), Y(64), X(120), Y(84), X(100), Y(84), X(78), Y(64), 1.0f, muted[0], muted[1], muted[2], 1.0f);
        break;
    }
}

// The jump this feel gives, against a plain arc: the fall heavier as the feel grows tense.
void paint_curve(RPainter* painter, float width, float height, const StudioChoices& choices) {
    const auto ground = role(R_COLOR_WINDOW), line_colour = role(R_COLOR_BORDER), muted = role(R_COLOR_TEXT_DISABLED), tint = role(R_COLOR_ACCENT);
    Rdraw_rect(painter, 0, 0, width, height, 10.0f, ground[0], ground[1], ground[2], 1.0f);
    const float left = 20.0f, right = width - 20.0f, floor = height - 18.0f, top = 18.0f;
    Rdraw_line(painter, left, floor, right, floor, 1.0f, line_colour[0], line_colour[1], line_colour[2], 1.0f);
    const auto values = studio_feel_values(choices);
    const float fall = static_cast<float>(values[1].value), rise = static_cast<float>(values[0].value) / 600.0f;
    // A plain arc, dashed by short pieces.
    for (int i = 0; i < 40; i += 2) {
        const auto at = [&](int k) { const float t = k / 40.0f; return std::pair{left + t * (right - left), floor - 4.0f * t * (1.0f - t) * (floor - top) * 0.85f}; };
        const auto [x0, y0] = at(i);
        const auto [x1, y1] = at(i + 1);
        Rdraw_line(painter, x0, y0, x1, y1, 1.0f, muted[0], muted[1], muted[2], 0.8f);
    }
    // This feel's: up at its speed, down faster by the fall's weight.
    const float apex = std::clamp(rise, 0.6f, 1.0f) * (floor - top), up = 1.0f / (1.0f + 1.0f / fall);
    float last_x = left, last_y = floor;
    for (int k = 1; k <= 60; ++k) {
        const float t = k / 60.0f;
        const float y = t < up ? floor - apex * (1.0f - std::pow(1.0f - t / up, 2.0f)) : floor - apex * (1.0f - std::pow((t - up) / (1.0f - up), 2.0f));
        const float x = left + t * (right - left) * 0.82f;
        Rdraw_line(painter, last_x, last_y, x, y, 2.0f, tint[0], tint[1], tint[2], 1.0f);
        last_x = x, last_y = y;
    }
    Rdraw_text(painter, R_INVALID_ID, 10.0f, left, 4.0f, "dashed: a plain arc", muted[0], muted[1], muted[2], 1.0f);
}

std::string initials(const std::string& name) {
    std::string out;
    bool start = true;
    for (const char c : name) {
        if (c == ' ' || c == '&' || c == '-') { start = true; continue; }
        if (start && out.size() < 2) out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        start = false;
    }
    return out;
}

constexpr RColorRole kTints[] = {R_COLOR_ACCENT, R_COLOR_SUCCESS, R_COLOR_WARNING, R_COLOR_DANGER};
} // namespace

void paint_game_scene(RPainter* painter, float width, float height, int genre, Rid content) {
    g_content = content;
    paint_scene(painter, width, height, genre, theme_ink(kTints[genre % 4]));
}

// ---- Into the steps, and between them ------------------------------------------------------------

void App::begin_game_steps() {
    auto& made = new_project_;
    if (captain_view_ == CaptainView::Begin) made.idea = Rtext_input_get_text(id("captain.ask"));
    if (made.idea.find_first_not_of(" \t\n") == std::string::npos) {
        made.error = "Say the game first: a few words are enough.";
        render_captain();
        return Rwidget_focus(id("captain.ask"));
    }
    made.error.clear();
    made.kind = "game";
    made.stepped = true;
    made.game_step = 1;
    captain_view_ = CaptainView::Game;
    captain_selected_ = -1;
    Rscroll_box_set_offset(id("captain.scroll"), 0.0f, 0.0f);
    render_captain();
}

void App::game_step_to(int step) {
    auto& made = new_project_;
    made.idea = Rtext_input_get_text(id("captain.ask"));
    if (step < 1) return project_go(CaptainView::Begin);
    if (step > 5) return draw_project({});
    made.game_step = step;
    captain_selected_ = -1;
    Rscroll_box_set_offset(id("captain.scroll"), 0.0f, 0.0f);
    render_captain();
}

// Idea, Genre, Core verb, Crew, Feel, Plan: what is done is checked, the step on screen is lit.
Rid App::render_game_stepper(Rid parent, int step) {
    const auto row = box(parent, false, 10.0f);
    Rslot_set_halign(row, R_HALIGN_CENTER);
    Rslot_set_padding(row, 0, 0, 0, 6);
    Rwidget_set_accessible_name(row, ("Step " + std::to_string(step + 1) + " of 7").c_str());
    const char* names[] = {"Idea", "Scope", "Genre", "Core verb", "Crew", "Feel", "Plan"};
    for (int i = 0; i < 7; ++i) {
        const bool done = i < step, here = i == step;
        const auto dot = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(dot, 22.0f, 22.0f);
        Rborder_set_corner_radius(dot, 11, 11, 11, 11);
        Rslot_set_valign(dot, R_VALIGN_CENTER);
        if (here) Rwidget_set_color_role(dot, R_COLOR_PANEL, R_COLOR_ACCENT, 1.0f);
        else if (done) Rwidget_set_color_role(dot, R_COLOR_PANEL, R_COLOR_ACCENT, 0.22f);
        else Rborder_set_outline_role(dot, 1, R_COLOR_BORDER, 1.0f);
        const auto number = label(dot, done ? "✓" : std::to_string(i + 1), nullptr, 11.0f);
        Rslot_set_halign(number, R_HALIGN_CENTER);
        Rwidget_set_color_role(number, R_COLOR_TEXT, here ? R_COLOR_WINDOW : done ? R_COLOR_ACCENT : R_COLOR_TEXT_DISABLED, 1.0f);
        const auto name = label(row, names[i], here ? nullptr : "muted", 13.0f);
        Rwidget_set_accessible_hidden(name, R_TRUE);
        if (i < 6) {
            const auto line = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_size(line, 26.0f, 1.0f);
            Rslot_set_valign(line, R_VALIGN_CENTER);
            Rwidget_set_color_role(line, R_COLOR_PANEL, R_COLOR_BORDER, 1.0f);
        }
    }
    return row;
}

void App::render_game_steps(Rid body) {
    auto& made = new_project_;
    g_content = Rwindow_get_content(window_);
    render_game_stepper(body, made.game_step);
    switch (made.game_step) {
    case 1: render_game_scope(body); break;
    case 2: render_game_genre(body); break;
    case 3: render_game_verb(body); break;
    case 4: render_game_crew(body); break;
    default: render_game_feel(body); break;
    }
}

// ---- 2 · Scope ------------------------------------------------------------------------------------
// A jam and an online world are not the same work made bigger: the scope decides the studio (a crew
// or departments), the plan (milestones or phases with gates) and how content is made.

void App::render_game_scope(Rid body) {
    auto& made = new_project_;
    const auto head = box(body, false, 14.0f);
    Rlabel_set_font(label(head, "How big is it?", "title display", 26.0f), display_font());
    label(head, "The scope decides the studio, the plan and the engine. You can grow it later.", "muted", 14.0f);
    const auto grid = Rwidget_add_child(body, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(grid, 4);
    Rpanel_set_spacing(grid, 12.0f);
    const auto& scopes = studio_scopes();
    for (size_t i = 0; i < scopes.size(); ++i) {
        const auto& scope = scopes[i];
        const bool chosen = made.studio.scope == static_cast<int>(i);
        const auto pick = [this, i] { new_project_.studio.scope = static_cast<int>(i); render_captain(); };
        const auto tile = captain_button("", chosen ? controls::Button::Secondary : controls::Button::Quiet, pick);
        Rwidget_add_child(grid, tile);
        if (chosen) Rwidget_set_class(tile, "row-chosen");
        Rwidget_set_metric(tile, R_METRIC_CORNER_RADIUS, 12.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_X, 16.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_Y, 14.0f);
        Rwidget_set_size(tile, -1.0f, 330.0f);
        Rslot_set_halign(tile, R_HALIGN_FILL);
        Rwidget_set_accessible_name(tile, (std::string(scope.name) + ", " + scope.sub + ". " + scope.team + ", " + scope.plan).c_str());
        Rwidget_set_accessible_role(tile, R_ROLE_RADIO_BUTTON);
        Rwidget_set_accessible_checked(tile, chosen ? 1 : 0);
        const auto inner = box(tile, true, 8.0f);
        Rwidget_set_hit_testable(inner, R_FALSE);
        Rslot_set_halign(inner, R_HALIGN_FILL);
        Rslot_set_valign(inner, R_VALIGN_TOP);
        const auto top = box(inner, false, 10.0f);
        const auto dot = Rwidget_add_child(top, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(dot, 10.0f, 10.0f);
        Rborder_set_corner_radius(dot, 5, 5, 5, 5);
        Rslot_set_valign(dot, R_VALIGN_CENTER);
        Rwidget_set_color_role(dot, R_COLOR_PANEL, kTints[i % 4], 1.0f);
        Rlabel_set_font(label(top, scope.name, nullptr, 20.0f), display_font());
        label(inner, scope.sub, "muted", 13.0f, true);
        Rwidget_set_accessible_hidden(Rwidget_add_child(inner, Rwidget_create(R_WIDGET_SEPARATOR)), R_TRUE);
        for (const auto& [name, value] : {std::pair{"TEAM", scope.team}, {"PLAN", scope.plan}, {"ENGINE", scope.engine}, {"SYSTEMS", scope.systems}, {"CONTENT", scope.content}}) {
            const auto fact = box(inner, true, 1.0f);
            label(fact, name, "muted", 10.0f);
            label(fact, value, nullptr, 13.0f, true);
        }
        const auto adds = label(inner, scope.adds, nullptr, 12.0f, true);
        Rwidget_set_color_role(adds, R_COLOR_TEXT, kTints[i % 4], 1.0f);
        captain_rows_.push_back({tile, pick, false});
    }
    if (made.studio.scope >= kStudioScopeRpg) {
        const auto note = card(body, 14.0f);
        Rslot_set_halign(note, R_HALIGN_FILL);
        label(note, "A large game proves itself in a vertical slice first: one zone, one quest line, combat and a boss, fun in twenty minutes. The plan starts in pre-production, with the content schema the studio fills and Stellar checks.", "muted", 13.0f, true);
    }
}

// ---- 3 · Genre ------------------------------------------------------------------------------------

void App::render_game_genre(Rid body) {
    auto& made = new_project_;
    const auto& genres = studio_genres();
    const auto columns = box(body, false, 24.0f);
    const auto left = box(columns, true, 14.0f);
    Rslot_set_fill(left, 1.0f);
    Rlabel_set_font(label(left, "Choose a genre", "title display", 26.0f), display_font());
    const auto grid = Rwidget_add_child(left, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(grid, 4);
    Rpanel_set_spacing(grid, 10.0f);
    for (size_t i = 0; i < genres.size(); ++i) {
        const bool chosen = made.studio.genre == static_cast<int>(i);
        const auto pick = [this, i] {
            auto& studio = new_project_.studio;
            if (studio.genre != static_cast<int>(i)) studio.verb = studio_genres()[i].verb, studio.own_verb.clear();
            studio.genre = static_cast<int>(i);
            render_captain();
        };
        const auto tile = captain_button("", chosen ? controls::Button::Secondary : controls::Button::Quiet, pick);
        Rwidget_add_child(grid, tile);
        if (chosen) Rwidget_set_class(tile, "row-chosen");
        Rwidget_set_metric(tile, R_METRIC_CORNER_RADIUS, 12.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_X, 8.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_Y, 8.0f);
        Rwidget_set_size(tile, -1.0f, 168.0f);
        Rslot_set_halign(tile, R_HALIGN_FILL);
        Rwidget_set_accessible_name(tile, (std::string(genres[i].name) + ", " + genres[i].detail).c_str());
        Rwidget_set_accessible_role(tile, R_ROLE_RADIO_BUTTON);
        Rwidget_set_accessible_checked(tile, chosen ? 1 : 0);
        const auto inner = box(tile, true, 6.0f);
        Rwidget_set_hit_testable(inner, R_FALSE);
        Rslot_set_halign(inner, R_HALIGN_FILL);
        Rslot_set_valign(inner, R_VALIGN_TOP);
        const auto art = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(art, -1.0f, 92.0f);
        Rslot_set_halign(art, R_HALIGN_FILL);
        Rwidget_set_hit_testable(art, R_FALSE);
        Rwidget_set_accessible_hidden(art, R_TRUE);
        Rwidget_set_user_handle(art, reinterpret_cast<void*>(i + 1));
        Rcustom_set_paint_callback(art, [](Rid widget, RPainter* painter, float width, float height, void*) {
            const auto at = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget))) - 1;
            paint_scene(painter, width, height, at, theme_ink(kTints[at % 4]));
        }, this);
        Rslot_set_padding(label(inner, genres[i].name, nullptr, 15.0f), 4, 2, 4, 0);
        Rslot_set_padding(Rwidget_add_child(inner, Rlabel_create(genres[i].detail)), 4, 0, 4, 0);
        Rwidget_set_class(Rwidget_get_child(inner, 2), "muted");
        Rlabel_set_text_size(Rwidget_get_child(inner, 2), 12.0f);
        Rlabel_set_ellipsis(Rwidget_get_child(inner, 2), R_TRUE);
        captain_rows_.push_back({tile, pick, false});
    }
    // What the chosen one asks of you.
    const auto& genre = genres[static_cast<size_t>(std::clamp(made.studio.genre, 0, static_cast<int>(genres.size()) - 1))];
    const auto side = card(columns, 20.0f);
    Rwidget_set_size(side, 280.0f, -1.0f);
    Rslot_set_valign(side, R_VALIGN_TOP);
    const auto inner = box(side, true, 12.0f);
    Rlabel_set_font(label(inner, genre.name, nullptr, 21.0f), display_font());
    label(inner, genre.about, "muted", 13.0f, true);
    const auto meter = [&](const char* name, int value) {
        const auto block = box(inner, true, 5.0f);
        const auto head = box(block, false, 6.0f);
        Rslot_set_fill(label(head, name, "muted", 12.0f), 1.0f);
        label(head, std::to_string(value) + "/5", "muted", 11.0f);
        const auto cells = box(block, false, 4.0f);
        Rslot_set_halign(cells, R_HALIGN_FILL);
        for (int k = 0; k < 5; ++k) {
            const auto cell = Rwidget_add_child(cells, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_size(cell, -1.0f, 4.0f);
            Rslot_set_fill(cell, 1.0f);
            Rborder_set_corner_radius(cell, 2, 2, 2, 2);
            Rwidget_set_color_role(cell, R_COLOR_PANEL, k < value ? R_COLOR_ACCENT : R_COLOR_BORDER, 1.0f);
        }
        Rwidget_set_accessible_name(block, (std::string(name) + ": " + std::to_string(value) + " of 5").c_str());
    };
    meter("Easy to make", genre.easy);
    meter("Feel to tune", genre.feel);
    meter("Art to make", genre.art);
    meter("Levels to make", genre.levels);
    const auto rule = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_SEPARATOR));
    Rwidget_set_accessible_hidden(rule, R_TRUE);
    const auto fact = [&](const char* name, const std::string& value) {
        const auto row = box(inner, false, 8.0f);
        Rslot_set_fill(label(row, name, "muted", 13.0f), 1.0f);
        label(row, value, nullptr, 13.0f);
    };
    fact("Core verb", studio_verbs()[static_cast<size_t>(genre.verb)].name);
    fact("Leads the crew", genre.lead);
    label(inner, genre.engine, "muted", 12.0f, true);
}

// ---- 3 · Core verb --------------------------------------------------------------------------------

void App::render_game_verb(Rid body) {
    auto& made = new_project_;
    const auto& verbs = studio_verbs();
    const auto head = box(body, false, 14.0f);
    Rlabel_set_font(label(head, "The core verb", "title display", 26.0f), display_font());
    label(head, "What the player does most. Everything else serves it.", "muted", 14.0f);
    const auto grid = Rwidget_add_child(body, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(grid, 5);
    Rpanel_set_spacing(grid, 10.0f);
    for (size_t i = 0; i < verbs.size(); ++i) {
        const bool chosen = made.studio.own_verb.empty() && made.studio.verb == static_cast<int>(i);
        const auto pick = [this, i] {
            new_project_.studio.verb = static_cast<int>(i);
            new_project_.studio.own_verb.clear();
            render_captain();
        };
        const auto tile = captain_button("", chosen ? controls::Button::Secondary : controls::Button::Quiet, pick);
        Rwidget_add_child(grid, tile);
        if (chosen) Rwidget_set_class(tile, "row-chosen");
        Rwidget_set_metric(tile, R_METRIC_CORNER_RADIUS, 12.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_X, 8.0f);
        Rwidget_set_metric(tile, R_METRIC_PADDING_Y, 8.0f);
        Rwidget_set_size(tile, -1.0f, 172.0f);
        Rslot_set_halign(tile, R_HALIGN_FILL);
        Rwidget_set_accessible_name(tile, (std::string(verbs[i].name) + ", " + verbs[i].detail).c_str());
        Rwidget_set_accessible_role(tile, R_ROLE_RADIO_BUTTON);
        Rwidget_set_accessible_checked(tile, chosen ? 1 : 0);
        const auto inner = box(tile, true, 6.0f);
        Rwidget_set_hit_testable(inner, R_FALSE);
        Rslot_set_halign(inner, R_HALIGN_FILL);
        Rslot_set_valign(inner, R_VALIGN_TOP);
        const auto art = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(art, -1.0f, 100.0f);
        Rslot_set_halign(art, R_HALIGN_FILL);
        Rwidget_set_hit_testable(art, R_FALSE);
        Rwidget_set_accessible_hidden(art, R_TRUE);
        Rwidget_set_user_handle(art, reinterpret_cast<void*>(i + 1));
        Rcustom_set_paint_callback(art, [](Rid widget, RPainter* painter, float width, float height, void*) {
            const auto at = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget))) - 1;
            paint_verb(painter, width, height, at, role(kTints[at % 4]));
        }, this);
        Rlabel_set_font(label(inner, verbs[i].name, nullptr, 17.0f), display_font());
        Rlabel_set_ellipsis(label(inner, verbs[i].detail, "muted", 12.0f), R_TRUE);
        captain_rows_.push_back({tile, pick, false});
    }
    const auto note = card(body, 16.0f);
    Rslot_set_halign(note, R_HALIGN_FILL);
    const auto row = box(note, false, 14.0f);
    const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(sign, 22.0f, 22.0f);
    Rimage_set_texture(sign, icon_texture("compass"));
    Rimage_set_tint_role(sign, R_COLOR_ACCENT, 1.0f);
    Rslot_set_valign(sign, R_VALIGN_TOP);
    const auto words = box(row, true, 4.0f);
    Rslot_set_fill(words, 1.0f);
    label(words, "Captain · creative director", "muted", 12.0f);
    label(words, "One verb, done so well it is fun with nothing around it. The first playable is just that: a body that does it, something that asks for it, a goal. The rest comes once it feels right.", nullptr, 0.0f, true);
    label(words, "Design idea: the core verb · MDA", "muted", 12.0f);
    const auto own = box(body, false, 12.0f);
    label(own, "Or say one", "muted", 13.0f);
    const auto field = Rwidget_add_child(own, Rwidget_create(R_WIDGET_TEXT_INPUT));
    Rslot_set_fill(field, 1.0f);
    Rtext_input_set_placeholder(field, "bounce off walls, plant seeds, rewind time…");
    Rtext_input_set_text(field, made.studio.own_verb.c_str());
    Rwidget_set_accessible_name(field, "The core verb, in your own words");
    Rtext_input_set_changed_callback(field, [](Rid input, const char* text, void* user) {
        auto& app = *static_cast<App*>(user);
        app.new_project_.studio.own_verb = text ? text : "";
        // (the tiles say no verb is chosen while one is written; no rebuild under the cursor)
        for (const auto& row : app.captain_rows_) controls::set_segment(row.row, false);
        (void)input;
    }, this);
}

// ---- 4 · Crew -------------------------------------------------------------------------------------

void App::render_game_crew(Rid body) {
    auto& made = new_project_;
    auto& added = made.studio.crew;
    // A large game brings its whole studio: departments, each with its lead, under the Captain and a producer.
    if (made.studio.scope >= kStudioScopeRpg) {
        const auto departments = studio_departments(made.studio.scope);
        const auto head = box(body, false, 14.0f);
        Rlabel_set_font(label(head, "Your studio", "title display", 26.0f), display_font());
        label(head, std::to_string(departments.size()) + " departments, each with a lead who plans its work. They answer to the Captain (the vision) and the producer (the scope).", "muted", 14.0f, true);
        const auto grid = Rwidget_add_child(body, Rwidget_create(R_WIDGET_UNIFORM_GRID));
        Runiform_grid_set_columns(grid, 4);
        Rpanel_set_spacing(grid, 10.0f);
        int tint = 0;
        for (const auto& department : departments) {
            const auto frame = card(grid, 14.0f);
            Rslot_set_halign(frame, R_HALIGN_FILL);
            Rslot_set_valign(frame, R_VALIGN_TOP);
            std::string people;
            for (const char* name : department.roles) if (const auto* role = studio_role(name)) people += (people.empty() ? "" : ", ") + std::string(role->title);
            Rwidget_set_accessible_name(frame, (std::string(department.name) + ": " + people).c_str());
            const auto inner = box(frame, true, 8.0f);
            Rlabel_set_font(label(inner, department.name, nullptr, 16.0f), display_font());
            label(inner, department.does, "muted", 12.0f, true);
            for (size_t k = 0; k < department.roles.size(); ++k) {
                const auto* role = studio_role(department.roles[k]);
                if (!role) continue;
                const auto row = box(inner, false, 8.0f);
                const auto avatar = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
                Rwidget_set_size(avatar, 26.0f, 26.0f);
                Rborder_set_corner_radius(avatar, 13, 13, 13, 13);
                Rslot_set_valign(avatar, R_VALIGN_CENTER);
                Rwidget_set_color_role(avatar, R_COLOR_PANEL, R_COLOR_WINDOW, 1.0f);
                Rborder_set_outline_role(avatar, 1, kTints[tint % 4], 1.0f);
                const auto letters = label(avatar, initials(role->title), nullptr, 10.0f);
                Rslot_set_halign(letters, R_HALIGN_CENTER);
                Rwidget_set_color_role(letters, R_COLOR_TEXT, kTints[tint % 4], 1.0f);
                const auto name = label(row, role->title, k == 0 ? nullptr : "muted", 13.0f);
                Rlabel_set_ellipsis(name, R_TRUE);
                Rslot_set_fill(name, 1.0f);
                Rslot_set_halign(row, R_HALIGN_FILL);
                Rwidget_set_tooltip(row, (std::string(role->does) + " · " + role->craft).c_str());
                if (k == 0) label(row, "lead", "muted", 11.0f);
            }
            ++tint;
        }
        const auto note = card(body, 14.0f);
        Rslot_set_halign(note, R_HALIGN_FILL);
        label(note, "Every department's missions run in Endurance side by side; notes/production.md keeps the phases and their gates.", "muted", 13.0f, true);
        return;
    }
    const auto head = box(body, false, 14.0f);
    Rlabel_set_font(label(head, "Your crew", "title display", 26.0f), display_font());
    label(head, "Three always come. Add up to two for this game.", "muted", 14.0f);
    const auto section = [&](const std::string& words) { Rslot_set_padding(label(body, words, "section", 12.0f), 0, 4, 0, 0); };
    const auto member = [&](Rid grid, const StudioRole& role, int tint, int state) {   // 1 always, 2 added, 0 on call
        const std::string name = role.name;
        const auto toggle = [this, name] {
            auto& crew = new_project_.studio.crew;
            if (const auto found = std::find(crew.begin(), crew.end(), name); found != crew.end()) crew.erase(found);
            else if (crew.size() < 2) crew.push_back(name);
            else return set_status("Two are added already: take one out first");
            render_captain();
        };
        const auto tile = state == 1 ? Rwidget_create(R_WIDGET_BORDER) : captain_button("", state == 2 ? controls::Button::Secondary : controls::Button::Quiet, toggle);
        Rwidget_add_child(grid, tile);
        Rslot_set_halign(tile, R_HALIGN_FILL);
        Rwidget_set_size(tile, -1.0f, 64.0f);
        if (state == 1) {
            Rborder_set_padding(tile, 12, 10, 12, 10);
            Rborder_set_corner_radius(tile, 12, 12, 12, 12);
            Rwidget_set_color_role(tile, R_COLOR_PANEL, R_COLOR_CONTROL, 0.8f);
        } else {
            Rwidget_set_metric(tile, R_METRIC_CORNER_RADIUS, 12.0f);
            Rwidget_set_metric(tile, R_METRIC_PADDING_X, 12.0f);
            Rwidget_set_accessible_role(tile, R_ROLE_CHECKBOX);
            Rwidget_set_accessible_checked(tile, state == 2 ? 1 : 0);
            if (state == 2) Rwidget_set_class(tile, "row-chosen");
            captain_rows_.push_back({tile, toggle, false});
        }
        Rwidget_set_tooltip(tile, role.does);
        Rwidget_set_accessible_name(tile, (std::string(role.title) + ", " + role.craft + (state == 1 ? ", always in the crew" : state == 2 ? ", added" : "")).c_str());
        const auto row = box(tile, false, 12.0f);
        Rwidget_set_hit_testable(row, R_FALSE);
        Rslot_set_halign(row, R_HALIGN_FILL);
        Rslot_set_valign(row, R_VALIGN_CENTER);
        const auto avatar = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(avatar, 40.0f, 40.0f);
        Rborder_set_corner_radius(avatar, 20, 20, 20, 20);
        Rslot_set_valign(avatar, R_VALIGN_CENTER);
        Rwidget_set_color_role(avatar, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
        Rborder_set_outline_role(avatar, 1, kTints[tint % 4], 1.0f);
        const auto letters = label(avatar, initials(role.title), nullptr, 14.0f);
        Rlabel_set_font(letters, display_font());
        Rslot_set_halign(letters, R_HALIGN_CENTER);
        Rwidget_set_color_role(letters, R_COLOR_TEXT, kTints[tint % 4], 1.0f);
        const auto words = box(row, true, 2.0f);
        Rslot_set_fill(words, 1.0f);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        Rlabel_set_ellipsis(label(words, role.title, nullptr, 14.0f), R_TRUE);
        Rlabel_set_ellipsis(label(words, role.craft, "muted", 12.0f), R_TRUE);
        const auto tag = label(row, state == 1 ? "Always" : state == 2 ? "Added" : "Add", state ? nullptr : "muted", 12.0f);
        if (state) Rwidget_set_color_role(tag, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    };
    section("In the crew · " + std::to_string(3 + added.size()) + " of 5");
    const auto in = Rwidget_add_child(body, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(in, 3);
    Rpanel_set_spacing(in, 10.0f);
    int tint = 0;
    for (const auto& name : studio_core_crew()) member(in, *studio_role(name), tint++, 1);
    for (const auto& name : added) if (const auto* role = studio_role(name)) member(in, *role, tint++, 2);
    section("On call");
    const auto call = Rwidget_add_child(body, Rwidget_create(R_WIDGET_UNIFORM_GRID));
    Runiform_grid_set_columns(call, 3);
    Rpanel_set_spacing(call, 10.0f);
    for (const auto& role : studio_crew()) {
        const std::string name = role.name;
        const auto& core = studio_core_crew();
        if (std::find(core.begin(), core.end(), name) != core.end() || std::find(added.begin(), added.end(), name) != added.end()) continue;
        member(call, role, tint++, 0);
    }
}

// ---- 5 · Feel -------------------------------------------------------------------------------------

void App::render_game_feel(Rid body) {
    auto& made = new_project_;
    auto& studio = made.studio;
    const auto columns = box(body, false, 24.0f);
    const auto left = box(columns, true, 12.0f);
    Rslot_set_fill(left, 1.0f);
    Rlabel_set_font(label(left, "The feel", "title display", 26.0f), display_font());
    // The preview, its curve and its numbers follow a slider without a rebuild.
    const auto refresh = [this] {
        if (Rwidget_is_valid(game_preview_)) Rwidget_invalidate(game_preview_);
        if (Rwidget_is_valid(game_curve_)) Rwidget_invalidate(game_curve_);
        if (Rwidget_is_valid(game_numbers_)) {
            std::string words;
            for (const auto& value : studio_feel_values(new_project_.studio)) {
                if (value.name == "jump_buffer_ms" || value.name == "enemy_speed") continue;
                words += (words.empty() ? "" : "   ") + value.name + " " + tuning_words(value, value.value);
            }
            Rlabel_set_text(game_numbers_, words.c_str());
        }
    };
    const auto dial = [&](const char* name, const char* note, const char* low, const char* high, float value, int which) {
        const auto block = card(left, 14.0f);
        Rslot_set_halign(block, R_HALIGN_FILL);
        const auto inner = box(block, true, 6.0f);
        const auto head = box(inner, false, 10.0f);
        label(head, name, nullptr, 15.0f);
        const auto said = label(head, which == 0 ? studio_feeling_words(value) : studio_difficulty_words(value), "muted", 13.0f);
        Rslot_set_fill(said, 1.0f);
        label(head, note, "muted", 12.0f);
        const auto slider = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_SLIDER));
        Rslot_set_halign(slider, R_HALIGN_FILL);
        Rslider_set_range(slider, 0.0f, 1.0f);
        Rslider_set_step(slider, 0.05f);
        Rslider_set_value(slider, value);
        Rwidget_set_accessible_name(slider, name);
        Rwidget_set_user_handle(slider, reinterpret_cast<void*>(static_cast<std::uintptr_t>(which + 1)));
        Rwidget_set_user_handle(said, reinterpret_cast<void*>(static_cast<std::uintptr_t>(slider)));
        game_feel_words_[which] = said;
        Rslider_set_changed_callback(slider, [](Rid sender, float value, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto which = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender))) - 1;
            auto& studio = app.new_project_.studio;
            (which == 0 ? studio.feeling : studio.difficulty) = value;
            if (Rwidget_is_valid(app.game_feel_words_[which])) Rlabel_set_text(app.game_feel_words_[which], (which == 0 ? studio_feeling_words(value) : studio_difficulty_words(value)).c_str());
            if (app.game_feel_refresh_) app.game_feel_refresh_();
        }, this);
        const auto ends = box(inner, false, 0.0f);
        Rslot_set_halign(ends, R_HALIGN_FILL);
        Rslot_set_fill(label(ends, low, "muted", 12.0f), 1.0f);
        label(ends, high, "muted", 12.0f);
    };
    game_feel_refresh_ = refresh;
    dial("Feeling", "what it should feel like", "Calm", "Tense", studio.feeling, 0);
    dial("Difficulty", "how a try ends, and how soon", "Gentle", "Demanding", studio.difficulty, 1);
    const auto choose = [&](const char* name, const char* note, const char* const* items, int count, int& value) {
        const auto block = card(left, 14.0f);
        Rslot_set_halign(block, R_HALIGN_FILL);
        const auto inner = box(block, true, 8.0f);
        const auto head = box(inner, false, 10.0f);
        label(head, name, nullptr, 15.0f);
        if (note) label(head, note, "muted", 12.0f);
        const auto row = box(inner, false, 4.0f);
        Rwidget_set_accessible_name(row, name);
        for (int i = 0; i < count; ++i) {
            int* target = &value;
            const auto button = captain_button(items[i], controls::Button::Flat, [this, target, i] { *target = i; render_captain(); });
            Rwidget_add_child(row, button);
            controls::set_segment(button, value == i);
        }
        return inner;
    };
    choose("Session", "one sitting", kStudioSessions, 4, studio.session);
    const auto look = choose("Look", "seeds the style lock", kStudioLooks, 4, studio.look);
    const auto palettes = Rwidget_add_child(look, Rwidget_create(R_WIDGET_WRAP_BOX));
    Rpanel_set_spacing(palettes, 8.0f);
    Rwidget_set_accessible_name(palettes, "Palette");
    for (size_t p = 0; p < studio_palettes().size(); ++p) {
        const auto& palette = studio_palettes()[p];
        const auto button = captain_button("", p == static_cast<size_t>(studio.palette) ? controls::Button::Secondary : controls::Button::Quiet, [this, p] {
            new_project_.studio.palette = static_cast<int>(p);
            render_captain();
        }, palette.name);
        Rwidget_add_child(palettes, button);
        Rwidget_set_accessible_name(button, (std::string("Palette ") + palette.name).c_str());
        if (p == static_cast<size_t>(studio.palette)) Rwidget_set_class(button, "row-chosen");
        const auto row = box(button, false, 3.0f);
        Rwidget_set_hit_testable(row, R_FALSE);
        for (const char* colour : palette.hex) {
            const auto swatch = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
            Rwidget_set_size(swatch, 16.0f, 16.0f);
            Rborder_set_corner_radius(swatch, 4, 4, 4, 4);
            Rslot_set_valign(swatch, R_VALIGN_CENTER);
            // (the game's own colours, from its palette: not the theme's, so no role)
            const auto [red, green, blue, alpha] = hex(colour);
            Rwidget_set_color(swatch, R_COLOR_PANEL, red, green, blue, alpha);
        }
        Rslot_set_padding(label(row, palette.name, nullptr, 12.0f), 6, 0, 0, 0);
    }

    // The preview: the genre in the chosen palette, the jump this feel gives, its first numbers.
    const auto right = box(columns, true, 10.0f);
    Rwidget_set_size(right, 380.0f, -1.0f);
    game_preview_ = Rwidget_add_child(right, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(game_preview_, -1.0f, 200.0f);
    Rslot_set_halign(game_preview_, R_HALIGN_FILL);
    Rwidget_set_accessible_name(game_preview_, "A preview of the game, in its palette");
    Rcustom_set_paint_callback(game_preview_, [](Rid, RPainter* painter, float width, float height, void* user) {
        const auto& studio = static_cast<App*>(user)->new_project_.studio;
        paint_scene(painter, width, height, studio.genre, palette_ink(studio_palettes()[static_cast<size_t>(std::clamp(studio.palette, 0, 3))]));
    }, this);
    game_curve_ = Rwidget_add_child(right, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(game_curve_, -1.0f, 120.0f);
    Rslot_set_halign(game_curve_, R_HALIGN_FILL);
    Rwidget_set_accessible_name(game_curve_, "The jump this feel gives, against a plain arc");
    Rcustom_set_paint_callback(game_curve_, [](Rid, RPainter* painter, float width, float height, void* user) {
        paint_curve(painter, width, height, static_cast<App*>(user)->new_project_.studio);
    }, this);
    game_numbers_ = label(right, "", "data", 12.0f, true);
    Rlabel_set_font(game_numbers_, Rfont_get_monospace());
    refresh();
    label(right, "These become the first numbers of the feel dial, in tuning.json, and the palette the first style lock. You turn them later while you play.", "muted", 13.0f, true);
}

} // namespace stellar
