// What a run wants remembered, to keep or leave out: a card for each note and each memory, in the words
// a person would use. Bookkeeping (status, evidence, ids, a high confidence) stays in "As it will be written".
#include "app.hpp"
#include "controls.hpp"

#include <algorithm>
#include <string>

namespace stellar {
namespace {

Rid words(Rid parent, const std::string& said, const char* style, float size, bool markdown = false) {
    const auto item = Rwidget_add_child(parent, Rlabel_create(said.c_str()));
    if (style) Rwidget_set_class(item, style);
    Rlabel_set_text_size(item, size);
    Rlabel_set_wrap(item, R_TRUE);
    if (markdown) Rlabel_set_markdown(item, R_TRUE);
    return item;
}

std::string cut(std::string text, size_t most) {
    if (text.size() <= most) return text;
    while (most > 0 && (static_cast<unsigned char>(text[most]) & 0xC0) == 0x80) --most;
    return text.substr(0, most) + "…";
}

const char* kind_words(const GraphOperation& one) {
    if (one.kind == GraphOpKind::Relate) return "A link";
    static const std::pair<const char*, const char*> kinds[] = {
        {"decision", "A decision"}, {"convention", "A habit of this project"}, {"episode", "What this chat did"}, {"module", "A part of the code"},
        {"feedback", "Your feedback"}, {"risk", "A risk"}, {"person", "A person"}, {"fact", "A fact"}};
    for (const auto& [kind, said] : kinds) if (one.entity_type == kind) return said;
    return "A fact";
}

} // namespace

void App::build_proposal_cards() {
    const auto rows = id("proposal.cards");
    Rwidget_clear_children(rows);
    if (!proposal_) return;
    const auto notes = proposal_->edits.size(), memories = proposal_->graph.size();
    std::string count = notes ? std::to_string(notes) + (notes == 1 ? " note" : " notes") : std::string();
    if (memories) count += (count.empty() ? "" : " and ") + std::to_string(memories) + (memories == 1 ? " memory" : " memories");
    Rlabel_set_text(id("proposal.current.files"), (count + " for every agent of this project. Skip what is wrong or not worth keeping.").c_str());
    Rbutton_set_text(id("proposal.accept"), notes + memories == 1 ? "Keep it" : ("Keep all " + std::to_string(notes + memories)).c_str());
    const auto card = [&](const std::string& kind, const std::string& title, bool note, size_t index) {
        const auto frame = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_padding(frame, 16, 12, 12, 14);
        Rborder_set_corner_radius(frame, 12, 12, 12, 12);
        Rwidget_set_color_role(frame, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
        Rborder_set_outline_role(frame, 1, R_COLOR_BORDER, 1.0f);
        Rslot_set_halign(frame, R_HALIGN_FILL);
        Rwidget_set_accessible_name(frame, (kind + ": " + title).c_str());
        const auto column = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(column, 4);
        const auto head = Rwidget_add_child(column, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(head, 12);
        const auto names = Rwidget_add_child(head, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(names, 2);
        Rslot_set_fill(names, 1);
        words(names, kind, "muted", 12);
        words(names, title, "title", 15);
        // (beside each other, so a card is decided where it is read; the foot decides what is left at once)
        if (notes + memories > 1) {
            const auto keep = Rwidget_add_child(head, controls::button("Keep", controls::Button::Secondary));
            Rslot_set_valign(keep, R_VALIGN_TOP);
            Rwidget_set_tooltip(keep, "Remember this one now; the others still wait");
            Rwidget_set_accessible_name(keep, ("Keep " + title).c_str());
            Rwidget_set_user_handle(keep, reinterpret_cast<void*>(index * 2 + (note ? 1 : 0)));
            Rbutton_set_clicked_callback(keep, [](Rid sender, void* user) {
                auto& app = *static_cast<App*>(user);
                const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
                app.encore_pending_.push_back([&app, at] { app.keep_proposal_item(at % 2 == 1, at / 2); });
            }, this);
        }
        const auto skip = Rwidget_add_child(head, controls::button("Skip", controls::Button::Flat));
        Rslot_set_valign(skip, R_VALIGN_TOP);
        Rwidget_set_tooltip(skip, "Leave this one out; the others stay");
        Rwidget_set_accessible_name(skip, ("Skip " + title).c_str());
        Rwidget_set_user_handle(skip, reinterpret_cast<void*>(index * 2 + (note ? 1 : 0)));
        Rbutton_set_clicked_callback(skip, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            app.encore_pending_.push_back([&app, at] { app.skip_proposal_item(at % 2 == 1, at / 2); });
        }, this);
        return column;
    };
    for (size_t index = 0; index < notes; ++index) {
        const auto& edit = proposal_->edits[index];
        const auto column = card(edit.before.empty() ? "A new note" : edit.after.empty() ? "A note to remove" : "A note, changed", edit.path, true, index);
        if (!edit.after.empty()) words(column, cut(edit.after, 900), nullptr, 13, true);
    }
    for (size_t index = 0; index < memories; ++index) {
        const auto& one = proposal_->graph[index];
        const bool relation = one.kind == GraphOpKind::Relate;
        const auto column = card(kind_words(one), relation ? one.source_id + " → " + one.target_id : one.name.empty() ? one.id : one.name, false, index);
        const auto said = [&](const char* key) { const auto found = one.properties.find(key); return found == one.properties.end() ? std::string() : found->second; };
        std::string why;
        for (const char* key : {"rationale", "summary", "description", "reason", "detail"}) if (why.empty()) why = said(key);
        if (!why.empty()) words(column, cut(why, 420), nullptr, 13, true);
        std::string foot;
        if (const auto area = said("area"); !area.empty()) foot = "About " + area;
        if (one.confidence < 0.75) foot += std::string(foot.empty() ? "" : " · ") + "the agent is not sure";
        if (!foot.empty()) words(column, foot, "muted", 12);
    }
}

void App::skip_proposal_item(bool note, size_t index) {
    if (!proposal_ || index >= (note ? proposal_->edits.size() : proposal_->graph.size())) return;
    if (proposal_->edits.size() + proposal_->graph.size() == 1) return discard_proposal();
    const auto before = *proposal_;
    const auto staged = workspace_.knowledge().staged();
    std::string gone;
    if (note) proposal_->edits.erase(proposal_->edits.begin() + static_cast<std::ptrdiff_t>(index));
    else {
        gone = proposal_->graph[index].kind == GraphOpKind::Relate ? std::string() : proposal_->graph[index].id;
        proposal_->graph.erase(proposal_->graph.begin() + static_cast<std::ptrdiff_t>(index));
        // (a link to what is left out would point at nothing)
        if (!gone.empty()) std::erase_if(proposal_->graph, [&](const auto& one) { return one.kind == GraphOpKind::Relate && (one.source_id == gone || one.target_id == gone); });
    }
    const auto write = [this](const std::vector<GraphOperation>& operations) {
        workspace_.knowledge().clear_staged();
        for (const auto& one : operations) workspace_.knowledge().stage(one);
    };
    try {
        write(proposal_->graph);
        // The revision the proposal was read at counts what is staged: it is read again.
        std::vector<std::pair<std::string, std::string>> edits;
        for (const auto& edit : proposal_->edits) edits.emplace_back(edit.path, edit.after);
        const auto summary = proposal_->summary;
        const auto graph = proposal_->graph;
        proposal_ = workspace_.validate_proposal(summary, edits, graph);
    } catch (const std::exception& error) {
        proposal_ = before;
        write(staged);
        return set_status(std::string("It could not be left out · ") + error.what());
    }
    refresh_proposal_bar();
    render_proposal();
    set_status("Left out · the others still wait for you");
    offer_undo("Put it back", [this, before, staged, write] {
        write(staged);
        proposal_ = before;
        refresh_proposal_bar();
        render_proposal();
    });
}

// One of them is written now; the rest wait as they were.
void App::keep_proposal_item(bool note, size_t index) {
    if (!proposal_ || index >= (note ? proposal_->edits.size() : proposal_->graph.size()) || !flush_autosave()) return;
    if (proposal_->edits.size() + proposal_->graph.size() == 1) return accept_proposal();
    WikiProposal kept{proposal_->summary, {}, {}, proposal_->graph_revision}, left{proposal_->summary, {}, {}, {}};
    const auto name = note ? proposal_->edits[index].path : proposal_->graph[index].name.empty() ? proposal_->graph[index].id : proposal_->graph[index].name;
    for (size_t i = 0; i < proposal_->edits.size(); ++i) (note && i == index ? kept : left).edits.push_back(proposal_->edits[i]);
    for (size_t i = 0; i < proposal_->graph.size(); ++i) {
        const auto& one = proposal_->graph[i];
        // (a link goes with the two things it joins, when they are waiting here too)
        const auto* link = !note && proposal_->graph[index].kind == GraphOpKind::Relate ? &proposal_->graph[index] : nullptr;
        const bool joined = link && one.kind != GraphOpKind::Relate && (one.id == link->source_id || one.id == link->target_id);
        ((!note && i == index) || joined ? kept : left).graph.push_back(one);
    }
    try {
        workspace_.apply_proposal(kept);
        workspace_.knowledge().clear_staged();
        for (const auto& one : left.graph) workspace_.knowledge().stage(one);
        std::vector<std::pair<std::string, std::string>> edits;
        for (const auto& edit : left.edits) edits.emplace_back(edit.path, edit.after);
        if (edits.empty() && left.graph.empty()) proposal_.reset();
        else proposal_ = workspace_.validate_proposal(left.summary, edits, left.graph);
    } catch (const std::exception& error) {
        return set_status(std::string("It could not be kept · ") + error.what());
    }
    notes_ = workspace_.wiki_notes();
    refresh_lists();
    refresh_knowledge();
    refresh_proposal_bar();
    update_run_close_actions();
    render_proposal();
    set_status("Kept · " + name + (proposal_ ? " · the others still wait for you" : ""));
}

void App::show_proposal_source(bool on) {
    Rswitcher_set_index(id("proposal.views"), on ? 1 : 0);
    Rbutton_set_text(id("proposal.source"), on ? "Back to the cards" : "As it will be written");
}

} // namespace stellar
