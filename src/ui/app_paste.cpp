// A long pasted text folds into a capsule (DESIGN.md, "Pasted text"): the box keeps the person's own
// words and a token, "[Pasted text #1]"; the capsule over it says what the text is, how long, and the
// one line worth knowing, beside a miniature of the text itself. The text is seen landing as a sheet
// over the composer, then shrinks into that miniature (paste.fold). Sent, it travels whole under the
// words (with_pasted_texts) and reads in the chat as the same capsule; a click opens it to read.
#include "app.hpp"
#include "controls.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace stellar {
namespace {

constexpr size_t kRows = 22;                 // lines of the text a miniature shows
constexpr float kThumbW = 108.0f, kThumbH = 72.0f;
constexpr float kLand = 0.24f, kHold = 0.34f, kFold = 0.92f;   // seconds: the sheet is there, waits, is folded
constexpr float kCount = 0.7f;               // seconds the first figure takes to count up

float ease(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) * 0.5f;
}

float mix(float a, float b, float t) { return a + (b - a) * t; }

void colour(Rid widget, int role, float c[4]) { Rwidget_get_color(widget, static_cast<RColorRole>(role), &c[0], &c[1], &c[2], &c[3]); }

// The text in a rectangle `w` wide, at whatever size that is: words while they can be read, bars once
// they cannot. A miniature is this at 108 wide, and the landed sheet is this at the composer's width,
// so the fold ends exactly as the capsule shows it. `shown` (0 to 1) is how much of it has arrived.
void paint_text_sheet(RPainter* painter, Rid widget, float x, float y, float w, float h, const std::vector<PastedRow>& rows,
                      bool fixed_width, float shown, float alpha) {
    const float k = w / kThumbW;
    const float pad = 6.0f * k, pitch = (kThumbH - 12.0f) / static_cast<float>(kRows) * k, inner = w - 2.0f * pad;
    const float size = pitch * 0.66f;
    const float words = std::clamp((size - 5.0f) / 3.0f, 0.0f, 1.0f), bars = 1.0f - words;
    float text[4], tones[4][4];
    colour(widget, R_COLOR_TEXT, text);
    colour(widget, R_COLOR_TEXT, tones[0]);
    colour(widget, R_COLOR_ACCENT, tones[1]);
    colour(widget, R_COLOR_DANGER, tones[2]);
    colour(widget, R_COLOR_WARNING, tones[3]);
    const auto font = fixed_width ? Rfont_get_monospace() : (Rfont_is_valid(Rtheme_get_font()) ? Rtheme_get_font() : Rfont_get_default());
    Rdraw_push_clip_rect(painter, x + pad, y, inner, h);
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        // Each line arrives a moment after the one above it.
        const float arrived = std::clamp(shown * static_cast<float>(rows.size() + 4) - static_cast<float>(i), 0.0f, 1.0f);
        if (arrived <= 0.0f || row.length <= 0.0f) continue;
        const float top = y + pad + static_cast<float>(i) * pitch;
        if (top + pitch > y + h - pad * 0.5f) break;
        const float left = x + pad + row.indent * inner;
        const float* tone = tones[std::clamp(row.tone, 0, 3)];
        if (bars > 0.0f) {
            const float thick = std::max(1.0f, pitch * 0.55f);
            Rdraw_rect(painter, left, top + (pitch - thick) * 0.5f, row.length * inner, thick, thick * 0.3f,
                       tone[0], tone[1], tone[2], (row.tone == 0 ? 0.42f : 0.85f) * bars * arrived * alpha);
        }
        if (words > 0.0f) {
            const float* ink = row.tone >= 2 ? tone : text;
            Rdraw_text(painter, font, size, left, top + (pitch - size) * 0.35f + (1.0f - arrived) * 6.0f, row.text.c_str(),
                       ink[0], ink[1], ink[2], (row.tone == 1 ? 1.0f : 0.9f) * words * arrived * alpha);
        }
    }
    Rdraw_pop_clip_rect(painter);
}

