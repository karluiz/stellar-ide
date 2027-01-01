// One composer (DESIGN.md, Composer): every place that hands work to an agent shares the same
// bands, in the same order: the flight strip while something runs, the cargo going along, the
// words, then the chips (who · how · where) with Recall and the round button at the far end.
// Chat and Tesseract keep their own send logic in app.cpp; this file holds what all of them share.
#include "app.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace stellar {
float composer_editor_height(Rid editor, float maximum);
namespace {

// Each composer: its editor, its outlined shell, its Recall button and its agent chip ("" for none).
struct ComposerPlace {
    const char* editor;
    const char* shell;
    const char* recall;
    const char* agent;
};

constexpr std::array<ComposerPlace, 11> kComposers{{
    {"composer", "composer.shell", "recall.open", "lead.agent"},
    {"tesseract.composer", "tesseract.composer.shell", "tesseract.recall", "tesseract.agent"},
    {"compare.prompt", "compare.shell", "compare.recall", ""},
    {"endurance.input", "endurance.composer.shell", "endurance.recall", ""},
    {"mission.title", "mission.shell", "mission.recall", "mission.agent"},
    {"endurance.step.prompt", "endurance.step.shell", "", ""},
    {"remote.prompt", "remote.shell", "remote.recall", ""},
    {"sprite.prompt", "sprite.shell", "sprite.recall", "sprite.agent"},
    {"score.prompt", "score.shell", "score.recall", "score.agent"},
    {"stage.prompt", "stage.shell", "stage.recall", "stage.agent"},
    {"place.prompt", "place.shell", "place.recall", "place.agent"},   // Levels, Story and Ship
}};

std::string clock_of(std::int64_t seconds) {
    if (seconds < 0) seconds = 0;
    const auto two = [](std::int64_t value) { return (value < 10 ? "0" : "") + std::to_string(value); };
    const auto minutes = seconds / 60;
    return minutes >= 60 ? std::to_string(minutes / 60) + ":" + two(minutes % 60) + ":" + two(seconds % 60)
                         : two(minutes) + ":" + two(seconds % 60);
}

std::string one_line_of(std::string text, size_t limit) {
    std::replace(text.begin(), text.end(), '\n', ' ');
    std::replace(text.begin(), text.end(), '\r', ' ');
    if (text.size() > limit) text = text.substr(0, limit) + "…";
    return text;
}

bool written(const char* text) {
    return text && std::string_view(text).find_first_not_of(" \t\r\n") != std::string_view::npos;
}

void set_label(Rid label, const std::string& text) {
    const char* shown = Rlabel_get_text(label);
    if (!shown || text != shown) Rlabel_set_text(label, text.c_str());
}

} // namespace

// The composer a widget belongs to: the one whose shell holds it. -1 when it is in none of them.
int App::composer_of(Rid widget) const {
    for (auto at = widget; Rwidget_is_valid(at); at = Rwidget_get_parent(at)) {
        for (size_t i = 0; i < kComposers.size(); ++i) {
            if (at == id(kComposers[i].shell)) return static_cast<int>(i);
        }
    }
    return -1;
}

// The composer on screen when nothing in one has the focus: the one of the open view.
int App::visible_composer() const {
    const auto focused = composer_of(Rwindow_get_focused_widget(window_));
    if (focused >= 0) return focused;
    switch (active_view(id("center.tabs"))) {
        case 5: return 1;
        case 6: return 2;
        case 8: return 7;   // Sprites
        case 9: return 8;   // Music
        case 2: return 3;
        case 3: return active_view(id("more.tabs")) == 3 ? 4 : active_view(id("more.tabs")) == kRemoteView ? 6 : 0;
        default: return 0;
    }
}

const char* App::composer_editor(int composer) const {
    return kComposers[static_cast<size_t>(std::clamp(composer, 0, static_cast<int>(kComposers.size()) - 1))].editor;
}
const char* App::composer_shell(int composer) const {
    return kComposers[static_cast<size_t>(std::clamp(composer, 0, static_cast<int>(kComposers.size()) - 1))].shell;
}
const char* App::composer_recall(int composer) const {
    return kComposers[static_cast<size_t>(std::clamp(composer, 0, static_cast<int>(kComposers.size()) - 1))].recall;
}
const char* App::composer_agent(int composer) const {
    return kComposers[static_cast<size_t>(std::clamp(composer, 0, static_cast<int>(kComposers.size()) - 1))].agent;
}

// A chip that stands for a list: it says the list's choice and opens the chip picker over it. The
// list stays, hidden, as the data, so its OnChanged action still does the work when a row is picked.
int App::bind_chip(const char* button, const char* combo, const char* action, const char* kind) {
    ComposerChip chip;
    chip.button = id(button);
    chip.label = make_chip(chip.button, false);
    chip.combo = combo ? id(combo) : R_INVALID_ID;
    chip.action = action ? action : "";
    if (kind && *kind) {
        // A short muted word before the choice ("A", "vs B", "in"), so a row of chips reads as a sentence.
        const auto content = Rwidget_get_parent(chip.label);
        const auto word = Rwidget_create(R_WIDGET_LABEL);
        Rlabel_set_text(word, kind);
        Rlabel_set_text_size(word, 12);
        Rwidget_set_class(word, "muted");
        Rwidget_set_hit_testable(word, R_FALSE);
        Rslot_set_valign(word, R_VALIGN_CENTER);
        Rwidget_insert_child(content, word, 0);
    }
    // Long choices are cut at the chip's width rather than growing the row.
    Rwidget_set_clipping(chip.label, R_TRUE);
    Rwidget_set_max_size(chip.label, 220.0f, -1.0f);
    const int index = static_cast<int>(composer_chips_.size());
    composer_chips_.push_back(chip);
    if (Rwidget_is_valid(chip.combo)) {
        Rwidget_set_user_handle(chip.button, reinterpret_cast<void*>(static_cast<std::uintptr_t>(index)));
        Rbutton_set_clicked_callback(chip.button, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            app.open_chip_picker(static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
        }, this);
    }
    return index;
}

// A chip that repeats another composer's chip: Tesseract's and Worktrees' agent and setup chips.
Rid App::mirror_chip(const char* button, Rid source) {
    ComposerChip chip;
    chip.button = id(button);
    chip.label = make_chip(chip.button, Rwidget_has_class(source, "muted"));
    chip.mirror = source;
    Rwidget_set_clipping(chip.label, R_TRUE);
    Rwidget_set_max_size(chip.label, 150.0f, -1.0f);
    composer_chips_.push_back(chip);
    return chip.label;
}

