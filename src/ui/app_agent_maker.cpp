// The Captain writes an agent. A new agent, before it has words, asks what it is for; the Captain
// reads the workspace, asks at most once, and writes the definition where the person watches it
// come. On an agent that exists, "Ask the Captain" takes what should change and shows the lines
// that would. Nothing reaches the file until the person keeps it.
#include "app.hpp"
#include "controls.hpp"
#include "../core/agent_maker.hpp"

#include <algorithm>
#include <string>

namespace stellar {
namespace {

constexpr const char* kStarts[] = {
    "It reviews every pull request before it is merged and says what is wrong, with the file and the line.",
    "It finds the code that has no tests and writes the tests that are missing.",
    "It keeps the wiki current: after a change lands, it updates the notes that describe it.",
    "It reads each new issue, says how serious it is and which part of the code it belongs to.",
};
constexpr const char* kAsks[] = {
    "Tighten it: say the same in half the words",
    "Make it stricter",
    "Which of my skills fit it?",
    "Does it overlap with another agent?",
};

// The start of a long line, cut between characters, with the mark that says there is more.
std::string cut(const std::string& text, size_t bytes) {
    if (text.size() <= bytes) return text;
    size_t end = bytes;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
    return text.substr(0, end) + "…";
}

bool has_words(const char* text) {
    return text && std::string(text).find_first_not_of(" \t\n") != std::string::npos;
}

} // namespace

void App::setup_agent_maker() {
    maker_process_ = std::make_unique<HostedRun>(*core_);
    for (const char* name : {"agent.build.prompt", "agent.captain.prompt"}) {
        Rwidget_set_event_callback(id(name), [](Rid editor, const REvent* event, void* user) -> int {
            auto& app = *static_cast<App*>(user);
            if (event->type != R_EVENT_KEY_DOWN || (event->key != R_KEY_ENTER && event->key != R_KEY_KP_ENTER) || (event->modifiers & R_MOD_SHIFT)) return R_FALSE;
            const std::string said = Rtext_editor_get_text(editor);
            app.encore_pending_.push_back([&app, said] { app.agent_maker_say(said); });
            return R_TRUE;
        }, this);
    }
    render_agent_maker();
}

bool App::agent_maker_action(Rid sender, const std::string& name) {
    if (name == "agent.build.send" || name == "agent.captain.send") {
        if (maker_running_) agent_maker_stop();
        else agent_maker_say(Rtext_editor_get_text(id(name == "agent.build.send" ? "agent.build.prompt" : "agent.captain.prompt")));
    } else if (name == "agent.build.start") {
        for (int i = 0; i < static_cast<int>(std::size(kStarts)); ++i)
            if (sender == id(("agent.build.start." + std::to_string(i)).c_str())) {
                // A start is words to change, not an order: it goes in the box, with the caret after it.
                const auto box = id("agent.build.prompt");
                Rtext_editor_set_text(box, kStarts[i]);
                Rtext_editor_set_cursor(box, 0, static_cast<int>(std::string(kStarts[i]).size()));
                Rwidget_focus(box);
            }
    } else if (name == "agent.build.self") {
        if (current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size())) maker_own_.insert(agents_[static_cast<size_t>(current_agent_)].path.string());
        set_agent_card(false);
    } else if (name == "agent.captain.toggle") {
        open_agent_captain(Rwidget_get_visibility(id("agent.captain")) != R_VISIBLE);
    } else {
        return false;
    }
    return true;
}

void App::open_agent_captain(bool open) {
    if (open && (current_agent_ < 0 || current_agent_ >= static_cast<int>(agents_.size()))) {
        set_status("Open an agent first");
        return;
    }
    Rwidget_set_visibility(id("agent.captain"), open ? R_VISIBLE : R_COLLAPSED);
    if (open) {
        Rwidget_set_visibility(id("agent.docs"), R_COLLAPSED);   // one panel beside the definition
        render_agent_maker();
        Rwidget_focus(id("agent.captain.prompt"));
    }
}

