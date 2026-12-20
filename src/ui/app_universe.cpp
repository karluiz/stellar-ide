// Memory Universe's page: the sky is memory.cpp, what is where is core/universe.cpp, and here are
// the words beside it: how much is known, what was found, the record chosen and where it comes from,
// two records that disagree, and the rail that shows how it all grew.
#include "app.hpp"
#include "controls.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <string>
#include <vector>

namespace stellar {
namespace {

std::int64_t wall_now() { return static_cast<std::int64_t>(std::time(nullptr)); }

std::string cut(const std::string& text, size_t bytes) {
    if (text.size() <= bytes) return text;
    while (bytes > 0 && (static_cast<unsigned char>(text[bytes]) & 0xC0) == 0x80) --bytes;
    return text.substr(0, bytes) + "…";
}

std::string counted(size_t count, const char* what) { return std::to_string(count) + " " + what + (count == 1 ? "" : "s"); }

std::string number_word(size_t count) {
    static const char* words[] = {"no", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine"};
    return count < std::size(words) ? words[count] : std::to_string(count);
}

// "2 December", with the year when it is not this one.
std::string day_words(std::int64_t at, std::int64_t now) {
    const std::time_t time = at, today = now;
    std::tm then{}, here{};
    localtime_r(&time, &then);
    localtime_r(&today, &here);
    char month[32];
    std::strftime(month, sizeof month, "%B", &then);
    return std::to_string(then.tm_mday) + " " + month + (then.tm_year == here.tm_year ? "" : " " + std::to_string(then.tm_year + 1900));
}

Rid label(Rid parent, const std::string& text, const char* style = nullptr, float size = 0.0f, bool wrap = false) {
    const auto item = Rwidget_add_child(parent, Rlabel_create(text.c_str()));
    if (style) Rwidget_set_class(item, style);
    if (size > 0.0f) Rlabel_set_text_size(item, size);
    if (wrap) Rlabel_set_wrap(item, R_TRUE);
    return item;
}

Rid box(Rid parent, bool vertical, float spacing) {
    const auto item = Rwidget_add_child(parent, Rwidget_create(vertical ? R_WIDGET_VBOX : R_WIDGET_HBOX));
    Rpanel_set_spacing(item, spacing);
    return item;
}

void tint(Rid item, RColorRole role) {
    Rwidget_set_color_role(item, R_COLOR_TEXT, role, 1.0f);
}

std::string property(const GraphOperation& record, const char* name) {
    const auto found = record.properties.find(name);
    return found == record.properties.end() ? std::string() : found->second;
}

// What a record says beyond its name: its reason, or the first thing it holds that is not bookkeeping.
std::string said(const GraphOperation& record) {
    for (const char* name : {"rationale", "reason", "description", "summary", "details", "value"}) if (auto text = property(record, name); !text.empty()) return text;
    for (const auto& [name, value] : record.properties)
        if (!knowledge_bookkeeping(name) && name != "status" && name != "area" && name != "path" && value.size() > 24) return value;
    return {};
}

// How a link reads from one of its ends.
std::string link_words(const std::string& type, bool from) {
    if (type == "applies_to") return from ? "Applies to" : "Ruled by";
    if (type == "depends_on") return from ? "Depends on" : "Needed by";
    if (type == "extends") return from ? "Extends" : "Extended by";
    if (type == "supersedes") return from ? "Took the place of" : "Replaced by";
    if (type == "holds_with") return "Holds together with";
    if (type == "conflicts_with") return "Disagrees with";
    auto words = type;
    std::replace(words.begin(), words.end(), '_', ' ');
    if (!words.empty()) words[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(words[0])));
    return from ? words : words + " (from)";
}

} // namespace

bool App::universe_open() const { return active_view(id("center.tabs")) == 3 && active_view(id("more.tabs")) == 2; }

void App::setup_universe() {
    memory_.set_font(display_font());
    const auto field = id("memory.search");
    Rtext_input_set_leading_inset(field, 26.0f);
    Rtext_input_set_changed_callback(field, [](Rid input, const char*, void* user) {
        auto& app = *static_cast<App*>(user);
        app.memory_.search(Rtext_input_get_text(input));
        app.universe_changed();
    }, this);
    Rtext_input_set_committed_callback(field, [](Rid, const char*, void* user) {
        auto& app = *static_cast<App*>(user);
        if (app.memory_.matches().empty()) return;
        const auto record = app.memory_.universe().bodies[static_cast<size_t>(app.memory_.matches().front())].record.id;
        app.encore_pending_.push_back([&app, record] {
            Rtext_input_set_text(app.id("memory.search"), "");
            app.memory_.search("");
            app.memory_.select(record);
            app.universe_changed();
            Rwidget_focus(app.id("memory.canvas"));
        });
    }, this);
    Rwidget_set_event_callback(field, [](Rid input, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type != R_EVENT_KEY_DOWN || event->key != R_KEY_ESCAPE) return R_FALSE;
        Rtext_input_set_text(input, "");
        app.memory_.search("");
        app.universe_changed();
        Rwidget_focus(app.id("memory.canvas"));
        return R_TRUE;
    }, this);
    const auto rail = id("memory.rail");
    Rcustom_set_paint_callback(rail, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_universe_rail(widget, painter, width, height);
    }, this);
    Rwidget_set_focusable(rail, R_TRUE);
    Rwidget_set_event_callback(rail, [](Rid widget, const REvent* event, void* user) -> int {
        return static_cast<App*>(user)->universe_rail_event(widget, event);
    }, this);
}

