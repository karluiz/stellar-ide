// Light that means something. Every light on the working screen stands for something an agent is
// doing, or for something that waits for you, and goes out when that ends:
//   - behind the chat, the state of its run (chat.light);
//   - your prompt leaving the composer (the message grows out of where it was written);
//   - in the Files tree, the file an agent has in its hands, and in the open file the lines it
//     just wrote, warm and cooling down;
//   - the check that draws itself when work is complete: a landed run, a review with nothing left.
// Nothing is drawn on an idle window, and reduced motion keeps the meaning without the movement.
#include "living_light.hpp"

#include "app.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace stellar {
namespace {

using Clock = std::chrono::steady_clock;

constexpr float kHandFade = 2.6f;   // how long a file stays lit after the agent let go of it
constexpr float kWarmLines = 3.2f;  // how long new lines take to cool down

float since(Clock::time_point then) { return std::chrono::duration<float>(Clock::now() - then).count(); }
float ease(float t) { return 1.0f - std::pow(1.0f - std::clamp(t, 0.0f, 1.0f), 3.0f); }

} // namespace

void paint_check(RPainter* painter, float cx, float cy, float size, float t, const float* c, float opacity) {
    // The short stroke takes the first third, the long one the rest.
    const float u = size / 24.0f;
    const float ax = cx - 7.0f * u, ay = cy + 0.5f * u, bx = cx - 2.0f * u, by = cy + 5.5f * u, dx = cx + 7.5f * u, dy = cy - 5.0f * u;
    const float width = std::max(1.4f, 2.4f * u), first = std::clamp(t / 0.34f, 0.0f, 1.0f), second = std::clamp((t - 0.34f) / 0.66f, 0.0f, 1.0f);
    if (first > 0.0f) Rdraw_line(painter, ax, ay, ax + (bx - ax) * first, ay + (by - ay) * first, width, c[0], c[1], c[2], c[3] * opacity);
    if (second > 0.0f) Rdraw_line(painter, bx, by, bx + (dx - bx) * second, by + (dy - by) * second, width, c[0], c[1], c[2], c[3] * opacity);
}

void paint_cross(RPainter* painter, float cx, float cy, float size, float t, const float* c, float opacity) {
    const float u = size / 24.0f, a = 5.5f * u, width = std::max(1.4f, 2.4f * u);
    const float first = std::clamp(t / 0.5f, 0.0f, 1.0f), second = std::clamp((t - 0.5f) / 0.5f, 0.0f, 1.0f);
    if (first > 0.0f) Rdraw_line(painter, cx - a, cy - a, cx - a + 2.0f * a * first, cy - a + 2.0f * a * first, width, c[0], c[1], c[2], c[3] * opacity);
    if (second > 0.0f) Rdraw_line(painter, cx + a, cy - a, cx + a - 2.0f * a * second, cy - a + 2.0f * a * second, width, c[0], c[1], c[2], c[3] * opacity);
}

std::vector<std::pair<int, int>> changed_lines(const std::string& before, const std::string& after) {
    std::vector<std::pair<int, int>> lines;
    const auto diff = Rdiff_view_create();
    Rdiff_view_set_texts(diff, before.c_str(), after.c_str());
    for (int i = 0; i < Rdiff_view_get_change_count(diff); ++i) {
        int left = 0, left_count = 0, right = 0, right_count = 0;
        if (Rdiff_view_get_change(diff, i, &left, &left_count, &right, &right_count)) lines.emplace_back(right, right_count);
    }
    Rwidget_destroy(diff);
    return lines;
}

// The glyph of a button that folds a panel is a small picture of it: the column filled while the
// panel is open, down to a thin edge while it is folded, and on its way between the two meanwhile.
namespace {
struct FoldButton { const char* button; const char* glyph; const char* panel; const char* what; const char* keys; };
constexpr FoldButton kFolds[] = {
    {"sidebar.left", "sidebar.left.glyph", "left.sidebar", "navigation", " (Ctrl+B)"},
    {"files.column.toggle", "files.column.glyph", "files.column", "the file tree", ""},
    {"agents.column.toggle", "agents.column.glyph", "agents.column", "the agent list", ""},
};
} // namespace

