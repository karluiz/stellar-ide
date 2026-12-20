// Stellar insignia in the app (core: src/core/insignia.hpp). Settings › Insignia switches each one
// on for every workspace (fetching it once when this machine has no copy) or off in this workspace;
// the composer offers the ones on first in its / menu, an agent's task names them and where they are
// written, and an answer made with one wears its patch beside its speaker's name.
#include "app.hpp"


#include <algorithm>
#include <cctype>
#include <thread>

namespace stellar {
namespace {

std::string lowered(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

} // namespace

Rid App::insignia_patch(const std::string& id) { return icon_texture("insignia-" + id); }

void App::setup_insignia() {
    const auto rows = id("settings.insignia.rows");
    Rwidget_clear_children(rows);
    insignia_rows_.clear();
    for (const auto& insignia : insignia_catalog()) {
        InsigniaRow row;
        row.id = insignia.id;
        const auto line = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(line, 14);
        Rslot_set_padding(line, 0, 6, 0, 6);
        const auto patch = Rwidget_add_child(line, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(patch, 40.0f, 40.0f);
        Rwidget_set_accessible_hidden(patch, R_TRUE);
        Rslot_set_valign(patch, R_VALIGN_CENTER);
        Rimage_set_texture(patch, insignia_patch(insignia.id));
        const auto words = Rwidget_add_child(line, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(words, 3);
        Rslot_set_fill(words, 1.0f);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        const auto name = Rwidget_add_child(words, Rlabel_create(insignia.name.c_str()));
        static_cast<void>(name);   // (in the theme's text: the patch carries the colour, readable in every world)
        const auto about = Rwidget_add_child(words, Rlabel_create(insignia.description.c_str()));
        Rwidget_set_class(about, "muted");
        Rlabel_set_text_size(about, 12);
        Rlabel_set_wrap(about, R_TRUE);
        row.status = Rwidget_add_child(words, Rlabel_create(""));
        Rwidget_set_class(row.status, "muted");
        Rlabel_set_text_size(row.status, 11);
        Rlabel_set_wrap(row.status, R_TRUE);
        row.here = Rwidget_add_child(line, Rcheckbox_create("Here"));
        Rwidget_set_tooltip(row.here, "On in this workspace too; off keeps it out of this workspace only");
        Rwidget_set_accessible_name(row.here, (insignia.name + " in this workspace").c_str());
        Rslot_set_valign(row.here, R_VALIGN_CENTER);
        row.toggle = Rwidget_add_child(line, Rcheckbox_create(""));
        Rcheckbox_set_style(row.toggle, R_CHECKBOX_SWITCH);
        Rwidget_set_accessible_name(row.toggle, ("Use " + insignia.name).c_str());
        Rwidget_set_tooltip(row.toggle, ("Switch " + insignia.name + " on for every workspace").c_str());
        Rslot_set_valign(row.toggle, R_VALIGN_CENTER);
        insignia_rows_.push_back(row);
    }
    for (auto& row : insignia_rows_) {
        Rwidget_set_user_handle(row.toggle, &row);
        Rwidget_set_user_handle(row.here, &row);
        Rcheckbox_set_changed_callback(row.toggle, [](Rid box, int on, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto id = static_cast<InsigniaRow*>(Rwidget_get_user_handle(box))->id;
            app.encore_pending_.push_back([&app, id, on] { app.wear_insignia(id, on != 0); });
        }, this);
        Rcheckbox_set_changed_callback(row.here, [](Rid box, int on, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto id = static_cast<InsigniaRow*>(Rwidget_get_user_handle(box))->id;
            app.encore_pending_.push_back([&app, id, on] {
                auto off = insignia_off_in(app.workspace_.root());
                if (on) off.erase(id); else off.insert(id);
                try { set_insignia_off_in(app.workspace_.root(), off); } catch (const std::exception& error) { app.set_status(error.what()); }
                app.refresh_insignia();
            });
        }, this);
    }
    refresh_insignia();
}

void App::wear_insignia(const std::string& id, bool on) {
    const auto* insignia = find_insignia(id);
    if (!insignia) return;
    auto worn = insignia_on();
    if (on) worn.insert(id); else worn.erase(id);
    try {
        set_insignia_on(worn);
    } catch (const std::exception& error) {
        set_status(error.what());
        return;
    }
    if (on && insignia_source(*insignia).empty() && !insignia_fetching(id)) {
        // Not on this machine yet: fetched once, in the background.
        InsigniaFetch fetch;
        fetch.id = id;
        std::packaged_task<std::string()> task([copy = *insignia] { return fetch_insignia(copy); });
        fetch.result = task.get_future();
        std::thread(std::move(task)).detach();
        insignia_fetches_.push_back(std::move(fetch));
        set_status("Fetching " + insignia->name + " · " + insignia->size + " · from " + insignia->repository);
    } else {
        set_status(insignia->name + (on ? " is on in every workspace" : " is off"));
    }
    refresh_insignia();
}

bool App::insignia_fetching(const std::string& id) const {
    return std::any_of(insignia_fetches_.begin(), insignia_fetches_.end(), [&](const auto& fetch) { return fetch.id == id; });
}

// Once a frame while something is being fetched.
void App::pump_insignia() {
    for (auto it = insignia_fetches_.begin(); it != insignia_fetches_.end();) {
        if (it->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) { ++it; continue; }
        const auto why = it->result.get();
        const auto* insignia = find_insignia(it->id);
        const auto id = it->id;
        it = insignia_fetches_.erase(it);
        if (!insignia) continue;
        if (why.empty()) {
            set_status(insignia->name + " is on in every workspace · " + insignia->licence + ", by " + insignia->author);
        } else {
            auto worn = insignia_on();
            worn.erase(id);
            try { set_insignia_on(worn); } catch (const std::exception&) {}
            insignia_errors_[id] = why;
            set_status(insignia->name + " could not be fetched · " + why);
        }
        refresh_insignia();
    }
}

void App::refresh_insignia() {
    insignia_active_ = workspace_.root().empty() ? std::vector<InsigniaSkill>{} : active_insignia_skills(workspace_.root());
    insignia_by_skill_.clear();
    std::vector<ComposerIndex::InsigniaEntry> entries;
    for (const auto& skill : insignia_active_) {
        insignia_by_skill_[lowered(skill.name)] = skill.insignia;
        const auto* insignia = find_insignia(skill.insignia);
        entries.push_back({skill.name, (insignia ? insignia->name : std::string("Built-in skill")) + " · built-in skill", skill.file, skill.entry});
    }
    composer_index_.set_insignia(entries);
    const auto worn = insignia_on();
    const auto off = workspace_.root().empty() ? std::set<std::string>{} : insignia_off_in(workspace_.root());
    for (auto& row : insignia_rows_) {
        const auto* insignia = find_insignia(row.id);
        if (!insignia) continue;
        const bool on = worn.count(row.id) > 0;
        Rcheckbox_set_checked(row.toggle, on || insignia_fetching(row.id));
        Rcheckbox_set_checked(row.here, !off.count(row.id));
        Rwidget_set_visibility(row.here, on ? R_VISIBLE : R_COLLAPSED);
        const auto source = insignia_source(*insignia);
        std::string status;
        if (insignia_fetching(row.id)) status = "Fetching · " + insignia->size;
        else if (const auto error = insignia_errors_.find(row.id); error != insignia_errors_.end() && !on) status = "Could not be fetched: " + error->second;
        else if (source == "yours") status = "Uses the copy already on this machine · " + insignia->licence + ", by " + insignia->author;
        else if (source == "fetched") status = "Fetched from its repository · " + insignia->licence + ", by " + insignia->author;
        else status = "Fetched on first use · " + insignia->size + " · " + insignia->licence + ", by " + insignia->author;
        Rlabel_set_text(row.status, status.c_str());
    }
}

// The run names the insignia it is asked to wear; a skill's file read during it counts as wearing it.
void App::note_insignia_use(const std::string& text) {
    if (!run_insignia_.empty() || text.empty()) return;
    for (const auto& skill : insignia_active_) {
        if (text.find(skill.file.parent_path().string()) != std::string::npos) { run_insignia_ = skill.insignia; return; }
    }
}

// The answer the run ended on wears the patch of the insignia it was made with.
void App::wear_answer_insignia() {
    if (run_insignia_.empty()) return;
    for (auto it = thread_messages_.rbegin(); it != thread_messages_.rend(); ++it) {
        if (it->user) break;
        if (it->role == "ORCHESTRATOR") { it->insignia = run_insignia_; break; }
    }
    if (Rwidget_is_valid(run_answer_body_)) mark_answer_insignia(run_answer_body_, run_insignia_);
}

void App::mark_answer_insignia(Rid body, const std::string& id) {
    const auto* insignia = find_insignia(id);
    const auto box = Rwidget_is_valid(body) ? Rwidget_get_parent(body) : R_INVALID_ID;
    const auto heading = Rwidget_is_valid(box) ? Rwidget_get_child(box, 0) : R_INVALID_ID;
    if (!insignia || !Rwidget_is_valid(heading) || Rwidget_get_type(heading) != R_WIDGET_HBOX) return;
    for (int i = 0; i < Rwidget_get_child_count(heading); ++i) {
        if (Rwidget_get_user_handle(Rwidget_get_child(heading, i)) == reinterpret_cast<void*>(0x1A51)) return;   // already worn
    }
    // (a repeated speaker has no heading of its own: the patch shows it all the same)
    Rwidget_set_visibility(heading, R_VISIBLE);
    const auto dot = Rwidget_add_child(heading, Rlabel_create("·"));
    Rwidget_set_class(dot, "muted");
    Rslot_set_valign(dot, R_VALIGN_CENTER);
    Rwidget_set_user_handle(dot, reinterpret_cast<void*>(0x1A51));
    const auto patch = Rwidget_add_child(heading, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(patch, 16.0f, 16.0f);
    Rslot_set_valign(patch, R_VALIGN_CENTER);
    Rimage_set_texture(patch, insignia_patch(id));
    Rwidget_set_tooltip(patch, ("Made with the " + insignia->name + " insignia").c_str());
    const auto name = Rwidget_add_child(heading, Rlabel_create(insignia->name.c_str()));
    Rlabel_set_text_size(name, 12);
    Rslot_set_valign(name, R_VALIGN_CENTER);
}

} // namespace stellar