// Another agent on the page: what was said about the last one stays with it and goes.
void App::agent_maker_opened() {
    const bool open = current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size());
    const auto path = open ? agents_[static_cast<size_t>(current_agent_)].path : std::filesystem::path();
    if (path == maker_agent_) return;
    agent_maker_stop();
    maker_agent_ = path;
    maker_talk_.clear();
    maker_draft_.clear();
    maker_before_.clear();
    maker_reply_ = {};
    maker_turn_ = {};
    maker_fresh_ = false;
    Rtext_editor_set_text(id("agent.build.prompt"), "");
    Rtext_editor_set_text(id("agent.captain.prompt"), "");
    if (!open) Rwidget_set_visibility(id("agent.captain"), R_COLLAPSED);
    render_agent_maker();
}

void App::agent_maker_stop() {
    if (!maker_running_) return;
    maker_process_->stop();
    maker_process_->drain();
    maker_running_ = false;
    maker_turn_.finished = true;
    maker_turn_.error = "Stopped before it finished.";
    maker_reply_ = {};
    render_agent_maker();
    refresh_agent_card(true);
}

void App::agent_maker_say(const std::string& asked) {
    const auto first = asked.find_first_not_of(" \t\n");
    if (first == std::string::npos || maker_running_) return;
    if (current_agent_ < 0 || current_agent_ >= static_cast<int>(agents_.size())) return;
    if (current_agent_modified_ && !save_agent(true)) return;
    const auto said = asked.substr(first, asked.find_last_not_of(" \t\n") - first + 1);
    const auto& agent = agents_[static_cast<size_t>(current_agent_)];
    const std::string on_file = Rtext_editor_get_text(id("agent.editor"));
    if (maker_talk_.empty()) maker_fresh_ = agent_blank(on_file);
    // A draft that waits is what "change something" means; else the definition on file.
    const std::string base = !maker_draft_.empty() ? maker_draft_ : on_file;
    maker_before_ = on_file;
    maker_draft_.clear();
    maker_talk_.push_back({false, said, {}});

    AgentMakerContext context;
    for (const auto& other : agents_) if (other.path != agent.path) context.agents.emplace_back(other.name, other.description);
    for (const auto& skill : workspace_skills(workspace_.root())) context.skills.emplace_back(skill.name, skill.description);
    context.name = agent.name;
    if (!agent_blank(base)) {
        context.current = with_attached_skills(base, {});
        context.attached = attached_skills(base);
    }
    RunOptions options;
    options.working_directory = workspace_.root();
    options.prompt = agent_maker_prompt(context, maker_talk_);
    options.read_only = true;
    options.harness = captain_harness();
    const auto& profile = profile_store_.data;
    const auto models = harness_models(options.harness), efforts = harness_efforts(options.harness);
    if (std::find(models.begin(), models.end(), profile.captain_model) != models.end()) options.model = profile.captain_model;
    if (std::find(efforts.begin(), efforts.end(), profile.captain_effort) != efforts.end()) options.effort = profile.captain_effort;
    maker_turn_ = {};
    maker_reply_ = {};
    maker_turn_.doing = "Reading the workspace…";
    std::string error;
    if (maker_process_->start(options, error)) maker_running_ = true;
    else {
        maker_turn_.finished = true;
        maker_turn_.error = "The Captain could not be reached: " + error;
    }
    Rtext_editor_set_text(id("agent.build.prompt"), "");
    Rtext_editor_set_text(id("agent.captain.prompt"), "");
    Rwidget_set_visibility(id("agent.docs"), R_COLLAPSED);
    Rwidget_set_visibility(id("agent.captain"), R_VISIBLE);
    render_agent_maker();
    refresh_agent_card(true);
}

