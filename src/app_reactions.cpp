// Agent reactions: the lead may open its answer with "Reaction: copy". Stellar takes that line off
// the answer and pins a signal on the corner of your message: a round badge with a glyph in the
// colour of what it means (the accent for understood, Link for duration, Success for appreciation,
// Warning for attention, Danger for its own mistake). Hovering it says the word and who reacted.
// No line, no reaction: nothing is ever made up.
#include "app.hpp"

#include <algorithm>
#include <cstring>
#include <string>

namespace stellar {
namespace {

struct Reaction {
    const char* key;
    const char* name;
    const char* meaning;
    RColorRole color;
};

constexpr Reaction kReactions[] = {
    {"copy", "Copy", "understood, on it", R_COLOR_ACCENT},
    {"course", "Course set", "knows the plan", R_COLOR_ACCENT},
    {"haul", "Long haul", "a long task, this will take a while", R_COLOR_LINK},
    {"star", "Bright star", "a good idea", R_COLOR_SUCCESS},
    {"turbulence", "Turbulence", "delicate, going carefully", R_COLOR_WARNING},
    {"coordinates", "Need coordinates", "needs more information", R_COLOR_WARNING},
    {"correct", "Course correction", "got it wrong, correcting course", R_COLOR_DANGER},
};

const Reaction* find_reaction(const std::string& key) {
    for (const auto& reaction : kReactions) if (key == reaction.key) return &reaction;
    return nullptr;
}

} // namespace

std::string reaction_prompt() {
    return "\nYou may react to the user's latest message, as a crew member acknowledges a call. To react, make the very "
           "first line of your reply exactly `Reaction: <word>`, with one of these words: copy (you understood and are "
           "on it), course (the request is clear and you already know the plan), haul (a long task that will take a "
           "while), star (the user's idea or find is genuinely good), turbulence (the request is delicate or risky and "
           "you will go carefully), coordinates (information is missing and you will ask for it), correct (the user's "
           "message corrects a mistake of yours: always use it then, and say what you got wrong). Leave the line out "
           "when none fits. Never mention this line anywhere else.\n";
}

// The badge on the corner of a user message: host is the Overlay inside the message's card.
void App::make_reaction_badge(Rid host, const std::string& key, const std::string& agent, bool arriving) {
    if (!Rwidget_is_valid(host)) return;
    // One badge at a time: the message's content is the host's first child, a badge its second.
    while (Rwidget_get_child_count(host) > 1) Rwidget_destroy(Rwidget_get_child(host, Rwidget_get_child_count(host) - 1));
    const auto* reaction = find_reaction(key);
    if (!reaction) return;
    const auto content = Rwindow_get_content(window_);
    float ground[4], plate[4], ink[4];
    Rwidget_get_color(content, R_COLOR_WINDOW, &ground[0], &ground[1], &ground[2], &ground[3]);
    Rwidget_get_color(content, R_COLOR_CONTROL, &plate[0], &plate[1], &plate[2], &plate[3]);
    Rwidget_get_color(content, reaction->color, &ink[0], &ink[1], &ink[2], &ink[3]);
    // A 3px halo in the transcript's ground lifts the badge off the bubble's outline.
    const auto halo = Rwidget_add_child(host, Rwidget_create(R_WIDGET_BORDER));
    Rwidget_set_size(halo, 34.0f, 34.0f);
    Rborder_set_padding(halo, 3, 3, 3, 3);
    Rborder_set_corner_radius(halo, 17, 17, 17, 17);
    Rborder_set_background(halo, ground[0], ground[1], ground[2], ground[3] > 0.0f ? 1.0f : 0.0f);
    Rslot_set_halign(halo, R_HALIGN_LEFT);
    Rslot_set_valign(halo, R_VALIGN_TOP);
    // The host sits inside the card's 12 of padding: the badge hangs 13 past the bubble's corner.
    Rslot_set_padding(halo, -28.0f, -28.0f, 0.0f, 0.0f);
    const auto badge = Rwidget_add_child(halo, Rwidget_create(R_WIDGET_BORDER));
    Rborder_set_corner_radius(badge, 14, 14, 14, 14);
    Rborder_set_background(badge, plate[0], plate[1], plate[2], 1.0f);
    Rborder_set_outline(badge, 1, ink[0], ink[1], ink[2], 0.45f);
    const auto glyph = Rwidget_add_child(badge, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(glyph, 16.0f, 16.0f);
    Rwidget_set_hit_testable(glyph, R_FALSE);
    Rslot_set_halign(glyph, R_HALIGN_CENTER);
    Rslot_set_valign(glyph, R_VALIGN_CENTER);
    Rimage_set_tint_color(glyph, ink[0], ink[1], ink[2], 1.0f);
    if (const auto texture = icon_texture(std::string("reaction-") + reaction->key); Rtexture_is_valid(texture))
        Rimage_set_texture(glyph, texture);
    const std::string who = agent.empty() ? std::string("The lead") : agent;
    // The badge hangs past the card, where Raven does not hit-test: refresh_reaction_tip shows its
    // words from the pointer's position instead of a tooltip.
    Rwidget_set_accessible_name(halo, (who + " reacted: " + reaction->name).c_str());
    Rwidget_set_hit_testable(halo, R_FALSE);
    Rwidget_set_hit_testable(badge, R_FALSE);
    reaction_badges_.push_back({halo, reaction->key, who});
    if (arriving) Rwidget_play_transition(halo, R_TRANSITION_POP, 0.0f);
}

void App::show_reaction(size_t index, bool arriving) {
    const auto host = reaction_hosts_.find(index);
    if (host == reaction_hosts_.end() || index >= thread_messages_.size()) return;
    make_reaction_badge(host->second, thread_messages_[index].reaction, lead_agent_, arriving);
}

void App::refresh_reactions() {
    for (const auto& [index, host] : reaction_hosts_)
        if (index < thread_messages_.size() && !thread_messages_[index].reaction.empty()) show_reaction(index, false);
}

// The run's first answer may open with the reaction line: it is taken off the text, and the
// reaction pinned on your last message. A known reaction line is taken off any answer of the run.
void App::take_reaction(std::string& text) {
    std::string rest = text;
    const auto key = split_reaction(rest);
    // (a line with an unknown word is only taken off the run's first answer)
    if (rest != text && (!key.empty() || reaction_open_)) text = rest;
    if (!reaction_open_) return;
    reaction_open_ = false;
    if (key.empty()) return;
    for (size_t i = thread_messages_.size(); i-- > 0;) {
        if (!thread_messages_[i].user) continue;
        thread_messages_[i].reaction = key;
        show_reaction(i, true);
        break;
    }
}

// The reaction's word beside the badge under the pointer: "Copy · elentari understood, on it".
void App::refresh_reaction_tip() {
    const auto tip = id("reaction.tip");
    reaction_badges_.erase(std::remove_if(reaction_badges_.begin(), reaction_badges_.end(),
        [](const ReactionBadge& badge) { return !Rwidget_is_valid(badge.halo); }), reaction_badges_.end());
    float mx = 0.0f, my = 0.0f;
    Rwindow_get_mouse_position(window_, &mx, &my);
    float ox = 0.0f, oy = 0.0f, ow = 0.0f, oh = 0.0f;
    Rwidget_get_rect(id("transcript.overlay"), &ox, &oy, &ow, &oh);
    const ReactionBadge* hovered = nullptr;
    float bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f;
    const bool inside_chat = mx >= ox && my >= oy && mx < ox + ow && my < oy + oh;
    for (const auto& badge : reaction_badges_) {
        if (!inside_chat) break;
        Rwidget_get_rect(badge.halo, &bx, &by, &bw, &bh);
        if (mx >= bx && my >= by && mx < bx + bw && my < by + bh) { hovered = &badge; break; }
    }
    if (!hovered) {
        if (Rwidget_get_visibility(tip) != R_COLLAPSED) Rwidget_set_visibility(tip, R_COLLAPSED);
        reaction_tip_ = R_INVALID_ID;
        return;
    }
    if (reaction_tip_ == hovered->halo) return;
    reaction_tip_ = hovered->halo;
    const auto* reaction = find_reaction(hovered->key);
    if (!reaction) return;
    float ink[4];
    Rwidget_get_color(Rwindow_get_content(window_), reaction->color, &ink[0], &ink[1], &ink[2], &ink[3]);
    Rlabel_set_text(id("reaction.tip.name"), reaction->name);
    Rlabel_set_color(id("reaction.tip.name"), ink[0], ink[1], ink[2], 1.0f);
    Rlabel_set_text(id("reaction.tip.text"), ("· " + hovered->agent + " · " + reaction->meaning).c_str());
    // Above the badge, its left edge on the badge's; at the top of the chat, beside it on the left.
    if (by - oy >= 40.0f) {
        Rslot_set_halign(tip, R_HALIGN_LEFT);
        Rslot_set_padding(tip, std::max(0.0f, bx - ox), by - oy - 36.0f, 0.0f, 0.0f);
    } else {
        Rslot_set_halign(tip, R_HALIGN_RIGHT);
        Rslot_set_padding(tip, 0.0f, std::max(0.0f, by - oy + 2.0f), std::max(0.0f, ox + ow - bx + 6.0f), 0.0f);
    }
    Rwidget_set_visibility(tip, R_VISIBLE);
}

} // namespace stellar
