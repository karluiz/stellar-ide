// Annotate: notes left on a page shown in the preview, sent to the agent as one run, and settled one
// by one. The page says what is pointed at and draws the pins (kNotesPage, in a layer of its own that
// nothing in the page sees); the outline, the box to write in and the list beside the page are Stellar's. What a
// note is, what the agent is told and how one note's change is taken back is in core/page_notes.cpp.
#include "app.hpp"
#include "controls.hpp"

#include <nlohmann/json.hpp>
#include <raven_web.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace stellar {
namespace fs = std::filesystem;
namespace {

std::string cut(const std::string& text, size_t bytes) {
    if (text.size() <= bytes) return text;
    while (bytes > 0 && (static_cast<unsigned char>(text[bytes]) & 0xC0) == 0x80) --bytes;
    return text.substr(0, bytes) + "…";
}

std::string trimmed(const std::string& text) {
    const auto from = text.find_first_not_of(" \t\r\n");
    return from == std::string::npos ? std::string() : text.substr(from, text.find_last_not_of(" \t\r\n") - from + 1);
}

std::string number_word(size_t count, bool first) {
    static const char* words[] = {"no", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine"};
    auto word = count < std::size(words) ? std::string(words[count]) : std::to_string(count);
    if (first) word[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(word[0])));
    return word;
}

Rid label(Rid parent, const std::string& text, const char* style = nullptr, float size = 0.0f, bool wrap = false) {
    const auto item = Rwidget_add_child(parent, Rlabel_create(text.c_str()));
    if (style) Rwidget_set_class(item, style);
    if (size > 0.0f) Rlabel_set_text_size(item, size);
    if (wrap) Rlabel_set_wrap(item, R_TRUE);
    Rslot_set_valign(item, R_VALIGN_CENTER);
    return item;
}

Rid box(Rid parent, bool vertical, float spacing) {
    const auto item = Rwidget_add_child(parent, Rwidget_create(vertical ? R_WIDGET_VBOX : R_WIDGET_HBOX));
    Rpanel_set_spacing(item, spacing);
    return item;
}

std::string hex(Rid widget, RColorRole role) {
    float c[4];
    Rwidget_get_color(widget, role, &c[0], &c[1], &c[2], &c[3]);
    char text[8];
    std::snprintf(text, sizeof text, "#%02x%02x%02x", static_cast<int>(std::lround(c[0] * 255)), static_cast<int>(std::lround(c[1] * 255)), static_cast<int>(std::lround(c[2] * 255)));
    return text;
}

// Put in the page while it is annotated. It keeps the pointer from the page (a click points, it does
// not press), leaves the wheel and the arrows to it, and only ever tells what is under the pointer.
const char* kNotesPage = R"js((() => {
  if (window.__stellarNotes) return;
  const tell = (what) => window.raven.postMessage('stellar-note:' + JSON.stringify(what));
  let host, root, layer, look = {}, notes = [], on = false, over = null, picked = null, press = null, paused = [];
  const kinds = { H1: 'Heading', H2: 'Heading', H3: 'Heading', H4: 'Heading', H5: 'Heading', H6: 'Heading', IMG: 'Picture', SVG: 'Drawing', CANVAS: 'Drawing', VIDEO: 'Video', BUTTON: 'Button', A: 'Link',
    INPUT: 'Field', TEXTAREA: 'Field', SELECT: 'Field', LI: 'List item', UL: 'List', OL: 'List', TABLE: 'Table', TR: 'Row', TD: 'Cell', TH: 'Cell', NAV: 'Navigation', HEADER: 'Header', FOOTER: 'Footer', FORM: 'Form', LABEL: 'Label', CODE: 'Code', PRE: 'Code' };
  const ownText = (el) => [...el.childNodes].some((n) => n.nodeType === 3 && n.data.trim());
  const textOf = (el) => (el.innerText || el.getAttribute('alt') || el.getAttribute('aria-label') || '').trim();
  const name = (el, words) => {
    const said = (words || textOf(el)).replace(/\s+/g, ' ');
    return (words ? 'Words' : kinds[el.tagName.toUpperCase()] || (ownText(el) ? 'Text' : 'Block')) + (said ? ' · ' + (said.length > 44 ? said.slice(0, 43).trim() + '…' : said) : '');
  };
  const path = (el) => {
    const one = (s) => { try { return document.querySelectorAll(s).length === 1; } catch (error) { return false; } };
    if (el.id && one('#' + CSS.escape(el.id))) return '#' + CSS.escape(el.id);
    const parts = [];
    for (let at = el; at && at.nodeType === 1 && at !== document.documentElement; at = at.parentElement) {
      if (at !== el && at.id && one('#' + CSS.escape(at.id))) { parts.unshift('#' + CSS.escape(at.id)); break; }
      const same = at.parentElement ? [...at.parentElement.children].filter((c) => c.tagName === at.tagName) : [at];
      parts.unshift(at.tagName.toLowerCase() + (same.length > 1 ? ':nth-of-type(' + (same.indexOf(at) + 1) + ')' : ''));
    }
    return parts.join(' > ');
  };
  const shown = (el) => el && (!el.checkVisibility || el.checkVisibility({ opacityProperty: true, visibilityProperty: true }));
  const find = (note) => {
    let el = null;
    try { el = document.querySelector(note.selector); } catch (error) {}
    if (!el && note.words) el = [...document.querySelectorAll('body *')].find((e) => ownText(e) && textOf(e) === note.words) || null;
    return el;
  };
  const rectOf = (el, area) => {
    const r = el.getBoundingClientRect();
    return area && area[2] > 0 ? { left: r.left + r.width * area[0], top: r.top + r.height * area[1], width: r.width * area[2], height: r.height * area[3] } : { left: r.left, top: r.top, width: r.width, height: r.height };
  };
  const at = (x, y) => {
    let el = document.elementFromPoint(x, y);
    while (el && (el.ownerSVGElement || (el.namespaceURI || '').endsWith('svg') && el.tagName.toLowerCase() !== 'svg')) el = el.ownerSVGElement || el.parentElement;
    return el && el !== document.documentElement && el !== document.body && el !== host ? el : null;
  };
  // What is pointed at is outlined by Stellar, over the page: drawn here it would show only once the
  // whole page had been drawn, packed and sent again. It is told when it changes.
  let told = '', named = null, called = '';
  const mark = () => {
    let r = null, strong = true, words = '';
    if (on && press && press.rect) r = press.rect;
    else if (on && picked) r = picked.rect ? picked.rect() : rectOf(picked.el);
    else if (on && over && over.isConnected) {
      if (named !== over) { named = over; called = name(over); }
      r = rectOf(over); words = called;
    }
    const said = JSON.stringify({ kind: 'mark', rect: r ? [r.left, r.top, r.width, r.height].map((v) => Math.round(v * 10) / 10) : [], name: words });
    if (said !== told) { told = said; window.raven.postMessage('stellar-note:' + said); }
  };
  const ring = (r) => {
    const d = document.createElement('div');
    d.style.cssText = `position:fixed;left:${r.left - 4}px;top:${r.top - 4}px;width:${r.width + 8}px;height:${r.height + 8}px;box-sizing:border-box;border-radius:8px;border:2px solid ${look.accent}`;
    layer.append(d);
  };
  // The pins are the page's, and made again only when one changed or moved.
  const pins = [], missed = new Map();
  let laid = '';
  const draw = () => {
    if (!on) return;
    mark();
    const made = [];
    for (const note of notes) {
      if (note.place && note.place !== location.hash) continue;
      if (missed.get(note.id) > performance.now()) continue;
      const el = find(note);
      // (looking for its words goes through the whole page: not more than every two seconds)
      if (!el) { missed.set(note.id, performance.now() + 2000); continue; }
      if (!shown(el)) continue;
      const r = rectOf(el, note.area);
      if (r.width < 1 || r.height < 1) continue;
      made.push({ id: note.id, sign: note.sign, colour: note.colour, ring: note.ring ? { left: r.left, top: r.top, width: r.width, height: r.height } : null,
        x: Math.max(4, Math.min(r.left + r.width - 4, innerWidth - 34)), y: Math.max(4, Math.min(r.top - 24, innerHeight - 34)) });
    }
    const said = JSON.stringify([made, look]);
    if (said === laid && host.isConnected) return;
    laid = said;
    if (!host.isConnected) document.documentElement.append(host);
    layer.textContent = '';
    pins.length = 0;
    for (const pin of made) {
      if (pin.ring) ring(pin.ring);
      const d = document.createElement('div');
      d.textContent = pin.sign;
      d.style.cssText = `position:fixed;left:${pin.x}px;top:${pin.y}px;min-width:30px;height:30px;box-sizing:border-box;border-radius:15px 15px 15px 4px;border:2px solid #fff;background:${pin.colour};color:${look.on};font:600 13px/26px Figtree,system-ui,sans-serif;text-align:center;box-shadow:0 3px 10px rgba(0,0,0,.28);letter-spacing:0`;
      layer.append(d);
      pins.push({ id: pin.id, x: pin.x, y: pin.y });
    }
  };
  let due = 0;
  const soon = () => { if (!due) due = requestAnimationFrame(() => { due = 0; draw(); }); };
  // How an element begins, as it is written: all of a slide is not turned into text for 300 letters of it.
  const begins = (el, room) => {
    const alone = el.cloneNode(false).outerHTML, close = '</' + el.tagName.toLowerCase() + '>';
    if (!alone.toLowerCase().endsWith(close) || !el.firstChild) return alone.slice(0, room);
    let out = alone.slice(0, -close.length);
    for (let child = el.firstChild; child && out.length < room; child = child.nextSibling) {
      if (child.nodeType === 3) out += child.data.slice(0, room).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
      else if (child.nodeType === 1) out += begins(child, room - out.length);
    }
    return (out + close).slice(0, room);
  };
  const pick = (el, area, words) => {
    const r = rectOf(el, area);
    picked = { el, rect: () => rectOf(el, area) };
    over = null;
    draw();
    const only = el.childNodes.length === 1 && el.firstChild.nodeType === 3 && !area;
    tell({ kind: 'pick', name: name(el, words), selector: path(el), html: begins(el, 300), words: (words || textOf(el)).slice(0, 2000), raw: only ? el.firstChild.data.slice(0, 4000) : '', place: location.hash.slice(0, 200), area: area || [],
      rect: [r.left, r.top, r.width, r.height], window: [innerWidth, innerHeight] });
  };
  const caret = (x, y) => {
    const r = document.caretRangeFromPoint && document.caretRangeFromPoint(x, y);
    if (!r || r.startContainer.nodeType !== 3) return null;
    const all = document.createRange();
    all.selectNodeContents(r.startContainer);
    return [...all.getClientRects()].some((b) => x >= b.left - 2 && x <= b.right + 2 && y >= b.top && y <= b.bottom) ? r : null;
  };
  const inside = (el, b) => {
    const r = el.getBoundingClientRect();
    return [(b.left - r.left) / r.width, (b.top - r.top) / r.height, b.width / r.width, b.height / r.height].map((v) => Math.round(v * 1000) / 1000);
  };
  const mouse = (event) => {
    if (!on || !event.isTrusted) return;
    // (refused, a pointer or a touch would bring no mouse event after it)
    if (!/^(pointer|touch)/.test(event.type)) event.preventDefault();
    event.stopImmediatePropagation();
    const x = event.clientX, y = event.clientY;
    if (event.type === 'mousedown' && event.button === 0) press = { x, y, from: caret(x, y) };
    else if (event.type === 'mousemove') {
      if (press && (press.rect || Math.hypot(x - press.x, y - press.y) > 6)) {
        press.range = null;
        if (press.from) {
          const to = document.caretRangeFromPoint(x, y);
          if (to && to.startContainer.nodeType === 3) {
            const r = document.createRange(), back = press.from.compareBoundaryPoints(Range.START_TO_START, to) > 0;
            r.setStart((back ? to : press.from).startContainer, (back ? to : press.from).startOffset);
            r.setEnd((back ? press.from : to).startContainer, (back ? press.from : to).startOffset);
            press.range = r;
          }
        }
        const b = press.range && press.range.toString().trim() ? press.range.getBoundingClientRect() : null;
        press.rect = b ? { left: b.left, top: b.top, width: b.width, height: b.height } : { left: Math.min(x, press.x), top: Math.min(y, press.y), width: Math.abs(x - press.x), height: Math.abs(y - press.y) };
        if (!b) press.range = null;
      } else if (!press && !picked) over = at(x, y);
      mark();
    } else if (event.type === 'mouseup' && press) {
      const done = press;
      press = null;
      if (done.rect && done.rect.width > 5 && done.rect.height > 5) {
        const words = done.range ? done.range.toString().trim() : '', b = done.rect;
        let el = done.range ? done.range.commonAncestorContainer : at(b.left + b.width / 2, b.top + b.height / 2) || document.body;
        if (el.nodeType !== 1) el = el.parentElement;
        if (!words) while (el.parentElement && el !== document.body) {
          const r = el.getBoundingClientRect();
          if (r.left <= b.left + 1 && r.top <= b.top + 1 && r.right >= b.left + b.width - 1 && r.bottom >= b.top + b.height - 1) break;
          el = el.parentElement;
        }
        return pick(el, inside(el, b), words);
      }
      const pin = pins.find((p) => x >= p.x && x <= p.x + 30 && y >= p.y && y <= p.y + 30);
      if (pin) return tell({ kind: 'pin', id: pin.id });
      const el = at(x, y);
      if (el) pick(el);
    }
  };
  const key = (event) => {
    if (!on || !event.isTrusted || event.key !== 'ArrowUp') return;
    const from = picked ? picked.el : over, up = from && from.parentElement;
    if (!up || up === document.body || up === document.documentElement) return;
    event.preventDefault();
    event.stopImmediatePropagation();
    if (event.type !== 'keydown') return;
    if (picked) pick(up); else { over = up; mark(); }
  };
  for (const type of ['mousedown', 'mouseup', 'mousemove', 'click', 'dblclick', 'auxclick', 'contextmenu', 'pointerdown', 'pointerup', 'pointermove', 'touchstart', 'touchend', 'touchmove', 'dragstart', 'mouseover', 'mouseout', 'pointerover', 'pointerout'])
    window.addEventListener(type, mouse, { capture: true, passive: false });
  for (const type of ['keydown', 'keyup']) window.addEventListener(type, key, true);
  for (const type of ['scroll', 'resize', 'hashchange']) window.addEventListener(type, soon, true);
  setInterval(() => { if (on) soon(); }, 300);
  window.__stellarNotes = {
    on(colours) {
      look = colours;
      if (!host) { host = document.createElement('div'); host.style.cssText = 'all:initial;position:fixed;inset:0;z-index:2147483647;pointer-events:none'; root = host.attachShadow({ mode: 'closed' }); layer = document.createElement('div'); root.append(layer); }
      if (!on) { paused = document.getAnimations().filter((a) => a.playState === 'running' && a.effect && a.effect.getTiming().iterations === Infinity); paused.forEach((a) => a.pause()); }
      on = true;
      told = laid = '';
      draw();
    },
    off() { on = false; over = picked = press = named = null; told = laid = ''; paused.forEach((a) => { try { a.play(); } catch (error) {} }); paused = []; if (host) host.remove(); },
    set(list) { notes = list; missed.clear(); draw(); },
    drop() { picked = null; mark(); },
    go(note) {
      if (note.place && note.place !== location.hash) location.hash = note.place;
      setTimeout(() => { const el = find(note); if (el) { const r = el.getBoundingClientRect(); if (r.bottom < 0 || r.top > innerHeight) el.scrollIntoView({ block: 'center' }); } draw(); }, 60);
    },
  };
})())js";

