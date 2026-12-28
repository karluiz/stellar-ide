#pragma once

#include <Raven.h>

#include <string>

// Stellar's standard controls, in one place. DESIGN.md (Buttons) describes when each is used; the
// layout uses the same kinds through Style and Class, and code that builds controls goes through
// here instead of setting sizes, paddings and corners by hand.
namespace stellar::controls {

enum class Button {
    Primary,    // the one main action of a view (accent fill)
    Secondary,  // every other action in content
    Danger,     // a destructive action: the Danger label on a veil of its colour
    Destroy,    // the button that confirms a loss, in a dialog: solid Danger
    Quiet,      // an action in content that must not compete: the raised fill at half its weight
    Flat,       // toolbars, icons and Cancel: transparent until hovered
    Chrome,     // the window header and panel chrome: flat, 28px
    Inline,     // an action inside a row or a strip: flat, 26px
    Glyph,      // the ✕ inside a chip: flat, 20×20, no padding
};

// Gives `button` the standard look of `kind`: style, class and height (32 for content, 28 for
// chrome, 26 inline, 20 for a chip glyph). Padding and corners stay the theme's.
void style(Rid button, Button kind);
Rid button(const char* text, Button kind);
// One choice of a framed switch (a Border with 2px of padding around 26px buttons): the chosen one
// is raised inside the frame, and a screen reader hears which one it is.
void set_segment(Rid button, bool chosen);
// The button says what it is doing ("Connecting…") at the width it had, and takes no second press
// until `rested`, which gives its words back. A `primary` one drops its accent meanwhile: words
// on a dimmed accent cannot be read. `rested` does nothing on a button at rest.
void busy(Rid button, const char* words, bool primary = false);
void rested(Rid button);
// A glyph that rests at 62% and comes to full strength while its button is pointed at or focused.
void quiet_glyph(Rid button, Rid glyph);
// The height of `kind`: 32 for content, 28 for chrome, 26 inline, 20 for a chip glyph.
float height(Button kind);
// A square icon button of `kind` holding a tinted icon texture (16px; 14px for Inline and Glyph).
// Returns the overlay to add to a layout.
Rid icon_button(Rid texture, const char* accessible_name, Button kind);

// A list row as in the chat list: 32px, the title on the left, a small muted detail on the
// right, the 10px selection radius, and the row-hover fill while `selected`.
Rid list_row(Rid window, const std::string& title, const std::string& detail, bool selected);

// The button of a row whose content the caller adds: the full width, `height` tall (-1: as its
// content), 10px corners, `padding` at the sides. The `chosen` one wears the selection tint; the
// others are transparent and fill with a quieter neutral while pointed at. Its tooltip stands beside it.
// A primary action that has nothing to do yet (Save with nothing changed) is not a faded slab of the accent,
// whose words cannot be read: it is an outline with quiet words, and becomes the filled primary when it can act.
void primary_live(Rid button, bool live);
// The veil under a card that stands over the page (the Captain, Solo's "Where this chat works"): the page out of
// focus under a tint of the theme's own ground, so the card stands clear and the page is still there. One look
// for every such card; where the backend has no glass it is the tint alone. A custom widget's paint callback.
void paint_scrim(Rid widget, RPainter* painter, float width, float height, void*);
// Under a confirmation Raven already darkens the page: there the veil only puts it out of focus.
void scrim_without_tint(bool bare);
// A button that takes something away (Delete, Stop, Forget): no grey slab under red words. The danger colour
// as words and a hairline, on nothing; a veil of the same colour under the pointer. In every theme.
void danger(Rid button);
Rid row_button(float height, float padding, bool chosen = false);
void choose_row(Rid row, bool chosen);

// A folder tab from `left` to `right`, its rounded top at `top`, its feet flaring out at `bottom`
// so it opens into the surface below; it reaches a little past `bottom` (clip it there).
void folder_tab(RPainter* painter, float left, float right, float top, float bottom, float radius, const float* colour);

// A band of `colour` (top corners rounded by `corner`) with a folder tab cut out of it from
// `left` to `right`: whatever lies under the band shows through the tab, so the tab is the very
// surface below it. The colour is opaque; the pieces overlap a little where they meet.
// A side without its foot (left_foot / right_foot false) drops straight to the bottom instead:
// for a tab whose side stands on a line below it, such as a pane's divider.
void strip_around_tab(RPainter* painter, float width, float height, float left, float right, float top, float radius,
                      float corner, const float* colour, bool left_foot = true, bool right_foot = true);

// The line under a strip of tabs, rising around a folder tab: in from the left at `bottom`, up
// over the tab's rounded top and back down, out to the right. Only the part around the tab.
void folder_tab_edge(RPainter* painter, float left, float right, float top, float bottom, float radius, float thickness, const float* colour,
                     bool left_foot = true, bool right_foot = true);

// A shortcut as keycaps: "Ctrl+Shift+P" becomes three small chips (control fill, 1px border, 4px
// corners, 11px text), side by side. Returns the row to add to a layout.
Rid keycaps(Rid window, const std::string& combination);

// A run's or step's state as one coloured dot, the same everywhere: accent while it works or waits
// for someone, success when it is done, danger when it failed or was stopped, muted before it starts.
// States: running, waiting, succeeded, failed, stopped, ready (and anything else, muted).
Rid status_dot(Rid window, const std::string& state);

} // namespace stellar::controls