void App::refresh_fold_buttons() {
    for (size_t i = 0; i < std::size(kFolds); ++i) {
        const auto& fold = kFolds[i];
        auto& state = folds_[i];
        const bool open = Rwidget_get_visibility(id(fold.panel)) == R_VISIBLE;
        if (state.known && state.open == open) continue;
        if (const auto edge = id((std::string(fold.panel) + ".edge").c_str()); Rwidget_is_valid(edge)) Rwidget_set_visibility(edge, open ? R_VISIBLE : R_COLLAPSED);
        // (the first look, as the window opens, is not a change)
        state.turned = state.known ? Clock::now() : Clock::time_point{};
        const bool folded_now = state.known && !open;
        state.known = true;
        state.open = open;
        const auto words = std::string(open ? "Fold " : "Show ") + fold.what;
        Rwidget_set_tooltip(id(fold.button), (words + fold.keys).c_str());
        Rwidget_set_accessible_name(id(fold.button), words.c_str());
        Rwidget_invalidate(id(fold.glyph));
        // An opening panel slides in by itself (Appear); a folded one is gone, so what takes its
        // room makes the move: it comes over from the right.
        if (folded_now && !Raccessibility_get_reduce_motion()) {
            const auto row = Rwidget_get_parent(id(fold.panel));
            for (int child = 0; child < Rwidget_get_child_count(row); ++child) {
                const auto beside = Rwidget_get_child(row, child);
                if (beside != id(fold.panel) && beside != id("right.sidebar") && Rwidget_get_visibility(beside) == R_VISIBLE) Rwidget_play_transition(beside, R_TRANSITION_SLIDE_LEFT, 0.0f);
            }
        }
    }
}

void App::setup_fold_buttons() {
    for (size_t i = 0; i < std::size(kFolds); ++i) {
        Rcustom_set_paint_callback(id(kFolds[i].glyph), [](Rid widget, RPainter* painter, float width, float, void* user) {
            const auto& state = *static_cast<FoldState*>(user);
            float c[4];
            Rwidget_get_color(widget, R_COLOR_TEXT, &c[0], &c[1], &c[2], &c[3]);
            const float t = Raccessibility_get_reduce_motion() ? 1.0f : std::clamp(since(state.turned) / 0.28f, 0.0f, 1.0f);
            const float open = state.open ? ease(t) : 1.0f - ease(t);
            const float u = width / 24.0f, line = 1.8f * u;
            const float edge = (6.2f + 4.0f * open) * u;   // where the column ends
            Rdraw_rect(painter, 3.4f * u, 3.4f * u, std::max(0.0f, edge - 3.4f * u), 17.2f * u, 2.0f * u, c[0], c[1], c[2], c[3] * 0.45f * open);
            Rdraw_rect_outline(painter, 2.1f * u, 2.1f * u, 19.8f * u, 19.8f * u, 3.2f * u, line, c[0], c[1], c[2], c[3]);
            Rdraw_line(painter, edge, 3.6f * u, edge, 20.4f * u, line, c[0], c[1], c[2], c[3]);
            if (t < 1.0f) Rwindow_request_redraw(Rwidget_get_window(widget));
        }, &folds_[i]);
    }
}

