// The moments a run hands back to the person: a question over the composer with the answers that fit it,
// a failure as one card that says what happened and what can be done, and, while it works, its last steps
// in the page (src/core/handback.hpp reads the words; the composer's strip keeps the state and the clock).
#include "app.hpp"
#include "controls.hpp"
#include "handback.hpp"

#include <algorithm>
#include <string>

namespace stellar {
namespace {

constexpr int kLiveSteps = 3;   // shown while a run works; the rest wait under its count

void show(Rid widget, bool on) {
    if ((Rwidget_get_visibility(widget) == R_VISIBLE) != on) Rwidget_set_visibility(widget, on ? R_VISIBLE : R_COLLAPSED);
}

} // namespace

// ---- It asks something ------------------------------------------------------------------------

// Once a frame: the question of the chat on screen, while nothing runs and it was not set aside.
void App::refresh_question() {
    const auto row = id("chat.ask.row");
    const bool idle = !lead_process_->running() && !encore_.on;
    const auto mark = std::to_string(thread_messages_.size()) + current_thread_id_ + (question_settled_ ? "s" : "") + (idle ? "i" : "");
    if (mark == question_mark_) return;
    question_mark_ = mark;
    question_ = idle && !question_settled_ ? chat_question(thread_messages_) : AgentQuestion{};
    const bool on = !question_.text.empty();
    if ((Rwidget_get_visibility(row) == R_VISIBLE) != on) {
        keep_chat_end();
        show(row, on);
    }
    // The turn's own line: it says done only when nothing waits, and again once it was answered.
    const auto dress = [this](const TurnWidgets& turn, const ThreadRunClose& close, bool asks) {
        if (!Rwidget_is_valid(turn.figures)) return;
        apply_turn_figures(turn, close);
        const auto sign = Rwidget_get_child(Rwidget_get_parent(turn.figures), 0);
        if (!Rwidget_is_valid(sign) || Rwidget_get_type(sign) != R_WIDGET_IMAGE || close.stopped) return;
        Rimage_set_texture(sign, icon_texture(asks ? "mention" : "check"));
        Rimage_set_tint_role(sign, asks ? R_COLOR_WARNING : R_COLOR_SUCCESS, 1.0f);
    };
    if (on && latest_turn_index_valid()) {
        asked_turn_ = latest_turn_;
        asked_close_ = thread_messages_[latest_close_index_].close;
        dress(asked_turn_, asked_close_, true);
    } else if (!on) {
        dress(asked_turn_, asked_close_, false);
        asked_turn_ = {};
    }
    if (!on) return;
    Rlabel_set_text(id("chat.ask.text"), question_.text.c_str());
    const auto answers = id("chat.ask.answers");
    while (Rwidget_get_child_count(answers) > 0) Rwidget_destroy(Rwidget_get_child(answers, 0));
    question_answers_.clear();
    const auto add = [&](const std::string& words, const std::string& said, bool main, const char* tip) {
        const auto button = Rwidget_add_child(answers, controls::button(words.c_str(), main ? controls::Button::Primary : controls::Button::Secondary));
        Rwidget_set_tooltip(button, tip);
        question_answers_.push_back(said);
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(question_answers_.size()));
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (at > 0 && at <= app.question_answers_.size()) app.encore_pending_.push_back([&app, said = app.question_answers_[at - 1]] { app.answer_question(said); });
        }, this);
    };
    for (const auto& choice : question_.choices) add(choice, choice, false, "Send this answer");
    if (question_.yes_no) {
        add(question_.yes, question_.yes, true, "Send this answer");
        add(question_.no, "", false, "Leave it as it is; nothing is sent");
    } else add("Answer later", "", false, "Set it aside; nothing is sent");
}

bool App::latest_turn_index_valid() const {
    return latest_close_index_ < thread_messages_.size() && thread_messages_[latest_close_index_].has_close && Rwidget_is_valid(latest_turn_.figures);
}

