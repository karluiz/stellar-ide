// The browser beside the chat. A link in an answer opens here; an address of this computer comes with
// what Stellar knows of it: whether it still answers, since when it does not, and the command that keeps
// it up, which Stellar can run itself. One view per window: each workspace keeps where it was.
// What an address is, and what listens on this computer, is in core/local_pages.cpp.
#include "app.hpp"
#include "controls.hpp"

#include <nlohmann/json.hpp>
#include <raven_web.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <string>
#include <vector>

namespace stellar {
namespace fs = std::filesystem;
namespace {

using Clock = std::chrono::steady_clock;

std::string cut(const std::string& text, size_t bytes) {
    if (text.size() <= bytes) return text;
    while (bytes > 0 && (static_cast<unsigned char>(text[bytes]) & 0xC0) == 0x80) --bytes;
    return text.substr(0, bytes) + "…";
}

std::string trimmed(const std::string& text) {
    const auto from = text.find_first_not_of(" \t\r\n");
    return from == std::string::npos ? std::string() : text.substr(from, text.find_last_not_of(" \t\r\n") - from + 1);
}

Rid label(Rid parent, const std::string& text, const char* style = nullptr, float size = 0.0f) {
    const auto item = Rwidget_add_child(parent, Rlabel_create(text.c_str()));
    if (style) Rwidget_set_class(item, style);
    if (size > 0.0f) Rlabel_set_text_size(item, size);
    Rlabel_set_ellipsis(item, R_TRUE);
    return item;
}

Rid box(Rid parent, bool vertical, float spacing) {
    const auto item = Rwidget_add_child(parent, Rwidget_create(vertical ? R_WIDGET_VBOX : R_WIDGET_HBOX));
    Rpanel_set_spacing(item, spacing);
    return item;
}

void show(Rid widget, bool on) {
    if ((Rwidget_get_visibility(widget) == R_VISIBLE) != on) Rwidget_set_visibility(widget, on ? R_VISIBLE : R_COLLAPSED);
}

void set_label(Rid label, const std::string& text) {
    const char* shown = Rlabel_get_text(label);
    if (!shown || text != shown) Rlabel_set_text(label, text.c_str());
}

Rid lamp(Rid parent, RColorRole role) {
    const auto dot = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_BORDER));
    Rwidget_set_size(dot, 8.0f, 8.0f);
    for (const auto metric : {R_METRIC_PADDING_X, R_METRIC_PADDING_Y, R_METRIC_BORDER_WIDTH}) Rwidget_set_metric(dot, metric, 0.0f);
    Rwidget_set_metric(dot, R_METRIC_CORNER_RADIUS, 4.0f);
    Rwidget_set_color_role(dot, R_COLOR_PANEL, role, 1.0f);
    Rwidget_set_accessible_hidden(dot, R_TRUE);
    Rslot_set_valign(dot, R_VALIGN_CENTER);
    return dot;
}

std::string clock_words(std::int64_t at) {
    const auto time = static_cast<std::time_t>(at);
    std::tm parts{};
    localtime_r(&time, &parts);
    char text[16];
    std::strftime(text, sizeof text, "%H:%M", &parts);
    return text;
}

bool within(Rid widget, Rid parent) {
    for (; Rwidget_is_valid(widget); widget = Rwidget_get_parent(widget)) if (widget == parent) return true;
    return false;
}

// Heard from the start of every page of this computer: what it is missing and what broke in it.
const char* kProblems = R"js((() => {
  if (window !== window.top || window.__stellarHears) return;
  Object.defineProperty(window, '__stellarHears', { value: true });
  const said = new Set();
  const tell = (kind, what, where) => {
    what = String(what || '').slice(0, 400);
    if (!what || said.has(what) || said.size >= 20 || /\/favicon\.ico$/.test(what)) return;   // (asked for by browsers, not by the page)
    said.add(what);
    window.raven.postMessage('stellar-problem:' + JSON.stringify({ kind, what, where: String(where || '').slice(0, 400) }));
  };
  addEventListener('error', (event) => {
    const from = event.target;
    if (from && from !== window && from.nodeType === 1) { if (from.src || from.href) tell('missing', from.src || from.href); }
    else tell('error', event.message, (event.filename || '') + ':' + (event.lineno || 0));
  }, true);
  addEventListener('unhandledrejection', (event) => tell('error', (event.reason && event.reason.message) || event.reason));
  const print = console.error;
  console.error = function (...words) {
    try { tell('console', words.map((one) => one instanceof Error ? one.message : typeof one === 'string' ? one : JSON.stringify(one)).join(' ')); } catch (error) {}
    return print.apply(this, words);
  };
  try {
    new PerformanceObserver((list) => list.getEntries().forEach((entry) => { if (entry.responseStatus >= 400) tell('status', entry.name, entry.responseStatus); })).observe({ type: 'resource', buffered: true });
  } catch (error) {}
})())js";

constexpr float kTablet = 768.0f, kPhone = 390.0f;
constexpr int kCardWide = 184, kCardTall = 124;   // the picture of a card, in pixels

} // namespace

// ---- Where it is ---------------------------------------------------------------------------------

App::BrowsePlace& App::browse_place() { return browse_places_[workspace_.root()]; }

bool App::browse_open() const {
    const auto found = browse_places_.find(workspace_.root());
    return found != browse_places_.end() && found->second.open;
}

App::Served* App::served_on(int port) {
    for (const auto& one : served_) if (one->port == port && port) return one.get();
    return nullptr;
}

// A link, a card or the field. What is no address opens the pane on its field.
void App::browse(const std::string& address) {
    if (!address.empty() && !Rweb_is_available()) {
        set_status(Ropen_url(address.c_str()) ? "Opened in your browser · a page shows here with Chromium, Chrome, Edge or Brave installed" : "No browser answered · " + address);
        return;
    }
    auto& place = browse_place();
    if (!place.open) {
        close_watch();
        keep_chat_end();
        place.open = true;
    }
    place.behind = false;
    set_active_view(id("center.tabs"), 0);
    refresh_navigation();
    if (!address.empty()) {
        // Kept with the others that are open: a page already here is gone back to, a new one joins them.
        place.at = -1;
        for (std::size_t i = 0; i < place.pages.size(); ++i) if (place.pages[i].address == address) place.at = static_cast<int>(i);
        if (place.at < 0) { place.pages.push_back({address, ""}); place.at = static_cast<int>(place.pages.size()) - 1; }
        place.address = address;
        place.project = false;
        browse_loaded_.clear();
        browse_problems_.clear();
        browse_pop_aside_ = true;
        set_browse_marking(false);
        if (const int port = local_port(address)) {
            auto& seen = local_seen_[port];
            if (!seen.up) seen.asked = false;   // asked again now: what was true a while ago says little
            if (seen.root.empty()) seen.root = workspace_.root();
        }
    }
    browse_probe_at_ = {};
    refresh_browse();
    if (address.empty()) {
        browse_pop_aside_ = false;
        Rwidget_focus(id("browse.address"));
    } else if (Rwidget_is_valid(browse_web_)) Rwidget_focus(browse_web_);
}

void App::close_browse() {
    // With others kept open, closing this one shows the one beside it.
    if (auto& place = browse_place(); place.open && place.pages.size() > 1 && place.at >= 0 && place.at < static_cast<int>(place.pages.size())) return close_page(place.at);
    browse_place().pages.clear();
    browse_place().at = -1;
    if (automata_pane_back_ & 4) {   // the automaton's pane gave way to a page of its own: it is back as it was
        automata_pane_open_ = automata_pane_back_ & 1;
        automata_pane_folded_ = automata_pane_back_ & 2;
        automata_pane_back_ = 0;
        automata_shown_.clear();
    }
    set_browse_full(false);
    set_browse_wide(false);
    set_browse_marking(false);
    browse_place().open = false;
    browse_place().behind = false;
    drop_browse_web();
    keep_chat_end();
    refresh_browse();
    Rwidget_focus(id("composer"));
}

void App::drop_browse_web() {
    if (Rwidget_is_valid(browse_web_)) Rwidget_destroy(browse_web_);
    browse_web_ = R_INVALID_ID;
    browse_loaded_.clear();
    browse_problems_.clear();
    browse_picture_at_ = {};
}