void App::setup_light() {
    auto shader = catalog_.directory().parent_path() / "shaders" / "light.spv";
#ifdef STELLAR_IDE_BUILD_LIGHT_SHADER
    if (std::filesystem::exists(STELLAR_IDE_BUILD_LIGHT_SHADER)) shader = STELLAR_IDE_BUILD_LIGHT_SHADER;
#endif
    if (std::filesystem::exists(shader)) light_shader_ = Rshader_create_from_file(shader.c_str(), 0);
    Rcustom_set_paint_callback(id("chat.light"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_chat_light(widget, painter, width, height);
    }, this);
    Rcustom_set_paint_callback(id("files.hands"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_file_hands(widget, painter, width, height);
    }, this);
    Rcustom_set_paint_callback(id("code.glow"), [](Rid widget, RPainter* painter, float, float, void* user) {
        static_cast<App*>(user)->paint_warm_lines(widget, painter);
    }, this);
    Rcustom_set_paint_callback(id("review.done.check"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        float c[4];
        Rwidget_get_color(widget, R_COLOR_SUCCESS, &c[0], &c[1], &c[2], &c[3]);
        const bool still = Raccessibility_get_reduce_motion();
        const float t = still ? 1.0f : (since(app.review_done_at_) - 0.18f) / 0.5f;
        paint_check(painter, width * 0.5f, height * 0.5f, std::min(width, height), ease(t), c);
        if (t < 1.0f) Rwindow_request_redraw(Rwidget_get_window(widget));
    }, this);
}

// Something in this chat now waits for the person: changes to review, or a question.
void App::light_waits() {
    light_thread_ = current_thread_id_;
    light_waiting_ = true;
}

// Once a frame: what the light stands for, and the message that still has to leave the composer.
void App::pump_light() {
    refresh_fold_buttons();
    const bool working = lead_process_->running();
    if (light_waiting_) {
        const char* words = Rtext_editor_get_text(id("composer"));
        // It is answered by a new run, by beginning to write, by going to Review, or by leaving the chat.
        if (working || light_thread_ != current_thread_id_ || (words && *words) || active_view(id("center.tabs")) == kReviewTabIndex) light_waiting_ = false;
    }
    const int role = working ? R_COLOR_ACCENT : light_waiting_ ? R_COLOR_WARNING : 0;
    if (role != light_role_) {
        // From one colour to another through the dark: the old one goes out first.
        light_from_ = light_level();
        light_turned_ = Clock::now();
        light_past_role_ = light_role_ ? light_role_ : light_past_role_;
        light_role_ = role;
        Rwindow_request_redraw(window_);
    }
    if (Rwidget_is_valid(flying_prompt_)) {
        float x = 0, y = 0, w = 0, h = 0, cx = 0, cy = 0, cw = 0, ch = 0;
        Rwidget_get_rect(flying_prompt_, &x, &y, &w, &h);
        Rwidget_get_rect(id("composer"), &cx, &cy, &cw, &ch);
        if (w > 1.0f && h > 1.0f) {
            // The message grows out of the place where it was written.
            Rwidget_set_opacity(flying_prompt_, 1.0f);
            Rwidget_set_transition_origin(flying_prompt_, (cx + 40.0f - x) / w, (cy + ch * 0.5f - y) / h);
            Rwidget_play_transition(flying_prompt_, R_TRANSITION_ZOOM, 0.0f);
            flying_prompt_ = R_INVALID_ID;
        }
        Rwindow_request_redraw(window_);
    }
}

// The message just sent: hidden until its place is known, for a frame or two.
void App::fly_prompt(Rid body) {
    if (Raccessibility_get_reduce_motion() || encore_.on) return;
    auto card = body;
    const auto transcript = id("transcript");
    while (Rwidget_is_valid(card) && Rwidget_get_parent(card) != transcript) card = Rwidget_get_parent(card);
    if (!Rwidget_is_valid(card)) return;
    Rwidget_set_transition(card, R_TRANSITION_NONE, 0.0f);
    Rwidget_set_opacity(card, 0.004f);   // (at 0 its text would come back faint for a frame)
    flying_prompt_ = card;
}

// 0 to 1: how much of the present light shows. It takes 0.9 s to come and to go.
float App::light_level() const {
    const float t = Raccessibility_get_reduce_motion() ? 1.0f : since(light_turned_) / 0.9f;
    return light_role_ ? ease(t) : light_from_ * (1.0f - ease(t));
}

