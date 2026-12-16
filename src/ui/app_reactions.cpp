// Agent reactions: the lead may open its answer with "Reaction: copy". Stellar takes that line off
// the answer and writes it on your message's receipt, the line under it: a glyph in the colour of
// what it means (the accent for understood, Link for duration, Success for appreciation, Warning
// for attention, Danger for its own mistake) and its word, before the time. Its tooltip says who.
// No line, no reaction: nothing is ever made up.
#include "app.hpp"

#include <algorithm>
#include <cstring>
#include <ctime>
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
    {"copy", "On it", "understood", R_COLOR_ACCENT},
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

// The end of the footer under one of your messages: the place of the agent's reaction, then the time.
Rid App::add_receipt(Rid row, long long at) {
    const auto mark = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
    Rslot_set_valign(mark, R_VALIGN_CENTER);
    if (at <= 0) return mark;
    const auto sent = static_cast<std::time_t>(at);
    const auto now = std::time(nullptr);
    std::tm when{}, today{};
    localtime_r(&sent, &when);
    localtime_r(&now, &today);
    char text[32];
    const bool same_day = when.tm_year == today.tm_year && when.tm_yday == today.tm_yday;
    std::strftime(text, sizeof text, same_day ? "%H:%M" : when.tm_year == today.tm_year ? "%d %b" : "%d %b %Y", &when);
    char full[64];
    std::strftime(full, sizeof full, "%A %d %B %Y, %H:%M", &when);
    const auto label = Rwidget_add_child(row, Rlabel_create(text[0] == '0' ? text + 1 : text));
    Rlabel_set_text_size(label, 12);
    Rwidget_set_class(label, "muted");
    Rwidget_set_tooltip(label, full);
    Rslot_set_valign(label, R_VALIGN_CENTER);
    Rslot_set_padding(label, 6, 0, 4, 0);
    return mark;
}

// The agent's reaction on the receipt: its glyph and its word. host is add_receipt's place for it.
void App::make_reaction_mark(Rid host, const std::string& key, const std::string& agent, bool arriving) {
    if (!Rwidget_is_valid(host)) return;
    Rwidget_clear_children(host);
    const auto* reaction = find_reaction(key);
    if (!reaction) return;
    float ink[4];
    Rwidget_get_color(Rwindow_get_content(window_), reaction->color, &ink[0], &ink[1], &ink[2], &ink[3]);
    const auto mark = Rwidget_add_child(host, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(mark, 5);
    Rslot_set_padding(mark, 8, 0, 4, 0);
    const auto glyph = Rwidget_add_child(mark, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(glyph, 14.0f, 14.0f);
    Rwidget_set_accessible_hidden(glyph, R_TRUE);
    Rslot_set_valign(glyph, R_VALIGN_CENTER);
    Rimage_set_tint_color(glyph, ink[0], ink[1], ink[2], 1.0f);
    if (const auto texture = icon_texture(std::string("reaction-") + reaction->key); Rtexture_is_valid(texture))
        Rimage_set_texture(glyph, texture);
    const auto word = Rwidget_add_child(mark, Rlabel_create(reaction->name));
    Rlabel_set_text_size(word, 12);
    Rwidget_set_class(word, "muted");
    Rslot_set_valign(word, R_VALIGN_CENTER);
    const std::string who = agent.empty() ? std::string("The lead") : agent;
    Rwidget_set_accessible_name(mark, (who + " reacted: " + reaction->name).c_str());
    for (const auto part : {glyph, word}) {
        Rwidget_set_hit_testable(part, R_TRUE);
        Rwidget_set_tooltip(part, (who + " · " + reaction->meaning).c_str());
    }
    if (arriving && !Raccessibility_get_reduce_motion()) Rwidget_play_transition(mark, R_TRANSITION_POP, 0.0f);
}

void App::show_reaction(size_t index, bool arriving) {
    const auto host = reaction_hosts_.find(index);
    if (host == reaction_hosts_.end() || index >= thread_messages_.size()) return;
    make_reaction_mark(host->second, thread_messages_[index].reaction, lead_agent_, arriving);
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

} // namespace stellar