void App::setup_composers() {
    // Every composer starts at one height, the one its text gives it later (DESIGN.md, Composer: one measure).
    for (const auto& place : kComposers)
        if (const auto editor = id(place.editor); Rwidget_is_valid(editor) && std::string_view(place.editor) != "endurance.step.prompt") Rwidget_set_size(editor, -1.0f, composer_editor_height(editor, 140.0f));
    bind_chip("compare.a.chip", "compare.a.config", "", "A");
    bind_chip("compare.b.chip", "compare.b.config", "", "vs B");
    bind_chip("compare.repo.chip", "compare.repo", "", "in");
    bind_chip("endurance.workflow.chip", "endurance.workflow", "endurance.workflow", "Mission");
    bind_chip("endurance.step.agent.chip", "endurance.step.agent", "endurance.step.changed", "");
    bind_chip("endurance.step.harness.chip", "endurance.step.harness", "endurance.step.changed", "");
    bind_chip("mission.repo.chip", "mission.repo", "", "in");
    bind_chip("remote.harness.chip", "remote.harness", "", "");
    bind_chip("remote.mode.chip", "remote.mode", "", "");
    mirror_chip("tesseract.agent", lead_agent_label_);
    tesseract_setup_label_ = mirror_chip("tesseract.setup", run_setup_summary_);
    tesseract_setup_mark_ = lead_with_mark(tesseract_setup_label_);
    mirror_chip("mission.agent", lead_agent_label_);
    // The sprite workshop's composer is the Chat's own: the same agent, the same run setup and its harness mark.
    mirror_chip("sprite.agent", lead_agent_label_);
    sprite_setup_label_ = mirror_chip("sprite.setup", run_setup_summary_);
    sprite_setup_mark_ = lead_with_mark(sprite_setup_label_);
    mirror_chip("score.agent", lead_agent_label_);
    score_setup_label_ = mirror_chip("score.setup", run_setup_summary_);
    score_setup_mark_ = lead_with_mark(score_setup_label_);
    // The Stage's line to direct the studio is the Chat's composer too.
    mirror_chip("stage.agent", lead_agent_label_);
    stage_setup_label_ = mirror_chip("stage.setup", run_setup_summary_);
    stage_setup_mark_ = lead_with_mark(stage_setup_label_);
    // Levels, Story and Ship have it too: one composer in the whole studio.
    mirror_chip("place.agent", lead_agent_label_);
    place_setup_label_ = mirror_chip("place.setup", run_setup_summary_);
    place_setup_mark_ = lead_with_mark(place_setup_label_);
    // The Stage's, the sprite workshop's and the music studio's: each grows, shows its chips, and opens its / list as Chat's does.
    for (const char* place : {"stage.prompt", "sprite.prompt", "score.prompt", "place.prompt"}) Rtext_editor_set_changed_callback(id(place), [](Rid editor, void* user) {
        auto& app = *static_cast<App*>(user);
        app.refresh_mention_chips(editor);
        Rwidget_set_size(editor, -1.0f, composer_editor_height(editor, 140.0f));   // (as Chat's: DESIGN.md, Composer)
        app.offer_files_after_at(editor);
        // As in Chat: after "/" and after a skill's name the list opens by itself, on the next frame.
        int line = 0, column = 0;
        Rtext_editor_get_cursor(editor, &line, &column);
        const char* text = Rtext_editor_get_line(editor, line);
        // (and after a "/" written later in the sentence, while its word is being typed)
        bool later = false;
        if (text && column > 1) {
            int from = column;
            while (from > 0 && !std::isspace(static_cast<unsigned char>(text[from - 1]))) --from;
            later = from > 0 && from < column && text[from] == '/';
        }
        if ((line == 0 && text && text[0] == '/' && column > 0) || later)
            app.encore_pending_.push_back([&app, editor] { if (Rwidget_is_focused(editor)) Rtext_editor_show_completions(editor); });
    }, this);

    // Compare's, a mission's, a launch's brief and the remote's: they grow with their text and show their
    // @ files as chips, as Chat's does. (They have no / list: what they start is not a run of the lead.)
    for (const char* place : {"compare.prompt", "mission.title", "endurance.input", "remote.prompt"}) Rtext_editor_set_changed_callback(id(place), [](Rid editor, void* user) {
        auto& app = *static_cast<App*>(user);
        app.refresh_mention_chips(editor);
        Rwidget_set_size(editor, -1.0f, composer_editor_height(editor, 140.0f));
        app.offer_files_after_at(editor);
        Rwindow_request_redraw(app.window_);
    }, this);

    // A composer is written in prose: its list offers what its callback gives (@ files, / commands and
    // skills) and never the words already typed, in every one of them alike.
    for (const auto& place : kComposers) Rtext_editor_set_completion_words(id(place.editor), R_FALSE);

    // Every editor of a composer: no ring or row band of its own (its shell is the outline), Enter
    // sends, Shift+Enter breaks the line, Tab leaves, and @ completes workspace files.
    for (size_t i = 2; i < kComposers.size(); ++i) {
        const auto editor = id(kComposers[i].editor);
        Rwidget_set_color(editor, R_COLOR_FOCUS, 0.0f, 0.0f, 0.0f, 0.0f);
        Rwidget_set_color(editor, R_COLOR_ROW_HOVERED, 0.0f, 0.0f, 0.0f, 0.0f);
        if (i == 5) continue;  // the step prompt is a draft: it has no Send, Enter is a new line
        Rwidget_set_event_callback(editor, [](Rid editor, const REvent* event, void* user) -> int {
            auto& app = *static_cast<App*>(user);
            if (event->type == R_EVENT_FOCUS_GAINED || event->type == R_EVENT_FOCUS_LOST) app.update_composer_focus();
            if (app.composer_tab_key(editor, event)) return R_TRUE;
            if (event->type == R_EVENT_KEY_DOWN && (event->key == R_KEY_ENTER || event->key == R_KEY_KP_ENTER) &&
                !(event->modifiers & R_MOD_SHIFT)) {
                if (Rwindow_has_popup(app.window_)) return R_FALSE;  // Enter accepts an open completion
                // (Enter never stops a run: with nothing written in a studio place it does nothing)
                const int place = app.composer_of(editor);
                if (place >= 7 && place <= 10 && !written(Rtext_editor_get_text(editor))) return R_TRUE;
                if (place == 3 && app.endurance_.busy()) return R_TRUE;   // the brief's Enter launches; Stop is the header's
                app.submit_place(place);
                return R_TRUE;
            }
            return R_FALSE;
        }, this);
    }
    for (const size_t i : {size_t{1}, size_t{2}, size_t{3}, size_t{4}, size_t{7}, size_t{8}, size_t{9}, size_t{10}}) {
        const auto editor = id(kComposers[i].editor);
        Rtext_editor_set_completion_callback(editor, [](Rid editor, const char* prefix, void* user) {
            static_cast<App*>(user)->complete_composer(prefix, editor);
        }, this);
        Rtext_editor_set_completion_clear_of(editor, id(kComposers[i].shell));
        Rtext_editor_set_completion_icon_tint(editor, R_TRUE);   // (one-colour glyphs: in the text colour on every theme)
    }
    Rwidget_set_event_callback(id("endurance.step.prompt"), [](Rid, const REvent* event, void* user) -> int {
        if (event->type == R_EVENT_FOCUS_GAINED || event->type == R_EVENT_FOCUS_LOST) static_cast<App*>(user)->update_composer_focus();
        return R_FALSE;
    }, this);
}

