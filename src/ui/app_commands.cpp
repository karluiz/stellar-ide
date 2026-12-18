// Stellar commands in the chat composer (core: src/core/commands.hpp). A message that starts with
// one is not sent to the agent: Stellar does it, and leaves one card in the chat that says what it
// did, with Undo where something can be taken back and a way to where it went. The cards are not
// kept with the chat; what they did is (Knowledge, Notes, Missions…).
#include "app.hpp"

#include <raven_web.h>

#include <algorithm>
#include <cctype>

namespace stellar {
namespace {

std::string lowered(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string clipped(const std::string& text, size_t size) {
    return text.size() <= size ? text : text.substr(0, size - 1) + "…";
}

} // namespace

// The card a command leaves: its line, what came of it, and its actions.
void App::command_card(const std::string& line, const std::string& result, bool ok,
                       std::vector<std::pair<std::string, std::function<void()>>> actions) {
    hide_chat_empty();
    const auto card = Rwidget_add_child(id("transcript"), Rwidget_create(R_WIDGET_BORDER));
    Rwidget_set_color_role(card, R_COLOR_PANEL, ok ? R_COLOR_CONTROL : R_COLOR_DANGER, ok ? 0.45f : 0.08f);
    Rborder_set_outline_role(card, 1, ok ? R_COLOR_BORDER : R_COLOR_DANGER, ok ? 1.0f : 0.30f);
    Rborder_set_corner_radius(card, 12, 12, 12, 12);
    Rborder_set_padding(card, 14, 10, 8, 10);
    if (!Raccessibility_get_reduce_motion()) Rwidget_play_transition(card, R_TRANSITION_FLY_UP, 0.0f);
    const auto row = Rwidget_add_child(card, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(row, 12);
    const auto mark = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(mark, 16.0f, 16.0f);
    Rimage_set_tint_text(mark, R_TRUE);
    Rwidget_set_color_role(mark, R_COLOR_TEXT, ok ? R_COLOR_SUCCESS : R_COLOR_DANGER, 1.0f);
    Rwidget_set_accessible_hidden(mark, R_TRUE);
    Rslot_set_valign(mark, R_VALIGN_CENTER);
    Rimage_set_texture(mark, icon_texture(ok ? "check" : "close"));
    const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(words, 3);
    Rslot_set_fill(words, 1.0f);
    Rslot_set_valign(words, R_VALIGN_CENTER);
    const auto said = Rwidget_add_child(words, Rlabel_create(clipped(line, 120).c_str()));
    Rlabel_set_font(said, Rfont_get_monospace());
    Rlabel_set_text_size(said, 12);
    Rwidget_set_class(said, "muted");
    const auto what = Rwidget_add_child(words, Rlabel_create(result.c_str()));
    Rlabel_set_text_size(what, 14);
    Rlabel_set_wrap(what, R_TRUE);
    Rlabel_set_markdown(what, R_TRUE);
    for (auto& [label, act] : actions) {
        const auto button = Rwidget_add_child(row, controls::button(label.c_str(), controls::Button::Quiet));
        Rslot_set_valign(button, R_VALIGN_CENTER);
        command_actions_[button] = std::move(act);
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto found = app.command_actions_.find(sender);
            if (found == app.command_actions_.end()) return;
            auto act = found->second;
            Rwidget_set_enabled(sender, R_FALSE);   // once
            app.encore_pending_.push_back([act] { act(); });
        }, this);
    }
    follow_transcript(true);
}

// A message that starts with a Stellar command: done here, and true. Otherwise false, and it goes on.
bool App::run_stellar_command(const std::string& message) {
    const auto call = parse_command(message);
    if (!call) return false;
    const std::string name = call->command->name;
    const auto& arg = call->argument;
    const auto line = "/" + name + (arg.empty() ? "" : " " + arg);
    const auto fail = [&](const std::string& why) { command_card(line, why, false, {}); set_status(why); };
    const auto last_answer = [&]() -> std::string {
        for (auto it = thread_messages_.rbegin(); it != thread_messages_.rend(); ++it) if (!it->user && it->role == "ORCHESTRATOR" && !it->text.empty()) return it->text;
        return {};
    };
    const auto last_message = [&]() -> std::string {
        for (auto it = thread_messages_.rbegin(); it != thread_messages_.rend(); ++it) if (it->user && !parse_command(it->text)) return it->text;
        return {};
    };
    try {
        if (name == "remember") {
            if (arg.empty()) return fail("Write the fact after /remember: /remember the API runs on port 8000"), true;
            const auto record = remembered_record(arg, run_title_);
            auto& graph = workspace_.knowledge();
            graph.apply({record}, graph.revision());
            refresh_knowledge();
            command_card(line, "Remembered · every agent here knows it from its next run", true, {
                {"Undo", [this, id = record.id] { workspace_.knowledge().forget(id); refresh_knowledge(); set_status("Taken out of memory"); }},
                {"See it", [this] { open_knowledge_view(0); }}});
        } else if (name == "forget") {
            if (arg.empty()) return fail("Write what to forget after /forget: words of the record"), true;
            const auto found = records_matching(workspace_.knowledge().entities(), arg);
            if (found.empty()) return fail("Nothing in memory holds “" + arg + "”"), true;
            std::vector<std::pair<std::string, std::function<void()>>> actions;
            std::string list;
            for (const auto& record : found) {
                list += "\n- " + record.name;
                actions.push_back({"Forget “" + clipped(record.name, 28) + "”", [this, record, line] {
                    workspace_.knowledge().forget(record.id);
                    refresh_knowledge();
                    command_card(line, "Forgotten · " + record.name, true, {{"Undo", [this, record] {
                        auto& graph = workspace_.knowledge();
                        graph.apply({record}, graph.revision());
                        refresh_knowledge();
                        set_status("Back in memory · " + record.name);
                    }}});
                }});
                if (actions.size() >= 3) break;
            }
            command_card(line, (found.size() == 1 ? "One record holds it:" : std::to_string(found.size()) + " records hold it:") + list, true, std::move(actions));
        } else if (name == "know") {
            if (arg.empty()) return fail("Write what you want to know after /know"), true;
            const auto found = records_matching(workspace_.knowledge().entities(), arg);
            if (found.empty()) {
                command_card(line, "Memory holds nothing about “" + arg + "” yet", true, {{"Open Knowledge", [this] { open_knowledge_view(0); }}});
                return true;
            }
            std::string list;
            for (const auto& record : found) {
                list += "\n- **" + record.name + "** · " + record.entity_type + " · from " + (record.source == "you" ? std::string("you") : record.source.rfind("run:", 0) == 0 ? std::string("a run") : record.source);
            }
            command_card(line, std::to_string(found.size()) + (found.size() == 1 ? " record" : " records") + ":" + list, true, {{"Open Knowledge", [this] { open_knowledge_view(0); }}});
        } else if (name == "note") {
            const auto answer = last_answer();
            if (answer.empty()) return fail("There is no answer in this chat to save yet"), true;
            const auto title = arg.empty() ? (run_title_.empty() || run_title_ == "New chat" ? std::string("Saved answer") : run_title_) : arg;
            auto note = workspace_.create_note(title);
            workspace_.save_note(note, "# " + note.title + "\n\n" + answer + "\n\n— saved from the chat “" + run_title_ + "”\n");
            notes_ = workspace_.wiki_notes();
            refresh_lists();
            command_card(line, "Saved as a note · Notes › " + note.title, true, {{"Open it", [this, path = note.path] {
                open_knowledge_view(1);
                const auto found = std::find_if(notes_.begin(), notes_.end(), [&](const auto& one) { return one.path == path; });
                if (found != notes_.end()) open_note(static_cast<int>(found - notes_.begin()));
            }}});
        } else if (name == "mission") {
            const auto workflows = endurance_store_.load_workflows();
            int found = -1;
            for (size_t i = 0; i < workflows.size(); ++i) {
                if (!arg.empty() && lowered(workflows[i].name).rfind(lowered(arg), 0) == 0) { found = static_cast<int>(i); break; }
            }
            if (found < 0) {
                std::string names;
                for (const auto& one : workflows) names += (names.empty() ? "" : ", ") + one.name;
                return fail(arg.empty() ? "Name the mission: " + names : "No mission is called “" + arg + "”" + (names.empty() ? std::string() : " · there are: " + names)), true;
            }
            open_endurance();
            refresh_endurance_workflows(found);
            start_endurance_run();
            command_card(line, "Launched · " + workflows[static_cast<size_t>(found)].name, true, {{"Watch it", [this] { open_endurance(); }}});
        } else if (name == "task") {
            if (arg.empty()) return fail("Write the task after /task"), true;
            refresh_missions();
            Rtext_editor_set_text(id("mission.title"), arg.c_str());
            command_card(line, "An isolated task, in a worktree of its own: the workspace is untouched until you apply it", true, {});
            create_mission();
        } else if (name == "compare") {
            const auto task = arg.empty() ? last_message() : arg;
            if (task.empty()) return fail("Write the task after /compare"), true;
            open_compare();
            Rtext_editor_set_text(id("compare.prompt"), task.c_str());
            start_compare();
        } else if (name == "schedule") {
            const auto times = schedule_from_words(arg);
            if (!times) return fail("When? /schedule every weekday at 9 · every day at 18:30 · mondays at 8 · every hour · or a cron rule"), true;
            const auto task = last_message();
            if (task.empty()) return fail("Write the message to repeat first, then /schedule"), true;
            auto workflow = endurance_store_.create_workflow(harness_key(harness_));
            workflow.name = run_title_.empty() || run_title_ == "New chat" ? clipped(task, 40) : run_title_;
            workflow.description = "Scheduled from the chat “" + run_title_ + "”.";
            workflow.input_default = task;
            const char* mode = run_mode_ == RunMode::Build ? "build" : run_mode_ == RunMode::Review ? "review" : "ask";
            workflow.steps = {{"run", "agent", lead_agent_.empty() ? std::string("orchestrator") : lead_agent_, "", mode, "", "", "workspace", "${{ inputs.task }}", {}, 40, 100, 900, 0}};
            workflow.recurrence.enabled = true;
            workflow.recurrence.expression = endurance_cron(*times);
            endurance_store_.save_workflow(workflow);
            command_card(line, "Scheduled · " + endurance_times_words(*times) + " · the mission “" + workflow.name + "” sends your last message", true,
                {{"Open it", [this, path = workflow.path] {
                    open_endurance();
                    const auto all = endurance_store_.load_workflows();
                    const auto at = std::find_if(all.begin(), all.end(), [&](const auto& one) { return one.path == path; });
                    refresh_endurance_workflows(at == all.end() ? 0 : static_cast<int>(at - all.begin()));
                }}});
        } else if (name == "title") {
            if (arg.empty()) return fail("Write the new name after /title"), true;
            const auto thread = ensure_current_thread();
            rename_thread(thread, arg);
            command_card(line, "Renamed · " + arg, true, {});
        } else if (name == "fork") {
            if (thread_messages_.empty()) return fail("There is nothing in this chat to fork yet"), true;
            fork_thread_at(thread_messages_.size() - 1);
        } else if (name == "beside") {
            encore_thread_selection_ = {ensure_current_thread()};
            encore_open_selection(false);
            set_status("In Endurance · beside the other chats");
        } else if (name == "handoff") {
            const auto space = arg.find(' ');
            const auto who = lowered(arg.substr(0, space));
            const auto found = std::find_if(agents_.begin(), agents_.end(), [&](const auto& agent) { return !who.empty() && lowered(agent.name).rfind(who, 0) == 0; });
            if (found == agents_.end()) {
                std::string names;
                for (const auto& agent : agents_) names += (names.empty() ? "" : ", ") + agent.name;
                return fail("Hand it to whom? " + names), true;
            }
            const auto from = lead_agent_.empty() ? std::string("orchestrator") : lead_agent_;
            const auto to = found->name;
            const auto rest = space == std::string::npos ? std::string() : arg.substr(space + 1);
            change_lead_agent(to);
            if (lead_agent_ != to) return true;   // (refused: its reason is in the status bar)
            command_card(line, "Handed to " + to + " · it reads this chat and carries on", true, {});
            keep_run_title_ = !thread_messages_.empty();
            start_with_prompt("You are taking this chat over from " + from + ". Read what was said and done so far, say in a line where it stands, then carry on" +
                              (rest.empty() ? std::string(".") : ": " + rest));
        } else if (name == "open") {
            if (arg.empty()) return fail("Write a port or an address after /open: /open 8000"), true;
            const auto address = browse_address(arg, workspace_.root());
            if (address.empty()) return fail("“" + arg + "” is no port or address"), true;
            browse(address);
            command_card(line, std::string(Rweb_is_available() ? "Opened beside the chat · " : "Opened in your browser · ") + address_words(address, workspace_.root()), true, {});
        } else if (name == "serve") {
            run_project();
            command_card(line, "Starting the project with its own command · it shows beside the chat", true, {});
        } else if (name == "review") {
            Raction_fire("checkpoint.review", R_INVALID_ID);
        } else if (name == "captain") {
            open_captain();
            if (!arg.empty()) {
                Rtext_input_set_text(id("captain.ask"), arg.c_str());
                captain_action(id("captain.ask"), "run.send");
            }
        }
    } catch (const std::exception& error) {
        fail(error.what());
    }
    return true;
}

} // namespace stellar
