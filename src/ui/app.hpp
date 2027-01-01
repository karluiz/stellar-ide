#pragma once

#include "terminal.hpp"
#include "music.hpp"
#include "milestone.hpp"
#include "ship.hpp"
#include "soundmap.hpp"
#include "builds.hpp"
#include "level.hpp"
#include "story.hpp"
#include "sprite.hpp"
#include "captain.hpp"
#include "agent_maker.hpp"
#include "automata.hpp"
#include "solo.hpp"
#include "captain_mark.hpp"
#include "local_pages.hpp"
#include "new_project.hpp"
#include "direction.hpp"
#include "handback.hpp"
#include "page_notes.hpp"
#include "chatter.hpp"
#include "checkpoints.hpp"
#include "place.hpp"
#include "claude.hpp"
#include "voice.hpp"
#include "voice_local.hpp"
#include "live.hpp"
#include "codex.hpp"
#include "composer.hpp"
#include "run_prompt.hpp"
#include "endurance_controller.hpp"
#include "file_tree.hpp"
#include "memory.hpp"
#include "missions.hpp"
#include "notifications.hpp"
#include "opening_audio.hpp"
#include "profile.hpp"
#include "recall.hpp"
#include "store.hpp"
#include "recovery.hpp"
#include "remote.hpp"
#include "scheduler_lock.hpp"
#include "spaces.hpp"
#include "run_digest.hpp"
#include "catalog.hpp"
#include "insignia.hpp"
#include "commands.hpp"
#include "service.hpp"
#include "session.hpp"
#include "compare.hpp"
#include "controls.hpp"
#include "splash.hpp"
#include "theme_gallery.hpp"
#include "cue_audio.hpp"
#include "cue_player.hpp"
#include "tesseract.hpp"
#include "update.hpp"
#include "empty_signs.hpp"
#include "encore.hpp"
#include "pricing.hpp"
#include "threads.hpp"
#include "turns.hpp"
#include "workspace.hpp"

#include <Raven.h>

#include <array>
#include <atomic>
#include <mutex>
#include <thread>
#include <chrono>
#include <future>
#include <functional>
#include <deque>
#include <map>
#include <tuple>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace stellar {

// Moves a file to the desktop Trash, from where it can be put back (app_files.cpp). Throws when it cannot.
void trash_file(const std::filesystem::path& path);
// A game of that genre (studio_genres()), drawn in the theme's colours (app_game_steps.cpp).
void paint_game_scene(RPainter* painter, float width, float height, int genre, Rid content);

void paint_row_orbit(Rid widget, RPainter* painter, float width, float height);  // src/ui/moments.cpp


// Where this binary reads its layout, themes and icons: the source tree when it runs from the build
// folder, its installed copy otherwise.
std::filesystem::path ui_dir();
std::string step_action(const ClaudeEvent& event);          // "Read", "Run", "Delegate to …" (app.cpp)
std::filesystem::path step_icon(const ClaudeEvent& event);

// A mind: the harness that thinks, and its model and effort for a step and for a glance.
struct MindValues { std::string harness, model, effort, beat_model, beat_effort; };
// The models and efforts each harness offers, and how they read in a list.
std::vector<std::string> harness_models(Harness harness);
std::vector<std::string> harness_model_labels(Harness harness);
std::vector<std::string> harness_efforts(Harness harness);
std::vector<std::string> harness_effort_labels(Harness harness);

// The lead's instruction for the reaction line (app_reactions.cpp).
std::string reaction_prompt();

// "tomorrow at 09:00, in 14 h 20 min" (app_endurance.cpp)
std::string launch_words(std::int64_t moment, std::int64_t now, const std::string& timezone);

// Said to a page that is annotated, and what it points at, drawn over it (app_notes.cpp).
const char* notes_page_script();
void paint_page_mark(Rid widget, RPainter* painter, float width, float height, const std::array<float, 4>& mark, const std::string& name);

class App {
public:
    void edit_agent_at(int line);  // the agent card's click: Source, caret on that line
    App(std::filesystem::path workspace, bool demo);
    ~App();

