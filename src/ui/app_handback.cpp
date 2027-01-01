// The moments a run hands back to the person: a question over the composer with the answers that fit it,
// a failure as one card that says what happened and what can be done, and, while it works, its last steps
// in the page (src/core/handback.hpp reads the words; the composer's strip keeps the state and the clock).
#include "app.hpp"
#include "controls.hpp"
#include "handback.hpp"

#include "run_digest.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <sstream>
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
    // (In a Live talk the question was just said aloud and is answered by speaking: no card.)
    const bool idle = !lead_process_->running() && !encore_.on && !live_on_;
    const auto mark = std::to_string(thread_messages_.size()) + current_thread_id_ + (question_settled_ ? "s" : "") + (idle ? "i" : "") + (live_on_ ? "l" : "");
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
    case RunTrouble::Way::Folder: act("Open the folder", "workspace.open", true, "Choose where it is now"); break;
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
    if (Rwidget_is_valid(live_clock_)) Rwidget_destroy(live_clock_);
    live_clock_ = R_INVALID_ID;
    if (Rwidget_is_valid(activity_rows_)) for (int i = 0; i < Rwidget_get_child_count(activity_rows_); ++i) show(Rwidget_get_child(activity_rows_, i), true);
    if (fold && Rwidget_is_valid(activity_expander_)) Rexpander_set_expanded(activity_expander_, R_FALSE);
}

// Once a frame: the step under way says how long it has been at it, from its third second.
void App::tick_live_steps() {
    if (!activity_live_ || !lead_process_->running()) return;
    const auto now = std::chrono::steady_clock::now();
    Rid status = R_INVALID_ID;
    auto since = std::chrono::steady_clock::time_point{};
    for (const auto& [tool, label] : tool_activity_status_) {
        const auto started = tool_started_.find(tool);
        if (!Rwidget_is_valid(label) || started == tool_started_.end() || std::string_view(Rlabel_get_text(label)) != "running" || started->second < since) continue;
        status = label, since = started->second;
    }
    const auto row = Rwidget_is_valid(status) ? Rwidget_get_parent(status) : R_INVALID_ID;
    const auto seconds = Rwidget_is_valid(status) ? std::chrono::duration_cast<std::chrono::seconds>(now - since).count() : 0;
    if (Rwidget_is_valid(live_clock_) && (seconds < 2 || Rwidget_get_parent(live_clock_) != row)) Rwidget_destroy(live_clock_), live_clock_ = R_INVALID_ID;
    if (seconds < 2) return;
    if (!Rwidget_is_valid(live_clock_)) {
        live_clock_ = Rlabel_create("");
        Rwidget_insert_child(row, live_clock_, Rwidget_get_child_count(row) - 1);
        Rwidget_set_class(live_clock_, "muted");
        Rlabel_set_font(live_clock_, Rfont_get_monospace());
        Rlabel_set_text_size(live_clock_, 12);
        Rslot_set_valign(live_clock_, R_VALIGN_CENTER);
    }
    const auto words = seconds < 60 ? std::to_string(seconds) + "s" : std::to_string(seconds / 60) + "m " + (seconds % 60 < 10 ? "0" : "") + std::to_string(seconds % 60) + "s";
    if (words != Rlabel_get_text(live_clock_)) Rlabel_set_text(live_clock_, words.c_str());
}

