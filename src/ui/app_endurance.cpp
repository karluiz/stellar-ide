#include "app.hpp"
#include "controls.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <regex>
#include <sstream>

namespace stellar {
namespace {

std::string join_labels(const std::vector<std::string>& values, const std::string& separator = ", ") {
    std::string result;
    for (const auto& value : values) {
        if (!result.empty()) result += separator;
        result += value;
    }
    return result;
}

std::string short_text(const std::string& value, size_t length = 110) {
    return value.size() <= length ? value : value.substr(0, length - 1) + "…";
}

std::string time_label(std::int64_t timestamp, const std::string& timezone = "local") {
    if (timestamp == 0) return "Manual trigger only";
    const std::time_t raw = static_cast<std::time_t>(timestamp);
    std::tm time{};
    if (timezone == "UTC") gmtime_r(&raw, &time); else localtime_r(&raw, &time);
    char buffer[96];
    std::strftime(buffer, sizeof(buffer), "%a %d %b · %H:%M", &time);
    return std::string(buffer) + (timezone == "UTC" ? " UTC" : "");
}

std::string unique_step_id(const EnduranceWorkflow& workflow, const std::string& base) {
    int suffix = 1;
    std::string id;
    do { id = base + "-" + std::to_string(suffix++); } while (std::any_of(workflow.steps.begin(), workflow.steps.end(), [&](const auto& step) { return step.id == id; }));
    return id;
}

std::string pin_step(const std::map<std::string, int>& pins, int pin) {
    for (const auto& [id, candidate] : pins) if (candidate == pin) return id;
    return {};
}

} // namespace

EnduranceWorkflow* App::current_endurance_workflow() {
    return endurance_workflow_index_ >= 0 && endurance_workflow_index_ < static_cast<int>(endurance_workflows_.size())
        ? &endurance_workflows_[endurance_workflow_index_] : nullptr;
}

EnduranceStep* App::current_endurance_step() {
    auto* workflow = current_endurance_workflow();
    return workflow && endurance_step_index_ >= 0 && endurance_step_index_ < static_cast<int>(workflow->steps.size())
        ? &workflow->steps[endurance_step_index_] : nullptr;
}

const EnduranceRun* App::selected_endurance_run() const {
    if (endurance_run_index_ >= 0 && endurance_run_index_ < static_cast<int>(endurance_run_rows_.size())) {
        return endurance_.find_run(endurance_run_rows_[endurance_run_index_]);
    }
    return endurance_.active_run();
}

void App::open_endurance() {
    dismiss_splash();
    set_sidebar_visibility(false, false);
    set_active_view(id("center.tabs"), 2);
    set_active_view(id("endurance.views"), 0);
    rebuild_endurance_graph();
    endurance_graph_sync_pending_ = true;
    Rwidget_focus(id("endurance.graph"));
}

void App::start_endurance_with_task(const std::string& task) {
    open_endurance();
    Rtext_editor_set_text(id("endurance.input"), task.c_str());
    start_endurance_run();
}

void App::reload_endurance_workflows() {
    endurance_workflows_ = endurance_store_.load_workflows();
    if (endurance_workflows_.empty()) endurance_workflows_.push_back(endurance_store_.create_workflow(harness_key(harness_)));
    refresh_endurance_workflows(0);
    refresh_endurance_runs();
}

void App::load_endurance() {
    endurance_.refresh_preferences({profile_store_.data.kimi_model, profile_store_.data.kimi_effort,
                                    profile_store_.data.claude_model, profile_store_.data.claude_effort, vector_recall_, profile_store_.data.codex_model, profile_store_.data.codex_effort,
                                    profile_store_.data.antigravity_model, profile_store_.data.antigravity_effort});
    endurance_.set_callbacks(
        [this] {
            refresh_endurance_runs();
            refresh_endurance_node_states();
        },
        [this](const std::string& title, const std::string& body, bool error, const std::string& target) {
            notify_event(title, body, error, "mission", "endurance", target);
        },
        [this](const EnduranceRun& run) {
            if (proposal_) return;
            try {
                const auto staged = workspace_.knowledge().staged();
                if (staged.empty()) return;
                proposal_ = workspace_.validate_proposal("Review mission memory · " + run.workflow_name, {}, staged);
                refresh_proposal_bar();
                notify_event("Stellar · Mission memory ready", proposal_->summary, false, "knowledge", "proposal");
            } catch (const std::exception& error) {
                set_status(std::string("Mission landed · memory proposal unavailable: ") + error.what());
            }
        });
    endurance_.load();
    reload_endurance_workflows();

    const auto graph = id("endurance.graph");
    Rnode_graph_set_type_color(graph, "context", 0.56f, 0.84f, 0.91f);
    // The flight plan: stars in place of the grid; steps are waypoints, dependencies are legs.
    Rnode_graph_set_starfield(graph, R_TRUE);
    Rnode_graph_set_selection_callback(graph, [](Rid, int node, void* user) {
        auto& app = *static_cast<App*>(user);
        app.endurance_focus_node_ = node;
        for (const auto& [step, candidate] : app.endurance_nodes_) {
            if (candidate != node) continue;
            app.endurance_log_filter_ = step;  // (the flight log follows the waypoint you pick)
            app.select_endurance_step(step);
        }
        app.show_context(4);
    }, this);
    Rnode_graph_set_activated_callback(graph, [](Rid, int node, void* user) {
        auto& app = *static_cast<App*>(user);
        for (const auto& [step, candidate] : app.endurance_nodes_) if (candidate == node) app.select_endurance_step(step);
        app.show_context(4);
    }, this);
    Rnode_graph_set_moved_callback(graph, [](Rid, int node, void* user) {
        auto& app = *static_cast<App*>(user);
        auto* workflow = app.current_endurance_workflow();
        if (!workflow || app.endurance_loading_) return;
        for (auto& step : workflow->steps) {
            if (app.endurance_nodes_[step.id] != node) continue;
            float x = 0.0f, y = 0.0f;
            Rnode_graph_get_node_position(app.id("endurance.graph"), node, &x, &y);
            step.x = x;
            step.y = y;
        }
        app.save_endurance_workflow();
    }, this);
    Rnode_graph_set_connect_callback(graph, [](Rid, int output, int input, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        const auto* workflow = app.current_endurance_workflow();
        if (!workflow || app.endurance_.busy()) return R_FALSE;
        const auto source = pin_step(app.endurance_outputs_, output);
        const auto target = pin_step(app.endurance_inputs_, input);
        if (source.empty() || target.empty() || source == target) return R_FALSE;
        auto candidate = *workflow;
        for (auto& step : candidate.steps) if (step.id == target) step.needs.push_back(source);
        const auto errors = endurance_validate(candidate);
        const bool invalid = std::any_of(errors.begin(), errors.end(), [](const auto& error) {
            return error.find("cycle") != std::string::npos || error.find("itself") != std::string::npos ||
                error.find("repeats dependency") != std::string::npos || error.find("Parallel Build") != std::string::npos;
        });
        return invalid ? R_FALSE : R_TRUE;
    }, this);
    Rnode_graph_set_linked_callback(graph, [](Rid graph, int link, void* user) {
        auto& app = *static_cast<App*>(user);
        auto* workflow = app.current_endurance_workflow();
        if (!workflow) return;
        const auto source = pin_step(app.endurance_outputs_, Rnode_graph_get_link_output(graph, link));
        const auto target = pin_step(app.endurance_inputs_, Rnode_graph_get_link_input(graph, link));
        for (auto& step : workflow->steps) {
            if (step.id == target && std::find(step.needs.begin(), step.needs.end(), source) == step.needs.end()) step.needs.push_back(source);
        }
        app.save_endurance_workflow();
        app.endurance_graph_sync_pending_ = true;
    }, this);
    Rnode_graph_set_unlinked_callback(graph, [](Rid graph, int link, void* user) {
        auto& app = *static_cast<App*>(user);
        auto* workflow = app.current_endurance_workflow();
        if (!workflow) return;
        const auto source = pin_step(app.endurance_outputs_, Rnode_graph_get_link_output(graph, link));
        const auto target = pin_step(app.endurance_inputs_, Rnode_graph_get_link_input(graph, link));
        for (auto& step : workflow->steps) {
            if (step.id != target) continue;
            step.needs.erase(std::remove(step.needs.begin(), step.needs.end(), source), step.needs.end());
        }
        app.save_endurance_workflow();
        app.endurance_graph_sync_pending_ = true;
    }, this);
    Rnode_graph_set_removed_callback(graph, [](Rid, int node, void* user) {
        auto& app = *static_cast<App*>(user);
        auto* workflow = app.current_endurance_workflow();
        if (!workflow || app.endurance_.busy()) return;
        std::string removed;
        for (const auto& [step, candidate] : app.endurance_nodes_) if (candidate == node) removed = step;
        workflow->steps.erase(std::remove_if(workflow->steps.begin(), workflow->steps.end(), [&](const auto& step) { return step.id == removed; }), workflow->steps.end());
        for (auto& step : workflow->steps) step.needs.erase(std::remove(step.needs.begin(), step.needs.end(), removed), step.needs.end());
        app.endurance_step_index_ = -1;
        app.save_endurance_workflow();
        app.endurance_graph_sync_pending_ = true;
    }, this);
    Rtext_editor_set_changed_callback(id("endurance.yaml"), [](Rid, void* user) {
        static_cast<App*>(user)->edit_endurance_yaml();
    }, this);
    Rtext_editor_set_changed_callback(id("endurance.step.prompt"), [](Rid, void* user) {
        static_cast<App*>(user)->update_endurance_step();
    }, this);
    Rborder_set_outline_role(id("endurance.schedule"), 1.0f, R_COLOR_BORDER, 1.0f);
    // The fields are heard at every key, and Enter says them as the action does.
    Rtext_input_set_changed_callback(id("endurance.schedule.time"), [](Rid, const char*, void* user) { static_cast<App*>(user)->endurance_schedule_action("endurance.schedule.typed", R_INVALID_ID); }, this);
    Rtext_input_set_changed_callback(id("endurance.schedule.cron"), [](Rid, const char*, void* user) { static_cast<App*>(user)->endurance_schedule_action("endurance.schedule.cron", R_INVALID_ID); }, this);
    Rcustom_set_paint_callback(id("endurance.schedule.week"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        paint_launch_week(widget, painter, width, height, app.launch_week_, app.scene_view(widget), app.launch_lit_);
    }, this);
    Rlist_view_set_selection_changed_callback(id("endurance.run.list"), [](Rid, int index, void* user) {
        static_cast<App*>(user)->open_endurance_run(index);
    }, this);
}

void App::refresh_endurance_workflows(int selected) {
    endurance_workflows_ = endurance_store_.load_workflows();
    Rcombo_box_clear_items(id("endurance.workflow"));
    for (const auto& workflow : endurance_workflows_) Rcombo_box_add_item(id("endurance.workflow"), workflow.name.c_str());
    if (selected < 0) selected = std::clamp(endurance_workflow_index_, 0, static_cast<int>(endurance_workflows_.size()) - 1);
    select_endurance_workflow(selected);
}

void App::select_endurance_workflow(int index) {
    if (index < 0 || index >= static_cast<int>(endurance_workflows_.size())) return;
    if (endurance_yaml_pending_ && !validate_endurance_yaml(true)) return;
    endurance_workflow_index_ = index;
    auto* workflow = current_endurance_workflow();
    endurance_loading_ = true;
    Rcombo_box_set_selected(id("endurance.workflow"), index);
    Rlabel_set_text(id("endurance.title"), workflow->name.c_str());
    Rlabel_set_text(id("endurance.save"), ("Saved · " + workflow->path.filename().string()).c_str());
    Rwidget_set_tooltip(id("endurance.save"), ("Mission file: " + std::filesystem::relative(endurance_store_.workflows_root() / workflow->path, workspace_.root()).generic_string()).c_str());
    Rlabel_set_text(id("endurance.yaml.path"), std::filesystem::relative(endurance_store_.workflows_root() / workflow->path, workspace_.root()).generic_string().c_str());
    Rtext_editor_set_text(id("endurance.yaml"), endurance_workflow_yaml(*workflow).c_str());
    Rtext_editor_set_text(id("endurance.input"), workflow->input_default.c_str());
    Rlabel_set_text(id("endurance.yaml.status"), "Valid mission · no cycles");
    endurance_yaml_pending_ = false;
    update_endurance_schedule_controls();
    rebuild_endurance_graph();
    if (!workflow->steps.empty()) select_endurance_step(workflow->steps.front().id);
    set_active_view(id("right.tabs"), 0);
    endurance_loading_ = false;
}

void App::save_endurance_workflow() {
    auto* workflow = current_endurance_workflow();
    if (!workflow || endurance_loading_) return;
    if (const auto errors = endurance_validate(*workflow); !errors.empty()) {
        Rlabel_set_text(id("endurance.yaml.status"), errors.front().c_str());
        set_status(errors.front());
        return;
    }
    try {
        endurance_store_.save_workflow(*workflow);
        endurance_loading_ = true;
        Rtext_editor_set_text(id("endurance.yaml"), endurance_workflow_yaml(*workflow).c_str());
        endurance_loading_ = false;
        endurance_yaml_pending_ = false;
        Rlabel_set_text(id("endurance.save"), ("Saved · " + workflow->path.filename().string()).c_str());
        Rwidget_set_tooltip(id("endurance.save"), ("Mission file: " + std::filesystem::relative(endurance_store_.workflows_root() / workflow->path, workspace_.root()).generic_string()).c_str());
        Rlabel_set_text(id("endurance.yaml.status"), "Valid mission · no cycles");
    } catch (const std::exception& error) {
        endurance_loading_ = false;
        set_status(std::string("Mission could not be saved · ") + error.what());
    }
}

bool App::validate_endurance_yaml(bool apply) {
    try {
        auto candidate = endurance_parse_workflow(Rtext_editor_get_text(id("endurance.yaml")), current_endurance_workflow()->path);
        for (const auto& step : candidate.steps) {
            if (step.type == "agent" && Workspace::resolve_agent(agents_, step.agent).empty()) {
                throw std::runtime_error(step.agent == "orchestrator"
                    ? "Step " + step.id + " is for the lead, and no agent here is marked orchestrator: true"
                    : "Agent not found for step " + step.id + ": " + step.agent);
            }
        }
        Rlabel_set_text(id("endurance.yaml.status"), ("Valid mission · " + std::to_string(candidate.steps.size()) + (candidate.steps.size() == 1 ? " step" : " steps") + " · no cycles").c_str());
        if (apply) {
            const auto selected = endurance_step_index_ >= 0 && endurance_step_index_ < static_cast<int>(candidate.steps.size())
                ? candidate.steps[endurance_step_index_].id : std::string();
            *current_endurance_workflow() = std::move(candidate);
            save_endurance_workflow();
            endurance_.update_schedule(*current_endurance_workflow());
            rebuild_endurance_graph();
            if (!selected.empty()) select_endurance_step(selected);
            update_endurance_schedule_controls();
        }
        return true;
    } catch (const std::exception& error) {
        Rlabel_set_text(id("endurance.yaml.status"), error.what());
        set_status(std::string("Mission YAML is invalid · ") + error.what());
        return false;
    }
}

void App::edit_endurance_yaml() {
    if (endurance_loading_) return;
    endurance_yaml_pending_ = true;
    endurance_yaml_due_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(900);
    Rlabel_set_text(id("endurance.yaml.status"), "Editing YAML · validation pending");
}

void App::rebuild_endurance_graph() {
    auto* workflow = current_endurance_workflow();
    if (!workflow) return;
    endurance_loading_ = true;
    const auto graph = id("endurance.graph");
    // An edit rebuilds the graph: the view stays where it was. Only another workflow is framed anew.
    const bool same_workflow = !endurance_nodes_.empty() && endurance_graph_workflow_ == workflow->path.generic_string();
    float view_x = 0.0f, view_y = 0.0f, view_zoom = 1.0f;
    Rnode_graph_get_view(graph, &view_x, &view_y, &view_zoom);
    endurance_graph_workflow_ = workflow->path.generic_string();
    Rnode_graph_clear(graph);
    endurance_nodes_.clear();
    endurance_node_labels_.clear();
    endurance_label_zoom_ = 0.0f;
    endurance_inputs_.clear();
    endurance_outputs_.clear();
    endurance_legs_.clear();
    Rnode_graph_set_read_only(graph, endurance_.busy());
    Rnode_graph_set_flow_visible(graph, endurance_.busy());
    // The flight plan keeps its saved positions at every width (a reflow would bend the legs back on
    // themselves); a narrow canvas is framed by Fit instead.
    Rlabel_set_text(id("endurance.canvas.status"), "Select a step to inspect it (Page Down and Page Up from the keyboard), or drag from a waypoint's edge to draw a leg.");
    for (const auto& step : workflow->steps) {
        const int node = Rnode_graph_add_node(graph, step.id.c_str(), step.x, step.y);
        endurance_nodes_[step.id] = node;
        Rnode_graph_set_node_name(graph, node, step.id.c_str());
        Rnode_graph_set_node_form(graph, node, R_NODE_FORM_WAYPOINT);
        Rnode_graph_set_node_shown(graph, node);
        // Under the ring: the step's name, who flies it, and its state in plain words.
        auto content = Rwidget_create(R_WIDGET_VBOX);
        Rpanel_set_spacing(content, 2);
        Rwidget_set_hit_testable(content, R_FALSE);
        auto name = Rwidget_add_child(content, Rlabel_create(step.id.c_str()));
        Rlabel_set_text_size(name, 14);
        auto context = Rwidget_add_child(content, Rlabel_create((step.type == "approval" ? "human gate" : step.agent + " · " + step.mode).c_str()));
        Rlabel_set_text_size(context, 12);
        Rwidget_set_class(context, "muted");
        auto status = Rwidget_add_child(content, Rlabel_create("Ahead"));
        Rlabel_set_text_size(status, 12);
        Rwidget_set_class(status, "data");
        endurance_node_labels_.push_back({name, 14.0f});
        endurance_node_labels_.push_back({context, 12.0f});
        endurance_node_labels_.push_back({status, 12.0f});
        // The cargo chip: what this waypoint brought back ("report", "3 files"), hidden until then.
        auto chip = Rwidget_add_child(content, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_corner_radius(chip, 9.0f, 9.0f, 9.0f, 9.0f);
        Rborder_set_padding(chip, 8.0f, 2.0f, 8.0f, 2.0f);
        Rslot_set_padding(chip, 0.0f, 4.0f, 0.0f, 0.0f);
        Rwidget_set_visibility(chip, R_COLLAPSED);
        auto chip_text = Rwidget_add_child(chip, Rlabel_create(""));
        Rlabel_set_text_size(chip_text, 12);
        Rslot_set_halign(chip, R_HALIGN_CENTER);
        Rwidget_set_hit_testable(chip, R_FALSE);
        for (const auto label : {name, context, status}) {
            Rslot_set_halign(label, R_HALIGN_CENTER);
            Rwidget_set_hit_testable(label, R_FALSE);
        }
        Rnode_graph_set_node_content(graph, node, content);
        if (step.type == "agent") {
            // ("orchestrator" names the lead, whatever the lead agent is called in this workspace)
            const auto resolved = Workspace::resolve_agent(agents_, step.agent);
            const auto agent = std::find_if(agents_.begin(), agents_.end(), [&](const auto& candidate) { return candidate.name == resolved; });
            const auto sign = agent != agents_.end() ? agent_sign(*agent)
                : step.agent == "orchestrator" ? agent_kind_icon(true, "") : R_INVALID_ID;
            if (Rtexture_is_valid(sign)) Rnode_graph_set_node_icon(graph, node, sign);
        }
        const int input = Rnode_graph_add_input(graph, node, "needs", "context");
        const int output = Rnode_graph_add_output(graph, node, "output", "context");
        Rnode_graph_set_pin_multiple(graph, input, R_TRUE);
        endurance_inputs_[step.id] = input;
        endurance_outputs_[step.id] = output;
    }
    for (const auto& step : workflow->steps) {
        for (const auto& need : step.needs) {
            const int link = Rnode_graph_connect(graph, endurance_outputs_[need], endurance_inputs_[step.id]);
            if (link > 0) {
                Rnode_graph_set_link_shown(graph, link);
                endurance_legs_.push_back({need, step.id, link});
            }
        }
    }
    const int builds = static_cast<int>(std::count_if(workflow->steps.begin(), workflow->steps.end(), [](const auto& step) { return step.mode == "build"; }));
    const int agents = static_cast<int>(std::count_if(workflow->steps.begin(), workflow->steps.end(), [](const auto& step) { return step.type == "agent"; }));
    const auto plural = [](size_t count, const char* noun) { return std::to_string(count) + " " + noun + (count == 1 ? "" : "s"); };
    Rlabel_set_text(id("endurance.summary"), (plural(workflow->steps.size(), "step") + " · " + plural(static_cast<size_t>(agents), "agent step") +
        " · " + plural(static_cast<size_t>(builds), "write step")).c_str());
    if (same_workflow) Rnode_graph_set_view(graph, view_x, view_y, view_zoom);
    else {
        fit_endurance_graph();
        scenes_[graph].since = scene_clock_;   // another mission draws itself anew
    }
    // (the step being edited stays selected through the rebuild)
    if (endurance_step_index_ >= 0 && endurance_step_index_ < static_cast<int>(workflow->steps.size())) {
        if (const auto found = endurance_nodes_.find(workflow->steps[endurance_step_index_].id); found != endurance_nodes_.end()) {
            Rnode_graph_select_node(graph, found->second, R_FALSE);
            endurance_focus_node_ = found->second;
        }
    }
    refresh_endurance_node_states();
    endurance_loading_ = false;
}

// Called every frame: when the flight plan's zoom changes, its labels are resized so that, zoomed
// out to frame the plan, they still read at their size on screen (never below 14 and 12).
void App::sync_endurance_label_scale() {
    if (endurance_node_labels_.empty()) return;
    float x = 0.0f, y = 0.0f, zoom = 1.0f;
    Rnode_graph_get_view(id("endurance.graph"), &x, &y, &zoom);
    if (zoom <= 0.0f || std::abs(zoom - endurance_label_zoom_) < 0.01f) return;
    endurance_label_zoom_ = zoom;
    const float grow = zoom < 1.0f ? 1.0f / zoom : 1.0f;
    for (const auto& [label, size] : endurance_node_labels_) if (Rwidget_is_valid(label)) Rlabel_set_text_size(label, std::round(size * grow));
}

// Once a frame, while the plan is on screen: it draws itself when it opens, and a light travels the route
// now and again. It rests with the scenes of the empty pages (advance_scenes). During a flight the light
// stays away and the plan is whole at once: what moves then is the step that runs.
void App::advance_flight_plan() {
    const auto graph = id("endurance.graph");
    if (endurance_nodes_.empty() || active_view(id("center.tabs")) != 2 || active_view(id("endurance.views")) != 0) return;
    const auto* run = endurance_.active_run();
    const auto* workflow = current_endurance_workflow();
    const bool flying = run && workflow && run->workflow_path == workflow->path.generic_string() && (run->status == "running" || run->status == "waiting");
    const auto view = scene_view(graph);
    if (view.still) return Rnode_graph_set_journey(graph, -1.0f, 0.0f);
    flight_light_ = std::clamp(flight_light_ + (flying ? -0.04f : 0.02f), 0.0f, 1.0f);
    // (far enough on for any plan to have been drawn)
    Rnode_graph_set_journey(graph, view.time + (flying ? 60.0f : 0.0f), flight_light_);
}

void App::fit_endurance_graph() {
    const auto graph = id("endurance.graph");
    if (endurance_nodes_.empty()) {
        Rnode_graph_set_view(graph, 0.0f, 0.0f, 1.0f);
        return;
    }
    float min_x = 100000.0f, min_y = 100000.0f, max_x = -100000.0f, max_y = -100000.0f;
    for (const auto& [id, node] : endurance_nodes_) {
        float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
        Rnode_graph_get_node_position(graph, node, &x, &y);
        Rnode_graph_get_node_size(graph, node, &width, &height);
        min_x = std::min(min_x, x);
        min_y = std::min(min_y, y);
        max_x = std::max(max_x, x + width);
        max_y = std::max(max_y, y + height);
    }
    float view_x = 0.0f, view_y = 0.0f, view_width = 900.0f, view_height = 520.0f;
    Rwidget_get_rect(graph, &view_x, &view_y, &view_width, &view_height);
    if (view_width < 100.0f) view_width = 900.0f;
    if (view_height < 100.0f) view_height = 900.0f;
    const float zoom = std::clamp(std::min((view_width - 70.0f) / std::max(max_x - min_x + 50.0f, 1.0f),
                                          (view_height - 70.0f) / std::max(max_y - min_y + 50.0f, 1.0f)), 0.45f, 1.0f);
    Rnode_graph_set_view(graph, (min_x + max_x) * 0.5f, (min_y + max_y) * 0.5f, zoom);
}

namespace {

std::string clock_text(std::int64_t seconds) {
    if (seconds < 0) seconds = 0;
    char text[32];
    if (seconds >= 3600) std::snprintf(text, sizeof(text), "%lld:%02lld:%02lld", static_cast<long long>(seconds / 3600), static_cast<long long>(seconds / 60 % 60), static_cast<long long>(seconds % 60));
    else std::snprintf(text, sizeof(text), "%02lld:%02lld", static_cast<long long>(seconds / 60), static_cast<long long>(seconds % 60));
    return text;
}

// What a step brought back, as the flight log and the hold name it.
struct Cargo {
    std::string kind;   // REPORT, FINDINGS, CHANGES, GATE ("" none yet)
    std::string chip;   // under the waypoint: "report", "3 files", "2 edits so far"
};

std::string flight_name(const EnduranceRun& run) {
    return "Flight " + (run.id.size() > 4 ? run.id.substr(run.id.size() - 4) : run.id);
}

std::string flight_state(const std::string& status) {
    if (status == "succeeded") return "landed";
    if (status == "failed") return "lost signal";
    if (status == "waiting") return "docked";
    if (status == "running") return "in flight";
    return status;
}

} // namespace

std::pair<std::string, std::string> App::endurance_cargo(const EnduranceRun& run, const EnduranceStep& step) const {
    const auto found = run.steps.find(step.id);
    if (found == run.steps.end()) return {};
    const auto& result = found->second;
    if (step.type == "approval") return {result.status == "succeeded" ? "GATE" : "", ""};
    size_t edits = 0;
    for (const auto& entry : run.log) {
        if (entry.step == step.id && entry.kind == "tool" && (entry.text.rfind("Edit", 0) == 0 || entry.text.rfind("Write", 0) == 0 ||
            entry.text.rfind("MultiEdit", 0) == 0 || entry.text.rfind("edit", 0) == 0 || entry.text.rfind("write", 0) == 0)) ++edits;
    }
    if (result.status == "running") {
        return {"", step.mode == "build" && edits > 0 ? std::to_string(edits) + (edits == 1 ? " edit so far" : " edits so far") : ""};
    }
    if (result.status != "succeeded") return {};
    if (step.mode == "build") {
        size_t files = 0;
        if (const auto* checkpoint = result.checkpoint_id.empty() ? nullptr : checkpoint_store_.find(result.checkpoint_id)) files = checkpoint->changes.size();
        if (files > 0) return {"CHANGES", std::to_string(files) + (files == 1 ? " file" : " files")};
        return {"CHANGES", edits > 0 ? std::to_string(edits) + (edits == 1 ? " edit" : " edits") : "no changes"};
    }
    if (step.mode == "review") return {"FINDINGS", "findings"};
    return {"REPORT", "report"};
}

// The flight plan's states. A step is a waypoint: dashed while it is ahead, a moon going round it while it
// runs, filled once it has landed, a docking ring (amber) at a gate that needs you, broken when the signal
// is lost. A leg is dashed until its first end has landed, then solid; the leg into the running step flows.
void App::refresh_endurance_node_states() {
    const auto graph = id("endurance.graph");
    if (!Rwidget_is_valid(graph)) return;
    Rnode_graph_set_read_only(graph, endurance_.busy());
    Rnode_graph_set_flow_visible(graph, R_FALSE);
    const auto* run = endurance_.active_run();
    const auto* workflow = current_endurance_workflow();
    if (run && workflow && run->workflow_path != workflow->path.generic_string()) run = nullptr;
    const auto color = [&](RColorRole role) {
        std::array<float, 4> value{};
        Rwidget_get_color(graph, role, &value[0], &value[1], &value[2], &value[3]);
        return value;
    };
    const auto accent = color(R_COLOR_ACCENT), warning = color(R_COLOR_WARNING), danger = color(R_COLOR_DANGER), dim = color(R_COLOR_TEXT_PLACEHOLDER);
    const auto now = endurance_now();
    std::map<std::string, std::string> states;
    for (const auto& [step_id, node] : endurance_nodes_) {
        const EnduranceStepResult* result = nullptr;
        if (run) {
            if (const auto found = run->steps.find(step_id); found != run->steps.end()) result = &found->second;
        }
        const std::string status = result ? result->status : "ready";
        states[step_id] = status;
        const bool gate = workflow && std::any_of(workflow->steps.begin(), workflow->steps.end(), [&](const auto& step) { return step.id == step_id && step.type == "approval"; });
        std::array<float, 4> tone = dim;
        RColorRole ink = R_COLOR_TEXT_PLACEHOLDER;
        RNodeRing ring = R_NODE_RING_DASHED;
        bool filled = false;
        std::string text = run ? "Ahead" : (gate ? "Gate" : "Ready");
        if (status == "running") {
            tone = accent; ink = R_COLOR_ACCENT; ring = R_NODE_RING_SOLID;
            text = "Running \xC2\xB7 " + clock_text(now - result->started_at);
        } else if (status == "succeeded") {
            tone = accent; ink = R_COLOR_ACCENT; ring = R_NODE_RING_SOLID; filled = true;
            text = result->started_at > 0 && result->finished_at >= result->started_at ? "Landed \xC2\xB7 " + clock_text(result->finished_at - result->started_at) : "Landed";
            if (gate) text = "Cleared";
        } else if (status == "waiting") {
            tone = warning; ink = R_COLOR_WARNING; ring = R_NODE_RING_SPLIT;
            text = "\xE2\x97\x8F Docking \xC2\xB7 needs you";
        } else if (status == "failed") {
            tone = danger; ink = R_COLOR_DANGER; ring = R_NODE_RING_BROKEN;
            text = "Lost signal";
        } else if (status == "stopped" || status == "blocked" || status == "skipped") {
            text = status == "stopped" ? "Stopped" : "Held back";
        } else if (gate) {
            ring = R_NODE_RING_SPLIT;
        }
        Rnode_graph_set_node_color(graph, node, tone[0], tone[1], tone[2]);
        Rnode_graph_set_node_ring(graph, node, ring, filled);
        Rnode_graph_set_node_active(graph, node, status == "running");
        Rnode_graph_set_node_badge(graph, node, "");
        const auto content = Rnode_graph_get_node_content(graph, node);
        if (Rwidget_is_valid(content) && Rwidget_get_child_count(content) > 2) {
            const auto label = Rwidget_get_child(content, 2);
            Rlabel_set_text(label, text.c_str());
            Rwidget_set_color_role(label, R_COLOR_TEXT, ink, 1.0f);
        }
        if (Rwidget_is_valid(content) && Rwidget_get_child_count(content) > 3 && workflow) {
            const auto chip = Rwidget_get_child(content, 3);
            const auto step = std::find_if(workflow->steps.begin(), workflow->steps.end(), [&](const auto& candidate) { return candidate.id == step_id; });
            const auto cargo = run && step != workflow->steps.end() ? endurance_cargo(*run, *step).second : std::string();
            Rwidget_set_visibility(chip, cargo.empty() ? R_COLLAPSED : R_VISIBLE);
            if (!cargo.empty()) {
                Rlabel_set_text(Rwidget_get_child(chip, 0), cargo.c_str());
                Rwidget_set_color_role(Rwidget_get_child(chip, 0), R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
                if (status == "succeeded") {
                    Rwidget_set_color_role(chip, R_COLOR_PANEL, R_COLOR_ACCENT, 0.14f);
                    Rborder_set_outline(chip, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
                } else {
                    Rborder_set_background(chip, 0.0f, 0.0f, 0.0f, 0.0f);
                    Rborder_set_outline_role(chip, 1.0f, R_COLOR_ACCENT, 0.45f);
                }
            }
        }
    }
    for (const auto& leg : endurance_legs_) {
        const auto& from = states[leg.from];
        const auto& to = states[leg.to];
        const bool flown = from == "succeeded";
        if (flown) Rnode_graph_set_link_color(graph, leg.link, accent[0], accent[1], accent[2], 1.0f);
        else Rnode_graph_set_link_color(graph, leg.link, dim[0], dim[1], dim[2], 0.7f);
        Rnode_graph_set_link_dashed(graph, leg.link, flown ? 0.0f : 5.0f, flown ? 0.0f : 7.0f);
        Rnode_graph_set_link_flow(graph, leg.link, flown && to == "running");
    }
    // The selected step, if it is a gate the flight is docked at: what was carried in, and Approve / Send back.
    bool docked = false;
    if (run && workflow && endurance_step_index_ >= 0 && endurance_step_index_ < static_cast<int>(workflow->steps.size())) {
        const auto& step = workflow->steps[endurance_step_index_];
        docked = states[step.id] == "waiting";
        if (docked) {
            std::string carried;
            for (const auto& need : step.needs) {
                const auto found = run->steps.find(need);
                std::string output = found == run->steps.end() ? "" : found->second.output;
                if (const auto newline = output.find('\n'); newline != std::string::npos) output.erase(newline);
                if (output.size() > 120) output = output.substr(0, 117) + "\xE2\x80\xA6";
                carried += (carried.empty() ? "" : "\n") + need + (output.empty() ? "" : " \xC2\xB7 " + output);
            }
            Rlabel_set_text(id("endurance.step.docking.carried"), carried.empty() ? "Nothing carried in" : ("Carried in\n" + carried).c_str());
        }
    }
    Rwidget_set_visibility(id("endurance.step.docking"), docked ? R_VISIBLE : R_COLLAPSED);
    if (docked) Rwidget_set_color_role(id("endurance.step.docking.title"), R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
    refresh_endurance_clock();
}

// The mission clock: the time flown and, under the canvas, each leg's time as a bar (landed, docked, in
// flight; the steps ahead dashed). Hidden until the workflow on screen has a run.
void App::refresh_endurance_clock() {
    const auto* run = endurance_.active_run();
    const auto* workflow = current_endurance_workflow();
    if (run && workflow && run->workflow_path != workflow->path.generic_string()) run = nullptr;
    const auto strip = id("endurance.clock");
    const auto legs = id("endurance.clock.legs");
    if (!run || !workflow) {
        Rwidget_set_visibility(strip, R_COLLAPSED);
        Rwidget_set_visibility(id("endurance.clock.time"), R_COLLAPSED);
        refresh_endurance_log();
        return;
    }
    const auto now = endurance_now();
    const bool live = run->status == "running" || run->status == "waiting";
    const auto end = live ? now : (run->finished_at > 0 ? run->finished_at : run->updated_at);
    Rlabel_set_text(id("endurance.clock.time"), ("T+" + clock_text(end - run->created_at)).c_str());
    Rwidget_set_visibility(id("endurance.clock.time"), R_VISIBLE);
    Rwidget_set_visibility(strip, R_VISIBLE);
    int landed = 0;
    for (const auto& [step_id, result] : run->steps) landed += result.status == "succeeded" ? 1 : 0;
    Rlabel_set_text(id("endurance.clock.figures"), ("flown " + clock_text(end - run->created_at) + " \xC2\xB7 " + std::to_string(landed) + " of " +
        std::to_string(workflow->steps.size()) + " landed").c_str());
    // Folded, it is its one line of figures: the room goes to the flight plan above and the log below.
    Rwidget_set_visibility(legs, endurance_clock_hidden_ ? R_COLLAPSED : R_VISIBLE);
    Rbutton_set_text(id("endurance.clock.toggle"), endurance_clock_hidden_ ? "Show" : "Hide");
    if (endurance_clock_hidden_) {
        refresh_endurance_log();
        return;
    }
    while (Rwidget_get_child_count(legs) > 0) Rwidget_destroy(Rwidget_get_child(legs, 0));
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
    Rwidget_get_rect(legs, &x, &y, &width, &height);
    if (width < 200.0f) width = 800.0f;
    std::vector<std::pair<const EnduranceStep*, std::int64_t>> spans;
    std::int64_t total = 0;
    for (const auto& step : workflow->steps) {
        const auto found = run->steps.find(step.id);
        std::int64_t seconds = 60;
        if (found != run->steps.end() && found->second.started_at > 0) {
            seconds = (found->second.finished_at >= found->second.started_at ? found->second.finished_at : now) - found->second.started_at;
        }
        // (bars keep a readable width; their text says the real time)
        spans.push_back({&step, seconds});
        total += std::max<std::int64_t>(seconds, 20);
    }
    const float available = width - 4.0f * static_cast<float>(spans.size());
    for (const auto& [step, seconds] : spans) {
        const auto found = run->steps.find(step->id);
        const std::string status = found == run->steps.end() ? "ready" : found->second.status;
        const bool started = found != run->steps.end() && found->second.started_at > 0;
        auto bar = Rwidget_add_child(legs, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(bar, std::max(64.0f, available * static_cast<float>(std::max<std::int64_t>(seconds, 20)) / static_cast<float>(std::max<std::int64_t>(total, 1))), 22.0f);
        Rborder_set_corner_radius(bar, 4.0f, 4.0f, 4.0f, 4.0f);
        Rborder_set_padding(bar, 8.0f, 0.0f, 8.0f, 0.0f);
        const auto tone = status == "waiting" ? R_COLOR_WARNING : status == "failed" ? R_COLOR_DANGER : R_COLOR_ACCENT;
        std::string text = step->id;
        if (status == "succeeded" || status == "running" || status == "failed") {
            Rwidget_set_color_role(bar, R_COLOR_PANEL, tone, status == "running" ? 0.28f : 0.16f);
            text += " " + clock_text(seconds);
        } else if (status == "waiting") {
            Rwidget_set_color_role(bar, R_COLOR_PANEL, tone, 0.18f);
            text += " \xC2\xB7 docked";
        } else {
            Rborder_set_outline_role(bar, 1.0f, R_COLOR_BORDER, 1.0f);
            if (!started) text += " \xC2\xB7 ahead";
        }
        auto label = Rwidget_add_child(bar, Rlabel_create(text.c_str()));
        Rlabel_set_text_size(label, 12);
        Rlabel_set_ellipsis(label, R_TRUE);
        Rslot_set_valign(label, R_VALIGN_CENTER);
        if (status == "ready" || status == "blocked" || status == "stopped") Rwidget_set_class(label, "muted");
        else Rwidget_set_color_role(label, R_COLOR_TEXT, tone, 1.0f);
    }
    // The chatter line under the canvas says where the flight is.
    std::string chatter;
    for (const auto& step : workflow->steps) {
        const auto found = run->steps.find(step.id);
        if (found == run->steps.end()) continue;
        if (found->second.status == "waiting") chatter = "Holding orbit at " + step.id + " \xC2\xB7 approve it to continue the flight";
        else if (found->second.status == "running" && chatter.empty()) chatter = "In flight \xC2\xB7 " + step.id + " (" + step.agent + ")";
        else if (found->second.status == "failed") chatter = "Lost signal at " + step.id + " \xC2\xB7 open it to see why";
    }
    if (chatter.empty()) chatter = run->status == "succeeded" ? "Every waypoint landed" : run->status == "stopped" ? "The flight was stopped" : "Preparing the flight";
    Rlabel_set_text(id("endurance.canvas.status"), chatter.c_str());
    refresh_endurance_log();
}

// One line per moment: T+ time, the step, what happened. Landings in the accent, dockings in the warning
// colour, lost signal in the danger colour; the latest line of a live flight in the text colour.
void App::fill_endurance_log(Rid rows, const EnduranceRun& run, const std::string& filter, bool live) {
    Rwidget_clear_children(rows);
    const auto accent = R_COLOR_ACCENT, warning = R_COLOR_WARNING, danger = R_COLOR_DANGER, text_color = R_COLOR_TEXT, muted = R_COLOR_TEXT_PLACEHOLDER;
    size_t shown = 0, last = 0;
    for (size_t i = 0; i < run.log.size(); ++i) if (filter.empty() || run.log[i].step == filter) last = i;
    for (size_t i = 0; i < run.log.size(); ++i) {
        const auto& entry = run.log[i];
        if (!filter.empty() && entry.step != filter) continue;
        ++shown;
        auto row = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 16);
        Rslot_set_padding(row, 0.0f, 3.0f, 0.0f, 3.0f);
        const auto tone = entry.kind == "landed" || entry.kind == "approved" || (entry.kind == "finished" && entry.text.rfind("Every", 0) == 0) ? accent
            : entry.kind == "docked" || entry.kind == "retry" ? warning
            : entry.kind == "failed" || entry.kind == "rejected" || (entry.kind == "finished" && entry.text.rfind("Every", 0) != 0) ? danger
            : live && i == last ? text_color : muted;
        const std::string cells[] = {"T+" + clock_text(entry.at - run.created_at), entry.step.empty() ? "mission" : entry.step, entry.text};
        const float widths[] = {64.0f, 110.0f, 0.0f};
        for (int k = 0; k < 3; ++k) {
            auto label = Rwidget_add_child(row, Rlabel_create(cells[k].c_str()));
            Rlabel_set_text_size(label, 12);
            Rwidget_set_font(label, Rfont_get_monospace());
            if (widths[k] > 0.0f) Rwidget_set_size(label, widths[k], -1.0f);
            else Rslot_set_fill(label, 1);
            Rlabel_set_ellipsis(label, R_TRUE);
            const auto ink = k == 1 && tone == muted ? text_color : tone;
            Rwidget_set_color_role(label, R_COLOR_TEXT, ink, k == 0 ? 0.75f : 1.0f);
        }
    }
    if (shown == 0) {
        auto empty = Rwidget_add_child(rows, Rlabel_create(filter.empty() ? "Nothing logged yet" : "Nothing logged for this step yet"));
        Rlabel_set_text_size(empty, 12);
        Rwidget_set_class(empty, "muted");
    }
}

// The flight log of the flight on screen (the one in the air, else the latest of this mission), under the
// flight plan: filter chips for each step, Follow keeps the newest line in view.
void App::refresh_endurance_log() {
    const auto panel = id("endurance.log");
    const auto* workflow = current_endurance_workflow();
    const EnduranceRun* run = endurance_.active_run();
    if (run && workflow && run->workflow_path != workflow->path.generic_string()) run = nullptr;
    if (!run && workflow) {
        for (const auto& candidate : endurance_.runs()) if (candidate.workflow_path == workflow->path.generic_string()) { run = &candidate; break; }
    }
    if (!run || !workflow) {
        Rwidget_set_visibility(panel, R_COLLAPSED);
        endurance_log_shown_ = {};
        return;
    }
    Rwidget_set_visibility(panel, R_VISIBLE);
    const bool live = run->status == "running" || run->status == "waiting";
    Rwidget_set_visibility(id("endurance.log.live"), live ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("endurance.log.scroll"), endurance_log_hidden_ ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("endurance.log.switch"), endurance_log_hidden_ ? R_COLLAPSED : R_VISIBLE);
    Rbutton_set_text(id("endurance.log.toggle"), endurance_log_hidden_ ? "Show" : "Hide");
    Rlabel_set_text(id("endurance.log.count"), (std::to_string(run->log.size()) + (run->log.size() == 1 ? " line" : " lines")).c_str());
    const auto key = std::make_tuple(run->id, run->log.size(), endurance_log_filter_);
    if (key == endurance_log_shown_ || endurance_log_hidden_) return;
    endurance_log_shown_ = key;
    // The chips: All, then each step of the flight.
    const auto chips = id("endurance.log.filters");
    Rwidget_clear_children(chips);
    endurance_log_chips_.clear();
    std::vector<std::string> names{""};
    for (const auto& step : run->snapshot.steps) names.push_back(step.id);
    for (const auto& name : names) {
        auto chip = Rwidget_add_child(chips, controls::button(name.empty() ? "All" : name.c_str(), controls::Button::Inline));
        Rwidget_set_class(chip, "segment");
        controls::set_segment(chip, name == endurance_log_filter_);
        endurance_log_chips_[chip] = name;
        Rbutton_set_clicked_callback(chip, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            app.endurance_log_filter_ = app.endurance_log_chips_[button];
            app.refresh_endurance_log();
        }, this);
    }
    fill_endurance_log(id("endurance.log.rows"), *run, endurance_log_filter_, live);
    Rscroll_box_scroll_to_end(id("endurance.log.scroll"));
}

void App::select_endurance_step(const std::string& id) {
    auto* workflow = current_endurance_workflow();
    if (!workflow) return;
    const auto found = std::find_if(workflow->steps.begin(), workflow->steps.end(), [&](const auto& step) { return step.id == id; });
    if (found != workflow->steps.end()) select_endurance_step(static_cast<int>(found - workflow->steps.begin()));
}

void App::select_endurance_step(int index) {
    auto* workflow = current_endurance_workflow();
    if (!workflow || index < 0 || index >= static_cast<int>(workflow->steps.size())) return;
    endurance_step_index_ = index;
    auto& step = workflow->steps[index];
    endurance_loading_ = true;
    Rlabel_set_text(id("endurance.step.title"), step.id.c_str());
    Rlabel_set_text(id("endurance.step.description"), (step.type == "approval" ? "Human approval before downstream execution" : step.agent + " · " + step.mode).c_str());
    Rtext_input_set_text(id("endurance.step.name"), step.id.c_str());
    Rcombo_box_clear_items(id("endurance.step.agent"));
    int agent_index = 0;
    const auto resolved = Workspace::resolve_agent(agents_, step.agent);
    for (int i = 0; i < static_cast<int>(agents_.size()); ++i) {
        Rcombo_box_add_item(id("endurance.step.agent"), agents_[i].name.c_str());
        if (agents_[i].name == resolved) agent_index = i;
    }
    Rcombo_box_set_selected(id("endurance.step.agent"), agent_index);
    Rcombo_box_set_selected(id("endurance.step.harness"), step.harness.empty() || !harness_known(step.harness) ? 0 : static_cast<int>(harness_from_key(step.harness, Harness::ClaudeCode)) + 1);
    Rcombo_box_set_selected(id("endurance.step.mode"), step.mode == "build" ? 0 : step.mode == "review" ? 2 : 1);
    Rcombo_box_set_selected(id("endurance.step.isolation"), step.isolation == "worktree" ? 1 : 0);
    Rtext_editor_set_text(id("endurance.step.prompt"), step.prompt.c_str());
    Rlabel_set_text(id("endurance.step.needs"), step.needs.empty() ? "None · entry step" : join_labels(step.needs).c_str());
    const int timeouts[] = {300, 900, 1800, 3600};
    int timeout_index = 1;
    for (int i = 0; i < 4; ++i) if (step.timeout_seconds == timeouts[i]) timeout_index = i;
    Rcombo_box_set_selected(id("endurance.step.timeout"), timeout_index);
    Rcombo_box_set_selected(id("endurance.step.retries"), std::clamp(step.retries, 0, 2));
    const bool agent = step.type == "agent";
    for (const auto* control : {"endurance.step.agent", "endurance.step.harness", "endurance.step.mode", "endurance.step.isolation"}) {
        Rwidget_set_enabled(id(control), agent && !endurance_.busy());
    }
    for (const auto* control : {"endurance.step.name", "endurance.step.prompt", "endurance.step.timeout", "endurance.step.retries"}) {
        Rwidget_set_enabled(id(control), !endurance_.busy());
    }
    endurance_loading_ = false;
    refresh_endurance_node_states();
}

void App::update_endurance_step() {
    auto* step = current_endurance_step();
    if (!step || endurance_loading_) return;
    const auto previous_id = step->id;
    step->id = Rtext_input_get_text(id("endurance.step.name"));
    const int agent = Rcombo_box_get_selected(id("endurance.step.agent"));
    // The step's agent changes only when another is picked: "orchestrator" (the lead) stays as written
    // while the picker shows the lead, and editing another field never rewrites it.
    if (agent >= 0 && agent < static_cast<int>(agents_.size()) && agents_[agent].name != Workspace::resolve_agent(agents_, step->agent)) {
        step->agent = agents_[agent].name;
    }
    const int harness = Rcombo_box_get_selected(id("endurance.step.harness"));
    step->harness = harness >= 1 && harness <= static_cast<int>(std::size(kHarnesses)) ? harness_key(kHarnesses[harness - 1]) : "";
    const int mode = Rcombo_box_get_selected(id("endurance.step.mode"));
    step->mode = mode == 0 ? "build" : mode == 2 ? "review" : "ask";
    step->isolation = Rcombo_box_get_selected(id("endurance.step.isolation")) == 1 ? "worktree" : "workspace";
    step->prompt = Rtext_editor_get_text(id("endurance.step.prompt"));
    const int timeouts[] = {300, 900, 1800, 3600};
    step->timeout_seconds = timeouts[std::clamp(Rcombo_box_get_selected(id("endurance.step.timeout")), 0, 3)];
    step->retries = std::clamp(Rcombo_box_get_selected(id("endurance.step.retries")), 0, 2);
    if (previous_id != step->id) {
        for (auto& other : current_endurance_workflow()->steps) {
            for (auto& need : other.needs) if (need == previous_id) need = step->id;
        }
        endurance_step_index_ = -1;
    }
    save_endurance_workflow();
}

void App::add_endurance_step() {
    auto* workflow = current_endurance_workflow();
    if (!workflow || endurance_.busy()) return;
    EnduranceStep step;
    step.id = unique_step_id(*workflow, "step");
    step.prompt = "Describe this step's objective.";
    step.x = 120.0f;
    step.y = 120.0f + static_cast<float>(workflow->steps.size() % 4) * 140.0f;
    workflow->steps.push_back(step);
    save_endurance_workflow();
    rebuild_endurance_graph();
    select_endurance_step(step.id);
    show_context(4);
}

void App::duplicate_endurance_step() {
    auto* workflow = current_endurance_workflow();
    auto* step = current_endurance_step();
    if (!workflow || !step || endurance_.busy()) return;
    auto copy = *step;
    copy.id = unique_step_id(*workflow, step->id + "-copy");
    copy.x += 36.0f;
    copy.y += 36.0f;
    workflow->steps.push_back(copy);
    save_endurance_workflow();
    rebuild_endurance_graph();
    select_endurance_step(copy.id);
}

void App::delete_endurance_step() {
    auto* workflow = current_endurance_workflow();
    auto* step = current_endurance_step();
    if (!workflow || !step || endurance_.busy()) return;
    const auto removed = step->id;
    const auto before = *workflow;
    workflow->steps.erase(std::remove_if(workflow->steps.begin(), workflow->steps.end(), [&](const auto& item) { return item.id == removed; }), workflow->steps.end());
    for (auto& other : workflow->steps) other.needs.erase(std::remove(other.needs.begin(), other.needs.end(), removed), other.needs.end());
    endurance_step_index_ = -1;
    save_endurance_workflow();
    rebuild_endurance_graph();
    if (!workflow->steps.empty()) select_endurance_step(workflow->steps.front().id);
    else set_sidebar_visibility(false, false);   // the panel would still describe the step that is gone
    set_status("Removed the step " + removed);
    offer_undo("Undo delete", [this, before, removed] { restore_endurance_step(before, removed); });
}

// Only the step and what waited for it: changes made to the rest since stay.
void App::restore_endurance_step(const EnduranceWorkflow& before, const std::string& removed) {
    const auto workflow = std::find_if(endurance_workflows_.begin(), endurance_workflows_.end(), [&](const auto& item) { return item.path == before.path; });
    const auto step = std::find_if(before.steps.begin(), before.steps.end(), [&](const auto& item) { return item.id == removed; });
    if (workflow == endurance_workflows_.end() || step == before.steps.end()) return set_status("The mission is not here any more");
    if (endurance_.busy()) return set_status("A mission is flying · the step can come back once it lands");
    const auto named = [&](const std::string& id) {
        return std::find_if(workflow->steps.begin(), workflow->steps.end(), [&](const auto& item) { return item.id == id; });
    };
    if (named(removed) != workflow->steps.end()) return set_status("A step with that name exists already");
    const auto at = std::min(static_cast<std::size_t>(step - before.steps.begin()), workflow->steps.size());
    workflow->steps.insert(workflow->steps.begin() + static_cast<std::ptrdiff_t>(at), *step);
    for (const auto& other : before.steps) {
        if (std::find(other.needs.begin(), other.needs.end(), removed) == other.needs.end()) continue;
        if (const auto now = named(other.id); now != workflow->steps.end() && std::find(now->needs.begin(), now->needs.end(), removed) == now->needs.end()) now->needs.push_back(removed);
    }
    endurance_workflow_index_ = static_cast<int>(workflow - endurance_workflows_.begin());
    save_endurance_workflow();
    rebuild_endurance_graph();
    select_endurance_step(removed);
    set_status("The step " + removed + " is back");
}

void App::layout_endurance_graph() {
    auto* workflow = current_endurance_workflow();
    if (!workflow || endurance_.busy()) return;
    std::map<std::string, int> levels;
    std::function<int(const EnduranceStep&)> level = [&](const EnduranceStep& step) {
        if (levels.count(step.id)) return levels[step.id];
        int result = 0;
        for (const auto& need : step.needs) {
            const auto found = std::find_if(workflow->steps.begin(), workflow->steps.end(), [&](const auto& other) { return other.id == need; });
            if (found != workflow->steps.end()) result = std::max(result, level(*found) + 1);
        }
        levels[step.id] = result;
        return result;
    };
    std::map<int, int> rows;
    for (auto& step : workflow->steps) {
        const int depth = level(step);
        step.x = 60.0f + depth * 250.0f;
        step.y = 70.0f + rows[depth]++ * 160.0f;
    }
    save_endurance_workflow();
    rebuild_endurance_graph();
    fit_endurance_graph();
}

void App::toggle_endurance_recurrence() {
    const auto panel = id("endurance.schedule");
    const bool open = Rwidget_get_visibility(panel) != R_VISIBLE;
    Rwidget_set_visibility(panel, open ? R_VISIBLE : R_COLLAPSED);
    if (open) {
        launch_lit_ = {};
        update_endurance_schedule_controls();
    }
}

namespace {
std::tm time_in(std::int64_t moment, const std::string& timezone) {
    const auto raw = static_cast<std::time_t>(moment);
    std::tm time{};
    if (timezone == "UTC") gmtime_r(&raw, &time); else localtime_r(&raw, &time);
    return time;
}

// Days between two dates of a calendar, whatever its clocks did in between.
int days_between(std::tm from, std::tm to) {
    for (auto* date : {&from, &to}) date->tm_hour = date->tm_min = date->tm_sec = 0;
    return static_cast<int>((timegm(&to) - timegm(&from)) / 86400);
}

std::string clock_words(const std::tm& time) {
    char text[8];
    std::strftime(text, sizeof(text), "%H:%M", &time);
    return text;
}

} // namespace

std::string launch_words(std::int64_t moment, std::int64_t now, const std::string& timezone) {
    const auto then = time_in(moment, timezone);
    const int days = days_between(time_in(now, timezone), then);
    char date[32];
    std::strftime(date, sizeof(date), days < 7 ? "%A" : "%a %d %b", &then);
    std::string out = days == 0 ? "today" : days == 1 ? "tomorrow" : date;
    out += " at " + clock_words(then) + (timezone == "UTC" ? " UTC" : "");
    const auto minutes = (moment - now + 59) / 60;
    if (minutes < 60) out += ", in " + std::to_string(minutes) + " min";
    else if (minutes < 48 * 60) out += ", in " + std::to_string(minutes / 60) + " h" + (minutes % 60 ? " " + std::to_string(minutes % 60) + " min" : "");
    else out += ", in " + std::to_string(minutes / 1440) + " days";
    return out;
}

// The fields take what the mission says; the one being typed in is left alone.
void App::update_endurance_schedule_controls() {
    auto* workflow = current_endurance_workflow();
    if (!workflow) return;
    const auto& recurrence = workflow->recurrence;
    const auto times = endurance_times(recurrence.expression);
    endurance_loading_schedule_ = true;
    const auto typed = Rwindow_get_focused_widget(window_);
    if (times.kind == EnduranceTimes::Kind::At && typed != id("endurance.schedule.time")) {
        char clock[8];
        std::snprintf(clock, sizeof(clock), "%02d:%02d", times.hour % 24, times.minute % 60);
        Rtext_input_set_text(id("endurance.schedule.time"), clock);
    }
    if (typed != id("endurance.schedule.cron")) Rtext_input_set_text(id("endurance.schedule.cron"), recurrence.expression.c_str());
    Rcheckbox_set_checked(id("endurance.schedule.enabled"), recurrence.enabled);
    endurance_loading_schedule_ = false;
    endurance_schedule_rule_ = times.kind == EnduranceTimes::Kind::Rule;
    show_endurance_schedule();
}

// What the schedule means: the sentence, the next launch and the week.
void App::show_endurance_schedule(const std::string& wrong) {
    auto* workflow = current_endurance_workflow();
    if (!workflow) return;
    const auto& recurrence = workflow->recurrence;
    const auto times = endurance_times(recurrence.expression);
    const bool hourly = times.kind == EnduranceTimes::Kind::Hourly, rule = endurance_schedule_rule_;
    controls::set_segment(id("endurance.schedule.kind.at"), !rule && !hourly);
    controls::set_segment(id("endurance.schedule.kind.hourly"), !rule && hourly);
    controls::set_segment(id("endurance.schedule.kind.rule"), rule);
    controls::set_segment(id("endurance.schedule.zone.local"), recurrence.timezone != "UTC");
    controls::set_segment(id("endurance.schedule.zone.utc"), recurrence.timezone == "UTC");
    controls::set_segment(id("endurance.schedule.overlap.skip"), recurrence.overlap != "queue");
    controls::set_segment(id("endurance.schedule.overlap.queue"), recurrence.overlap == "queue");
    controls::set_segment(id("endurance.schedule.missed.skip"), recurrence.missed_runs != "run_once");
    controls::set_segment(id("endurance.schedule.missed.once"), recurrence.missed_runs == "run_once");
    Rwidget_set_visibility(id("endurance.schedule.time"), rule || hourly ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("endurance.schedule.cron"), rule ? R_VISIBLE : R_COLLAPSED);

    const auto now = endurance_now();
    const auto today = time_in(now, recurrence.timezone);
    launch_week_ = {};
    launch_week_.on = recurrence.enabled;
    launch_week_.now = (static_cast<float>(today.tm_hour) + static_cast<float>(today.tm_min) / 60.0f) / 24.0f;
    endurance_schedule_shown_ = now / 60;
    std::int64_t next = 0;
    std::string problem = wrong;
    std::set<int> days;
    try {
        next = endurance_next_cron(recurrence.expression, now, recurrence.timezone);
        for (const auto launch : endurance_launches(recurrence.expression, now, now + 7 * 86400, recurrence.timezone, 400)) {
            const auto time = time_in(launch, recurrence.timezone);
            const int day = days_between(today, time);
            if (day > 6) break;
            days.insert(time.tm_wday);
            launch_week_.launches.push_back(static_cast<float>(day) + (static_cast<float>(time.tm_hour) + static_cast<float>(time.tm_min) / 60.0f) / 24.0f);
            launch_week_.times.push_back(clock_words(time));
        }
    } catch (const std::exception& error) { if (problem.empty()) problem = error.what(); }
    if (!rule) days = times.days;
    static const char* names[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char* whole[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    for (int i = 0; i < 7; ++i) {
        const auto button = id(("endurance.schedule.day." + std::to_string(i)).c_str());
        const int day = (today.tm_wday + i) % 7;
        Rbutton_set_text(button, i == 0 ? "Today" : names[day]);
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(static_cast<intptr_t>(day + 1)));
        controls::set_segment(button, days.count(day) > 0);
        Rwidget_set_accessible_role(button, R_ROLE_CHECKBOX);
        Rwidget_set_accessible_name(button, (std::string(whole[day]) + (i == 0 ? ", today" : "")).c_str());
        Rwidget_set_enabled(button, rule ? R_FALSE : R_TRUE);
        Rwidget_set_tooltip(button, (std::string(days.count(day) ? "Launches" : "Does not launch") + " on " + whole[day] + "s").c_str());
    }

    const auto words = endurance_times_words(times);
    auto inside = words;
    inside[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(inside[0])));
    Rlabel_set_text(id("endurance.schedule.words"), recurrence.enabled ? words.c_str() : "Only when you launch it");
    std::string line;
    if (!problem.empty()) line = problem;
    else if (recurrence.enabled) {
        line = "Next launch " + launch_words(next, now, recurrence.timezone) + ".";
        // Another Stellar (a `stellar-ide serve` on this workspace) fires the schedule meanwhile.
        if (!endurance_.scheduler() && scheduler_lock_) {
            const auto holder = scheduler_lock_->holder();
            line += " " + (holder.empty() ? std::string("Another Stellar") : holder) + " launches it.";
        }
        const auto gates = std::count_if(workflow->steps.begin(), workflow->steps.end(), [](const auto& step) { return step.type == "approval"; });
        if (gates) line += gates == 1 ? " It waits for your approval on the way." : " It waits for your approval " + std::to_string(gates) + " times on the way.";
    } else line = "Turn it on and it also launches " + inside + (recurrence.timezone == "UTC" ? " UTC" : "") + ".";
    Rlabel_set_text(id("endurance.schedule.next"), line.c_str());
    set_label_danger(id("endurance.schedule.next"), !problem.empty());
    if (problem.empty()) Rwidget_set_class(id("endurance.schedule.next"), "muted");
    schedule_word_ = recurrence.enabled ? "Scheduled" : "Schedule";
    // (an icon alone: one that is on is in the accent, and its tooltip says when it launches next)
    moving_icons_["endurance.recurrence.toggle"].accent = recurrence.enabled;
    Rwidget_set_tooltip(id("endurance.recurrence.toggle"), recurrence.enabled && next ? ("Scheduled · " + words + " · next " + launch_words(next, now, recurrence.timezone)).c_str() : "Schedule: when this mission launches itself");
    Rwidget_invalidate(id("endurance.schedule.week"));
}

// One of its choices. Each is kept at once: there is nothing to save, and what is not valid yet is said
// and waits.
bool App::endurance_schedule_action(const std::string& name, Rid sender) {
    const std::string prefix = "endurance.schedule.";
    if (name.rfind(prefix, 0) != 0) return false;
    auto* workflow = current_endurance_workflow();
    if (!workflow || endurance_loading_schedule_) return true;
    const auto what = name.substr(prefix.size());
    auto recurrence = workflow->recurrence;
    auto times = endurance_times(recurrence.expression);
    const auto clock = [&] {
        static const std::regex pattern("([01]?[0-9]|2[0-3]):([0-5][0-9])");
        const std::string said = Rtext_input_get_text(id("endurance.schedule.time"));
        if (!std::regex_match(said, pattern)) return false;
        std::sscanf(said.c_str(), "%d:%d", &times.hour, &times.minute);
        return true;
    };
    if (what == "enabled") recurrence.enabled = Rcheckbox_is_checked(id("endurance.schedule.enabled")) != 0;
    else if (what == "kind.rule") {
        endurance_schedule_rule_ = true;
        show_endurance_schedule();
        Rwidget_focus(id("endurance.schedule.cron"));
        return true;
    } else if (what == "kind.at" || what == "kind.hourly") {
        endurance_schedule_rule_ = false;
        times.kind = what == "kind.at" ? EnduranceTimes::Kind::At : EnduranceTimes::Kind::Hourly;
        if (what == "kind.at") clock();
        recurrence.expression = endurance_cron(times);
    } else if (what == "time" || what == "typed") {
        endurance_schedule_typed_ = true;
        // A time on its way to being one is not wrong yet.
        static const std::regex begun("[0-2]?[0-9]?:?[0-5]?[0-9]?");
        if (const std::string said = Rtext_input_get_text(id("endurance.schedule.time")); what == "typed" && !clock() && said.size() < 5 && std::regex_match(said, begun)) return show_endurance_schedule(), true;
        if (!clock()) return show_endurance_schedule("Write the time in 24 hours, as 09:00."), true;
        times.kind = EnduranceTimes::Kind::At;
        recurrence.expression = endurance_cron(times);
    } else if (what == "cron") {
        endurance_schedule_typed_ = true;
        recurrence.expression = Rtext_input_get_text(id("endurance.schedule.cron"));
    }
    else if (what == "day") {
        const int day = static_cast<int>(reinterpret_cast<intptr_t>(Rwidget_get_user_handle(sender))) - 1;
        if (day < 0 || day > 6 || endurance_schedule_rule_) return true;
        if (!times.days.erase(day)) times.days.insert(day);
        if (times.days.empty()) return show_endurance_schedule("It needs one day at least. Turn it off to launch it only yourself."), true;
        recurrence.expression = endurance_cron(times);
    } else if (what == "zone.local") recurrence.timezone = "local";
    else if (what == "zone.utc") recurrence.timezone = "UTC";
    else if (what == "overlap.skip") recurrence.overlap = "skip";
    else if (what == "overlap.queue") recurrence.overlap = "queue";
    else if (what == "missed.skip") recurrence.missed_runs = "skip";
    else if (what == "missed.once") recurrence.missed_runs = "run_once";
    else return false;

    auto changed = *workflow;
    changed.recurrence = recurrence;
    try { endurance_next_cron(recurrence.expression, endurance_now(), recurrence.timezone); }
    catch (const std::exception&) { return show_endurance_schedule("Five parts: minute, hour, day of the month, month, day of the week. For example 0 9 * * 1-5."), true; }
    if (const auto errors = endurance_validate(changed); !errors.empty()) {
        Rcheckbox_set_checked(id("endurance.schedule.enabled"), workflow->recurrence.enabled);
        return show_endurance_schedule(errors.front()), true;
    }
    workflow->recurrence = recurrence;
    try {
        save_endurance_workflow();
        endurance_.update_schedule(*workflow);
    } catch (const std::exception& error) { return show_endurance_schedule(std::string("It could not be saved: ") + error.what()), true; }
    if (what == "kind.at" || what == "kind.hourly") update_endurance_schedule_controls();
    else show_endurance_schedule();
    return true;
}

void App::start_endurance_run() {
    if (endurance_yaml_pending_ && !validate_endurance_yaml(true)) return;
    save_endurance_workflow();
    auto* workflow = current_endurance_workflow();
    if (!workflow) return;
    if (endurance_.busy()) {
        set_status("Land or stop the mission in flight before launching another");
        set_active_view(id("endurance.views"), 2);
        return;
    }
    std::string error;
    if (!endurance_.start(*workflow, Rtext_editor_get_text(id("endurance.input")), false, error)) {
        set_status(error);
        return;
    }
    endurance_run_index_ = 0;
    // The flight plan shows the run as it flies; Runs keeps its log.
    set_active_view(id("endurance.views"), 0);
    refresh_endurance_runs();
    set_status("Mission launched · " + workflow->name);
}

void App::stop_endurance_run() {
    endurance_.stop();
    refresh_endurance_runs();
    set_status("Mission stopped · resume is available");
}

void App::resume_endurance_run() {
    const auto* run = selected_endurance_run();
    if (!run) return;
    std::string error;
    if (!endurance_.resume(run->id, error)) {
        set_status(error);
        return;
    }
    set_active_view(id("endurance.views"), 2);
    refresh_endurance_runs();
    set_status("Mission resumed");
}

void App::approve_endurance_run(bool approved) {
    std::string error;
    if (!endurance_.approve(approved, error)) set_status(error);
    refresh_endurance_runs();
}

void App::open_endurance_run(int index) {
    if (index < 0 || index >= static_cast<int>(endurance_run_rows_.size())) return;
    endurance_run_index_ = index;
    refresh_endurance_run_details();
}

void App::refresh_endurance_runs() {
    const auto previous = selected_endurance_run() ? selected_endurance_run()->id : std::string();
    endurance_run_rows_.clear();
    Rlist_view_clear_items(id("endurance.run.list"));
    Rcombo_box_clear_items(id("endurance.run.select"));
    int selected = -1;
    for (const auto& run : endurance_.runs()) {
        endurance_run_rows_.push_back(run.id);
        if (run.id == previous) selected = static_cast<int>(endurance_run_rows_.size()) - 1;
        const auto end = run.finished_at > 0 ? run.finished_at : run.updated_at;
        Rlist_view_add_item(id("endurance.run.list"), (flight_name(run) + " \xC2\xB7 " + flight_state(run.status) +
            (end > run.created_at ? " \xC2\xB7 " + clock_text(end - run.created_at) : "") + " \xC2\xB7 " + short_text(run.workflow_name, 14)).c_str());
        Rcombo_box_add_item(id("endurance.run.select"), (run.id + " · " + run.status + " · " + short_text(run.workflow_name, 36)).c_str());
    }
    if (selected < 0 && endurance_.active_run()) {
        const auto found = std::find(endurance_run_rows_.begin(), endurance_run_rows_.end(), endurance_.active_run()->id);
        if (found != endurance_run_rows_.end()) selected = static_cast<int>(found - endurance_run_rows_.begin());
    }
    // Runs are listed newest first; with history and no selection, show the latest run rather than
    // the "No runs yet" placeholder beside a non-empty list.
    if (selected < 0 && !endurance_run_rows_.empty()) selected = 0;
    endurance_run_index_ = selected;
    Rlist_view_set_selected(id("endurance.run.list"), selected);
    Rcombo_box_set_selected(id("endurance.run.select"), selected);
    refresh_endurance_run_details();
}

void App::refresh_endurance_run_details() {
    if (!Rwidget_is_valid(id("endurance.run.steps"))) return;
    float center_x = 0.0f, center_y = 0.0f, center_width = 0.0f, center_height = 0.0f;
    Rwidget_get_rect(id("center.workspace"), &center_x, &center_y, &center_width, &center_height);
    const bool compact = center_width < 650.0f;
    // With no runs there is nothing to pick: the empty-state message takes the full width instead of
    // sitting beside an empty history column.
    const bool has_runs = !endurance_run_rows_.empty();
    Rwidget_set_visibility(id("endurance.run.history"), compact || !has_runs ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("endurance.run.select"), compact && has_runs ? R_VISIBLE : R_COLLAPSED);
    const auto* run = selected_endurance_run();
    Rwidget_set_visibility(id("endurance.run.header"), run ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("endurance.run.empty"), run ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("endurance.run.steps.scroll"), run ? R_VISIBLE : R_COLLAPSED);
    Rwidget_clear_children(id("endurance.run.steps"));
    if (!run) {
        Rlabel_set_text(id("endurance.run.title"), "No runs yet");
        Rlabel_set_text(id("endurance.run.subtitle"), "Launch this mission to see each step and its results here.");
        Rwidget_set_visibility(id("endurance.approval"), R_COLLAPSED);
        Rwidget_set_visibility(id("endurance.run.stop"), R_COLLAPSED);
        Rwidget_set_visibility(id("endurance.run.resume"), R_COLLAPSED);
        return;
    }
    // The header: which flight, how it ended, how far it got, how long, and its fuel (tokens, cost).
    std::uint64_t tokens = 0;
    double cost = 0.0;
    bool priced = false;
    int landed = 0;
    for (const auto& [step_id, result] : run->steps) {
        tokens += result.input_tokens + result.output_tokens;
        if (result.cost_usd >= 0.0) { cost += result.cost_usd; priced = true; }
        landed += result.status == "succeeded" ? 1 : 0;
    }
    const auto end = run->finished_at > 0 ? run->finished_at : (run->status == "running" || run->status == "waiting" ? endurance_now() : run->updated_at);
    char money[32];
    std::snprintf(money, sizeof(money), "$%.2f", cost);
    Rlabel_set_text(id("endurance.run.current.title"), (flight_name(*run) + " \xC2\xB7 " + flight_state(run->status)).c_str());
    Rlabel_set_text(id("endurance.run.current.subtitle"), (run->workflow_name + " \xC2\xB7 " + std::to_string(landed) + " of " + std::to_string(run->snapshot.steps.size()) +
        " waypoints \xC2\xB7 " + clock_text(end - run->created_at) + (tokens > 0 ? " \xC2\xB7 fuel " + (tokens >= 1000 ? std::to_string((tokens + 500) / 1000) + "k" : std::to_string(tokens)) + " tokens" : "") +
        (priced ? std::string(" \xC2\xB7 ") + money : "") + (run->scheduled ? " \xC2\xB7 scheduled" : "") + (run->error.empty() ? "" : " \xC2\xB7 " + run->error)).c_str());
    const bool active = endurance_.active_run() && endurance_.active_run()->id == run->id;
    Rwidget_set_visibility(id("endurance.approval"), active && run->status == "waiting" ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("endurance.run.stop"), active && (run->status == "running" || run->status == "waiting") ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("endurance.run.resume"), run->status == "failed" || run->status == "stopped" ? R_VISIBLE : R_COLLAPSED);

    const auto steps = id("endurance.run.steps");
    const auto accent = R_COLOR_ACCENT, line = R_COLOR_BORDER, danger = R_COLOR_DANGER, warning = R_COLOR_WARNING;
    auto caption = Rwidget_add_child(steps, Rlabel_create("Cargo hold \xC2\xB7 what this flight brought back, each from the waypoint that made it"));
    Rlabel_set_text_size(caption, 12);
    Rwidget_set_class(caption, "muted");

    // The cards, two to a row: a report, findings, changes, a cleared gate; a step that did not land says why.
    Rid row = R_INVALID_ID;
    int in_row = 0;
    const auto add_card = [&](const std::string& kind, const std::string& who, RColorRole edge) {
        if (in_row % 2 == 0) {
            row = Rwidget_add_child(steps, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 12);
        }
        ++in_row;
        auto card = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rslot_set_fill(card, 1);
        Rborder_set_corner_radius(card, 10.0f, 10.0f, 10.0f, 10.0f);
        Rborder_set_padding(card, 14.0f, 12.0f, 14.0f, 12.0f);
        Rborder_set_outline_role(card, 1.0f, edge, 1.0f);
        auto box = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(box, 8);
        auto top = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
        // (shown in sentence case, "Lost signal"; the kind itself stays the key the code compares)
        std::string shown = kind;
        for (size_t i = 1; i < shown.size(); ++i) shown[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(shown[i])));
        auto label = Rwidget_add_child(top, Rlabel_create(shown.c_str()));
        Rlabel_set_text_size(label, 12);
        Rslot_set_fill(label, 1);
        // (the kind in the card's colour when it has one, else the muted text colour)
        if (edge == line) Rwidget_set_class(label, "muted");
        else Rwidget_set_color_role(label, R_COLOR_TEXT, edge, 1.0f);
        auto from = Rwidget_add_child(top, Rlabel_create(who.c_str()));
        Rlabel_set_text_size(from, 12);
        Rwidget_set_class(from, "muted");
        return box;
    };
    const auto add_button = [&](Rid parent, const char* text, bool primary, RButtonClickedCallback clicked, const std::string& tag) {
        auto button = Rwidget_add_child(parent, controls::button(text, primary ? controls::Button::Primary : controls::Button::Secondary));
        Rwidget_set_name(button, tag.c_str());
        Rbutton_set_clicked_callback(button, clicked, this);
        return button;
    };
    for (const auto& step : run->snapshot.steps) {
        const auto& result = endurance_result(*run, step.id);
        const auto cargo = endurance_cargo(*run, step);
        const auto who = step.id + (step.type == "approval" ? std::string(" \xC2\xB7 human gate") : " \xC2\xB7 " + step.agent);
        if (result.status == "failed" || result.status == "blocked" || result.status == "stopped") {
            auto box = add_card(result.status == "failed" ? "LOST SIGNAL" : result.status == "blocked" ? "HELD BACK" : "STOPPED", who, result.status == "failed" ? danger : line);
            auto why = Rwidget_add_child(box, Rlabel_create(result.error.empty() ? "It did not run: a step before it did not land." : short_text(result.error, 400).c_str()));
            Rlabel_set_text_size(why, 12);
            Rlabel_set_wrap(why, R_TRUE);
            continue;
        }
        if (result.status == "waiting") {
            auto box = add_card("DOCKED", who, warning);
            auto why = Rwidget_add_child(box, Rlabel_create("The flight waits here for you. Approve it on the flight plan, or with Continue above."));
            Rlabel_set_text_size(why, 12);
            Rlabel_set_wrap(why, R_TRUE);
            continue;
        }
        if (cargo.first.empty()) continue;
        auto box = add_card(cargo.first, who, cargo.first == "CHANGES" ? accent : line);
        if (cargo.first == "GATE") {
            auto text = Rwidget_add_child(box, Rlabel_create("Cleared by you"));
            Rlabel_set_text_size(text, 12);
            continue;
        }
        if (cargo.first == "CHANGES") {
            const auto* checkpoint = result.checkpoint_id.empty() ? nullptr : checkpoint_store_.find(result.checkpoint_id);
            if (checkpoint && !checkpoint->changes.empty()) {
                size_t listed = 0;
                for (const auto& change : checkpoint->changes) {
                    if (listed++ == 6) {
                        auto more = Rwidget_add_child(box, Rlabel_create(("and " + std::to_string(checkpoint->changes.size() - 6) + " more").c_str()));
                        Rlabel_set_text_size(more, 12);
                        Rwidget_set_class(more, "muted");
                        break;
                    }
                    const char* sign = change.kind == CheckpointChangeKind::Added ? "+ " : change.kind == CheckpointChangeKind::Deleted ? "\xE2\x88\x92 " : "~ ";
                    auto file = Rwidget_add_child(box, Rlabel_create((sign + change.path).c_str()));
                    Rlabel_set_text_size(file, 12);
                    Rwidget_set_font(file, Rfont_get_monospace());
                    Rlabel_set_ellipsis(file, R_TRUE);
                }
            } else if (run->isolation == "worktree") {
                auto where = Rwidget_add_child(box, Rlabel_create("Made in the flight's worktree: review and apply it under Worktrees."));
                Rlabel_set_text_size(where, 12);
                Rlabel_set_wrap(where, R_TRUE);
            }
        }
        // Its words: the start of the step's answer, whole when opened.
        const auto key = run->id + "/" + step.id;
        const bool open = endurance_cargo_open_.count(key) > 0;
        if (!result.output.empty()) {
            auto text = Rwidget_add_child(box, Rlabel_create((open ? short_text(result.output, 20000) : short_text(result.output, 420)).c_str()));
            Rlabel_set_text_size(text, 12);
            Rlabel_set_markdown(text, R_TRUE);
            Rlabel_set_wrap(text, R_TRUE);
        }
        auto actions = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(actions, 8);
        if (cargo.first == "CHANGES" && !result.checkpoint_id.empty() && checkpoint_store_.find(result.checkpoint_id)) {
            add_button(actions, "Review changes", true, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const char* name = Rwidget_get_name(button);
                app.open_checkpoint(name ? name : "");
            }, result.checkpoint_id);
        }
        if (result.output.size() > 420) {
            add_button(actions, open ? "Fold" : (cargo.first == "FINDINGS" ? "Open findings" : cargo.first == "REPORT" ? "Open report" : "Open answer"), false, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const std::string tag = Rwidget_get_name(button) ? Rwidget_get_name(button) : "";
                if (!app.endurance_cargo_open_.erase(tag)) app.endurance_cargo_open_.insert(tag);
                app.refresh_endurance_run_details();
            }, key);
        }
    }
    // The knowledge the flight staged waits as its own cargo while it is unreviewed.
    if (proposal_ && proposal_->summary.find(run->workflow_name) != std::string::npos && run->status == "succeeded") {
        auto box = add_card("MEMORY", "whole flight", line);
        const auto notes = proposal_->edits.size(), memories = proposal_->graph.size();
        const auto staged = (notes ? std::to_string(notes) + (notes == 1 ? " note" : " notes") : std::string()) +
            (notes && memories ? ", " : "") + (memories ? std::to_string(memories) + (memories == 1 ? " memory" : " memories") : std::string());
        auto text = Rwidget_add_child(box, Rlabel_create(((staged.empty() ? std::string("Knowledge") : staged) + " staged for review").c_str()));
        Rlabel_set_text_size(text, 12);
        Rlabel_set_wrap(text, R_TRUE);
        auto actions = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
        add_button(actions, "Review knowledge", false, [](Rid, void* user) { static_cast<App*>(user)->open_proposal(); }, "memory");
    }
    if (in_row == 0) {
        auto none = Rwidget_add_child(steps, Rlabel_create(run->status == "running" ? "Nothing has landed yet: cargo appears here as each waypoint lands." : "This flight brought nothing back."));
        Rlabel_set_text_size(none, 12);
        Rwidget_set_class(none, "muted");
    }

    // The whole flight log, under the hold.
    auto heading = Rwidget_add_child(steps, Rlabel_create(("Flight log \xC2\xB7 " + std::to_string(run->log.size()) + (run->log.size() == 1 ? " line" : " lines")).c_str()));
    Rlabel_set_text_size(heading, 14);
    Rslot_set_padding(heading, 0.0f, 12.0f, 0.0f, 0.0f);
    auto log_rows = Rwidget_add_child(steps, Rwidget_create(R_WIDGET_VBOX));
    fill_endurance_log(log_rows, *run, "", active && (run->status == "running" || run->status == "waiting"));
}

// Takes the workspace's scheduler role when no other Stellar holds it; checked every few seconds,
// so a server that stops hands the schedule back to the app.
void App::claim_scheduler() {
    const auto now = std::chrono::steady_clock::now();
    if (now < next_scheduler_check_) return;
    next_scheduler_check_ = now + std::chrono::seconds(5);
    if (!scheduler_lock_) scheduler_lock_ = std::make_unique<SchedulerLock>(workspace_.root(), "Stellar desktop app");
    const bool was = endurance_.scheduler();
    endurance_.set_scheduler(scheduler_lock_->try_acquire());
    if (was != endurance_.scheduler()) refresh_endurance_workflows(endurance_workflow_index_);
}

void App::pump_endurance() {
    if (endurance_graph_sync_pending_) {
        endurance_graph_sync_pending_ = false;
        rebuild_endurance_graph();
    }
    if (endurance_yaml_pending_ && std::chrono::steady_clock::now() >= endurance_yaml_due_) {
        endurance_yaml_pending_ = false;
        validate_endurance_yaml(true);
    }
    claim_scheduler();
    endurance_.tick(endurance_workflows_);
    // A field left with something that is no time goes back to the last one that was.
    if (endurance_schedule_typed_ && Rwindow_get_focused_widget(window_) != id("endurance.schedule.cron") && Rwindow_get_focused_widget(window_) != id("endurance.schedule.time")) {
        endurance_schedule_typed_ = false;
        const bool rule = endurance_schedule_rule_;
        update_endurance_schedule_controls();
        if (rule && !endurance_schedule_rule_) {   // (a rule that happens to say days is still being looked at as one)
            endurance_schedule_rule_ = true;
            show_endurance_schedule();
        }
    }
    // "in 14 min" goes on while it is looked at.
    if (Rwidget_get_visibility(id("endurance.schedule")) == R_VISIBLE && Rwindow_get_focused_widget(window_) != id("endurance.schedule.cron") && Rwindow_get_focused_widget(window_) != id("endurance.schedule.time") && endurance_schedule_shown_ != endurance_now() / 60) show_endurance_schedule();
    // A flight in progress: its clocks move once a second.
    if (const auto* run = endurance_.active_run(); run && (run->status == "running" || run->status == "waiting")) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= endurance_clock_at_) {
            endurance_clock_at_ = now + std::chrono::seconds(1);
            refresh_endurance_node_states();
        }
    }
}