void App::paint_chat_light(Rid widget, RPainter* painter, float, float) {
    const int role = light_role_ ? light_role_ : light_past_role_;
    const float level = light_level();
    if (!role || level < 0.004f) return;
    float c[4], x = 0, y = 0, w = 0, h = 0, ox = 0, oy = 0, ow = 0, oh = 0, ground[4];
    Rwidget_get_color(widget, static_cast<RColorRole>(role), &c[0], &c[1], &c[2], &c[3]);
    Rwidget_get_color(widget, R_COLOR_WINDOW, &ground[0], &ground[1], &ground[2], &ground[3]);
    Rwidget_get_rect(id("composer.stage"), &x, &y, &w, &h);
    Rwidget_get_rect(widget, &ox, &oy, &ow, &oh);
    if (w < 1.0f) return;
    x -= ox;
    y -= oy;
    const bool still = Raccessibility_get_reduce_motion();
    // It breathes only while something works, on the frames the run already draws.
    const double now = std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
    const float breath = light_role_ == R_COLOR_ACCENT && !still ? 0.86f + 0.14f * static_cast<float>(std::sin(now * 1.5)) : 1.0f;
    const bool light_theme = ground[0] + ground[1] + ground[2] > 1.5f;
    const float strength = level * breath * (light_theme ? 0.8f : 1.0f);
    if (Rshader_is_valid(light_shader_)) {
        RShaderLook look;
        Rshader_look_init(&look);
        const float from = std::max(0.0f, y - 420.0f);
        for (int i = 0; i < 3; ++i) look.color[i] = c[i];
        look.color[3] = (light_role_ == R_COLOR_ACCENT ? 0.18f : 0.14f) * strength;
        look.color2[0] = 0.0f;
        const float tall = std::max(1.0f, oh - from);
        look.color2[1] = std::min(1.0f, tall / 2048.0f);
        look.params[0] = x / ow;
        look.params[1] = (y - from) / tall;
        look.params[2] = w / ow;
        look.params[3] = h / tall;
        look.animate = R_FALSE;
        look.pointer = R_FALSE;
        Rdraw_shader(painter, light_shader_, 0.0f, from, ow, oh - from, &look);
    }
    if (!still && since(light_turned_) < 0.92f) Rwindow_request_redraw(Rwidget_get_window(widget));
}

void App::paint_running_light(RPainter* painter, float x, float y, float width, float height, float radius, float reach, const float* c, float strength) {
    if (!Rshader_is_valid(light_shader_) || width <= 0.0f) return;
    RShaderLook look;
    Rshader_look_init(&look);
    for (int i = 0; i < 3; ++i) look.color[i] = c[i];
    look.color[3] = strength;
    look.color2[0] = 1.0f;
    look.params[0] = reach;
    look.radius = radius;
    look.animate = R_FALSE;
    look.pointer = R_FALSE;
    Rdraw_shader(painter, light_shader_, x, y, width, height, &look);
}

// A tool of any chat's run in this workspace took a file, or finished with it.
void App::follow_hands(const ClaudeEvent& event) {
    if (event.kind == EventKind::RunFinished) {
        for (auto& hand : hands_) if (hand.held) { hand.held = false; hand.let_go = Clock::now(); }
        Rwidget_invalidate(id("files.hands"));
        return;
    }
    if (event.kind == EventKind::ToolFinished) {
        for (auto& hand : hands_) if (hand.tool == event.tool_id && hand.held) { hand.held = false; hand.let_go = Clock::now(); }
        Rwidget_invalidate(id("files.hands"));
        open_file_written();
        return;
    }
    if (event.kind != EventKind::ToolStarted || event.detail.empty() || event.detail.size() > 400 || event.detail.find('\n') != std::string::npos) return;
    const std::filesystem::path said(event.detail);
    const auto path = (said.is_absolute() ? said : workspace_.root() / said).lexically_normal();
    const auto relative = path.lexically_relative(workspace_.root().lexically_normal());
    if (relative.empty() || *relative.begin() == "..") return;
    std::error_code error;
    auto name = event.name;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const bool writes = name.find("write") != std::string::npos || name.find("edit") != std::string::npos || name.find("patch") != std::string::npos;
    if (!writes && !std::filesystem::is_regular_file(path, error)) return;   // a search, a folder, a command
    hands_.erase(std::remove_if(hands_.begin(), hands_.end(), [&](const auto& hand) {
        return hand.path == path || (!hand.held && since(hand.let_go) > kHandFade);
    }), hands_.end());
    hands_.push_back({path, event.tool_id, writes, true, Clock::now(), {}});
    Rwidget_invalidate(id("files.hands"));
}