// The first figure of "1,240 words · 96 lines" at part `t` of its way up from nothing.
std::string counting(const std::string& size, float t) {
    size_t end = 0, total = 0;
    for (; end < size.size() && ((size[end] >= '0' && size[end] <= '9') || size[end] == ','); ++end) if (size[end] != ',') total = total * 10 + static_cast<size_t>(size[end] - '0');
    if (end == 0 || t >= 1.0f) return size;
    auto digits = std::to_string(static_cast<size_t>(static_cast<float>(total) * ease(t * 0.5f + 0.5f)));
    for (int at = static_cast<int>(digits.size()) - 3; at > 0; at -= 3) digits.insert(static_cast<size_t>(at), ",");
    return digits + size.substr(end);
}

} // namespace

std::vector<App::PastedText>& App::pastes_for(bool tesseract) { return composer_pastes_[tesseract ? 1 : 0]; }

void App::setup_paste() {
    Rcustom_set_paint_callback(id("paste.fold"), [](Rid widget, RPainter* painter, float, float, void* user) {
        static_cast<App*>(user)->paint_paste_fold(widget, painter);
    }, this);
    Rcustom_set_paint_callback(id("text.reader.scrim"), [](Rid widget, RPainter* painter, float width, float height, void*) {
        float c[4];
        colour(widget, R_COLOR_WINDOW, c);
        const bool light = c[0] + c[1] + c[2] > 1.5f;
        Rdraw_rect(painter, 0, 0, width, height, 0, light ? c[0] * 0.30f : 0.0f, light ? c[1] * 0.30f : 0.0f, light ? c[2] * 0.32f : 0.0f, light ? 0.6f : 0.7f);
    }, this);
    Rwidget_set_event_callback(id("text.reader.scrim"), [](Rid, const REvent* event, void* user) -> int {
        if (event->type == R_EVENT_MOUSE_DOWN) static_cast<App*>(user)->close_text_reader();
        return event->type == R_EVENT_MOUSE_DOWN || event->type == R_EVENT_MOUSE_WHEEL ? R_TRUE : R_FALSE;
    }, this);
    Rbutton_set_clicked_callback(id("text.reader.close"), [](Rid, void* user) { static_cast<App*>(user)->close_text_reader(); }, this);
    Rbutton_set_clicked_callback(id("text.reader.copy"), [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        const char* text = Rtext_editor_get_text(app.id("text.reader.text"));
        if (!text || !*text) return;
        Rclipboard_set_text(text);
        app.set_status("Pasted text copied to the clipboard");
    }, this);
    Rtext_editor_set_read_only(id("text.reader.text"), R_TRUE);
    const auto font = Rfont_is_valid(Rtheme_get_font()) ? Rtheme_get_font() : Rfont_get_default();
    Rtext_editor_set_font(id("text.reader.text"), font, 0.0f);
}

// Ctrl+V in a composer with a long text on the clipboard: the text is kept beside the box and its
// token goes where the caret is. False when the text is short, or nothing here can hold it.
bool App::paste_text(bool tesseract, const std::string& text) {
    if (!folds_when_pasted(text) || text.size() > 4u * 1024u * 1024u) return false;
    const auto editor = id(tesseract ? "tesseract.composer" : "composer");
    auto& pastes = pastes_for(tesseract);
    const char* written = Rtext_editor_get_text(editor);
    // Numbering starts again once the prompt mentions no pasted text.
    if (paste_tokens(written ? written : "").empty()) pastes.clear();
    if (pastes.size() >= 6) {
        set_status("This prompt already holds 6 pasted texts · remove one before pasting another");
        return true;
    }
    PastedText paste;
    paste.number = 1;
    for (const auto& other : pastes) paste.number = std::max(paste.number, other.number + 1);
    paste.text = text;
    while (!paste.text.empty() && (paste.text.back() == '\n' || paste.text.back() == '\r')) paste.text.pop_back();
    paste.summary = summarize_pasted(paste.text);
    paste.rows = pasted_miniature(paste.text, paste.summary.kind, kRows);
    paste.born = std::chrono::steady_clock::now();
    const int number = paste.number;
    pastes.push_back(std::move(paste));
    Rtext_editor_insert_text(editor, (paste_token(number) + " ").c_str());
    Rwidget_focus(editor);
    if (!tesseract) composer_changed();
    const char* after = Rtext_editor_get_text(editor);
    paste_undo_ = {after ? after : "", number, tesseract, true};
    // The text is seen arriving, then folds into its capsule (not in Tesseract, whose box is small,
    // and not under Reduce motion: there the capsule is simply there).
    if (!tesseract && !Raccessibility_get_reduce_motion()) {
        paste_fold_ = {number, std::chrono::steady_clock::now(), true};
        Rwidget_set_visibility(id("paste.fold"), R_VISIBLE);
        Rwidget_invalidate(id("paste.fold"));
    }
    set_status(paste_token(number) + " folded · Ctrl+Z unfolds it");
    return true;
}