void App::pump_agent_maker() {
    const bool open = current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size());
    paint_send("agentbuild", maker_running_ ? 3 : has_words(Rtext_editor_get_text(id("agent.build.prompt"))) ? 1 : 0, "Build with the Captain (Enter)", "Stop the Captain");
    paint_send("agentask", maker_running_ ? 3 : open && has_words(Rtext_editor_get_text(id("agent.captain.prompt"))) ? 1 : 0, "Ask the Captain (Enter)", "Stop the Captain");
    if (!maker_running_) return;
    const bool exited = !maker_process_->running();
    const auto events = maker_process_->drain();
    for (const auto& event : events) if (!maker_turn_.finished) handle_captain_event(event, maker_turn_, workspace_.root());
    if (exited && !maker_turn_.finished) {
        maker_turn_.finished = true;
        if (maker_turn_.text.empty() && maker_turn_.error.empty()) maker_turn_.error = "It ended without an answer.";
    }
    if (events.empty() && !maker_turn_.finished) return;
    maker_reply_ = agent_maker_reply(maker_turn_.text);
    if (!maker_turn_.finished) {
        Rlabel_set_text(id("agent.captain.state"), (maker_reply_.definition.empty() ? maker_turn_.doing : std::string("Writing the definition…")).c_str());
        if (!maker_reply_.definition.empty() && maker_fresh_) refresh_agent_card(true);
        return;
    }
    maker_running_ = false;
    if (!maker_turn_.error.empty() && !maker_reply_.complete && !maker_reply_.asks) {
        // (the state line says what went wrong; what was asked stays, to send again)
    } else if (maker_reply_.asks) {
        maker_turn_.error.clear();
        maker_talk_.push_back({true, maker_reply_.words, maker_reply_.options});
    } else if (maker_reply_.complete) {
        maker_turn_.error.clear();
        const auto have = workspace_skills(workspace_.root());
        const auto names = maker_reply_.names_skills ? maker_reply_.skills : attached_skills(maker_before_);
        std::vector<WorkspaceSkill> chosen;
        for (const auto& skill : have) if (std::find(names.begin(), names.end(), skill.name) != names.end()) chosen.push_back(skill);
        maker_draft_ = with_attached_skills(maker_reply_.definition, chosen);
        if (!maker_fresh_ && maker_draft_ == maker_before_) {
            maker_draft_.clear();
            maker_talk_.push_back({true, maker_reply_.words.empty() ? "Nothing needs to change for that." : maker_reply_.words + "\n\nThe definition stays as it is.", {}});
        } else {
            maker_talk_.push_back({true, maker_reply_.words.empty() ? "It is written." : maker_reply_.words, {}});
        }
    } else if (!maker_reply_.words.empty()) {
        maker_turn_.error.clear();
        maker_talk_.push_back({true, maker_reply_.words, {}});   // it answered in words: a question about the agent
    } else {
        maker_turn_.error = "It ended without a definition. Say it again, or with more of what you want.";
    }
    maker_reply_ = {};
    render_agent_maker();
    refresh_agent_card(true);
}

// What the card shows in place of the file: 1 a new agent's definition, coming or whole; 2 a change that waits.
int App::agent_maker_shows(std::string& text) const {
    if (current_agent_ < 0 || current_agent_ >= static_cast<int>(agents_.size()) || agents_[static_cast<size_t>(current_agent_)].path != maker_agent_) return 0;
    if (!maker_draft_.empty()) {
        text = maker_draft_;
        return maker_fresh_ ? 1 : 2;
    }
    if (maker_running_ && maker_fresh_ && !maker_reply_.definition.empty()) {
        text = maker_reply_.definition;
        return 1;
    }
    return 0;
}

bool App::agent_maker_asks() const {
    return current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size()) && agents_[static_cast<size_t>(current_agent_)].path == maker_agent_ &&
           maker_talk_.empty() && !maker_own_.count(maker_agent_.string());
}