bool App::change_knowledge(const std::vector<std::string>& touched, const std::function<void(KnowledgeGraph&)>& change) {
    auto& graph = workspace_.knowledge();
    const auto before = graph.revision();
    try {
        change(graph);
    } catch (const std::exception& error) {
        set_status(error.what());
        return false;
    }
    // The review that waits was written against the knowledge before this. It still holds, unless it
    // is about one of the very same records.
    if (proposal_ && proposal_->graph_revision == before && std::none_of(proposal_->graph.begin(), proposal_->graph.end(), [&](const auto& operation) {
            return std::find(touched.begin(), touched.end(), operation.id) != touched.end();
        })) proposal_->graph_revision = graph.revision();
    refresh_knowledge();
    return true;
}

void App::refresh_universe() {
    std::vector<UniverseChat> chats;
    for (const auto& thread : thread_store_.threads()) if (!thread.archived) chats.push_back({thread.session_id, thread.id, thread.updated_at});
    knowledge_reads_ = KnowledgeReads(workspace_.root());
    knowledge_reads_.load();
    const auto& graph = workspace_.knowledge();
    memory_.set_data(graph.entities(), graph.relations(), chats);
    Rwidget_set_visibility(id("memory.search.box"), graph.entities().empty() ? R_HIDDEN : R_VISIBLE);   // (nothing to find in nothing)
    memory_.set_name(workspace_.name());
    // Not empty, which means no card: the one of a record just forgotten would stay open.
    universe_card_ = "stale";
    universe_changed();
}

void App::universe_changed() {
    const auto& universe = memory_.universe();
    const auto now = wall_now();
    const auto moments = universe.moments();
    const auto visible = memory_.visible();
    std::string words;
    if (universe.bodies.empty()) words = "What you accept from runs is kept here, by the part of the project it is about.";
    else if (memory_.searching()) {
        const auto found = memory_.matches().size();
        words = found == 0 ? "Nothing here speaks of that." : found == 1 ? "One record speaks of it. The rest stands back." : counted(found, "record") + " speak of it. The rest stands back.";
    } else if (memory_.focused() >= 0) {
        const auto& system = universe.systems[static_cast<size_t>(memory_.focused())];
        words = "·  " + system.name + ", " + counted(system.bodies.size(), "record");
    } else if (memory_.first() > 0) {
        // No day to tell: what it speaks of is the record that has just come.
        const auto newest = std::find_if(universe.bodies.begin(), universe.bodies.end(), [&](const auto& body) { return body.order == memory_.first() - 1; });
        words = newest == universe.bodies.end() ? std::string() : newest->record.name;
    } else if (memory_.moment() > 0) {
        words = day_words(memory_.moment(), now) + ". " + counted(visible, "record") + ".";
        // What had just come by then: a whole part, when all of it is that new.
        for (const auto& system : universe.systems) {
            std::int64_t first = 0;
            bool dated = !system.bodies.empty();
            for (const int body : system.bodies) {
                const auto at = universe.bodies[static_cast<size_t>(body)].at;
                if (at == 0) dated = false;
                else if (first == 0 || at < first) first = at;
            }
            if (dated && first <= memory_.moment() && memory_.moment() - first < std::max<std::int64_t>(86400, (now - moments.front()) / 14)) { words += " " + system.name + " has just appeared."; break; }
        }
    } else {
        const auto fresh = static_cast<size_t>(std::count_if(universe.bodies.begin(), universe.bodies.end(), [&](const auto& body) { return body.at > 0 && now - body.at < 3 * 86400; }));
        words = counted(universe.bodies.size(), "record");
        if (!universe.systems.empty()) words += " in " + (universe.systems.size() == 1 ? std::string("one part") : number_word(universe.systems.size()) + " parts") + " of the project";
        words += ".";
        if (fresh > 0 && fresh < universe.bodies.size()) {
            auto count = number_word(fresh);
            count[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(count[0])));
            words += " " + count + (fresh == 1 ? " is new." : " are new.");
        }
    }
    Rlabel_set_text(id("memory.stats"), words.c_str());
    Rwidget_set_visibility(id("memory.all"), memory_.focused() >= 0 && !memory_.searching() ? R_VISIBLE : R_COLLAPSED);
    const auto open = universe.conflicts();
    Rwidget_set_visibility(id("memory.conflict"), !open.empty() && memory_.conflict() < 0 ? R_VISIBLE : R_COLLAPSED);
    Rbutton_set_text(id("memory.conflict"), universe_narrow_ ? (std::to_string(open.size()) + " to settle").c_str() : open.size() == 1 ? "One thing needs your word" : (std::to_string(open.size()) + " things need your word").c_str());
    const bool dated = universe.dated(now), time = !universe_ticks().empty();
    Rwidget_set_visibility(id("memory.time"), time ? R_VISIBLE : R_COLLAPSED);
    if (time) {
        Rlabel_set_text(id("memory.time.from"), (dated ? day_words(moments.front(), now) : std::string("The first")).c_str());
        Rlabel_set_text(id("memory.time.to"), memory_.moment() > 0 ? day_words(memory_.moment(), now).c_str() : memory_.first() > 0 ? (std::to_string(memory_.first()) + " of " + std::to_string(universe.bodies.size())).c_str() : "Today");
    }
    Rwidget_set_visibility(id("memory.search"), universe.bodies.empty() ? R_COLLAPSED : R_VISIBLE);

    // The card is built again only when it says something else.
    std::string key;
    if (memory_.searching()) { key = "found"; for (const int match : memory_.matches()) key += "," + std::to_string(match); }
    else if (memory_.conflict() >= 0) key = "conflict" + std::to_string(memory_.conflict());
    else if (!memory_.selected_id().empty()) key = "record:" + memory_.selected_id();
    if (key != universe_card_) {
        if (key.rfind("record:", 0) != 0 || key != universe_card_) { universe_editing_.clear(); universe_transcript_ = false; universe_explaining_ = false; }
        universe_card_ = key;
        render_universe_card();
    }
    Rwidget_invalidate(id("memory.canvas"));
    Rwidget_invalidate(id("memory.rail"));
}

