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
    const auto rows = id("proposal.cards"), detail = id("proposal.detail");
    Rwidget_clear_children(rows);
    Rwidget_clear_children(detail);
    if (!proposal_) return;
    const auto notes = proposal_->edits.size(), memories = proposal_->graph.size();
    std::string count = notes ? std::to_string(notes) + (notes == 1 ? " note" : " notes") : std::string();
    if (memories) count += (count.empty() ? "" : " and ") + std::to_string(memories) + (memories == 1 ? " memory" : " memories");
    Rlabel_set_text(id("proposal.current.files"), (count + " for every agent of this project · skip what is wrong or not worth keeping").c_str());
    Rbutton_set_text(id("proposal.accept"), notes + memories == 1 ? "Keep it" : ("Keep all " + std::to_string(notes + memories)).c_str());
    // What the run said about them: a few lines, and the whole of it when asked.
    const bool is_long = proposal_->summary.size() > 300;
    Rlabel_set_text(id("proposal.current.title"), (is_long && !proposal_said_open_ ? cut(proposal_->summary, 280) : proposal_->summary).c_str());
    Rwidget_set_visibility(id("proposal.said"), proposal_->summary.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("proposal.said.more"), is_long ? R_VISIBLE : R_COLLAPSED);
    Rbutton_set_text(id("proposal.said.more"), proposal_said_open_ ? "Less" : "Read all");
    Rbutton_set_clicked_callback(id("proposal.said.more"), [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        app.encore_pending_.push_back([&app] { app.proposal_said_open_ = !app.proposal_said_open_; app.build_proposal_cards(); });
    }, this);
    // The one open: the one chosen, or the first when that one has gone.
    if (proposal_pick_note_ && proposal_pick_ >= notes) proposal_pick_note_ = notes > 0, proposal_pick_ = notes > 0 ? notes - 1 : 0;
    if (!proposal_pick_note_ && proposal_pick_ >= memories) proposal_pick_note_ = notes > 0, proposal_pick_ = proposal_pick_note_ ? 0 : (memories ? memories - 1 : 0);
    if (!proposal_pick_note_ && memories == 0) proposal_pick_note_ = true, proposal_pick_ = 0;
    const auto title_of = [&](bool note, size_t index) {
        if (note) return proposal_->edits[index].path;
        const auto& one = proposal_->graph[index];
        return one.kind == GraphOpKind::Relate ? one.source_id + " \xE2\x86\x92 " + one.target_id : one.name.empty() ? one.id : one.name;
    };
    const auto kind_of = [&](bool note, size_t index) -> std::string {
        if (!note) return kind_words(proposal_->graph[index]);
        const auto& edit = proposal_->edits[index];
        return edit.before.empty() ? "A new note" : edit.after.empty() ? "A note to remove" : "A note, changed";
    };
    const auto heading = [&](const std::string& said, bool first) {
        const auto label = Rwidget_add_child(rows, Rlabel_create(said.c_str()));
        Rwidget_set_class(label, "section");
        Rslot_set_padding(label, 4, first ? 0 : 12, 0, 4);
    };
    const auto row = [&](bool note, size_t index) {
        const bool chosen = note == proposal_pick_note_ && index == proposal_pick_;
        const auto button = Rwidget_add_child(rows, controls::row_button(48.0f, 10.0f, chosen));
        Rwidget_set_metric(button, R_METRIC_CORNER_RADIUS, 10.0f);
        const auto title = title_of(note, index);
        Rwidget_set_tooltip(button, title.c_str());
        Rwidget_set_accessible_name(button, (kind_of(note, index) + ": " + title).c_str());
        const auto lines = Rwidget_add_child(button, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(lines, 1);
        Rwidget_set_hit_testable(lines, R_FALSE);
        Rslot_set_halign(lines, R_HALIGN_FILL);
        Rslot_set_valign(lines, R_VALIGN_CENTER);
        const auto kind = words(lines, kind_of(note, index), "muted", 11.5f);
        Rlabel_set_wrap(kind, R_FALSE);
        const auto name = words(lines, title, nullptr, 13.5f);
        Rlabel_set_wrap(name, R_FALSE);
        Rlabel_set_ellipsis(name, R_TRUE);
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(index * 2 + (note ? 1 : 0)));
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            app.encore_pending_.push_back([&app, at] {
                app.proposal_pick_note_ = at % 2 == 1;
                app.proposal_pick_ = at / 2;
                app.build_proposal_cards();
                Rscroll_box_set_offset(app.id("proposal.preview.scroll"), 0.0f, 0.0f);
            });
        }, this);
    };
    if (notes) heading("Notes \xC2\xB7 " + std::to_string(notes), true);
    for (size_t index = 0; index < notes; ++index) row(true, index);
    if (memories) heading("Memories \xC2\xB7 " + std::to_string(memories), notes == 0);
    for (size_t index = 0; index < memories; ++index) row(false, index);

    // The one chosen, whole: what it is, its name, Keep and Skip beside it, then its words.
    const bool note = proposal_pick_note_;
    const size_t index = proposal_pick_;
    const auto title = title_of(note, index);
    const auto head = Rwidget_add_child(detail, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(head, 8);
    const auto names = Rwidget_add_child(head, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(names, 2);
    Rslot_set_fill(names, 1);
    Rslot_set_valign(names, R_VALIGN_CENTER);
    words(names, kind_of(note, index), "muted", 12);
    words(names, title, "title", 18);
    const auto act = [&](const char* sign, const char* said, const std::string& tip, controls::Button look, bool keep) {
        const auto button = Rwidget_add_child(head, controls::button("", look));
        Rwidget_set_size(button, -1.0f, 32.0f);
        Rslot_set_valign(button, R_VALIGN_CENTER);
        moving_face(button, std::string("proposal.") + said, sign, said, 16.0f);
        Rwidget_set_tooltip(button, tip.c_str());
        Rwidget_set_accessible_name(button, (std::string(said) + " " + title).c_str());
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(index * 2 + (note ? 1 : 0)));
        if (keep) Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            app.encore_pending_.push_back([&app, at] { app.keep_proposal_item(at % 2 == 1, at / 2); });
        }, this);
        else Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            app.encore_pending_.push_back([&app, at] { app.skip_proposal_item(at % 2 == 1, at / 2); });
        }, this);
    };
    act("close", "Skip", "Skip: leave this one out; the others stay", controls::Button::Flat, false);
    // (with one left, the head's "Keep it" is this button)
    if (notes + memories > 1) act("keep", "Keep", "Keep: remember this one now; the others still wait", controls::Button::Secondary, true);
    Rwidget_add_child(detail, Rwidget_create(R_WIDGET_SEPARATOR));
    if (note) {
        const auto& edit = proposal_->edits[index];
        words(detail, edit.after.empty() ? "This note would be removed." : cut(edit.after, 12000), edit.after.empty() ? "muted" : nullptr, 13.5f, !edit.after.empty());
    } else {
        const auto& one = proposal_->graph[index];
        const auto said = [&](const char* key) { const auto found = one.properties.find(key); return found == one.properties.end() ? std::string() : found->second; };
        std::string why;
        for (const char* key : {"rationale", "summary", "description", "reason", "detail"}) if (why.empty()) why = said(key);
        words(detail, why.empty() ? "It says no more than its name." : cut(why, 4000), why.empty() ? "muted" : nullptr, 13.5f, !why.empty());
        std::string foot;
        if (const auto area = said("area"); !area.empty()) foot = "About " + area;
        if (one.confidence < 0.75) foot += std::string(foot.empty() ? "" : " \xC2\xB7 ") + "the agent is not sure";
        if (!foot.empty()) words(detail, foot, "muted", 12);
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
    // (an icon alone: in the accent while the written form is shown)
    moving_icons_["proposal.source"].accent = on;
    Rwidget_set_tooltip(id("proposal.source"), on ? "Back to what waits: the notes and memories, one at a time" : "As it will be written: the files and records exactly as they will be stored");
}

} // namespace stellar