// The row of a file in someone's hands is lit, hollow while it is read and filled while it is
// written; a file inside a folded folder lights the folder.
void App::paint_file_hands(Rid widget, RPainter* painter, float width, float height) {
    if (hands_.empty()) return;
    const bool still = Raccessibility_get_reduce_motion();
    const auto tree = id("workspace.files");
    float c[4], ox = 0, oy = 0;
    Rwidget_get_color(widget, R_COLOR_ACCENT, &c[0], &c[1], &c[2], &c[3]);
    Rwidget_get_rect(widget, &ox, &oy, nullptr, nullptr);
    bool moving = false;
    Rdraw_push_clip_rect(painter, 0.0f, 0.0f, width, height);
    for (const auto& hand : hands_) {
        const float arrive = still ? 1.0f : ease(since(hand.taken) / 0.28f);
        // A quick read is still seen: it is held for half a second at least.
        const float gone = hand.held ? 0.0f : std::min(since(hand.let_go), since(hand.taken) - 0.5f);
        const float level = hand.held || gone <= 0.0f ? arrive : still ? 0.0f : arrive * std::pow(std::max(0.0f, 1.0f - gone / kHandFade), 1.6f);
        if (arrive < 1.0f || (!hand.held && level > 0.0f)) moving = true;
        if (level <= 0.004f) continue;
        float x = 0, y = 0, w = 0, h = 0;
        bool found = false;
        for (auto at = hand.path; !found && at.has_relative_path(); at = at.parent_path()) {
            const auto node = std::find_if(file_tree_nodes_.begin(), file_tree_nodes_.end(), [&](const auto& item) { return item.path.lexically_normal() == at; });
            if (node != file_tree_nodes_.end() && Rtree_item_is_valid(node->item)) {
                if (!Rtree_view_get_item_rect(tree, node->item, &x, &y, &w, &h) && h <= 0.0f) continue;   // folded away: its folder
                found = true;
            }
            if (at == workspace_.root()) break;
        }
        if (!found || h <= 0.0f) continue;
        x -= ox;
        y -= oy;
        if (hand.writes) {
            paint_running_light(painter, x + 2.0f, y + 1.0f, w - 4.0f, h - 2.0f, 8.0f, 0.3f + 0.75f * arrive, c, 0.42f * level);
            Rdraw_rect(painter, x + 2.0f, y + 5.0f, 2.0f, h - 10.0f, 1.0f, c[0], c[1], c[2], level);
        } else {
            Rdraw_rect(painter, x + 2.0f, y + 1.0f, w - 4.0f, h - 2.0f, 8.0f, c[0], c[1], c[2], 0.07f * level);
            Rdraw_rect_outline(painter, x + 2.0f, y + 1.0f, w - 4.0f, h - 2.0f, 8.0f, 1.0f, c[0], c[1], c[2], 0.55f * level);
        }
    }
    Rdraw_pop_clip_rect(painter);
    if (moving && !still) Rwindow_request_redraw(Rwidget_get_window(widget));
}