Rid App::universe_button(const char* text, controls::Button kind, std::function<void()> run, const char* tooltip) {
    const auto button = controls::button(text, kind);
    if (tooltip) Rwidget_set_tooltip(button, tooltip);
    universe_callbacks_.push_back(std::move(run));
    Rwidget_set_user_handle(button, reinterpret_cast<void*>(static_cast<std::uintptr_t>(universe_callbacks_.size())));
    Rbutton_set_clicked_callback(button, [](Rid sender, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto at = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender));
        // Run once this click is over: most of them rebuild the card.
        if (at > 0 && at <= app.universe_callbacks_.size()) app.encore_pending_.push_back(app.universe_callbacks_[at - 1]);
    }, this);
    return button;
}

void App::render_universe_card() {
    const auto body = id("memory.card.body");
    Rwidget_clear_children(body);
    universe_callbacks_.clear();
    const bool shown = !universe_card_.empty() && !(memory_.searching() && memory_.matches().empty());
    Rwidget_set_visibility(id("memory.card"), shown ? R_VISIBLE : R_COLLAPSED);
    if (!shown) return;
    Rscroll_box_set_offset(id("memory.card.scroll"), 0.0f, 0.0f);
    if (memory_.searching()) render_universe_found(body);
    else if (memory_.conflict() >= 0) render_universe_conflict(body, memory_.conflict());
    else if (const int index = memory_.universe().find(memory_.selected_id()); index >= 0) render_universe_record(body, index);
}

void App::render_universe_found(Rid body) {
    const auto& universe = memory_.universe();
    const auto list = box(body, true, 2.0f);
    Rslot_set_padding(list, -10, -8, -10, -10);
    size_t shown = 0;
    for (const int match : memory_.matches()) {
        if (shown++ >= 12) { label(list, "and " + std::to_string(memory_.matches().size() - 12) + " more", "muted", 12.0f); break; }
        const auto& found = universe.bodies[static_cast<size_t>(match)];
        const auto where = found.system < 0 ? std::string("Whole project") : universe.systems[static_cast<size_t>(found.system)].name;
        const auto row = Rwidget_add_child(list, universe_button("", controls::Button::Flat, [this, record = found.record.id] {
            Rtext_input_set_text(id("memory.search"), "");
            memory_.search("");
            memory_.select(record);
            universe_changed();
            Rwidget_focus(id("memory.canvas"));
        }));
        Rwidget_set_size(row, -1.0f, -1.0f);
        Rslot_set_halign(row, R_HALIGN_FILL);
        Rwidget_set_metric(row, R_METRIC_PADDING_X, 10.0f);
        Rwidget_set_metric(row, R_METRIC_PADDING_Y, 8.0f);
        Rwidget_set_accessible_name(row, (found.record.name + ", " + universe_kind_words(found) + ", " + where).c_str());
        const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(words, 1.0f);
        Rwidget_set_hit_testable(words, R_FALSE);
        Rslot_set_halign(words, R_HALIGN_FILL);
        Rlabel_set_ellipsis(label(words, found.record.name), R_TRUE);
        label(words, universe_kind_words(found) + " · " + where, "muted", 12.0f);
    }
}