// While the word at the caret begins with @, the list of files opens by itself on the next frame, in
// every composer as in Chat's. A word that is already a whole path closes nothing: the list just has no more to offer.
void App::offer_files_after_at(Rid editor) {
    int line = 0, column = 0;
    Rtext_editor_get_cursor(editor, &line, &column);
    const char* text = Rtext_editor_get_line(editor, line);
    if (!text || column < 1) return;
    int from = column;
    while (from > 0 && !std::isspace(static_cast<unsigned char>(text[from - 1]))) --from;
    if (text[from] != '@') return;
    encore_pending_.push_back([this, editor] { if (Rwidget_is_valid(editor) && Rwidget_is_focused(editor)) Rtext_editor_show_completions(editor); });
}

// Enter in, or the round button of, a composer other than Chat's and Tesseract's.
void App::submit_place(int composer) {
    switch (composer) {
        case 0:
        case 1: start_run(); break;
        case 2:
            if (written(Rtext_editor_get_text(id("compare.prompt")))) start_compare();
            else set_status("Describe the task both agents should solve");
            break;
        case 3:
            if (endurance_.busy()) stop_endurance_run();
            else start_endurance_run();
            break;
        case 6: remote_send(); break;
        case 7:
        case 8:
        case 9:
        case 10: {
            // (the round button showing Stop stops the run; with words it sends them, or queues them)
            const char* typed = Rtext_editor_get_text(id(kComposers[static_cast<size_t>(composer)].editor));
            if (!written(typed) && lead_process_ && lead_process_->running()) { stop_run(); break; }
            if (composer == 7) sprite_send();
            else if (composer == 8) score_send();
            else if (composer == 10) room_send();
            else direct_studio();
            break;
        }
        case 4:
            if (written(Rtext_editor_get_text(id("mission.title")))) create_mission();
            else set_status("Describe the task first");
            break;
        default: break;
    }
}

// ---- The chip picker: one row per choice of the list behind a chip, in the composer pickers' look.