// What the run has changed so far, a line for each file with its lines added and removed, as soon as a step
// leaves it (the recorder knows: record_run_step). The run's own card takes their place when it lands.
void App::refresh_live_files() {
    constexpr size_t kShown = 5;
    if (live_checkpoint_ != active_checkpoint_id_) live_checkpoint_ = active_checkpoint_id_, live_changes_.clear(), live_steps_read_ = 0, live_files_ = R_INVALID_ID;
    const auto& steps = checkpoint_store_.steps(active_checkpoint_id_);
    for (; live_steps_read_ < steps.size(); ++live_steps_read_) for (const auto& change : steps[live_steps_read_].changes) {
        int added = 0, removed = 0;
        try {
            const auto before = checkpoint_store_.text_at(active_checkpoint_id_, 0, change.path), after = checkpoint_store_.text_at(active_checkpoint_id_, live_steps_read_ + 1, change.path);
            std::istringstream lines(Workspace::unified_diff(before.value_or(""), after.value_or(""), 0));
            for (std::string line; std::getline(lines, line);) {
                if (line.rfind("@@", 0) == 0 || line.empty()) continue;
                if (line[0] == '+') ++added;
                else if (line[0] == '-') ++removed;
            }
        } catch (const std::exception&) {
        }
        const auto known = std::find_if(live_changes_.begin(), live_changes_.end(), [&](const auto& one) { return one.first == change.path; });
        if (known == live_changes_.end()) live_changes_.emplace_back(change.path, std::pair{added, removed});
        else known->second = {added, removed};
    }
    if (live_changes_.empty() || !Rwidget_is_valid(activity_expander_)) return;
    if (!Rwidget_is_valid(live_files_)) {
        const auto transcript = id("transcript"), frame = Rwidget_get_parent(activity_expander_);
        int at = 0;
        while (at < Rwidget_get_child_count(transcript) && Rwidget_get_child(transcript, at) != frame) ++at;
        live_files_ = Rwidget_create(R_WIDGET_VBOX);
        Rwidget_insert_child(transcript, live_files_, std::min(at + 1, Rwidget_get_child_count(transcript)));
        Rwidget_set_user_handle(live_files_, reinterpret_cast<void*>(2));
        Rslot_set_padding(live_files_, 8, 0, 4, 0);
        Rwidget_set_accessible_name(live_files_, "Changed so far");
    }
    Rwidget_clear_children(live_files_);
    const auto label = [](Rid parent, const std::string& words, float size, int role) {
        const auto item = Rwidget_add_child(parent, Rlabel_create(words.c_str()));
        Rlabel_set_text_size(item, size);
        Rwidget_set_color_role(item, R_COLOR_TEXT, static_cast<RColorRole>(role), 1.0f);
        Rslot_set_valign(item, R_VALIGN_CENTER);
        return item;
    };
    for (size_t i = 0; i < live_changes_.size() && i < kShown; ++i) {
        const auto& [path, lines] = live_changes_[i];
        const auto button = Rwidget_add_child(live_files_, controls::row_button(28.0f, 8.0f));
        Rslot_set_halign(button, R_HALIGN_FILL);
        Rwidget_set_tooltip(button, shows_as_picture(path) ? "See it here, beside the talk" : "Open it as it is now");
        Rwidget_set_accessible_name(button, (path + ", " + std::to_string(lines.first) + " added, " + std::to_string(lines.second) + " removed").c_str());
        const auto row = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
        Rwidget_set_hit_testable(row, R_FALSE);
        Rslot_set_halign(row, R_HALIGN_FILL);
        Rslot_set_valign(row, R_VALIGN_CENTER);
        Rpanel_set_spacing(row, 10);
        const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(sign, 14, 14);
        Rimage_set_texture(sign, icon_texture("pencil"));
        Rimage_set_tint_role(sign, R_COLOR_ACCENT, 1.0f);
        Rslot_set_valign(sign, R_VALIGN_CENTER);
        Rslot_set_fill(label(row, path, 13, R_COLOR_TEXT), 1);
        if (lines.first || !lines.second) Rlabel_set_font(label(row, "+" + std::to_string(lines.first), 11, R_COLOR_SUCCESS), Rfont_get_monospace());
        if (lines.second) Rlabel_set_font(label(row, "−" + std::to_string(lines.second), 11, R_COLOR_DANGER), Rfont_get_monospace());
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(i));
        Rbutton_set_clicked_callback(button, [](Rid pressed, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(pressed));
            if (at >= app.live_changes_.size()) return;
            const auto file = app.workspace_.root() / app.live_changes_[at].first;
            // A picture is looked at beside the talk, among the run's other pictures; anything else opens in Files.
            if (shows_as_picture(file)) {
                std::vector<std::filesystem::path> pictures;
                size_t index = 0;
                for (const auto& [path, lines] : app.live_changes_) {
                    if (!shows_as_picture(path)) continue;
                    if (app.workspace_.root() / path == file) index = pictures.size();
                    pictures.push_back(app.workspace_.root() / path);
                }
                app.encore_pending_.push_back([&app, pictures, index] { app.show_pictures(pictures, index); });
            } else app.encore_pending_.push_back([&app, file] { app.open_code_file(file); });
        }, this);
    }
    if (live_changes_.size() > kShown) Rslot_set_padding(label(live_files_, "and " + std::to_string(live_changes_.size() - kShown) + " more", 12, R_COLOR_TEXT_PLACEHOLDER), 32, 2, 0, 0);
    follow_transcript(false);
}