// The draft becomes the agent. A new one takes the name the Captain gave it, when that name is free.
void App::agent_maker_take(bool by_hand) {
    if (maker_draft_.empty() || current_agent_ < 0 || current_agent_ >= static_cast<int>(agents_.size())) return;
    const auto draft = maker_draft_;
    const bool fresh = maker_fresh_;
    const auto old = agents_[static_cast<size_t>(current_agent_)];
    maker_draft_.clear();
    maker_fresh_ = false;
    try {
        const auto name = agent_definition_name(draft);
        const bool rename = fresh && !name.empty() && name != old.path.stem().string() && old.path.stem() != "orchestrator" && old.path.stem() != "code-reviewer" && old.path.stem() != "wiki-curator" &&
                            !std::filesystem::exists(workspace_.agents_root() / (name + ".md"));
        if (rename) {
            const auto made = workspace_.create_agent(name);
            workspace_.save_agent(made, draft);
            workspace_.delete_agent(old.path);
            recovery_store_.clear_editor("agent", old.path);
            current_agent_modified_ = false;
            agent_autosave_pending_ = false;
            agents_ = workspace_.agents();
            refresh_lists();
            const auto found = std::find_if(agents_.begin(), agents_.end(), [&](const auto& one) { return one.path == made.path; });
            maker_agent_ = made.path;   // what was said goes with it under its new name
            current_agent_ = -1;
            if (found != agents_.end()) open_agent(static_cast<int>(found - agents_.begin()));
            schedule_watch();
        } else {
            loading_agent_ = true;
            Rtext_editor_set_text(id("agent.editor"), draft.c_str());
            loading_agent_ = false;
            current_agent_modified_ = true;
            if (!save_agent(false)) return;
        }
        set_status(fresh ? "Kept · the next run can hand it work" : "Changed · it applies from the next run");
    } catch (const std::exception& error) {
        maker_draft_ = draft;
        maker_fresh_ = fresh;
        set_status(error.what());
    }
    render_agent_maker();
    if (by_hand) set_agent_card(false);
    else refresh_agent_card(true);
}

void App::agent_maker_drop() {
    maker_draft_.clear();
    if (maker_fresh_) maker_talk_.clear();   // a new agent goes back to its question
    maker_fresh_ = false;
    render_agent_maker();
    refresh_agent_card(true);
}

Rid App::agent_maker_button(Rid parent, std::vector<std::unique_ptr<std::function<void()>>>& calls, const std::string& text, controls::Button kind, std::function<void()> run) {
    calls.push_back(std::make_unique<std::function<void()>>(std::move(run)));
    const auto button = Rwidget_add_child(parent, controls::button(text.c_str(), kind));
    Rwidget_set_user_handle(button, calls.back().get());
    Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
        // Run after the click is over: what it does may rebuild the row the button stands in.
        auto run = *static_cast<std::function<void()>*>(Rwidget_get_user_handle(sender));
        static_cast<App*>(user)->encore_pending_.push_back(std::move(run));
    }, this);
    return button;
}

