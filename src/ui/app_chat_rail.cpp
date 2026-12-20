// The message rail: one tick per message of the chat, in a column held in the middle of the
// transcript's left edge. Your messages are the longer ticks. Hovering a tick shows who spoke, which
// message it is ("11 of 21") and its first lines; a click scrolls the transcript to it.
#include "app.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace stellar {
namespace {

constexpr int kRailMinimum = 3;  // fewer messages than this need no map

std::string preview_of(const char* text) {
    std::string value = text ? text : "";
    for (auto& c : value) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    // Markdown markers read as noise in a two-line preview.
    value.erase(std::remove_if(value.begin(), value.end(), [](char c) { return c == '#' || c == '*' || c == '`'; }), value.end());
    const auto start = value.find_first_not_of(' ');
    value = start == std::string::npos ? std::string() : value.substr(start);
    if (value.size() > 160) value = value.substr(0, 160) + "…";
    return value;
}

} // namespace

void App::note_rail_message(Rid card, Rid body, bool user) {
    rail_entries_.push_back({card, body, user});
    rail_dirty_ = true;
}

void App::refresh_chat_rail() {
    // A run's answer arrives in pieces: its preview is read again when the run ends.
    const bool running = lead_process_->running();
    if (running != rail_was_running_) {
        rail_was_running_ = running;
        rail_dirty_ = true;
    }
    // The rail stands in the margin just left of the reading column, wherever the column sits.
    {
        float ox = 0.0f, oy = 0.0f, ow = 0.0f, oh = 0.0f, cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
        Rwidget_get_rect(id("transcript.overlay"), &ox, &oy, &ow, &oh);
        Rwidget_get_rect(id("transcript"), &cx, &cy, &cw, &ch);
        // Its 26px ticks end 8px before the column's text: the rail belongs to the column it maps.
        const float left = std::max(10.0f, cx - ox - 34.0f);
        // Without a margin (the code pane is open beside the chat) it would lie on the words.
        const bool room = cw <= 0.0f || cx - ox >= 38.0f;
        if (room != rail_room_) {
            rail_room_ = room;
            rail_dirty_ = true;
        }
        if (cw > 0.0f && std::abs(left - rail_left_) > 0.5f) {
            rail_left_ = left;
            Rslot_set_padding(id("chat.rail"), left, 0.0f, 0.0f, 0.0f);
        }
    }
    if (rail_theme_ != theme_index_) {
        rail_theme_ = theme_index_;
        rail_dirty_ = true;
    }
    if (!rail_dirty_) return;
    rail_dirty_ = false;
    rail_entries_.erase(std::remove_if(rail_entries_.begin(), rail_entries_.end(),
        [](const RailEntry& entry) { return !Rwidget_is_valid(entry.card); }), rail_entries_.end());
    const auto rail = id("chat.rail");
    Rwidget_clear_children(rail);
    rail_ticks_.clear();
    show_rail_preview(-1);
    const bool shown = static_cast<int>(rail_entries_.size()) >= kRailMinimum && !encore_.on && rail_room_;
    Rwidget_set_visibility(rail, shown ? R_VISIBLE : R_COLLAPSED);
    if (!shown) return;
    // Ticks share at most 60% of the chat's height: a long chat packs them closer, down to 3px apart.
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
    Rwidget_get_rect(id("transcript.overlay"), &x, &y, &width, &height);
    const float room = (height > 0.0f ? height : 700.0f) * 0.6f;
    const float pitch = std::clamp(room / static_cast<float>(rail_entries_.size()), 3.0f, 10.0f);
    for (size_t i = 0; i < rail_entries_.size(); ++i) {
        const auto& entry = rail_entries_[i];
        const auto tick = Rwidget_add_child(rail, controls::button("", controls::Button::Flat));
        Rwidget_set_size(tick, 26.0f, pitch);
        Rwidget_set_metric(tick, R_METRIC_PADDING_X, 0.0f);
        Rwidget_set_metric(tick, R_METRIC_PADDING_Y, 0.0f);
        Rwidget_set_metric(tick, R_METRIC_CORNER_RADIUS, 2.0f);
        Rwidget_set_accessible_name(tick, ((entry.user ? std::string("Your message, ") : std::string("Answer, ")) +
            std::to_string(i + 1) + " of " + std::to_string(rail_entries_.size())).c_str());
        Rwidget_set_accessible_description(tick, "Scrolls the chat to this message");
        const auto line = Rwidget_add_child(tick, Rwidget_create(R_WIDGET_SEPARATOR));
        Rwidget_set_size(line, entry.user ? 18.0f : 11.0f, 1.5f);
        // Drawn in the text colour, not the Separator colour, which all but vanishes on light grounds.
        Rwidget_set_color_role(line, R_COLOR_SEPARATOR, R_COLOR_TEXT, entry.user ? 0.7f : 0.35f);
        Rwidget_set_hit_testable(line, R_FALSE);
        Rslot_set_halign(line, R_HALIGN_LEFT);
        Rslot_set_valign(line, R_VALIGN_CENTER);
        Rwidget_set_user_handle(tick, reinterpret_cast<void*>(static_cast<std::uintptr_t>(i)));
        Rbutton_set_clicked_callback(tick, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            if (at >= app.rail_entries_.size() || !Rwidget_is_valid(app.rail_entries_[at].card)) return;
            // Reading an earlier message: the transcript stops following the end until you scroll back down.
            app.transcript_following_ = false;
            Rwidget_scroll_into_view(app.rail_entries_[at].card);
        }, this);
        Rwidget_set_event_callback(tick, [](Rid button, const REvent* event, void* user) -> int {
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            const bool enter = event->type == R_EVENT_MOUSE_ENTER || event->type == R_EVENT_FOCUS_GAINED;
            const bool leave = event->type == R_EVENT_MOUSE_LEAVE || event->type == R_EVENT_FOCUS_LOST;
            // The tick under the pointer stands out (full strength, longer) so the rail reads as a way to move.
            if ((enter || leave) && at < static_cast<int>(app.rail_entries_.size()) && Rwidget_get_child_count(button) > 0) {
                const bool user_tick = app.rail_entries_[static_cast<size_t>(at)].user;
                const auto line = Rwidget_get_child(button, 0);
                Rwidget_set_color_role(line, R_COLOR_SEPARATOR, enter ? R_COLOR_ACCENT : R_COLOR_TEXT, enter ? 1.0f : user_tick ? 0.7f : 0.35f);
                Rwidget_set_size(line, enter ? 24.0f : user_tick ? 18.0f : 11.0f, enter ? 2.0f : 1.5f);
            }
            if (enter) app.show_rail_preview(at);
            else if (leave && app.rail_hovered_ == at) app.show_rail_preview(-1);
            return R_FALSE;
        }, this);
        rail_ticks_.push_back(tick);
    }
}