void App::make_browse_web() {
    if (Rwidget_is_valid(browse_web_) && *Rweb_view_get_error(browse_web_)) drop_browse_web();   // the browser stopped: another one
    if (Rwidget_is_valid(browse_web_)) return;
    browse_web_ = Rwidget_add_child(id("browse.view"), Rweb_view_create());
    Rslot_set_halign(browse_web_, R_HALIGN_CENTER);
    Rslot_set_valign(browse_web_, R_VALIGN_FILL);
    Rwidget_set_accessible_name(browse_web_, "The page");
    Rweb_view_add_start_script(browse_web_, kProblems);
    // The page's scroll bars are Stellar's: thin, round, no arrows, a grey that reads on a light page and
    // on a dark one. A constructed sheet, so a page's content policy has no say over it.
    Rweb_view_add_start_script(browse_web_, R"JS((() => { try {
        const sheet = new CSSStyleSheet();
        sheet.replaceSync(`
            ::-webkit-scrollbar { width: 10px; height: 10px; background: transparent; }
            ::-webkit-scrollbar-button { display: none; width: 0; height: 0; }
            ::-webkit-scrollbar-track, ::-webkit-scrollbar-corner { background: transparent; }
            ::-webkit-scrollbar-thumb { background: rgba(128,128,128,.42); border-radius: 8px; border: 2px solid transparent; background-clip: padding-box; min-height: 36px; }
            ::-webkit-scrollbar-thumb:hover { background: rgba(128,128,128,.72); border: 2px solid transparent; background-clip: padding-box; }`);
        document.adoptedStyleSheets = [...document.adoptedStyleSheets, sheet];
    } catch (e) {} })())JS");
    Rweb_view_set_event_callback(browse_web_, [](Rid, RWebEvent event, void* user) { static_cast<App*>(user)->browse_event(event); }, this);
    Rweb_view_set_message_callback(browse_web_, [](Rid, const char* said, void* user) {
        auto& app = *static_cast<App*>(user);
        const std::string words = said ? said : "";
        if (words.size() > 32768) return;
        if (words.rfind("stellar-note:", 0) == 0) app.encore_pending_.push_back([&app, rest = words.substr(13)] { app.browse_note_message(rest); });
        else if (words.rfind("stellar-problem:", 0) == 0) app.browse_problem(words.substr(16));
    }, this);
    Rweb_view_set_input_callback(browse_web_, [](Rid, const REvent* event, void* user) -> int { return static_cast<App*>(user)->browse_input(event) ? R_TRUE : R_FALSE; }, this);
    browse_fit_ = {};
}

void App::browse_event(int event) {
    auto& place = browse_place();
    if (event == R_WEB_EVENT_LOADING) {
        browse_problems_.clear();
        clear_browse_mark();
    } else if (event == R_WEB_EVENT_NAVIGATED) {
        const std::string now = Rweb_view_get_url(browse_web_);
        if (now.rfind("http://", 0) == 0 || now.rfind("https://", 0) == 0 || now.rfind("file://", 0) == 0) {
            place.address = browse_loaded_ = now;
            if (place.at >= 0 && place.at < static_cast<int>(place.pages.size())) place.pages[place.at].address = now;
        }
    } else if (event == R_WEB_EVENT_LOADED || event == R_WEB_EVENT_TITLE) {
        const std::string title = cut(trimmed(Rweb_view_get_title(browse_web_) ? Rweb_view_get_title(browse_web_) : ""), 120);
        const auto words = address_words(place.address, workspace_.root());
        const auto name = title.empty() || title == place.address || title == words ? words : title;
        if (place.at >= 0 && place.at < static_cast<int>(place.pages.size()) && place.pages[place.at].address == place.address) place.pages[place.at].title = name;
        if (const int port = local_port(place.address)) {
            if (!title.empty() && title != place.address) local_seen_[port].title = title;
        } else if (!place.address.empty() && browse_loaded_ == place.address) {
            // Been to: the newest first, one per site or file.
            const auto site = words.substr(0, words.find('/'));
            auto& been = place.been;
            been.erase(std::remove_if(been.begin(), been.end(), [&](const auto& one) {
                return one.first == place.address || (place.address.rfind("file:", 0) != 0 && address_words(one.first, workspace_.root()).substr(0, site.size()) == site);
            }), been.end());
            been.insert(been.begin(), {place.address, name});
            if (been.size() > 5) been.resize(5);
        }
        if (event == R_WEB_EVENT_LOADED) {
            browse_picture_at_ = Clock::now() + std::chrono::milliseconds(700);
            if (browse_marking_) mark_browse_page();
        }
    }
    encore_pending_.push_back([this] { refresh_browse(); });
}

// The page's own words, so they are only shown, and only for pages of this computer.
void App::browse_problem(const std::string& said) {
    const auto& address = browse_place().address;
    if (!local_port(address) && address.rfind("file:", 0) != 0) return;
    const auto data = nlohmann::json::parse(said, nullptr, false);
    if (!data.is_object() || browse_problems_.size() >= 20) return;
    const auto text = [&](const char* name) { const auto at = data.find(name); return at != data.end() && at->is_string() ? at->get<std::string>() : std::string(); };
    auto words = cut(page_problem(text("kind"), text("what"), text("where")), 260);
    std::replace_if(words.begin(), words.end(), [](unsigned char c) { return c < 32; }, ' ');
    if (trimmed(words).empty() || std::find(browse_problems_.begin(), browse_problems_.end(), words) != browse_problems_.end()) return;
    browse_problems_.push_back(words);
    encore_pending_.push_back([this] { refresh_browse(); });
}

bool App::browse_input(const REvent* event) {
    const auto mods = event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SHIFT | R_MOD_SUPER);
    if (event->type == R_EVENT_MOUSE_WHEEL && mods == R_MOD_CTRL) return zoom_browse(event->wheel_y > 0.0f ? 0.1f : -0.1f), true;
    if (event->type != R_EVENT_KEY_DOWN) return false;
    const auto later = [&](auto work) { encore_pending_.push_back(work); return true; };
    if (event->key == R_KEY_ESCAPE && browse_marking_) return later([this] { set_browse_marking(false); });
    if (event->key == R_KEY_ESCAPE && browse_full_) return later([this] { set_browse_full(false); });
    if (event->key == R_KEY_F11 && !mods) return later([this] { set_browse_full(!browse_full_); });
    if (event->key == R_KEY_F5 && !mods) return Rweb_view_reload(browse_web_), true;
    if (mods == R_MOD_ALT && event->key == R_KEY_LEFT) return Rweb_view_go_back(browse_web_), true;
    if (mods == R_MOD_ALT && event->key == R_KEY_RIGHT) return Rweb_view_go_forward(browse_web_), true;
    return false;
}

void App::zoom_browse(float amount) {
    if (!Rwidget_is_valid(browse_web_)) return;
    browse_zoom_ = amount == 0.0f ? 1.0f : std::clamp(std::round((browse_zoom_ + amount) * 10.0f) / 10.0f, 0.5f, 3.0f);
    set_status("Page zoom · " + std::to_string(static_cast<int>(std::lround(browse_zoom_ * 100.0f))) + "%");
    fit_browse();
}

// The width the page believes it has. A room narrower than a tablet shows it smaller, not cut.
void App::fit_browse() {
    if (!Rwidget_is_valid(browse_web_)) return;
    float x, y, room, tall;
    Rwidget_get_rect(id(browse_full_ ? "web.full.page" : "browse.stage"), &x, &y, &room, &tall);
    if (room < 2.0f) return;
    const float wanted = browse_full_ || browse_width_ == 0 ? 0.0f : browse_width_ == 1 ? kTablet : kPhone;
    const float zoom = (wanted > room ? room / wanted : 1.0f) * browse_zoom_;
    const std::array<float, 4> fit{room, wanted, zoom, browse_full_ ? 1.0f : 0.0f};
    if (fit == browse_fit_) return;
    browse_fit_ = fit;
    Rwidget_set_size(browse_web_, wanted > 0.0f && wanted < room ? wanted : -1.0f, -1.0f);
    Rslot_set_halign(browse_web_, wanted > 0.0f && wanted < room ? R_HALIGN_CENTER : R_HALIGN_FILL);
    Rweb_view_set_zoom(browse_web_, zoom);
    Rweb_view_set_corner_radius(browse_web_, browse_full_ ? 0.0f : 10.0f);
}

// ---- What is shown -------------------------------------------------------------------------------