void App::render_universe_record(Rid body, int index) {
    const auto& universe = memory_.universe();
    const auto item = universe.bodies[static_cast<size_t>(index)];
    const auto& record = item.record;
    const auto now = wall_now();
    const auto head = box(body, true, 5.0f);
    auto kind = universe_kind_words(item);
    if (item.superseded) kind += " · no longer holds";
    else if (item.at > 0) kind += (item.kind == UniverseKind::Run ? " · " : " · kept ") + day_words(item.at, now);
    tint(label(head, kind, nullptr, 12.0f), item.superseded ? R_COLOR_TEXT_PLACEHOLDER : R_COLOR_ACCENT);
    const auto name = label(head, record.name, "title display", 21.0f, true);
    Rlabel_set_font(name, display_font());
    Rlabel_set_selectable(name, R_TRUE);

    if (universe_editing_ == record.id) {
        const auto editor = Rwidget_add_child(body, Rwidget_create(R_WIDGET_TEXT_EDITOR));
        Rtext_editor_set_line_numbers(editor, R_FALSE);
        Rtext_editor_set_word_wrap(editor, R_TRUE);
        Rwidget_set_size(editor, -1.0f, 170.0f);
        Rwidget_set_accessible_name(editor, "The record: its first line is what holds, the rest why");
        Rtext_editor_set_text(editor, universe_draft_.c_str());
        Rtext_editor_set_changed_callback(editor, [](Rid sender, void* user) { static_cast<App*>(user)->universe_draft_ = Rtext_editor_get_text(sender); }, this);
        label(body, "The first line is what holds; the rest says why.", "muted", 12.0f, true);
        const auto row = box(body, false, 8.0f);
        Rwidget_add_child(row, universe_button("Save", controls::Button::Primary, [this, record] {
            CaptainCreation edited;
            edited.fact = record;
            captain_edit_creation(edited, universe_draft_);
            if (!edited.error.empty()) return set_status(edited.error);
            universe_editing_.clear();
            if (change_knowledge({record.id}, [&](KnowledgeGraph& graph) { captain_keep(graph, edited.fact); })) set_status("Record changed · agents read it as it is now");
        }));
        Rwidget_add_child(row, universe_button("Cancel", controls::Button::Flat, [this] { universe_editing_.clear(); render_universe_card(); }));
        Rwidget_focus(editor);
        return;
    }

    if (item.kind != UniverseKind::Run) {
        const auto why = said(record);
        if (why.empty()) label(body, "No reason was written down. Edit it to say why.", "muted", 13.0f, true);
        else Rlabel_set_selectable(label(body, cut(why, 900), nullptr, 0.0f, true), R_TRUE);
    }

    const auto row_to = [&](Rid parent, const std::string& title, const std::string& detail, std::function<void()> run) {
        const auto row = Rwidget_add_child(parent, universe_button("", controls::Button::Flat, std::move(run)));
        Rwidget_set_size(row, -1.0f, -1.0f);
        Rslot_set_halign(row, R_HALIGN_FILL);
        Rslot_set_padding(row, -10, 0, -10, 0);
        Rwidget_set_metric(row, R_METRIC_PADDING_X, 10.0f);
        Rwidget_set_metric(row, R_METRIC_PADDING_Y, 6.0f);
        Rwidget_set_accessible_name(row, (title + ", " + detail).c_str());
        const auto words = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(words, 1.0f);
        Rwidget_set_hit_testable(words, R_FALSE);
        Rslot_set_halign(words, R_HALIGN_FILL);
        Rlabel_set_ellipsis(label(words, title), R_TRUE);
        label(words, detail, "muted", 12.0f);
    };
    // Where it comes from.
    const auto origin = box(body, true, 3.0f);
    label(origin, "Where it comes from", "section", 12.0f);
    if (const auto* chat = item.thread.empty() ? nullptr : thread_store_.find(item.thread)) {
        row_to(origin, chat->title, "Chat · open it", [this, thread = item.thread] { open_captain_chat(workspace_.root(), thread); });
    } else {
        auto source = record.source;
        if (source.rfind("run:", 0) == 0) source = "A run whose chat is no longer here";
        else if (source.rfind("chat:", 0) == 0) source = "A chat that is no longer here";
        else if (source == "captain") source = "You, through the Captain";
        Rlabel_set_selectable(label(origin, cut(source, 160), nullptr, 13.0f, true), R_TRUE);
    }
    // What it is tied to.
    bool tied = false;
    for (const auto& link : universe.links) tied = tied || link.from == index || link.to == index;
    if (tied) {
        const auto links = box(body, true, 1.0f);
        label(links, "What it is tied to", "section", 12.0f);
        size_t shown = 0;
        for (size_t i = 0; i < universe.links.size() && shown < 8; ++i) {
            const auto& link = universe.links[i];
            if (link.from != index && link.to != index) continue;
            ++shown;
            const auto other = universe.bodies[static_cast<size_t>(link.from == index ? link.to : link.from)].record;
            const auto words = link_words(link.type, link.from == index) + (link.type == "holds_with" && !link.reason.empty() ? ": " + cut(link.reason, 70) : "");
            if (link.conflict) row_to(links, other.name, words + " · decide", [this, i] { memory_.show_conflict(static_cast<int>(i)); universe_changed(); });
            else row_to(links, other.name, words, [this, id = other.id] { memory_.select(id); universe_changed(); });
        }
    }
    // Whether anyone reads it.
    if (item.kind != UniverseKind::Run && !item.superseded) {
        const auto* reads = knowledge_reads_.find(record.id);
        label(body, !reads ? "Not given to a run yet, since Stellar began to count."
            : "Given to " + counted(static_cast<size_t>(reads->runs), "run") + ", the last one " + captain_when(reads->last_at, now) + ".", "muted", 13.0f, true);
    }
    if (const auto transcript = property(record, "transcript"); item.kind == UniverseKind::Run && !transcript.empty()) {
        if (universe_transcript_) {
            const auto text = label(body, transcript.size() > 5000 ? cut(transcript, 5000) + "\n… the rest is in its chat" : transcript, "muted", 13.0f, true);
            Rlabel_set_selectable(text, R_TRUE);
        }
        Rslot_set_halign(Rwidget_add_child(body, universe_button(universe_transcript_ ? "Hide what was said" : "Show what was said", controls::Button::Secondary, [this] { universe_transcript_ = !universe_transcript_; render_universe_card(); })), R_HALIGN_LEFT);
    }
    // What leads somewhere on the first line, what changes the record on the second.
    const auto leads = box(body, false, 8.0f);
    Rwidget_add_child(leads, universe_button("Open memory", controls::Button::Primary, [this, id = record.id] { open_memory_record(id); }, "Open the whole record in Knowledge"));
    const auto tools = box(body, false, 4.0f);
    Rslot_set_padding(tools, -10, -6, 0, 0);
    if (item.superseded) {
        Rwidget_add_child(leads, universe_button("Bring it back", controls::Button::Secondary, [this, id = record.id] {
            if (change_knowledge({id}, [&](KnowledgeGraph& graph) { graph.restore(id); })) set_status("It holds again · agents read it from now on");
        }, "It holds again, and agents read it"));
    } else {
        Rwidget_add_child(leads, universe_button("Ask the Captain", controls::Button::Secondary, [this, name = record.name] {
            open_captain();
            // What was read before may be from another day: wait for the stores, they are quick.
            if (captain_reading_.valid()) {
                try { captain_library_ = captain_reading_.get(); } catch (const std::exception&) {}
                captain_read_once_ = true;
                apply_captain_live();
            }
            ask_captain("What do we know about “" + cut(name, 120) + "”, and does the code follow it?");
        }, "Ask what is known about it, and whether the code follows it"));
        if (item.kind != UniverseKind::Run) Rwidget_add_child(tools, universe_button("Edit", controls::Button::Flat, [this, record] {
            CaptainCreation open;
            open.fact = record;
            if (open.fact.properties.find("rationale") == open.fact.properties.end()) if (const auto why = said(record); !why.empty()) open.fact.properties["rationale"] = why;
            universe_draft_ = captain_creation_text(open);
            universe_editing_ = record.id;
            render_universe_card();
        }));
    }
    Rwidget_add_child(tools, universe_button("Forget", controls::Button::Flat, [this] { forget_memory(); }, "Delete it, and what ties it to others"));
}

