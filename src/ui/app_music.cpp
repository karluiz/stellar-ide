// Nebula's music studio: the Music place of a game's workspace. A cue is a sound file under
// assets/audio/ (core/music); here the game's cues are listed by kind, the open one is drawn as its
// waveform with the bars of the lock's tempo over it, and the checks say what the game will meet:
// a recorded source, the format, clipping, the level, a loop's bars, tail and seam. Its composer is
// the Chat's own: what is sent goes to the studio as /score, with what is open here. Stellar makes
// no audio; it plays a cue in place (Space or Play), and Open hands the file to the person's own player.
#include "app.hpp"
#include "controls.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <string>

namespace stellar {
namespace fs = std::filesystem;
namespace {

constexpr int kMusicView = 9;   // in center.tabs, after Sprites

void show(Rid widget, bool on) {
    if ((Rwidget_get_visibility(widget) == R_VISIBLE) != on) Rwidget_set_visibility(widget, on ? R_VISIBLE : R_COLLAPSED);
}

void set_text(Rid label, const std::string& text) {
    const char* shown = Rlabel_get_text(label);
    if (!shown || text != shown) Rlabel_set_text(label, text.c_str());
}

Rid text(Rid parent, const std::string& words, const char* style, float size, bool wrap = false) {
    const auto item = Rwidget_add_child(parent, Rlabel_create(words.c_str()));
    if (style) Rwidget_set_class(item, style);
    Rlabel_set_text_size(item, size);
    if (wrap) Rlabel_set_wrap(item, R_TRUE);
    Rwidget_set_hit_testable(item, R_FALSE);
    Rslot_set_valign(item, R_VALIGN_CENTER);
    return item;
}

void clear(Rid box) { while (Rwidget_get_child_count(box) > 0) Rwidget_destroy(Rwidget_get_child(box, 0)); }

std::string stamp(const fs::path& file) {
    std::error_code error;
    const auto time = fs::last_write_time(file, error);
    return error ? std::string("-") : std::to_string(time.time_since_epoch().count());
}

std::string measured_words(const Cue& cue) {
    if (!cue.measured) return cue.file.extension().string().substr(cue.file.extension().empty() ? 0 : 1) + " · " + std::to_string((cue.bytes + 1023) / 1024) + " KB · not measured";
    return cue_length_words(cue.seconds) + " · " + (cue.rate % 1000 == 0 ? std::to_string(cue.rate / 1000) : std::to_string(cue.rate / 1000) + "." + std::to_string(cue.rate % 1000 / 100)) + " kHz " +
           (cue.channels == 1 ? "mono" : cue.channels == 2 ? "stereo" : std::to_string(cue.channels) + " ch");
}

// Where a file that is added goes, by what its name says.
const char* folder_of(CueKind kind) {
    switch (kind) {
        case CueKind::Loop: return "music";
        case CueKind::Stinger: return "stingers";
        case CueKind::Ambience: return "ambience";
        default: return "sfx";
    }
}

} // namespace

bool App::music_shown() const { return active_view(id("center.tabs")) == kMusicView; }

App::CueRow* App::open_cue() {
    for (auto& row : cues_) if (row.cue.place == cues_open_) return &row;
    return nullptr;
}

void App::setup_music() {
    Rwidget_set_color_role(id("music.rail"), R_COLOR_PANEL, R_COLOR_CONTROL, 0.18f);
    Rwidget_set_color_role(id("music.side"), R_COLOR_PANEL, R_COLOR_CONTROL, 0.18f);
    Rcustom_set_paint_callback(id("music.wave"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_cue_wave(widget, painter, width, height);
    }, this);
}

void App::show_music() {
    if (!project_store_.game) return;
    set_active_view(id("center.tabs"), kMusicView);
    refresh_navigation();
    cues_checked_ = {};
    cues_signature_.clear();   // (the code may play other sounds since the place was last open)
    refresh_music();
}

void App::load_cues() {
    const auto root = workspace_.root();
    cues_lock_ = read_audio_lock(root);
    cues_.clear();
    std::vector<Cue> all;
    for (const auto& file : cue_files(root)) all.push_back(read_cue(root, file));
    cues_asked_ = cues_asked(root, all);
    // The sound map (the moments of the game and what each plays) and the mix its levels give.
    sound_map_ = read_sound_map(root);
    {
        std::map<std::string, double> levels;
        for (const auto& cue : all) if (cue.measured) levels[cue.place] = cue.level;
        cues_mix_ = sound_mix(sound_map_, levels, cues_lock_.level);
    }
    const auto credits = read_credits(root);
    for (auto& cue : all) {
        CueRow row;
        row.checks = check_cue(cue, cues_lock_, credits, cues_asked_);
        row.cue = std::move(cue);
        cues_.push_back(std::move(row));
    }
    // By kind, then by name: loops, stingers, ambience, effects.
    std::stable_sort(cues_.begin(), cues_.end(), [](const CueRow& a, const CueRow& b) { return static_cast<int>(a.cue.kind) < static_cast<int>(b.cue.kind); });
    if (!open_cue()) cues_open_ = cues_.empty() ? std::string() : cues_.front().cue.place;
    cues_painted_.clear();
}

// Only while the studio is on screen: a cue is measured to the sample, and that is not free.
void App::refresh_music() {
    if (!project_store_.game || !music_shown()) return;
    const auto now = std::chrono::steady_clock::now();
    if (now - cues_checked_ >= std::chrono::milliseconds(1000)) {
        cues_checked_ = now;
        const auto root = workspace_.root();
        std::string signature = root.string() + "|" + stamp(audio_lock_file(root)) + "|" + stamp(root / "assets" / "CREDITS.md") + "|" + stamp(root / "CREDITS.md");
        for (const auto& file : cue_files(root)) signature += "|" + file.string() + stamp(file);
        if (signature != cues_signature_) {
            cues_signature_ = signature;
            load_cues();
        }
    }
    // What plays: the button says Stop, the line moves over the picture; when it ends the button says Play again.
    if (!cue_playing_.empty()) {
        if (!cue_player_.playing() || cue_playing_ != cues_open_) cue_player_.stop(), cue_playing_.clear();
        Rwidget_invalidate(id("music.wave"));
    }
    Rbutton_set_text(id("music.play"), cue_playing_.empty() ? "Play" : "Stop");
    Rbutton_set_icon(id("music.play"), icon_texture(cue_playing_.empty() ? "play" : "stop"), 0.0f);
    fill_music();
    const bool busy = lead_process_ && lead_process_->running();
    const char* typed = Rtext_editor_get_text(id("score.prompt"));
    const bool written = typed && std::string_view(typed).find_first_not_of(" \t\r\n") != std::string_view::npos;
    paint_send("score", written ? (busy ? 2 : 1) : (busy ? 3 : 0), busy ? "Queue for the sound designer (Enter)" : "Send to the sound designer (Enter)", "Stop the run");
}

void App::fill_music() {
    const auto* open = open_cue();
    std::string key = cues_open_ + "|" + std::to_string(theme_index_) + "|" + cues_lock_.key + std::to_string(cues_lock_.tempo) + std::to_string(cues_lock_.level) + std::to_string(cues_lock_.instruments.size()) + "|" + (lead_process_ && lead_process_->running() ? "r" : "") + place_written_ + "|" + std::to_string(recent_actions_.size()) + (place_landed_recently() ? "l" : "");
    for (const auto& row : cues_) key += "|" + row.cue.place + std::to_string(cue_checks_failing(row.checks));
    if (open) for (const auto& check : open->checks) key += "|" + check.words;
    for (const auto& file : cues_asked_.missing) key += "|" + file;
    for (const auto& moment : sound_map_.moments) key += "|" + moment.moment + moment.cue + moment.key;
    if (key == cues_painted_) return;
    cues_painted_ = key;

    show(id("music.empty"), cues_.empty());
    show(id("music.wave"), !cues_.empty());
    set_text(id("music.count"), cues_.empty() ? std::string() : std::to_string(cues_.size()));
    Rwidget_set_enabled(id("music.outside"), open ? R_TRUE : R_FALSE);
    Rwidget_set_enabled(id("music.delete"), open ? R_TRUE : R_FALSE);
    // with nothing open there is nothing to open or delete; the empty page offers Add files itself
    for (const char* name : {"music.outside", "music.delete", "music.play"}) show(id(name), open != nullptr);
    show(id("music.add"), !cues_.empty());
    // No cue: no rail (a heading with nothing under it) and no Audio lock panel (the middle offers to set one).
    show(id("music.rail"), !cues_.empty());
    show(id("music.rail.line"), !cues_.empty());
    show(Rwidget_get_parent(id("music.lock.lines")), !cues_.empty());
    show(id("music.empty.lock"), !cues_lock_.known);
    show(id("music.lock"), !cues_.empty() || cues_lock_.known);   // (else the middle's Set the audio lock is the one)
    show(Rwidget_get_parent(id("music.checks")), open != nullptr);   // (no cue, no checks to show)

    // The cues, under the word for their kind.
    fill_crew_work(id("music.crew"), "score");   // (what the crew is doing here, beside the cue)
    show(id("music.side"), !cues_.empty() || !cues_asked_.missing.empty() || !sound_map_.moments.empty() || Rwidget_get_visibility(id("music.crew")) == R_VISIBLE);
    show(id("music.side.line"), Rwidget_get_visibility(id("music.side")) == R_VISIBLE);
    const auto list = id("music.list");
    clear(list);
    int kind = -1;
    for (size_t i = 0; i < cues_.size(); ++i) {
        const auto& row = cues_[i];
        if (static_cast<int>(row.cue.kind) != kind) {
            kind = static_cast<int>(row.cue.kind);
            static const char* const words[] = {"Loops", "Stingers", "Ambience", "Effects"};
            const auto title = text(list, words[std::clamp(kind, 0, 3)], "section", 11);
            Rslot_set_padding(title, 8, i == 0 ? 2 : 10, 8, 2);
        }
        const int failing = cue_checks_failing(row.checks);
        const auto button = Rwidget_add_child(list, controls::row_button(36.0f, 8.0f, row.cue.place == cues_open_));
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(i + 1));
        Rwidget_set_tooltip(button, row.cue.place.c_str());
        const auto line = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(line, 8);
        Rwidget_set_hit_testable(line, R_FALSE);
        const auto name = text(line, row.cue.title, nullptr, 13);
        Rslot_set_fill(name, 1.0f);
        Rlabel_set_ellipsis(name, R_TRUE);
        if (lead_process_ && lead_process_->running() && !place_run_.empty() && row.cue.place.ends_with(place_written_) && !place_written_.empty()) {
            const auto composing = text(line, "composing", nullptr, 11);
            Rwidget_set_color_role(composing, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
        }
        const auto count = text(line, failing ? std::to_string(failing) : row.cue.measured ? cue_length_words(row.cue.seconds) : std::string(), failing ? nullptr : "muted", failing ? 12 : 11);
        if (failing) Rwidget_set_color_role(count, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (at == 0 || at > app.cues_.size()) return;
            app.cues_open_ = app.cues_[at - 1].cue.place;
            app.cues_painted_.clear();
        }, this);
    }