void App::refresh_browse() {
    const auto pane = id("browse.pane");
    auto& place = browse_place();
    refresh_local_cards();
    const bool shown = place.open && !place.behind;
    // The page and the chat swap in the same room: the one that leaves gives its width to the other as it goes.
    const bool chat = !browse_wide_ || !shown;
    const auto grid = id("encore.grid");
    const bool motion = !Raccessibility_get_reduce_motion();
    const bool chat_arrives = chat && Rwidget_get_visibility(grid) != R_VISIBLE;
    show(grid, chat);
    if (shown && ghosts_open()) close_ghosts();   // one pane beside the chat
    // A swap changes no width while it moves: a page that is resized every frame lays itself out again every
    // frame. Each is put at its size at once, and the one that arrives slides in, as a tab does.
    const bool page_there = Rwidget_get_visibility(pane) == R_VISIBLE && browse_grow_.value >= 1.0f && browse_grow_.to;
    if ((browse_wide_ && shown && !page_there) || (place.open && place.behind && Rwidget_get_visibility(pane) == R_VISIBLE)) {
        browse_grow_.to = shown;
        browse_grow_.value = browse_grow_.from = shown ? 1.0f : 0.0f;
        Rslot_set_fill(pane, browse_grow_.fill);
        Rwidget_set_min_size(pane, browse_grow_.min, -1.0f);
        Rwidget_set_opacity(pane, 1.0f);
        show(pane, shown);
        if (shown && motion) Rwidget_play_transition(pane, R_TRANSITION_SLIDE_LEFT, 0.0f);
    } else grow_pane(browse_grow_, shown);
    if (chat_arrives && motion) Rwidget_play_transition(grid, R_TRANSITION_SLIDE_RIGHT, 0.0f);
    // The status bar says a page is open, and swaps it with the chat.
    {
        const auto chip = id("status.page");
        show(chip, place.open);
        if (place.open) {
            std::string words = place.address;
            if (const auto cut = words.find("://"); cut != std::string::npos) words = words.substr(cut + 3);
            if (const auto cut = words.find_first_of("?#"); cut != std::string::npos) words = words.substr(0, cut);
            if (words.size() > 38) words = words.substr(0, 16) + "…" + words.substr(words.size() - 20);
            if (words.empty()) words = "A page";
            const bool many = place.pages.size() > 1;
            if (many) words = std::to_string(place.pages.size()) + " pages · " + words;
            set_label(id("status.page.label"), words);
            const char* says = many ? "The pages open here: go to one, close one" : place.behind ? "The page is open behind the chat · bring it back" : "Put the page behind the chat";
            Rwidget_set_tooltip(chip, says);
            Rwidget_set_accessible_name(chip, says);
            Rwidget_set_color_role(id("status.page.label"), R_COLOR_TEXT, place.behind ? R_COLOR_ACCENT : R_COLOR_TEXT, 1.0f);
            Rwidget_set_opacity(id("status.page.dot"), place.behind ? 1.0f : 0.55f);
        }
    }
    if (place.behind) return;
    if (!place.open) return;
    const int port = local_port(place.address);
    auto* seen = port ? &local_seen_[port] : nullptr;
    Served* served = nullptr;
    if (place.project) { for (const auto& one : served_) if (one->project && one->root == workspace_.root()) served = one.get(); }
    else served = served_on(port);
    // The project said where it answers.
    if (served && place.project && place.address.empty() && served->process.running()) {
        if (const auto address = local_address(served->process.output()); !address.empty()) {
            served->port = local_port(address);
            place.address = address;
            local_seen_[served->port].asked = false;
            local_seen_[served->port].root = workspace_.root();
            browse_probe_at_ = {};
            return refresh_browse();
        }
    }
    std::string title, words, foot, command;
    bool keep = false, ask = false, page = false;
    const bool working = served && served->process.running();
    const auto waited = served ? std::chrono::duration<double>(Clock::now() - served->since).count() : 0.0;
    const auto last_words = [&] {
        auto tail = trimmed(served->process.output());
        if (tail.size() > 500) tail = "…" + cut(tail.substr(tail.size() - 480), 480);
        while (tail.size() > 3 && (static_cast<unsigned char>(tail[3]) & 0xC0) == 0x80) tail.erase(3, 1);
        return tail;
    };
    if (place.address.empty() && served) {
        command = served->command;
        if (working) {
            title = "Starting";
            words = waited > 25.0 ? "It started, but has not said where it answers yet." : "Waiting for it to say where it answers.";
        } else {
            title = "It did not stay up";
            words = !served->error.empty() ? served->error : "Its command ended." + (last_words().empty() ? std::string() : "\n\n" + last_words());
            keep = ask = true;
        }
    } else if (place.address.empty()) {
        title = "Nothing open yet";
        words = "Type a port, an address, or a page of this project.";
    } else if (seen && !seen->up) {
        const auto name = std::to_string(port);
        command = served ? served->command : seen->command;
        if (!seen->asked) command.clear();   // (the answer comes in a moment: nothing is said until then)
        else if (working) {
            title = "Starting";
            words = waited > 25.0 ? "It is running, but nothing answers on " + name + " yet." : "Waiting for it to answer on " + name + ".";
        } else {
            title = "Nothing answers on " + name;
            words = seen->until ? "It answered until " + clock_words(seen->until) + ". " : "";
            if (served && served->stopped) words += "You stopped it.";
            // (what it said is of use when it never came up; after that it is a log)
            else if (served) words += "Its command ended." + (served->answered || last_words().empty() ? std::string() : "\n\n" + last_words());
            else if (!command.empty()) words += seen->until ? "The command that kept it up has ended, maybe with the run that started it." : "The run that started it may have taken it along when it ended.";
            else words += "Stellar does not know the command that starts it.";
            keep = !command.empty();
            ask = true;
            foot = keep ? "Stellar keeps it up until you stop it or close this workspace. The page comes back by itself." : "The page comes back by itself when something answers.";
        }
    } else page = true;
    if (page) {
        make_browse_web();
        if (*Rweb_view_get_error(browse_web_)) {
            page = false;
            title = "The page cannot be shown here";
            words = Rweb_view_get_error(browse_web_);
        } else if (browse_loaded_ != place.address) {
            browse_loaded_ = place.address;
            Rweb_view_load_url(browse_web_, place.address.c_str());
        }
    } else if (browse_full_) set_browse_full(false);
    if (Rwidget_is_valid(browse_web_) && !browse_full_) show(browse_web_, page);
    show(id("browse.lost"), !page && !title.empty());
    set_label(id("browse.lost.title"), title);
    set_label(id("browse.lost.words"), words);
    set_label(id("browse.lost.command"), command);
    set_label(id("browse.lost.foot"), foot);
    show(id("browse.lost.box"), !command.empty());
    show(id("browse.lost.foot"), !foot.empty());
    show(id("browse.keep"), keep);
    show(id("browse.ask"), ask);
    Rbutton_set_style(id("browse.ask"), keep ? R_BUTTON_DEFAULT : R_BUTTON_PRIMARY);
    if (!page) set_browse_marking(false);

    const bool loading = page && Rweb_view_is_loading(browse_web_);
    Rwidget_set_color_role(id("browse.lamp"), R_COLOR_PANEL, seen && !seen->up ? (working || !seen->asked ? R_COLOR_WARNING : R_COLOR_DANGER) : loading ? R_COLOR_WARNING : seen ? R_COLOR_SUCCESS : R_COLOR_TEXT_DISABLED, 1.0f);
    const auto field = id("browse.address");
    if (!Rwidget_is_focused(field)) if (const auto now = address_words(place.address, workspace_.root()); now != Rtext_input_get_text(field)) Rtext_input_set_text(field, now.c_str());
    const auto enable = [&](const char* name, bool on) { if ((Rwidget_is_enabled(id(name)) != 0) != on) Rwidget_set_enabled(id(name), on ? R_TRUE : R_FALSE); };
    enable("browse.back", page && Rweb_view_can_go_back(browse_web_));
    enable("browse.forward", page && Rweb_view_can_go_forward(browse_web_));
    enable("browse.reload", !place.address.empty());
    enable("browse.note", page);
    const char* widths[] = {"browse.full", "browse.tablet", "browse.phone"};
    for (int i = 0; i < 3; ++i) controls::set_segment(id(widths[i]), browse_width_ == i);
    show(id("browse.line"), browse_wide_ && page && !browse_marking_);
    show(id("browse.problem"), page && !browse_problems_.empty());
    if (!browse_problems_.empty()) {
        Rwidget_set_color_role(id("browse.problem.dot"), R_COLOR_PANEL, R_COLOR_WARNING, 1.0f);
        set_label(id("browse.problem.text"), browse_problems_.front());
        set_label(id("browse.problem.more"), browse_problems_.size() == 1 ? "" : std::to_string(browse_problems_.size() - 1) + " more");
    }
    fit_browse();
    if (browse_pop_) fill_browse_pop();
}