// What is done to a mission now and then, off the header: Schedule stays there, launching has its own button.
void App::open_mission_menu() {
    if (Rwidget_is_valid(mission_menu_)) Rwidget_destroy(mission_menu_);
    mission_menu_ = Rwidget_create(R_WIDGET_MENU);
    Rwidget_set_metric(mission_menu_, R_METRIC_ROW_HEIGHT, 28.0f);
    static constexpr const char* kItems[][2] = {{"New mission", "endurance.new"}, {"Duplicate this mission", "endurance.duplicate"}, {"Validate the steps", "endurance.validate"}};
    for (const auto& item : kItems) {
        const auto entry = Rmenu_add_item(mission_menu_, item[0]);
        Rwidget_set_user_handle(entry, const_cast<char*>(item[1]));
        Rmenu_item_set_clicked_callback(entry, [](Rid chosen, void* user) {
            auto& app = *static_cast<App*>(user);
            const std::string action = static_cast<const char*>(Rwidget_get_user_handle(chosen));
            app.encore_pending_.push_back([&app, action] { Raction_fire(action.c_str(), app.id("endurance.more")); });
        }, this);
    }
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    Rwidget_get_rect(id("endurance.more"), &x, &y, &w, &h);
    Rmenu_open(mission_menu_, window_, x, y + h + 4.0f);
}

} // namespace stellar