// A run of a workspace that is not on screen ended by asking something: its tab says so.
bool App::run_asks(const DetachedRun& run) const {
    if (!run.finished || run.failed) return false;
    const auto said = digest_run(run.events);
    if (!said.messages.empty()) return !captain_question(said.messages.back().text).empty();
    return !chat_question(run.messages).text.empty();   // (only its knowledge review was left: the answer is in the chat)
}

// ---- The folder -----------------------------------------------------------------------------------

namespace {

std::uint64_t folder_node(const std::filesystem::path& folder) {
    struct stat info {};
    return stat(folder.c_str(), &info) == 0 ? static_cast<std::uint64_t>(info.st_ino) : 0;
}

bool holds_files(const std::filesystem::path& folder) {
    std::error_code error;
    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) if (it->path().filename() != ".stellar") return true;
    return false;
}

} // namespace

void App::know_folder() {
    if (known_folder_ == workspace_.root()) return;
    known_folder_ = workspace_.root();
    known_folder_node_ = folder_node(known_folder_);
    known_folder_held_ = holds_files(known_folder_);
}

bool App::folder_gone(std::string& error) const {
    const auto root = workspace_.root();
    const auto node = folder_node(root);
    const bool replaced = root == known_folder_ && known_folder_held_ && node != known_folder_node_ && !holds_files(root);
    if (node != 0 && !replaced) return false;
    error = "The folder is not there: " + root.string();
    return true;
}

// The folder just opened is the one that was moved (the disk knows it by the same number): its old place is
// done with. The tab goes, and so does the folder Stellar's own saves made there, which holds nothing else; what could
// not be sent waits in the composer. Any other folder changes nothing of the old place.
void App::settle_moved_folder(const std::filesystem::path& left, std::uint64_t node, const std::string& words) {
    if (node == 0 || folder_node(workspace_.root()) != node) return;
    if (const int at = session_.find(left); at >= 0) {
        session_.close(at);
        session_.open(workspace_.root());
        save_session();
        workspace_tabs_dirty_ = true;
    }
    std::error_code error;
    if (std::filesystem::is_directory(left, error) && folder_node(left) != node && !holds_files(left)) {
        // (kept beside the start place, not deleted: should anything of the person's be in it, it is there)
        const auto aside = SessionStore::start_place().parent_path() / "left-behind" / (left.filename().string() + "-" + std::to_string(std::time(nullptr)));
        std::filesystem::create_directories(aside.parent_path(), error);
        std::filesystem::rename(left, aside, error);
    }
    // What could not be sent waits in the composer, as any draft of a chat does (take its place: composer_drafts_).
    if (!words.empty()) composer_drafts_.try_emplace(workspace_.root().string() + "\n" + current_thread_id_, words);
    encore_pending_.push_back([this, root = workspace_.root()] { set_status("Found again · " + root.string()); });
}

// ---- A short window --------------------------------------------------------------------------------

void App::fold_places() {
    float x = 0, y = 0, width = 0, height = 0;
    Rwidget_get_rect(id("left.sidebar"), &x, &y, &width, &height);
    if (height < 2.0f) return;
    const bool folded = !folded_places_.empty();
    // (the studio's places are only a game's: out of their own group they say so themselves)
    if (folded) {
        for (const char* name : {"nav.stage", "nav.sprites", "nav.music", "nav.levels", "nav.ship"}) show(id(name), project_store_.game);
        show(id("nav.story"), project_store_.game && story_words_);
    }
    // (a margin between the two, so a window dragged by its edge does not flicker)
    // (a game's sidebar holds three places more, so it folds sooner)
    const float more = project_store_.game ? 110.0f : 0.0f;
    if (folded ? height < 660.0f + more : height >= 620.0f + more) return;
    static const char* const places[] = {"nav.stage", "nav.levels", "nav.sprites", "nav.music", "nav.story", "nav.ship", "nav.chat", "nav.workflows", "nav.automata", "nav.compare", "nav.worktrees", "nav.canvas", "nav.files",
                                         "nav.review", "nav.knowledge", "nav.agents", "nav.more", "nav.remote"};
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
        for (const char* name : {"nav.stage", "nav.sprites", "nav.music", "nav.levels", "nav.ship"}) show(id(name), true);
        show(id("nav.story"), story_words_);
    }
    const bool now = !folded;
    show(row, now);
    show(id("nav.workspace.title"), !now);
    show(id("nav.game.title"), !now);
    show(id("nav.work.title"), !now && !project_store_.game);
}

} // namespace stellar