// An agent wrote the file that is open here: the editor shows it as it is now, at the same place,
// and the new lines are warm for a moment. Unsaved words of the person are never replaced.
void App::open_file_written() {
    if (current_code_path_.empty() || current_code_modified_ || code_kind_ == CodeKind::Image) return;
    std::error_code error;
    const auto size = std::filesystem::file_size(current_code_path_, error);
    if (error || size > 2 * 1024 * 1024) return;
    std::string now;
    try { now = read_file(current_code_path_); } catch (const std::exception&) { return; }
    const auto editor = id("code.editor");
    const char* text = Rtext_editor_get_text(editor);
    const std::string before = text ? text : "";
    if (now == before || now.find('\0') != std::string::npos) return;
    int line = 0, column = 0;
    Rtext_editor_get_cursor(editor, &line, &column);
    float x = 0, y = 0, w = 0, h = 0;
    Rwidget_get_rect(editor, &x, &y, &w, &h);
    const int top = h > 1.0f ? Rtext_editor_get_line_at(editor, x + w * 0.5f, y + 14.0f, nullptr) : -1;
    loading_code_ = true;
    Rtext_editor_set_text(editor, now.c_str());
    Rtext_editor_set_cursor(editor, line, column);
    loading_code_ = false;
    if (top >= 0) Rtext_editor_scroll_to_line(editor, top);
    if (code_preview_) show_code_editor(true);
    code_origins_dirty_ = true;
    warm_lines_ = changed_lines(before, now);
    warm_at_ = Clock::now();
    Rwindow_request_redraw(window_);
}

void App::paint_warm_lines(Rid widget, RPainter* painter) {
    if (warm_lines_.empty()) return;
    const float age = since(warm_at_);
    const auto editor = id("code.editor");
    if (age > kWarmLines || Raccessibility_get_reduce_motion() || active_view(id("center.tabs")) != 1 || Rwidget_get_visibility(editor) != R_VISIBLE) {
        if (age > kWarmLines) warm_lines_.clear();
        return;
    }
    float c[4], ox = 0, oy = 0, ex = 0, ey = 0, ew = 0, eh = 0;
    Rwidget_get_color(Rwindow_get_content(window_), R_COLOR_ACCENT, &c[0], &c[1], &c[2], &c[3]);
    Rwidget_get_rect(widget, &ox, &oy, nullptr, nullptr);
    Rwidget_get_rect(editor, &ex, &ey, &ew, &eh);
    ex -= ox;
    ey -= oy;
    const float warmth = std::pow(1.0f - age / kWarmLines, 1.8f);
    Rdraw_push_clip_rect(painter, ex + 1.0f, ey + 1.0f, ew - 2.0f, eh - 2.0f);
    for (const auto& [first, count] : warm_lines_) {
        for (int line = first - 1; line < first - 1 + std::min(count, 400); ++line) {
            float x = 0, y = 0, w = 0, h = 0;
            if (!Rtext_editor_get_position_rect(editor, line, 0, &x, &y, &w, &h)) continue;
            x -= ox;
            y -= oy;
            // The line is lit from its start: the light runs out to the right as it arrives.
            paint_running_light(painter, x - 6.0f, y, ex + ew - x + 6.0f, h, 0.0f, ease(age / 0.55f), c, 0.40f * warmth);
        }
    }
    Rdraw_pop_clip_rect(painter);
    Rwindow_request_redraw(window_);
}

// The last change of a task is kept.
void App::celebrate_review() {
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    // Nothing to celebrate while a check fails: the head says so, with Fix it beside it.
    if (!checkpoint || prove(checkpoint->checks).failing >= 0) return;
    int added = 0, removed = 0;
    for (const auto& change : checkpoint->changes) {
        const auto counts = review_counts_[change.path];
        added += counts.first;
        removed += counts.second;
    }
    auto detail = std::to_string(checkpoint->changes.size()) + (checkpoint->changes.size() == 1 ? " file" : " files") + " · +" + std::to_string(added) + " −" + std::to_string(removed);
    if (!checkpoint->comments.empty()) detail += " · your comments are waiting to be sent";
    Rlabel_set_text(id("review.done.detail"), detail.c_str());
    review_done_at_ = Clock::now();
    Rwidget_set_visibility(id("review.done"), R_VISIBLE);
    if (Rtimer_is_valid(review_done_timer_)) Rtimer_destroy(review_done_timer_);
    review_done_timer_ = Rtimer_create(3.0, R_FALSE, [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        app.review_done_timer_ = R_INVALID_ID;
        Rwidget_set_visibility(app.id("review.done"), R_COLLAPSED);
    }, this);
}

} // namespace stellar