// What can be gone to, under the field: what runs here first, then where the person was.
void App::fill_browse_pop() {
    struct Line { RColorRole role; bool dot; std::string title, detail, right, address; Served* stop; };
    std::vector<Line> here, been;
    const auto root = workspace_.root();
    const auto& place = browse_place();
    const int current = local_port(place.address);
    for (auto& [port, seen] : local_seen_) {
        const auto at = std::find_if(local_listeners_.begin(), local_listeners_.end(), [port = port](const auto& one) { return one.port == port; });
        if (!seen.asked || (!seen.up && (!seen.until || seen.root != root)) || (seen.up && !seen.page)) continue;
        // (another program of the person's is named only when it runs from a folder open here)
        auto* served = served_on(port);
        const auto address = "http://localhost:" + std::to_string(port) + "/";
        std::string detail = "localhost:" + std::to_string(port);
        if (!seen.up) detail += ", stopped answering at " + clock_words(seen.until);
        else if (served && served->process.running()) detail += ", kept up by Stellar";
        else if (seen.root != root && !seen.root.empty()) detail += ", from " + seen.root.filename().string();
        else if (at != local_listeners_.end()) detail += ", " + cut(at->command, 60);
        here.push_back({seen.up ? R_COLOR_SUCCESS : R_COLOR_DANGER, true, seen.title.empty() ? "localhost:" + std::to_string(port) : seen.title, detail, port == current ? "here" : "", address, served && served->process.running() ? served : nullptr});
    }
    std::stable_sort(here.begin(), here.end(), [](const auto& a, const auto& b) { return a.role == R_COLOR_SUCCESS && b.role != R_COLOR_SUCCESS; });
    for (const auto& [address, title] : place.been) {
        const auto words = address_words(address, root);
        been.push_back({R_COLOR_TEXT_DISABLED, false, title, address.rfind("file:", 0) == 0 ? (title == words ? "A file of this project" : words) : words, address == place.address ? "here" : "", address, nullptr});
    }
    std::string signature = "p";
    for (const auto* list : {&here, &been}) for (const auto& one : *list) signature += "|" + one.title + one.detail + one.right + (one.stop ? "s" : "");
    if (signature == browse_pop_signature_) return;
    browse_pop_signature_ = signature;
    const auto rows = id("browse.pop.rows");
    Rwidget_clear_children(rows);
    browse_callbacks_.clear();
    const auto press = [&](Rid button, std::function<void()> work) {
        browse_callbacks_.push_back(std::move(work));
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(browse_callbacks_.size()));
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (at > 0 && at <= app.browse_callbacks_.size()) app.encore_pending_.push_back(app.browse_callbacks_[at - 1]);
        }, this);
    };
    const auto list = [&](const char* head, const std::vector<Line>& lines) {
        if (lines.empty()) return;
        Rslot_set_padding(label(rows, head, "muted", 12.0f), 10, 8, 10, 4);
        for (const auto& one : lines) {
            const auto row = box(rows, false, 4.0f);
            const auto button = Rwidget_add_child(row, controls::row_button(46.0f, 10.0f));
            Rslot_set_fill(button, 1.0f);
            Rwidget_set_accessible_name(button, (one.title + ", " + one.detail).c_str());
            press(button, [this, address = one.address] { browse(address); });
            const auto inner = box(button, false, 12.0f);
            Rwidget_set_hit_testable(inner, R_FALSE);
            Rslot_set_halign(inner, R_HALIGN_FILL);
            Rslot_set_valign(inner, R_VALIGN_CENTER);
            if (one.dot) lamp(inner, one.role);
            const auto words = box(inner, true, 1.0f);
            Rslot_set_fill(words, 1.0f);
            Rslot_set_valign(words, R_VALIGN_CENTER);
            label(words, one.title);
            label(words, one.detail, "muted", 12.0f);
            if (!one.right.empty()) {
                const auto right = label(inner, one.right, "muted", 12.0f);
                Rlabel_set_ellipsis(right, R_FALSE);
                Rslot_set_valign(right, R_VALIGN_CENTER);
            }
            if (!one.stop) continue;
            const auto stop = Rwidget_add_child(row, controls::button("Stop", controls::Button::Flat));
            Rslot_set_valign(stop, R_VALIGN_CENTER);
            Rwidget_set_tooltip(stop, "Stop it: Stellar started this one");
            press(stop, [this, port = one.stop->port] {
                if (auto* served = served_on(port)) { served->stopped = true; served->process.stop(); local_seen_[port].asked = false; }
                browse_probe_at_ = {};
                browse_pop_signature_.clear();
                refresh_browse();
            });
        }
    };
    list("Running on this computer", here);
    list("Been here", been);
    if (here.empty() && been.empty()) Rslot_set_padding(label(rows, "Nothing runs from this project yet. Type an address.", "muted", 13.0f), 10, 10, 10, 10);
    const auto line = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_SEPARATOR));
    Rwidget_set_accessible_hidden(line, R_TRUE);
    Rslot_set_padding(line, 0, 6, 0, 4);
    const auto foot = box(rows, false, 8.0f);
    const auto said = label(foot, "It begins empty: none of your sign-ins are here", "muted", 12.0f);
    Rslot_set_fill(said, 1.0f);
    Rslot_set_valign(said, R_VALIGN_CENTER);
    Rslot_set_padding(said, 10, 0, 0, 0);
    const auto out = Rwidget_add_child(foot, controls::button("Open in my browser", controls::Button::Flat));
    Rwidget_set_enabled(out, place.address.empty() ? R_FALSE : R_TRUE);
    press(out, [this] {
        const auto address = browse_place().address;
        set_status(Ropen_url(address.c_str()) ? "Opened in your browser" : "No browser answered");
    });
}

// ---- What answers on this computer ---------------------------------------------------------------

void App::browse_tick() {
    if (browse_probe_.valid() && browse_probe_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        LocalProbe probe;
        try { probe = browse_probe_.get(); } catch (const std::exception&) {}
        const auto now = static_cast<std::int64_t>(std::time(nullptr));
        if (probe.listed) {
            local_listeners_ = probe.listeners;
            for (const auto& one : local_listeners_) {
                const auto known = local_seen_.find(one.port);
                // Of a folder that is open here, or one that was asked for by its port.
                fs::path root;
                for (const auto& tab : session_.tabs()) if (const auto rest = one.folder.lexically_relative(tab); !rest.empty() && *rest.begin() != "..") root = tab;
                if (root.empty()) if (const auto rest = one.folder.lexically_relative(workspace_.root()); !rest.empty() && *rest.begin() != "..") root = workspace_.root();
                if (root.empty() && known == local_seen_.end()) continue;
                auto& seen = local_seen_[one.port];
                if (!root.empty()) seen.root = root;
                if (!one.command.empty()) { seen.command = one.command; seen.folder = one.folder; }
            }
        }
        for (const auto& [port, up] : probe.up) {
            auto& seen = local_seen_[port];
            if (up) {
                if (!seen.up && port == local_port(browse_place().address)) browse_loaded_.clear();   // it is back: so is its page
                if (!seen.up) browse_list_ = true;
                seen.up = true;
                if (auto* served = served_on(port)) served->answered = true;
                seen.down = 0;
                seen.until = now;
                if (const auto look = probe.looks.find(port); look != probe.looks.end()) {
                    seen.page = look->second.page;
                    if (!look->second.title.empty()) seen.title = look->second.title;
                }
            } else if (++seen.down >= 2 || !seen.asked) seen.up = false;   // (one that restarts is away for a moment)
            seen.asked = true;
        }
        refresh_browse();
    }
    if (browse_picture_at_ != Clock::time_point{} && Clock::now() > browse_picture_at_) {
        browse_picture_at_ = {};
        take_browse_picture();
    }
    const bool open = browse_open();
    local_cards_.erase(std::remove_if(local_cards_.begin(), local_cards_.end(), [](const auto& card) { return !Rwidget_is_valid(card.card); }), local_cards_.end());
    if (!open && local_cards_.empty() && served_.empty()) {
        if (Rtimer_is_valid(browse_timer_)) Rtimer_destroy(browse_timer_);
        browse_timer_ = R_INVALID_ID;
        return;
    }
    if (browse_probe_.valid() || Clock::now() - browse_probe_at_ < std::chrono::seconds(2) || Rwindow_is_minimized(window_)) return;
    browse_probe_at_ = Clock::now();
    std::map<int, bool> ports;   // and whether it is already known to be a page
    for (const auto& card : local_cards_) ports[card.port] = false;
    if (open) if (const int port = local_port(browse_place().address)) ports[port] = false;
    for (const auto& one : served_) if (one->port) ports[one->port] = false;
    if (browse_pop_) for (const auto& [port, seen] : local_seen_) ports[port] = false;
    for (auto& [port, known] : ports) known = local_seen_[port].up && local_seen_[port].page;
    const bool list = browse_pop_ || std::exchange(browse_list_, false);
    browse_probe_ = std::async(std::launch::async, [ports, list] {
        LocalProbe probe;
        if (list) { probe.listeners = local_listeners(); probe.listed = true; }
        for (const auto& [port, known] : ports) {
            probe.up[port] = port_answers(port);
            if (probe.up[port] && !known) probe.looks[port] = look_at_port(port);
        }
        return probe;
    });
}