    if (!open) {
        // with nothing open the header names the page and says what it is for; "No cues yet" is said once, in the middle
        set_text(id("music.title"), "Sound");
        set_text(id("music.meta"), "");
        set_text(id("music.line"), "The game's sounds and the rules they follow");
    } else {
        const auto& cue = open->cue;
        set_text(id("music.title"), cue.title);
        set_text(id("music.meta"), std::string(cue_kind_word(cue.kind)) + " · " + measured_words(cue));
        const int failing = cue_checks_failing(open->checks);
        set_text(id("music.line"), (failing ? std::to_string(failing) + (failing == 1 ? " check fails · " : " checks fail · ") : std::string()) + cue.place);
    }

    // The audio lock, in its own words.
    const auto lock = id("music.lock.lines");
    clear(lock);
    if (!cues_lock_.known) text(lock, "None yet. It says the key, the tempo, the instruments and the level every cue is held to: ask for it below, or write audio-lock.json.", "muted", 12, true);
    else {
        const auto line = [&](const char* name, const std::string& value) {
            if (value.empty()) return;
            const auto row = Rwidget_add_child(lock, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 8);
            Rslot_set_halign(row, R_HALIGN_FILL);
            const auto label = text(row, name, "muted", 12);
            Rwidget_set_size(label, 84.0f, -1.0f);
            Rslot_set_valign(label, R_VALIGN_TOP);
            Rslot_set_fill(text(row, value, nullptr, 12, true), 1.0f);
        };
        line("Key", cues_lock_.key);
        if (cues_lock_.tempo > 0) line("Tempo", std::to_string(static_cast<int>(std::lround(cues_lock_.tempo))) + " bpm");
        if (cues_lock_.level < 0) line("Level", std::to_string(static_cast<int>(std::lround(cues_lock_.level))) + " dB");
        std::string instruments;
        for (const auto& one : cues_lock_.instruments) instruments += (instruments.empty() ? "" : ", ") + one;
        line("Instruments", instruments);
    }