constexpr float kBoxWidth = 392.0f;

} // namespace

void App::setup_notes() {
    page_notes_ = PageNoteStore(workspace_.root());
    page_notes_.load();
    settle_old_notes();
    Rcustom_set_paint_callback(id("code.web.frame"), [](Rid, RPainter* painter, float width, float height, void* user) {
        float c[4];
        Rwidget_get_color(static_cast<App*>(user)->id("code.editor"), R_COLOR_BORDER, &c[0], &c[1], &c[2], &c[3]);
        Rdraw_rect_outline(painter, 0.0f, 0.0f, width, height, 14.0f, 1.0f, c[0], c[1], c[2], c[3]);
    }, this);
    Rcustom_set_paint_callback(id("code.web.mark"), [](Rid widget, RPainter* painter, float width, float height, void* user) { static_cast<App*>(user)->paint_note_mark(widget, painter, width, height); }, this);
    const auto editor = id("notes.text");
    Rtext_editor_set_line_numbers(editor, R_FALSE);
    Rwidget_set_event_callback(editor, [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
        if (event->key == R_KEY_ESCAPE) { app.encore_pending_.push_back([&app] { app.close_note_box(); }); return R_TRUE; }
        if ((event->key == R_KEY_ENTER || event->key == R_KEY_KP_ENTER) && !(event->modifiers & R_MOD_SHIFT)) {
            const bool now = (event->modifiers & R_MOD_CTRL) != 0;
            app.encore_pending_.push_back([&app, now] { if (app.note_retype_) app.save_retyped(); else app.add_note(now); });
            return R_TRUE;
        }
        return R_FALSE;
    }, this);
}