// The command of `port`, run by Stellar from now on.
void App::keep_running() {
    auto& place = browse_place();
    if (place.project) return run_project();
    const int port = local_port(place.address);
    auto& seen = local_seen_[port];
    auto* served = served_on(port);
    if (!served) {
        if (seen.command.empty()) return;
        served_.push_back(std::make_unique<Served>());
        served = served_.back().get();
        served->port = port;
        served->root = workspace_.root();
        served->folder = seen.folder.empty() ? workspace_.root() : seen.folder;
        served->command = seen.command;
    }
    if (!served->process.running()) {
        served->error.clear();
        served->answered = served->stopped = false;
        served->since = Clock::now();
        if (!served->process.start(served->folder, served->command, served->error)) set_status("It could not be started · " + served->error);
    }
    browse_probe_at_ = {};
    refresh_browse();
}

// The project's own command (a new project's, App::project_action), and its page when it says where.
void App::run_project() {
    if (project_store_.run.empty()) return set_status("This project says no command that starts it");
    Served* served = nullptr;
    for (const auto& one : served_) if (one->project && one->root == workspace_.root()) served = one.get();
    if (!served) {
        served_.push_back(std::make_unique<Served>());
        served = served_.back().get();
        served->project = true;
        served->root = served->folder = workspace_.root();
    }
    auto& place = browse_place();
    const bool running = served->process.running();
    if (running && served->port) return browse("http://localhost:" + std::to_string(served->port) + "/");
    if (!running) {
        served->command = project_store_.run;
        served->port = 0;
        served->error.clear();
        served->answered = served->stopped = false;
        served->since = Clock::now();
        served->process.start(workspace_.root(), project_store_.run, served->error);
    }
    if (!Rweb_is_available()) set_status("Showing the page here needs a Chromium browser: Chromium, Chrome, Edge or Brave");
    if (!place.open) { close_watch(); keep_chat_end(); }
    place.open = place.project = true;
    place.address.clear();
    browse_loaded_.clear();
    browse_pop_aside_ = true;
    set_active_view(id("center.tabs"), 0);
    refresh_navigation();
    refresh_browse();
}

// ---- The card under an answer --------------------------------------------------------------------

void App::add_local_cards(Rid turn, size_t index, bool latest) {
    const auto found = local_addresses(turn_answer(index));
    if (found.empty()) return;
    for (const auto& address : found) {
        const int port = local_port(address);
        auto& seen = local_seen_[port];
        if (seen.root.empty()) seen.root = workspace_.root();
        // The run may have started it, and ended before anything looked: its own line says how.
        if (latest && seen.command.empty()) for (const auto& event : run_events_) {
            if (event.kind != EventKind::ToolStarted) continue;
            auto line = tool_command(event.text);
            if (line.empty()) line = event.detail;
            if (const auto serve = serve_command(line, port, workspace_.root()); !serve.command.empty()) { seen.command = serve.command; seen.folder = serve.folder; }
        }
        // Only the last answer that names it has its card.
        for (auto& card : local_cards_) if (card.port == port && Rwidget_is_valid(card.card)) show(card.card, false);
        LocalCard card;
        card.port = port;
        card.address = address;
        card.card = Rwidget_add_child(turn, Rwidget_create(R_WIDGET_BORDER));
        // A card as the proof strip under it is one: its own ground and outline, in every theme (a
        // class alone painted neither, and the card dissolved into the chat).
        Rwidget_set_color_role(card.card, R_COLOR_PANEL, R_COLOR_CONTROL, 0.45f);
        Rborder_set_outline_role(card.card, 1, R_COLOR_BORDER, 1.0f);
        Rborder_set_corner_radius(card.card, 12, 12, 12, 12);
        Rborder_set_padding(card.card, 8.0f, 8.0f, 10.0f, 8.0f);
        const auto row = box(card.card, false, 14.0f);
        const auto frame = Rwidget_add_child(row, Rwidget_create(R_WIDGET_OVERLAY));
        Rwidget_set_size(frame, kCardWide * 0.5f, kCardTall * 0.5f);
        Rslot_set_valign(frame, R_VALIGN_CENTER);
        card.sketch = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_accessible_hidden(card.sketch, R_TRUE);
        Rwidget_set_hit_testable(card.sketch, R_FALSE);
        // Until it was seen: a window with nothing in it yet.
        Rcustom_set_paint_callback(card.sketch, [](Rid widget, RPainter* painter, float width, float height, void*) {
            float c[4];
            Rwidget_get_color(widget, R_COLOR_TEXT, &c[0], &c[1], &c[2], &c[3]);
            Rdraw_rect(painter, 0, 0, width, height, 8.0f, c[0], c[1], c[2], 0.06f);
            for (int i = 0; i < 3; ++i) Rdraw_rect(painter, 9.0f + 7.0f * i, 8.0f, 4.0f, 4.0f, 2.0f, c[0], c[1], c[2], 0.30f);
            Rdraw_rect(painter, 9.0f, 20.0f, 34.0f, 5.0f, 2.5f, c[0], c[1], c[2], 0.26f);
            for (int i = 0; i < 3; ++i) Rdraw_rect(painter, 9.0f + 26.0f * i, 32.0f, 22.0f, height - 41.0f, 4.0f, c[0], c[1], c[2], 0.12f);
        }, nullptr);
        card.picture = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(card.picture, kCardWide * 0.5f, kCardTall * 0.5f);
        Rimage_set_corner_radius(card.picture, 8.0f);   // (the same curve as the empty window it replaces)
        Rwidget_set_accessible_hidden(card.picture, R_TRUE);
        const auto words = box(row, true, 4.0f);
        Rslot_set_fill(words, 1.0f);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        card.title = label(words, "", nullptr, 14.0f);
        const auto state = box(words, false, 8.0f);
        card.dot = lamp(state, R_COLOR_WARNING);
        card.state = label(state, "", "muted", 12.0f);
        Rslot_set_fill(card.state, 1.0f);
        card.button = Rwidget_add_child(row, controls::button("Open beside", latest ? controls::Button::Primary : controls::Button::Secondary));
        Rslot_set_valign(card.button, R_VALIGN_CENTER);
        Rslot_set_padding(card.button, 0, 0, 4, 0);
        Rwidget_set_user_handle(card.button, reinterpret_cast<void*>(static_cast<std::uintptr_t>(port)));
        Rbutton_set_clicked_callback(card.button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const int port = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender)));
            for (const auto& card : app.local_cards_) if (card.button == sender) return app.encore_pending_.push_back([&app, address = card.address] { app.browse(address); });
            app.encore_pending_.push_back([&app, port] { app.browse("http://localhost:" + std::to_string(port) + "/"); });
        }, this);
        local_cards_.push_back(card);
    }
    browse_probe_at_ = {};
    browse_list_ = true;
    refresh_local_cards();
    want_browse_timer();
}

void App::refresh_local_cards() {
    const int here = browse_open() ? local_port(browse_place().address) : 0;
    for (auto& card : local_cards_) {
        if (!Rwidget_is_valid(card.card)) continue;
        const auto& seen = local_seen_[card.port];
        const auto name = std::to_string(card.port);
        set_label(card.title, seen.title.empty() ? address_words(card.address, {}) : seen.title);
        set_label(card.state, !seen.asked ? "Looking whether it answers" : seen.up ? "Answering on " + name : seen.until ? "Stopped answering at " + clock_words(seen.until) : "Nothing answers on " + name);
        Rwidget_set_color_role(card.dot, R_COLOR_PANEL, !seen.asked ? R_COLOR_WARNING : seen.up ? R_COLOR_SUCCESS : R_COLOR_DANGER, 1.0f);
        const bool lost = seen.asked && !seen.up;
        const std::string words = lost ? "See why" : "Open beside";
        if (card.words != words) { card.words = words; Rbutton_set_text(card.button, words.c_str()); }
        show(card.button, here != card.port);
        const bool seen_once = Rtexture_is_valid(seen.picture);
        show(card.picture, seen_once);
        show(card.sketch, !seen_once);
        if (seen_once) { Rimage_set_texture(card.picture, seen.picture); Rwidget_set_opacity(card.picture, lost ? 0.45f : 1.0f); }
    }
}