    bool create();
    void play_opening_score();
    void select_harness(Harness harness);
    void select_run_mode(int index);
    void select_watch_checks(bool enabled);
    void select_theme(int index);
    void start_with_prompt(const std::string& prompt);
    // Puts text in the chat composer without sending it (--draft), for scripted runs.
    void draft_prompt(const std::string& prompt);
    void open_endurance();
    void open_memory();
    void open_tesseract();
    void open_compare();
    // Writes the selected root frame (or every frame) as React + Tailwind to .stellar/exports,
    // copies it to the clipboard, and opens it in the code editor.
    void export_tesseract_react();
    // The canvas's pages (app_canvas_pages.cpp): the open one is .stellar/tesseract.json, the others wait in .stellar/canvas.
    std::vector<std::string> canvas_pages_;
    std::string canvas_page_;
    Rid canvas_menu_ = R_INVALID_ID;
    void load_canvas_pages();
    void save_canvas_pages();
    bool canvas_pages_free();
    bool canvas_name_free(const std::string& name, const std::string& except);
    void show_canvas_page(const std::string& name);
    void open_canvas_pages();
    void new_canvas_page();
    void rename_canvas_page();
    void delete_canvas_page();
    void start_tesseract_with_prompt(const std::string& prompt);
    void start_endurance_with_task(const std::string& task);
    // `stellar FOLDER` from a terminal: its tab, and this window in front. "" only brings it forward.
    void gather_stellar_files();
    void tell_moved_folders();
    void open_from_shell(const std::filesystem::path& folder);
    void open_code_file(const std::filesystem::path& path, int line = 0);
    void show_code_editor(bool open);
    std::string shortcut_label(const std::string& action) const;
    void pump();
    void update_reading_column();
    void set_run_state(const char* state);
    void apply_agent_title(const std::string& proposed);
    void sync_accessibility();
    void apply_pinch();
    // `subject` is what the action is done to (a task's title, cut when long) and `facts` its size and
    // where it goes; they stand in a card of their own above the sentence that says what happens.
    bool confirm(const std::string& title, const std::string& text, const std::string& action, bool destructive,
                 const std::string& subject = {}, const std::string& facts = {});
    bool confirming_ = false;
    void fit_tesseract_composer();
    void place_tesseract_text_editor(const TesseractNode& node, bool style);
    void render_proposal();
    void save_pending_wiki_edits();
    void rebuild_file_tree();
    void fill_file_tree(Rid parent, const std::filesystem::path& folder);
    void load_file_tree_folder(size_t node);
    void update_file_tree_icons();
    void update_workflow_canvas_colors();
    void pump_file_tree();
    // The Files explorer's menu and keys (app_files.cpp).
    static void file_tree_context(Rid tree, Rid item, float x, float y, void* user);
    static int file_tree_key(Rid tree, const REvent* event, void* user);
    void open_file_menu(const std::filesystem::path& target, bool directory, bool root, float x, float y);
    void fold_files();
    void refresh_files_tools();
    void file_action(int action, const std::filesystem::path& target, bool directory);
    void pump_file_actions();
    // Files dragged in the tree move into a folder; those of the file manager are copied there.
    static int file_tree_drop(Rid tree, const RDropEvent* event, void* user);
    void drop_files(const std::vector<std::filesystem::path>& sources, const std::filesystem::path& into, bool move);
    void open_file_tree_node(size_t index);
    void select_open_file();
    void follow_moved_file(const std::filesystem::path& from, const std::filesystem::path& to);
    void files_changed(const std::filesystem::path& show);
    Rid file_type_icon(const std::filesystem::path& path, bool directory);
    Rid skill_icon(const std::string& name);
    Rid code_language_icon(const std::string& language);
    void give_code_header(Rid label);
    // @ mentions in the chat and Tesseract composers read as chips (app_files.cpp).
    void refresh_mention_chips(Rid editor);
    struct SkillCall { size_t to = 0; std::string name, argument; Rid icon = R_INVALID_ID; };
    SkillCall skill_call_span(const std::string& line);
    Rid skill_mark();
    Rid run_action(Rid parent, const char* icon, const char* words, const char* tooltip, float height);
    void delete_sprite();
    void undo_sprite();
    // A run asked for from a studio place (the Stage, Sprites, Music) shows there while it works:
    // the flight strip in its composer, the file it writes marked in the list, and the steps beside
    // it; once it lands, Done stays a while (app_composer.cpp, fill_crew_work).
    std::string place_run_;                                 // "stage", "sprite", "score", or "" (Chat's)
    std::vector<std::string> recent_actions_;               // the run's last steps, oldest first
    std::chrono::steady_clock::time_point place_landed_at_{};
    bool place_was_running_ = false;
    int place_steps_ = 0;
    std::string place_written_;                             // the last file the run wrote in this workspace
    bool place_landed_recently() const;
    void fill_crew_work(Rid box, const char* who);
    std::string sprites_followed_;   // the file the workshop last opened because the crew wrote it
    void delete_cue();
    void set_studio_action(const char* icon, const char* words);
    bool run_working() const;
    bool pane_run_working() const;   // a run the studio pane's own button started
    bool ghosts_paused_ = false, ghosts_stopping_ = false;
    double ghosts_paused_at_ = 0;
    // The studio pane's guide: what the tab is, how to read it, what can be done (app_studio.cpp).
    bool studio_guide_ = true;
    void build_studio_guide();
    // The playtest's verdict and history (app_studio.cpp): problems first, the replay behind them.
    PlaytestVerdict playtest_verdict_;
    bool ghosts_all_ = false;                 // every play drawn, not only where players got stuck
    void build_playtest_verdict();
    std::vector<std::filesystem::path> look_files_;   // the Look tab's pictures, as their rows open them
    bool mention_chip_key(Rid editor, const REvent* event);
    bool mention_chips_busy_ = false;
    // What is being written belongs to its chat, in its workspace (app_files.cpp).
    void sync_composer_draft();
    std::string composer_draft_for(const std::string& thread) const;
    std::string composer_draft_key_;
    std::string proposal_thread_;               // the chat on screen when the knowledge proposal came
    std::map<std::string, std::string> composer_drafts_;
    std::map<Rid, size_t> mention_text_length_;
    // The Files view shows text, Markdown and SVG (with Edit | Preview) or a picture (app_files.cpp).
    enum class CodeKind { Text, Markdown, Svg, Image, Html, Video };
    static CodeKind code_kind_of(const std::filesystem::path& path);
    bool open_code_image(const std::filesystem::path& path);
    bool open_code_video(const std::filesystem::path& path);
    // Looked at, never edited: a picture or a film.
    bool code_is_shown_only() const { return code_kind_ == CodeKind::Image || code_kind_ == CodeKind::Video; }
    void apply_code_view();
    void fit_markdown_preview();      // the column's sides, as the page changes width
    bool preview_wide_ = false;       // Settings are the buttons beside Edit and Preview
    float preview_side_ = 24.0f;
    void set_code_preview(bool preview);
    void pump_code_image();
    static void code_preview_link(Rid label, const char* url, void* user);
    CodeKind code_kind_ = CodeKind::Text;
    bool code_preview_ = false;
    Rid code_image_texture_ = R_INVALID_ID;
    int code_image_stretch_ = -1;
    float code_svg_size_[2] = {0.0f, 0.0f};
    float code_image_inset_[4] = {24.0f, 8.0f, 24.0f, 24.0f};
    std::optional<std::string> ask_name(const std::string& title, const std::string& text, const std::string& initial, const std::string& action);
    void clamp_side_panes();
    void apply_platform_conventions();
    static void file_tree_selected(Rid tree, Rid item, void* user);
    std::string workspace_summary() const;
    Rid window() const;
    // An update asked for a restart: the window closes as usual and the new version starts (main.cpp).
    bool restart_requested() const { return restart_requested_; }
    bool has_animation_frames() const;
    bool has_run_timers() const;
    // Turns a freeze or runaway-memory report from an earlier session into an alert.
    // `restarted`: the last session ended because the GPU driver stopped answering, and started this one.
    void announce_watchdog_reports(bool restarted = false);
    // Says once that this start is the first of a new version.
    void announce_update();

private:
    Workspace workspace_;
    ThreadStore thread_store_;
    std::string run_state_ = "READY";  // the lead's state code (READY, RUNNING, …); run.state shows it in words
    bool has_chats_ = true;  // any chat at all, archived included (search and Archived wait for one)
    RecallStore recall_store_;
    // The store of the open workspace (src/core/store.hpp), opened when first needed; app_storage.cpp.
    std::shared_ptr<WorkspaceStore> store_gate_;
    std::shared_ptr<WorkspaceStore> workspace_store();
    void refresh_storage();
    bool storage_action(const std::string& name);
    CheckpointStore checkpoint_store_;
    GitMissionStore mission_store_;
    RecoveryStore recovery_store_;
    NotificationStore notification_store_;
    WorkspaceProfileStore profile_store_;
    // Workspace tabs: the roots open in this window. One workspace is live at a time; the others
    // are restored from their own .stellar state when their tab is selected.
    SessionStore session_;
    bool workspace_tabs_dirty_ = false;
    bool switching_workspace_tab_ = false;
    int workspace_tab_layout_ = -1;
    int workspace_tab_layout() const;
    bool workspace_tabs_collapsed() const;
    void refresh_workspace_tabs();
    void save_session();
    bool show_workspace(const std::filesystem::path& root);
    void open_workspace_tab(const std::filesystem::path& path);
    void activate_workspace_tab(int index);
    void close_workspace_tab(int index);
    void cycle_workspace_tab(int delta);
    void open_workspace_menu();
    bool capturing_shortcut_ = false;
    std::vector<std::string> notification_rows_;
    std::string notification_pick_;   // the alert open under its row, by id
    bool recovery_save_pending_ = false;
    std::chrono::steady_clock::time_point recovery_save_due_;
    std::string active_mission_id_;
    std::string selected_mission_id_;
    // The task whose diff and hunks are on screen; empty forces a reload (after a run, for one).
    std::string mission_diff_loaded_;
    // Set when a run ends; the Worktrees page refreshes once the process has really exited.
    bool mission_refresh_pending_ = false;
    void load_mission_diff(const std::string& mission_id);
    std::vector<std::string> mission_rows_;
    std::vector<std::string> mission_repository_rows_;
    bool loading_missions_ = false;
    // The task and run state the header's task indication was last drawn for.
    std::string mission_chrome_state_ = "-";
    EnduranceController endurance_;
    EnduranceStore endurance_store_;
    // Compare runs (app_compare.cpp): one task through two configurations in separate worktrees.
    CompareController compare_;
    std::vector<CompareConfig> compare_configs_;
    std::vector<std::string> compare_history_rows_;
    std::vector<std::string> compare_repository_rows_;
    std::array<std::string, 2> compare_output_shown_;
    std::array<std::string, 2> compare_diff_shown_;
    std::string compare_shown_id_;
    std::string compare_history_key_;
    bool loading_compare_ = false;
    void refresh_compare();
    void refresh_compare_history();
    void start_compare();
    void pump_compare();
    void keep_compare(int side);
    void review_compare(int side);
    void discard_compare();
    std::vector<EnduranceWorkflow> endurance_workflows_;
    std::map<std::string, int> endurance_nodes_;
    // A waypoint's labels and their size on screen: the canvas zooms out to frame the plan, and the
    // labels grow by as much so they still read at 14 and 12 (see sync_endurance_label_scale).
    std::vector<std::pair<Rid, float>> endurance_node_labels_;
    float endurance_label_zoom_ = 0.0f;
    void sync_endurance_label_scale();
    // The flight plan's own life: see Rnode_graph_set_journey.
    void advance_flight_plan();
    float flight_light_ = 1.0f;
    std::map<std::string, int> endurance_inputs_;
    std::map<std::string, int> endurance_outputs_;
    std::vector<std::string> endurance_run_rows_;
    int endurance_workflow_index_ = -1;
    int endurance_step_index_ = -1;
    int endurance_run_index_ = -1;
    bool endurance_loading_ = false;
    bool endurance_yaml_pending_ = false;
    bool endurance_graph_sync_pending_ = false;
    std::chrono::steady_clock::time_point endurance_yaml_due_;
    ComposerIndex composer_index_;
    // The file index walks the whole workspace, so it is built off the interface thread and swapped in by pump.
    std::future<ComposerIndex> composer_index_pending_;
    void finish_composer_index(bool wait);
    ThemeGallery theme_gallery_;
    TesseractCanvas tesseract_;
    SplashScreen splash_;
    void filter_settings();
    std::set<Rid> settings_hidden_rows_;
    std::map<Rid, float> composer_margins_;   // the side margin last given to each centred composer row   // rows the Settings search set aside, to bring back
    bool first_run_ = false;   // no workspace ever opened: the empty chat says where words go
    OpeningAudio opening_audio_;
    bool opening_sound_ = true;
    bool demo_;
    Rid window_ = R_INVALID_ID;
    Rid current_message_ = R_INVALID_ID;
    Rid pending_message_ = R_INVALID_ID;
    Rid activity_expander_ = R_INVALID_ID;
    Rid activity_rows_ = R_INVALID_ID;
    struct ImageAttachment {
        int number = 0;  // the N of its [Image #N] token in the prompt
        std::filesystem::path path;
        std::string mime_type;
        int width = 0;
        int height = 0;
        std::uintmax_t bytes = 0;
    };
    std::string current_text_;
    // Images pasted into each composer. One is sent only while its [Image #N] token is in the text,
    // so deleting the token drops the image and undoing the deletion brings it back.
    std::vector<ImageAttachment> composer_images_;
    std::vector<ImageAttachment> tesseract_images_;
    std::vector<ImageAttachment> queued_images_;
    std::vector<ImageAttachment> last_images_;
    std::array<std::vector<Rid>, 2> image_strip_textures_;
    std::array<std::string, 2> image_strip_key_;
    // Textures of the images shown in transcript messages; freed with the transcript.
    std::vector<Rid> transcript_textures_;
    int pending_image_removal_ = -1;  // packed number*2+tesseract, applied from the frame callback
    void clear_transcript();
    // The empty state of a chat with no messages (see show_chat_empty); invalid once it is gone.
    Rid chat_empty_ = R_INVALID_ID;
    Rid chat_empty_spacer_ = R_INVALID_ID;
    Rid chat_empty_line_ = R_INVALID_ID;
    Rid chat_empty_title_ = R_INVALID_ID;   // the empty chat's question
    Rid chat_empty_after_ = R_INVALID_ID;   // the spacer under it, so it sits above the middle
    Rid chat_empty_examples_ = R_INVALID_ID;
    float chat_empty_room_[2] = {0.0f, 0.0f};   // the room the empty chat was laid out for
    // Worktrees: the files and hunks of the one chosen, and what is open among them (App::show_mission_pick).
    std::vector<DiffFile> mission_files_;
    std::string mission_pick_file_, mission_pick_hunk_;
    std::vector<std::pair<std::string, std::string>> mission_pick_rows_;
    void show_mission_pick();
    std::string chat_empty_left_;           // the chat the first starter picks up again, when there is one
    bool chat_empty_automata_ = false;      // the empty chat on screen is Automata's (app_automata.cpp)
    bool automata_pane_open_ = false;       // a light was pressed: the pane is beside the awakening
    std::string automata_lights_;           // what the lights above the composer were drawn from
    bool automata_light_ready_ = false;
    std::vector<std::tuple<Rid, int, int>> automaton_face_options_;   // each choice's drawing, its part (colour, head, eyes, wears) and which one
    Rid automaton_face_popup_ = R_INVALID_ID, automaton_face_box_ = R_INVALID_ID;   // the picker: a popup under its face
    void open_automaton_faces();
    void refresh_automaton_faces();             // which choices are the chosen ones
    bool automata_log_open_ = false;            // "What happened" is shown; folded until asked for
    std::string automata_one_;                  // whose own place is open in the pane; empty: everyone, a line each
    std::string automata_tab_ = "talk";         // what of it is shown there: "talk", "goals", "journal" or "own" (what is its person's to set)
    bool automata_setup_ = false;               // "How they run" is open in place of everyone
    void show_automata_place();
    bool automata_review_wide_ = false;         // a pull request's page took the chat's room; given back when it closes
    bool automata_pane_folded_ = false;         // the pane is folded to a rail at the window's edge
    // A pull request decided from its card: armed by a first press, done by `gh` beside the app at the second.
    struct PullRequestResult { std::string address; bool merge = false, worked = false; std::string said; };
    std::map<std::string, std::chrono::steady_clock::time_point> automata_pr_armed_;
    std::set<std::string> automata_pr_busy_;
    std::map<std::string, std::string> automata_pr_done_;   // "Merged" or "Closed", until its author learns
    std::mutex automata_pr_mutex_;
    std::vector<PullRequestResult> automata_pr_results_;
    std::map<std::string, std::chrono::steady_clock::time_point> automata_mend_asked_;   // changes whose author was asked to bring them up to date, by worktree
    std::set<std::string> automata_heard_;
    struct AnswerCopy { Rid copy = R_INVALID_ID, body = R_INVALID_ID, card = R_INVALID_ID; float left = -6.0f, top = 0.0f; bool seen = false; };
    std::vector<AnswerCopy> answer_copies_;   // each answer's Copy, placed after its last word (tend_answer_copies)
    void tend_answer_copies();
    int automata_pane_back_ = 0;        // the pane gave way to a page opened from it: 4, with how it was (1 open, 2 folded)
    bool automata_past_open_ = false;   // Review's past work is unfolded
    bool automata_past_all_ = false;   // Review shows every past pull request, not the newest eight   // told messages the person pressed Done on, until the loop lets them go
    void decide_pull_request(const std::string& tag);
    // Closing a change of an automaton's: the person is asked why, in one line they may leave empty. False: they did not close it.
    bool close_with_reason(const std::string& subject, const std::string& name, std::string& why);
    void alert_automata();                             // what they did becomes an alert: needs you, finished, stuck
    std::int64_t automata_recap_since_ = 0;            // the person was away since then: what happened is told at the top of the pane; 0: nothing to tell
    std::int64_t automata_away_since_ = 0;             // the window stopped being the active one then; 0: it is
    std::int64_t automata_seen_written_ = 0;
    bool automata_seen_read_ = false;
    std::string automata_idea_draft_;
    void automaton_status_pill(Rid parent, const std::string& doing, const std::string& word);
    std::string automaton_status_shown_;        // what the capsule on its own page was drawn from
    std::chrono::steady_clock::time_point automata_pane_leaving_{};   // set while the folded pane slides away
    // An automaton's stamina as a cell: how many of its twelve cells are its day, and how much of it is spent.
    struct Stamina { int cells = 1; float spent = 0.0f; int home_cells = 12; bool setter = false; double step_cost = 0.0; };
    std::map<std::string, Stamina> stamina_;          // by slug, and slug + "/read" for the one on its card
    void place_stamina(double energy, bool set);        // the setter in an automaton's place: made once, then set from the file
    double place_energy() const;
    std::string stamina_pending_;                      // "slug\nname" of the one being set, written once the hand rests
    std::chrono::steady_clock::time_point stamina_changed_{};
    bool home_limit_pending_ = false;                  // the home's limit for a day is being set, written once the hand rests
    float automata_one_fit_ = -1.0f;            // the height one's own card was last given
    std::map<std::string, bool> automata_item_open_;   // the changes and words its person folded or opened themselves
    void fold_automata_item(const std::string& key);
    RSpring automata_gear_turn_{};
    static void paint_automata_gear(Rid widget, RPainter* painter, float width, float height, void* user);
    std::set<std::string> automata_unfolded_;   // whose journal is shown whole on its card
    std::set<std::string> automata_asked_;  // the talks whose words were already handed to a birth
    void automata_birth_from_talk();
    // One automaton's own page: its fields and its files as text.
    static constexpr int kAutomatonView = 7;
    std::string automaton_slug_;            // whose page it is
    int automaton_file_ = 0;                // 0 self.md, 1 goals.md, 2 journal.md
    bool automaton_chat_ = true;            // the talk with it is shown where its files are
    std::string automaton_form_base_;       // the fields as last taken from its file
    std::string automaton_text_base_;       // the text as last taken from the file, or written
    std::string automaton_text_of_;         // which file the editor holds
    std::set<std::string> automaton_skills_;
    std::string automaton_skills_shown_;
    std::string automaton_beats_shown_;
    bool automaton_arrives_ = false;        // the page was just opened: its parts come in
    std::string automaton_toggled_;         // the skill just pressed, to answer the press
    // Giving it skills: a plus at the end of the ones it has opens a picker under it, with a line to search and
    // three shelves (this workspace, the insignia switched on, this machine). What it missed twice leads its shelf.
    Rid automaton_skill_popup_ = R_INVALID_ID, automaton_skill_list_ = R_INVALID_ID, automaton_skill_find_ = R_INVALID_ID, automaton_skill_foot_ = R_INVALID_ID;
    std::vector<ShelfSkill> automaton_shelves_;         // read when the picker opens
    std::vector<std::string> automaton_skill_rows_;     // the names listed now, in order
    int automaton_skill_at_ = 0;                        // the row the arrow keys are on
    std::map<std::string, int> automaton_missed_;       // a skill it said it would have used: how many turns said so
    void open_automaton_skills();
    void fill_automaton_skills();
    void give_automaton_skill(const std::string& name);
    Rid automaton_skill_chip(Rid parent, const std::string& name, bool has);
    // A turn, whole: the sheet that opens from the "Now" strip (live) and from Read on a heartbeat (as it was).
    std::string turn_file_, turn_slug_, turn_name_, turn_thread_, turn_shown_, turn_rail_shown_;
    bool turn_follow_ = true;                           // new steps are followed to the end
    std::set<std::string> turn_unfolded_;               // the steps whose whole output is shown
    void setup_turn_sheet();
    void open_turn_sheet(const std::string& slug, const std::string& name, const std::string& log, const std::string& thread);
    bool close_turn_sheet();                            // false when it is not open
    void refresh_turn_sheet();
    bool turn_action(const std::string& name);
    bool automata_cards_arrive_ = false;    // the pane was just shown: its cards come in
    void open_automaton_page(const std::string& slug);
    void refresh_automaton_page();
    std::string automaton_form() const;
    Rid automata_mark(Rid parent, std::intptr_t seed, RColorRole role, int mood = 1);   // seed 0: the place of one not born
    // In the list of chats, a talk with the forge wears the portrait of the automaton it is about (the
    // ring of one not born when none is told apart), so it reads apart from the usual chats.
    Rid automaton_chat_sign(Rid parent, const ConversationThread& thread);
    // A card folds to its head (portrait, name, what it is doing) and the talk with it.
    std::set<std::string> automata_folded_;
    std::filesystem::path automata_folded_of_;
    std::set<std::string>& automata_folded();
    void fold_automaton(const std::string& slug);
    // Their minds: which model thinks and how hard, for a step and for a glance. Each is a switch whose
    // thumb slides to the chosen one, its leading edge ahead of its trailing one.
    struct MindSwitch {
        std::vector<std::string> values;
        std::vector<Rid> buttons;
        Rid thumb = R_INVALID_ID;
        bool bars = false;      // the effort: bars that fill, and none chosen is the harness's own
        int chosen = 0;
        RSpring left{}, right{};
        std::vector<RSpring> hover;
        std::vector<std::string> labels;       // the word of each value
        bool more = false;                     // more choices than cells: the last cell opens the rest as a menu
        std::function<void(int)> pick;         // told what was pressed (-1: an effort let go); writes it
    };
    Rid add_mind_switch(Rid row, const std::string& key, const std::string& title, const std::vector<std::pair<std::string, std::string>>& options,
                        bool bars, std::function<void(int)> pick, const std::string& what);
    static void mind_cell_pressed(Rid button, void* user);
    Rid mind_menu_ = R_INVALID_ID;
    std::string mind_menu_key_;
    // A chat's setup as the same component: the harness by its mark, the model, the effort, the mode (app_automata.cpp).
    void fill_run_mind();
    std::string run_mind_made_;
    std::map<std::string, MindSwitch> automata_minds_;
    std::map<std::string, std::string> automata_minds_harness_;   // what each mind's lines were last made for, by whose it is
    void fill_minds(Rid box, const std::string& scope, const MindValues& now, bool own);
    void choose_mind(const std::string& key, int index);
    static void paint_mind_switch(Rid widget, RPainter* painter, float width, float height, void* user);
    struct AutomatonFold { bool fold = true; float from = 0; std::chrono::steady_clock::time_point began; };
    std::map<std::string, AutomatonFold> automata_folds_;   // those moving now
    void pump_automata_folds();
    static void paint_automaton_mark(Rid widget, RPainter* painter, float width, float height, void* user);
    void show_automata_empty();
    void refresh_automata_empty();
    void show_chat_empty();
    void hide_chat_empty();
    void refresh_chat_empty();
    std::vector<ImageAttachment> sent_images(bool tesseract, const std::string& prompt);
    std::vector<std::string> context_attachment_paths_;
    std::map<std::string, Rid> tool_activity_status_;
    std::map<std::string, std::chrono::steady_clock::time_point> tool_started_;
    std::map<std::string, int> activity_kinds_;
    void set_activity_status(Rid label, const std::string& text, int color);
    void set_label_danger(Rid label, bool danger);
    void set_action_enabled(const char* name, bool enabled);
    void hide_error_retry();
    std::string activity_duration(const std::string& tool_id) const;
    int activity_count_ = 0;
    int activity_failed_ = 0;
    Rid activity_failed_label_ = R_INVALID_ID;
    // The closing line under a finished run's answer: its figures and next steps.
    Rid run_close_figures_ = R_INVALID_ID;
    Rid run_close_failed_ = R_INVALID_ID;
    Rid run_close_usage_ = R_INVALID_ID;
    Rid run_close_changes_ = R_INVALID_ID;
    Rid run_close_knowledge_ = R_INVALID_ID;
    size_t run_changed_files_ = 0;
    void add_run_close(bool stopped = false);
    bool run_close_stopped_ = false;
    void update_run_close_figures();
    void update_run_close_actions();
    void retire_run_close();
    void follow_transcript(bool always);
    float transcript_followed_offset_ = -1.0f;   // where Stellar last put the chat at its end
    bool transcript_following_ = true;           // the reader is at the end and new content keeps it there
    void capture_thread_run_close();
    void restore_thread_run_close(const ThreadRunClose& close, size_t index);
    // One finished run in the transcript: its changes card, team note and footer.
    struct TurnWidgets {
        Rid up = R_INVALID_ID, down = R_INVALID_ID;
        Rid figures = R_INVALID_ID, failed = R_INVALID_ID, cost = R_INVALID_ID;
        Rid input = R_INVALID_ID, output = R_INVALID_ID, cache = R_INVALID_ID;
        Rid feedback = R_INVALID_ID, reason = R_INVALID_ID;
    };
    TurnWidgets latest_turn_, asked_turn_;   // asked: the one whose answer waits for the person
    ThreadRunClose asked_close_;
    bool turn_compact_ = false;   // narrow Encore places: token counts in the tooltip
    void set_turn_compact(bool compact);
    std::map<size_t, TurnWidgets> turn_widgets_;   // by the index of the turn's RUN CLOSE message
    size_t latest_close_index_ = static_cast<size_t>(-1);
    std::vector<TurnFile> run_turn_files_;
    std::vector<TurnCommit> run_turn_commits_;
    std::string run_team_note_;
    std::string run_git_head_;
    std::string run_model_;
    PriceTable price_table_;
    static std::string take_team_note(std::string& text);
    void reset_turn_record();
    void collect_turn_commits();
    ThreadRunClose live_run_close() const;
    size_t upsert_run_close_message(const ThreadRunClose& close);
    void render_run_close(const ThreadRunClose& close, size_t index, bool latest, Rid parent = R_INVALID_ID);
    void render_thread_messages(const ConversationThread* thread);
    void apply_turn_figures(const TurnWidgets& widgets, const ThreadRunClose& close);
    Rid add_turn_icon_button(Rid parent, const char* icon, const char* tooltip, size_t index, void (*clicked)(Rid, void*));
    void colour_turn_label(Rid label, int role);
    std::string turn_answer(size_t index) const;
    std::string turn_prompt(size_t index) const;
    void refresh_turn_rating(size_t index);
    void rate_turn(size_t index, int rating);
    void send_turn_feedback(size_t index);
    void fork_thread_at(size_t index);
    void quote_turn(size_t index);
    void save_turn_as_note(size_t index);
    std::optional<ThreadRunClose> stored_run_close_;
    bool run_close_from_storage_ = false;
    std::string thread_run_error_;
    std::string last_finished_checkpoint_id_;
    std::string run_close_checkpoint_id_;
    bool saw_delta_ = false;
    float reading_pane_width_ = 0.0f;
    float reading_pane_height_ = 0.0f;
    std::chrono::steady_clock::time_point transcript_settle_until_{};   // the end may still move until then
    int transcript_follow_frames_ = 0;
    bool transcript_jump_ = false;               // the follow frames place a chat just opened: no glide to its end
    std::string status_destination_;
    std::string rendered_proposal_key_;
    bool threads_busy_ = false;
    struct FileTreeNode {
        Rid item = R_INVALID_ID;
        std::filesystem::path path;
        bool directory = false;
        bool loaded = false;
    };
    std::vector<FileTreeNode> file_tree_nodes_;
    Rid file_menu_ = R_INVALID_ID;
    // Folding in the code editor, and HTML shown as a page (app_code.cpp).
    Rid fold_menu_ = R_INVALID_ID;
    int fold_menu_line_ = 0;
    std::filesystem::path fold_seen_path_;
    int fold_seen_lines_ = -1;
    bool fold_possible_ = false;
    std::vector<int> foldable_methods() const;
    void open_fold_menu(float x, float y, int line);
    void fold_action(int action);
    bool code_right_click(const REvent* event);
    void refresh_code_tools();
    Rid web_view_ = R_INVALID_ID;
    std::filesystem::path web_path_;
    std::filesystem::file_time_type web_written_{};
    // What the page is made of besides its own file (styles, scripts, pictures), and when each was written.
    std::vector<std::pair<std::filesystem::path, std::filesystem::file_time_type>> web_parts_;
    bool web_changed_ = false;       // something was written: read again once it rests
    std::filesystem::file_time_type web_seen_{};
    Rid web_timer_ = R_INVALID_ID;
    Rid web_hint_timer_ = R_INVALID_ID;
    std::chrono::steady_clock::time_point web_left_at_{};   // when the preview was left; kept a while after
    bool web_full_ = false;
    void watch_web_files();
    void set_web_full(bool on);
    // Annotate (app_notes.cpp): notes on the page, sent as one run and settled one by one.
    PageNoteStore page_notes_;
    bool annotating_ = false, notes_fold_files_ = false, note_retype_ = false;
    PageNote note_pick_;                       // what was pointed at last
    std::string note_raw_;                     // its text as the page holds it, when it is nothing but text
    std::array<float, 4> note_rect_{};         // where it is in the preview
    std::vector<uint8_t> note_pixels_;
    std::array<float, 4> note_mark_{};                // what is pointed at, in the stage; nothing when empty
    std::string note_mark_name_;
    void paint_note_mark(Rid widget, RPainter* painter, float width, float height);
    void clear_note_mark();
    std::array<int, 2> note_pixels_size_{};
    int note_edit_ = 0;                        // the note in the box; 0: a new one
    size_t notes_seen_ = 0;
    std::string notes_signature_, notes_page_signature_, notes_shown_page_;
    std::vector<std::function<void()>> note_callbacks_;
    void setup_notes();
    void notes_workspace_changed();
    void settle_old_notes();
    void save_notes();
    std::string noted_page() const;
    std::vector<PageNote*> notes_here();
    bool notes_running();
    bool note_run_going(const std::string& checkpoint) const;
    void set_annotating(bool on);
    void annotate_page();
    void note_message(const std::string& said);
    void take_note_picture();
    void open_note_box(int edited);
    void dress_note_box();
    void close_note_box();
    void add_note(bool send);
    void save_retyped();
    void send_notes(std::vector<int> chosen);
    void follow_notes();
    std::vector<PageNote*> note_group(int one);
    bool swap_note(int one, bool before);
    void restore_notes();
    void settle_note(int one, bool keep);
    void note_again(int one);
    void record_note(int one, bool without);
    void render_notes_panel();
    void show_note(int one);
    void remove_note(int one);
    void clear_settled_notes();
    bool notes_action(const std::string& name);
    void pump_notes();
    void zoom_web(float amount);
    void web_message(const std::string& said);
    bool web_input(const REvent* event);
    std::chrono::steady_clock::time_point web_link_at_{};
    bool html_preview_ = false;      // Preview was the last choice for an HTML file
    void show_web_preview();
    static std::string file_url(const std::filesystem::path& path);
    void close_web_preview();
    std::map<std::string, Rid> folder_icons_;   // known folders in their colour (file_type_icon)
    std::filesystem::path file_menu_target_;
    bool file_menu_directory_ = false;
    std::vector<std::pair<Rid, int>> file_menu_items_;
    std::function<void()> file_pending_;
    std::filesystem::path file_clip_;           // cut or copied in the explorer, for Paste
    bool file_clip_cut_ = false;
    size_t file_tree_pressed_ = 0;              // the entry under a left press, which opens on the release: a drag may follow
    std::filesystem::path file_drop_folder_;    // the closed folder a drag rests on, and since when: it opens
    std::chrono::steady_clock::time_point file_drop_since_{};
    // Several entries chosen together in the explorer (Ctrl or Shift and a click): what Delete, Mention,
    // Copy paths and a drag act on. Nothing chosen inside a chosen folder is named twice.
    struct MarkedFile { std::filesystem::path path; bool directory = false; };
    std::vector<MarkedFile> marked_files();
    std::vector<MarkedFile> file_marked_;       // the ones the open menu, or the key pressed, is about
    bool file_tree_marking_ = false;            // the press under way adds to the choice: it opens nothing
    bool file_tree_right_press_ = false;        // a right press, until its menu opens
    std::string palette_scope_;                 // Find in folder: content search limited to this folder
    std::set<std::filesystem::path> file_tree_expanded_;
    Rid folder_icon_ = R_INVALID_ID;
    Rid copy_icon_ = R_INVALID_ID;
    Rid copied_icon_ = R_INVALID_ID;
    Rid copied_image_ = R_INVALID_ID;
    std::chrono::steady_clock::time_point copied_until_{};
    Rid file_icon_ = R_INVALID_ID;
    bool file_tree_building_ = false;
    std::string accessibility_key_;
    float endurance_graph_width_ = 0.0f;
    std::chrono::steady_clock::time_point endurance_graph_refit_at_{};
    // The step last clicked, kept in sight when the inspector opens over the canvas, and the
    // short glide that brings it out from under the drawer.
    int endurance_focus_node_ = -1;
    std::string endurance_graph_workflow_;  // the workflow the graph was last framed for
    // The legs of the flight plan: from step, to step, and the graph's link between them.
    struct EnduranceLeg { std::string from, to; int link = 0; };
    std::vector<EnduranceLeg> endurance_legs_;
    std::chrono::steady_clock::time_point endurance_clock_at_{};
    void refresh_endurance_clock();
    // The flight log under the flight plan: which step it is filtered to ("" all), whether it is folded,
    // and what was last drawn (run, lines, filter) so it is rebuilt only when that changes.
    void refresh_endurance_log();
    // A step's cargo: its kind (REPORT, FINDINGS, CHANGES, GATE) and the chip under its waypoint.
    std::pair<std::string, std::string> endurance_cargo(const EnduranceRun& run, const EnduranceStep& step) const;
    std::set<std::string> endurance_cargo_open_;  // run/step cards shown whole in the hold
    void fill_endurance_log(Rid rows, const EnduranceRun& run, const std::string& filter, bool live);
    std::string endurance_log_filter_;
    bool endurance_log_hidden_ = false;
    bool endurance_clock_hidden_ = false;   // the mission clock folded to its one line of figures
    std::tuple<std::string, size_t, std::string> endurance_log_shown_{};
    std::map<Rid, std::string> endurance_log_chips_;
    float endurance_glide_from_ = 0.0f, endurance_glide_to_ = 0.0f;
    std::chrono::steady_clock::time_point endurance_glide_start_{};
    // The sidebar divider is dragged by the app so its limits apply on the same frame (see window_event).
    int pane_drag_ = 0;
    float pane_drag_x_ = 0.0f;
    float pane_drag_left_ = 0.0f;
    float pane_drag_center_ = 0.0f;
    float pane_drag_right_ = 0.0f;
    bool drag_panes(const REvent* event);
    int agents_header_tab_ = -1;
    // Canvas pages: the dock at the foot of the canvas, as it was last placed (canvas width, canvas height, dock height).
    std::array<float, 3> tesseract_dock_place_{}, mission_dock_place_{};
    int mission_zoom_shown_ = -1;
    float place_canvas_dock(Rid shell, std::array<float, 3>& placed);
    bool composer_completion_pending_ = false;
    float editor_zoom_ = 1.0f;
    float interface_zoom_ = 1.15f;
    int theme_index_ = 0;
    bool memory_animation_active_ = false;
    bool gallery_animation_active_ = false;
    int settings_return_tab_ = 0;
    int settings_return_more_tab_ = 0;
    bool left_sidebar_visible_ = true;
    bool right_sidebar_visible_ = false;
    bool compact_interface_ = false;
    bool compact_restore_left_ = true;
    // A window too narrow for the navigation beside a page: it folds by itself and comes back with the room.
    bool narrow_window_ = false;
    bool narrow_folded_ = false;
    void refresh_narrow_window();
    void refresh_mission_tools();
    bool compact_restore_right_ = true;
    float left_sidebar_share_ = 300.0f;      // all three in the window's units
    float center_workspace_share_ = 1100.0f;
    float right_sidebar_share_ = 300.0f;