void App::remove_paste(bool tesseract, int number) {
    const auto editor = id(tesseract ? "tesseract.composer" : "composer");
    const char* text = Rtext_editor_get_text(editor);
    Rtext_editor_set_text(editor, strip_paste_token(text ? text : "", number).c_str());
    auto& pastes = pastes_for(tesseract);
    pastes.erase(std::remove_if(pastes.begin(), pastes.end(), [&](const auto& paste) { return paste.number == number; }), pastes.end());
    paste_undo_ = {};
    if (!tesseract) composer_changed();
    Rwidget_focus(editor);
    set_status(paste_token(number) + " removed");
}

// The whole text takes its token's place in the box, to be edited as typed words.
void App::unfold_paste(bool tesseract, int number) {
    auto& pastes = pastes_for(tesseract);
    const auto found = std::find_if(pastes.begin(), pastes.end(), [&](const auto& paste) { return paste.number == number; });
    if (found == pastes.end()) return;
    const auto editor = id(tesseract ? "tesseract.composer" : "composer");
    const char* written = Rtext_editor_get_text(editor);
    std::string text = written ? written : "";
    const auto token = paste_token(number);
    if (const auto at = text.find(token); at != std::string::npos) {
        // (the space that followed the token goes with it)
        const size_t length = token.size() + (at + token.size() < text.size() && text[at + token.size()] == ' ' ? 1 : 0);
        text.replace(at, length, found->text);
    }
    text = strip_paste_token(text, number);
    pastes.erase(found);
    paste_undo_ = {};
    paste_fold_ = {};
    Rwidget_set_visibility(id("paste.fold"), R_COLLAPSED);
    Rtext_editor_set_text(editor, text.c_str());
    if (!tesseract) composer_changed();
    Rwidget_focus(editor);
    set_status("The pasted text is in the box, to edit");
}

// Ctrl+Z right after a paste folded: the text goes into the box whole, as a paste did before.
bool App::undo_paste_fold(Rid editor) {
    if (!paste_undo_.valid) return false;
    const bool tesseract = paste_undo_.tesseract;
    if (editor != id(tesseract ? "tesseract.composer" : "composer")) return false;
    const char* written = Rtext_editor_get_text(editor);
    if (paste_undo_.after != (written ? written : "")) {
        paste_undo_ = {};
        return false;
    }
    unfold_paste(tesseract, paste_undo_.number);
    return true;
}

std::string App::expand_pastes(bool tesseract, const std::string& prompt) {
    const auto& pastes = pastes_for(tesseract);
    if (pastes.empty()) return prompt;
    std::vector<PastedBlock> blocks;
    for (const auto& paste : pastes) blocks.push_back({paste.number, paste.text});
    return with_pasted_texts(prompt, blocks);
}

