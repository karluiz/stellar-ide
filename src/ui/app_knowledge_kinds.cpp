// Knowledge's list speaks in signs: each record leads with the sign of its kind instead of the word
// ("decision", "run memory") that took the room its title needed, and a legend above the list names
// the kinds, counts them, and filters the list to one with a click. The kinds are the Universe's
// (universe_kind_of), so the list and the Universe say the same thing.
#include "app.hpp"

#include "universe.hpp"

#include <string>

namespace stellar {
namespace {

struct Kind { const char* name; const char* tip; const char* svg; };
// White on clear: the list and the legend tint them with their text.
constexpr Kind kKinds[] = {
    {"Decisions", "Decisions, conventions, constraints and rules: what was settled",
     R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#FFFFFF" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M6 21V3.8"/><path d="M6 4.4h11l-2.6 4 2.6 4H6"/></svg>)"},
    {"Facts", "What is known about the project",
     R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#FFFFFF" stroke-width="1.8" stroke-linecap="round"><circle cx="12" cy="12" r="8.6"/><path d="M12 11.2v5.2"/><circle cx="12" cy="7.9" r="0.4" fill="#FFFFFF"/></svg>)"},
    {"Files", "Modules, components, services and documents",
     R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#FFFFFF" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M7 3.4h6.8l4.2 4.2v13H7z"/><path d="M13.6 3.6v4.2h4.2"/></svg>)"},
    {"Runs", "Run memories: what a run did, kept for the next ones",
     R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#FFFFFF" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="8.6"/><path d="M12 7.4V12l3.2 2.1"/></svg>)"},
    {"Links", "How two records are tied: depends on, holds with, supersedes",
     R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#FFFFFF" stroke-width="1.8" stroke-linecap="round"><circle cx="6.4" cy="17.6" r="2.6"/><circle cx="17.6" cy="6.4" r="2.6"/><path d="M8.3 15.7l7.4-7.4"/></svg>)"},
};

} // namespace

int App::knowledge_kind(const GraphOperation& record) {
    if (record.kind != GraphOpKind::UpsertEntity) return 4;
    switch (universe_kind_of(record)) {
        case UniverseKind::Rule: return 0;
        case UniverseKind::Fact: return 1;
        case UniverseKind::File: return 2;
        case UniverseKind::Run: return 3;
    }
    return 1;
}

Rid App::knowledge_kind_icon(int kind) {
    if (kind < 0 || kind >= static_cast<int>(std::size(kKinds))) return R_INVALID_ID;
    const auto key = std::string("#knowledge-kind-") + std::to_string(kind);
    if (const auto found = icon_textures_.find(key); found != icon_textures_.end()) return found->second;
    const std::string svg = kKinds[kind].svg;
    return icon_textures_[key] = Rtexture_create_from_svg(svg.c_str(), svg.size(), 2.0f);
}

void App::setup_knowledge_kinds() {
    Rlist_view_set_item_icon_callback(id("knowledge.results"), [](Rid, int index, void* user) -> Rid {
        auto& app = *static_cast<App*>(user);
        if (index < 0 || index >= static_cast<int>(app.knowledge_row_kinds_.size())) return R_INVALID_ID;
        return app.knowledge_kind_icon(app.knowledge_row_kinds_[static_cast<size_t>(index)]);
    }, 15.0f, 0.7f, this);
}

// One chip a kind there is: its sign, its name and how many; the chosen one filters the list.
void App::refresh_knowledge_legend(const std::array<int, 5>& counts) {
    const auto legend = id("knowledge.legend");
    if (!Rwidget_is_valid(legend)) return;
    Rwidget_clear_children(legend);
    int kinds = 0;
    for (const int count : counts) kinds += count > 0 ? 1 : 0;
    // (one kind alone needs no legend, unless it is the filter that left it alone)
    Rwidget_set_visibility(legend, kinds > 1 || knowledge_kind_filter_ >= 0 ? R_VISIBLE : R_COLLAPSED);
    for (int kind = 0; kind < static_cast<int>(std::size(kKinds)); ++kind) {
        if (counts[static_cast<size_t>(kind)] == 0) continue;
        const bool chosen = knowledge_kind_filter_ == kind;
        const auto chip = Rwidget_add_child(legend, Rwidget_create(R_WIDGET_BUTTON));
        Rbutton_set_text(chip, "");
        Rwidget_set_class(chip, chosen ? "segment-chosen" : "quiet");
        Rwidget_set_size(chip, -1.0f, 28.0f);
        Rwidget_set_metric(chip, R_METRIC_CORNER_RADIUS, 14.0f);
        Rwidget_set_metric(chip, R_METRIC_PADDING_X, 10.0f);
        Rwidget_set_tooltip(chip, (std::string(kKinds[kind].tip) + (chosen ? " · click again to show every kind" : " · click to show only these")).c_str());
        const auto words = std::string(kKinds[kind].name) + ", " + std::to_string(counts[static_cast<size_t>(kind)]);
        Rwidget_set_accessible_name(chip, (words + (chosen ? ", showing only these" : "")).c_str());
        Rwidget_set_user_handle(chip, reinterpret_cast<void*>(static_cast<intptr_t>(kind + 1)));
        const auto row = Rwidget_add_child(chip, Rwidget_create(R_WIDGET_HBOX));
        Rwidget_set_hit_testable(row, R_FALSE);
        Rpanel_set_spacing(row, 6.0f);
        Rslot_set_valign(row, R_VALIGN_CENTER);
        const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(sign, 14.0f, 14.0f);
        Rimage_set_texture(sign, knowledge_kind_icon(kind));
        Rimage_set_tint_role(sign, chosen ? R_COLOR_TEXT : R_COLOR_TEXT_DISABLED, 1.0f);
        Rwidget_set_hit_testable(sign, R_FALSE);
        Rslot_set_valign(sign, R_VALIGN_CENTER);
        const auto name = Rwidget_add_child(row, Rlabel_create(kKinds[kind].name));
        Rwidget_set_hit_testable(name, R_FALSE);
        Rslot_set_valign(name, R_VALIGN_CENTER);
        const auto count = Rwidget_add_child(row, Rlabel_create(std::to_string(counts[static_cast<size_t>(kind)]).c_str()));
        Rwidget_set_class(count, "muted");
        Rwidget_set_hit_testable(count, R_FALSE);
        Rslot_set_valign(count, R_VALIGN_CENTER);
        Rbutton_set_clicked_callback(chip, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const int kind = static_cast<int>(reinterpret_cast<intptr_t>(Rwidget_get_user_handle(sender))) - 1;
            app.knowledge_kind_filter_ = app.knowledge_kind_filter_ == kind ? -1 : kind;
            app.encore_pending_.push_back([&app] { app.refresh_knowledge(); });   // (not from inside the chip's own click)
        }, this);
    }
}

} // namespace stellar