// The card beside the hovered tick: who, "n of N", then the message's first lines.
void App::show_rail_preview(int index) {
    const auto preview = id("chat.rail.preview");
    rail_hovered_ = index;
    if (index < 0 || index >= static_cast<int>(rail_entries_.size()) || index >= static_cast<int>(rail_ticks_.size())) {
        Rwidget_set_visibility(preview, R_COLLAPSED);
        return;
    }
    const auto& entry = rail_entries_[static_cast<size_t>(index)];
    Rlabel_set_text(id("chat.rail.preview.who"), entry.user ? "You" : lead_agent_.empty() ? "Lead" : lead_agent_.c_str());
    Rlabel_set_text(id("chat.rail.preview.count"),
        (std::to_string(index + 1) + " of " + std::to_string(rail_entries_.size())).c_str());
    const auto text = preview_of(Rwidget_is_valid(entry.body) ? Rlabel_get_text(entry.body) : nullptr);
    Rlabel_set_text(id("chat.rail.preview.text"), text.empty() ? "…" : text.c_str());
    float ox = 0.0f, oy = 0.0f, ow = 0.0f, oh = 0.0f, tx = 0.0f, ty = 0.0f, tw = 0.0f, th = 0.0f;
    Rwidget_get_rect(id("transcript.overlay"), &ox, &oy, &ow, &oh);
    Rwidget_get_rect(rail_ticks_[static_cast<size_t>(index)], &tx, &ty, &tw, &th);
    // Centred on the tick, beside the rail, inside the chat.
    const float card = 84.0f;
    const float top = std::clamp(ty - oy + th / 2.0f - card / 2.0f, 8.0f, std::max(8.0f, oh - card - 8.0f));
    Rslot_set_padding(preview, tx - ox + tw + 10.0f, top, 0.0f, 0.0f);
    Rwidget_set_visibility(preview, R_VISIBLE);
}

} // namespace stellar