// The capsules over a composer: one per pasted text the prompt mentions. Called every frame and
// rebuilt only when that set changes, never from inside one of its own buttons.
void App::refresh_paste_strip(bool tesseract) {
    if (pending_paste_action_ >= 0 && (pending_paste_action_ % 2 == 1) == tesseract) {
        const int packed = std::exchange(pending_paste_action_, -1);
        const int number = packed / 4;
        if ((packed / 2) % 2 == 1) unfold_paste(tesseract, number);
        else remove_paste(tesseract, number);
    }
    auto& key = paste_strip_key_[tesseract ? 1 : 0];
    auto& pastes = pastes_for(tesseract);
    if (pastes.empty() && key.empty()) return;
    const char* text = Rtext_editor_get_text(id(tesseract ? "tesseract.composer" : "composer"));
    const auto mentioned = paste_tokens(text ? text : "");
    std::string wanted;
    std::vector<PastedText*> shown;
    for (const int number : mentioned) {
        const auto found = std::find_if(pastes.begin(), pastes.end(), [&](const auto& paste) { return paste.number == number; });
        if (found == pastes.end()) continue;
        shown.push_back(&*found);
        wanted += std::to_string(number) + ":" + std::to_string(found->text.size()) + "|";
    }
    const auto now = std::chrono::steady_clock::now();
    if (wanted == key) {
        // A capsule just made counts its first figure up while the text folds into it.
        for (auto* paste : shown) {
            if (!paste->counting || !Rwidget_is_valid(paste->size_label)) continue;
            const float t = std::chrono::duration<float>(now - paste->born).count() / kCount - kHold;
            Rlabel_set_text(paste->size_label, counting(paste->summary.size, t).c_str());
            paste->counting = t < 1.0f;
            Rwindow_request_redraw(window_);
        }
        return;
    }
    key = wanted;
    const auto bar = id(tesseract ? "tesseract.paste.bar" : "composer.paste.bar");
    Rwidget_clear_children(bar);
    Rwidget_set_visibility(bar, shown.empty() ? R_COLLAPSED : R_VISIBLE);
    for (auto* paste : shown) {
        const bool fresh = !Raccessibility_get_reduce_motion() && std::chrono::duration<float>(now - paste->born).count() < 0.3f;
        const auto card = Rwidget_create(R_WIDGET_BORDER);
        Rborder_set_padding(card, 8, 8, 6, 8);
        Rborder_set_corner_radius(card, 12, 12, 12, 12);
        Rwidget_set_color_role(card, R_COLOR_PANEL, R_COLOR_TEXT, 0.055f);
        Rwidget_set_accessible_name(card, (paste->summary.title + ", " + paste->summary.size).c_str());
        if (fresh) Rwidget_set_transition(card, R_TRANSITION_FADE, kHold);
        Rwidget_add_child(bar, card);
        const auto row = Rwidget_add_child(card, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 12);

        const auto packed = reinterpret_cast<void*>(static_cast<std::uintptr_t>(paste->number * 2 + (tesseract ? 1 : 0)));
        const auto thumb = Rwidget_add_child(row, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(thumb, kThumbW, kThumbH);
        Rwidget_set_user_handle(thumb, packed);
        Rwidget_set_accessible_hidden(thumb, R_TRUE);
        Rwidget_set_tooltip(thumb, "Read the whole text");
        Rslot_set_valign(thumb, R_VALIGN_CENTER);
        Rcustom_set_paint_callback(thumb, [](Rid widget, RPainter* painter, float width, float height, void* user) {
            auto& app = *static_cast<App*>(user);
            const int packed = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget)));
            const bool tesseract = packed % 2 == 1;
            float ground[4];
            colour(widget, R_COLOR_WINDOW, ground);
            Rdraw_rect(painter, 0, 0, width, height, 7.0f, ground[0], ground[1], ground[2], 0.85f);
            // While the sheet is on its way here, the place is kept empty for it.
            if (!tesseract && app.paste_fold_.active && app.paste_fold_.number == packed / 2) return;
            for (const auto& paste : app.pastes_for(tesseract)) {
                if (paste.number != packed / 2) continue;
                paint_text_sheet(painter, widget, 0, 0, width, height, paste.rows, paste.summary.kind != PastedSummary::Kind::Text, 1.0f, 1.0f);
            }
        }, this);
        Rwidget_set_event_callback(thumb, [](Rid widget, const REvent* event, void* user) -> int {
            if (event->type != R_EVENT_MOUSE_DOWN) return R_FALSE;
            auto& app = *static_cast<App*>(user);
            const int packed = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget)));
            for (const auto& paste : app.pastes_for(packed % 2 == 1)) {
                if (paste.number == packed / 2) app.open_text_reader(paste.summary.title, paste.summary.size, paste.text);
            }
            return R_TRUE;
        }, this);
        paste->thumb = thumb;

        const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(words, 3);
        Rslot_set_fill(words, 1);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        const auto head = Rwidget_add_child(words, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(head, 10);
        const auto title = Rwidget_add_child(head, Rlabel_create(paste->summary.title.c_str()));
        Rlabel_set_text_size(title, 14);
        Rslot_set_valign(title, R_VALIGN_CENTER);
        paste->counting = fresh;
        const auto size = Rwidget_add_child(head, Rlabel_create((fresh ? counting(paste->summary.size, 0.0f) : paste->summary.size).c_str()));
        Rlabel_set_text_size(size, 12);
        Rlabel_set_font(size, Rfont_get_monospace());
        Rwidget_set_class(size, "muted");
        Rlabel_set_ellipsis(size, R_TRUE);
        Rslot_set_fill(size, 1);
        Rslot_set_valign(size, R_VALIGN_CENTER);
        paste->size_label = size;
        if (!paste->summary.note.empty()) {
            const auto note = Rwidget_add_child(head, Rlabel_create(paste->summary.note.c_str()));
            Rlabel_set_text_size(note, 12);
            colour_label(note, paste->summary.kind == PastedSummary::Kind::Log && paste->summary.note.find("error") != std::string::npos ? R_COLOR_DANGER : R_COLOR_WARNING);
            Rslot_set_valign(note, R_VALIGN_CENTER);
        }
        if (!paste->summary.gist.empty()) {
            const auto gist = Rwidget_add_child(words, Rlabel_create(paste->summary.gist.c_str()));
            Rlabel_set_text_size(gist, 13);
            Rwidget_set_class(gist, "muted");
            Rlabel_set_wrap(gist, R_TRUE);
        }

        const auto unfold = run_action(row, "open-out", "Unfold", "Put the whole text in the box, to edit it (Ctrl+Z right after pasting does the same)", 30.0f);
        Rslot_set_valign(unfold, R_VALIGN_TOP);
        Rwidget_set_user_handle(unfold, reinterpret_cast<void*>(static_cast<std::uintptr_t>(paste->number * 4 + 2 + (tesseract ? 1 : 0))));
        const auto remove_holder = Rwidget_add_child(row, controls::icon_button(icon_texture("close"), "Remove", controls::Button::Glyph));
        Rslot_set_valign(remove_holder, R_VALIGN_TOP);
        const auto remove = Rwidget_get_child(remove_holder, 0);
        const auto token = paste_token(paste->number);
        Rwidget_set_tooltip(remove, ("Remove " + token + " from the prompt").c_str());
        Rwidget_set_accessible_name(remove, ("Remove " + token).c_str());
        Rwidget_set_user_handle(remove, reinterpret_cast<void*>(static_cast<std::uintptr_t>(paste->number * 4 + (tesseract ? 1 : 0))));
        for (const auto button : {unfold, remove}) {
            Rbutton_set_clicked_callback(button, [](Rid button, void* user) {
                static_cast<App*>(user)->pending_paste_action_ = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            }, this);
        }
    }
    if (tesseract) refresh_tesseract_chrome();
}

