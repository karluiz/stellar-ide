// Stellar commands in the chat composer (core: src/core/commands.hpp). A message that starts with
// one is not sent to the agent: Stellar does it, and leaves one card in the chat that says what it
// did, with Undo where something can be taken back and a way to where it went. The cards are not
// kept with the chat; what they did is (Knowledge, Notes, Missions…).
#include "app.hpp"

#include <raven_web.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <sys/wait.h>

namespace stellar {
namespace {

std::string lowered(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string clipped(const std::string& text, size_t size) {
    return text.size() <= size ? text : text.substr(0, size - 1) + "…";
}

std::string counted_changes(const WorktreeStats& stats) {
    return std::to_string(stats.files) + (stats.files == 1 ? " file" : " files") + " · +" + std::to_string(stats.added) + " −" + std::to_string(stats.removed);
}

// A card's words on the status bar: without the marks that make them bold or monospace.
std::string plain_words(std::string text) {
    for (const char* mark : {"**", "`"}) {
        for (auto at = text.find(mark); at != std::string::npos; at = text.find(mark, at)) text.erase(at, std::char_traits<char>::length(mark));
    }
    for (auto& c : text) if (c == '\n') c = ' ';
    return text;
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
            if (arg.empty()) return fail("Write the task after /task · end it with “on develop” to start from that branch"), true;
            if (!active_mission_id_.empty()) return fail("This chat is already in a worktree · /worktree back first"), true;
            refresh_missions();
            Rtext_editor_set_text(id("mission.title"), arg.c_str());
            create_mission(line);
        } else if (name == "worktree") {
            worktree_command(line, arg);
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
            set_status("Side by side · beside the other chats");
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

// ---- Stellar Worktree Protocol ---------------------------------------------------------------
// One store (src/core/missions.hpp) keeps every worktree in .stellar/wt with its base branch. The
// chat drives it with /wt, the Worktrees page with its buttons; both end here.

std::string App::worktree_words(const GitMission& mission) const {
    if (worktree_landed(mission)) return "landed";
    if (mission.status == "in-review") return "in review";
    if (mission.status == "partially-applied") return "partly applied";
    if (mission.id == active_mission_id_ && (lead_process_->running() || wiki_process_->running())) return "running";
    return "ready";
}

// Its name and where it lands: "fix-login-redirect → develop". A task from before the protocol
// has only an id that says nothing, so its title stands in.
std::string App::worktree_label(const GitMission& mission) const {
    return (mission.legacy ? mission.title : mission.id) + (mission.base_branch.empty() ? std::string() : " → " + mission.base_branch);
}

// From the chat a result is a card; from the page it is the status bar, and a dialog when it failed.
void App::worktree_report(const std::string& line, const std::string& text, bool ok,
                          std::vector<std::pair<std::string, std::function<void()>>> actions) {
    if (!line.empty()) {
        command_card(line, text, ok, std::move(actions));
        if (!ok) set_status(plain_words(text));
        return;
    }
    set_status(plain_words(text));
    if (!ok) Rmessage_box(window_, "Worktree", plain_words(text).c_str(), R_MESSAGE_OK);
}

// The worktree a command means: the named one (its name or the start of it), or with no name the
// one the chat is in, or the only one still open.
const GitMission* App::worktree_named(const std::string& name, const std::string& line) {
    std::vector<const GitMission*> open;
    for (const auto& mission : mission_store_.missions()) if (!worktree_landed(mission)) open.push_back(&mission);
    const auto names = [&] {
        std::string all;
        for (const auto* one : open) all += (all.empty() ? "" : ", ") + one->id;
        return all;
    };
    if (name.empty()) {
        if (!active_mission_id_.empty()) return mission_store_.find(active_mission_id_);
        if (open.size() == 1) return open.front();
        worktree_report(line, open.empty() ? "There is no worktree to do that with · /worktree and a task opens one" : "Which one? " + names(), false);
        return nullptr;
    }
    if (const auto* exact = mission_store_.find(name)) return exact;
    std::vector<const GitMission*> starting;
    for (const auto& mission : mission_store_.missions()) if (mission.id.rfind(lowered(name), 0) == 0) starting.push_back(&mission);
    if (starting.size() == 1) return starting.front();
    worktree_report(line, (starting.empty() ? "No worktree is called “" + name + "”" : "More than one starts with “" + name + "”") +
        (open.empty() ? std::string() : " · there are: " + names()), false);
    return nullptr;
}

void App::worktree_list(const std::string& line) {
    const auto& all = mission_store_.missions();
    const auto strays = mission_store_.strays();
    if (all.empty() && strays.empty()) {
        command_card(line, "No worktrees yet · `/worktree fix the login redirect on develop` opens one from that branch", true,
            {{"Open Worktrees", [] { Raction_fire("mission.open", R_INVALID_ID); }}});
        return;
    }
    const bool running = lead_process_->running() || wiki_process_->running();
    std::string list;
    int landed = 0;
    for (const auto& mission : all) {
        list += (list.empty() ? "- **" : "\n- **") + worktree_label(mission) + "** · " + worktree_words(mission);
        if (mission.id == active_mission_id_) list += " · here";
        if (worktree_landed(mission)) {
            ++landed;
            list += mission.landed_as == "commit" ? " as commit `" + mission.landed_commit.substr(0, 7) + "`" : " in the workspace's files";
            continue;
        }
        if (!mission.pull_request.empty()) list += " · " + mission.pull_request;
        // A running agent is writing these files; they are counted once it rests.
        if (!(running && mission.id == active_mission_id_)) {
            try {
                list += " · " + counted_changes(mission_store_.stats(mission.id));
            } catch (const std::exception&) {
                list += " · its checkout is gone";
            }
        }
        const int behind = mission_store_.behind(mission.id);
        if (behind > 0) list += " · behind " + std::to_string(behind);
    }
    std::vector<std::pair<std::string, std::function<void()>>> actions;
    if (!strays.empty()) {
        list += std::string(list.empty() ? "" : "\n\n") + "Leftovers:";
        for (const auto& stray : strays) list += "\n- " + stray;
        actions.push_back({"Remove leftovers", [this, line] {
            try {
                const int removed = mission_store_.remove_strays();
                refresh_missions();
                worktree_report(line, "Removed " + std::to_string(removed) + (removed == 1 ? " leftover" : " leftovers"), true);
            } catch (const std::exception& error) {
                worktree_report(line, error.what(), false);
            }
        }});
    }
    if (landed > 0) {
        actions.push_back({landed == 1 ? "Drop the landed one" : "Drop the " + std::to_string(landed) + " landed", [this, line, landed] {
            const auto message = "Remove " + std::string(landed == 1 ? "the landed worktree" : "the " + std::to_string(landed) + " landed worktrees") +
                ": the checkout, the branch and the conversation kept in it? What landed stays where it landed.";
            if (!confirm("Drop landed worktrees?", message, "Drop them", true)) return;
            std::vector<std::string> ids;
            for (const auto& mission : mission_store_.missions()) if (worktree_landed(mission) && mission.id != active_mission_id_) ids.push_back(mission.id);
            try {
                for (const auto& one : ids) mission_store_.discard(one);
                if (std::find(ids.begin(), ids.end(), selected_mission_id_) != ids.end()) selected_mission_id_.clear();
                refresh_missions();
                worktree_report(line, "Dropped " + std::to_string(ids.size()) + " landed", true);
            } catch (const std::exception& error) {
                refresh_missions();
                worktree_report(line, error.what(), false);
            }
        }});
    }
    actions.push_back({"Open Worktrees", [] { Raction_fire("mission.open", R_INVALID_ID); }});
    command_card(line, list, true, std::move(actions));
}

void App::worktree_command(const std::string& line, const std::string& argument) {
    refresh_missions();
    if (repositories_.empty()) return worktree_report(line, "Worktrees need a Git repository · the Worktrees page can initialize one here", false,
        {{"Open Worktrees", [] { Raction_fire("mission.open", R_INVALID_ID); }}});
    const auto call = parse_worktree_call(argument);
    using Verb = WorktreeCall::Verb;
    if (call.verb == Verb::List) return worktree_list(line);
    if (lead_process_->running() || wiki_process_->running()) {
        return worktree_report(line, "A run is working · wait for it or stop it, then say it again", false);
    }
    switch (call.verb) {
    case Verb::List: break;
    case Verb::Open:
        if (!active_mission_id_.empty()) return worktree_report(line, "This chat is already in the worktree **" + active_mission_id_ + "** · `/worktree back` first", false);
        Rtext_editor_set_text(id("mission.title"), call.task.c_str());
        create_mission(line);
        break;
    case Verb::Back: {
        const auto* active = active_mission_id_.empty() ? nullptr : mission_store_.find(active_mission_id_);
        if (!active) return worktree_report(line, "This chat is in the workspace already", false);
        const auto was = active->id;
        return_from_mission();
        if (!active_mission_id_.empty()) return;
        command_card(line, "Back in the workspace · **" + was + "** keeps its changes and its conversation", true,
            {{"Go back in", [this, was] { worktree_command("/worktree go " + was, "go " + was); }}});
        break;
    }
    case Verb::Go: {
        const auto* found = worktree_named(call.name, line);
        if (!found) return;
        const auto mission = *found;
        if (worktree_landed(mission)) return worktree_report(line, "**" + mission.id + "** has landed · there is nothing left to work on in it", false);
        if (mission.id == active_mission_id_) return worktree_report(line, "This chat is in **" + mission.id + "** already", true);
        if (!active_mission_id_.empty()) {
            return_from_mission();
            if (!active_mission_id_.empty()) return;
        }
        selected_mission_id_ = mission.id;
        enter_mission();
        if (active_mission_id_ != mission.id) return;
        command_card(line, "In **" + worktree_label(mission) + "** · its conversation and its changes are as you left them", true,
            {{"Back to workspace", [this] { return_from_mission(); }}});
        break;
    }
    case Verb::Sync:
        if (const auto* found = worktree_named(call.name, line)) sync_mission(found->id, line);
        break;
    case Verb::Land:
        if (const auto* found = worktree_named(call.name, line)) land_mission(found->id, call.mode, line);
        break;
    case Verb::Drop: {
        const auto* found = worktree_named(call.name, line);
        if (!found) return;
        const auto mission = *found;
        const auto message = std::string("Its checkout, its branch and its conversation are removed") +
            (worktree_landed(mission) ? ". What landed stays where it landed." : ", with every change that has not landed. This cannot be undone.");
        if (!confirm("Drop this worktree?", message, "Drop worktree", true, mission.title, mission.branch)) return;
        try {
            if (active_mission_id_ == mission.id) {
                active_mission_id_.clear();
                open_workspace_path(mission_store_.workspace());
            }
            mission_store_.discard(mission.id);
            if (selected_mission_id_ == mission.id) selected_mission_id_.clear();
            mission_diff_loaded_.clear();
            refresh_missions();
            worktree_report(line, "Dropped **" + mission.id + "** · its checkout, its branch and its record are gone", true);
        } catch (const std::exception& error) {
            refresh_missions();
            worktree_report(line, error.what(), false);
        }
        break;
    }
    }
}

void App::sync_mission(const std::string& mission_id, const std::string& line) {
    if (lead_process_->running() || wiki_process_->running()) return worktree_report(line, "Finish active work before syncing a worktree", false);
    const auto* found = mission_store_.find(mission_id);
    if (!found) return worktree_report(line, "Select a worktree to sync", false);
    const auto mission = *found;
    if (mission.base_branch.empty()) return worktree_report(line, "**" + mission.id + "** names no base branch to sync with", false);
    try {
        if (mission_store_.behind(mission.id) == 0) return worktree_report(line, "**" + mission.id + "** is on the tip of " + mission.base_branch + " already", true);
        const auto note = mission_store_.sync(mission.id);
        mission_diff_loaded_.clear();
        refresh_missions();
        const auto* now = mission_store_.find(mission.id);
        worktree_report(line, note.empty() ? "Synced **" + mission.id + "** · it now starts from " + mission.base_branch + " @ `" +
            (now ? now->base_head.substr(0, 7) : std::string()) + "`" : "**" + mission.id + "** · " + note, note.empty());
    } catch (const std::exception& error) {
        worktree_report(line, error.what(), false);
    }
}

// Landing, the only way a worktree's work reaches its base: applied to the files here (when the
// base is what is checked out), as one commit on the base, or pushed for a pull request. With no
// way named: wt.yaml's, else apply where it can be and a commit where it cannot.
void App::land_mission(const std::string& mission_id, std::string mode, const std::string& line) {
    if (lead_process_->running() || wiki_process_->running()) return worktree_report(line, "Finish active work before landing a worktree", false);
    const auto* found = mission_store_.find(mission_id);
    if (!found) return worktree_report(line, "Select a worktree to land", false);
    const auto mission = *found;
    if (worktree_landed(mission)) return worktree_report(line, "**" + mission.id + "** has already landed", false);
    try {
        const bool here = mission_store_.base_checked_out(mission.id);
        if (mode.empty()) {
            mode = worktree_defaults(mission_store_.workspace()).land;
            if (mode.empty() || (mode == "apply" && !here) || (mode != "apply" && mission.base_branch.empty())) mode = here ? "apply" : "commit";
        }
        const auto stats = mission_store_.stats(mission.id);
        if (stats.files == 0) return worktree_report(line, "**" + mission.id + "** holds nothing to land", false);
        const auto& base = mission.base_branch;
        LandResult result;
        const auto size = counted_changes(stats);
        if (mode == "apply") {
            if (!confirm("Apply to workspace?", "Every change of this worktree goes to the files here, uncommitted. If a change here conflicts, nothing is written.",
                    "Apply to workspace", false, mission.title, size + "  →  " + [&] { auto text = mission.repository.string(); if (const char* home = std::getenv("HOME"); home && *home && text.rfind(home, 0) == 0) text = "~" + text.substr(std::string(home).size()); return text; }())) return;
            mission_store_.apply(mission.id);
        } else if (mode == "commit") {
            if (!confirm("Commit to " + base + "?", std::string("It lands as one commit. ") +
                    (here ? "The files checked out here follow the commit." : "The files checked out here stay as they are.") +
                    " Nothing is pushed.", "Commit to " + base, false, mission.title, size + "  →  " + base)) return;
            result = mission_store_.land_commit(mission.id);
        } else {
            if (!confirm("Push and open a pull request?", "The branch is pushed to origin and a pull request is opened against " + base + ". This sends the code to the remote.",
                    "Push and open", false, mission.title, size + "  ·  " + mission.branch + "  →  " + base)) return;
            result = mission_store_.land_pull_request(mission.id);
        }
        mission_diff_loaded_.clear();
        if (mode == "pr") {
            refresh_missions();
            worktree_report(line, "Pushed **" + mission.id + "** as `" + mission.branch + "` · " +
                (result.url.empty() ? result.note : "pull request against " + base + ": " + result.url) +
                "\n\nThe worktree stays open for the review's changes; `/worktree land pr` pushes them again.", true);
            return;
        }
        // What landed is in the workspace or on its branch now, so the chat goes back there.
        if (active_mission_id_ == mission.id) {
            active_mission_id_.clear();
            open_workspace_path(mission_store_.workspace());
        }
        selected_mission_id_ = mission.id;
        refresh_missions();
        const auto drop = std::pair<std::string, std::function<void()>>{"Drop the worktree", [this, name = mission.id] {
            worktree_command("/worktree drop " + name, "drop " + name);
        }};
        if (mode == "apply") {
            worktree_report(line, "Applied **" + mission.id + "** to the workspace · uncommitted, no commit or merge was made", true, {drop});
            notify_event("Stellar · Worktree applied", mission.title, false, "mission", "mission", mission.id);
        } else {
            worktree_report(line, "Landed **" + mission.id + "** on " + base + " as one commit · `" + result.before.substr(0, 7) + " → " +
                result.after.substr(0, 7) + "` · not pushed", true, {drop});
            notify_event("Stellar · Worktree landed on " + base, mission.title, false, "mission", "mission", mission.id);
        }
    } catch (const std::exception& error) {
        refresh_missions();
        worktree_report(line, error.what(), false);
    }
}

void App::start_worktree_setup(const std::filesystem::path& root, const std::string& command, const std::string& prompt,
                               const std::string& line, const std::string& opened) {
    worktree_setup_running_ = true;
    worktree_setup_opened_ = opened;
    worktree_setup_root_ = root;
    worktree_setup_command_ = command;
    worktree_setup_prompt_ = prompt;
    worktree_setup_line_ = line;
    set_status("Setting up the worktree · " + command);
    worktree_setup_future_ = std::async(std::launch::async, [root, command]() -> std::string {
        std::string quoted = "'";
        for (const char c : root.string()) quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
        FILE* pipe = popen(("cd " + quoted + "' && ( " + command + " ) 2>&1 </dev/null").c_str(), "r");
        if (!pipe) return "it could not be started";
        std::array<char, 4096> buffer{};
        std::string last, text;
        while (std::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe)) {
            text = buffer.data();
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
            if (!text.empty()) last = text;
        }
        const int status = pclose(pipe);
        if (status != -1 && WIFEXITED(status) && WEXITSTATUS(status) == 0) return {};
        return last.empty() ? std::string("it failed") : last;
    });
}

void App::pump_worktree_setup() {
    if (!worktree_setup_running_ || worktree_setup_future_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    worktree_setup_running_ = false;
    const auto problem = worktree_setup_future_.get();
    // Left for another workspace meanwhile: the task waits in the worktree's composer no longer.
    if (workspace_.root() != worktree_setup_root_) return;
    if (problem.empty()) {
        set_status("Worktree set up · " + worktree_setup_command_);
        if (lead_process_->running() || wiki_process_->running()) return;
        start_with_prompt(worktree_setup_prompt_);
        if (!worktree_setup_line_.empty()) command_card(worktree_setup_line_, worktree_setup_opened_ + " · `" + worktree_setup_command_ + "` ran", true, {});
        return;
    }
    draft_prompt(worktree_setup_prompt_);
    worktree_report(worktree_setup_line_, "Setup failed · `" + worktree_setup_command_ + "` · " + clipped(problem, 160) +
        "\n\nThe worktree is open and the task is in the composer: send it when the checkout is ready.", false);
}

} // namespace stellar