    // Owned through pointers so a run can leave with its workspace tab and come back (DetachedRun).
    // The runtime: it owns every agent process of this window (chat leads, knowledge reviews),
    // and a share serves it, so a paired device follows a chat running here.
    static std::filesystem::path knowledge_binary();
    std::unique_ptr<CoreService> core_ = std::make_unique<CoreService>(workspace_.root(), knowledge_binary());
    std::unique_ptr<HostedRun> lead_process_ = std::make_unique<HostedRun>(*core_);
    std::unique_ptr<HostedRun> wiki_process_ = std::make_unique<HostedRun>(*core_);
    Harness harness_ = Harness::ClaudeCode;
    std::string lead_agent_;            // who Chat talks to; chosen in the composer
    std::string working_lead_;          // the last one that was not Automata's forge: who work goes back to
    void bind_icon_buttons();           // every IconButton of the layout gets its drawn sign (nav_icons.cpp)
    void wear_icon(const std::string& place, const char* kind, bool filled = false);
    bool leave_forge();                 // out of the forge's talk, back to the agent that works (false: it is working)
    // The agent picker's rows, in order, and the agent each one names ("" for Manage agents…).
    std::vector<Rid> agent_picker_rows_;
    std::vector<std::string> lead_agent_menu_names_;
    void open_lead_agent_menu(Rid sender = R_INVALID_ID);
    void close_agent_picker();
    void place_composer_panel(const char* panel, const char* anchor, const char* shell, bool from_right);
    const AgentDefinition* lead_agent() const;
    void refresh_lead_agent();
    void change_lead_agent(const std::string& name);
    void complete_agent(const char* prefix);
    // Save feedback in the agent header: 0 nothing open, 1 saved, 2 unsaved changes, 3 saved a moment ago, 4 autosaved a moment ago.
    void update_agent_save_state();
    void refresh_agents_header();
    int agent_save_state_ = -1;
    // The agent as a crew card (src/ui/agent_card.cpp) or as its Markdown source.
    bool agent_card_ = true, agent_icons_open_ = false;   // the signs to choose from, under the card's head
    Rid agent_sign_button_ = R_INVALID_ID;
    std::string agent_card_text_;  // the source the card was built from
    void set_agent_card(bool card);
    void refresh_agent_card(bool force = false);
    bool agent_saved_flash_ = false;
    bool agent_saved_automatic_ = false;
    std::chrono::steady_clock::time_point agent_saved_until_{};
    void toggle_agent_docs();
    Harness run_harness_ = Harness::ClaudeCode;
    using RunMode = stellar::RunMode;
    RunMode run_mode_ = RunMode::Build;
    // Every lead event of the current run, and where its conversation stood when the prompt was
    // sent. Together they let the run be shown again from scratch after its tab was in the background.
    std::vector<ClaudeEvent> run_events_;
    size_t run_message_base_ = 0;
    size_t run_transcript_base_ = 0;
    // A run whose workspace tab is not the one on screen. Its process keeps working and its events
    // are kept unhandled; opening the tab replays them into the transcript, so the checkpoint,
    // alert and knowledge review happen then exactly as they would have in the foreground.
    struct DetachedRun {
        std::filesystem::path root;
        bool curating = false;  // the lead already finished on screen; only the knowledge review is left
        std::unique_ptr<HostedRun> lead;
        std::unique_ptr<HostedRun> wiki;
        std::vector<ClaudeEvent> events;
        std::vector<ClaudeEvent> wiki_events;
        bool finished = false;
        bool failed = false;
        std::chrono::steady_clock::time_point started;
        std::chrono::steady_clock::time_point finished_at;
        std::string thread_id;
        std::string session_id;
        std::string title;
        std::string transcript;
        std::vector<ThreadMessage> messages;
        Harness harness = Harness::ClaudeCode;
        std::string agent;
        Harness run_harness = Harness::ClaudeCode;
        RunMode run_mode = RunMode::Build;
        std::string checkpoint_id;
        std::map<std::string, std::pair<std::string, std::string>> tools;
        std::unique_ptr<CheckpointStore> recorder;   // its steps, while another workspace is on screen
        std::string last_prompt;
        std::vector<ImageAttachment> last_images;
        std::string queued_prompt;
        std::vector<ImageAttachment> queued_images;
        bool queued_tesseract = false;
        std::string queued_tesseract_context;
        bool run_tesseract = false;
        std::string run_tesseract_context;
        std::string wiki_output;
        double cost_usd = -1.0;
        std::uint64_t input_tokens = 0;
        std::uint64_t output_tokens = 0;
        bool usage_reported = false;
        std::string notification_id;
        Rid timer_label = R_INVALID_ID;
        int shown_seconds = -1;
    };
    std::vector<std::unique_ptr<DetachedRun>> detached_runs_;
    DetachedRun* detached_run(const std::filesystem::path& root);
    void detach_run(bool encore = false);
    // Encore (app_encore.cpp): up to four chats side by side, in named groups.
    struct EncoreState {
        std::string text;
        int role = 0;      // an RColorRole
        bool running = false;
        bool read = false; // landed and seen: no news dot on its tab
    };
    // A landed chat's state, with the verdict of its last run before the word (✓ checked, ! not built, ✕ failed).
    EncoreState landed_state(const std::vector<ThreadMessage>& messages) const;
    std::map<Rid, float> encore_band_widths_;   // the width each place's band was last said for (build_encore_header)
    struct EncorePreview {
        Rid frame = R_INVALID_ID, state = R_INVALID_ID, ask = R_INVALID_ID, answer = R_INVALID_ID, figures = R_INVALID_ID, scroll = R_INVALID_ID;
        Rid steps = R_INVALID_ID;   // the last steps of a run working here out of focus (fill_encore_steps)
        size_t steps_events = 0;    // the run's events when they were last drawn
        size_t messages = 0;
        float offset = -1.0f;   // the scroll position to restore; -1 follows the end
        Rid header = R_INVALID_ID;
        int settle = 0;         // frames left before a new place is scrolled into position and shown
        bool stale = false;     // its chat changed: draw it again
        Rid replaces = R_INVALID_ID;   // the old drawing of this place, removed once this one sits right
        Rid row = R_INVALID_ID;
        Rid composer_row = R_INVALID_ID;
        Rid editor = R_INVALID_ID;   // its composer's text: the draft of its chat
        Rid setup = R_INVALID_ID;   // its run setup chip's words, kept in step by refresh_run_setup_summary
        Harness harness = Harness::ClaudeCode;
        std::string thread;
        int slot = 0;
        bool finished = false;
    };
    void fill_encore_steps(EncorePreview& preview, const DetachedRun& run);
    EncoreStore encore_{std::filesystem::path{}};
    SoloStore solo_;
    bool solo_pick_open_ = false;                  // the New chat card is up
    std::string solo_pick_thread_;                 // the chat a folder is being chosen for; "" for a new one
    bool solo_pick_stack_ = false;                 // the new chat goes on the one in focus, as a second tab
    int solo_pick_index_ = 0;
    std::string solo_tab_shown_;                   // what the solo tab last showed
    int solo_waiting_ = 0;                         // chats on the wall that wait for the person, looked at twice a second
    std::chrono::steady_clock::time_point solo_waiting_looked_{};
    std::filesystem::path solo_back_;              // the workspace Alt+` returns to
    std::string solo_next_folder_;                 // the folder of the chat about to be made
    int solo_focus_wait_ = 0;                      // frames until the new chat's composer takes the caret
    std::vector<std::string> solo_pick_folders_;   // "" is the Scratch; the row after the last is Another folder
    std::string solo_panel_shown_;                 // what the Session panel last drew, to draw again only on a change
    std::chrono::steady_clock::time_point solo_panel_looked_{};
    std::vector<std::unique_ptr<std::function<void()>>> solo_calls_;
    std::vector<std::unique_ptr<DetachedRun>> encore_runs_;   // chats working while not on screen
    std::vector<EncorePreview> encore_previews_;
    std::vector<std::function<void()>> encore_pending_;       // run by pump_encore, outside callbacks
    std::vector<std::string> encore_thread_selection_;
    Rid encore_ghost_ = R_INVALID_ID;
    Rid encore_focus_state_ = R_INVALID_ID;
    Rid encore_group_menu_ = R_INVALID_ID;
    bool encore_dragging_ = false;
    bool encore_ready_ = false;
    bool encore_header_dirty_ = false;
    int encore_shown_second_ = -1;
    int encore_scroll_frames_ = 0;
    float encore_live_offset_ = -1.0f;
    int encore_live_frames_ = 0;
    std::map<std::string, float> encore_scroll_memory_;   // thread → offset, -1 at the end
    float encore_scroll_state(Rid scroll) const;
    void encore_scroll_to(Rid scroll, float share);
    std::string encore_renaming_;
    std::string encore_renaming_group_;
    std::string encore_menu_group_;
    Rid encore_chat_menu_ = R_INVALID_ID;
    std::string encore_menu_thread_;
    struct EncoreMenuItem { Rid item; int action; int target; };
    std::vector<EncoreMenuItem> encore_menu_items_;
    std::string encore_drag_thread_;
    std::string encore_state_signature_;
    float encore_drag_x_ = 0.0f, encore_drag_y_ = 0.0f;
    void setup_encore();
    void load_encore();
    // Solo (app_solo.cpp): a session with no project, each chat in a folder of its own, a Scratch and a shared memory.
    void setup_solo();
    void load_solo();
    void open_solo(const std::filesystem::path& session = {});
    bool solo_action(Rid sender, const std::string& name);
    bool solo_key(const REvent* event);
    void pump_solo();
    void solo_new_chat(bool stack);
    void open_solo_picker(const std::string& thread, bool stack);
    void close_solo_picker();
    void render_solo_picker();
    void solo_choose(int index);
    void solo_give(const std::string& folder);
    std::string solo_where(const std::string& thread) const;
    void solo_next_waiting();
    void solo_open_harness(const std::string& thread);
    bool solo_wall_tried_ = false;                 // an emptied wall was asked to open again
    void solo_show_changes(const std::string& thread);
    void solo_from_shell(const std::filesystem::path& folder);
    void solo_name_folder(std::string& prompt);
    std::vector<std::string> solo_folders() const;
    bool solo_offers_folders(Rid editor) const;
    std::filesystem::path solo_memory_place() const;
    void toggle_solo_panel();
    void render_solo_panel();
    void solo_keep_file(const std::filesystem::path& file);
    void refresh_solo_tab();
    void solo_jump();
    bool solo_pinned(const std::filesystem::path& root) const;
    std::string encore_add_chat(bool stack);
    void save_encore();
    std::string ensure_current_thread();
    void toggle_encore();
    void enter_encore();
    void leave_encore();
    DetachedRun* encore_run(const std::string& thread);
    bool switch_chat(const std::string& thread);
    void encore_focus(int slot, int index);
    void encore_drop(const std::string& thread, int slot);
    void encore_close(int slot);
    void encore_take_out(const std::string& thread);
    void encore_chat_menu_at(int slot, int index, float x, float y);
    void open_encore_chat_menu(const std::string& thread, float x, float y);
    void encore_chat_action(const std::string& thread, int action, int target);
    void encore_maximize(int slot);
    void encore_open_selection(bool stack);
    void encore_activate_group(const std::string& group_id);
    void encore_new_group();
    void encore_new_chat();
    void encore_delete_group(const std::string& group_id);
    EncoreState encore_state(const std::string& thread) const;
    std::string encore_title(const std::string& thread) const;
    void colour_label(Rid label, int role);
    Rid encore_icon_button(Rid parent, const char* icon, const char* tooltip, int slot, void (*clicked)(Rid, void*));
    void style_encore_band(Rid band, bool live);
    // The shown chat's tab in a place: a folder tab joined to the chat under it, its two edges on
    // springs so a switch stretches it across like glue before the trailing edge catches up.
    struct EncoreGlue {
        RSpring left{}, right{};
        Rid cell = R_INVALID_ID;
        // The other tabs (cell, button): a hovered one rises as a faint folder tab of its own.
        std::vector<std::pair<Rid, Rid>> others;
        std::array<RSpring, 12> hover{};
        float target_left = -1.0f;
        bool rightward = true;
    };
    std::array<EncoreGlue, 4> encore_glue_{};
    EncoreGlue workspace_glue_{};
    bool panes_sized_ = false;
    float header_fill_[4] = {0.0f, 0.0f, 0.0f, 1.0f}, header_line_[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    void paint_workspace_glue(Rid widget, RPainter* painter, float width, float height);
    void place_header_patch();
    // Dragging a workspace tab along the header: it follows the pointer, and trades places with a
    // neighbour when it passes the neighbour's middle. `rest` is where the row would put it.
    struct WorkspaceDrag {
        Rid pill = R_INVALID_ID;
        bool armed = false, moving = false, moved = false;
        float press_x = 0.0f, grab = 0.0f, rest = 0.0f;
        size_t tabs = 0;
    };
    WorkspaceDrag workspace_drag_{};
    bool workspace_drag_click_ = false;           // the release that ends a drag is not a click
    // The strip's first tab: as wide as its words, like the others (fit_first_tab).
    struct FirstTab {
        Rid pill = R_INVALID_ID, tab = R_INVALID_ID, name = R_INVALID_ID;
        std::string full, brief;      // its name, and the name as a tab of its own width shows it
        float around = 0.0f;          // what the tab holds beside the name
        float width = 0.0f;           // 0: as wide as its words
        bool folded = false;          // the one button of a folded strip: its counts are not cut
        bool moved = false;           // the divider moved: the tab's shape goes with it, with no spring
    } workspace_first_;
    void fit_first_tab();
    float sidebar_divider() const;    // in the window, or -1 with no sidebar
    std::vector<Rid> workspace_pills_;            // one per tab, in order; empty when folded
    std::map<Rid, float> workspace_slides_;       // how far each tab is drawn from its place
    std::chrono::steady_clock::time_point workspace_slide_at_{};
    Rid workspace_lifted_ = R_INVALID_ID;         // the tab held, until every tab is in its place
    int workspace_tab_drag(Rid pill, const REvent* event);
    void slide_workspace_tab(Rid pill, float offset);
    void settle_workspace_tabs();
    // The active workspace tab's span on the header ground (`ground_x` the ground's left in the
    // window), from its glue: which pane its middle stands over, the divider between the panes
    // (-1 when the navigation is folded), and the sides that stand on that divider without a foot.
    struct TabSpan {
        float left = 0.0f, right = 0.0f, divider = -1.0f;
        bool left_foot = true, right_foot = true, on_side = false;
    };
    TabSpan workspace_tab_span(float ground_x) const;
    std::string header_patch_class_;
    Rid add_encore_glue(Rid band, int slot);
    void paint_encore_glue(Rid widget, RPainter* painter, float width, float height);
    void dock_composer(Rid shell, Rid line, bool docked);
    bool in_endurance(const std::string& thread) const;
    void new_outside_chat();
    std::string encore_outside_thread_;   // the Chat chat to come back to when Endurance is left
    // The heading over a message: the lead's answers are stored as "ORCHESTRATOR" but read under
    // the name of the agent the chat is with ("ELENTARI"); other roles show as they are.
    std::string role_heading(const std::string& role, const std::string& agent) const;
    std::string thread_agent(const std::string& thread) const;
    Rid build_encore_header(Rid header, int slot, bool live);
    void style_encore_frame(Rid frame, bool focused);
    void build_encore_preview(int slot, int column, int row, Rid replaces = R_INVALID_ID);
    // A focus move in Encore, done in steps so nothing is seen empty or scrolling (encore_focus).
    struct EncoreSwitch {
        int stage = 0;          // 0 none, 1 drawing the place of the chat leaving, 2 rebuilding the live chat
        int slide = 0;          // within one place: +1 the chat arrives from a tab on the right, -1 the left
        std::string from, to;
        int from_slot = -1;
        int reveal = 0;          // frames the arriving place stays over the shown live chat
        bool revealed = false;
        int next_slot = -1, next_index = -1;   // a focus asked for during the move
        std::chrono::steady_clock::time_point began{};   // a move that waits longer finishes anyway
    };
    EncoreSwitch encore_switch_;
    bool encore_layout_deferred_ = false;
    void advance_encore_switch();
    void build_encore_ghost(int column, int row, bool beside);
    void encore_set_cell(Rid widget, int column, int row);
    int encore_cells_ = 1;
    bool encore_portrait_ = false;   // the grid is taller than wide: two places stack
    void encore_layout(bool rebuild = false);
    void pump_encore();
    bool encore_busy() const;
    void refresh_encore_sidebar();
    void open_encore_group_menu(const std::string& group_id, float x, float y);
    void toggle_thread_selection(const std::string& thread);
    void refresh_thread_selection();
    bool thread_selected(const std::string& thread) const;
    int encore_chat_drag(Rid button, const REvent* event);
    int thread_row_drag(Rid button, const REvent* event, const std::string& thread, const std::string& title);
    void finalize_encore_runs(const std::filesystem::path& root);
    void attach_run(DetachedRun& run);
    void pump_detached_runs();
    // Ends a background run that will not be shown again: stops it, saves the answers it produced
    // to its chat and closes its checkpoint.
    void finalize_detached_run(DetachedRun& run);
    bool run_tesseract_ = false;
    bool queued_tesseract_ = false;
    int run_setup_return_tab_ = 0;
    std::string run_tesseract_context_;
    std::string queued_tesseract_context_;
    std::optional<std::string> tesseract_context_override_;
    std::string queued_prompt_;
    int send_button_key_[2] = {-1, -1};
    std::string last_prompt_;
    bool last_run_failed_ = false;
    std::chrono::steady_clock::time_point run_started_;
    double run_elapsed_seconds_ = 0.0;
    int displayed_elapsed_seconds_ = -1;
    double run_cost_usd_ = -1.0;
    std::uint64_t run_input_tokens_ = 0;
    std::uint64_t run_output_tokens_ = 0;
    std::uint64_t run_cache_tokens_ = 0;
    bool run_usage_reported_ = false;
    bool run_receipt_unrecorded_ = false;
    bool run_receipt_active_ = false;
    std::string active_run_notification_id_;
    std::chrono::steady_clock::time_point last_autosave_notification_;
    std::string current_action_ = "Waiting for a task";
    std::string session_id_;
    std::string wiki_output_;
    std::string transcript_text_;
    std::string run_title_;
    std::string current_thread_id_;
    std::vector<ThreadMessage> thread_messages_;
    std::vector<std::string> thread_rows_;
    bool show_archived_ = false;
    // Chat rows are rebuilt from the frame callback, never inside a row's own click.
    bool threads_dirty_ = false;
    std::string renaming_thread_;            // the chat whose row is a text field right now
    std::string pending_thread_open_, pending_thread_archive_, pending_thread_rename_;
    struct ThreadRowWidgets { Rid open = R_INVALID_ID, more = R_INVALID_ID, age = R_INVALID_ID; };
    std::vector<ThreadRowWidgets> thread_row_widgets_;
    Rid thread_menu_ = R_INVALID_ID;
    std::string thread_menu_thread_, thread_menu_target_, pending_thread_menu_;
    bool thread_menu_at_pointer_ = false;    // opened by a right click, so it opens where the pointer is
    float thread_menu_x_ = 0.0f, thread_menu_y_ = 0.0f;
    std::map<std::string, Rid> icon_textures_;
    Rid icon_texture(const std::string& name);
    // The sign of an agent's kind (ui/icons/kind-*.png, Team for a lead), or R_INVALID_ID: none.
    Rid agent_kind_icon(bool orchestrator, const std::string& category);
    Rid agent_sign(const AgentDefinition& agent);
    void pick_agent_icon(const std::string& icon);
    void open_agent_icons(bool open);
    void archive_thread(const std::string& thread_id);
    void rename_thread(const std::string& thread_id, const std::string& title);
    void pump_threads();
    // Keyboard: a row that had the focus keeps it when the list is rebuilt or its rename ends.
    Rid thread_rename_input_ = R_INVALID_ID;
    std::string thread_rename_shown_;
    static int thread_row_key(Rid widget, const REvent* event, void* user);
    // Tab leaves a prompt editor instead of indenting it: +1 forward, -1 back, done by pump_keyboard.
    int composer_tab_ = 0;
    Rid composer_tab_editor_ = R_INVALID_ID;
    // Tab pressed while an overlay is open: the focus is kept inside it (+1 forward, -1 back).
    int overlay_tab_ = 0;
    // The control that had the focus when an overlay opened, and the centre view it was in.
    Rid overlay_return_focus_ = R_INVALID_ID;
    bool overlay_return_clicked_ = false;   // it was opened by a click, not from the keyboard
    Rid typing_focus_ = R_INVALID_ID;       // the field last written in
    void note_typing_focus();
    int overlay_return_tab_ = 0;
    Rid open_overlay() const;
    void remember_overlay_focus();
    bool restore_overlay_focus();
    bool composer_tab_key(Rid editor, const REvent* event);
    void pump_keyboard();
    // The views beside the chat: Escape releases a code editor so the next Tab leaves it, step
    // canvases answer the keyboard, and borderless lists show that they have the focus.
    Rid editor_released_ = R_INVALID_ID;
    Rid editor_tab_restore_ = R_INVALID_ID;
    void setup_keyboard();
    static int editor_tab_key(Rid editor, const REvent* event, void* user);
    static int list_focus_key(Rid list, const REvent* event, void* user);
    static int step_graph_key(Rid graph, const REvent* event, void* user);
    static void live_graph_selected(Rid graph, int node, void* user);
    // A canvas the app paints has no ring from the toolkit: it is drawn here when the toolkit says
    // the focus ring shows.
    // The marketplace list whose row had the focus when the lists were rebuilt.
    Rid catalog_refocus_ = R_INVALID_ID;
    void paint_canvas_focus(Rid canvas, RPainter* painter, float width, float height);
    // The zoom value last written to the Tesseract header's stepper.
    std::string tesseract_zoom_text_;
    std::vector<std::string> recall_rows_;
    std::vector<Rid> recall_result_rows_;
    int recall_selected_ = -1;
    std::string active_checkpoint_id_;
    std::string selected_checkpoint_id_;
    std::vector<std::string> checkpoint_rows_;
    std::vector<VerificationCheck> active_checks_;
    std::future<VerificationCheck> rerun_future_;
    // "Initialize Git here" runs off the interface thread: git add walks the whole folder.
    std::future<std::string> git_init_future_;
    bool git_init_running_ = false;
    bool git_init_from_compare_ = false;
    void finish_initialize_git(const std::string& error);
    bool verification_rerun_running_ = false;
    bool watch_checks_ = false;
    bool vector_recall_ = true;
    // Mission chatter: the live line under a working run (src/chatter.hpp). Off shows "Working".
    bool mission_chatter_ = true;
    // A run's moments, drawn over the composer (src/ui/moments.cpp).
    enum class Moment { None, Launch, Landing, Failure };
    Moment moment_ = Moment::None;
    std::chrono::steady_clock::time_point moment_start_{};
    void play_moment(Moment moment);
    void paint_moment(Rid widget, RPainter* painter, float width, float height);
    void paint_stream_caret(Rid widget, RPainter* painter, float width, float height);
    // The landed turn's figures count up once (start_count_up).
    Rid count_up_timer_ = R_INVALID_ID;
    std::chrono::steady_clock::time_point count_up_start_{};
    void start_count_up();
    void step_count_up();
    std::string landed_thread_;  // the chat whose run just landed: its row says so for a few seconds
    std::chrono::steady_clock::time_point landed_until_{};
    float planet_spin_ = 0.0f;  // the status bar planet's own turn (it turns while pointed at)
    std::chrono::steady_clock::time_point planet_hover_last_{};
    SkyGrowth knowledge_growth_;
    int knowledge_sky_records_ = 0;  // accepted records, for the Knowledge header's constellation
    bool rendering_thread_ = false;  // render_thread_messages: cards fade in, they do not rise
    bool landing_sound_ = false;  // Settings' Sound on landing (off by default)
    CueAudio landing_cue_, failure_cue_;
    void play_cue(bool failed);
    bool reduce_motion_ = false;  // Settings' Reduce motion; the system's setting applies as well
    void apply_motion();
    Chatter chatter_;
    Rid chatter_row_ = R_INVALID_ID;
    Rid chatter_glyph_ = R_INVALID_ID;
    Rid chatter_verb_ = R_INVALID_ID;
    Rid chatter_detail_ = R_INVALID_ID;
    std::size_t chatter_chars_ = 0;
    int chatter_pulse_ = -1;
    int strip_glyph_theme_ = -1;
    std::string chatter_phrase_;   // the crew's phrase for the run now ("Doing orbital mechanics…")
    bool watch_due_pending_ = false;
    std::chrono::steady_clock::time_point watch_due_;
    std::string rerun_checkpoint_id_;
    std::string rerun_check_id_;
    std::vector<Diagnostic> verification_diagnostics_;
    std::vector<std::string> mission_hunk_ids_;
    int current_verification_ = -1;
    enum class PaletteMode { Commands, Files, Content, Spaces };   // Spaces: the + menu (new, clone, open, recent)
    struct PaletteEntry {
        std::string action;
        std::filesystem::path path;
        int line = 0;
        // The + menu's rows: a workspace to open, a Git address to clone, or the words of a new space.
        std::filesystem::path space;
        std::string address, idea;
        bool recent = false;
    };
    PaletteMode palette_mode_ = PaletteMode::Commands;
    std::vector<PaletteEntry> palette_entries_;
    std::vector<Rid> palette_command_rows_;
    int palette_selected_ = -1;
    bool palette_search_pending_ = false;
    int palette_return_tab_ = 0;
    std::chrono::steady_clock::time_point palette_search_due_;

    std::vector<std::filesystem::path> repositories_;
    std::vector<AgentDefinition> agents_;
    std::vector<WikiNote> notes_;
    std::vector<int> agent_rows_;
    std::vector<int> note_rows_;
    // Renaming a note from its row (app_note_rename.cpp).
    int note_action_row_ = -1, note_renaming_ = -1;
    bool note_rename_focused_ = false;
    std::array<float, 4> note_action_place_{}, note_field_place_{};
    void setup_note_actions();
    void start_note_rename(int row);
    void finish_note_rename(const std::string& name, bool keep);
    void update_note_actions();
    // Stellar insignia (app_insignia.cpp).
    struct InsigniaRow { std::string id; Rid toggle = R_INVALID_ID, here = R_INVALID_ID, status = R_INVALID_ID; };
    std::vector<InsigniaRow> insignia_rows_;
    struct InsigniaFetch { std::string id; std::future<std::string> result; };
    std::vector<InsigniaFetch> insignia_fetches_;
    std::map<std::string, std::string> insignia_errors_;
    std::vector<InsigniaSkill> insignia_active_;
    std::map<std::string, std::string> insignia_by_skill_;   // lower-case skill name → its insignia
    std::string run_insignia_;
    Rid run_answer_body_ = R_INVALID_ID;
    Rid insignia_patch(const std::string& id);
    void setup_insignia();
    void wear_insignia(const std::string& id, bool on);
    bool insignia_fetching(const std::string& id) const;
    void pump_insignia();
    void refresh_insignia();
    bool skill_task(const std::string& prompt);
    // Stellar commands (app_commands.cpp).
    std::map<Rid, std::function<void()>> command_actions_;
    void command_card(const std::string& line, const std::string& result, bool ok, std::vector<std::pair<std::string, std::function<void()>>> actions);
    bool run_stellar_command(const std::string& message);
    bool keep_run_title_ = false;
    // Take it to the next message (app_take.cpp).
    struct TakePiece {
        std::string key;
        bool shown = false;
        std::chrono::steady_clock::time_point since{};
        float scroll = 0.0f;
        int kind = 0, row = 0, rows = 0;
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        float pill_x = 0.0f, pill_y = 0.0f, pill_w = 0.0f, pill_h = 0.0f;
        std::string text, row_text, column_name, row_name, column_text, table_text;
    } take_;
    struct TakenPiece { std::string text, source, shown; };   // `shown`: what the chip says, when not the text
    std::vector<TakenPiece> taken_pieces_;
    std::map<Rid, size_t> taken_piece_buttons_;
    std::vector<Rid> answer_bodies_;   // the lead's answers on screen, whose pieces can be taken
    void setup_take();
    void hide_take();
    void update_take();
    void take_action(int what);
    void refresh_taken_pieces();
    std::string taken_pieces_block();   // a handoff keeps the chat's name though its session starts again
    void note_insignia_use(const std::string& text);
    void wear_answer_insignia();
    void mark_answer_insignia(Rid body, const std::string& id);
    int current_agent_ = -1;
    int current_note_ = -1;
    bool current_agent_modified_ = false;
    bool current_note_modified_ = false;
    bool loading_agent_ = false;
    bool loading_note_ = false;
    std::vector<GraphOperation> knowledge_records_;
    int current_knowledge_ = -1;
    std::string open_knowledge_id_;  // the record shown in Knowledge, kept across list rebuilds
    MemoryUniverse memory_;
    std::filesystem::path current_code_path_;
    bool current_code_modified_ = false;
    bool loading_code_ = false;
    bool code_autosave_pending_ = false;
    bool agent_autosave_pending_ = false;
    bool note_autosave_pending_ = false;
    std::chrono::steady_clock::time_point code_autosave_due_;
    std::chrono::steady_clock::time_point agent_autosave_due_;
    std::chrono::steady_clock::time_point note_autosave_due_;

    std::optional<WikiProposal> proposal_;
    int lead_node_ = 0;
    int lead_output_ = 0;
    std::map<std::string, int> subagent_nodes_;
    // The crew in orbit (src/ui/crew_orbit.cpp): one moon per subagent, in the order they left.
    struct CrewMoon {
        std::string id, name;
        Rid sign = R_INVALID_ID;
        int state = 0;  // 0 working, 1 complete, 2 failed
        std::chrono::steady_clock::time_point started{}, ended{};
    };
    std::vector<CrewMoon> crew_;
    void crew_launch(const std::string& id, const std::string& name, Rid sign);
    void crew_end(const std::string& id, bool failed);
    void paint_crew_orbit(Rid widget, RPainter* painter, float width, float height);
    std::map<std::string, Rid> subagent_status_;

    Rid id(const char* name) const;
    // The status bar: a passing note clears 8 s after it was seen; a failure stays until the next
    // note. With `action` the note is a link that runs it (e.g. proposal.open).
    void set_status(const std::string& text, const char* action = nullptr);
    void expire_status();
    std::string status_action_;
    Rid status_timer_ = R_INVALID_ID;
    bool status_sticky_ = false;
    void refresh_workspace();
    void refresh_lists();
    void refresh_threads();
    void toggle_archived_threads();
    void archive_selected_thread();
    void new_thread();
    void open_thread(const std::string& id);
    void save_thread();
    void refresh_composer_index();
    void composer_changed();
    void complete_composer(const char* prefix, Rid editor = R_INVALID_ID);
    bool composer_token_complete() const;
    void update_context_summary();
    bool paste_image(bool tesseract);
    void remove_image(bool tesseract, int number);
    void clear_images();
    void refresh_image_attachment(bool tesseract);
    // A long pasted text, folded (app_paste.cpp): its token is in the prompt and its capsule over the box.
    struct PastedText {
        int number = 0;   // the N of its [Pasted text #N] token in the prompt
        std::string text;
        PastedSummary summary;
        std::vector<PastedRow> rows;   // its miniature
        std::chrono::steady_clock::time_point born;
        Rid thumb = R_INVALID_ID, size_label = R_INVALID_ID;
        bool counting = false;   // its first figure is still counting up
    };
    std::array<std::vector<PastedText>, 2> composer_pastes_;   // the chat's composer, Tesseract's
    std::array<std::string, 2> paste_strip_key_;
    int pending_paste_action_ = -1;   // packed number*4 + unfold*2 + tesseract, applied from the frame callback
    // Right after a fold, Ctrl+Z puts the text in the box: while the box still reads as the fold left it.
    struct PasteUndo { std::string after; int number = 0; bool tesseract = false; bool valid = false; } paste_undo_;
    struct PasteFold { int number = 0; std::chrono::steady_clock::time_point start; bool active = false; } paste_fold_;
    // The pasted texts of the messages on screen: what their capsules draw and open.
    struct SentPaste { std::string text; PastedSummary summary; std::vector<PastedRow> rows; };
    std::vector<std::unique_ptr<SentPaste>> sent_pastes_;
    std::vector<PastedText>& pastes_for(bool tesseract);
    void setup_paste();
    bool paste_text(bool tesseract, const std::string& text);
    void remove_paste(bool tesseract, int number);
    void unfold_paste(bool tesseract, int number);
    bool undo_paste_fold(Rid editor);
    std::string expand_pastes(bool tesseract, const std::string& prompt);
    void refresh_paste_strip(bool tesseract);
    void paint_paste_fold(Rid widget, RPainter* painter);
    void add_sent_paste(Rid box, const PastedBlock& block, bool whole_message = false);   // (whole_message: a long message folded, not a paste)
    void open_text_reader(const std::string& title, const std::string& size, const std::string& text);
    bool close_text_reader();   // false when it is not open
    // The picture viewer (app_composer.cpp): a thumbnail in a composer or a picture in a message,
    // clicked, shows as large as the window allows.
    void setup_image_viewer();
    void make_viewable(Rid picture, const std::string& path, const std::string& caption);
    void view_image(size_t index);
    bool close_image_viewer();   // false when it is not open
    std::vector<std::pair<std::string, std::string>> viewable_images_;   // path, caption
    Rid image_viewer_texture_ = R_INVALID_ID;
    // A picture a run made, in the panel at the right beside the talk (app_composer.cpp): the pictures
    // it is one of, and which is shown. A click on it shows it large.
    std::vector<std::filesystem::path> side_pictures_;
    size_t side_picture_ = 0;
    bool picture_pane_wide_ = false;
    static constexpr float kPicturePane = 560.0f;   // the panel's width while it shows a picture
    // The picture rows of the turns on screen: each row's handle names its turn's pictures and which it is.
    std::vector<std::pair<std::vector<std::filesystem::path>, size_t>> turn_pictures_;
    std::size_t turn_pictures_base_ = 0;
    Rid side_picture_texture_ = R_INVALID_ID;
    static bool shows_as_picture(const std::filesystem::path& path);
    void show_pictures(std::vector<std::filesystem::path> pictures, size_t index);
    void show_picture(size_t index);
    std::vector<ImageAttachment>& images_for(bool tesseract);
    void clear_context();
    void remove_context_file(const std::string& relative);
    void compact_context();
    void seed_recall();
    void open_recall(Rid sender = R_INVALID_ID);
    void close_recall();
    void refresh_recall();
    void update_recall_placeholder();
    void set_recall_selection(int index);
    void use_recall();
    void toggle_recall_pin();
    void erase_recall();
    void open_palette(PaletteMode mode);
    void close_palette();
    void tick_card_veil();
    void palette_changed();
    void refresh_palette();
    void add_palette_row(const std::string& name, const std::string& detail, const std::string& trailing, const std::string& full,
                         Rid icon = R_INVALID_ID, bool tinted = false);
    void fit_palette_list();
    // The + menu, in the palette's shape (app.cpp, after the palette): one line a space, the doors
    // with their shortcuts, typing filters, Ctrl+1..9 open a recent one, Delete forgets it.
    void refresh_spaces_menu(const std::string& query);
    Rid add_space_row(const std::string& name, const std::string& detail, const std::string& when, const std::string& keys, const char* icon, bool game, bool current);
    void wire_palette_row(Rid row);
    void place_palette();
    bool spaces_key(const REvent* event);
    float palette_list_height_ = 0.0f;       // of the + menu's rows, headings and rules
    std::vector<int> palette_numbered_;      // the entries Ctrl+1..9 open, in order
    size_t palette_headings_ = 0;  // group headings in the command palette's list
    void set_palette_selection(int index);
    void move_palette_selection(int delta);
    void update_palette_placeholder();
    void open_palette_result();
    void pump_palette();
    void reset_session();
    void recover();
    void schedule_recovery_save();
    void pump_recovery();
    void reset_graph();
    void load_demo();
    void change_harness(int index);
    void change_run_mode(int index);
    void change_model(int index);
    void change_effort(int index);
    void refresh_model_controls();
    void refresh_run_setup_summary();
    std::string run_setup_summary(Harness harness) const;
    Rid make_chip(Rid button, bool quiet);
    // The brand of a harness choice in words ("Claude · Opus", "Kimi Code", "GitHub Copilot"): its
    // mark, and whether that mark is monochrome (drawn in the text's colour). R_INVALID_ID if none.
    Rid brand_mark_for(std::string_view text, bool* tinted) const;
    void mark_brand_items(Rid combo);
    void reveal_streaming_copy();
    Rid streaming_copy_ = R_INVALID_ID;
    Rid lead_agent_label_ = R_INVALID_ID;
    Rid run_setup_summary_ = R_INVALID_ID;
    void dismiss_overlay_outside(float x, float y);
    std::string current_model() const;
    // Antigravity's models, asked of its CLI once while the app is open, the first time a list needs
    // them; a list that changed is taken by the next frame.
    void ask_antigravity_models();
    void take_antigravity_models();
    bool antigravity_asked_ = false;
    std::shared_ptr<std::atomic<bool>> antigravity_listed_ = std::make_shared<std::atomic<bool>>(false);
    std::string current_effort() const;
    void toggle_appearance();
    void flip_appearance();
    void dismiss_splash();
    void toggle_splash_sound();
    void update_splash_sound_control();
    void refresh_tesseract_chrome();
    // The picture the agent looks at (.stellar/tesseract.png), drawn again by a process of its own after a write.
    void request_tesseract_shot();
    std::shared_ptr<std::atomic<int>> tesseract_shot_state_ = std::make_shared<std::atomic<int>>(0);   // 0 idle, 1 drawing, 2 drawing and asked again
    void ask_tesseract(const std::string& words, bool send);
    void begin_tesseract_text_edit();
    void finish_tesseract_text_edit(bool commit);
    void load_endurance();
    void reload_endurance_workflows();
    void refresh_endurance_workflows(int selected = -1);
    void select_endurance_workflow(int index);
    EnduranceWorkflow* current_endurance_workflow();
    EnduranceStep* current_endurance_step();
    const EnduranceRun* selected_endurance_run() const;
    void save_endurance_workflow();
    bool validate_endurance_yaml(bool apply);
    void edit_endurance_yaml();
    void rebuild_endurance_graph();
    void fit_endurance_graph();
    void refresh_endurance_node_states();
    void select_endurance_step(const std::string& id);
    void select_endurance_step(int index);
    void update_endurance_step();
    void add_endurance_step();
    void duplicate_endurance_step();
    void delete_endurance_step();
    void restore_endurance_step(const EnduranceWorkflow& before, const std::string& removed);
    void layout_endurance_graph();
    void toggle_endurance_recurrence();
    void update_endurance_schedule_controls();
    void show_endurance_schedule(const std::string& wrong = {});
    bool endurance_schedule_action(const std::string& name, Rid sender);
    LaunchWeek launch_week_;                          // the days ahead, as the panel draws them
    RSpring launch_lit_{};
    std::int64_t endurance_schedule_shown_ = 0;       // the minute it was last said
    bool endurance_schedule_rule_ = false, endurance_schedule_typed_ = false, endurance_loading_schedule_ = false;
    void start_endurance_run();
    void stop_endurance_run();
    void resume_endurance_run();
    void approve_endurance_run(bool approved);
    void open_endurance_run(int index);
    void refresh_endurance_runs();
    void refresh_endurance_run_details();
    void pump_endurance();
    void open_theme_gallery();
    void close_theme_gallery();
    void choose_theme_gallery();
    void move_theme_gallery(int delta);
    void update_composer_focus();
    const char* harness_name() const;
    void open_settings();
    void close_settings();
    void toggle_settings();
    void toggle_vector_recall();
    void toggle_mission_chatter();
    // The harness's own mark (ui/icons/third-party) in the run setup chip and the Harness pickers.
    Rid run_setup_mark_ = R_INVALID_ID;
    Rid tesseract_setup_label_ = R_INVALID_ID, tesseract_setup_mark_ = R_INVALID_ID;   // the same chip on Tesseract's composer
    Rid lead_with_mark(Rid label);
    Rid harness_mark(Harness harness);
    void refresh_harness_marks();
    // Fonts (ui/fonts, OFL): the interface font (the theme's) and the code font (Raven's monospace).
    std::string interface_font_ = "Figtree";
    std::string code_font_ = "Roboto Mono";
    std::map<std::string, Rid> font_cache_;
    Rid font_family(const std::string& name);
    void apply_fonts();
    Rid title_font() const;
    Rid add_message_heading(Rid box, const std::string& role, const std::string& agent);
    static Rid heading_label(Rid heading);
    Rid display_font();
    void apply_title_weight(Rid widget);
    void change_fonts();
    // Compare: "New comparison" shows the brief again over a finished comparison; each lane has its chatter.
    bool compare_new_ = false;
    Chatter compare_chatter_[2];
    std::string compare_chatter_run_;
    void refresh_compare_lane(const CompareRun& run, int index, std::int64_t now);
    // Back and forward, as in a browser: the places visited (a destination, its tab, the chat, the
    // open file), stepped through with the mouse's side buttons, a trackpad swipe or Alt+arrows.
    struct NavPlace {
        int center = -1, more = -1, agents = -1, endurance = -1, knowledge = -1, review = -1;
        std::string thread;
        std::string file;
        bool operator==(const NavPlace&) const = default;
    };
    std::vector<NavPlace> nav_history_;
    std::size_t nav_cursor_ = 0;
    NavPlace nav_place() const;
    void track_navigation();
    void navigate_history(int direction);
    void go_to_place(const NavPlace& place);
    // Where each workspace was left (app_place.cpp), with its own steps back and forward.
    struct LeftPlace {
        WorkspacePlace place;
        std::vector<NavPlace> history;
        std::size_t cursor = 0;
    };
    std::map<std::string, LeftPlace> places_;
    struct PlaceSettling {
        WorkspacePlace place;
        bool chat = false, code = false;    // still to be scrolled back, once on screen
        int frames = 0;
        std::chrono::steady_clock::time_point since{};
    } place_settling_;
    void remember_place();
    void restore_place();
    void settle_place();
    // A finished turn's Work activity and Crew log: toggles on one row, one drawer open at a time.
    struct TurnDrawer {
        Rid row = R_INVALID_ID;
        Rid button = R_INVALID_ID;
        Rid chevron = R_INVALID_ID;
        Rid label = R_INVALID_ID;
        Rid body = R_INVALID_ID;
    };
    std::vector<TurnDrawer> turn_drawers_;
    // A lens of the run's debrief: a pill with its sign, its name and its count; one open at a time.
    Rid add_turn_drawer(Rid row, Rid drawers, const std::string& title, const char* tooltip, Rid body, bool open, bool inert,
                        const char* icon = "activity", const std::string& count = {});
    void toggle_turn_drawer(Rid button);
    void update_chatter();
    void remove_chatter();
    void load_profile();
    void apply_profile();
    void save_profile();
    void apply_custom_shortcuts();
    void show_shortcut_keys(const std::string& combination);
    void show_shortcut_note(const char* note);
    void keycap_shortcut_reference();
    void set_keyed_tooltip(Rid widget, const std::string& text);
    void key_layout_tooltips(Rid widget);
    void refresh_shortcut_editor();
    void begin_shortcut_rebind();
    std::string shortcut_combination(const std::string& action) const;
    std::string voice_shortcut_action(const REvent* event) const;
    void rebind_voice_key(const std::string& action);
    void refresh_voice_keys();
    std::string voice_key_text(const std::string& action) const;
    std::string voice_rebinding_, voice_key_note_, voice_started_by_ = "voice.dictate";
    int voice_held_key_ = 0;
    void reset_shortcut();
    bool capture_shortcut(const REvent* event);
    bool suppress_replaced_shortcut(const REvent* event) const;
    void apply_message_style(Rid card, bool user);

    void start_run(bool queue = false);
    bool steer_run(const std::string& prompt);
    void show_steer(const ClaudeEvent& said);
    void stop_run();
    void cancel_queued();
    void update_queue();
    int send_button_state(bool tesseract) const;
    void refresh_send_button(bool tesseract);
    // One composer (src/app_composer.cpp): the bands every place that hands work to an agent shares.
    struct ComposerChip {
        Rid button = R_INVALID_ID;
        Rid label = R_INVALID_ID;
        Rid combo = R_INVALID_ID;   // the hidden list it picks from, or
        Rid mirror = R_INVALID_ID;  // the chip label it repeats
        Rid mark = R_INVALID_ID;    // the brand's mark before the choice, made when one shows
        Rid mark_texture = R_INVALID_ID;
        std::string action;
    };
    std::vector<ComposerChip> composer_chips_;
    std::vector<Rid> chip_picker_rows_;
    int chip_picker_for_ = -1;
    std::map<std::string, std::string> send_paint_;
    std::map<std::string, std::string> strip_paint_;
    std::map<std::string, float> editor_heights_;
    bool mission_create_ready_ = false;
    int cargo_theme_ = -1;
    int recall_composer_ = 0;       // whose words Recall restores
    int agent_picker_composer_ = 0; // whose agent chip opened the agent picker
    int composer_of(Rid widget) const;
    int visible_composer() const;
    const char* composer_editor(int composer) const;
    const char* composer_shell(int composer) const;
    const char* composer_recall(int composer) const;
    const char* composer_agent(int composer) const;
    int bind_chip(const char* button, const char* combo, const char* action, const char* kind);
    Rid mirror_chip(const char* button, Rid source);   // returns its label
    void setup_composers();
    void refresh_composers();
    void submit_place(int composer);
    void open_chip_picker(int chip);
    void pick_chip(int index);
    void close_chip_picker();
    std::string skill_detail(const std::string& skill, const std::string& description) const;
    void paint_send(const std::string& prefix, int state, const char* send_tip, const char* stop_tip);
    void set_composer_strip(const std::string& prefix, bool shown, int tone, const std::string& state,
                            const std::string& action, const std::string& time, bool cancel, bool flight = false);
    void submit_composer();
    void maybe_start_queued();
    void retry_run();
    void update_run_timer();
    void set_current_action(const std::string& action);
    void update_run_usage(const ClaudeEvent* event = nullptr, bool accumulate = false);
    void refresh_run_receipt();
    void refresh_activity_panel();
    void refresh_proposal_bar();
    std::string run_usage_summary() const;
    std::string proposal_inspector_summary() const;
    void notify_event(const std::string& title, const std::string& body, bool error = false,
                      const std::string& kind = "run", const std::string& action_name = "agent", const std::string& target = {});
    void refresh_notifications();
    void select_notification(int index);
    void open_notification();
    void clear_notifications();
    // A button in the status bar that brings back what was just thrown away, for eight seconds.
    // `words` names it ("Undo delete"). One at a time; another workspace takes it away.
    void offer_undo(const std::string& words, std::function<void()> undo);
    void take_undo(bool run);
    // Work that holds the window until it is done (git, many files): the button says it first
    // ("Applying…"), that frame is drawn, then the work runs. Nothing else is pressed meanwhile.
    void work_on(const char* button, const char* words, std::function<void()> work, bool primary = false);
    std::function<void()> work_;
    std::string work_button_;
    std::function<void()> undo_;
    Rid undo_timer_ = R_INVALID_ID;
    void notify_autosave_error(const std::string& error);
    void notify_run_finished(bool error);
    void start_wiki_curator();
    void handle_lead_event(const ClaudeEvent& event);
    void handle_wiki_event(const ClaudeEvent& event);
    Rid add_message(const std::string& role, const std::string& text, bool user = false,
                    const std::vector<std::string>& images = {}, const std::vector<int>& image_numbers = {},
                    size_t index = static_cast<size_t>(-1));
    // Under each of your messages: Copy, Fork, Quote, Use again and when it was sent.
    void add_user_message_footer(size_t index);
    // Agent reactions (app_reactions.cpp): the mark under a user message, and the run's reaction line.
    void make_reaction_mark(Rid host, const std::string& key, const std::string& agent, bool arriving);
    Rid add_receipt(Rid row, long long at);   // the end of a message's footer: the reaction's place (returned) and the time
    void show_reaction(size_t index, bool arriving);
    void refresh_reactions();
    void take_reaction(std::string& text);
    void drop_streaming_answer();
    // Rows that fit a narrow window (app_fit.cpp): what each sets aside first, second…
    struct FitRow {
        Rid row = R_INVALID_ID;
        Rid frame = R_INVALID_ID;
        std::vector<std::vector<Rid>> levels;
        int level = 0;
        float width_at_step = 0.0f;
        std::vector<Rid> hidden;
        Rid stand_in = R_INVALID_ID;   // shown in their place once the first stand_in_at levels are hidden (a More button)
        int stand_in_at = 0;
    };
    std::vector<FitRow> fit_rows_;
    // stand_in_at: how many levels must be hidden before stand_in shows; -1 for all of them.
    bool set_aside(Rid widget) const;   // a fitted row has it out of the way for lack of room: it is not shown again by anything else
    void fit_row(Rid row, std::vector<std::vector<Rid>> levels, Rid frame = R_INVALID_ID, Rid stand_in = R_INVALID_ID, int stand_in_at = -1);
    bool row_overflows(Rid row) const;
    bool header_overflows() const;
    void refresh_fit_rows();
    // A studio page in a narrow window (app_fit.cpp): its side column folds, a button brings it back.
    struct StudioFit { bool narrow = false, side_folded = false, rail_folded = false, slim = false, over = false; };
    StudioFit studio_fit_[4];
    bool studio_side_open_ = false;
    std::map<Rid, std::string> room_words_;   // a place's header buttons and their words
    bool room_slim_ = false;
    bool agent_mode_tight_ = false;
    bool sprites_keys_wanted_ = false, sprites_short_ = false;
    int room_bar_count_ = -1;
    std::string schedule_word_ = "Schedule";
    bool missions_tight_ = false;
    bool review_tight_ = false;   // Review's three actions say less in a narrow window
    std::string studio_line_tips_[4];
    void fit_studio();
    std::map<size_t, Rid> reaction_hosts_;   // message index → the reaction's place in its footer
    bool reaction_open_ = false;             // the run's first answer has not been read yet
    struct HoverActions {
        Rid area = R_INVALID_ID;    // the message the actions belong to
        Rid footer = R_INVALID_ID;  // the row that holds them
        std::vector<Rid> buttons;
        bool shown = true;
    };
    std::vector<HoverActions> hover_actions_;
    void refresh_hover_actions();
    struct ProofSign { bool ok = true; std::chrono::steady_clock::time_point from; };
    std::vector<std::pair<Rid, std::unique_ptr<ProofSign>>> proof_signs_;   // the drawn ✓ and ✕ of the proof strips
    void quote_text(std::string text, const std::string& who, const char* what);
    void clear_quote();
    void note_quote_selection();
    // Files: a floating bar over the selected code (app_files.cpp).
    enum class CodeAction { Mention, Explain, Fix, Find, Copy };
    struct CodeSelection {
        int from_line = 0, from_column = 0, to_line = 0, to_column = 0;
        bool operator==(const CodeSelection&) const = default;
    };
    void refresh_code_selection_bar();
    void code_selection_action(CodeAction action);
    bool preview_shown() const;         // a Markdown file is on screen as a page
    bool selected_source(CodeSelection& at, std::string& text) const;
    void mention_path(const std::string& relative, bool directory);
    void attach_open_file();
    void add_to_composer(std::string words);
    bool dismiss_code_selection_bar();   // Escape; false when it is not shown
    bool code_selection_live() const;    // code is selected in the file on screen, and has the keyboard
    CodeSelection code_selection_{};
    CodeSelection page_selection_{};      // of a Markdown page, in the file's lines, when its bar came up
    std::string page_selection_text_;
    bool code_selection_dismissed_ = false;
    std::chrono::steady_clock::time_point code_selection_at_{};
    void refresh_selection_bar();
    void selection_action(int action);   // 0 copy, 1 quote, 2 new chat from here
    std::string selection_bar_text_;
    std::pair<std::string, std::string> pending_quote_;   // words and who, for the chat being opened
    bool selection_bar_user_ = false;
    bool quote_selection();
    std::string quote_selection_;
    bool quote_selection_user_ = false;
    float quote_text_width_ = -1.0f;
    std::chrono::steady_clock::time_point quote_selection_at_{};
    std::string quoted_text_;   // the message quoted in the Chat composer, sent before the words
    std::string quoted_who_;
    // The message rail (src/app_chat_rail.cpp): one tick per message, vertically centred at the left
    // of the chat; hovering shows who and the first lines, a click scrolls to the message.
    struct RailEntry {
        Rid card = R_INVALID_ID;
        Rid body = R_INVALID_ID;
        bool user = false;
    };
    std::vector<RailEntry> rail_entries_;
    std::vector<Rid> rail_ticks_;
    bool rail_dirty_ = false;
    float rail_opacity_ = 1.0f;  // half at rest, whole while pointed at (refresh_hover_actions)
    bool rail_was_running_ = false;
    int rail_hovered_ = -1;
    bool rail_room_ = true;
    float rail_left_ = -1.0f;
    int rail_theme_ = -1;
    void note_rail_message(Rid card, Rid body, bool user);
    void refresh_chat_rail();
    void show_rail_preview(int index);
    void show_pending(const std::string& role, const std::string& text);
    void dismiss_pending();
    void add_tool_activity(const ClaudeEvent& event);
    void update_activity_summary(const std::string& current = {});
    void finish_activity(bool error);
    void add_subagent(const ClaudeEvent& event);
    void finish_tool(const ClaudeEvent& event);
    void update_graph_summary();

    void open_workspace();
    void open_workspace_path(const std::filesystem::path& path);
    void refresh_missions();
    void create_mission(const std::string& command_line = {});
    // Stellar Worktree Protocol, from the chat (/wt) and the Worktrees page (app_commands.cpp).
    static bool worktree_landed(const GitMission& mission) { return mission.status == "applied" || mission.status == "landed"; }
    std::string worktree_words(const GitMission& mission) const;
    std::string worktree_label(const GitMission& mission) const;
    void worktree_command(const std::string& line, const std::string& argument);
    void worktree_report(const std::string& line, const std::string& text, bool ok,
                         std::vector<std::pair<std::string, std::function<void()>>> actions = {});
    const GitMission* worktree_named(const std::string& name, const std::string& line);
    void worktree_list(const std::string& line);
    void land_mission(const std::string& mission_id, std::string mode, const std::string& line);
    void sync_mission(const std::string& mission_id, const std::string& line);
    // wt.yaml's setup command runs off the interface thread in a new checkout; the task starts after it.
    void start_worktree_setup(const std::filesystem::path& root, const std::string& command, const std::string& prompt,
                              const std::string& line, const std::string& opened);
    void pump_worktree_setup();
    std::future<std::string> worktree_setup_future_;
    bool worktree_setup_running_ = false;
    std::filesystem::path worktree_setup_root_;
    std::string worktree_setup_command_;
    std::string worktree_setup_prompt_;
    std::string worktree_setup_line_;
    std::string worktree_setup_opened_;
    void initialize_git(bool from_compare);
    void review_mission(const std::string& id);
    void apply_mission();
    void apply_mission_hunk();
    void discard_mission();
    void return_from_mission();
    void enter_mission();
    void open_active_mission_review();
    void refresh_mission_chrome();
    void finish_checkpoint(const std::string& status);
    void refresh_checkpoint_history(const std::string& selected = {});
    void open_checkpoint(const std::string& id);
    // The scenes of the empty pages (empty_signs.cpp) and the clock they share.
    SceneView scene_view(Rid widget);
    void advance_scenes();
    struct SceneTime { double since = 0.0; std::chrono::steady_clock::time_point seen{}; bool rested = false; };
    std::map<Rid, SceneTime> scenes_;
    double scene_clock_ = 0.0, scene_speed_ = 1.0;
    float scene_lean_x_ = 0.0f, scene_lean_y_ = 0.0f, scene_mouse_x_ = 0.0f, scene_mouse_y_ = 0.0f;
    bool scene_painted_ = false;
    std::chrono::steady_clock::time_point scene_tick_{}, scene_awake_ = std::chrono::steady_clock::now();
    // Memory Universe's page (app_universe.cpp): what is said beside the sky that memory.cpp draws.
    void setup_universe();
    void refresh_universe();                    // the records changed
    void universe_changed();                    // what is chosen, found or shown changed
    void render_universe_card();
    void render_universe_record(Rid body, int index);
    void render_universe_conflict(Rid body, int link);
    void render_universe_found(Rid body);
    void pump_universe();
    bool universe_action(const std::string& name);
    void paint_universe_rail(Rid widget, RPainter* painter, float width, float height);
    int universe_rail_event(Rid widget, const REvent* event);
    std::vector<float> universe_ticks() const;
    void set_universe_time(float position);     // 0 the first record kept, 1 today
    bool universe_open() const;
    Rid universe_button(const char* text, controls::Button kind, std::function<void()> run, const char* tooltip = nullptr);
    // Runs a change of the accepted knowledge. A review that waits stays acceptable, unless it is
    // about one of `touched`. False, with the reason in the status bar, when it could not be done.
    bool change_knowledge(const std::vector<std::string>& touched, const std::function<void(KnowledgeGraph&)>& change);
    KnowledgeReads knowledge_reads_;
    std::vector<std::function<void()>> universe_callbacks_;
    std::string universe_card_;                 // what the card shows, so it is rebuilt only when that changes
    std::string universe_editing_;              // the record whose words are open to be changed
    std::string universe_draft_;
    bool universe_explaining_ = false;          // "Both hold": the reason is being written
    bool universe_transcript_ = false;
    bool universe_playing_ = false, universe_dragging_ = false, universe_narrow_ = false;
    float universe_time_ = 1.0f, universe_card_height_ = 200.0f;
    // The Captain (app_captain.cpp): the briefing, search, answers, orders and the log, in one panel.
    // Begin, Drawing, Plan and Clone belong to a new project (app_project.cpp).
    enum class CaptainView { Brief, Find, Answer, Log, Begin, Drawing, Plan, Clone, Game };
    struct CaptainTurn {
        std::string question;
        std::string text;                      // what the model wrote so far
        std::vector<CaptainRecord> sources;    // what it was given, numbered from 1
        CaptainReply reply;
        std::string doing;                     // "Reading src/app.cpp", while it has not answered
        std::string error;
        double cost = -1.0;                    // what the harness says it cost, in dollars
        bool finished = false;
        CaptainCrew crew;                      // of its workspace, which may not be the one on screen when it answers
        Harness harness = Harness::ClaudeCode;
    };
    struct CaptainHail {
        std::string key, title, detail, yes, no;
        std::function<void()> accept, refuse;
        bool failed = false;
    };
    // A new project with the Captain (app_project.cpp). One is drafted at a time, whatever workspace is on screen.
    struct NewProject {
        std::string idea, like, change, address, error;
        bool chat = false, design = false;            // what it begins with, of this workspace
        std::vector<std::filesystem::path> files, more;   // `more`: projects to look at besides the open ones
        std::filesystem::path parent, folder;         // where it goes; where the draft is drawn
        std::vector<ProjectNeighbour> neighbours;
        std::future<std::vector<ProjectNeighbour>> reading;
        std::unique_ptr<HostedRun> process;
        CaptainTurn turn;
        bool wanted = false, working = false, drafted = false;   // wanted: starts once the neighbours are read
        std::chrono::steady_clock::time_point since{};
        ProjectPlan draft, shown;                     // as it came; with the answers given
        BackgroundCommand clone;
        std::filesystem::path clone_to;
        bool cloning = false, clone_stopped = false;
        // The clone page: a world that forms inside a ring as the repository arrives, then what landed.
        Rid clone_sky = R_INVALID_ID, clone_percent = R_INVALID_ID, clone_doing = R_INVALID_ID, clone_left = R_INVALID_ID;
        Rid clone_steps[4] = {R_INVALID_ID, R_INVALID_ID, R_INVALID_ID, R_INVALID_ID};
        int clone_stage = -1;
        float clone_whole = 0.0f, clone_shown = 0.0f, clone_speed = 0.0f;   // from git; eased, as the ring draws it; MiB a second
        float clone_part = 0.0f;                      // 0..1 of the stage in hand, eased
        Rid clone_bars = R_INVALID_ID;                // the four stages, each a bar that fills
        std::string arrived_last;                     // its last commit, in a line
        std::chrono::steady_clock::time_point clone_began{}, clone_landed{};
        bool arrived = false;                         // it is here, and the page says what came before it opens
        GameFound arrived_game;
        std::vector<std::string> arrived_facts;
        Rid doing = R_INVALID_ID, sky = R_INVALID_ID, place = R_INVALID_ID;
        ProjectSky scene;                             // goes on from the drafting into the plan
        int page = 0, picked = -1;                    // of the ideas: the page shown, and the one taken
        std::string kind, written;                    // its kind, and the sentence it wrote
        std::filesystem::path folder_there;           // the folder to put in order
        bool placed = false;                          // the person chose where it goes
        // Nebula's steps for a game, between the idea and the plan (app_game_steps.cpp).
        StudioChoices studio;
        StudioRead read;                              // what the sentence said, read when the steps begin
        std::string read_of;                          // the sentence it was read from
        bool stepped = false;                         // the person went through them: the Captain is told
        int game_step = 1;                            // 1 genre, 2 verb, 3 crew, 4 feel
    } new_project_;
    void begin_game_steps();
    void game_step_to(int step);
    void render_game_steps(Rid body);
    void render_game_read(Rid body, const std::string& said);   // "From your words: …"
    Rid render_game_stepper(Rid parent, int step);
    void render_game_scope(Rid body);
    void render_game_genre(Rid body);
    void render_game_verb(Rid body);
    void render_game_crew(Rid body);
    void render_game_feel(Rid body);
    Rid game_preview_ = R_INVALID_ID, game_curve_ = R_INVALID_ID, game_numbers_ = R_INVALID_ID;
    std::array<Rid, 2> game_feel_words_{R_INVALID_ID, R_INVALID_ID};   // the feeling's and the difficulty's words
    std::function<void()> game_feel_refresh_;
    ProjectStore project_store_;                      // of the workspace on screen
    Rid project_web_ = R_INVALID_ID, project_button_ = R_INVALID_ID;
    std::string project_web_address_, project_signature_, project_doing_rest_;
    Rid project_doing_ = R_INVALID_ID;                // the line of the step under way
    ProjectSky project_sky_;
    struct { std::string heard; std::chrono::steady_clock::time_point at{}; } project_read_;
    int project_done_ = 0, project_deeds_ = 0;        // steps done; things the agent did
    std::array<std::chrono::steady_clock::time_point, 6> project_checked_{};
    bool project_full_ = false, project_next_aside_ = false, project_changing_ = false;
    std::chrono::steady_clock::time_point project_hint_until_{}, project_quiet_since_{};
    void begin_project();
    bool first_space_offered_ = false;
    void offer_first_space();
    // The browser beside the chat (app_browse.cpp).
    struct BrowsePlace {
        bool open = false, project = false;                        // project: what the project's own command shows
        struct Page { std::string address, title; };
        std::vector<Page> pages;                                   // every page kept open here; one is shown at a time
        int at = -1;                                               // which of them the browser shows
        bool behind = false;                                       // open, but the chat has its room: the status bar brings it back
        std::string address;
        std::vector<std::pair<std::string, std::string>> been;     // address and title, the newest first
    };
    struct Served {                                                // a command Stellar keeps up
        std::filesystem::path root, folder;
        std::string command, error;
        int port = 0;                                              // 0 until it said where it answers
        bool project = false, answered = false, stopped = false;   // stopped: by the person
        std::chrono::steady_clock::time_point since{};
        BackgroundCommand process;
    };
    struct LocalSeen {                                             // what is known of a port of this computer
        bool asked = false, up = false, page = false;
        int down = 0;                                              // looks in a row without an answer
        std::int64_t until = 0;                                    // when it last answered
        std::string title, command;
        std::filesystem::path root, folder;
        Rid picture = R_INVALID_ID;
    };
    struct LocalProbe { std::map<int, bool> up; std::map<int, PortLook> looks; std::vector<Listener> listeners; bool listed = false; };
    struct LocalCard { int port = 0; std::string address, words; Rid card = R_INVALID_ID, sketch = R_INVALID_ID, picture = R_INVALID_ID, title = R_INVALID_ID, dot = R_INVALID_ID, state = R_INVALID_ID, button = R_INVALID_ID; };
    std::map<std::filesystem::path, BrowsePlace> browse_places_;
    std::vector<std::unique_ptr<Served>> served_;
    std::map<int, LocalSeen> local_seen_;
    std::vector<Listener> local_listeners_;
    std::vector<LocalCard> local_cards_;
    std::future<LocalProbe> browse_probe_;
    std::chrono::steady_clock::time_point browse_probe_at_{}, browse_picture_at_{}, browse_hint_until_{};
    Rid browse_web_ = R_INVALID_ID, browse_timer_ = R_INVALID_ID;
    std::string browse_loaded_, browse_pop_signature_, browse_mark_name_, browse_note_name_, browse_note_path_;
    std::vector<std::string> browse_problems_;
    std::vector<std::function<void()>> browse_callbacks_;
    std::array<float, 4> browse_fit_{}, browse_mark_{}, browse_note_at_{};
    float browse_zoom_ = 1.0f;
    int browse_width_ = 0;                                         // the room's, a tablet's, a phone's
    bool browse_pop_ = false, browse_pop_aside_ = false, browse_wide_ = false, browse_full_ = false, browse_marking_ = false, browse_list_ = true, browse_working_ = false;
    BrowsePlace& browse_place();
    void open_pages_popup();                       // the pages kept open, from the status bar: go to one, close one
    void close_page(int index);
    Rid pages_popup_ = R_INVALID_ID;
    std::vector<std::function<void()>> pages_calls_;
    bool browse_open() const;
    Served* served_on(int port);
    void browse(const std::string& address);
    void close_browse();
    void drop_browse_web();
    void make_browse_web();
    void browse_event(int event);
    void browse_problem(const std::string& said);
    bool browse_input(const REvent* event);
    void zoom_browse(float amount);
    void fit_browse();
    void refresh_browse();
    void fill_browse_pop();
    void browse_tick();
    void want_browse_timer();
    void keep_running();
    void add_local_cards(Rid turn, size_t index, bool latest);
    void refresh_local_cards();
    void take_browse_picture();
    void set_browse_wide(bool on);
    // The pane opening from the right edge and closing into it (app_browse.cpp).
    // A pane beside the chat opening from the right edge and closing into it (app_browse.cpp).
    struct PaneGrow {
        const char* name;
        float fill, min;
        float value = 0.0f, from = 0.0f;
        bool to = false;
        std::chrono::steady_clock::time_point at{};
    };
    PaneGrow browse_grow_{"browse.pane", 1.6f, 420.0f};
    PaneGrow watch_grow_{"watch.pane", 1.0f, 380.0f};
    PaneGrow ghosts_grow_{"ghosts.pane", 1.2f, 420.0f};
    // Nebula Studio (app_stage.cpp): a game's own way, and its Stage.
    Rid stage_web_ = R_INVALID_ID;
    std::string stage_address_, stage_address_shown_, stage_build_checkpoint_;
    std::chrono::steady_clock::time_point stage_checked_{};
    bool stage_shown() const;
    void setup_stage();
    void studio_mode_changed();
    void show_stage();
    void start_game();
    void refresh_stage();
    void direct_studio();
    void open_studio_tab(int tab);
    bool stage_action(const std::string& name);
    // What a run wants remembered, as cards (app_proposal.cpp).
    void build_proposal_cards();
    bool proposal_pick_note_ = true, proposal_said_open_ = false;   // which waits open at the right, and whether the run's words are whole
    size_t proposal_pick_ = 0;
    void skip_proposal_item(bool note, size_t index);
    void show_proposal_source(bool on);
    // A run hands back to the person (app_handback.cpp): what it asks, why it failed, its last steps while it works.
    AgentQuestion question_;
    bool question_settled_ = false, activity_live_ = false;
    std::string question_mark_, trouble_command_, trouble_details_;
    std::vector<std::string> question_answers_;
    std::vector<Rid> trouble_rows_;
    void refresh_question();
    bool latest_turn_index_valid() const;
    void answer_question(const std::string& said);
    bool thread_asks(const ConversationThread& thread) const;
    void add_trouble_card(Rid box, const std::string& error);
    bool handback_action(const std::string& name);
    void trim_live_steps();
    void end_live_steps(bool fold);
    Rid live_clock_ = R_INVALID_ID, live_files_ = R_INVALID_ID;   // how long the step under way takes; what the run changed so far
    std::vector<std::pair<std::string, std::pair<int, int>>> live_changes_;   // a file, its lines added and removed
    size_t live_steps_read_ = 0;
    std::string live_checkpoint_;
    void tick_live_steps();
    void refresh_live_files();
    void keep_proposal_item(bool note, size_t index);
    bool run_asks(const DetachedRun& run) const;
    // In a short window the places become one row of signs, and the chats keep their room.
    struct FoldedPlace { Rid button, parent; int index; };
    std::vector<FoldedPlace> folded_places_;
    void fold_places();
    // The folder as it was when it opened. Moved away, Stellar's own saves would make an empty one in its
    // place, and an agent would work in nothing.
    std::filesystem::path known_folder_;
    std::uint64_t known_folder_node_ = 0;
    bool known_folder_held_ = false;   // there was something of the person's in it
    void know_folder();
    bool folder_gone(std::string& error) const;
    void settle_moved_folder(const std::filesystem::path& left, std::uint64_t node, const std::string& words);
    // The person directs (app_direction.cpp): the look chosen by eye, what the crew asks, one next move,
    // the photograph Stellar takes of the running game, and pointing at a place of it.
    LookBoard look_board_;
    LookReview look_review_;
    std::vector<Decision> decisions_;
    NextMove next_move_;
    SceneMeasure scene_;
    bool scene_taken_ = false, looks_open_ = false, looks_later_ = false, call_aside_ = false, stage_pointing_ = false;
    std::string direction_signature_, call_signature_, looks_shown_, looks_drawn_, call_button_;
    std::vector<Rid> looks_textures_;
    std::chrono::steady_clock::time_point direction_checked_{}, scene_at_{};
    std::vector<std::function<void()>> call_presses_, looks_presses_;
    // A server the crew left running for this game: it plays without being started again.
    std::future<int> stage_find_;
    std::chrono::steady_clock::time_point stage_find_at_{};
    std::filesystem::path stage_find_root_;
    int stage_found_ = 0;
    std::filesystem::path stage_stopped_;         // the game the person stopped: not put back until started
    bool stage_has_build_ = false;
    Rid stage_menu_ = R_INVALID_ID;
    void stop_game();
    void open_stage_menu();
    std::string stage_played_;        // the build on screen
    void find_stage_game(bool running);
    void direction_workspace_changed();
    void pump_direction();
    void build_call();
    void build_looks();
    void show_looks(bool on);
    void refresh_call_row();
    void photograph_stage();
    bool stage_pointed(const REvent* event);
    void set_stage_pointing(bool on);
    void take_next_move();
    void tell_decisions();
    void direct_with(const std::string& prompt);
    bool direction_action(const std::string& name);
    // Nebula's sprite workshop (app_sprites.cpp): the game's .sprite files, one open, drawn on and checked.
    struct SpriteRow { Sprite sprite; std::vector<SpriteCheck> checks; };
    std::vector<SpriteRow> sprites_;
    StyleLock sprites_lock_;
    std::vector<StyleColour> sprites_grounds_;
    std::vector<TuningValue> sprites_tuning_;
    std::string sprites_signature_, sprites_open_, sprites_painted_;
    int sprites_state_ = 0, sprites_frame_ = 0, sprites_tool_ = 0;   // tool: 0 draw, 1 erase, 2 pick
    char sprites_letter_ = 0;
    int sprites_across_ = 1;   // swatches in a line of the colours
    bool sprites_playing_ = false, sprites_stroke_ = false, sprites_stroke_changed_ = false;
    float sprites_canvas_x_ = 0, sprites_canvas_y_ = 0, sprites_canvas_scale_ = 0;
    // The tools past the pencil: a line, a rectangle and a move are drawn from where the press began,
    // over the frame as it was; mirror draws both halves; onion skin shows the frames around this one;
    // another sprite can stand beside this one in the life-size view.
    bool sprites_mirror_ = false, sprites_onion_ = false;
    int sprites_from_x_ = -1, sprites_from_y_ = -1;
    std::vector<std::string> sprites_before_;
    // Select (tool 7): a rectangle of the frame, x0 y0 x1 y1, -1 when none; dragged from inside it moves
    // its pixels, Delete empties it, Escape lets it go.
    int sprites_sel_[4] = {-1, -1, -1, -1}, sprites_sel_from_[4] = {-1, -1, -1, -1};
    bool sprites_sel_moving_ = false;
    std::string sprites_beside_;
    std::chrono::steady_clock::time_point sprites_checked_{}, sprites_played_{};
    std::vector<std::string> sprites_undo_;
    Rid sprite_setup_label_ = R_INVALID_ID, sprite_setup_mark_ = R_INVALID_ID;
    Rid stage_setup_label_ = R_INVALID_ID, stage_setup_mark_ = R_INVALID_ID;
    Rid place_setup_label_ = R_INVALID_ID, place_setup_mark_ = R_INVALID_ID;
    // Knowledge's list: each row the sign of its kind, and a legend that names, counts and filters
    // the kinds (app_knowledge_kinds.cpp). Kinds: 0 decisions and rules, 1 facts, 2 files, 3 runs, 4 links.
    int knowledge_kind_filter_ = -1;
    std::vector<int> knowledge_row_kinds_;
    static int knowledge_kind(const GraphOperation& record);
    Rid knowledge_kind_icon(int kind);
    void setup_knowledge_kinds();
    void refresh_knowledge_legend(const std::array<int, 5>& counts);
    bool sprites_shown() const;
    SpriteRow* open_sprite();
    void setup_sprites();
    void show_sprites();
    void refresh_sprites();
    void load_sprites();
    void fill_sprites();
    void save_sprite(SpriteRow& row);
    void paint_sprite_canvas(Rid widget, RPainter* painter, float width, float height);
    void paint_sprite_frames(Rid widget, RPainter* painter, float width, float height);
    void paint_sprite_palette(Rid widget, RPainter* painter, float width, float height);
    int sprite_canvas_event(Rid widget, const REvent* event);
    SpriteContext sprite_context();
    void sprite_send();
    bool sprites_action(const std::string& name);
    // Nebula's music studio (app_music.cpp): the game's cues, one open, measured and checked.
    struct CueRow { Cue cue; std::vector<CueCheck> checks; };
    std::vector<CueRow> cues_;
    AudioLock cues_lock_;
    CuesAsked cues_asked_;
    std::string cues_signature_, cues_open_, cues_painted_;
    std::chrono::steady_clock::time_point cues_checked_{};
    Rid score_setup_label_ = R_INVALID_ID, score_setup_mark_ = R_INVALID_ID;
    bool music_shown() const;
    CueRow* open_cue();
    void setup_music();
    void show_music();
    void refresh_music();
    void load_cues();
    void fill_music();
    void paint_cue_wave(Rid widget, RPainter* painter, float width, float height);
    // The open cue, heard in place: a loop twice (its seam), a stinger over the first loop the game has.
    CuePlayer cue_player_;
    std::string cue_playing_;     // the place of the cue that plays
    void play_cue();
    std::vector<MixGroup> cues_mix_;
    void play_mix();
    ScoreContext score_context();
    void score_send();
    bool music_action(const std::string& name);
    // Nebula's feel dial and ghost runs (app_studio.cpp).
    struct FeelRow { std::string name; Rid slider = R_INVALID_ID, number = R_INVALID_ID; };
    bool feel_open_ = false;
    // The studio is one place: opened from the Stage, the studio pane and the feel dial stand in the
    // Stage itself (beside the game), and go back beside the chat when they are opened from there.
    struct Docked { Rid home = R_INVALID_ID; int index = 0; bool on_stage = false; };
    Docked studio_dock_, feel_dock_;
    // Milestones (app_milestones.cpp): the facts Stellar holds of the game, read at most every few
    // seconds, the six milestones they give, and the one the game is at, on the Stage.
    GameFacts game_facts_;
    ShipFacts ship_facts_;
    std::vector<ShipCheck> ship_checks_;
    SoundMap sound_map_;
    GameRuntime game_runtime_;    // what the game said while it ran on the Stage (app_builds.cpp)
    bool game_runtime_known_ = false;
    std::vector<Milestone> milestones_;
    std::chrono::steady_clock::time_point facts_checked_{};
    std::string milestone_painted_;
    void read_game_facts(bool now = false);
    void fill_milestone();
    void log_decision(const std::string& question, const std::string& chose, const std::string& why);
    bool milestone_action(const std::string& name);

    // Builds and the day's work (app_builds.cpp): every build with its photograph under the game, how to
    // play it, what it said while it ran, the person's own plays and the notes they drop while playing.
    std::vector<BuildEntry> builds_;
    std::string builds_recorded_, builds_painted_;
    // An earlier build played again: laid out in a folder of its own (lay_out_build) and started there with
    // the game's own command, the game as it is now stopped meanwhile. 0: the latest plays.
    int build_played_ = 0;
    std::string build_played_checkpoint_;
    std::filesystem::path build_played_folder_;
    bool build_played_alone_ = false;             // the game as it is was stopped for it (both wanted one address)
    std::string build_address_;                   // what its page shows
    Rid build_web_ = R_INVALID_ID;
    bool build_web_ready_ = false;
    int stage_turn_ = 0;                          // counts the times one address changed hands (a build alone, the game back)
    std::string stage_url(const std::string& address) const;
    void play_build(int number, bool alone = false);
    int build_shown_ = 0, build_beside_ = 0;      // the builds looked at again; 0 when none
    std::map<std::string, Rid> build_textures_;
    std::string controls_line_;
    std::chrono::steady_clock::time_point controls_checked_{}, stage_loaded_{};
    void fill_builds();
    void keep_build_photo(const std::uint8_t* rgba, int width, int height);
    void hear_game(const std::string& said, bool earlier = false);
    void drop_moment_note();
    void paint_builds(Rid widget, RPainter* painter, float width, float height);
    bool builds_action(const std::string& name);
    void setup_stage_web();

    // ---- The later rooms: Levels, Story, Ship (app_rooms.cpp, app_levels.cpp, app_story.cpp, app_ship.cpp).
    // They share one view (place.view), so each has the shape of Sprites and Sound.
    enum class Room { Levels, Story, Ship };
    Room room_ = Room::Levels;
    std::string room_painted_;
    std::chrono::steady_clock::time_point room_checked_{};
    std::vector<std::function<void()>> room_presses_;
    bool room_shown() const;
    bool room_shown(Room room) const { return room_shown() && room_ == room; }
    void setup_rooms();
    void show_room(Room room);
    void refresh_room();
    void room_send();
    bool room_action(const std::string& name);
    Rid room_button(Rid parent, const std::string& text, std::function<void()> press, const std::string& tip = {}, int kind = 0);   // 0 plain, 1 primary, 2 flat
    Rid room_row(Rid parent, const std::string& name, const std::string& value, bool chosen, bool warn, std::function<void()> press, const std::string& tip = {});
    Rid room_words(Rid parent, const std::string& text, const char* style = nullptr, float size = 13.0f, bool wrap = false);
    Rid room_section(const std::string& title, const std::string& count = {});
    Rid check_mark(Rid line, bool passes, bool unknown = false);   // the one mark of a check, on every studio page
    void room_check(Rid box, bool passes, const std::string& title, const std::string& words, std::function<void()> press, bool unknown = false);
    void room_empty(const std::string& title, const std::string& words);
    void paint_room(Rid widget, RPainter* painter, float width, float height);
    int room_event(Rid widget, const REvent* event);

    // Levels: the game's levels as text, drawn with its own tiles, checked with the jump tuning.json gives.
    std::vector<Level> levels_;
    std::string level_open_;                 // a level's name, or "#zones" for the map of how the zones join
    std::vector<LevelCheck> level_checks_;
    std::vector<LevelMark> level_marks_;
    LevelPhysics level_physics_;
    std::string levels_signature_;
    char level_brush_ = 0;                   // the letter the pointer paints; 0 until one is chosen, '.' erases
    int level_spot_x_ = -1, level_spot_y_ = -1;   // the cell a check or a mark points at
    float level_x_ = 0, level_y_ = 0, level_cell_ = 0;
    bool level_stroke_ = false, level_changed_ = false;
    std::map<std::string, Rid> level_textures_;
    Level* open_level();
    void load_levels();
    void fill_levels();
    void paint_level(Rid widget, RPainter* painter, float width, float height);
    void paint_zones(Rid widget, RPainter* painter, float width, float height);
    int level_event(Rid widget, const REvent* event);
    void save_level(Level& level);
    LevelContext level_context();

    // Story: the game's words, as a script and as a branch map.
    Story story_;
    StoryGraph story_graph_;
    std::vector<StoryCheck> story_checks_;
    StoryStrings story_strings_;
    std::string story_open_, story_signature_;   // a scene's id, "#map" for the branch map, "#cast" for the characters
    bool story_words_ = false;                   // the game has words (the place is offered)
    struct StoryHit { float x, y, w, h; std::string scene; };
    std::vector<StoryHit> story_hits_;
    void load_story();
    void fill_story();
    void paint_story_map(Rid widget, RPainter* painter, float width, float height);
    StoryContext story_context();

    // Ship: Ready to show, the package made here, the store page, a friend's notes.
    PackageResult ship_package_;
    StorePage ship_page_;
    std::vector<FriendNote> ship_notes_;
    InterfaceScan interface_scan_;
    std::string ship_open_ = "ready";            // "ready", "package", "page", "notes"
    void fill_ship();
    void dock_on_stage(Docked& dock, Rid widget, bool on_stage);
    void leave_stage_docks();
    // What the studio hands the crew. With a run at work it waits its turn instead of being refused or
    // lost: one line of jobs per game, started one after another (pump_studio_jobs).
    struct StudioJob { std::string label, prompt, key, root; };
    std::deque<StudioJob> studio_jobs_;
    std::set<std::string> studio_jobs_done_;   // keys the crew has worked on, so their buttons say so
    std::string strip_jobs_tip_;
    std::string studio_job_now_;          // the key of the job at work, said on its own button
    bool studio_job_working_ = false;
    std::chrono::steady_clock::time_point studio_job_ended_{};
    bool studio_ask(const std::string& prompt, const std::string& label = {}, const std::string& key = {});
    void pump_studio_jobs();
    void fix_problem(size_t at);
    void studio_jobs_changed();
    size_t studio_jobs_here() const;
    static std::string job_label(const std::string& prompt);
    bool studio_job_waits(const std::string& key) const;
    std::filesystem::path feel_file_;
    std::filesystem::file_time_type feel_time_{};
    std::vector<TuningValue> feel_values_;
    std::vector<FeelRow> feel_rows_;
    std::vector<std::string> feel_unused_;   // numbers of tuning.json the game never reads: not shown as sliders
    std::chrono::steady_clock::time_point studio_checked_{};
    GhostRuns ghosts_;
    std::filesystem::file_time_type ghosts_time_{};
    std::filesystem::path ghosts_picture_;
    Rid ghosts_texture_ = R_INVALID_ID;
    std::chrono::steady_clock::time_point ghosts_since_{};
    void setup_studio();
    void pump_studio();
    void studio_workspace_changed();
    bool studio_action(const std::string& name);
    void toggle_feel();
    void build_feel();
    bool ghosts_open() const;
    void open_ghosts();
    void close_ghosts();
    void load_ghosts();
    void paint_ghosts(Rid widget, RPainter* painter, float width, float height);
    // The studio pane's other two: the style lock with its pictures, and the balance sims.
    int studio_tab_ = 0;                  // 0 ghost runs, 1 the look, 2 balance
    std::vector<Rid> look_textures_;
    std::string look_signature_, balance_signature_;
    std::vector<std::string> look_failing_;
    bool look_locked_ = false;
    std::vector<BalanceSim> balance_sims_;
    void set_studio_tab(int tab);
    void refresh_studio_tab(bool force);
    void build_look();
    void build_balance();
    void build_content();
    std::string content_signature_;
    ContentReport content_;
    void paint_balance(Rid widget, RPainter* painter, float width, float height);
    void grow_pane(PaneGrow& grow, bool open);
    void advance_pane(PaneGrow& grow);
    void set_browse_full(bool on);
    void set_browse_marking(bool on);
    void mark_browse_page();
    void clear_browse_mark();
    void browse_note_message(const std::string& said);
    void close_browse_note();
    void add_browse_note();
    void add_to_message(const std::string& words, bool go);
    void send_browse_line();
    void setup_browse();
    bool browse_action(const std::string& name);
    // The terminal drawer (app_terminal.cpp): shells of the person's own, raised from the status bar.
    struct Shell { std::unique_ptr<Terminal> terminal; std::string name, root; };   // harness: it was opened on a harness's own program, and the drawer is tall for it
    // A chat's harness itself, in a terminal that takes the place of the talk in the chat's own pane.
    // One per chat, by workspace and chat; `shown` is whether that chat shows it or its talk.
    // `arriving`: just started, and not in sight until its program has drawn its first screen (so the
    // talk gives way to a harness that is already there, not to a shell that is still starting it).
    struct HarnessShell {
        std::unique_ptr<Terminal> terminal;
        bool shown = false, arriving = false, seen = false, cleared = false;
        std::chrono::steady_clock::time_point started, wrote;
        // Where the harness writes how it stands (solo_harness_settings), the word last read there, and
        // what the chat's header says of it ("seen" once a "done" was looked at).
        std::filesystem::path state_file, settings_file;
        std::string word, state;
    };
    std::chrono::steady_clock::time_point harness_looked_;
    std::map<std::string, HarnessShell> harness_shells_;
    std::string harness_at_;                       // the one the pane shows now ("" when it shows the talk)
    bool harness_focused_ = false;
    std::string harness_place(const std::string& thread) const;
    bool harness_open(const std::string& thread) const;
    Terminal* harness_terminal();
    int toggle_harness(const std::string& thread, const std::string& directory, const std::string& command, const std::filesystem::path& state_file = {}, const std::filesystem::path& settings_file = {});
    void pump_harness();
    std::vector<Shell> shells_;
    int shell_at_ = -1;
    bool terminal_open_ = false, terminal_focused_ = false;
    std::string terminal_shown_;                   // what the tabs and the capsule were last drawn from
    float terminal_cell_w_ = 0.0f, terminal_cell_h_ = 0.0f;
    Rid terminal_font_ = R_INVALID_ID, terminal_bold_ = R_INVALID_ID, terminal_italic_ = R_INVALID_ID, terminal_bold_italic_ = R_INVALID_ID;   // the system's own monospace, which carries a prompt's signs
    void setup_terminal();
    void pump_terminal();
    void refresh_terminal();
    bool terminal_action(const std::string& name);
    bool terminal_key(const REvent* event);
    void open_shell(const std::string& directory);
    void close_shell(int index);
    void show_terminal(bool open);
    static void paint_terminal(Rid widget, RPainter* painter, float width, float height, void* user);
    void browse_workspace_changed();
    void pump_browse();
    std::string notes_page_colours() const;
    struct CaptainRow { Rid row = R_INVALID_ID; std::function<void()> run; bool line = true; };   // line: a list row, not a button
    // Spaces that are no programs (app_space.cpp): the ideas, and what such a space ends in.
    // The Captain's door, which becomes Nebula's for a game (app_space.cpp).
    Rid begin_stepper_ = R_INVALID_ID;
    // "What I understand": the game read from the sentence while it is typed (app_game_steps.cpp).
    Rid begin_understood_ = R_INVALID_ID;
    std::string understood_shown_;
    std::set<std::string> understood_keys_;
    void show_understanding(const std::string& words);
    Rid begin_eyebrow_ = R_INVALID_ID, begin_title_ = R_INVALID_ID, begin_detail_ = R_INVALID_ID, begin_crew_ = R_INVALID_ID;
    bool nebula_chosen() const;
    void show_nebula_head();
    int ideas_followed_from_ = -1;     // the page the words turned away from; -1 when they turned none
    bool ideas_following_ = false;     // (a turn the words make, not the person)
    Rid ideas_ = R_INVALID_ID, ideas_title_ = R_INVALID_ID, ideas_detail_ = R_INVALID_ID, ideas_dots_ = R_INVALID_ID;
    std::array<std::vector<CaptainRow>, 6> ideas_rows_;   // one a page of ideas (app_space.cpp kIdeas)
    bool ideas_writing_ = false, space_shown_ = false, nav_unfolded_ = false;
    void write_idea(const std::string& sentence);
    void render_ideas(Rid body);
    std::array<RSpring, 6> ideas_springs_{};   // one a page of ideas, as ideas_rows_
    int ideas_pointed_ = -1;
    void paint_ideas_dots(Rid widget, RPainter* painter, float width, float height);
    void turn_ideas(int page);
    void ideas_turned(int page);
    void ideas_follow(const std::string& words);
    SpaceMoves space_moves_;
    std::vector<SpaceLook> space_looks_;
    std::uintmax_t space_looks_size_ = 0;
    std::chrono::steady_clock::time_point space_looks_at_{};
    std::filesystem::file_time_type space_file_written_{};
    std::string space_signature_, space_said_;
    int space_refused_ = 0;
    std::vector<std::function<void()>> space_callbacks_;
    bool space_pane() const;
    void space_changed();
    void pump_space_pane();
    void take_moves(std::string& answer);
    Rid space_button(Rid parent, const std::string& text, bool primary, std::function<void()> run);
    void render_space_moves();
    void apply_space_moves();
    void undo_space_moves();
    void make_look_mission();
    void look_now();
    void render_space_looks();
    void follow_looks();
    void fold_code_places();
    bool space_action(const std::string& name);
    void make_project_web();
    void place_project();                             // where this kind of space goes, unless the person said
    void begin_clone();
    bool project_view() const;                        // the Captain's panel shows one of its views
    void project_go(CaptainView view);
    std::string project_placeholder() const;
    void project_commit(const std::string& text);
    void read_project_neighbours();
    void render_project_begin(Rid body);
    void render_project_drawing(Rid body);
    void render_project_plan(Rid body);
    void render_project_clone(Rid body);
    void render_project_edges();
    void render_project_foot(Rid foot);
    void show_project_place();
    void draw_project(const std::string& change);
    void start_project_draft();
    void stop_project_draft();
    std::vector<ProjectMaterial> project_materials() const;
    void clone_project();
    // An existing game, brought into Nebula (app_project.cpp): offered once when a folder that holds
    // a game opens, and from the command palette at any time.
    void offer_game_import(bool asked, bool sure = false);
    bool builds_open_ = false;               // the Stage's strip of builds: folded until asked for
    void offer_files_after_at(Rid editor);   // the file list opens by itself while a word after @ is written, as in Chat
    void leave_nebula();                     // a game goes back to a plain project; what the studio wrote stays
    void open_workspace_tab_menu(int index, float x, float y);
    Rid workspace_tab_menu_ = R_INVALID_ID;
    int workspace_tab_menu_index_ = -1, pending_tab_menu_ = -1;
    float pending_tab_menu_x_ = 0.0f, pending_tab_menu_y_ = 0.0f;
    void open_arrival(bool nebula);          // the clone that just landed opens, as a game in Nebula or as it is
    bool import_due_ = false;                // a workspace came on screen: look once the opening film is over
    std::set<std::string> import_offered_;   // the folders already asked about, this session
    void make_project();
    void save_project();
    void share_profile(const std::filesystem::path& root);
    void setup_project();
    void project_workspace_changed();
    void show_project_page();
    void refresh_project_page();
    int project_progress();
    void enter_project(bool page);
    void run_project();
    void close_project_pane();
    void pump_project_pane();
    void set_project_full(bool on);
    void refresh_project_next();
    void start_project_task(bool change_first);
    bool project_action(const std::string& name);
    void pump_project();
    // Live (app_live.cpp): a talk with the chat in view. What is dictated into the composer is sent
    // as it is heard, and the answer is read aloud a sentence at a time by Stellar's voice.
    bool live_action(Rid sender, const std::string& name);
    void live_begin();
    void live_end(const std::string& why = "");
    void live_hush();                         // the voice stops now: the person speaks, sends or presses Esc
    void live_answer(const std::string& shown, bool whole);   // the answer as it stands; whole: this message has ended
    void live_say(std::vector<std::string> sentences);
    void pump_live();
    void refresh_live();
    bool live_key(const REvent* event);
    bool live_on_ = false, live_ready_ = false;
    // Hands-free: the voice program also hears. The microphone is open while the talk is on and not held;
    // a turn ends by itself after a short silence. With headphones, speaking stops the voice.
    void live_listen();                       // tells the ear how to listen, from the three below
    void live_heard(const std::string& words);
    bool live_shut_ = false;   // the system has the microphone muted: nothing is heard until it is opened
    bool live_ears_ = false, live_hold_ = false, live_headphones_ = false, live_voice_ = false;
    std::string live_hearing_, live_ear_note_;
    void live_dress_chat();                   // the lines under each answer give way to the talk, and come back after it
    bool live_click(const REvent* event);     // a click on the light stops the voice
    int live_dressed_ = -1;                   // the count of turns last hidden (-1: shown)
    void live_words();                        // tells the ear the names of this project and of what was just said
    std::string live_words_sent_;
    void live_connect();
    int live_turn() const;
    void setup_live();
    void paint_live_glow(RPainter* painter, float width, float height);
    bool live_connected_ = false;             // ready: the chat is a conversation (before: the button turns)
    std::string live_line_;                   // the composer's line while a talk is on
    float live_glow_ = 0.0f, live_tint_[3] = {0.4f, 0.6f, 1.0f};
    std::chrono::steady_clock::time_point live_since_{};
    bool live_quiet_ = false;                 // quieted: the answer in hand is not read any further, the next one is
    Speaker live_speaker_;
    LiveCutter live_cutter_;
    size_t live_fed_ = 0;                     // how much of the answer in hand the cutter has had
    int live_next_ = 0, live_speaking_ = 0, live_waiting_ = 0;
    std::map<int, std::string> live_lines_;   // the sentences given to the voice and not yet said
    std::string live_thread_, live_painted_, live_device_, live_tongue_;
    std::chrono::steady_clock::time_point live_started_{};

    // Voice (app_voice.cpp): dictation into the text box in use, orders, the Captain. Through Voxtype
    // where it is installed, and through Stellar's own speech model where it is not.
    enum class VoiceFor { Text, Order, Captain };
    void setup_voice();
    bool voice_key(const REvent* event);
    bool voice_action(Rid sender, const std::string& name);
    void voice_begin(VoiceFor what, Rid field, std::string place);
    void voice_end();
    void voice_drop();
    void voice_heard(const std::string& text);
    void voice_order(const std::string& text);
    void voice_say(int tone, const std::string& text, const std::string& hint, double seconds);
    void voice_paint();
    void pump_voice();
    std::string voice_wave_of(Rid field) const;
    void paint_voice_wave(Rid widget, RPainter* painter, float width, float height);
    void voice_show(int view, const std::string& title, const std::string& hint);
    VoiceLevels voice_levels_;
    LocalVoice voice_local_{&voice_levels_};   // (after the levels it feeds, so it stops first)
    bool voice_own_ = false;            // Stellar hears by itself: no Voxtype here
    bool voice_fetching_ = false;       // its speech model is being downloaded
    int voice_fetched_ = -1;            // the percent last shown
    // What is understood so far, written where the words will land and corrected as more is said.
    void voice_live(const std::string& words);
    void voice_live_end();
    bool voice_live_on_ = false;
    std::pair<int, int> voice_live_from_{}, voice_live_to_{};
    std::string voice_live_shown_;
    void voice_offer_model();
    int voice_view_ = 0;                // 1 listening, 2 writing: what the wave draws
    std::string voice_captain_words_;   // the Captain bar's own words, put back when it stops listening
    std::string voice_inline_;          // the composer whose own row shows it ("": the pill)
    Rid voice_wave_ = R_INVALID_ID;
    bool voice_adopted_ = false;        // the recording was started with Voxtype's own key
    std::chrono::steady_clock::time_point voice_quiet_until_{}, voice_state_read_{};
    void refresh_voice_settings();
    std::vector<VoiceCommand> voice_commands() const;
    std::vector<VoiceCommand> palette_voice_commands() const;
    void open_palette_on(const std::string& query);
    Voice voice_;
    VoiceFor voice_for_ = VoiceFor::Text;
    Rid voice_field_ = R_INVALID_ID;
    std::string voice_place_, voice_painted_, voice_pending_;
    bool voice_installed_ = false, voice_held_ = false;
    int voice_tone_ = 0;
    std::chrono::steady_clock::time_point voice_pressed_{}, voice_until_{};
    void setup_captain();
    void open_captain();
    void close_captain();
    bool captain_open() const;
    bool captain_action(Rid sender, const std::string& name);
    void captain_workspace_changed();
    void restyle_captain();
    void refresh_captain_settings();
    void change_captain_settings(Rid sender);
    void pump_captain();
    // The Captain writes an agent (app_agent_maker.cpp): a new one from what it is for, a change to one that exists.
    void setup_agent_maker();
    bool agent_maker_action(Rid sender, const std::string& name);
    void pump_agent_maker();
    void open_agent_captain(bool open);
    void agent_maker_opened();
    void agent_maker_say(const std::string& asked);
    void agent_maker_stop();
    int agent_maker_shows(std::string& text) const;
    bool agent_maker_asks() const;
    void agent_maker_take(bool by_hand);
    void agent_maker_drop();
    Rid agent_maker_button(Rid parent, std::vector<std::unique_ptr<std::function<void()>>>& calls, const std::string& text, controls::Button kind, std::function<void()> run);
    void render_agent_maker();
    void render_agent_draft_bar(Rid root, bool whole);
    void render_agent_changes(Rid root);
    void read_captain_library();
    void apply_captain_live();
    void captain_changed();
    void captain_go(CaptainView view);
    void render_captain();
    void render_captain_brief(Rid body);
    void render_captain_find(Rid body);
    void render_captain_answer(Rid body);
    void render_captain_orders(Rid body, CaptainPlan& plan, bool launched);
    void render_captain_log(Rid body);
    void render_captain_creations(Rid body, size_t turn);
    void make_captain_creation(size_t turn, size_t index);
    void open_captain_creation(const CaptainCreation& creation);
    bool start_captain_design(const std::string& brief);
    void render_captain_foot();
    void update_captain_stream();
    void ask_captain(const std::string& question);
    void stop_captain();
    static void handle_captain_event(const ClaudeEvent& event, CaptainTurn& turn, const std::filesystem::path& root);
    // Takes what a Captain's run said into its last turn; true when there was something.
    bool drain_captain(HostedRun& process, std::vector<CaptainTurn>& turns, const std::filesystem::path& root);
    void settle_captain_turn(CaptainTurn& turn);
    void select_captain_row(int index);
    void open_captain_record(const CaptainRecord& record);
    std::string knowledge_page(const GraphOperation& record) const;   // a record to be read, in Markdown
    void open_memory_record(const std::string& record);   // in Knowledge, among the rest
    void open_captain_chat(const std::filesystem::path& workspace, const std::string& thread);
    void launch_captain_plan(size_t count);
    bool start_captain_order(size_t index);
    void advance_captain_plan();
    std::string captain_order_state(const std::string& thread) const;
    void captain_hail(CaptainHail hail);
    void show_captain_hail();
    void end_captain_hail(int choice);          // 1 yes, 0 no, -1 dismissed
    void watch_for_hails();
    void pause_for(const std::string& thread, const std::string& until, const std::string& file);
    std::string captain_doing(const std::vector<ClaudeEvent>& events) const;
    Harness captain_harness() const;
    CaptainCrew captain_crew() const;
    CaptainMood captain_mood() const;
    bool captain_away() const;                  // at work, with the panel closed
    void refresh_captain_status();              // what it is doing, beside its compass, while the panel is closed
    bool captain_unread_ = false;               // its answer came while the panel was closed
    float captain_status_width_ = 0.0f;
    std::string captain_status_;                // what the header says of it
    Rid captain_button(const char* text, controls::Button kind, std::function<void()> run, const char* tooltip = nullptr);
    Rid captain_row(Rid parent, std::function<void()> run, const std::string& name);
    std::uintptr_t captain_callback(std::function<void()> run);
    CaptainStore captain_store_;
    CaptainLibrary captain_library_;
    std::future<CaptainLibrary> captain_reading_;
    bool captain_read_once_ = false, captain_dirty_ = false;
    CaptainView captain_view_ = CaptainView::Brief, captain_under_ = CaptainView::Brief;   // under: shown again when a search is cleared
    std::vector<CaptainTurn> captain_turns_;
    size_t captain_turn_ = 0;                  // the one shown
    std::unique_ptr<HostedRun> captain_process_;
    std::unique_ptr<HostedRun> maker_process_;
    std::vector<AgentMakerTurn> maker_talk_;       // what was said about the open agent
    CaptainTurn maker_turn_;                       // the answer on its way
    AgentMakerReply maker_reply_;
    std::string maker_draft_;                      // a whole definition that waits for the person's word
    std::string maker_before_;                     // the definition it was written against
    std::filesystem::path maker_agent_;            // the agent all of this is about
    bool maker_running_ = false;
    bool maker_fresh_ = false;                     // the agent had no words of its own when this began
    std::set<std::string> maker_own_;              // agents whose person chose to write them by hand
    std::vector<std::unique_ptr<std::function<void()>>> maker_talk_calls_, maker_card_calls_;
    std::vector<std::function<void()>> captain_callbacks_;
    std::vector<CaptainRow> captain_rows_;
    std::vector<std::string> captain_editing_;  // orders whose instructions are unfolded, by title
    int captain_selected_ = -1;
    Rid captain_head_ = R_INVALID_ID, captain_text_ = R_INVALID_ID, captain_doing_ = R_INVALID_ID;
    float captain_height_ = 240.0f;
    // Every workspace has a Captain of its own. Those of the ones not on screen wait here, and go on
    // working: the members above are the one on screen.
    struct CaptainSeat {
        std::unique_ptr<HostedRun> process;
        std::vector<CaptainTurn> turns;
        size_t turn = 0;
        bool unread = false, read_once = false;
        CaptainLibrary library;
        std::vector<CaptainHail> hails;
        std::set<std::string> hailed;
        std::vector<std::string> editing;
        Rid mark = R_INVALID_ID;               // its compass, on the workspace's tab
        bool working() const { return process && process->running(); }
    };
    std::map<std::filesystem::path, CaptainSeat> captain_seats_;
    std::filesystem::path captain_root_;       // the workspace of the one on screen
    std::filesystem::path captain_reading_root_;
    CaptainSeat* captain_seat(const std::filesystem::path& root);   // a parked one that works or has answered
    void pump_captain_seats();
    void paint_captain_seat(Rid widget, RPainter* painter, float width, float height);
    std::int64_t captain_log_end_ = 0;         // a moment of the last day the log shows; 0: today
    std::int64_t captain_visit_ = 0;           // last_seen when the panel opened: what "since" means
    std::chrono::steady_clock::time_point captain_typed_{}, captain_tick_{}, captain_started_{}, captain_active_ = std::chrono::steady_clock::now();
    std::int64_t captain_left_ = 0;            // when the person was last there
    std::vector<CaptainHail> captain_hails_;   // the first is on screen
    std::set<std::string> captain_hailed_;
    std::string captain_live_signature_;
    // Where the code came from (app_origin.cpp): marks in the editor's margin, dots in the tree.
    void find_code_origins();
    void refresh_tree_dots();
    void refresh_code_origins();
    void code_origin_action(bool chat);
    std::string task_request(const std::string& checkpoint) const;
    std::vector<int> code_origins_;          // per line of the open file, its task in code_tasks_, or -1
    std::vector<std::string> code_tasks_;    // checkpoints, the newest first
    std::string code_origin_task_;
    int code_origin_line_ = -1;
    bool code_origins_dirty_ = true, tree_dots_dirty_ = true;
    std::chrono::steady_clock::time_point code_origins_due_{}, code_origin_at_{};
    // Watch (app_watch.cpp): the code of a run beside its chat, live and afterwards, step by step.
    // Light that means something (src/ui/living_light.cpp).
    void setup_light();
    void pump_light();
    void light_waits();
    float light_level() const;
    void fly_prompt(Rid body);
    void follow_hands(const ClaudeEvent& event);
    void open_file_written();
    void celebrate_review();
    void paint_chat_light(Rid widget, RPainter* painter, float width, float height);
    void paint_file_hands(Rid widget, RPainter* painter, float width, float height);
    void paint_warm_lines(Rid widget, RPainter* painter);
    static constexpr int kReviewTabIndex = 4;
    int light_role_ = 0, light_past_role_ = 0;   // the colour role that shines, and the one before it
    float light_from_ = 0.0f;
    // The buttons that fold a panel (navigation, file tree, agent list) show whether it is open.
    struct FoldState { bool known = false, open = true; std::chrono::steady_clock::time_point turned{}; };
    FoldState folds_[3];
    void setup_fold_buttons();
    // The sidebar's icons, each with its one move (nav_icons.cpp).
    struct NavIcon { Rid row = R_INVALID_ID; int which = 0; RSpring spring{}; bool filled = false; bool accent = false; bool danger = false; };   // (danger: the sign is in the danger colour whole, as Stop is)
    std::array<NavIcon, 22> nav_icons_;
    RSpring captain_mark_hover_{};   // the header compass, pointed at (app_captain.cpp)
    void setup_nav_icons();
    std::map<std::string, NavIcon> moving_icons_;   // drawn icons of buttons made in code, by the button's name
    void bind_moving_icon(Rid custom, Rid row, const std::string& key, const char* kind);
    bool moving_icon_known(const std::string& kind) const;
    // Tabs wear a moving sign before their words (nav_icons.cpp). Raven's tab bar draws words only, so the
    // title is given room at its left and the signs are drawn in a layer over the bar, where the bar puts each tab.
    struct TabDress { Rid tabs = R_INVALID_ID, layer = R_INVALID_ID; std::string pad; std::vector<int> which; std::vector<std::string> titles; std::vector<RSpring> springs; int hot = -1; };
    std::map<std::string, TabDress> tab_dress_;
    void dress_tabs(const char* name, std::initializer_list<std::pair<const char*, const char*>> tabs);   // {title, sign}
    void set_tab_title(const char* name, int index, const std::string& title);
    void tick_tab_icons();
    std::string agent_sign_name(const AgentDefinition& agent) const;   // the name of the sign agent_sign() gives
    void moving_face(Rid button, const std::string& key, const char* kind, const std::string& words, float size);
    // Endurance's icon in the header: a ship that docks and lights when it is turned on, and coasts
    // down when it is turned off (nav_icons.cpp).
    struct ShipTrack {
        float value = 0.0f, from = 0.0f, to = 0.0f, at = 0.0f, delay = 0.0f, duration = 1.0f;
        void go(float target, float after, float lasts);
        bool step(float seconds, bool still);
    };
    struct EnduranceShip {
        ShipTrack dock, spin, open;
        std::array<ShipTrack, 4> light;
        RSpring hover{};
        std::chrono::steady_clock::time_point last{};
        bool on = false, drawn = false, moving = false, hold = false;
    } ship_;
    void setup_endurance_icon();
    // The chat's capsule in the header, with the light that circles it while the run works (run_orbit.cpp).
    std::string orbit_state_;
    int orbit_clock_role_ = -2;
    std::chrono::steady_clock::time_point orbit_since_{};
    void setup_run_orbit();
    void paint_run_orbit(Rid widget, RPainter* painter, float width, float height);
    void paint_endurance_icon(RPainter* painter, float width);
    // The mark in the header: still, and every half minute a flyby (nav_icons.cpp).
    Rid mark_layers_[3] = {R_INVALID_ID, R_INVALID_ID, R_INVALID_ID};
    std::chrono::steady_clock::time_point mark_flyby_at_{};
    void setup_mark();
    void paint_mark(Rid widget, RPainter* painter, float size);
    Rid mission_menu_ = R_INVALID_ID;
    Rid answer_menu_ = R_INVALID_ID;   // an answer's More: what its line had no room for
    void open_answer_menu(Rid button, size_t index);
    void open_mission_menu();
    void keep_everything();
    void refresh_keep_all();
    // The file tree and the agent list, each with a line at its edge that resizes it (app_fit.cpp).
    struct Column { float width = 250.0f, shown = 0.0f, grabbed_at = 0.0f, grabbed_width = 0.0f; bool hovered = false, dragged = false; };
    Column columns_[2];
    void setup_columns();
    void size_column(int which, float width);
    float column_room(int which) const;
    void refresh_columns();
    int column_event(int which, const REvent* event);
    bool drag_column(const REvent* event);
    void refresh_fold_buttons();
    std::chrono::steady_clock::time_point light_turned_{}, warm_at_{}, review_done_at_{};
    bool light_waiting_ = false;
    std::string light_thread_;
    Rid light_shader_ = R_INVALID_ID;
    // A light that starts at the left edge of a rectangle and dies to the right (ui/shaders/light.frag).
    void paint_running_light(RPainter* painter, float x, float y, float width, float height, float radius, float reach, const float* colour, float strength);
    Rid flying_prompt_ = R_INVALID_ID, review_done_timer_ = R_INVALID_ID;
    struct Hand {
        std::filesystem::path path;
        std::string tool;
        bool writes = false, held = false;
        std::chrono::steady_clock::time_point taken{}, let_go{};
    };
    std::vector<Hand> hands_;                        // the files agents read or write now, and just did
    std::vector<std::pair<int, int>> warm_lines_;    // lines an agent just wrote in the open file
    void setup_watch();
    void record_run_step(const ClaudeEvent& event, const std::string& checkpoint, std::map<std::string, std::pair<std::string, std::string>>& tools, CheckpointStore* store = nullptr);
    bool watch_open() const;
    void keep_chat_end();
    void open_watch(const std::string& checkpoint, bool live);
    void close_watch();
    void show_watch_step(size_t step, const std::string& path = {});
    void go_to_watch_step(size_t step);
    size_t step_under(float x) const;
    void refresh_watch();
    void paint_watch_glow(Rid widget, RPainter* painter, float height);
    void paint_watch_timeline(Rid widget, RPainter* painter, float width, float height);
    int watch_timeline_event(Rid widget, const REvent* event);
    void continue_from_step();
    bool watch_action(const std::string& name);
    std::map<std::string, std::pair<std::string, std::string>> run_tools_;   // a tool's name and detail, until it ends
    std::string watch_checkpoint_, watch_thread_, watch_path_, watch_back_, watch_back_from_;
    size_t watch_step_ = 0;
    bool watch_live_ = false, watch_playing_ = false, watch_dragging_ = false;
    bool watch_wanted_ = false;   // open the pane by itself when a run writes code
    std::vector<std::pair<int, int>> watch_fresh_;   // the lines the step wrote: first, count
    std::chrono::steady_clock::time_point watch_fresh_at_{}, watch_play_at_{};
    RSpring watch_head_{};
    // Review (app_review.cpp): a task's files, each change kept, undone or commented on.
    void setup_review();
    void open_review(const std::string& checkpoint);
    void show_review_file(const std::string& path, int change = 0);
    void open_checkpoint_file();
    bool review_action(const std::string& name);
    bool review_key(const REvent* event);
    void set_review_mode(bool split);
    void style_diff(Rid diff);           // a diff's grounds, from the theme's own green and red
    void refresh_review_files();
    void refresh_review_comments();
    void refresh_review_bar();
    void annotate_review();
    void go_to_review_change(int change);
    void step_review(int delta);
    void keep_review_change();
    void undo_review_change();
    void redo_review_change();
    void reload_after_review(const std::string& path);
    void open_review_note(bool before, int line);
    void close_review_note(bool add);
    void send_review_comments();
    bool send_words(const std::string& prompt);
    void fix_failed_check(const std::string& checkpoint);
    // `head` and its `spacer`: the debrief's first line. Checks that passed go on it, where there is room.
    void add_proof(Rid turn, const ThreadRunClose& close, size_t index, bool latest, bool inert, Rid head = R_INVALID_ID, Rid spacer = R_INVALID_ID);
    std::string close_checkpoint(size_t index) const;
    std::string review_thread(const std::string& checkpoint) const;   // the chat that ran the task
    int review_row_change(int row) const;                              // -1: not part of a change
    struct ReviewChange {
        ChangeSpan span;
        std::string key;
        bool kept = false;
        int row = -1;        // its first row as the diff is shown now
    };
    std::string review_file_;
    CheckpointStore::Texts review_texts_;
    std::vector<ReviewChange> review_changes_;
    std::vector<int> review_rows_;                  // the change of each row, -1 for none
    std::map<std::string, std::vector<std::string>> review_keys_;   // per file, the names of its changes
    std::map<std::string, std::pair<int, int>> review_counts_;      // per file, lines added and removed
    std::vector<std::string> review_file_rows_;
    int review_change_ = -1;
    int review_bar_change_ = -1;
    bool review_split_ = true;                      // as it is shown
    std::string review_view_;                       // "split" or "unified" once chosen by the person; "": by the room there is
    float review_rows_width_ = -1.0f;
    float review_fit_width_ = -1.0f;                // the room it was last picked for; negative: pick again
    std::string review_checkpoint_;                 // the task the rest of these are about
    std::string review_answer_;                     // what the lead said when it finished
    std::map<std::string, std::string> review_drafts_;   // comments begun and not added, by task, file and line
    size_t review_left_ = 0, review_all_ = 0;       // changes still to decide, and all of them
    bool review_commit_dirty_ = true;
    std::vector<std::string> review_uncommitted_;   // files of the task Git has still to commit
    bool review_narrow_ = false;                    // the list of files is in its narrow width
    size_t review_messages_ = 0;                    // how long the chat was when the answer was last looked for
    std::string review_head_;                       // what the head last said
    std::vector<Rid> check_rows_;
    void refresh_review_head();
    void pick_review_mode();
    void show_review_part(int part);                // 0 the changes, 1 the checks
    void focus_review();
    void settle_review_changes();
    void show_review_reason();
    bool review_undone() const;
    void commit_review();
    void open_review_chat();
    std::string review_draft_key(bool before, int line) const;
    std::string review_answer(const std::string& checkpoint) const;
    bool review_note_before_ = false;
    int review_note_line_ = 0;
    void open_verification(int index);
    void open_diagnostic();
    void rerun_verification();
    void toggle_watch_checks();
    void schedule_watch();
    void pump_verification();
    void restore_checkpoint();
    void open_agent(int index);
    bool save_agent(bool automatic = false);
    void agent_modified();
    void delete_agent();
    void new_agent();
    // The curated catalog (ui/catalog): agent templates and Stellar skills.
    struct SkillRow {
        std::string name;
        std::string description;
        std::string category;
        bool installed = false;
        bool attached = false;
        const CatalogItem* catalog = nullptr;
    };
    Catalog catalog_;
    std::vector<int> catalog_agent_rows_;   // catalog agents shown, in list order
    std::vector<SkillRow> all_skills_;      // catalog and workspace skills, unfiltered
    std::vector<SkillRow> skill_rows_;      // the ones shown, in list order
    std::string catalog_agent_selected_;
    std::string skill_selected_;
    int skill_filter_ = 0;                  // 0 catalog, 1 in workspace, 2 attached to the open agent
    bool catalog_dirty_ = false;            // rows are rebuilt from the frame callback, never inside a row's click
    void open_agent_marketplace();
    void refresh_catalog_lists();
    void show_catalog_agent();
    void show_skill();
    const SkillRow* selected_skill() const;
    Rid add_catalog_row(Rid parent, const std::string& title, const std::string& subtitle, const std::string& marker,
                        int marker_color, bool selected, int index, bool skill);
    void add_catalog_agent();
    void toggle_skill_install();
    void toggle_skill_attach();
    void update_agent_skills();
    bool set_agent_skills(const std::vector<std::string>& names);
    void open_note(int index);
    bool save_note(bool automatic = false);
    void note_modified();
    void new_note();
    void update_preview();
    void open_proposal();
    void accept_proposal();
    void discard_proposal();
    void refresh_knowledge();
    void refresh_knowledge_empty();
    void open_knowledge(int index);
    void open_knowledge_view(int tab = -1);
    void forget_memory();
    bool save_code_file(bool automatic = false);
    void code_modified();
    void pump_autosave();
    bool flush_autosave();
    bool can_discard_code();
    int active_view(Rid view) const;
    void set_active_view(Rid view, int index);
    void refresh_navigation();
    void show_context(int index);
    void set_sidebar_visibility(bool left, bool visible);
    void toggle_sidebar(bool left);
    void update_interface_density();
    void refresh_zoom_controls();
    void zoom_editors(float amount);
    void zoom_interface(float amount);

    // Remote (app_remote.cpp): chats on a paired Stellar server, and this computer's share.
    static constexpr int kRemoteView = 6;  // the Remote destination in more.tabs
    // Automata (app_automata.cpp): who lives in this workspace, and what their hearts did in the background service.
    bool automata_action(const std::string& name);
    void open_automata_view();
    void refresh_automata();
    void pump_automata();
    std::string automata_shown_;         // what the page was drawn from
    // Speaking to one of them: what is being typed to each (the pane is drawn again under the typing,
    // and gives it back), when a key was last pressed, and what its own page last showed of the talk.
    std::map<std::string, std::string> automata_say_draft_;
    std::int64_t automata_say_at_ = 0;
    std::string automaton_talk_shown_;
    void say_to_automaton(const std::string& slug, const std::string& name, const std::string& words);
    // Speaking to one aloud. The microphone on its line: what is heard is said to it, with nothing to
    // press. Live with it: a talk, hands-free, where what the person says goes to it and its answer is
    // spoken (live_to_ is whose talk it is; empty: the talk is with the chat).
    std::string automata_voice_slug_, automata_voice_name_;
    std::string live_to_, live_to_name_;
    std::int64_t live_to_seen_ = 0;          // the time of its last answer already spoken
    std::chrono::steady_clock::time_point live_to_looked_{};
    void live_with_automaton(const std::string& slug, const std::string& name);
    void pump_live_automaton();
    Rid automaton_say_input(Rid parent, const std::string& slug, const std::string& name);
    void fill_automaton_talk(Rid box, const nlohmann::json& said, const std::string& name, bool hearing, size_t newest);
    // "Now": the turn under way as it happens (what it does, what it thinks, how long and how much), in `box`.
    void show_automaton_now(Rid box, const nlohmann::json& working, const std::string& slug, std::int64_t now);
    std::map<Rid, std::string> automata_now_shown_;   // what each such strip was drawn from
    bool automata_tab_forced_ = false;                // STELLAR_AUTOMATA_TAB was taken once
    bool automata_loading_ = false;      // the pickers are being set, not chosen
    // This computer's share: a Server for the open workspace, served on its own thread.
    struct Share {
        Server server;
        std::atomic<bool> stop{false};
        std::thread thread;
        Rid timer = R_INVALID_ID;          // serves the share on the interface thread
        RemoteServer link;                 // the device paired last, whose links are on screen
        std::string devices_shown;         // what the device list was drawn from
        ~Share() {
            stop = true;
            if (thread.joinable()) thread.join();
        }
    };
    std::unique_ptr<Share> share_;
    // Scheduled missions fire from one process per workspace (see SchedulerLock).
    std::unique_ptr<SchedulerLock> scheduler_lock_;
    std::chrono::steady_clock::time_point next_scheduler_check_{};
    void claim_scheduler();
    RemoteStore remote_store_;
    RemoteClient remote_client_;
    std::string remote_server_name_;        // the server remote_client_ is connected to
    std::string remote_thread_id_;          // the chat on screen; empty: a new chat
    std::vector<nlohmann::json> remote_threads_;
    std::map<int, std::string> remote_calls_;  // request id → what it asked for
    std::string remote_streamed_;
    Rid remote_stream_label_ = R_INVALID_ID;
    // The running turn's work, as Chat's Work activity: one row per tool, its dot following it.
    Rid remote_activity_ = R_INVALID_ID;
    std::map<std::string, Rid> remote_activity_dots_;  // tool id → its status dot's slot
    void remote_add_activity(const ClaudeEvent& event);
    bool remote_running_ = false;
    // Connecting happens off the interface thread; a dropped connection is retried with backoff.
    std::future<std::string> remote_connecting_;   // "" on success, else the error
    RemoteServer remote_target_;
    bool remote_retrying_ = false;
    int remote_retry_delay_ = 2;
    std::chrono::steady_clock::time_point remote_retry_at_{};
    void remote_connected();
    bool remote_action(const std::string& name);
    void open_remote_view();
    void refresh_remote_servers();
    void refresh_remote();
    void remote_connect();
    void remote_pair(const char* input);
    void remote_open_thread(const std::string& id);
    void remote_render_thread(const nlohmann::json& thread);
    void remote_render_threads();
    std::string remote_files_path_;       // the folder on the Files page
    void remote_list_files(const std::string& path);
    void remote_render_files(const nlohmann::json& entries);
    nlohmann::json remote_missions_;      // the server's last missions.list / missions.changed
    std::string remote_mission_path_;     // the mission on screen
    void remote_render_missions();
    void remote_open_mission(const std::string& path);
    Rid remote_add_message(const std::string& role, const std::string& text, bool user);
    void remote_send();
    void pump_remote();
    void toggle_share();
    void refresh_share();
    bool share_service_installed() const;
    void tend_share_service();   // a login service left on an older build is started again, unasked
    void toggle_share_service();   // keep sharing with Stellar closed: a login service
    void refresh_share_service();
    RemoteServer pair_link_;       // the device paired last, whose links are on screen
    std::string share_devices_shown_;   // what the device list was drawn from
    void refresh_share_network();  // which Tailscale network this computer is in, and who else is
    void share_pair_device();
    std::string remote_chip_shown_;

    // Updates (app_update.cpp).
    struct UpdateWork {
        std::atomic<bool> done{false};
        std::string error;
    };
    UpdateOptions update_options_;
    std::string update_reason_;        // why this program does not update itself; empty when it does
    std::shared_ptr<UpdateWork> update_work_;
    bool update_asked_ = false;        // the check under way was asked for in Settings
    std::string update_error_;
    Release update_ready_;             // installed, waiting for a restart
    std::string update_started_;       // the version this start is the first of
    std::string update_chip_shown_;
    bool update_when_idle_ = false;    // restart as soon as no agent is at work
    bool restart_requested_ = false;
    void start_updates();
    void update_tick();
    void look_for_update(bool asked);
    void pump_update();
    void pump_update_restart();
    void show_update_card(bool shown);
    void restart_for_update();
    void refresh_update_settings();
    bool update_action(const std::string& name);
    bool runs_working() const;
    bool remote_send_ready_ = true;      // Remote's send wears the accent (something to send)       // what the status bar chip says now
    void refresh_remote_chip();

    static void action(Rid sender, const char* action, void* user);
    static void list_selection(Rid list, int index, void* user);
    static void tab_changed(Rid tabs, int index, void* user);
    static void wiki_link(Rid label, const char* url, void* user);
    static void frame(double delta, void* user);
    static int window_event(Rid window, const REvent* event, void* user);
};

} // namespace stellar