// The pasted text over the composer: it lands as a sheet, as wide as the box, then shrinks into the
// place its capsule keeps for it. Drawn for less than a second; nothing is drawn or asked after.
void App::paint_paste_fold(Rid widget, RPainter* painter) {
    if (!paste_fold_.active) return;
    const float t = std::chrono::duration<float>(std::chrono::steady_clock::now() - paste_fold_.start).count();
    const auto& pastes = pastes_for(false);
    const auto paste = std::find_if(pastes.begin(), pastes.end(), [&](const auto& one) { return one.number == paste_fold_.number; });
    if (t >= kFold || paste == pastes.end() || Rwidget_get_visibility(id("composer")) != R_VISIBLE) {
        paste_fold_ = {};
        Rwidget_set_visibility(widget, R_COLLAPSED);
        if (paste != pastes.end() && Rwidget_is_valid(paste->thumb)) Rwidget_invalidate(paste->thumb);
        return;
    }
    float ox = 0, oy = 0, ow = 0, oh = 0, ex = 0, ey = 0, ew = 0, eh = 0;
    Rwidget_get_rect(widget, &ox, &oy, &ow, &oh);
    Rwidget_get_rect(id("composer"), &ex, &ey, &ew, &eh);
    // Landed: as wide as the box, standing on the line where it was pasted, as tall as its shape asks.
    float from_w = std::max(240.0f, ew + 8.0f);
    float from_h = from_w * kThumbH / kThumbW;
    const float room = ey + eh - oy - 56.0f;
    if (from_h > room && room > 120.0f) from_h = room, from_w = from_h * kThumbW / kThumbH;
    const float from_x = ex - 4.0f - ox, from_y = ey + eh + 4.0f - from_h - oy;
    // Folded: where the capsule keeps its place (until the capsule is laid out, where the box is).
    float tx = 0, ty = 0, tw = 0, th = 0;
    if (Rwidget_is_valid(paste->thumb)) Rwidget_get_rect(paste->thumb, &tx, &ty, &tw, &th);
    if (tw <= 0.0f) tx = ex, ty = ey - kThumbH, tw = kThumbW, th = kThumbH;
    const float fold = ease((t - kHold) / (kFold - kHold));
    const float landed = std::clamp(t / kLand, 0.0f, 1.0f);
    const float x = mix(from_x, tx - ox, fold), y = mix(from_y, ty - oy, fold) + (1.0f - ease(landed * 0.5f + 0.5f)) * 14.0f;
    const float w = mix(from_w, tw, fold), h = mix(from_h, th, fold);
    float popup[4], window[4], edge[4];
    colour(widget, R_COLOR_POPUP, popup);
    colour(widget, R_COLOR_WINDOW, window);
    colour(widget, R_COLOR_POPUP_BORDER, edge);
    const float radius = mix(14.0f, 7.0f, fold);
    Rdraw_shadow(painter, x, y + 8.0f * (1.0f - fold), w, h, radius, 28.0f * (1.0f - fold) + 1.0f, 0.0f, 0.0f, 0.0f, 0.4f * landed * (1.0f - fold));
    Rdraw_rect(painter, x, y, w, h, radius, mix(popup[0], window[0], fold), mix(popup[1], window[1], fold), mix(popup[2], window[2], fold), mix(1.0f, 0.85f, fold) * landed);
    Rdraw_rect_outline(painter, x, y, w, h, radius, 1.0f, edge[0], edge[1], edge[2], landed * (1.0f - fold));
    paint_text_sheet(painter, widget, x, y, w, h, paste->rows, paste->summary.kind != PastedSummary::Kind::Text, std::clamp(t / kLand, 0.0f, 1.0f), landed);
    Rwindow_request_redraw(window_);
}