void App::answer_question(const std::string& said) {
    if (!said.empty()) { send_words(said); return; }
    question_settled_ = true;
    question_mark_.clear();
    save_thread();
    Rwidget_focus(id("composer"));
}

// A chat of the list waits for an answer.
bool App::thread_asks(const ConversationThread& thread) const {
    if (thread.id == current_thread_id_) return !question_settled_ && !lead_process_->running() && !chat_question(thread_messages_).text.empty();
    return !thread.settled && !thread.failed && !chat_question(thread.messages).text.empty();
}

// ---- It failed -----------------------------------------------------------------------------------

void App::add_trouble_card(Rid box, const std::string& error) {
    const auto trouble = run_trouble(error, harness_);
    const auto frame = Rwidget_add_child(box, Rwidget_create(R_WIDGET_BORDER));
    Rborder_set_padding(frame, 16, 14, 16, 14);
    Rborder_set_corner_radius(frame, 12, 12, 12, 12);
    Rwidget_set_color_role(frame, R_COLOR_PANEL, R_COLOR_DANGER, 0.06f);
    Rborder_set_outline_role(frame, 1, R_COLOR_DANGER, 0.35f);
    Rslot_set_halign(frame, R_HALIGN_FILL);
    const auto column = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(column, 6);
    const auto head = Rwidget_add_child(column, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(head, 8);
    const auto sign = Rwidget_add_child(head, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(sign, 16, 16);
    Rimage_set_texture(sign, icon_texture("alert"));
    Rimage_set_tint_role(sign, R_COLOR_DANGER, 1.0f);
    Rwidget_set_accessible_hidden(sign, R_TRUE);
    Rslot_set_valign(sign, R_VALIGN_CENTER);
    const auto text = [&](Rid parent, const std::string& words, const char* style, float size) {
        const auto item = Rwidget_add_child(parent, Rlabel_create(words.c_str()));
        Rlabel_set_text_size(item, size);
        Rlabel_set_wrap(item, R_TRUE);
        if (style) Rwidget_set_class(item, style);
        return item;
    };
    Rslot_set_fill(text(head, trouble.title, "title", 15), 1);
    const auto help = text(column, trouble.help, nullptr, 13);
    Rlabel_set_markdown(help, R_TRUE);
    // What the tool itself said, when the words above are Stellar's reading of it.
    auto said = error;
    while (!said.empty() && std::isspace(static_cast<unsigned char>(said.back()))) said.pop_back();
    if (!said.empty()) {
        const auto raw = text(column, said.size() > 600 ? said.substr(0, 600) + "…" : said, "muted", 12);
        Rlabel_set_font(raw, Rfont_get_monospace());
        Rlabel_set_selectable(raw, R_TRUE);
        Rslot_set_padding(raw, 0, 2, 0, 0);
    }
    const auto row = Rwidget_add_child(column, Rwidget_create(R_WIDGET_WRAP_BOX));
    Rpanel_set_spacing(row, 8);
    Rslot_set_padding(row, 0, 6, 0, 0);
    trouble_rows_.push_back(row);
    const auto act = [&](const char* words, const char* action, bool main, const char* tip) {
        const auto button = Rwidget_add_child(row, controls::button(words, main ? controls::Button::Primary : controls::Button::Secondary));
        Rwidget_set_action(button, action);
        Rwidget_set_tooltip(button, tip);
    };
    const bool again = !last_prompt_.empty();
    switch (trouble.way) {
    case RunTrouble::Way::SignIn: act("Copy the command", "trouble.command", true, trouble.command.c_str()); trouble_command_ = trouble.command; break;
    case RunTrouble::Way::OtherAgent: act("Choose another agent or model", "run.setup.toggle", true, "Opens the run setup"); break;
    case RunTrouble::Way::NewChat: act("Start a new chat", "thread.new", true, "This one stays in the list"); break;
    default: break;
    }
    if (again) act("Try again", "run.retry", trouble.way == RunTrouble::Way::Retry, "Send the same prompt again");
    act("Copy the details", "trouble.copy", false, "Copy what the agent's program said");
    trouble_details_ = error;
}

bool App::handback_action(const std::string& name) {
    if (name == "trouble.command") Rclipboard_set_text(trouble_command_.c_str()), set_status("Copied · " + trouble_command_ + " · run it in a terminal, then try again");
    else if (name == "trouble.copy") Rclipboard_set_text(trouble_details_.c_str()), set_status("The details are on the clipboard");
    else if (name == "proposal.source") show_proposal_source(Rswitcher_get_index(id("proposal.views")) == 0);
    else return false;
    return true;
}

// ---- It works -------------------------------------------------------------------------------------

// The last steps stay open while the run works. Pressing the count shows them all, or none.
void App::trim_live_steps() {
    if (!activity_live_ || !Rwidget_is_valid(activity_rows_)) return;
    int steps = 0;
    for (int i = Rwidget_get_child_count(activity_rows_) - 1; i >= 0; --i) {
        const auto row = Rwidget_get_child(activity_rows_, i);
        show(row, steps < kLiveSteps);   // (a failure's words stand under its step: they go with it)
        if (Rwidget_get_type(row) == R_WIDGET_HBOX) ++steps;
    }
}

void App::end_live_steps(bool fold) {
    if (!activity_live_) return;
    activity_live_ = false;
    if (Rwidget_is_valid(activity_rows_)) for (int i = 0; i < Rwidget_get_child_count(activity_rows_); ++i) show(Rwidget_get_child(activity_rows_, i), true);
    if (fold && Rwidget_is_valid(activity_expander_)) Rexpander_set_expanded(activity_expander_, R_FALSE);
}

// ---- A short window --------------------------------------------------------------------------------

void App::fold_places() {
    float x = 0, y = 0, width = 0, height = 0;
    Rwidget_get_rect(id("left.sidebar"), &x, &y, &width, &height);
    if (height < 2.0f) return;
    const bool folded = !folded_places_.empty();
    // (the studio's places are only a game's: out of their own group they say so themselves)
    if (folded) for (const char* name : {"nav.stage", "nav.sprites", "nav.music"}) show(id(name), project_store_.game);
    // (a margin between the two, so a window dragged by its edge does not flicker)
    if (folded ? height < 660.0f : height >= 620.0f) return;
    static const char* const places[] = {"nav.stage", "nav.sprites", "nav.music", "nav.chat", "nav.workflows", "nav.compare", "nav.canvas", "nav.files",
                                         "nav.review", "nav.knowledge", "nav.agents", "nav.worktrees", "nav.more", "nav.remote"};
    const auto dress = [](Rid button, bool sign) {
        const auto label = Rwidget_get_child(Rwidget_get_child(button, 0), 1);
        if (Rwidget_is_valid(label)) {
            show(label, !sign);
            if (sign) Rwidget_set_accessible_name(button, Rlabel_get_text(label));
        }
        Rwidget_set_size(button, sign ? 34.0f : -1.0f, 32.0f);
    };
    const auto row = id("nav.row");
    if (!folded) {
        for (const char* name : places) {
            const auto button = id(name), parent = Rwidget_get_parent(button);
            int at = 0;
            while (at < Rwidget_get_child_count(parent) && Rwidget_get_child(parent, at) != button) ++at;
            folded_places_.push_back({button, parent, at});
        }
        for (const auto& one : folded_places_) Rwidget_add_child(row, one.button), dress(one.button, true);
    } else {
        // Back where each was: the lowest place first, so every index holds.
        for (const auto& one : folded_places_) Rwidget_insert_child(one.parent, one.button, one.index), Rslot_set_halign(one.button, R_HALIGN_FILL), dress(one.button, false);
        folded_places_.clear();
        for (const char* name : {"nav.stage", "nav.sprites", "nav.music"}) show(id(name), true);
    }
    const bool now = !folded;
    show(row, now);
    show(id("nav.workspace.title"), !now);
    show(id("nav.game.title"), !now);
    show(id("nav.work.title"), !now && !project_store_.game);
}

} // namespace stellar