std::string App::knowledge_page(const GraphOperation& record) const {
    // Names and reasons are someone's words, not Markdown: what would format them is written as it is.
    const auto plain = [](const std::string& text) {
        std::string out;
        for (const char c : text) { if (std::string_view("\\`*_[]<>#|~").find(c) != std::string_view::npos) out += '\\'; out += c == '\n' ? ' ' : c; }
        return out;
    };
    const auto quoted = [](const std::string& text) {
        std::string fence = "```";
        while (text.find(fence) != std::string::npos) fence += '`';
        return fence + "text\n" + text + (text.empty() || text.back() != '\n' ? "\n" : "") + fence + "\n\n";
    };
    const auto sentence = [](std::string words) {
        std::replace(words.begin(), words.end(), '_', ' ');
        if (!words.empty()) words[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(words[0])));
        return words;
    };
    const auto& graph = workspace_.knowledge();
    const auto entities = graph.entities(), relations = graph.relations();
    const auto named = [&](const std::string& other) {
        const auto found = std::find_if(entities.begin(), entities.end(), [&](const auto& item) { return item.id == other; });
        return found == entities.end() ? other : found->name;
    };
    const bool relation = record.kind == GraphOpKind::Relate, run = record.entity_type == "episode";
    std::string page = "## " + plain(relation ? named(record.source_id) : record.name) + "\n\n";
    if (relation) page += sentence(link_words(record.entity_type, true)) + " **" + plain(named(record.target_id)) + "**\n\n";
    // What it is, what part it is about, since when, and whether it still holds.
    std::string facts = relation ? "A link between two records" : run ? "Run memory" : sentence(record.entity_type);
    if (const auto area = property(record, "area"); !area.empty()) facts += " · " + plain(area);
    if (const auto at = knowledge_date(record); at > 0) facts += " · kept " + day_words(at, wall_now());
    if (knowledge_superseded(record)) facts += " · no longer holds" + (property(record, "superseded_by").empty() ? "" : ", replaced by " + plain(named(property(record, "superseded_by"))));
    page += "*" + facts + "*\n\n";
    const auto why = run ? std::string() : said(record);
    if (!why.empty()) page += plain(why) + "\n\n";
    else if (!run) page += relation ? "" : "No reason was written down.\n\n";
    // Anything else it was given.
    std::string more;
    for (const auto& [name, value] : record.properties) {
        if (value.empty() || value == why || name == "area" || name == "transcript" || name == "status" || name == "memory" || name == "session_id" || name == "superseded_by" || name == "task" || knowledge_bookkeeping(name)) continue;
        more += "- **" + plain(sentence(name)) + ":** " + plain(cut(value, 600)) + "\n";
    }
    if (!more.empty()) page += more + "\n";
    page += "### Where it comes from\n\n";
    const auto& bodies = memory_.universe().bodies;
    const int at = memory_.universe().find(record.id);
    const auto* chat = at < 0 || bodies[static_cast<size_t>(at)].thread.empty() ? nullptr : thread_store_.find(bodies[static_cast<size_t>(at)].thread);
    const auto& source = record.source;
    page += (chat ? "The chat “" + plain(chat->title) + "”" : source.rfind("run:", 0) == 0 ? std::string("A run whose chat is no longer here") : source.rfind("chat:", 0) == 0 ? std::string("A chat that is no longer here")
        : source == "captain" ? std::string("You, through the Captain") : source.empty() ? std::string("It was not written down") : plain(std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(source[0])))) + source.substr(1))) + ".\n\n";
    if (const auto evidence = property(record, "evidence"); !evidence.empty()) page += plain(cut(evidence, 600)) + "\n\n";
    std::string ties;
    if (!relation) for (const auto& link : relations) {
        if (link.source_id != record.id && link.target_id != record.id) continue;
        const bool from = link.source_id == record.id;
        ties += "- " + plain(link_words(link.entity_type, from)) + " **" + plain(named(from ? link.target_id : link.source_id)) + "**";
        if (const auto reason = said(link); !reason.empty()) ties += ": " + plain(cut(reason, 300));
        ties += "\n";
    }
    if (!ties.empty()) page += "### What it is tied to\n\n" + ties + "\n";
    if (const auto transcript = property(record, "transcript"); !transcript.empty()) page += "### What was said\n\n" + quoted(cut(transcript, 8000));
    if (!run && !relation) {
        const auto* reads = knowledge_reads_.find(record.id);
        page += "### Who reads it\n\n" + std::string(knowledge_superseded(record) ? "No agent: it no longer holds." : !reads ? "No run was given it yet, since Stellar began to count."
            : counted(static_cast<size_t>(reads->runs), "run") + " so far, the last one " + captain_when(reads->last_at, wall_now()) + ".") + "\n\n";
    }
    return page + "*Its id is* `" + record.id + "`";
}