// A pasted text of a message that was sent: its capsule, small, under the words. A click reads it.
void App::add_sent_paste(Rid box, const PastedBlock& block, bool whole_message) {
    auto sent = std::make_unique<SentPaste>();
    sent->text = block.text;
    sent->summary = summarize_pasted(block.text);
    // (a long message folded was not pasted: it is named for what it is)
    if (whole_message) sent->summary.title = "The whole message";
    sent->rows = pasted_miniature(block.text, sent->summary.kind, kRows);
    const auto button = Rwidget_add_child(box, Rwidget_create(R_WIDGET_BUTTON));
    Rbutton_set_text(button, "");
    Rwidget_set_class(button, "header-action");
    Rwidget_set_size(button, -1.0f, 60.0f);
    Rwidget_set_metric(button, R_METRIC_PADDING_X, 8.0f);
    Rwidget_set_metric(button, R_METRIC_CORNER_RADIUS, 10.0f);
    Rwidget_set_color_role(button, R_COLOR_CONTROL, R_COLOR_TEXT, 0.06f);
    Rslot_set_halign(button, R_HALIGN_LEFT);
    Rwidget_set_tooltip(button, whole_message ? "Read the whole message" : "Read the whole text");
    Rwidget_set_accessible_name(button, ((whole_message ? std::string("Folded") : paste_token(block.number)) + ": " + sent->summary.title + ", " + sent->summary.size).c_str());
    const auto row = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
    Rwidget_set_hit_testable(row, R_FALSE);
    Rpanel_set_spacing(row, 12);
    Rslot_set_valign(row, R_VALIGN_CENTER);
    const auto thumb = Rwidget_add_child(row, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(thumb, 66.0f, 44.0f);
    Rwidget_set_hit_testable(thumb, R_FALSE);
    Rwidget_set_accessible_hidden(thumb, R_TRUE);
    Rslot_set_valign(thumb, R_VALIGN_CENTER);
    Rcustom_set_paint_callback(thumb, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        const auto& sent = *static_cast<SentPaste*>(user);
        float ground[4];
        colour(widget, R_COLOR_WINDOW, ground);
        Rdraw_rect(painter, 0, 0, width, height, 6.0f, ground[0], ground[1], ground[2], 0.85f);
        paint_text_sheet(painter, widget, 0, 0, width, height, sent.rows, sent.summary.kind != PastedSummary::Kind::Text, 1.0f, 1.0f);
    }, sent.get());
    const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
    Rwidget_set_hit_testable(words, R_FALSE);
    Rpanel_set_spacing(words, 2);
    Rslot_set_valign(words, R_VALIGN_CENTER);
    Rslot_set_padding(words, 0, 0, 8, 0);
    const auto title = Rwidget_add_child(words, Rlabel_create(sent->summary.title.c_str()));
    Rlabel_set_text_size(title, 13);
    Rwidget_set_hit_testable(title, R_FALSE);
    const auto size = Rwidget_add_child(words, Rlabel_create(sent->summary.size.c_str()));
    Rlabel_set_text_size(size, 12);
    Rlabel_set_font(size, Rfont_get_monospace());
    Rwidget_set_class(size, "muted");
    Rwidget_set_hit_testable(size, R_FALSE);
    Rwidget_set_user_handle(button, sent.get());
    Rbutton_set_clicked_callback(button, [](Rid button, void* user) {
        auto& app = *static_cast<App*>(user);
        // (looked for by its address: the chat may have been drawn again since)
        const auto* wanted = static_cast<SentPaste*>(Rwidget_get_user_handle(button));
        for (const auto& sent : app.sent_pastes_) {
            if (sent.get() == wanted) return app.open_text_reader(sent->summary.title, sent->summary.size, sent->text);
        }
    }, this);
    sent_pastes_.push_back(std::move(sent));
}