void App::render_agent_maker() {
    const auto talk = id("agent.captain.talk");
    Rwidget_clear_children(talk);
    maker_talk_calls_.clear();
    const bool open = current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size());
    const auto say = [&](const std::string& text, bool me) {
        const auto card = Rwidget_add_child(talk, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_padding(card, 12, 10, 12, 10);
        Rslot_set_halign(card, me ? R_HALIGN_RIGHT : R_HALIGN_FILL);
        const auto box = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(box, 8);
        const auto body = Rwidget_add_child(box, Rlabel_create(text.c_str()));
        Rlabel_set_text_size(body, 14);
        Rlabel_set_wrap(body, R_TRUE);
        Rlabel_set_markdown(body, me ? R_FALSE : R_TRUE);
        Rlabel_set_hug(body, me ? R_TRUE : R_FALSE);
        if (me) Rwidget_set_max_size(body, 270.0f, -1.0f);
        apply_message_style(card, me);
        return box;
    };
    if (maker_talk_.empty() && open) {
        const std::string text = Rtext_editor_get_text(id("agent.editor"));
        const auto lead = Rwidget_add_child(talk, Rlabel_create(agent_blank(text)
            ? "Say what this agent is for. I read the workspace, ask only what I cannot guess, and write it where you can watch."
            : "Say what should change in this agent. I show the lines that would change before anything is written."));
        Rwidget_set_class(lead, "muted");
        Rlabel_set_text_size(lead, 13);
        Rlabel_set_wrap(lead, R_TRUE);
        if (!agent_blank(text)) {
            const auto list = Rwidget_add_child(talk, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(list, 6);
            for (const char* ask : kAsks) {
                const std::string words = ask;
                const auto button = agent_maker_button(list, maker_talk_calls_, words, controls::Button::Secondary, [this, words] { agent_maker_say(words); });
                Rslot_set_halign(button, R_HALIGN_LEFT);
            }
        }
    }
    for (size_t i = 0; i < maker_talk_.size(); ++i) {
        const auto& turn = maker_talk_[i];
        const auto box = say(turn.said, !turn.captain);
        // Quick answers stay under the question only while it is the one being asked.
        if (turn.captain && !turn.options.empty() && i + 1 == maker_talk_.size() && !maker_running_) {
            const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_WRAP_BOX));
            Rpanel_set_spacing(row, 6);
            for (const auto& option : turn.options) agent_maker_button(row, maker_talk_calls_, option, controls::Button::Secondary, [this, option] { agent_maker_say(option); });
        }
    }
    const std::string state = maker_running_ ? maker_turn_.doing : maker_turn_.error;
    Rlabel_set_text(id("agent.captain.state"), state.c_str());
    Rwidget_set_color_role(id("agent.captain.state"), R_COLOR_TEXT, !maker_running_ && !state.empty() ? R_COLOR_WARNING : R_COLOR_TEXT_PLACEHOLDER, 1.0f);
    Rtext_editor_set_placeholder(id("agent.captain.prompt"), !maker_talk_.empty() && maker_talk_.back().captain && !maker_talk_.back().options.empty() ? "Answer in your own words"
        : !maker_draft_.empty() ? "Change something" : "Say what to change");
    Rscroll_box_scroll_to_end(id("agent.captain.scroll"));
}

// Over a draft: keep it, have it written again, or take it to the Markdown and go on by hand.
void App::render_agent_draft_bar(Rid root, bool whole) {
    // Before there is a draft, the same place says where the Captain is with it.
    const bool waiting = maker_draft_.empty() && maker_reply_.definition.empty();
    const auto frame = Rwidget_add_child(root, Rwidget_create(R_WIDGET_BORDER));
    Rwidget_set_class(frame, "activity");
    Rborder_set_padding(frame, 14, 10, 14, 10);
    Rborder_set_corner_radius(frame, 12, 12, 12, 12);
    Rborder_set_outline_role(frame, 1, R_COLOR_ACCENT, 0.45f);
    Rslot_set_padding(frame, 0, 0, 0, 22);
    // The words over the buttons, and the buttons wrap: beside the Captain's panel the card is narrow.
    const auto stack = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(stack, 10);
    const auto note = Rwidget_add_child(stack, Rlabel_create(whole ? "The Captain wrote this · not saved yet" : !waiting ? "The Captain is writing…" : maker_running_ ? "The Captain is reading the workspace…" : !maker_turn_.error.empty() ? "The Captain did not finish · say it again beside this" : "The Captain has a question for you, beside this"));
    Rlabel_set_text_size(note, 13);
    Rlabel_set_wrap(note, R_TRUE);
    if (!whole) return;
    const auto row = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_WRAP_BOX));
    Rpanel_set_spacing(row, 8);
    agent_maker_button(row, maker_card_calls_, "Keep this agent", controls::Button::Primary, [this] { agent_maker_take(false); });
    agent_maker_button(row, maker_card_calls_, "Try again", controls::Button::Secondary, [this] { agent_maker_say("Write it again, another way."); });
    agent_maker_button(row, maker_card_calls_, "Edit by hand", controls::Button::Secondary, [this] { agent_maker_take(true); });
}

