#include "page_notes.hpp"
#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <map>
#include <sstream>
#include <stdexcept>

namespace stellar {
namespace fs = std::filesystem;
using json = nlohmann::json;
namespace {

std::string cut(const std::string& text, size_t bytes) {
    if (text.size() <= bytes) return text;
    while (bytes > 0 && (static_cast<unsigned char>(text[bytes]) & 0xC0) == 0x80) --bytes;
    return text.substr(0, bytes) + "…";
}

std::string spaced(const std::string& text) {
    std::string out;
    for (const char c : text) {
        if (std::isspace(static_cast<unsigned char>(c))) { if (!out.empty() && out.back() != ' ') out += ' '; }
        else out += c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

int line_of(const std::string& text, size_t at) { return 1 + static_cast<int>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(at), '\n')); }

// Where `words` is, once; npos when it is not there or there more than once.
size_t only(const std::string& text, const std::string& words) {
    if (words.empty()) return std::string::npos;
    const auto at = text.find(words);
    return at == std::string::npos || text.find(words, at + 1) != std::string::npos ? std::string::npos : at;
}

std::string escaped(const std::string& text) {
    std::string out;
    for (const char c : text) out += c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : std::string(1, c);
    return out;
}

// The number a line like "Note 2: …" or "**Note 2.** …" opens with; 0 for any other line.
int note_named(const std::string& line) {
    size_t at = line.find_first_not_of(" \t*#_>-");
    if (at == std::string::npos || line.size() < at + 6) return 0;
    std::string head = line.substr(at, 5);
    std::transform(head.begin(), head.end(), head.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (head != "note ") return 0;
    at += 5;
    int number = 0;
    size_t digits = 0;
    while (at < line.size() && std::isdigit(static_cast<unsigned char>(line[at])) && digits < 4) number = number * 10 + (line[at++] - '0'), ++digits;
    if (!digits || (at < line.size() && std::isalnum(static_cast<unsigned char>(line[at])))) return 0;
    return number;
}

std::optional<std::string> file_text(const fs::path& path) {
    std::error_code error;
    if (!fs::is_regular_file(path, error)) return std::nullopt;
    return read_file(path);
}

} // namespace

PageNoteStore::PageNoteStore(fs::path workspace) : path_(std::move(workspace) / ".stellar" / "page-notes.json") {}

PageNote* PageNoteStore::find(int id) {
    const auto found = std::find_if(notes.begin(), notes.end(), [&](const auto& note) { return note.id == id; });
    return found == notes.end() ? nullptr : &*found;
}

int PageNoteStore::next_id() const {
    int id = 1;
    for (const auto& note : notes) id = std::max(id, note.id + 1);
    return id;
}

void PageNoteStore::load() {
    notes.clear();
    const auto text = path_.empty() ? std::nullopt : file_text(path_);
    if (!text) return;
    const auto data = json::parse(*text, nullptr, false);
    if (!data.is_object() || !data.contains("notes") || !data["notes"].is_array()) return;
    for (const auto& item : data["notes"]) {
        try {
            PageNote note;
            note.id = item.at("id").get<int>();
            note.page = item.at("page").get<std::string>();
            note.text = item.at("text").get<std::string>();
            note.name = item.value("name", "");
            note.selector = item.value("selector", "");
            note.html = item.value("html", "");
            note.words = item.value("words", "");
            note.place = item.value("place", "");
            note.area = item.value("area", std::array<float, 4>{});
            note.window = item.value("window", std::array<int, 2>{});
            note.picture = item.value("picture", "");
            note.state = item.value("state", "new");
            note.thread = item.value("thread", "");
            note.checkpoint = item.value("checkpoint", "");
            note.steps = item.value("steps", std::vector<size_t>{});
            note.together = item.value("together", std::vector<int>{});
            note.before = item.value("before", false);
            notes.push_back(std::move(note));
        } catch (const json::exception&) {
        }
    }
}

void PageNoteStore::save() const {
    if (path_.empty()) return;
    auto items = json::array();
    for (const auto& note : notes)
        items.push_back({{"id", note.id}, {"page", note.page}, {"text", note.text}, {"name", note.name}, {"selector", note.selector}, {"html", note.html}, {"words", note.words}, {"place", note.place},
                         {"area", note.area}, {"window", note.window}, {"picture", note.picture}, {"state", note.state}, {"thread", note.thread}, {"checkpoint", note.checkpoint},
                         {"steps", note.steps}, {"together", note.together}, {"before", note.before}});
    fs::create_directories(path_.parent_path());
    write_file(path_, json{{"version", 1}, {"notes", items}}.dump(1, ' ', false, json::error_handler_t::replace) + "\n");
}

int page_note_line(const std::string& source, const PageNote& note) {
    for (const auto& words : {note.words, escaped(note.words)}) {
        if (words.size() < 3) continue;
        if (const auto at = only(source, words); at != std::string::npos) return line_of(source, at);
        // Longer texts are often broken over lines: their first part is enough when it is there once.
        const auto first = words.substr(0, words.find('\n'));
        if (first.size() >= 8) if (const auto at = only(source, first); at != std::string::npos) return line_of(source, at);
    }
    for (const char* name : {"id=\"", "class=\""}) {
        const auto from = note.html.find(name);
        if (from == std::string::npos || from > note.html.find('>')) continue;
        const auto value = from + std::string(name).size(), to = note.html.find('"', value);
        if (to == std::string::npos) continue;
        if (const auto at = only(source, note.html.substr(from, to - from + 1)); at != std::string::npos) return line_of(source, at);
    }
    return 0;
}

std::string page_notes_prompt(const std::string& page, const std::vector<PageNote>& notes, const std::string& source) {
    std::ostringstream out;
    const auto file = page.find_first_of(" \t") == std::string::npos ? "@" + page : "@\"" + page + "\"";
    out << (notes.size() == 1 ? "A note on the page " : "Notes on the page ") << file << ", each about one spot of it.\n";
    for (size_t i = 0; i < notes.size(); ++i) {
        const auto& note = notes[i];
        out << "\n" << (i + 1) << ". " << spaced(note.text) << "\n   - " << note.name;
        if (const int line = page_note_line(source, note); line > 0) out << ", line " << line;
        if (note.area[2] > 0.0f) out << ", only a part of it (see the picture)";
        if (!note.place.empty()) out << ", at " << note.place;
        out << "\n   - In the page: `" << cut(spaced(note.selector), 160) << "`";
        if (!note.picture.empty()) out << "\n   - Picture: " << note.picture;
        out << "\n";
    }
    out << "\nThe page was " << notes.front().window[0] << " × " << notes.front().window[1] << " pixels.";
    if (notes.size() > 1) out << " Do them one at a time and in this order: open each with a line of its own that starts with “Note 1:”, “Note 2:”… and says what you change, then make that change, and only then go to the next.";
    else out << " Open with a line that starts with “Note 1:” and says what you change.";
    out << " Change only what each note asks, with edits as small as they can be, and keep the rest of the page as it is.";
    return out.str();
}

std::vector<int> page_note_steps(const std::vector<ClaudeEvent>& events, const std::vector<CheckpointStep>& steps, size_t count, int& current) {
    std::vector<int> owner(steps.size(), -1);
    std::map<std::string, std::pair<std::string, std::string>> tools;
    std::string streamed;
    size_t at = 0;
    current = -1;
    const auto read = [&](const std::string& text) {
        std::istringstream lines(text);
        for (std::string line; std::getline(lines, line);) if (const int number = note_named(line); number >= 1 && number <= static_cast<int>(count)) current = number - 1;
    };
    // What changed with no tool to name it belongs to the note being worked on; but what was only found
    // when the run ended may be anyone's.
    const auto take = [&](size_t upto) { for (; at < upto; ++at) owner[at] = steps[at].tool.empty() && count > 1 ? -1 : current; };
    for (const auto& event : events) {
        if (!event.parent_tool_id.empty() && event.kind != EventKind::ToolStarted && event.kind != EventKind::ToolFinished) continue;
        switch (event.kind) {
        case EventKind::AssistantDelta: streamed += event.text; break;
        case EventKind::AssistantMessage: streamed.clear(); read(event.text); break;
        case EventKind::ToolStarted:
        case EventKind::SubagentStarted:
            read(streamed);
            streamed.clear();
            tools[event.tool_id] = {event.name, event.detail};
            break;
        case EventKind::ToolFinished:
            if (const auto tool = tools.find(event.tool_id); tool != tools.end()) {
                for (size_t ahead = at; ahead < steps.size(); ++ahead) {
                    if (steps[ahead].tool != tool->second.first || steps[ahead].detail != tool->second.second) continue;
                    take(ahead + 1);
                    break;
                }
            }
            break;
        default: break;
        }
    }
    read(streamed);
    take(steps.size());
    return owner;
}

void settle_page_notes(std::vector<PageNote*> notes, const std::vector<int>& owner) {
    std::vector<std::vector<size_t>> mine(notes.size());
    std::vector<size_t> all;
    bool told = true;
    for (size_t step = 0; step < owner.size(); ++step) {
        all.push_back(step + 1);
        if (owner[step] < 0 || owner[step] >= static_cast<int>(notes.size())) told = false;
        else mine[static_cast<size_t>(owner[step])].push_back(step + 1);
    }
    // Everything under the first note of several says the others were never named.
    if (notes.size() > 1 && !all.empty() && mine[0].size() == all.size()) told = false;
    for (size_t i = 0; i < notes.size(); ++i) {
        auto& note = *notes[i];
        note.steps = told ? mine[i] : all;
        note.together.clear();
        if (!told) for (const auto* other : notes) if (other->id != note.id) note.together.push_back(other->id);
        note.state = note.steps.empty() ? "nothing" : "done";
    }
}

std::optional<std::string> carry_change(const std::string& current, const std::string& from, const std::string& to) {
    if (current == from) return to;
    if (from == to) return current;
    size_t head = 0, tail = 0;
    const auto shorter = std::min(from.size(), to.size());
    while (head < shorter && from[head] == to[head]) ++head;
    while (tail < shorter - head && from[from.size() - 1 - tail] == to[to.size() - 1 - tail]) ++tail;
    const auto middle = from.size() - head - tail;
    const auto instead = to.substr(head, to.size() - head - tail);
    // With as much around it as still stands, so it is found in its own place and in no other.
    for (const size_t around : {size_t{160}, size_t{80}, size_t{40}, size_t{20}, size_t{10}}) {
        const auto above = std::min(head, around), below = std::min(tail, around);
        const auto needle = from.substr(head - above, above + middle + below);
        if (needle.size() < 8) return std::nullopt;
        const auto at = current.find(needle);
        if (at == std::string::npos) continue;
        if (current.find(needle, at + 1) != std::string::npos) return std::nullopt;
        return current.substr(0, at + above) + instead + current.substr(at + above + middle);
    }
    return std::nullopt;
}

std::vector<std::string> swap_page_note(const CheckpointStore& checkpoints, const fs::path& root, const PageNote& note, bool to_before) {
    const auto& steps = checkpoints.steps(note.checkpoint);
    auto order = note.steps;
    std::sort(order.begin(), order.end());
    if (to_before) std::reverse(order.begin(), order.end());   // the last one made is the first taken back
    std::map<std::string, std::optional<std::string>> files;
    for (const auto step : order) {
        if (step < 1 || step > steps.size()) throw std::runtime_error("The record of this change is no longer there");
        for (const auto& change : steps[step - 1].changes) {
            auto& now = files.try_emplace(change.path, file_text(root / change.path)).first->second;
            const auto earlier = checkpoints.text_at(note.checkpoint, step - 1, change.path), later = checkpoints.text_at(note.checkpoint, step, change.path);
            const auto& from = to_before ? later : earlier;
            const auto& to = to_before ? earlier : later;
            if (now == from) { now = to; continue; }
            if (!now || !from || !to) throw std::runtime_error(change.path + " was added or removed since");
            auto carried = carry_change(*now, *from, *to);
            if (!carried) throw std::runtime_error("Another change stands on the same words in " + change.path);
            now = std::move(*carried);
        }
    }
    std::vector<std::string> written;
    for (const auto& [path, text] : files) {
        if (text) {
            fs::create_directories((root / path).parent_path());
            write_file(root / path, *text);
        } else {
            std::error_code error;
            fs::remove(root / path, error);
        }
        written.push_back(path);
    }
    return written;
}

std::optional<std::string> task_without_note(const CheckpointStore& checkpoints, const PageNote& note, const std::string& path, bool without) {
    const auto& steps = checkpoints.steps(note.checkpoint);
    auto order = note.steps;
    std::sort(order.begin(), order.end());
    if (without) std::reverse(order.begin(), order.end());
    std::optional<std::string> now = checkpoints.texts(note.checkpoint, path).after;
    for (const auto step : order) {
        if (step < 1 || step > steps.size() || std::none_of(steps[step - 1].changes.begin(), steps[step - 1].changes.end(), [&](const auto& change) { return change.path == path; })) continue;
        const auto earlier = checkpoints.text_at(note.checkpoint, step - 1, path).value_or(""), later = checkpoints.text_at(note.checkpoint, step, path).value_or("");
        now = carry_change(*now, without ? later : earlier, without ? earlier : later);
        if (!now) return std::nullopt;
    }
    return now;
}

std::optional<std::string> retype_text(const std::string& source, const std::string& old_text, const std::string& new_text, int& places) {
    places = 0;
    if (old_text.empty()) return std::nullopt;
    std::optional<std::string> out;
    const auto plain = escaped(old_text);
    for (const auto& words : plain == old_text ? std::vector<std::string>{old_text} : std::vector<std::string>{plain, old_text}) {
        for (auto at = source.find(words); at != std::string::npos; at = source.find(words, at + words.size())) {
            ++places;
            if (places == 1) out = source.substr(0, at) + escaped(new_text) + source.substr(at + words.size());
        }
    }
    if (places != 1) return std::nullopt;
    return out;
}

} // namespace stellar