// The top of the page as it is on screen, small, for its card.
void App::take_browse_picture() {
    const int port = local_port(browse_place().address);
    if (!port || !Rwidget_is_valid(browse_web_) || browse_marking_) return;
    float x, y, width, height;
    Rwidget_get_rect(browse_web_, &x, &y, &width, &height);
    const float tall = std::min(height, width * kCardTall / kCardWide);
    int wide = 0, high = 0;
    auto* pixels = Rweb_view_copy_picture(browse_web_, 0.0f, 0.0f, width, tall, &wide, &high);
    if (!pixels) return;
    if (wide >= kCardWide && high >= kCardTall / 2) {
        std::vector<uint8_t> small(static_cast<size_t>(kCardWide * kCardTall * 4), 255);
        for (int row = 0; row < kCardTall; ++row) for (int column = 0; column < kCardWide; ++column) {
            const int x0 = column * wide / kCardWide, x1 = std::max(x0 + 1, (column + 1) * wide / kCardWide), y0 = row * high / kCardTall, y1 = std::max(y0 + 1, (row + 1) * high / kCardTall);
            unsigned sum[3] = {}, count = 0;
            for (int py = y0; py < y1; ++py) for (int px = x0; px < x1; ++px, ++count) for (int k = 0; k < 3; ++k) sum[k] += pixels[(static_cast<size_t>(py) * static_cast<size_t>(wide) + static_cast<size_t>(px)) * 4 + static_cast<size_t>(k)];
            for (int k = 0; k < 3; ++k) small[static_cast<size_t>((row * kCardWide + column) * 4 + k)] = static_cast<uint8_t>(sum[k] / count);
        }
        auto& picture = local_seen_[port].picture;
        if (Rtexture_is_valid(picture)) Rtexture_update(picture, small.data(), kCardWide, kCardTall);
        else picture = Rtexture_create_from_pixels(small.data(), kCardWide, kCardTall);
        refresh_local_cards();
    }
    Rpixels_free(pixels);
}

// ---- The room it takes ---------------------------------------------------------------------------

// A pane beside the chat (the browser, the code of a run) opens from the window's right edge: it
// takes its share of the room in 0.45 s while the chat gives it up at the same pace, and fades in
// as it comes; closing, it goes back the same way. The share is the pane's fill against the
// chat's, so both move in the same frame.
namespace {
constexpr float kPaneGrow = 0.45f;
}

void App::grow_pane(PaneGrow& grow, bool open) {
    const auto pane = id(grow.name);
    const bool visible = Rwidget_get_visibility(pane) == R_VISIBLE;
    if (open && !visible) {
        grow.value = 0.0f;
        show(pane, true);
    }
    if (!open && !visible) { grow.to = false; return; }
    if (open != grow.to || (open && grow.value == 0.0f)) {
        grow.to = open;
        grow.from = grow.value;
        grow.at = std::chrono::steady_clock::now();
    }
    advance_pane(grow);
}

void App::advance_pane(PaneGrow& grow) {
    const auto pane = id(grow.name);
    const float to = grow.to ? 1.0f : 0.0f;
    if (grow.value == to && (grow.to || Rwidget_get_visibility(pane) != R_VISIBLE)) return;
    const float t = Raccessibility_get_reduce_motion() ? 1.0f
        : std::clamp(std::chrono::duration<float>(std::chrono::steady_clock::now() - grow.at).count() / kPaneGrow, 0.0f, 1.0f);
    // Out of the edge quickly and settling; back into it gathering speed.
    const float eased = grow.to ? 1.0f - std::pow(1.0f - t, 3.0f) : t * t * (3.0f - 2.0f * t);
    grow.value = grow.from + (to - grow.from) * eased;
    if (t >= 1.0f) grow.value = to;
    Rslot_set_fill(pane, grow.fill * std::max(grow.value, 0.001f));
    Rwidget_set_min_size(pane, grow.value >= 1.0f ? grow.min : 0.0f, -1.0f);
    Rwidget_set_opacity(pane, std::clamp(grow.value * 1.8f - 0.2f, 0.0f, 1.0f));
    if (grow.value <= 0.0f && !grow.to) {
        show(pane, false);
        Rslot_set_fill(pane, grow.fill);
        Rwidget_set_opacity(pane, 1.0f);
        return;
    }
    if (grow.value != to) Rwindow_request_redraw(window_);
}

void App::set_browse_wide(bool on) {
    if (on == browse_wide_) return;
    browse_wide_ = on;
    const char* name = on ? "Back beside the chat" : "Give it the whole room";
    Rwidget_set_tooltip(id("browse.wide"), name);
    Rwidget_set_accessible_name(id("browse.wide"), name);
    Rslot_set_padding(id("browse.pane"), on ? 12.0f : 0.0f, 12.0f, 12.0f, 12.0f);
    if (!on) keep_chat_end();
}

// Over the whole window, in the place an HTML preview uses.
void App::set_browse_full(bool on) {
    if (on == browse_full_ || !Rwidget_is_valid(browse_web_)) return;
    if (on) set_browse_marking(false);
    browse_full_ = on;
    Rwidget_add_child(id(on ? "web.full.page" : "browse.view"), browse_web_);
    Rslot_set_valign(browse_web_, R_VALIGN_FILL);
    Rwidget_set_visibility(id("web.full"), on ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("web.full.hint"), on ? R_VISIBLE : R_COLLAPSED);
    Rwindow_set_fullscreen(window_, on ? R_TRUE : R_FALSE);
    browse_hint_until_ = Clock::now() + std::chrono::milliseconds(2500);
    browse_fit_ = {};
    Rwidget_focus(browse_web_);
}

// ---- Notes on the page ---------------------------------------------------------------------------

// Pointing at something, and what should change there, go into the message being written: a picture of the
// spot, its name and the words. Nothing is sent by itself.
void App::set_browse_marking(bool on) {
    if (on == browse_marking_ || (on && !Rwidget_is_valid(browse_web_))) return;
    browse_marking_ = on;
    clear_browse_mark();
    close_browse_note();
    if (on) {
        mark_browse_page();
        Rwidget_focus(browse_web_);
        set_status("Point at what should change · Esc ends");
    } else if (Rwidget_is_valid(browse_web_)) Rweb_view_run_javascript(browse_web_, "window.__stellarNotes && __stellarNotes.off()", nullptr, nullptr);
    controls::set_segment(id("browse.note"), on);
    Rwidget_set_tooltip(id("browse.note"), on ? "Done (Esc)" : "Point at something and write what should change");
}

void App::mark_browse_page() {
    Rweb_view_run_javascript(browse_web_, notes_page_script(), nullptr, nullptr);
    Rweb_view_run_javascript(browse_web_, ("__stellarNotes.on(" + notes_page_colours() + ")").c_str(), nullptr, nullptr);
}

void App::clear_browse_mark() {
    browse_mark_ = {};
    browse_mark_name_.clear();
    Rwidget_invalidate(id("browse.mark"));
}

void App::browse_note_message(const std::string& said) {
    if (!browse_marking_ || !Rwidget_is_valid(browse_web_)) return;
    const auto data = nlohmann::json::parse(said, nullptr, false);
    if (!data.is_object()) return;
    try {
        const auto kind = data.value("kind", "");
        const auto rect = data.value("rect", std::vector<float>{});
        const float zoom = Rweb_view_get_zoom(browse_web_);
        float web_x, web_y, x, y;
        Rwidget_get_rect(browse_web_, &web_x, &web_y, nullptr, nullptr);
        Rwidget_get_rect(id("browse.stage"), &x, &y, nullptr, nullptr);
        std::array<float, 4> at{};
        if (rect.size() == 4) for (size_t i = 0; i < 4; ++i) at[i] = std::isfinite(rect[i]) ? std::clamp(rect[i] * zoom, -20000.0f, 20000.0f) : 0.0f;
        if (kind == "pick") {
            browse_note_at_ = at;   // in the page, for its picture
            browse_note_name_ = cut(data.value("name", ""), 90);
            browse_note_path_ = cut(data.value("selector", ""), 300);
        }
        if (kind != "mark" && kind != "pick") return;
        at[0] += web_x - x;
        at[1] += web_y - y;
        browse_mark_ = rect.size() == 4 ? at : std::array<float, 4>{};
        browse_mark_name_ = cut(data.value("name", ""), 120);
        Rwidget_invalidate(id("browse.mark"));
        if (kind == "mark") return;
        set_label(id("browse.note.name"), browse_note_name_);
        Rtext_editor_set_text(id("browse.note.text"), "");
        float width, height;
        Rwidget_get_rect(id("browse.stage"), &x, &y, &width, &height);
        constexpr float kWide = 372.0f, kTall = 152.0f;
        const float below = at[1] + at[3] + 14.0f, above = at[1] - kTall - 14.0f;
        const float top = below + kTall < height - 12.0f ? std::max(12.0f, below) : above > 12.0f ? above : std::max(12.0f, height - kTall - 12.0f);
        Rslot_set_padding(id("browse.note.box"), std::clamp(at[0] - 4.0f, 12.0f, std::max(12.0f, width - kWide - 12.0f)), top, 0.0f, 0.0f);
        show(id("browse.note.box"), true);
        Rwidget_focus(id("browse.note.text"));
    } catch (const nlohmann::json::exception&) {}
}