// A change that waits, as the lines that go and the lines that come, with a line of what stays around them.
void App::render_agent_changes(Rid root) {
    // The block Stellar keeps for the skills is not the person's text: its change is said as skills, by name.
    auto lines = agent_changes(with_attached_skills(maker_before_, {}), with_attached_skills(maker_draft_, {}));
    const auto had = attached_skills(maker_before_), has = attached_skills(maker_draft_);
    for (const auto& skill : had) if (std::find(has.begin(), has.end(), skill) == has.end()) lines.push_back({AgentLine::Kind::Gone, "Skill detached: " + skill});
    for (const auto& skill : has) if (std::find(had.begin(), had.end(), skill) == had.end()) lines.push_back({AgentLine::Kind::New, "Skill attached: " + skill});
    const int count = agent_change_count(lines);
    const auto head = Rwidget_add_child(root, Rlabel_create(("The Captain proposes " + std::to_string(count) + (count == 1 ? " change" : " changes")).c_str()));
    Rlabel_set_text_size(head, 20);
    Rlabel_set_wrap(head, R_TRUE);
    const auto sub = Rwidget_add_child(root, Rlabel_create("Nothing is written until you apply."));
    Rwidget_set_class(sub, "muted");
    Rlabel_set_text_size(sub, 13);
    Rslot_set_padding(sub, 0, 4, 0, 16);
    const auto list = Rwidget_add_child(root, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(list, 6);
    bool gap = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        const auto& line = lines[i];
        if (line.kind == AgentLine::Kind::Same) {
            // Only the lines beside a change are shown; the rest is one quiet mark.
            const bool near = (i > 0 && lines[i - 1].kind != AgentLine::Kind::Same) || (i + 1 < lines.size() && lines[i + 1].kind != AgentLine::Kind::Same);
            if (!near) { gap = true; continue; }
        }
        if (gap) {
            const auto dots = Rwidget_add_child(list, Rlabel_create("…"));
            Rwidget_set_class(dots, "muted");
            gap = false;
        }
        if (line.kind == AgentLine::Kind::New) {
            const auto box = Rwidget_add_child(list, Rwidget_create(R_WIDGET_BORDER));
            Rborder_set_padding(box, 10, 7, 10, 7);
            Rborder_set_corner_radius(box, 8, 8, 8, 8);
            Rwidget_set_color_role(box, R_COLOR_PANEL, R_COLOR_ACCENT, 0.14f);
            Rborder_set_outline_role(box, 1, R_COLOR_ACCENT, 0.4f);
            const auto text = Rwidget_add_child(box, Rlabel_create(("+  " + line.text).c_str()));
            Rlabel_set_text_size(text, 14);
            Rlabel_set_wrap(text, R_TRUE);
            Rwidget_set_accessible_name(text, ("Added: " + line.text).c_str());
        } else {
            // A line that stays is only there to say where the change is: its start is enough.
            const auto shown = line.kind == AgentLine::Kind::Same && line.text.size() > 150 ? cut(line.text, 150) : line.text;
            const auto text = Rwidget_add_child(list, Rlabel_create(((line.kind == AgentLine::Kind::Gone ? "−  " : "") + shown).c_str()));
            Rlabel_set_text_size(text, 14);
            Rlabel_set_wrap(text, R_TRUE);
            Rslot_set_padding(text, 10, 0, 10, 0);
            // (what goes is quieter than what stays, and carries a minus: told apart without colour)
            if (line.kind == AgentLine::Kind::Gone) Rwidget_set_class(text, "muted");
            else Rwidget_set_opacity(text, 0.82f);
            if (line.kind == AgentLine::Kind::Gone) Rwidget_set_accessible_name(text, ("Removed: " + line.text).c_str());
        }
    }
    const auto row = Rwidget_add_child(root, Rwidget_create(R_WIDGET_WRAP_BOX));
    Rpanel_set_spacing(row, 8);
    Rslot_set_padding(row, 0, 22, 0, 0);
    agent_maker_button(row, maker_card_calls_, count == 1 ? "Apply" : "Apply all", controls::Button::Primary, [this] { agent_maker_take(false); });
    agent_maker_button(row, maker_card_calls_, "Apply and edit", controls::Button::Secondary, [this] { agent_maker_take(true); });
    agent_maker_button(row, maker_card_calls_, "Discard", controls::Button::Secondary, [this] { agent_maker_drop(); });
}

} // namespace stellar