void App::open_text_reader(const std::string& title, const std::string& size, const std::string& text) {
    float x = 0, y = 0, width = 0, height = 0;
    Rwidget_get_rect(Rwindow_get_content(window_), &x, &y, &width, &height);
    Rwidget_set_size(id("text.reader"), std::max(320.0f, std::min(860.0f, width - 80.0f)), std::max(240.0f, std::min(680.0f, height - 120.0f)));
    Rlabel_set_text(id("text.reader.title"), title.c_str());
    Rlabel_set_text(id("text.reader.size"), size.c_str());
    // Code, a log and data are read in the fixed-width face, as they were written; prose in the interface's.
    const auto summary = summarize_pasted(text);
    const bool has_diff = text.rfind("diff --git ", 0) == 0 || text.find("\ndiff --git ") != std::string::npos || text.find("\n@@ -") != std::string::npos;
    const bool fixed = has_diff || summary.kind != PastedSummary::Kind::Text;
    // What it is is also how it is coloured: a change as a diff (added and removed lines in their colours, the
    // words around it plain), code and data in their language (the name after the dot in "Pasted code · C++").
    std::string language;
    if (has_diff) language = "Diff";
    else if (summary.kind == PastedSummary::Kind::Code || summary.kind == PastedSummary::Kind::Data) {
        if (const auto dot = summary.title.find(" · "); dot != std::string::npos) language = summary.title.substr(dot + std::string(" · ").size());
    }
    Rtext_editor_set_language(id("text.reader.text"), language.empty() ? nullptr : language.c_str());
    const auto prose = Rfont_is_valid(Rtheme_get_font()) ? Rtheme_get_font() : Rfont_get_default();
    Rtext_editor_set_font(id("text.reader.text"), fixed ? Rfont_get_monospace() : prose, fixed ? 13.0f : 15.0f);
    Rtext_editor_set_text(id("text.reader.text"), text.c_str());
    Rtext_editor_set_cursor(id("text.reader.text"), 0, 0);
    Rwidget_set_visibility(id("text.reader.scrim"), R_VISIBLE);
    Rwidget_set_visibility(id("text.reader"), R_VISIBLE);
    Rwidget_focus(id("text.reader.text"));
}

bool App::close_text_reader() {
    if (Rwidget_get_visibility(id("text.reader.scrim")) != R_VISIBLE) return false;
    Rwidget_set_visibility(id("text.reader.scrim"), R_COLLAPSED);
    Rwidget_set_visibility(id("text.reader"), R_COLLAPSED);
    Rtext_editor_set_text(id("text.reader.text"), "");
    return true;
}

} // namespace stellar