// Another workspace came on screen. The one that was left gets its pages back as the agent left them.
void App::notes_workspace_changed() {
    set_annotating(false);
    page_notes_ = PageNoteStore(workspace_.root());
    page_notes_.load();
    settle_old_notes();
}

// What Stellar was closed in the middle of: a look at "before" is over, and a run that is no longer
// there is settled with what it recorded.
void App::settle_old_notes() {
    restore_notes();
    bool changed = false;
    for (auto& note : page_notes_.notes) {
        if (!note.running()) continue;
        const auto* task = checkpoint_store_.find(note.checkpoint);
        if ((task && task->finished_at == 0) || note_run_going(note.checkpoint)) continue;
        std::vector<PageNote*> group;
        for (auto& other : page_notes_.notes) if (other.running() && other.checkpoint == note.checkpoint) group.push_back(&other);
        const auto steps = task ? checkpoint_store_.steps(note.checkpoint).size() : 0;
        if (steps > 0) settle_page_notes(group, std::vector<int>(steps, -1));
        else for (auto* other : group) other->state = "new";
        changed = true;
    }
    if (changed) save_notes();
}

void App::save_notes() {
    try { page_notes_.save(); } catch (const std::exception& error) { set_status(std::string("The notes could not be saved · ") + error.what()); }
}

std::string App::noted_page() const {
    if (current_code_path_.empty() || code_kind_ != CodeKind::Html) return {};
    return fs::relative(current_code_path_, workspace_.root()).generic_string();
}

std::vector<PageNote*> App::notes_here() {
    std::vector<PageNote*> out;
    const auto page = noted_page();
    if (!page.empty()) for (auto& note : page_notes_.notes) if (note.page == page) out.push_back(&note);
    return out;
}