void App::close_browse_note() {
    if (Rwidget_get_visibility(id("browse.note.box")) != R_VISIBLE) return;
    show(id("browse.note.box"), false);
    if (!Rwidget_is_valid(browse_web_)) return;
    Rweb_view_run_javascript(browse_web_, "window.__stellarNotes && __stellarNotes.drop()", nullptr, nullptr);
    if (browse_marking_) Rwidget_focus(browse_web_);
}

void App::add_browse_note() {
    const auto words = trimmed(Rtext_editor_get_text(id("browse.note.text")));
    if (words.empty()) return set_status("Say what should change here");
    constexpr float kAround = 48.0f;
    std::string token;
    int width = 0, height = 0;
    const auto& at = browse_note_at_;
    if (auto* pixels = Rweb_view_copy_picture(browse_web_, at[0] - kAround, at[1] - kAround, at[2] + 2.0f * kAround, at[3] + 2.0f * kAround, &width, &height)) {
        auto& images = images_for(false);
        if (sent_images(false, Rtext_editor_get_text(id("composer"))).empty()) images.clear();
        const auto path = workspace_.root() / ".stellar" / "attachments" / ("page-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) + ".png");
        std::error_code error;
        fs::create_directories(path.parent_path(), error);
        if (width > 8 && height > 8 && images.size() < 12 && Rimage_save_png(path.string().c_str(), pixels, width, height)) {
            int number = 1;
            for (const auto& image : images) number = std::max(number, image.number + 1);
            images.push_back({number, path, "image/png", width, height, fs::file_size(path, error)});
            token = image_token(number) + " ";
        }
        Rpixels_free(pixels);
    }
    const auto& address = browse_place().address;
    add_to_message(token + "On " + (address.rfind("file:", 0) == 0 ? "" : "http") + (address.rfind("https", 0) == 0 ? "s://" : address.rfind("file:", 0) == 0 ? "" : "://") + address_words(address, workspace_.root()) + ", " + browse_note_name_
        + (browse_note_path_.empty() ? "" : " (`" + browse_note_path_ + "`)") + ": " + words, false);
    close_browse_note();
    set_status("In your message · point at something else, or go and send it");
}

// What is put in the message for the person to send: after their own words, never over them.
void App::add_to_message(const std::string& words, bool go) {
    const auto composer = id("composer");
    const auto draft = trimmed(Rtext_editor_get_text(composer));
    Rtext_editor_set_text(composer, (draft.empty() ? words : draft + "\n" + words).c_str());
    Rtext_editor_set_cursor(composer, Rtext_editor_get_line_count(composer) - 1, 100000);
    composer_changed();   // as tall as what was put in it
    if (!go) return;
    set_browse_wide(false);
    refresh_browse();
    Rwidget_focus(composer);
}

void App::send_browse_line() {
    const auto field = id("browse.line.text");
    const auto words = trimmed(Rtext_input_get_text(field));
    if (words.empty()) return;
    const auto& address = browse_place().address;
    if (!send_words(words + "\n\n(Looking at " + (address.rfind("file:", 0) == 0 ? address_words(address, workspace_.root()) : address) + ")")) {
        set_browse_wide(false);   // refused: the words are in the composer, and why is in the status
        return refresh_browse();
    }
    Rtext_input_set_text(field, "");
    set_status("Sent · it works in the chat");
}

// ---- Its actions, and every frame ----------------------------------------------------------------

void App::setup_browse() {
    const auto field = id("browse.address");
    Rtext_input_set_leading_inset(field, 18.0f);
    Rtext_input_set_trailing_inset(field, 24.0f);   // (the address stops before Load it again, which is laid over the field's end)
    Rtext_input_set_committed_callback(field, [](Rid input, const char* text, void* user) {
        auto& app = *static_cast<App*>(user);
        if (!Rwidget_is_focused(input)) return;   // (left, not entered)
        app.encore_pending_.push_back([&app, typed = std::string(text ? text : "")] {
            if (trimmed(typed).empty()) return;
            if (const auto address = browse_address(typed, app.workspace_.root()); !address.empty()) app.browse(address);
            else app.set_status("That is no address · type a port, a site, or a page of this project");
        });
    }, this);
    Rwidget_set_event_callback(field, [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type != R_EVENT_KEY_DOWN || event->key != R_KEY_ESCAPE) return R_FALSE;
        app.encore_pending_.push_back([&app] {
            app.browse_pop_aside_ = true;
            if (Rwidget_is_valid(app.browse_web_) && Rwidget_get_visibility(app.browse_web_) == R_VISIBLE) Rwidget_focus(app.browse_web_);
            else Rwidget_focus(app.id("composer"));
            app.refresh_browse();
        });
        return R_TRUE;
    }, this);
    Rtext_input_set_committed_callback(id("browse.line.text"), [](Rid input, const char*, void* user) {
        auto& app = *static_cast<App*>(user);
        if (Rwidget_is_focused(input)) app.encore_pending_.push_back([&app] { app.send_browse_line(); });
    }, this);
    const auto note = id("browse.note.text");
    Rtext_editor_set_line_numbers(note, R_FALSE);
    Rwidget_set_event_callback(note, [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
        if (event->key == R_KEY_ESCAPE) return app.encore_pending_.push_back([&app] { app.close_browse_note(); }), R_TRUE;
        if ((event->key == R_KEY_ENTER || event->key == R_KEY_KP_ENTER) && !(event->modifiers & R_MOD_SHIFT)) return app.encore_pending_.push_back([&app] { app.add_browse_note(); }), R_TRUE;
        return R_FALSE;
    }, this);
    Rcustom_set_paint_callback(id("browse.mark"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        const auto& app = *static_cast<App*>(user);
        if (app.browse_marking_) paint_page_mark(widget, painter, width, height, app.browse_mark_, app.browse_mark_name_);
    }, this);
}

bool App::browse_action(const std::string& name) {
    if (name.rfind("browse.", 0) != 0) return false;
    if (name == "browse.feel") return studio_action(name);   // the feel dial is Nebula's (app_studio.cpp)
    const bool web = Rwidget_is_valid(browse_web_);
    if (name == "browse.open") {
        if (browse_open() && Rwidget_is_focused(id("browse.address"))) close_browse();
        else browse({});
    }
    else if (name == "browse.back") { if (web) Rweb_view_go_back(browse_web_); }
    else if (name == "browse.forward") { if (web) Rweb_view_go_forward(browse_web_); }
    else if (name == "browse.reload") {
        browse_probe_at_ = {};
        if (web && Rwidget_get_visibility(browse_web_) == R_VISIBLE) Rweb_view_reload(browse_web_);
    }
    else if (name == "browse.full" || name == "browse.tablet" || name == "browse.phone") {
        browse_width_ = name == "browse.full" ? 0 : name == "browse.tablet" ? 1 : 2;
        clear_browse_mark();
        refresh_browse();
    }
    else if (name == "browse.note") { set_browse_marking(!browse_marking_); refresh_browse(); }
    else if (name == "browse.note.add") encore_pending_.push_back([this] { add_browse_note(); });
    else if (name == "browse.note.cancel") encore_pending_.push_back([this] { close_browse_note(); });
    else if (name == "browse.wide" && browse_wide_ && Rwidget_get_visibility(id("automata.pane")) == R_VISIBLE) {
        // Beside the automata there is no room for three: the chat takes the page's place, and the status bar keeps the page.
        browse_place().behind = true;
        keep_chat_end();
        refresh_browse();
    }
    else if (name == "browse.swap") {
        auto& place = browse_place();
        if (!place.open) return true;
        if (place.pages.size() > 1) { encore_pending_.push_back([this] { open_pages_popup(); }); return true; }
        place.behind = !place.behind;
        if (place.behind) keep_chat_end();
        refresh_browse();
    }
    else if (name == "browse.wide") { set_browse_wide(!browse_wide_); refresh_browse(); }
    else if (name == "browse.close") encore_pending_.push_back([this] { close_browse(); });
    else if (name == "browse.keep") encore_pending_.push_back([this] { keep_running(); });
    else if (name == "browse.line.send") encore_pending_.push_back([this] { send_browse_line(); });
    else if (name == "browse.ask") {
        const auto& place = browse_place();
        const auto words = address_words(place.address, workspace_.root());
        add_to_message(place.address.empty() ? "`" + project_store_.run + "` does not stay up. Find out why and fix it." : "Nothing answers at " + words + " any more. Find out why, and make it answer again.", true);
    }
    else if (name == "browse.fix") {
        std::string said = "On " + address_words(browse_place().address, workspace_.root()) + " this went wrong:\n";
        for (const auto& one : browse_problems_) said += "- " + one + "\n";
        add_to_message(said + "Find the cause and fix it.", true);
    }
    return true;
}