void App::open_memory_record(const std::string& record) {
    open_knowledge_id_ = record;
    Rtext_input_set_text(id("knowledge.search"), "");
    open_knowledge_view(0);
    const auto found = std::find_if(knowledge_records_.begin(), knowledge_records_.end(), [&](const auto& item) { return item.id == record; });
    if (found == knowledge_records_.end()) return;
    open_knowledge(static_cast<int>(found - knowledge_records_.begin()));
    Rscroll_box_set_offset(id("knowledge.detail.scroll"), 0.0f, 0.0f);
    // The list is laid out with its page: it goes to the record once that is on screen.
    encore_pending_.push_back([this, index = current_knowledge_] { Rlist_view_scroll_to_item(id("knowledge.results"), index); });
}

void App::render_universe_conflict(Rid body, int index) {
    const auto& universe = memory_.universe();
    const auto link = universe.links[static_cast<size_t>(index)];
    const auto one = universe.bodies[static_cast<size_t>(link.from)].record, other = universe.bodies[static_cast<size_t>(link.to)].record;
    const auto head = box(body, true, 6.0f);
    tint(label(head, "Two records disagree", nullptr, 12.0f), R_COLOR_WARNING);
    const auto title = label(head, link.reason.empty() ? "They cannot both hold." : cut(link.reason, 260), "title display", 19.0f, true);
    Rlabel_set_font(title, title_font());
    label(body, "Agents read both, so they can follow either. Which one holds?", "muted", 0.0f, true);
    const auto choice = [&](const GraphOperation& record) {
        const auto button = Rwidget_add_child(body, universe_button("", controls::Button::Secondary, [this, relation = link.relation, one = one.id, other = other.id, keep = record.id] {
            if (!change_knowledge({one, other, relation}, [&](KnowledgeGraph& graph) { graph.settle(relation, keep); })) return;
            set_status("Settled · the other record stays here, but no agent reads it");
            memory_.select(keep);
            universe_changed();
        }, "This one holds; the other is kept, but agents no longer read it"));
        Rwidget_set_size(button, -1.0f, -1.0f);
        Rslot_set_halign(button, R_HALIGN_FILL);
        Rwidget_set_metric(button, R_METRIC_PADDING_X, 14.0f);
        Rwidget_set_metric(button, R_METRIC_CORNER_RADIUS, 12.0f);
        Rwidget_set_metric(button, R_METRIC_PADDING_Y, 10.0f);
        Rwidget_set_accessible_name(button, ("This holds: " + record.name).c_str());
        const auto words = Rwidget_add_child(button, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(words, 2.0f);
        Rwidget_set_hit_testable(words, R_FALSE);
        Rslot_set_halign(words, R_HALIGN_FILL);
        label(words, cut(record.name, 160), nullptr, 0.0f, true);
        const auto at = knowledge_date(record);
        if (const auto why = said(record); !why.empty()) label(words, cut(why, 140), "muted", 12.0f, true);
        if (at > 0) label(words, "Kept " + day_words(at, wall_now()), "muted", 12.0f);
    };
    choice(one);
    choice(other);
    if (!universe_explaining_) {
        Rslot_set_halign(Rwidget_add_child(body, universe_button("Both hold, let me explain", controls::Button::Flat, [this] { universe_explaining_ = true; universe_draft_.clear(); render_universe_card(); })), R_HALIGN_LEFT);
        return;
    }
    const auto editor = Rwidget_add_child(body, Rwidget_create(R_WIDGET_TEXT_EDITOR));
    Rtext_editor_set_line_numbers(editor, R_FALSE);
    Rtext_editor_set_word_wrap(editor, R_TRUE);
    Rwidget_set_size(editor, -1.0f, 96.0f);
    Rwidget_set_accessible_name(editor, "How both records hold");
    Rtext_editor_set_text(editor, universe_draft_.c_str());
    Rtext_editor_set_changed_callback(editor, [](Rid sender, void* user) { static_cast<App*>(user)->universe_draft_ = Rtext_editor_get_text(sender); }, this);
    const auto row = box(body, false, 8.0f);
    Rwidget_add_child(row, universe_button("Both hold", controls::Button::Primary, [this, relation = link.relation, one = one.id, other = other.id] {
        auto why = universe_draft_;
        why.erase(0, std::min(why.find_first_not_of(" \t\r\n"), why.size()));
        while (!why.empty() && std::isspace(static_cast<unsigned char>(why.back()))) why.pop_back();
        if (why.empty()) return set_status("Say how both hold: agents read your reason with them");
        if (!change_knowledge({one, other, relation}, [&](KnowledgeGraph& graph) { graph.settle(relation, {}, why); })) return;
        set_status("Settled · agents read both, with your reason");
        memory_.select(one);
        universe_changed();
    }));
    Rwidget_add_child(row, universe_button("Cancel", controls::Button::Flat, [this] { universe_explaining_ = false; render_universe_card(); }));
    Rwidget_focus(editor);
}

// ---- How it grew --------------------------------------------------------------------------------

// Where each record stands on the rail, 0 to 1, oldest first: by its day, or, for records from before
// days were written down, by its turn.
std::vector<float> App::universe_ticks() const {
    const auto& universe = memory_.universe();
    std::vector<float> ticks;
    if (universe.dated(wall_now())) {
        const auto moments = universe.moments();
        const double whole = std::max<double>(1.0, static_cast<double>(wall_now() - moments.front()));
        for (const auto at : moments) ticks.push_back(static_cast<float>(static_cast<double>(at - moments.front()) / whole));
    } else if (universe.bodies.size() > 1) {
        for (size_t i = 0; i < universe.bodies.size(); ++i) ticks.push_back(static_cast<float>(i) / static_cast<float>(universe.bodies.size() - 1));
    }
    return ticks;
}

void App::set_universe_time(float position) {
    universe_time_ = std::clamp(position, 0.0f, 1.0f);
    const auto& universe = memory_.universe();
    const bool whole = universe_time_ >= 0.999f || universe.bodies.empty();
    if (universe.dated(wall_now())) {
        const auto first = universe.moments().front();
        memory_.set_first(0);
        memory_.set_moment(whole ? 0 : first + static_cast<std::int64_t>(static_cast<double>(wall_now() - first) * universe_time_));
    } else {
        memory_.set_moment(0);
        memory_.set_first(whole ? 0 : 1 + static_cast<int>(universe_time_ * static_cast<float>(universe.bodies.size() - 1) + 0.001f));
    }
    universe_changed();
}

void App::paint_universe_rail(Rid widget, RPainter* painter, float width, float height) {
    const auto ticks = universe_ticks();
    if (ticks.empty()) return;
    const auto ink = [&](RColorRole role, float alpha, float (&c)[4]) { Rwidget_get_color(widget, role, &c[0], &c[1], &c[2], &c[3]); c[3] *= alpha; };
    float accent[4], track[4], text[4];
    ink(R_COLOR_ACCENT, 1.0f, accent);
    ink(R_COLOR_TEXT_DISABLED, 0.45f, track);
    ink(R_COLOR_TEXT, 1.0f, text);
    const float left = 8.0f, span = width - 16.0f, y = height * 0.5f, at = left + span * universe_time_;
    Rdraw_rect(painter, left, y - 1.0f, span, 2.0f, 1.0f, track[0], track[1], track[2], track[3] * 0.6f);
    Rdraw_rect(painter, left, y - 1.0f, at - left, 2.0f, 1.0f, accent[0], accent[1], accent[2], accent[3]);
    // A dot for each day something was kept, larger for a fuller day.
    const bool dated = memory_.universe().dated(wall_now());   // (else one dot a record)
    for (size_t i = 0; i < ticks.size();) {
        size_t same = i + 1;
        while (dated && same < ticks.size() && ticks[same] - ticks[i] < 1.0f / 60.0f) ++same;
        const float x = left + span * ticks[i], r = std::min(6.0f, 2.6f + 0.7f * static_cast<float>(same - i));
        const auto& c = x <= at + 1.0f ? accent : track;
        Rdraw_circle(painter, x, y, r, c[0], c[1], c[2], std::max(c[3], 0.5f));
        i = same;
    }
    Rdraw_circle(painter, at, y, 7.5f, text[0], text[1], text[2], 1.0f);
    if (Rwidget_is_focused(widget)) Rdraw_rect_outline(painter, at - 11.0f, y - 11.0f, 22.0f, 22.0f, 11.0f, 1.5f, accent[0], accent[1], accent[2], 0.9f);
}

int App::universe_rail_event(Rid widget, const REvent* event) {
    float x, y, width = 0.0f, height;
    Rwidget_get_rect(widget, &x, &y, &width, &height);
    const auto go = [&](float local) { universe_playing_ = false; set_universe_time((local - 8.0f) / std::max(1.0f, width - 16.0f)); };
    switch (event->type) {
    case R_EVENT_MOUSE_DOWN:
        if (event->button != R_MOUSE_LEFT) return R_FALSE;
        Rwidget_focus(widget);
        universe_dragging_ = true;
        go(event->local_x);
        return R_TRUE;
    case R_EVENT_MOUSE_MOVE:
        Rwidget_set_cursor(widget, R_CURSOR_HAND);
        if (universe_dragging_) go(event->local_x);
        return universe_dragging_ ? R_TRUE : R_FALSE;
    case R_EVENT_MOUSE_UP:
        universe_dragging_ = false;
        return R_TRUE;
    case R_EVENT_KEY_DOWN: {
        // The arrows go from one day something was kept to the next.
        const auto ticks = universe_ticks();
        if (ticks.empty()) return R_FALSE;
        float next = -1.0f;
        if (event->key == R_KEY_HOME) next = 0.0f;
        else if (event->key == R_KEY_END) next = 1.0f;
        else if (event->key == R_KEY_SPACE) { universe_action("memory.play"); return R_TRUE; }
        else if (event->key == R_KEY_RIGHT) { next = 1.0f; for (const auto at : ticks) if (at > universe_time_ + 0.002f) { next = at + 0.0015f; break; } }
        else if (event->key == R_KEY_LEFT) { next = 0.0f; for (const auto at : ticks) if (at < universe_time_ - 0.004f) next = at + 0.0015f; }
        else return R_FALSE;
        universe_playing_ = false;
        set_universe_time(next);
        return R_TRUE;
    }
    default: return R_FALSE;
    }
}

bool App::universe_action(const std::string& name) {
    if (name == "memory.fit") {
        memory_.select("");
        memory_.fit();
        universe_changed();
        Rwidget_focus(id("memory.canvas"));
        return true;
    }
    if (name == "memory.center") {
        memory_.recenter();
        Rwidget_invalidate(id("memory.canvas"));
        return true;
    }
    if (name == "memory.closer" || name == "memory.farther") {
        memory_.zoom_by(name == "memory.closer" ? 1.35f : 1.0f / 1.35f);
        Rwidget_invalidate(id("memory.canvas"));
        return true;
    }
    if (name == "memory.conflict") {
        const auto open = memory_.universe().conflicts();
        if (open.empty()) return true;
        if (memory_.searching()) { Rtext_input_set_text(id("memory.search"), ""); memory_.search(""); }
        if (universe_time_ < 1.0f) set_universe_time(1.0f);
        memory_.show_conflict(open.front());
        universe_changed();
        return true;
    }
    if (name == "memory.play") {
        universe_playing_ = !universe_playing_;
        if (universe_playing_) {
            memory_.select("");
            if (memory_.focused() >= 0) memory_.fit();
            if (Raccessibility_get_reduce_motion()) { universe_playing_ = false; set_universe_time(universe_time_ >= 0.999f ? 0.0f : 1.0f); return true; }
            if (universe_time_ >= 0.999f) set_universe_time(0.0f);
            else universe_changed();
        }
        return true;
    }
    return false;
}

void App::pump_universe() {
    if (!universe_open()) {
        if (universe_playing_ || universe_time_ < 1.0f) { universe_playing_ = false; set_universe_time(1.0f); }
        return;
    }
    static auto last = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    const float step = std::min(0.1f, std::chrono::duration<float>(now - std::exchange(last, now)).count());
    if (universe_playing_) {
        set_universe_time(universe_time_ + step / 8.0f);
        if (universe_time_ >= 0.999f) universe_playing_ = false;
        Rwindow_request_redraw(window_);
    }
    Rwidget_set_visibility(id("memory.play.icon"), universe_playing_ ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("memory.pause.icon"), universe_playing_ ? R_VISIBLE : R_COLLAPSED);
    // The card is as tall as what it says, up to the room there is.
    float x, y, width, height = 0.0f, page = 0.0f;
    Rwidget_get_rect(id("memory.canvas"), &x, &y, &width, &page);
    // A narrow page keeps its title whole: the field gives way first, then the notice says it shorter.
    const bool narrow = width < 900.0f;
    if (narrow != universe_narrow_) {
        universe_narrow_ = narrow;
        Rwidget_set_size(id("memory.search.box"), narrow ? 168.0f : 250.0f, -1.0f);
        Rtext_input_set_placeholder(id("memory.search"), narrow ? "Find…" : "Find in the universe…");
        universe_changed();
    }
    const bool card = Rwidget_get_visibility(id("memory.card")) == R_VISIBLE;
    if (card) {
        Rwidget_get_rect(id("memory.card.body"), &x, &y, &width, &height);
        const float tall = std::clamp(height + 38.0f, 80.0f, std::max(160.0f, page - 88.0f - 70.0f));
        if (height > 1.0f && std::abs(tall - universe_card_height_) > 0.5f) {
            universe_card_height_ = tall;
            Rwidget_set_size(id("memory.card.scroll"), -1.0f, tall);
            Rwindow_request_redraw(window_);
        }
    }
    Rwidget_set_visibility(id("memory.view"), memory_.universe().bodies.empty() ? R_COLLAPSED : R_VISIBLE);
    memory_.set_insets(78.0f, card ? 384.0f : 0.0f, 92.0f);
}

} // namespace stellar