void App::open_chip_picker(int chip) {
    const auto panel = id("chip.picker");
    const bool same = chip_picker_for_ == chip;
    close_chip_picker();
    if (same || chip < 0 || chip >= static_cast<int>(composer_chips_.size())) return;
    const auto& binding = composer_chips_[static_cast<size_t>(chip)];
    if (!Rwidget_is_valid(binding.combo) || !Rwidget_is_enabled(binding.button)) return;
    remember_overlay_focus();
    for (const char* name : {"recall.palette", "run.setup", "agent.picker", "command.palette", "theme.gallery"}) Rwidget_set_visibility(id(name), R_COLLAPSED);
    chip_picker_for_ = chip;
    const auto rows = id("chip.picker.rows");
    Rwidget_clear_children(rows);
    chip_picker_rows_.clear();
    const int count = Rcombo_box_get_item_count(binding.combo);
    const int selected = Rcombo_box_get_selected(binding.combo);
    Rid current = R_INVALID_ID;
    for (int i = 0; i < count; ++i) {
        const char* text = Rcombo_box_get_item_text(binding.combo, i);
        const auto row = Rwidget_add_child(rows, controls::row_button(36.0f, 12.0f, i == selected));
        if (i == selected) current = row;
        // A row that names a harness leads with its mark.
        bool tinted = false;
        const auto mark = brand_mark_for(text ? text : "", &tinted);
        Rid holder = row;
        if (Rtexture_is_valid(mark)) {
            holder = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(holder, 10);
            Rwidget_set_hit_testable(holder, R_FALSE);
            Rslot_set_halign(holder, R_HALIGN_LEFT);
            Rslot_set_valign(holder, R_VALIGN_CENTER);
            const auto image = Rwidget_add_child(holder, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(image, 16.0f, 16.0f);
            Rimage_set_texture(image, mark);
            Rimage_set_tint_text(image, tinted ? R_TRUE : R_FALSE);
            Rwidget_set_hit_testable(image, R_FALSE);
            Rwidget_set_accessible_hidden(image, R_TRUE);
            Rslot_set_valign(image, R_VALIGN_CENTER);
        }
        const auto label = Rwidget_add_child(holder, Rlabel_create(text ? text : ""));
        Rlabel_set_text_size(label, 14);
        Rwidget_set_clipping(label, R_TRUE);
        Rwidget_set_hit_testable(label, R_FALSE);
        Rslot_set_halign(label, R_HALIGN_LEFT);
        Rslot_set_valign(label, R_VALIGN_CENTER);
        Rwidget_set_accessible_name(row, (std::string(text ? text : "") + (i == selected ? ", in use" : "")).c_str());
        Rwidget_set_user_handle(row, reinterpret_cast<void*>(static_cast<std::uintptr_t>(i)));
        Rbutton_set_clicked_callback(row, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            app.pick_chip(static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
        }, this);
        Rwidget_set_event_callback(row, [](Rid button, const REvent* event, void* user) -> int {
            auto& app = *static_cast<App*>(user);
            if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
            const auto at = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            if (event->key == R_KEY_ESCAPE) {
                app.close_chip_picker();
                return R_TRUE;
            }
            if (event->key == R_KEY_DOWN || event->key == R_KEY_UP) {
                const auto next = std::clamp(at + (event->key == R_KEY_DOWN ? 1 : -1), 0, static_cast<int>(app.chip_picker_rows_.size()) - 1);
                Rwidget_focus(app.chip_picker_rows_[static_cast<size_t>(next)]);
                return R_TRUE;
            }
            return R_FALSE;
        }, this);
        chip_picker_rows_.push_back(row);
    }
    if (chip_picker_rows_.empty()) {
        chip_picker_for_ = -1;
        set_status("Nothing to choose here yet");
        return;
    }
    const auto shell = composer_shell(composer_of(binding.button));
    Rwidget_set_size(id("chip.picker.results"), -1.0f, std::min(288.0f, 38.0f * static_cast<float>(chip_picker_rows_.size())));
    const char* name = nullptr;
    for (auto at = binding.button; !name && Rwidget_is_valid(at); at = Rwidget_get_parent(at)) name = Rwidget_get_name(at);
    Rwidget_set_visibility(panel, R_VISIBLE);
    if (name) place_composer_panel("chip.picker", name, shell, false);
    Rwidget_focus(Rwidget_is_valid(current) ? current : chip_picker_rows_.front());
}

void App::pick_chip(int index) {
    const int chip = chip_picker_for_;
    close_chip_picker();
    if (chip < 0 || chip >= static_cast<int>(composer_chips_.size())) return;
    const auto& binding = composer_chips_[static_cast<size_t>(chip)];
    if (Rcombo_box_get_selected(binding.combo) == index) return;
    Rcombo_box_set_selected(binding.combo, index);
    if (!binding.action.empty()) App::action(binding.combo, binding.action.c_str(), this);
    refresh_composers();
}

void App::close_chip_picker() {
    if (chip_picker_for_ < 0) return;
    const int chip = std::exchange(chip_picker_for_, -1);
    Rwidget_set_visibility(id("chip.picker"), R_COLLAPSED);
    if (!restore_overlay_focus() && chip < static_cast<int>(composer_chips_.size())) Rwidget_focus(composer_chips_[static_cast<size_t>(chip)].button);
}

// ---- The round button and the strip, painted only when what they show changes.

// state: 0 nothing to send (dimmed), 1 send (accent), 2 queue (accent), 3 stop (Danger square).
void App::paint_send(const std::string& prefix, int state, const char* send_tip, const char* stop_tip) {
    const auto button = id((prefix + ".send").c_str());
    if (!Rwidget_is_valid(button)) return;
    const std::string key = std::to_string(state) + "|" + std::to_string(theme_index_) + "|" + send_tip;
    auto& shown = send_paint_[prefix];
    if (shown == key) return;
    shown = key;
    float text[4];
    Rwidget_get_color(Rwidget_get_parent(Rwidget_get_parent(button)), R_COLOR_TEXT, &text[0], &text[1], &text[2], &text[3]);
    Rwidget_set_color(button, R_COLOR_FOCUS, text[0], text[1], text[2], 1.0f);
    const auto send_icon = id((prefix + ".send.icon").c_str());
    const auto stop_icon = id((prefix + ".send.stop").c_str());
    Rwidget_set_visibility(send_icon, state == 3 ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(stop_icon, state == 3 ? R_VISIBLE : R_COLLAPSED);
    float tint[4];
    if (state == 3) {
        Rbutton_set_style(button, R_BUTTON_DEFAULT);
        Rwidget_set_enabled(button, R_TRUE);
        Rwidget_get_color(button, R_COLOR_DANGER, &tint[0], &tint[1], &tint[2], &tint[3]);
        Rwidget_set_color(stop_icon, R_COLOR_TEXT, tint[0], tint[1], tint[2], tint[3]);
        Rwidget_set_metric(button, R_METRIC_BORDER_WIDTH, 0.0f);
        Rwidget_set_tooltip(button, stop_tip);
        Rwidget_set_accessible_name(button, stop_tip);
    } else {
        Rbutton_set_style(button, state != 0 ? R_BUTTON_PRIMARY : R_BUTTON_DEFAULT);
        Rwidget_set_enabled(button, state != 0 ? R_TRUE : R_FALSE);
        Rwidget_get_color(button, state != 0 ? R_COLOR_ACCENT_TEXT : R_COLOR_TEXT_DISABLED, &tint[0], &tint[1], &tint[2], &tint[3]);
        Rwidget_set_color(send_icon, R_COLOR_TEXT, tint[0], tint[1], tint[2], tint[3]);
        // With nothing to send the circle is still a control you can find: its edge takes the
        // secondary text colour (3:1 or more) instead of fading into the composer.
        float edge[4];
        Rwidget_get_color(button, state != 0 ? R_COLOR_ACCENT : R_COLOR_TEXT_DISABLED, &edge[0], &edge[1], &edge[2], &edge[3]);
        Rwidget_set_color(button, R_COLOR_CONTROL_BORDER, edge[0], edge[1], edge[2], edge[3]);
        Rwidget_set_metric(button, R_METRIC_BORDER_WIDTH, 1.0f);
        Rwidget_set_tooltip(button, send_tip);
        std::string said = send_tip;   // (its name is the tip without the key)
        if (const auto key = said.find(" ("); key != std::string::npos) said.erase(key);
        Rwidget_set_accessible_name(button, said.c_str());
    }
}

// The flight strip of a composer. tone: 0 working (Accent), 1 waiting (Warning), 2 landed (Success), 3 failed (Danger).
void App::set_composer_strip(const std::string& prefix, bool shown, int tone, const std::string& state,
                             const std::string& action, const std::string& time, bool cancel, bool flight) {
    const auto strip = id((prefix + ".strip").c_str());
    if (!Rwidget_is_valid(strip)) return;
    const bool was = Rwidget_get_visibility(strip) == R_VISIBLE;
    if (was != shown) {
        Rwidget_set_visibility(strip, shown ? R_VISIBLE : R_COLLAPSED);
        Rwidget_set_visibility(id((prefix + ".strip.line").c_str()), shown ? R_VISIBLE : R_COLLAPSED);
    }
    if (!shown) return;
    set_label(id((prefix + ".strip.state").c_str()), state);
    // One line: the state, then what is done now after a dot.
    // An action that only repeats the state ("Reviewing knowledge · Reviewing knowledge") says nothing.
    auto now = one_line_of(action, 140);
    if (now == state || state.rfind(now, 0) == 0) now.clear();
    set_label(id((prefix + ".strip.action").c_str()), now.empty() ? std::string() : "· " + now);
    set_label(id((prefix + ".strip.time").c_str()), time);
    const auto cancel_button = id((prefix + ".strip.cancel").c_str());
    if ((Rwidget_get_visibility(cancel_button) == R_VISIBLE) != cancel) Rwidget_set_visibility(cancel_button, cancel ? R_VISIBLE : R_COLLAPSED);
    const std::string key = std::to_string(tone) + "|" + std::to_string(theme_index_) + (flight ? "|f" : "");
    auto& painted = strip_paint_[prefix];
    if (painted == key) return;
    painted = key;
    static constexpr RColorRole roles[] = {R_COLOR_ACCENT, R_COLOR_WARNING, R_COLOR_SUCCESS, R_COLOR_DANGER};
    Rwidget_set_color_role(id((prefix + ".strip.dot").c_str()), R_COLOR_PANEL, roles[std::clamp(tone, 0, 3)], 1.0f);
    // The crew's phrase is in the accent, in the interface's own face and size like the words after
    // it, so both sit on one baseline (monospace at another size stood above them).
    const auto state_label = id((prefix + ".strip.state").c_str());
    Rlabel_set_font(state_label, R_INVALID_ID);
    if (flight) {
        Rwidget_set_color_role(state_label, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    } else {
        Rwidget_set_color_role(state_label, R_COLOR_TEXT, R_COLOR_TEXT, 1.0f);
    }
}

bool App::place_landed_recently() const {
    return place_landed_at_ != std::chrono::steady_clock::time_point{} && std::chrono::steady_clock::now() - place_landed_at_ < std::chrono::seconds(45);
}

// Every frame: chips say their lists' choices, editors grow with their lines, the round buttons and
// strips follow what runs. Each write happens only on a change.
void App::refresh_composers() {
    settle_workspace_tabs();
    // One column for every composer under centred work (DESIGN.md, Composers): as in Chat, 860 wide in the
    // middle, the margins growing with the room. Each row's side padding follows its parent's width.
    {
        const auto column = [&](Rid row, float side, float top, float bottom) {
            if (!Rwidget_is_valid(row) || Rwidget_get_visibility(row) != R_VISIBLE) return;
            float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
            Rwidget_get_rect(Rwidget_get_parent(row), &x, &y, &width, &height);
            if (width <= 0.0f) return;
            const float margin = std::max(side, (width - 860.0f) / 2.0f);
            auto& last = composer_margins_[row];
            if (last == margin) return;
            last = margin;
            Rslot_set_padding(row, margin, top, margin, bottom);
        };
        column(id("mission.form"), 16.0f, 0.0f, 16.0f);
        column(Rwidget_get_parent(id("sprite.shell")), 18.0f, 12.0f, 16.0f);
        column(Rwidget_get_parent(id("score.shell")), 18.0f, 12.0f, 16.0f);
        column(Rwidget_get_parent(id("stage.shell")), 18.0f, 12.0f, 16.0f);
        column(Rwidget_get_parent(id("place.shell")), 18.0f, 12.0f, 16.0f);   // (Levels, Story and Ship: the same column)
        // (Compare's and a mission's brief: a width cap on a filling slot does not hold, so they keep the column this way too)
        column(id("compare.form"), 16.0f, 0.0f, 16.0f);
        column(id("mission.form"), 16.0f, 0.0f, 16.0f);
    }
    place_header_patch();
    for (auto& chip : composer_chips_) {
        const char* text = nullptr;
        bool enabled = true;
        if (Rwidget_is_valid(chip.mirror)) {
            text = Rlabel_get_text(chip.mirror);
        } else if (Rwidget_is_valid(chip.combo)) {
            const int selected = Rcombo_box_get_selected(chip.combo);
            text = selected >= 0 ? Rcombo_box_get_item_text(chip.combo, selected) : "None";
            enabled = Rwidget_is_enabled(chip.combo) && Rcombo_box_get_item_count(chip.combo) > 0;
        }
        // A harness on its default model is named alone, as the run setup's chip names it ("Claude Code",
        // never "· Default model"); the picker's rows keep the whole name.
        std::string words = text ? text : "";
        static const std::string plain = " · Default model";
        if (words.size() > plain.size() && words.compare(words.size() - plain.size(), plain.size(), plain) == 0) words.erase(words.size() - plain.size());
        set_label(chip.label, words);
        // A choice that names a harness wears its mark before the words, as the run setup does.
        if (!Rwidget_is_valid(chip.mirror)) {
            bool tinted = false;
            const auto mark = brand_mark_for(text ? text : "", &tinted);
            if (Rtexture_is_valid(mark) && !Rwidget_is_valid(chip.mark)) {
                const auto content = Rwidget_get_parent(chip.label);
                int at = 0;
                while (at < Rwidget_get_child_count(content) && Rwidget_get_child(content, at) != chip.label) ++at;
                chip.mark = Rwidget_create(R_WIDGET_IMAGE);
                Rwidget_set_size(chip.mark, 14.0f, 14.0f);
                Rwidget_set_hit_testable(chip.mark, R_FALSE);
                Rwidget_set_accessible_hidden(chip.mark, R_TRUE);
                Rslot_set_valign(chip.mark, R_VALIGN_CENTER);
                Rwidget_insert_child(content, chip.mark, at);
            }
            if (Rwidget_is_valid(chip.mark)) {
                const bool shown = Rtexture_is_valid(mark);
                if (shown && chip.mark_texture != mark) {
                    chip.mark_texture = mark;
                    Rimage_set_texture(chip.mark, mark);
                    Rimage_set_tint_text(chip.mark, tinted ? R_TRUE : R_FALSE);
                }
                if ((Rwidget_get_visibility(chip.mark) == R_VISIBLE) != shown) Rwidget_set_visibility(chip.mark, shown ? R_VISIBLE : R_COLLAPSED);
            }
        }
        if ((Rwidget_is_enabled(chip.button) != 0) != enabled) Rwidget_set_enabled(chip.button, enabled ? R_TRUE : R_FALSE);
    }
    // The header's run state is news while something runs, waits or failed. COMPLETE is only the
    // chat's own state: it shows in Chat, not over Files, Agents or Knowledge. READY is no news at
    // all, and an empty chat's title ("New chat") would only repeat the New chat action beside it.
    {
        const auto state = id("run.state");
        const std::string_view text = run_state_;  // the state code; the label shows it in words
        // (the capsule's light says Running, and its green says Complete: the word is for the rest)
        // On Chat, while the composer's strip carries the state and the clock, the capsule keeps only the
        // chat's name: the news is said once, where the person is looking.
        // (the strip is shown further down, a frame after its run begins: the run itself says it is coming,
        // so the clock does not show here for that one frame)
        const bool strip_says = active_view(id("center.tabs")) == 0 &&
                                (Rwidget_get_visibility(id("composer.strip")) == R_VISIBLE || (!run_tesseract_ && (lead_process_->running() || wiki_process_->running())));
        const bool shown = !strip_says && text != "READY" && text != "RUNNING" && text != "DEMO · ACTIVE" && text != "COMPLETE";
        if ((Rwidget_get_visibility(state) == R_VISIBLE) != shown) Rwidget_set_visibility(state, shown ? R_VISIBLE : R_COLLAPSED);
        const auto title = id("run.title");
        const std::string_view name = Rlabel_get_text(title) ? Rlabel_get_text(title) : "";
        // Away from Chat the page names itself in its display title: the chat's title and its last
        // clock come back to the header only while its run is live.
        const bool live = lead_process_->running() || wiki_process_->running();
        const bool chat_here = active_view(id("center.tabs")) == 0 || live;
        const bool titled = (workspace_tab_layout_ & 2) == 0 && name != "New chat" && chat_here;
        if ((Rwidget_get_visibility(title) == R_VISIBLE) != titled) Rwidget_set_visibility(title, titled ? R_VISIBLE : R_COLLAPSED);
        const auto timing = id("run.timing");
        const bool timed = chat_here && !strip_says && (live || displayed_elapsed_seconds_ > 0);
        if ((Rwidget_get_visibility(timing) == R_VISIBLE) != timed) Rwidget_set_visibility(timing, timed ? R_VISIBLE : R_COLLAPSED);
        // The capsule holds them, and goes when none is shown; the clock takes the state's colour.
        const bool any = Rwidget_get_visibility(state) == R_VISIBLE || Rwidget_get_visibility(title) == R_VISIBLE || timed;
        const auto stage = id("run.orbit.stage");
        if ((Rwidget_get_visibility(stage) == R_VISIBLE) != any) Rwidget_set_visibility(stage, any ? R_VISIBLE : R_COLLAPSED);
        const bool running = text == "RUNNING" || text == "DEMO · ACTIVE";
        const int role = running ? R_COLOR_ACCENT : text == "COMPLETE" ? R_COLOR_SUCCESS : (text == "ERROR" || text == "STOPPED" || text == "KNOWLEDGE ERROR") ? R_COLOR_DANGER : -1;
        if (role != orbit_clock_role_) {
            orbit_clock_role_ = role;
            if (role < 0) Rwidget_clear_color(timing, R_COLOR_TEXT);
            else colour_label(timing, role);
            Rwidget_invalidate(id("run.orbit"));
        }
    }
    // Cargo chips sit on the composer as small raised tiles: the control fill and the quiet border.
    if (cargo_theme_ != theme_index_) {
        cargo_theme_ = theme_index_;
        for (const char* name : {"tesseract.selection.chip", "composer.quote.chip"}) {
            const auto chip = id(name);
            Rwidget_set_color_role(chip, R_COLOR_PANEL, R_COLOR_CONTROL, 1.0f);
            Rwidget_set_color_role(chip, R_COLOR_BORDER, R_COLOR_SEPARATOR, 1.0f);
        }
    }
    // The quote chip's words end in "…" within the composer: their width is set from the room left
    // (an ellipsis label without a width of its own would shrink to the "…" alone).
    if (Rwidget_get_visibility(id("composer.quote")) == R_VISIBLE) {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        Rwidget_get_rect(id("composer.shell"), &x, &y, &w, &h);
        const char* text = Rlabel_get_text(id("composer.quote.text"));
        const char* who = Rlabel_get_text(id("composer.quote.who"));
        const float natural = 6.6f * static_cast<float>(text ? std::string_view(text).size() : 0);
        const float room = std::max(80.0f, std::min(560.0f, w - 24.0f - 86.0f - 6.6f * static_cast<float>(who ? std::string_view(who).size() : 0)));
        const float width = std::round(std::min(natural, room));
        if (std::abs(width - quote_text_width_) > 0.5f) {
            quote_text_width_ = width;
            Rwidget_set_size(id("composer.quote.text"), width, -1.0f);
        }
    }
    for (const char* name : {"compare.prompt", "endurance.input", "mission.title", "remote.prompt"}) {
        const auto editor = id(name);
        const float height = composer_editor_height(editor, 140.0f);   // Chat's measure: one for every composer
        auto& shown = editor_heights_[name];
        if (shown != height) Rwidget_set_size(editor, -1.0f, shown = height);
    }

    // Compare: the round button starts both agents (Stop both lives on the task card while they run).
    const bool compare_ready = written(Rtext_editor_get_text(id("compare.prompt"))) && !compare_repository_rows_.empty() && !compare_.busy();
    paint_send("compare", compare_ready ? 1 : 0, "Compare (Enter)", "Stop both");

    // Missions: the round button launches the mission; during a flight it is Stop, and the strip
    // carries the flight's state, its latest log line and the mission clock.
    const auto* run = endurance_.active_run();
    const bool flying = endurance_.busy();
    // (Launch is the header's button, not a round one: the brief is a field of the mission.)
    {
        const auto launch = id("endurance.launch");
        const std::string key = std::string(flying ? "stop" : current_endurance_workflow() ? "go" : "none") + std::to_string(theme_index_);
        auto& shown = send_paint_["endurance.launch"];
        if (Rwidget_is_valid(launch) && shown != key) {
            shown = key;
            // (Launch is dark on the accent; Stop is the danger colour on a quiet button, as Chat's is)
            wear_icon("endurance.launch", flying ? "stop" : "launch", !flying);
            moving_icons_["endurance.launch"].danger = flying;
            Rwidget_set_accessible_name(launch, flying ? "Stop the mission" : "Launch mission");
            Rbutton_set_style(launch, flying ? R_BUTTON_DEFAULT : R_BUTTON_PRIMARY);
            Rwidget_set_class(launch, flying ? "danger" : "");
            Rwidget_set_enabled(launch, flying || current_endurance_workflow() ? R_TRUE : R_FALSE);
            Rwidget_set_tooltip(launch, flying ? "Stop the mission" : "Launch mission (Enter in the brief)");
        }
    }
    if (run && flying) {
        const bool docked = run->status == "waiting";
        const std::string state = (docked ? "Docked · approval needed · " : "In flight · ") + run->workflow_name;
        const std::string action = run->log.empty() ? std::string("Launching") : run->log.back().text;
        set_composer_strip("endurance", true, docked ? 1 : 0, state, action, "T+" + clock_of(endurance_now() - run->created_at), false);
    } else {
        set_composer_strip("endurance", false, 0, "", "", "", false);
    }

    // Worktrees: the round button creates the worktree and runs the task in it.
    paint_send("mission", mission_create_ready_ && written(Rtext_editor_get_text(id("mission.title"))) ? 1 : 0,
               "Create the worktree and run (Enter)", "Stop the run");

    // Chat and Tesseract share the lead: its run, its queue, its clock.
    const bool lead_running = lead_process_->running();
    const bool wiki_running = wiki_process_->running();
    const bool queued = !queued_prompt_.empty();
    const auto clock = clock_of(static_cast<std::int64_t>(run_elapsed_seconds_));
    const auto next = "Next: “" + one_line_of(queued_prompt_, 90) + "”";
    // A run a studio place asked for shows there: working, then Done for a while (FlightStrip).
    {
        if (place_was_running_ && !lead_running) place_landed_at_ = std::chrono::steady_clock::now(), place_steps_ = activity_count_;
        place_was_running_ = lead_running;
        const auto root = workspace_.root().string() + "/";
        auto action = current_action_;
        for (auto at = action.find(root); root.size() > 1 && at != std::string::npos; at = action.find(root)) action.erase(at, root.size());
        static const std::pair<const char*, const char*> places[] = {{"stage", "The crew"}, {"sprite", "The asset smith"}, {"score", "The sound designer"}, {"place", "The crew"}};
        for (const auto& [place, who] : places) {
            const bool working = lead_running && !place_run_.empty();
            // (Levels, Story and Ship share one composer: a run any of them asked for lands there)
            const bool rooms = std::string_view(place) == "place" && (place_run_ == "level" || place_run_ == "story" || place_run_ == "ship");
            const bool landed = !lead_running && (place_run_ == place || rooms) && place_landed_recently();
            const bool failed = landed && last_run_failed_;
            std::string state = working ? (chatter_phrase_.empty() ? std::string(who) + " is at work" : chatter_phrase_) : failed ? "The run stopped" : "Done";
            std::string said = working ? action : place_written_.empty() ? std::to_string(place_steps_) + (place_steps_ == 1 ? " step" : " steps") + " · the whole run is in Chat"
                                                                        : "wrote " + place_written_;
            const auto steps = std::to_string(activity_count_) + (activity_count_ == 1 ? " step · " : " steps · ");
            // Work that waits its turn is said here: how much, and what is next.
            const auto waiting = studio_jobs_here();
            if (waiting > 0) {
                const auto root = workspace_.root().string();
                const auto next = std::find_if(studio_jobs_.begin(), studio_jobs_.end(), [&](const StudioJob& job) { return job.root == root; });
                const auto more = waiting > 1 ? " · and " + std::to_string(waiting - 1) + " more" : std::string();
                if (lead_running && !working) state = "A run from Chat is at work · " + std::to_string(waiting) + " queued";
                else if (!working) state = failed || last_run_failed_ ? "The run stopped · " + std::to_string(waiting) + " waiting" : "Starting the next";
                else state += " · " + std::to_string(waiting) + " queued";
                said = "Next: " + next->label + more;
            }
            set_composer_strip(place, working || landed || waiting > 0, failed ? 3 : waiting > 0 && !working ? 1 : landed ? 2 : 0, state, said,
                               working ? (activity_count_ > 0 ? steps + clock : clock) : std::string(), waiting > 0, working);
        }
    }
    {
        const bool mine = !run_tesseract_;
        const bool queue_here = queued && !queued_tesseract_;
        const bool failed = mine && last_run_failed_ && !lead_running && !wiki_running && !last_prompt_.empty();
        // (a failure is said by its card in the chat; here only while a follow-up waits on it)
        const bool shown = (mine && (lead_running || wiki_running)) || queue_here;
        // While the lead works the state is the crew's phrase ("Doing orbital mechanics…"): the run is
        // said here once, so the transcript keeps no chatter line of its own.
        const bool flight = lead_running && !failed && !queue_here;
        std::string state = wiki_running ? "Reviewing knowledge" : chatter_phrase_.empty() ? "Working…" : chatter_phrase_;
        if (failed) state = queue_here ? "Run failed · follow-up paused" : "Run failed";
        else if (!lead_running && !wiki_running && queue_here) state = "Follow-up queued";
        else if (queue_here) state = (wiki_running ? "Reviewing knowledge" : "Working") + std::string(" · 1 queued");
        std::string action = queue_here ? next : current_action_;
        // Paths read from the workspace, not from the root of the disk.
        if (const auto root = workspace_.root().string() + "/"; root.size() > 1) {
            for (auto at = action.find(root); at != std::string::npos; at = action.find(root)) action.erase(at, root.size());
        }
        const auto steps = std::to_string(activity_count_) + (activity_count_ == 1 ? " step · " : " steps · ");
        // The studio's line of jobs is said in Chat too: how many wait, which is next, and all of them
        // on hover. Cancel empties it (cancel_queued).
        const auto jobs = studio_jobs_here();
        bool shown_here = shown, cancel_here = queue_here;
        std::string listed;
        if (jobs > 0) {
            const auto here = workspace_.root().string();
            std::string first;
            int n = 0;
            for (const auto& job : studio_jobs_) if (job.root == here) {
                if (first.empty()) first = job.label;
                listed += (listed.empty() ? "" : "\n") + std::to_string(++n) + ". " + job.label;
            }
            const auto more = jobs > 1 ? " · and " + std::to_string(jobs - 1) + " more" : std::string();
            if (queue_here) action += " · then " + std::to_string(jobs) + " from the studio";
            else {
                state = lead_running || wiki_running ? state + " · " + std::to_string(jobs) + " queued"
                      : last_run_failed_ ? "Run failed · " + std::to_string(jobs) + " waiting" : "Starting the next";
                action = "Next: " + first + more + (lead_running && !current_action_.empty() ? " · now: " + action : "");
                cancel_here = true;
            }
            shown_here = true;
        }
        set_composer_strip("composer", shown_here, failed ? 3 : queue_here || (jobs > 0 && !lead_running) ? 1 : 0, state, action,
                           lead_running && activity_count_ > 0 ? steps + clock : clock, cancel_here, flight && !(jobs > 0 && !lead_running));
        if (listed != strip_jobs_tip_) {
            strip_jobs_tip_ = listed;
            Rwidget_set_tooltip(id("composer.strip.action"), listed.empty() ? "" : ("Waiting, in order:\n" + listed).c_str());
            Rwidget_set_tooltip(id("composer.strip.cancel"), listed.empty() ? "Remove the queued follow-up" : "Empty the line of waiting work");
            Rbutton_set_text(id("composer.strip.cancel"), listed.empty() ? "Cancel" : "Clear queue");
        }
        // In flight the crew's pulsar stands where the dot is, in the accent, blinking with the phrase.
        const auto glyph = id("composer.strip.glyph");
        if ((Rwidget_get_visibility(glyph) == R_VISIBLE) != flight) {
            Rwidget_set_visibility(glyph, flight ? R_VISIBLE : R_COLLAPSED);
            Rwidget_set_visibility(id("composer.strip.dot"), flight ? R_COLLAPSED : R_VISIBLE);
        }
        if (flight && strip_glyph_theme_ != theme_index_) {
            strip_glyph_theme_ = theme_index_;
            Rimage_set_tint_role(glyph, R_COLOR_ACCENT, 1.0f);
        }
    }
    {
        // Tesseract keeps its last result in the strip until the next prompt.
        const bool queue_here = queued && queued_tesseract_;
        const bool activity = run_tesseract_ && !last_prompt_.empty();
        std::string state = "Run complete";
        int tone = 2;
        if (last_run_failed_) state = "Creation failed", tone = 3;
        else if (current_action_ == "Stopped") state = "Creation stopped", tone = 3;
        else if (wiki_running) state = "Reviewing the result", tone = 0;
        else if (lead_running) state = "Creating your interface", tone = 0;
        else if (!tesseract_.empty()) state = "Interface ready";
        std::string action = current_action_;
        // While it is made: the part in work and how far, in place of what the agent's last tool was.
        if (lead_running && run_tesseract_) {
            if (const auto line = tesseract_.live_line(); !line.empty()) action = line;
        }
        if (!lead_running && !wiki_running && tone == 2 && !tesseract_.empty()) {
            const auto frames = tesseract_.roots().size();
            action = std::to_string(frames) + (frames == 1 ? " frame" : " frames") + " live · “" + one_line_of(last_prompt_, 60) + "”";
        }
        if (queue_here) {
            action = next;
            tone = 1;
            if (activity && (lead_running || wiki_running)) state += " · 1 queued";
            else state = "Refinement queued";
        }
        set_composer_strip("tesseract", activity || queue_here, tone, state, action, clock, queue_here);
        Rwidget_set_tooltip(id("tesseract.strip.action"), (queue_here ? queued_prompt_ : last_prompt_).c_str());
    }
}

// ---- The picture viewer ----------------------------------------------------------------------
// A thumbnail is too small to check what was pasted. A click on one (in a composer's strip or in a
// sent message) shows the picture over the window, as large as fits and never above its own size.

void App::setup_image_viewer() {
    Rcustom_set_paint_callback(id("image.viewer.scrim"), [](Rid widget, RPainter* painter, float width, float height, void*) {
        float c[4];
        Rwidget_get_color(widget, R_COLOR_WINDOW, &c[0], &c[1], &c[2], &c[3]);
        const bool light = c[0] + c[1] + c[2] > 1.5f;
        Rdraw_rect(painter, 0, 0, width, height, 0, light ? c[0] * 0.30f : 0.0f, light ? c[1] * 0.30f : 0.0f, light ? c[2] * 0.32f : 0.0f, light ? 0.72f : 0.82f);
    }, this);
    Rwidget_set_event_callback(id("image.viewer.scrim"), [](Rid, const REvent* event, void* user) -> int {
        if (event->type == R_EVENT_MOUSE_DOWN) static_cast<App*>(user)->close_image_viewer();
        return event->type == R_EVENT_MOUSE_DOWN || event->type == R_EVENT_MOUSE_WHEEL ? R_TRUE : R_FALSE;
    }, this);
}

void App::make_viewable(Rid picture, const std::string& path, const std::string& caption) {
    const auto entry = std::pair<std::string, std::string>{path, caption};
    auto found = std::find(viewable_images_.begin(), viewable_images_.end(), entry);
    if (found == viewable_images_.end()) found = viewable_images_.insert(viewable_images_.end(), entry);
    // The index, plus one so that the first picture is not a null handle.
    Rwidget_set_user_handle(picture, reinterpret_cast<void*>(static_cast<std::uintptr_t>(found - viewable_images_.begin() + 1)));
    Rwidget_set_hit_testable(picture, R_TRUE);
    Rwidget_set_event_callback(picture, [](Rid clicked, const REvent* event, void* user) -> int {
        if (event->type != R_EVENT_MOUSE_DOWN || event->button != R_MOUSE_LEFT) return R_FALSE;
        const auto index = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(clicked));
        if (index == 0) return R_FALSE;
        // Opened after this event: the click must not also reach the scrim it brings up.
        auto& app = *static_cast<App*>(user);
        app.encore_pending_.push_back([&app, index] { app.view_image(index - 1); });
        return R_TRUE;
    }, this);
}

bool App::shows_as_picture(const std::filesystem::path& path) {
    auto extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const char* one : {".png", ".jpg", ".jpeg", ".gif", ".webp", ".bmp", ".svg"}) if (extension == one) return true;
    return false;
}

// A picture a run made opens beside the talk, in the panel at the right, and not in Files: the chat
// stays where it is. `pictures` are the ones it stands among (the arrows go through them).
void App::show_pictures(std::vector<std::filesystem::path> pictures, size_t index) {
    side_pictures_ = std::move(pictures);
    show_picture(index);
}

void App::show_picture(size_t index) {
    if (index >= side_pictures_.size()) return;
    side_picture_ = index;
    const auto& path = side_pictures_[index];
    const auto texture = Rtexture_create_from_file(path.string().c_str());
    int width = 0, height = 0;
    if (Rtexture_is_valid(texture)) Rtexture_get_size(texture, &width, &height);
    if (width <= 0 || height <= 0) {
        if (Rtexture_is_valid(texture)) Rtexture_destroy(texture);
        set_status(path.filename().string() + " cannot be shown as a picture · it is opened in Files");
        open_code_file(path);
        return;
    }
    const auto image = id("picture.pane.image");
    Rimage_set_texture(image, texture);
    // As wide as the panel lets it be and no larger than it is, from the top; a tall one stops short of the buttons.
    float window_x = 0.0f, window_y = 0.0f, window_width = 0.0f, window_height = 900.0f;
    Rwidget_get_rect(Rwindow_get_content(window_), &window_x, &window_y, &window_width, &window_height);
    const float scale = std::min({1.0f, (kPicturePane - 24.0f) / static_cast<float>(width), std::max(160.0f, window_height - 260.0f) / static_cast<float>(height)});
    Rwidget_set_size(image, -1.0f, std::max(24.0f, static_cast<float>(height) * scale));
    if (Rtexture_is_valid(side_picture_texture_)) Rtexture_destroy(side_picture_texture_);
    side_picture_texture_ = texture;
    std::error_code error;
    const auto inside = std::filesystem::relative(path, workspace_.root(), error);
    const auto name = error || inside.empty() || *inside.begin() == ".." ? path.string() : inside.generic_string();
    const auto caption = name + " · " + std::to_string(width) + " × " + std::to_string(height);
    Rlabel_set_text(id("picture.pane.caption"), caption.c_str());
    const bool several = side_pictures_.size() > 1;
    Rwidget_set_visibility(id("picture.pane.previous"), several ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("picture.pane.next"), several ? R_VISIBLE : R_COLLAPSED);
    Rlabel_set_text(id("picture.pane.count"), several ? (std::to_string(index + 1) + " of " + std::to_string(side_pictures_.size())).c_str() : "");
    make_viewable(image, path.string(), caption);
    show_context(5);
}

void App::view_image(size_t index) {
    if (index >= viewable_images_.size()) return;
    const auto& [path, caption] = viewable_images_[index];
    const auto texture = Rtexture_create_from_file(path.c_str());
    int width = 0, height = 0;
    if (Rtexture_is_valid(texture)) Rtexture_get_size(texture, &width, &height);
    if (width <= 0 || height <= 0) {
        if (Rtexture_is_valid(texture)) Rtexture_destroy(texture);
        set_status("The image file is no longer available");
        return;
    }
    close_image_viewer();
    image_viewer_texture_ = texture;
    float x = 0, y = 0, window_width = 1600, window_height = 960;
    Rwidget_get_rect(Rwindow_get_content(window_), &x, &y, &window_width, &window_height);
    const float room_width = std::max(200.0f, window_width - 96.0f), room_height = std::max(160.0f, window_height - 140.0f);
    const float scale = std::min({1.0f, room_width / static_cast<float>(width), room_height / static_cast<float>(height)});
    const auto picture = id("image.viewer.picture");
    Rwidget_set_size(picture, std::max(24.0f, width * scale), std::max(24.0f, height * scale));
    Rimage_set_stretch(picture, R_STRETCH_FIT);
    Rimage_set_corner_radius(picture, 10.0f);
    Rimage_set_texture(picture, texture);
    Rwidget_set_accessible_name(picture, caption.c_str());
    Rlabel_set_text(id("image.viewer.caption"), (caption + " · Esc or a click closes").c_str());
    Rwidget_set_visibility(id("image.viewer.scrim"), R_VISIBLE);
    Rwidget_set_visibility(id("image.viewer"), R_VISIBLE);
}

bool App::close_image_viewer() {
    if (Rwidget_get_visibility(id("image.viewer.scrim")) != R_VISIBLE) return false;
    Rwidget_set_visibility(id("image.viewer.scrim"), R_COLLAPSED);
    Rwidget_set_visibility(id("image.viewer"), R_COLLAPSED);
    Rimage_set_texture(id("image.viewer.picture"), R_INVALID_ID);
    if (Rtexture_is_valid(image_viewer_texture_)) Rtexture_destroy(image_viewer_texture_);
    image_viewer_texture_ = R_INVALID_ID;
    return true;
}

} // namespace stellar