void App::want_browse_timer() {
    if (!Rtimer_is_valid(browse_timer_)) browse_timer_ = Rtimer_create(0.25, R_TRUE, [](Rid, void* user) { static_cast<App*>(user)->browse_tick(); }, this);
}

void App::browse_workspace_changed() {
    set_browse_full(false);
    set_browse_wide(false);
    set_browse_marking(false);
    drop_browse_web();
    browse_pop_signature_.clear();
    browse_probe_at_ = {};
    browse_list_ = true;
    refresh_browse();
}

void App::pump_browse() {
    const bool open = browse_open();
    if (open) want_browse_timer();
    // The list goes with the field: there while the keyboard is in either.
    const auto focused = Rwindow_get_focused_widget(window_);
    const bool field = open && focused == id("browse.address"), inside = field || (open && within(focused, id("browse.pop")));
    if (!inside) browse_pop_aside_ = false;
    if (const bool pop = inside && !browse_pop_aside_; pop != browse_pop_) {
        browse_pop_ = pop;
        browse_pop_signature_.clear();
        if (pop) { fill_browse_pop(); browse_probe_at_ = {}; if (field) Rtext_input_select_all(id("browse.address")); }
        show(id("browse.pop"), pop);
        Raccessibility_announce(pop ? "Pages under the address" : "", R_FALSE);
        refresh_browse();
    }
    if (!open) return;
    fit_browse();
    if (browse_full_ && Clock::now() > browse_hint_until_) show(id("web.full.hint"), false);
    // A run that wrote files leaves the page behind what it made.
    const bool working = lead_process_->running();
    if (std::exchange(browse_working_, working) && !working && Rwidget_is_valid(browse_web_) && (local_port(browse_place().address) || browse_place().address.rfind("file:", 0) == 0)
        && std::any_of(run_events_.begin(), run_events_.end(), [](const auto& event) { return event.kind == EventKind::ToolStarted && (event.name == "Write" || event.name == "Edit" || event.name == "MultiEdit"); }))
        Rweb_view_reload(browse_web_);
    // What was started for a workspace ends with its tab.
    served_.erase(std::remove_if(served_.begin(), served_.end(), [&](const auto& one) { return one->root != workspace_.root() && session_.find(one->root) < 0; }), served_.end());
}

// ---- The pages kept open ---------------------------------------------------------------------------

void App::close_page(int index) {
    auto& place = browse_place();
    if (index < 0 || index >= static_cast<int>(place.pages.size())) return;
    const bool shown = index == place.at;
    place.pages.erase(place.pages.begin() + index);
    if (place.pages.empty()) { place.at = -1; return close_browse(); }
    if (!shown) {
        if (index < place.at) --place.at;
        return refresh_browse();
    }
    const bool behind = place.behind;
    const auto next = place.pages[std::min(index, static_cast<int>(place.pages.size()) - 1)].address;
    browse(next);
    if (behind) { browse_place().behind = true; refresh_browse(); }   // (closed from the list while the chat has the room: it keeps it)
}

void App::open_pages_popup() {
    auto& place = browse_place();
    if (Rwidget_is_valid(pages_popup_) && Rpopup_is_open(pages_popup_)) return Rpopup_close(pages_popup_, 0);
    if (place.pages.empty()) return;
    pages_popup_ = Rwidget_create(R_WIDGET_BORDER);
    Rborder_set_corner_radius(pages_popup_, 14, 14, 14, 14);
    Rborder_set_padding(pages_popup_, 8, 8, 8, 8);
    Rborder_set_shadow(pages_popup_, 28.0f, 0.0f, 10.0f);
    Rwidget_set_color_role(pages_popup_, R_COLOR_PANEL, R_COLOR_WINDOW, 1.0f);
    Rwidget_set_accessible_name(pages_popup_, "The pages open here");
    const float width = 380.0f;
    Rwidget_set_size(pages_popup_, width, -1.0f);
    const auto rows = Rwidget_add_child(pages_popup_, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(rows, 2);
    pages_calls_.clear();
    const auto press = [&](Rid button, std::function<void()> work) {
        pages_calls_.push_back(std::move(work));
        Rwidget_set_user_handle(button, reinterpret_cast<void*>(pages_calls_.size()));
        Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
            if (at == 0 || at > app.pages_calls_.size()) return;
            const auto work = app.pages_calls_[at - 1];
            app.encore_pending_.push_back([&app, work] {
                if (Rwidget_is_valid(app.pages_popup_) && Rpopup_is_open(app.pages_popup_)) Rpopup_close(app.pages_popup_, 0);
                work();
            });
            Rwindow_request_redraw(app.window_);
        }, this);
    };
    for (int i = 0; i < static_cast<int>(place.pages.size()); ++i) {
        const auto& page = place.pages[i];
        const bool here = i == place.at;
        std::string words = page.address;
        if (const auto cut = words.find("://"); cut != std::string::npos) words = words.substr(cut + 3);
        if (words.size() > 44) words = words.substr(0, 18) + "…" + words.substr(words.size() - 24);
        std::string title = page.title.empty() ? words : page.title;
        if (title.size() > 46) title = title.substr(0, 45) + "…";
        const auto row = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 4);
        const auto stack = Rwidget_add_child(row, Rwidget_create(R_WIDGET_OVERLAY));
        Rslot_set_fill(stack, 1.0f);
        const auto go = Rwidget_add_child(stack, controls::row_button(46.0f, 10.0f));
        Rwidget_set_accessible_name(go, ((here ? "Shown now: " : "Show: ") + title + ", " + words).c_str());
        Rwidget_set_tooltip(go, here && !place.behind ? "Shown now" : "Show this page");
        press(go, [this, address = page.address] { browse(address); if (browse_place().open && !browse_wide_ && Rwidget_get_visibility(id("automata.pane")) == R_VISIBLE) { set_browse_wide(true); automata_review_wide_ = true; refresh_browse(); } });
        const auto inner = Rwidget_add_child(stack, Rwidget_create(R_WIDGET_VBOX));
        Rwidget_set_hit_testable(inner, R_FALSE);
        Rpanel_set_spacing(inner, 1);
        Rslot_set_padding(inner, 12, 5, 8, 5);
        Rslot_set_valign(inner, R_VALIGN_CENTER);
        const auto name = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_LABEL));
        Rlabel_set_text(name, title.c_str());
        Rlabel_set_text_size(name, 13.0f);
        if (here) Rwidget_set_color_role(name, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
        if (!page.title.empty()) {
            const auto where = Rwidget_add_child(inner, Rwidget_create(R_WIDGET_LABEL));
            Rlabel_set_text(where, words.c_str());
            Rlabel_set_text_size(where, 12.0f);
            Rwidget_set_class(where, "muted");
        }
        const auto shut = Rwidget_add_child(row, controls::button("", controls::Button::Flat));
        if (const auto sign = icon_texture("close"); sign != R_INVALID_ID) Rbutton_set_icon(shut, sign, 11.0f);
        Rwidget_set_size(shut, 30.0f, 30.0f);
        Rwidget_set_metric(shut, R_METRIC_CORNER_RADIUS, 15.0f);
        Rwidget_set_metric(shut, R_METRIC_PADDING_X, 0.0f);
        Rslot_set_valign(shut, R_VALIGN_CENTER);
        Rwidget_set_tooltip(shut, "Close this page");
        Rwidget_set_accessible_name(shut, ("Close " + title).c_str());
        press(shut, [this, i] { close_page(i); if (browse_place().pages.size() > 1) open_pages_popup(); });
    }
    const auto foot = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(foot, 6);
    Rslot_set_padding(foot, 4, 6, 0, 0);
    const auto swap = Rwidget_add_child(foot, controls::button(place.behind ? "Show the page" : "Show the chat", controls::Button::Flat));
    if (const auto sign = icon_texture(place.behind ? "page-screen" : "nav-chat"); sign != R_INVALID_ID) Rbutton_set_icon(swap, sign, 13.0f);
    press(swap, [this] { auto& place = browse_place(); place.behind = !place.behind; if (place.behind) keep_chat_end(); refresh_browse(); });
    Rslot_set_fill(Rwidget_add_child(foot, Rwidget_create(R_WIDGET_SPACER)), 1.0f);
    const auto all = Rwidget_add_child(foot, controls::button("Close all", controls::Button::Flat));
    press(all, [this] { browse_place().pages.clear(); browse_place().at = -1; close_browse(); });
    // Over the chip, its right edge on the chip's.
    float x = 0, y = 0, w = 0, h = 0;
    Rwidget_get_rect(id("status.page"), &x, &y, &w, &h);
    const float tall = 16.0f + static_cast<float>(place.pages.size()) * 48.0f + 44.0f;
    Rpopup_open(window_, pages_popup_, std::max(8.0f, x + w - width), std::max(8.0f, y - tall - 8.0f), nullptr, nullptr);
}

} // namespace stellar