void App::set_annotating(bool on) {
    if (on && (!Rwidget_is_valid(web_view_) || noted_page().empty())) return;
    if (on == annotating_) return;
    annotating_ = on;
    clear_note_mark();
    notes_signature_.clear();
    notes_page_signature_.clear();
    if (on) {
        set_web_full(false);
        // The page gets the room of the file tree, which comes back afterwards.
        notes_fold_files_ = Rwidget_get_visibility(id("files.column")) == R_VISIBLE;
        if (notes_fold_files_) Rwidget_set_visibility(id("files.column"), R_COLLAPSED);
        annotate_page();
        Rwidget_focus(web_view_);
    } else {
        close_note_box();
        restore_notes();
        if (Rwidget_is_valid(web_view_)) Rweb_view_run_javascript(web_view_, "window.__stellarNotes && __stellarNotes.off()", nullptr, nullptr);
        if (std::exchange(notes_fold_files_, false)) Rwidget_set_visibility(id("files.column"), R_VISIBLE);
    }
    Rwidget_set_visibility(id("notes.panel"), on ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_tooltip(id("code.annotate"), on ? "Done annotating" : "Annotate: point at what should change, and send it to the agent");
    Rwidget_set_accessible_name(id("code.annotate"), on ? "Done annotating" : "Annotate");
    Rbutton_set_style(id("code.annotate"), on ? R_BUTTON_PRIMARY : R_BUTTON_DEFAULT);
    for (auto& icon : nav_icons_) if (icon.row == id("code.annotate")) icon.filled = on;
    Rwidget_invalidate(id("code.annotate.icon"));
}

// The page is new (it was loaded, or read again): it is told again what it shows.
void App::annotate_page() {
    if (!annotating_ || !Rwidget_is_valid(web_view_)) return;
    Rweb_view_run_javascript(web_view_, kNotesPage, nullptr, nullptr);
    Rweb_view_run_javascript(web_view_, ("__stellarNotes.on(" + notes_page_colours() + ")").c_str(), nullptr, nullptr);
    notes_page_signature_.clear();
    clear_note_mark();
    if (Rwidget_get_visibility(id("notes.box")) == R_VISIBLE) close_note_box();   // what it pointed at is gone
}

// What is pointed at, over the page: there as soon as the page has said where it is.
void paint_page_mark(Rid widget, RPainter* painter, float width, float height, const std::array<float, 4>& mark, const std::string& name) {
    if (mark[2] < 0.5f || mark[3] < 0.5f) return;
    float c[4], on[4];
    Rwidget_get_color(widget, R_COLOR_ACCENT, &c[0], &c[1], &c[2], &c[3]);
    Rwidget_get_color(widget, R_COLOR_ACCENT_TEXT, &on[0], &on[1], &on[2], &on[3]);
    const float x = mark[0] - 4.0f, y = mark[1] - 4.0f, w = mark[2] + 8.0f, h = mark[3] + 8.0f;
    Rdraw_push_clip_rect(painter, 0.0f, 0.0f, width, height);
    Rdraw_rect_outline(painter, x - 4.0f, y - 4.0f, w + 8.0f, h + 8.0f, 12.0f, 4.0f, c[0], c[1], c[2], 0.18f);
    Rdraw_rect_outline(painter, x, y, w, h, 8.0f, 2.0f, c[0], c[1], c[2], 1.0f);
    if (!name.empty()) {
        float tw = 0.0f, th = 0.0f;
        Rfont_measure_text(R_INVALID_ID, 12.0f, name.c_str(), &tw, &th);
        const float lx = std::round(std::clamp(x, 6.0f, std::max(6.0f, width - tw - 24.0f))), ly = std::round(y > 36.0f ? y - 30.0f : std::min(height - 30.0f, y + h + 6.0f));
        Rdraw_rect(painter, lx, ly, tw + 18.0f, 24.0f, 6.0f, c[0], c[1], c[2], 1.0f);
        Rdraw_text(painter, R_INVALID_ID, 12.0f, lx + 9.0f, std::round(ly + (24.0f - th) * 0.5f), name.c_str(), on[0], on[1], on[2], on[3]);
    }
    Rdraw_pop_clip_rect(painter);
}

void App::paint_note_mark(Rid widget, RPainter* painter, float width, float height) {
    if (annotating_) paint_page_mark(widget, painter, width, height, note_mark_, note_mark_name_);
}

const char* notes_page_script() { return kNotesPage; }

std::string App::notes_page_colours() const {
    const auto content = Rwindow_get_content(window_);
    return nlohmann::json{{"accent", hex(content, R_COLOR_ACCENT)}, {"on", hex(content, R_COLOR_ACCENT_TEXT)}}.dump();
}

void App::clear_note_mark() {
    note_mark_ = {};
    note_mark_name_.clear();
    Rwidget_invalidate(id("code.web.mark"));
}

// What the page says of itself is only where the person pointed: nothing is done with it until they write.
void App::note_message(const std::string& said) {
    if (!annotating_) return;
    const auto data = nlohmann::json::parse(said, nullptr, false);
    if (!data.is_object()) return;
    try {
        const auto kind = data.value("kind", "");
        if (kind == "mark") {
            const auto rect = data.value("rect", std::vector<float>{});
            const float zoom = Rweb_view_get_zoom(web_view_);
            note_mark_ = {};
            if (rect.size() == 4) for (size_t i = 0; i < 4; ++i) note_mark_[i] = std::isfinite(rect[i]) ? std::clamp(rect[i] * zoom, -20000.0f, 20000.0f) : 0.0f;
            note_mark_name_ = cut(data.value("name", ""), 120);
            return Rwidget_invalidate(id("code.web.mark"));
        }
        if (kind == "pin") {
            const int chosen = data.value("id", 0);
            if (auto* note = page_notes_.find(chosen); note && note->open()) open_note_box(chosen);
            return;
        }
        if (kind != "pick" || notes_running()) return;
        // Words left in the box when another spot is pointed at are a note already.
        if (Rwidget_get_visibility(id("notes.box")) == R_VISIBLE && !note_retype_ && !trimmed(Rtext_editor_get_text(id("notes.text"))).empty()) add_note(false);
        PageNote note;
        note.page = noted_page();
        note.name = cut(data.value("name", ""), 90);
        note.selector = cut(data.value("selector", ""), 600);
        note.html = cut(data.value("html", ""), 300);
        note.words = cut(data.value("words", ""), 2000);
        note.place = cut(data.value("place", ""), 200);
        if (const auto& area = data["area"]; area.is_array() && area.size() == 4) for (size_t i = 0; i < 4; ++i) note.area[i] = area[i].get<float>();
        note.window = data.value("window", std::array<int, 2>{});
        note_pick_ = std::move(note);
        note_raw_ = data.value("raw", "");
        const auto rect = data.value("rect", std::array<float, 4>{});
        const float zoom = Rweb_view_get_zoom(web_view_);
        for (size_t i = 0; i < 4; ++i) note_rect_[i] = std::isfinite(rect[i]) ? std::clamp(rect[i] * zoom, -20000.0f, 20000.0f) : 0.0f;
    } catch (const nlohmann::json::exception&) {
        return;
    }
    take_note_picture();
    open_note_box(0);
}

// The spot with a little around it, out of the picture of the page that is on screen: the window is not
// drawn again for it, so the box opens at once.
void App::take_note_picture() {
    note_pixels_.clear();
    constexpr float kAround = 48.0f;
    int width = 0, height = 0;
    auto* pixels = Rweb_view_copy_picture(web_view_, note_rect_[0] - kAround, note_rect_[1] - kAround, note_rect_[2] + 2.0f * kAround, note_rect_[3] + 2.0f * kAround, &width, &height);
    if (!pixels) return;
    if (width > 8 && height > 8) {
        note_pixels_size_ = {width, height};
        note_pixels_.assign(pixels, pixels + static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    }
    Rpixels_free(pixels);
}

// ---- The box: what should change here ------------------------------------------------------------

void App::open_note_box(int edited) {
    note_edit_ = edited;
    note_retype_ = false;
    const auto* note = edited ? page_notes_.find(edited) : &note_pick_;
    if (!note) return;
    Rlabel_set_text(id("notes.box.name"), note->name.c_str());
    const auto editor = id("notes.text");
    Rtext_editor_set_text(editor, edited ? note->text.c_str() : "");
    Rtext_editor_set_placeholder(editor, "What should change here?");
    if (edited) note_rect_ = {0.0f, 0.0f, 0.0f, 0.0f};
    dress_note_box();
    Rwidget_set_visibility(id("notes.box"), R_VISIBLE);
    Rwidget_focus(editor);
    Rtext_editor_set_cursor(editor, Rtext_editor_get_line_count(editor) - 1, 100000);
}

void App::dress_note_box() {
    const auto show = [&](const char* name, bool on) { Rwidget_set_visibility(id(name), on ? R_VISIBLE : R_COLLAPSED); };
    show("notes.retype", !note_retype_ && !note_edit_ && !trimmed(note_raw_).empty());
    show("notes.retype.hint", note_retype_);
    show("notes.now", !note_retype_);
    Rbutton_set_text(id("notes.add"), note_retype_ ? "Save" : note_edit_ ? "Save note" : "Add note");
    // Under what it speaks of, over it when there is no room, and inside the page always.
    float x, y, width, height;
    Rwidget_get_rect(id("code.web.stage"), &x, &y, &width, &height);
    constexpr float kTall = 154.0f;
    const bool placed = note_rect_[2] > 0.0f;
    const float left = placed ? std::clamp(note_rect_[0] - 4.0f, 12.0f, std::max(12.0f, width - kBoxWidth - 12.0f)) : std::max(12.0f, (width - kBoxWidth) * 0.5f);
    const float below = note_rect_[1] + note_rect_[3] + 14.0f, above = note_rect_[1] - kTall - 14.0f;
    const float top = !placed ? std::max(12.0f, height * 0.5f - kTall) : below + kTall < height - 12.0f ? std::max(12.0f, below) : above > 12.0f ? above : std::max(12.0f, height - kTall - 12.0f);
    Rslot_set_padding(id("notes.box"), left, top, 0.0f, 0.0f);
}

void App::close_note_box() {
    if (Rwidget_get_visibility(id("notes.box")) != R_VISIBLE) return;
    Rwidget_set_visibility(id("notes.box"), R_COLLAPSED);
    note_retype_ = false;
    note_edit_ = 0;
    note_pixels_.clear();
    if (!Rwidget_is_valid(web_view_)) return;
    Rweb_view_run_javascript(web_view_, "window.__stellarNotes && __stellarNotes.drop()", nullptr, nullptr);
    if (annotating_) Rwidget_focus(web_view_);
}

void App::add_note(bool send) {
    const auto words = trimmed(Rtext_editor_get_text(id("notes.text")));
    if (words.empty()) return set_status("Say what should change here");
    int made = note_edit_;
    if (auto* note = page_notes_.find(note_edit_)) note->text = words;
    else {
        auto fresh = note_pick_;
        fresh.id = made = page_notes_.next_id();
        fresh.text = words;
        if (!note_pixels_.empty()) {
            const auto folder = workspace_.root() / ".stellar" / "page-notes";
            std::error_code error;
            fs::create_directories(folder, error);
            const auto file = "note-" + std::to_string(made) + ".png";
            if (Rimage_save_png((folder / file).string().c_str(), note_pixels_.data(), note_pixels_size_[0], note_pixels_size_[1])) fresh.picture = ".stellar/page-notes/" + file;
        }
        page_notes_.notes.push_back(std::move(fresh));
    }
    save_notes();
    close_note_box();
    if (send) send_notes({made});
}

// The words of an element written over, straight in the file.
void App::save_retyped() {
    const auto words = trimmed(Rtext_editor_get_text(id("notes.text")));
    const auto old = trimmed(note_raw_);
    if (words == old) return close_note_box();
    if (words.empty()) return set_status("Leave a note to take it out · its words cannot be empty");
    const auto path = current_code_path_;
    try {
        const auto source = read_file(path);
        int places = 0;
        const auto made = retype_text(source, old, words, places);
        if (!made) return set_status(places > 1 ? "Those words are in " + std::to_string(places) + " places of the file · leave a note instead" : "Those words are not written in this file as they are shown · leave a note instead");
        write_file(path, *made);
        set_status("Saved in " + path.filename().string());
        offer_undo("Undo", [this, path, source, made = *made] {
            try {
                if (read_file(path) != made) return set_status("The file changed since · it was left as it is");
                write_file(path, source);
                set_status("Put back");
            } catch (const std::exception& error) { set_status(error.what()); }
        });
    } catch (const std::exception& error) {
        return set_status(error.what());
    }
    close_note_box();
}

// ---- The run -------------------------------------------------------------------------------------

// Its run is on screen, behind another chat, or behind another workspace.
bool App::note_run_going(const std::string& checkpoint) const {
    if (checkpoint.empty()) return false;
    if (active_checkpoint_id_ == checkpoint) return true;
    const auto has = [&](const auto& runs) { return std::any_of(runs.begin(), runs.end(), [&](const auto& run) { return run->checkpoint_id == checkpoint; }); };
    return has(encore_runs_) || has(detached_runs_);
}

bool App::notes_running() {
    return std::any_of(page_notes_.notes.begin(), page_notes_.notes.end(), [](const auto& note) { return note.running(); });
}

// The notes go together to the chat that last changed the page, or to one of their own.
void App::send_notes(std::vector<int> chosen) {
    if (lead_process_->running()) return set_status("The agent is working · send the notes when it lands");
    if (run_mode_ != RunMode::Build) return set_status("Switch the run setup to Build: the agent changes the page");
    if (!active_mission_id_.empty()) return set_status("Return from the isolated task first · the page is in the workspace");
    restore_notes();
    const auto page = noted_page();
    std::vector<PageNote> sent;
    for (const int one : chosen) if (const auto* note = page_notes_.find(one); note && note->open() && note->page == page) sent.push_back(*note);
    if (sent.empty()) return;
    std::string prompt;
    try { prompt = page_notes_prompt(page, sent, read_file(current_code_path_)); } catch (const std::exception& error) { return set_status(error.what()); }
    std::string thread;
    std::int64_t newest = -1;
    for (const auto& task : checkpoint_store_.checkpoints()) {
        if (task.created_at <= newest || std::none_of(task.changes.begin(), task.changes.end(), [&](const auto& change) { return change.path == page; })) continue;
        if (const auto chat = review_thread(task.id); !chat.empty()) {
            const auto* saved = thread_store_.find(chat);
            if (chat != current_thread_id_ && (!saved || saved->archived)) continue;
            thread = chat;
            newest = task.created_at;
        }
    }
    const auto back = active_view(id("center.tabs"));
    if (encore_.on) leave_encore();
    if (!thread.empty()) { if (thread != current_thread_id_ && !switch_chat(thread)) return; }
    else if (!thread_messages_.empty()) new_thread();
    const bool fresh = thread.empty();
    const bool started = send_words(prompt) && lead_process_->running();
    if (started && fresh) {
        run_title_ = "Notes on " + current_code_path_.filename().string();
        Rlabel_set_text(id("run.title"), cut(run_title_, 36).c_str());
        save_thread();
    }
    set_active_view(id("center.tabs"), back);
    if (!started) return;   // send_words said why, and the words wait in the composer
    for (size_t i = 0; i < sent.size(); ++i) if (auto* note = page_notes_.find(sent[i].id)) {
        note->state = i ? "waiting" : "working";
        note->thread = current_thread_id_;
        note->checkpoint = active_checkpoint_id_;
    }
    save_notes();
    if (annotating_) Rwidget_focus(web_view_);
    set_status(sent.size() == 1 ? "Your note is with the agent" : "Your notes are with the agent");
}

// While a run works: which note it is on. When it ends: what it changed for each.
void App::follow_notes() {
    std::string checkpoint, thread;
    for (const auto& note : page_notes_.notes) if (note.running()) { checkpoint = note.checkpoint; thread = note.thread; break; }
    if (checkpoint.empty()) return;
    const std::vector<ClaudeEvent>* events = thread == current_thread_id_ ? &run_events_ : nullptr;
    for (const auto& run : encore_runs_) if (run->root == workspace_.root() && run->checkpoint_id == checkpoint) events = &run->events;
    const bool going = note_run_going(checkpoint);
    // (a task joins the list when it ends)
    const auto* task = checkpoint_store_.find(checkpoint);
    const bool ended = task ? task->finished_at > 0 : !going;
    if (!ended && (!events || events->size() == notes_seen_)) return;
    notes_seen_ = events ? events->size() : 0;
    std::vector<PageNote*> group;
    for (auto& note : page_notes_.notes) if (note.checkpoint == checkpoint && note.running()) group.push_back(&note);
    static const std::vector<CheckpointStep> none;
    const auto& steps = task || going ? checkpoint_store_.steps(checkpoint) : none;
    int current = -1;
    const auto owner = events ? page_note_steps(*events, steps, group.size(), current) : std::vector<int>(steps.size(), -1);
    if (!ended) {
        for (size_t i = 0; i < group.size(); ++i) group[i]->state = static_cast<int>(i) == std::max(0, current) ? "working" : static_cast<int>(i) < current ? "landed" : "waiting";
        return;
    }
    notes_seen_ = 0;
    const bool failed = !task || task->status == "error" || task->status == "stopped" || task->status == "interrupted";
    settle_page_notes(group, owner);
    // A run that broke off leaves what it did not come to as it was: to be sent again.
    if (failed) for (auto* note : group) if (note->state == "nothing") note->state = "new";
    save_notes();
    const auto done = std::count_if(group.begin(), group.end(), [](const auto* note) { return note->state == "done"; });
    if (failed) set_status("The run broke off · the notes it did not come to wait here");
    else if (annotating_) set_status(done ? "Look at each change, then keep it or undo it" : "The agent changed nothing for these notes");
}

// ---- Before, after, keep, undo -------------------------------------------------------------------

// Its own changes, or with those of the notes that cannot be told from it.
std::vector<PageNote*> App::note_group(int one) {
    std::vector<PageNote*> out;
    if (auto* note = page_notes_.find(one)) {
        out.push_back(note);
        for (const int other : note->together) if (auto* also = page_notes_.find(other); also && also->checkpoint == note->checkpoint) out.push_back(also);
    }
    return out;
}

bool App::swap_note(int one, bool before) {
    const auto group = note_group(one);
    if (group.empty() || group.front()->before == before) return !group.empty();
    if (lead_process_->running()) { set_status("The agent is working · wait until it lands"); return false; }
    std::vector<std::string> written;
    try {
        written = swap_page_note(checkpoint_store_, workspace_.root(), *group.front(), before);
    } catch (const std::exception& error) {
        set_status(std::string(error.what()) + " · undo the later one first");
        return false;
    }
    for (auto* note : group) note->before = before;
    save_notes();
    // At once, not when the watch over the files comes by.
    if (annotating_ && Rwidget_is_valid(web_view_)) {
        if (std::find(written.begin(), written.end(), noted_page()) != written.end()) {
            open_file_written();
            show_web_preview();
        } else Rweb_view_reload(web_view_);
    }
    return true;
}

// Every look at "before" ends: the files are again as the agent left them.
void App::restore_notes() {
    for (size_t i = page_notes_.notes.size(); i-- > 0;) if (page_notes_.notes[i].before && page_notes_.notes[i].state == "done") swap_note(page_notes_.notes[i].id, false);
}

// The task's own record follows what was undone here, so Review does not show what is gone.
void App::record_note(int one, bool without) {
    const auto* note = page_notes_.find(one);
    if (!note) return;
    std::set<std::string> files;
    const auto& steps = checkpoint_store_.steps(note->checkpoint);
    for (const auto step : note->steps) if (step >= 1 && step <= steps.size()) for (const auto& change : steps[step - 1].changes) files.insert(change.path);
    for (const auto& file : files) {
        try { if (const auto left = task_without_note(checkpoint_store_, *note, file, without)) checkpoint_store_.set_after(note->checkpoint, file, *left); } catch (const std::exception&) {}
    }
    refresh_checkpoint_history(selected_checkpoint_id_);
}

void App::settle_note(int one, bool keep) {
    if (!swap_note(one, !keep)) return;
    for (auto* note : note_group(one)) note->state = keep ? "kept" : "undone";
    if (!keep) record_note(one, true);
    save_notes();
}

void App::note_again(int one) {
    // What was undone comes back, to be decided again.
    if (!swap_note(one, false)) return;
    for (auto* note : note_group(one)) note->state = "done";
    record_note(one, false);
    save_notes();
}

// ---- The list beside the page --------------------------------------------------------------------

void App::render_notes_panel() {
    const auto here = notes_here();
    const auto is = [](const PageNote* note, const char* state) { return note->state == state; };
    const auto many = [&](const char* state) { return static_cast<size_t>(std::count_if(here.begin(), here.end(), [&](const auto* note) { return is(note, state); })); };
    const bool running = std::any_of(here.begin(), here.end(), [](const auto* note) { return note->running(); });
    const auto open = many("new"), done = many("done"), landed = many("landed");
    std::string signature = std::to_string(theme_index_) + (lead_process_->running() ? "r" : "");
    for (const auto* note : here) signature += "|" + std::to_string(note->id) + note->state + (note->before ? "b" : "") + note->text;
    if (signature == notes_signature_) return;
    notes_signature_ = signature;
    notes_page_signature_.clear();

    const auto body = id("notes.body"), foot = id("notes.foot");
    float ignored = 0.0f, offset = 0.0f;
    Rscroll_box_get_offset(id("notes.scroll"), &ignored, &offset);
    Rwidget_clear_children(body);
    Rwidget_clear_children(foot);
    note_callbacks_.clear();
    const auto button = [&](Rid parent, const std::string& words, controls::Button kind, std::function<void()> run, const char* tooltip = nullptr) {
        const auto made = Rwidget_add_child(parent, controls::button(words.c_str(), kind));
        if (tooltip) Rwidget_set_tooltip(made, tooltip);
        note_callbacks_.push_back(std::move(run));
        Rwidget_set_user_handle(made, reinterpret_cast<void*>(note_callbacks_.size()));
        Rbutton_set_clicked_callback(made, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (at > 0 && at <= app.note_callbacks_.size()) app.encore_pending_.push_back(app.note_callbacks_[at - 1]);
        }, this);
        Rslot_set_valign(made, R_VALIGN_CENTER);
        return made;
    };
    const auto head = [&](const std::string& title, const std::string& words) {
        const auto block = box(body, true, 6.0f);
        Rlabel_set_font(label(block, title, "title display", 22.0f, true), display_font());
        label(block, words, "muted", 0.0f, true);
    };
    if (here.empty()) {
        head("Point at what you would change.", "The page holds still: a click here points, it presses nothing.");
        const auto ways = box(body, true, 0.0f);
        const auto way = [&](const char* how, const char* what) {
            Rwidget_set_accessible_hidden(Rwidget_add_child(ways, Rwidget_create(R_WIDGET_SEPARATOR)), R_TRUE);
            const auto row = box(ways, false, 10.0f);
            Rslot_set_padding(row, 0, 10, 0, 10);
            const auto key = label(row, how);
            Rwidget_set_size(key, 76.0f, -1.0f);
            Rslot_set_valign(key, R_VALIGN_TOP);
            Rslot_set_fill(label(row, what, "muted", 0.0f, true), 1.0f);
        };
        way("Click", "An element");
        way("Drag", "An area, or across some words");
        way("↑", "What holds it: the word, the line, the whole card");
        way("← →", "Still turn the page's slides");
        label(body, "Notes stay with the page. Esc ends annotating.", "muted", 13.0f, true);
        return;
    }
    if (running) head(landed ? std::to_string(landed) + " of " + std::to_string(many("working") + many("waiting") + landed) + " changed." : "The agent is on it.", "The page changes as each one lands. You can go on elsewhere.");
    else if (done) head(done == 1 ? "Look at the change." : "Look at each change.", "Compare it in its place, then keep it, or undo only that one.");
    else if (open) head(number_word(open, true) + (open == 1 ? " note on this page." : " notes on this page."), open == 1 ? "It goes to the agent with a picture of the spot." : "They go together, as one run. Each comes back to its own pin.");
    else head("All settled.", "What you kept is in the file. What you undid is as it was.");

    size_t number = 0;
    for (const auto* note : here) {
        ++number;
        const int one = note->id;
        const auto card = Rwidget_add_child(body, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_padding(card, 12, 11, 12, 11);
        Rborder_set_corner_radius(card, 12, 12, 12, 12);
        Rwidget_set_color_role(card, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
        if (is(note, "working")) Rborder_set_outline_role(card, 2, R_COLOR_ACCENT, 1.0f);
        const auto stack = box(card, true, 8.0f);
        const auto row = box(stack, false, 10.0f);
        const bool good = is(note, "done") || is(note, "kept") || is(note, "landed");
        const auto pin = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(pin, 22.0f, 22.0f);
        Rborder_set_corner_radius(pin, 11, 11, 11, 3);
        Rwidget_set_color_role(pin, R_COLOR_PANEL, good ? R_COLOR_SUCCESS : note->open() || is(note, "working") ? R_COLOR_ACCENT : R_COLOR_TEXT_DISABLED, 1.0f);
        Rslot_set_valign(pin, R_VALIGN_TOP);
        const auto sign = label(pin, good ? "✓" : is(note, "undone") ? "↺" : std::to_string(number), nullptr, 12.0f);
        Rslot_set_halign(sign, R_HALIGN_CENTER);
        Rwidget_set_color_role(sign, R_COLOR_TEXT, R_COLOR_ACCENT_TEXT, 1.0f);
        const auto words = box(row, true, 2.0f);
        Rslot_set_fill(words, 1.0f);
        label(words, note->text, nullptr, 0.0f, true);
        std::string under = note->name;
        if (is(note, "working")) under = "Changing it now";
        else if (is(note, "waiting")) under = "Waits its turn";
        else if (is(note, "kept")) under = "Kept";
        else if (is(note, "undone")) under = "Undone";
        else if (is(note, "nothing")) under = "The agent changed nothing for it. Its chat says why.";
        else if (is(note, "done") && !note->together.empty()) under = "Changed together with the others: they are kept or undone as one";
        label(words, under, "muted", 13.0f, true);
        if (running) continue;
        if (note->open()) {
            const auto tools = box(stack, false, 2.0f);
            Rslot_set_halign(tools, R_HALIGN_RIGHT);
            button(tools, "Show", controls::Button::Inline, [this, one] { show_note(one); }, "Go to its place in the page");
            button(tools, "Edit", controls::Button::Inline, [this, one] { show_note(one); open_note_box(one); });
            button(tools, "Remove", controls::Button::Inline, [this, one] { remove_note(one); });
        } else if (is(note, "done")) {
            const auto tools = box(stack, false, 6.0f);
            const auto frame = Rwidget_add_child(tools, Rwidget_create(R_WIDGET_BORDER));
            Rborder_set_padding(frame, 2, 2, 2, 2);
            Rborder_set_corner_radius(frame, 8, 8, 8, 8);
            Rborder_set_outline_role(frame, 1, R_COLOR_BORDER, 1.0f);
            Rslot_set_valign(frame, R_VALIGN_CENTER);
            const auto two = box(frame, false, 2.0f);
            for (const bool before : {true, false}) {
                const auto side = button(two, before ? "Before" : "After", controls::Button::Flat, [this, one, before] { show_note(one); swap_note(one, before); }, before ? "The page without this change" : "The page with it");
                controls::set_segment(side, note->before == before);
                Rwidget_set_size(side, -1.0f, 26.0f);
            }
            Rslot_set_fill(Rwidget_add_child(tools, Rwidget_create(R_WIDGET_SPACER)), 1.0f);
            button(tools, "Undo", controls::Button::Inline, [this, one] { settle_note(one, false); }, "Take back only what this note changed");
            button(tools, "Keep", controls::Button::Secondary, [this, one] { settle_note(one, true); });
        } else if (is(note, "undone")) {
            const auto tools = box(stack, false, 2.0f);
            Rslot_set_halign(tools, R_HALIGN_RIGHT);
            button(tools, "Bring it back", controls::Button::Inline, [this, one] { note_again(one); });
        } else if (is(note, "nothing")) {
            const auto tools = box(stack, false, 2.0f);
            Rslot_set_halign(tools, R_HALIGN_RIGHT);
            button(tools, "Open its chat", controls::Button::Inline, [this, thread = note->thread] { open_captain_chat(workspace_.root(), thread); });
            button(tools, "Ask again", controls::Button::Inline, [this, one] { if (auto* again = page_notes_.find(one)) again->state = "new"; save_notes(); });
        }
    }
    const auto wide = [](Rid made) { Rslot_set_halign(made, R_HALIGN_FILL); Rwidget_set_size(made, -1.0f, 36.0f); };
    if (running) {
        wide(button(foot, "Follow it in its chat", controls::Button::Secondary, [this] {
            for (const auto& note : page_notes_.notes) if (note.running()) return open_captain_chat(workspace_.root(), std::string(note.thread));
        }));
    } else {
        if (done) wide(button(foot, done == 1 ? "Keep it" : done == here.size() ? "Keep everything" : "Keep the rest", open ? controls::Button::Secondary : controls::Button::Primary, [this] {
            std::vector<int> all;
            for (const auto* note : notes_here()) if (note->state == "done") all.push_back(note->id);
            for (const int one : all) if (const auto* note = page_notes_.find(one); note && note->state == "done") settle_note(one, true);
        }));
        if (open) {
            const auto send = button(foot, open == 1 ? "Send the note" : "Send " + std::to_string(open) + " notes", controls::Button::Primary, [this] {
                std::vector<int> all;
                for (const auto* note : notes_here()) if (note->open()) all.push_back(note->id);
                send_notes(all);
            });
            wide(send);
            Rwidget_set_enabled(send, !lead_process_->running());
            label(foot, lead_process_->running() ? "The agent is working in a chat. They can go when it lands." : "To the chat that last changed this page, or a new one. With each note go a picture of the spot and its place in the file.", "muted", 12.0f, true);
        }
        if (!done && !open) wide(button(foot, "Annotate again", controls::Button::Primary, [this] { clear_settled_notes(); }));
    }
    Rscroll_box_set_offset(id("notes.scroll"), 0.0f, offset);
}

void App::show_note(int one) {
    const auto* note = page_notes_.find(one);
    if (!note || !Rwidget_is_valid(web_view_)) return;
    const nlohmann::json where{{"selector", note->selector}, {"words", note->words}, {"place", note->place}};
    Rweb_view_run_javascript(web_view_, ("window.__stellarNotes && __stellarNotes.go(" + where.dump(-1, ' ', true, nlohmann::json::error_handler_t::replace) + ")").c_str(), nullptr, nullptr);
}

void App::remove_note(int one) {
    const auto at = std::find_if(page_notes_.notes.begin(), page_notes_.notes.end(), [&](const auto& note) { return note.id == one; });
    if (at == page_notes_.notes.end()) return;
    const auto gone = *at;
    page_notes_.notes.erase(at);
    save_notes();
    offer_undo("Undo remove", [this, gone] {
        if (page_notes_.find(gone.id)) return;
        page_notes_.notes.push_back(gone);
        save_notes();
    });
}

void App::clear_settled_notes() {
    const auto page = noted_page();
    std::erase_if(page_notes_.notes, [&](const auto& note) {
        if (note.page != page || note.open() || note.running() || note.state == "done") return false;
        std::error_code error;
        if (note.picture.rfind(".stellar/page-notes/note-", 0) == 0) fs::remove(workspace_.root() / note.picture, error);
        return true;
    });
    save_notes();
}

bool App::notes_action(const std::string& name) {
    if (name == "code.annotate") { set_annotating(!annotating_); return true; }
    if (name.rfind("notes.", 0) != 0) return false;
    if (name == "notes.add") { if (note_retype_) save_retyped(); else add_note(false); }
    else if (name == "notes.now") add_note(true);
    else if (name == "notes.cancel") close_note_box();
    else if (name == "notes.retype") {
        note_retype_ = true;
        const auto editor = id("notes.text");
        Rtext_editor_set_text(editor, trimmed(note_raw_).c_str());
        dress_note_box();
        Rwidget_focus(editor);
        Rtext_editor_select_all(editor);
    }
    return true;
}

// Once a frame.
void App::pump_notes() {
    follow_notes();
    const bool page = active_view(id("center.tabs")) == 1 && Rwidget_get_visibility(id("code.web")) == R_VISIBLE;
    // Another file, or its source: annotating was about this page.
    if (annotating_ && (!page || !Rwidget_is_valid(web_view_) || noted_page() != notes_shown_page_)) {
        if (active_view(id("center.tabs")) != 1) return;   // only away for a moment: it is there when they come back
        set_annotating(false);
    }
    notes_shown_page_ = noted_page();
    if (!annotating_) return;
    render_notes_panel();
    // The pins, told to the page when they change.
    const auto content = Rwindow_get_content(window_);
    const auto accent = hex(content, R_COLOR_ACCENT), good = hex(content, R_COLOR_SUCCESS), quiet = hex(content, R_COLOR_TEXT_DISABLED);
    auto list = nlohmann::json::array();
    size_t number = 0;
    for (const auto* note : notes_here()) {
        ++number;
        const bool fine = note->state == "done" || note->state == "kept" || note->state == "landed";
        list.push_back({{"id", note->id}, {"selector", note->selector}, {"words", note->words}, {"place", note->place}, {"area", note->area}, {"ring", note->state == "working"},
                        {"sign", fine ? "✓" : note->state == "undone" ? "↺" : note->state == "working" ? "…" : std::to_string(number)},
                        {"colour", fine ? good : note->open() || note->state == "working" ? accent : quiet}});
    }
    const auto said = list.dump(-1, ' ', true, nlohmann::json::error_handler_t::replace);
    if (said == notes_page_signature_) return;
    notes_page_signature_ = said;
    Rweb_view_run_javascript(web_view_, ("window.__stellarNotes && __stellarNotes.set(" + said + ")").c_str(), nullptr, nullptr);
}

} // namespace stellar