    // The open cue's checks: what fails first. A failing one writes its fix into the prompt.
    const auto checks = id("music.checks");
    clear(checks);
    const int failing = open ? cue_checks_failing(open->checks) : 0;
    set_text(id("music.checks.count"), !open ? std::string() : failing ? std::to_string(failing) + " failing" : "all pass");
    if (open) for (int pass = 0; pass < 2; ++pass) for (size_t i = 0; i < open->checks.size(); ++i) {
        const auto& check = open->checks[i];
        if (check.passes != (pass == 1)) continue;
        const auto button = Rwidget_add_child(checks, controls::row_button(-1.0f, 8.0f));
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(i + 1));
        Rwidget_set_tooltip(button, check.passes ? "It passes" : "Write its fix in the prompt");
        const auto line = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(line, 10);
        Rwidget_set_hit_testable(line, R_FALSE);
        Rslot_set_padding(line, 0, 7, 0, 7);
        const auto dot = Rwidget_add_child(line, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(dot, 8, 8);
        Rwidget_set_metric(dot, R_METRIC_CORNER_RADIUS, 4.0f);
        Rwidget_set_color_role(dot, R_COLOR_PANEL, check.passes ? R_COLOR_SUCCESS : R_COLOR_WARNING, 1.0f);
        Rwidget_set_hit_testable(dot, R_FALSE);
        Rslot_set_valign(dot, R_VALIGN_TOP);
        Rslot_set_padding(dot, 0, 5, 0, 0);
        const auto column = Rwidget_add_child(line, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(column, 1);
        Rslot_set_fill(column, 1.0f);
        text(column, check.title, nullptr, 13);
        text(column, check.words, "muted", 12, true);
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto* row = app.open_cue();
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (!row || at == 0 || at > row->checks.size() || row->checks[at - 1].passes) return;
            const auto& id = row->checks[at - 1].id;
            const std::string ask = id == "source" ? "record this cue's source, licence and prompt in assets/CREDITS.md (ask me what you do not know)"
                                  : id == "bars" || id == "tail" || id == "seam" ? "/score loop"
                                  : id == "level" || id == "clipping" || id == "format" ? "/score master" : "/score fix the " + id;
            const auto prompt = app.id("score.prompt");
            Rtext_editor_set_text(prompt, ask.c_str());
            Rwidget_focus(prompt);
        }, this);
    }

    // The sound map: the game's moments on the left, what each plays on the right. A moment with a cue
    // opens it; a silent one writes its request in the prompt.
    const auto map = id("music.map");
    clear(map);
    show(id("music.map.box"), !sound_map_.moments.empty());
    show(id("music.map.fill"), sound_map_.silent > 0);
    set_text(id("music.map.count"), sound_map_.moments.empty() ? std::string() : sound_map_.silent ? std::to_string(sound_map_.silent) + " silent" : "every moment sounds");
    for (size_t i = 0; i < sound_map_.moments.size() && i < 40; ++i) {
        const auto& moment = sound_map_.moments[i];
        const auto button = Rwidget_add_child(map, controls::row_button(30.0f, 6.0f));
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(i + 1));
        const bool silent = moment.silent(), gone = !silent && !moment.cue.empty() && !moment.exists;
        const std::string plays = silent ? "silent" : moment.cue.empty() ? moment.key : fs::path(moment.cue).filename().string();
        Rwidget_set_tooltip(button, (silent ? "Nothing sounds at this moment" + (moment.where.empty() ? std::string() : " (" + moment.where + ")") + ": press to ask for a cue"
                                     : gone ? "The code plays " + moment.cue + " and the file is not there" : moment.cue.empty() ? "Played by its name in the code" + (moment.where.empty() ? std::string() : " (" + moment.where + ")") : "Open " + moment.cue).c_str());
        Rwidget_set_accessible_name(button, (moment.moment + ": " + plays).c_str());
        const auto line = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(line, 8);
        Rwidget_set_hit_testable(line, R_FALSE);
        const auto name = text(line, moment.moment, nullptr, 13);
        Rwidget_set_size(name, 92.0f, -1.0f);
        Rlabel_set_ellipsis(name, R_TRUE);
        const auto what = text(line, plays, silent || gone ? nullptr : "muted", 12);
        Rslot_set_fill(what, 1.0f);
        Rlabel_set_ellipsis(what, R_TRUE);
        if (silent || gone) Rwidget_set_color_role(what, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        if (gone) Rwidget_set_color_role(text(line, "missing", nullptr, 11), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (at == 0 || at > app.sound_map_.moments.size()) return;
            const auto& moment = app.sound_map_.moments[at - 1];
            for (const auto& row : app.cues_) if (!moment.cue.empty() && row.cue.place == moment.cue) { app.cues_open_ = moment.cue; app.cues_painted_.clear(); return; }
            const auto prompt = app.id("score.prompt");
            Rtext_editor_set_text(prompt, ("/score sfx for the moment \"" + moment.moment + "\"" + (moment.where.empty() ? std::string() : " (" + moment.where + ")") + ", inside the audio lock, and play it there").c_str());
            Rwidget_focus(prompt);
        }, this);
    }

    // The mix: what plays together, each at the level it is heard at; what the music buries is said.
    const auto mix = id("music.mix");
    clear(mix);
    int mixed = 0;
    for (const auto& group : cues_mix_) {
        if (group.lines.size() < 2) continue;
        ++mixed;
        Rslot_set_padding(text(mix, group.title + (group.flagged ? " · " + std::to_string(group.flagged) + " to look at" : ""), "section", 11), 0, 4, 0, 2);
        for (const auto& one : group.lines) {
            const auto row = Rwidget_add_child(mix, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 8);
            Rslot_set_halign(row, R_HALIGN_FILL);
            const auto name = text(row, one.moment, one.bed ? nullptr : "muted", 12);
            Rwidget_set_size(name, 92.0f, -1.0f);
            Rlabel_set_ellipsis(name, R_TRUE);
            // (a bar for the level: -40 dB empty, 0 dB full)
            const auto track = Rwidget_add_child(row, Rwidget_create(R_WIDGET_PROGRESSBAR));
            Rprogress_bar_set_value(track, one.measured ? static_cast<float>(std::clamp((one.level_db + 40.0) / 40.0, 0.0, 1.0)) : 0.0f);
            Rwidget_set_size(track, -1.0f, 5.0f);
            Rslot_set_fill(track, 1.0f);
            Rslot_set_valign(track, R_VALIGN_CENTER);
            Rwidget_set_accessible_hidden(track, R_TRUE);
            const auto level = text(row, one.measured ? std::to_string(static_cast<int>(std::lround(one.level_db))) + " dB" : "not measured", one.buried || one.hot ? nullptr : "muted", 11);
            if (one.buried || one.hot) Rwidget_set_color_role(level, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
            if (!one.words.empty()) {
                const auto why = text(mix, one.words, nullptr, 12, true);
                Rwidget_set_color_role(why, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
            }
        }
    }
    show(id("music.mix.box"), mixed > 0);

    // What the code plays that is not there.
    const auto missing = id("music.missing");
    clear(missing);
    show(id("music.missing.box"), !cues_asked_.missing.empty());
    for (const auto& file : cues_asked_.missing) text(missing, file, "muted", 12);
    Rwidget_invalidate(id("music.wave"));
}

// The open cue: its waveform, the bars of the lock's tempo over a loop, and what is silent at its ends.
void App::paint_cue_wave(Rid widget, RPainter* painter, float width, float height) {
    const auto* row = open_cue();
    if (!row) return;
    const auto& cue = row->cue;
    float ink[4], accent[4], warning[4], edge[4];
    Rwidget_get_color(widget, R_COLOR_TEXT, &ink[0], &ink[1], &ink[2], &ink[3]);
    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    Rwidget_get_color(widget, R_COLOR_WARNING, &warning[0], &warning[1], &warning[2], &warning[3]);
    Rwidget_get_color(widget, R_COLOR_BORDER, &edge[0], &edge[1], &edge[2], &edge[3]);
    const float left = 28, right = width - 28, top = 28, bottom = height - 44;
    if (right - left < 80 || bottom - top < 60) return;
    const float w = right - left, h = bottom - top, middle = top + h * 0.5f;
    Rdraw_rect(painter, left, top, w, h, 12, ink[0], ink[1], ink[2], 0.035f);
    Rdraw_rect_outline(painter, left, top, w, h, 12, 1, edge[0], edge[1], edge[2], edge[3] * 0.7f);
    if (!cue.measured || cue.peaks.empty() || cue.seconds <= 0) {
        const std::string words = cue.problem.empty() ? "Stellar measures WAV files. Keep a WAV master beside this one to see and check it." : cue.problem;
        Rdraw_text(painter, R_INVALID_ID, 13, left + 18, middle - 8, words.c_str(), ink[0], ink[1], ink[2], 0.6f);
        return;
    }
    // Bars at the lock's tempo, for a loop: every bar a line, the count under it.
    const bool barred = cue.kind == CueKind::Loop && cues_lock_.tempo > 0;
    if (barred) {
        const double bar = 240.0 / cues_lock_.tempo;
        const int bars = static_cast<int>(std::ceil(cue.seconds / bar - 0.001));
        const int step = std::max(1, static_cast<int>(std::ceil(bars * 46.0 / w)));
        for (int i = 0; i <= bars; i += step) {
            const float x = left + static_cast<float>(i * bar / cue.seconds) * w;
            if (x > right + 0.5f) break;
            if (i > 0 && x < right - 1) Rdraw_rect(painter, x, top + 1, 1, h - 2, 0, ink[0], ink[1], ink[2], 0.09f);
            if (x < right - 14) Rdraw_text(painter, R_INVALID_ID, 10, x + 4, bottom + 6, std::to_string(i + 1).c_str(), ink[0], ink[1], ink[2], 0.5f);
        }
    } else {
        Rdraw_text(painter, R_INVALID_ID, 10, left + 4, bottom + 6, "0", ink[0], ink[1], ink[2], 0.5f);
        const auto end = cue_length_words(cue.seconds);
        Rdraw_text(painter, R_INVALID_ID, 10, right - 8.0f * static_cast<float>(end.size()), bottom + 6, end.c_str(), ink[0], ink[1], ink[2], 0.5f);
    }
    // Silence at the ends of a loop: where it will gap.
    if (cue.kind == CueKind::Loop || cue.kind == CueKind::Ambience) {
        if (cue.tail_ms > 40) { const float gap = static_cast<float>(cue.tail_ms / 1000.0 / cue.seconds) * w; Rdraw_rect(painter, right - gap, top + 1, gap - 1, h - 2, 0, warning[0], warning[1], warning[2], 0.16f); }
        if (cue.lead_ms > 40) { const float gap = static_cast<float>(cue.lead_ms / 1000.0 / cue.seconds) * w; Rdraw_rect(painter, left + 1, top + 1, gap - 1, h - 2, 0, warning[0], warning[1], warning[2], 0.16f); }
    }
    Rdraw_rect(painter, left + 1, middle, w - 2, 1, 0, ink[0], ink[1], ink[2], 0.12f);
    // Where the cue is while it plays, and which time round a loop is.
    if (cue_playing_ == cue.place && cue_player_.playing()) {
        const float at = left + 8 + static_cast<float>(cue_player_.progress()) * (w - 16);
        Rdraw_rect(painter, at, top + 6, 2, h - 12, 1, accent[0], accent[1], accent[2], 1.0f);
        if (cue.kind == CueKind::Loop || cue.kind == CueKind::Ambience)
            Rdraw_text(painter, R_INVALID_ID, 11, left + 14, top + 10, cue_player_.pass() >= 1 ? "Second time round: the seam was at the start" : "First time round", accent[0], accent[1], accent[2], 0.95f);
    }
    // The wave: one thin bar a slice of the file, as many as fit.
    const int columns = std::max(1, std::min(static_cast<int>(cue.peaks.size()), static_cast<int>((w - 16) / 3.0f)));
    const float pitch = (w - 16) / columns, half = h * 0.5f - 12;
    const bool clips = cue.clipped > 2;
    for (int i = 0; i < columns; ++i) {
        const size_t from = static_cast<size_t>(i) * cue.peaks.size() / static_cast<size_t>(columns);
        const size_t to = std::max(from + 1, static_cast<size_t>(i + 1) * cue.peaks.size() / static_cast<size_t>(columns));
        float low = 0, high = 0;
        for (size_t k = from; k < to && k < cue.peaks.size(); ++k) low = std::min(low, cue.peaks[k].first), high = std::max(high, cue.peaks[k].second);
        low = std::max(low, -1.0f), high = std::min(high, 1.0f);
        const float y0 = middle - high * half, y1 = middle - low * half;
        const bool hot = clips && (high >= 0.999f || low <= -0.999f);
        const float* colour = hot ? warning : accent;
        Rdraw_rect(painter, left + 8 + i * pitch, y0, std::max(1.0f, pitch - 1.0f), std::max(1.5f, y1 - y0), 0.75f, colour[0], colour[1], colour[2], 0.9f);
    }
}

// Space, or Play: the open cue is heard here. A loop plays twice, so the seam between its end and
// its start is heard and not only measured; a stinger plays over the first loop the game has, as it
// will in the game; anything else plays once. Pressed again, it stops.
void App::play_cue() {
    if (!cue_playing_.empty()) {
        cue_player_.stop();
        cue_playing_.clear();
        return set_status("Stopped");
    }
    const auto* row = open_cue();
    if (!row) return;
    const auto& cue = row->cue;
    const bool loop = cue.kind == CueKind::Loop || cue.kind == CueKind::Ambience;
    if (!cue_player_.play(cue.file, loop ? 2 : 1)) return set_status(cue_player_.problem());
    cue_playing_ = cue.place;
    std::string under;
    if (cue.kind == CueKind::Stinger)
        for (const auto& other : cues_)
            if (other.cue.kind == CueKind::Loop && cue_player_.over(other.cue.file, 1, 0.7f)) { under = other.cue.title; break; }
    if (!under.empty()) cue_player_.end_with_first();
    set_status(loop ? "Playing " + cue.title + " twice: listen for the seam where it comes round" : under.empty() ? "Playing " + cue.title : "Playing " + cue.title + " over " + under + ", as the game will");
}

// The first mix heard as the game plays it: the bed once, and each effect over it at its level, one
// after another a beat apart would need a clock; together is enough to hear what is buried.
void App::play_mix() {
    if (!cue_playing_.empty()) { cue_player_.stop(); cue_playing_.clear(); return; }
    const auto root = workspace_.root();
    for (const auto& group : cues_mix_) {
        if (group.lines.size() < 2) continue;
        bool first = true;
        for (const auto& line : group.lines) {
            if (line.cue.empty()) continue;
            double gain_db = 0;
            for (const auto& moment : sound_map_.moments) if (moment.cue == line.cue && moment.has_level) gain_db = moment.level_db;
            const float gain = static_cast<float>(std::pow(10.0, gain_db / 20.0));
            const bool played = first ? cue_player_.play(root / line.cue, 1, gain) : cue_player_.over(root / line.cue, 1, gain);
            if (played && first) first = false, cue_playing_ = cues_open_;
        }
        if (first) return set_status(cue_player_.problem().empty() ? "Nothing of this mix could be played" : cue_player_.problem());
        return set_status("Playing " + group.title + " together, each at its level");
    }
}

// What /score is told about the studio: the cue open, what was measured, what fails, what is missing.
ScoreContext App::score_context() {
    ScoreContext context;
    std::error_code error;
    const auto root = workspace_.root();
    for (const char* place : {".stellar/skills/score/SKILL.md", ".agents/skills/score/SKILL.md", ".claude/skills/score/SKILL.md"})
        if (context.skill_file.empty() && fs::is_regular_file(root / place, error)) context.skill_file = place;
    context.lock = read_audio_lock(root).known;
    if (!music_shown()) return context;   // (from the chat, /score speaks of the game's sound)
    for (const auto& file : cues_asked_.missing) context.missing += "- " + file + "\n";
    const auto* row = open_cue();
    if (!row) return context;
    context.cue = row->cue.place;
    context.measured = measured_words(row->cue);
    for (const auto& check : row->checks) if (!check.passes) context.failing += "- " + check.title + ": " + check.words + "\n";
    return context;
}

void App::score_send() {
    const char* typed = Rtext_editor_get_text(id("score.prompt"));
    std::string said = typed ? typed : "";
    const auto first = said.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return;
    said = said.substr(first);
    Rtext_editor_set_text(id("score.prompt"), "");
    if (said.front() != '/') said = "/score " + said;
    Rtext_editor_set_text(id("composer"), said.c_str());
    composer_changed();
    start_run();   // (reads score_context() while the studio is still the place on screen)
    place_run_ = "score";
    show_music();
    set_status("Sent to the sound designer · new cues show here as they are written, the conversation in Chat");
}

// The open cue, after a confirmation: its sound file goes to the Trash, from where it can be put
// back. Its line in the credits stays: where a sound came from is worth keeping.
void App::delete_cue() {
    const auto* row = open_cue();
    if (!row) return;
    const auto file = row->cue.file;
    const auto place = row->cue.place, title = row->cue.title.empty() ? row->cue.name : row->cue.title;
    if (!confirm("Delete " + title + "?", place + " goes to the Trash, where you can put it back. The game stops finding it; its line in the credits stays.", "Delete cue", true)) return;
    try {
        trash_file(file);
    } catch (const std::exception& problem) {
        set_status(std::string("The cue could not be moved to the Trash: ") + problem.what());
        return;
    }
    set_status(title + " is in the Trash · " + place);
    cues_open_.clear();
    cues_signature_.clear();
    cues_checked_ = {};
}

bool App::music_action(const std::string& name) {
    const auto root = workspace_.root();
    if (name == "nav.music") show_music();
    else if (name == "music.play") play_cue();
    else if (name == "music.mix.play") play_mix();
    else if (name == "music.map.fill") {
        const auto ask = silent_moments_prompt(sound_map_);
        if (ask.empty()) return true;
        Rtext_editor_set_text(id("score.prompt"), ("/score " + ask).c_str());
        Rwidget_focus(id("score.prompt"));
    }
    else if (name == "music.send") submit_place(8);
    else if (name == "music.delete") encore_pending_.push_back([this] { delete_cue(); });   // (not inside the click)
    else if (name == "music.outside") {
        if (const auto* row = open_cue()) Ropen_url(("file://" + row->cue.file.string()).c_str());
    } else if (name == "music.lock") {
        std::error_code error;
        if (fs::is_regular_file(audio_lock_file(root), error)) open_code_file(audio_lock_file(root), 0);
        else {
            Rtext_editor_set_text(id("score.prompt"), "Write the audio lock (audio-lock.json: key, tempo, instruments, level) from the Studio Bible's feeling, and say it in the Bible");
            Rwidget_focus(id("score.prompt"));
        }
    } else if (name == "music.credits") {
        const auto file = root / "assets" / "CREDITS.md";
        std::error_code error;
        try {
            if (!fs::is_regular_file(file, error)) {
                fs::create_directories(file.parent_path());
                write_file(file, "# Credits\n\nEvery picture and sound that came from outside, or from a tool: the file, where it came from (and on which plan), its licence, and the prompt that made it.\n\n");
            }
            open_code_file(file, 0);
        } catch (const std::exception& problem) {
            set_status(std::string("The credits could not be written: ") + problem.what());
        }
    } else if (name == "music.skill") {
        const auto file = root / ".stellar" / "skills" / "score" / "SKILL.md";
        std::error_code error;
        try {
            if (!fs::is_regular_file(file, error)) {
                fs::create_directories(file.parent_path());
                write_file(file, score_skill_text());
                set_status("The score skill is this game's now: .stellar/skills/score/SKILL.md · write the studio's rules under Our style");
            }
            open_code_file(file, 0);
        } catch (const std::exception& problem) {
            set_status(std::string("The skill could not be written: ") + problem.what());
        }
    } else if (name == "music.add") {
        RFileDialogDesc desc{};
        desc.parent = window_;
        desc.title = "Sound files to add to the game";
        desc.flags = R_FILE_DIALOG_MULTIPLE;
        if (!Rfile_dialog_open(&desc)) return true;
        int added = 0;
        std::string last, refused;
        for (int i = 0; i < Rfile_dialog_get_result_count() && i < 40; ++i) {
            const fs::path file = Rfile_dialog_get_result(i);
            std::error_code error;
            auto extension = file.extension().string();
            for (auto& c : extension) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (extension != ".wav" && extension != ".ogg" && extension != ".mp3" && extension != ".flac" && extension != ".m4a" && extension != ".opus") { refused = file.filename().string(); continue; }
            // By its name: a loop, a stinger, ambience; anything else is an effect. Never over a file that is there.
            const auto folder = root / "assets" / "audio" / folder_of(cue_kind(file.filename()));
            const auto target = folder / file.filename();
            fs::create_directories(folder, error);
            if (fs::exists(target, error)) { refused = file.filename().string() + " is already there"; continue; }
            fs::copy_file(file, target, error);
            if (error) { refused = file.filename().string(); continue; }
            ++added;
            last = fs::relative(target, root, error).generic_string();
        }
        if (added) cues_open_ = last, cues_signature_.clear(), cues_checked_ = {};
        set_status(added ? std::to_string(added) + (added == 1 ? " cue added · " : " cues added · ") + "record where " + (added == 1 ? "it" : "they") + " came from in Credits" + (refused.empty() ? "" : " · not added: " + refused)
                         : refused.empty() ? "Nothing added" : "Not added: " + refused);
    } else return false;
    return true;
}

} // namespace stellar
