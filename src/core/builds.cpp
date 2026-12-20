#include "builds.hpp"

#include "checkpoints.hpp"
#include "soundmap.hpp"
#include "sprite.hpp"
#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>

namespace stellar {
namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

constexpr size_t kBuildsKept = 400;
constexpr size_t kRunsRead = 200;
constexpr size_t kNotesKept = 200;
constexpr size_t kErrorsKept = 50;
constexpr size_t kPointsKept = 20000;

std::string lower(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string upper(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

std::string trim(std::string text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.pop_back();
    const auto first = text.find_first_not_of(" \t\r\n");
    return first == std::string::npos ? std::string() : text.substr(first);
}

bool word_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

std::string text_of(const json& item, const char* name) {
    return item.contains(name) && item[name].is_string() ? item[name].get<std::string>() : std::string();
}
double number_of(const json& item, const char* name, double otherwise) {
    return item.contains(name) && item[name].is_number() ? item[name].get<double>() : otherwise;
}

json parse_file(const fs::path& file) {
    std::error_code error;
    if (!fs::is_regular_file(file, error) || fs::file_size(file, error) > 8u * 1024u * 1024u) return json();
    std::ifstream in(file);
    return json::parse(in, nullptr, false);
}

// "" on success, else why not.
std::string save(const fs::path& file, const json& value) {
    try {
        write_file(file, value.dump(2, ' ', false, json::error_handler_t::replace) + "\n");
    } catch (const std::exception& error) {
        return error.what();
    }
    return {};
}

std::int64_t now_seconds() { return static_cast<std::int64_t>(std::time(nullptr)); }

std::string one_decimal(double value) {
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(1);
    out << value;
    return out.str();
}

// "12" for twelve, "12.5" for twelve and a half.
std::string short_number(double value) {
    const double whole = std::round(value);
    if (std::fabs(value - whole) < 0.05) return std::to_string(static_cast<long long>(whole));
    return one_decimal(value);
}

// A file's own name: what a json says is never a way out of the folder.
std::string name_only(const std::string& said) { return fs::path(said).filename().string(); }

json build_json(const BuildEntry& entry) {
    return {{"number", entry.number}, {"checkpoint", entry.checkpoint}, {"when", entry.when}, {"title", entry.title},
            {"files", entry.files}, {"photo", entry.photo}, {"flat", entry.flat}, {"note", entry.note}};
}

std::string save_builds(const fs::path& root, const std::vector<BuildEntry>& entries) {
    json all = json::array();
    for (const auto& entry : entries) all.push_back(build_json(entry));
    return save(builds_file(root), all);
}

// ---- Keys ------------------------------------------------------------------------------------------

// A key as the Stage names it: "ArrowLeft", "LEFT" and "ui_left" are Left, " " is Space, "KeyW" is W.
// "" when the text names no key.
std::string key_name(const std::string& said) {
    if (said == " ") return "Space";
    auto text = upper(trim(said));
    // (Phaser's keyboard.on('keydown-SPACE', …))
    for (const char* event : {"KEYDOWN-", "KEYUP-"}) if (text.rfind(event, 0) == 0) text.erase(0, std::string(event).size());
    if (text.rfind("UI_", 0) == 0) text.erase(0, 3);
    if (text.rfind("KEY_", 0) == 0) text.erase(0, 4);
    static const std::map<std::string, std::string> named = {
        {"SPACE", "Space"}, {"SPACEBAR", "Space"}, {"LEFT", "Left"}, {"ARROWLEFT", "Left"}, {"RIGHT", "Right"}, {"ARROWRIGHT", "Right"},
        {"UP", "Up"}, {"ARROWUP", "Up"}, {"DOWN", "Down"}, {"ARROWDOWN", "Down"}, {"ESC", "Esc"}, {"ESCAPE", "Esc"},
        {"ENTER", "Enter"}, {"RETURN", "Enter"}, {"SHIFT", "Shift"}, {"SHIFTLEFT", "Shift"}, {"SHIFTRIGHT", "Shift"}, {"LEFTSHIFT", "Shift"},
        {"CTRL", "Ctrl"}, {"CONTROL", "Ctrl"}, {"CONTROLLEFT", "Ctrl"}, {"CONTROLRIGHT", "Ctrl"}, {"LEFTCONTROL", "Ctrl"},
        {"TAB", "Tab"}, {"ALT", "Alt"}, {"BACKSPACE", "Backspace"}};
    if (const auto found = named.find(text); found != named.end()) return found->second;
    if (text.size() == 1 && std::isalnum(static_cast<unsigned char>(text[0]))) return text;
    if (text.size() == 4 && text.compare(0, 3, "KEY") == 0 && std::isalpha(static_cast<unsigned char>(text[3]))) return text.substr(3);
    if (text.size() == 6 && (text.compare(0, 5, "DIGIT") == 0 || text.compare(0, 5, "ALPHA") == 0) && std::isdigit(static_cast<unsigned char>(text[5]))) return text.substr(5);
    return {};
}

// The quoted text that begins at `at` (spaces skipped); "" when none does.
std::string quoted_at(const std::string& line, size_t at) {
    while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) ++at;
    if (at >= line.size() || (line[at] != '\'' && line[at] != '"' && line[at] != '`')) return {};
    const auto close = line.find(line[at], at + 1);
    return close == std::string::npos || close - at > 120 ? std::string() : line.substr(at + 1, close - at - 1);
}

struct KeysOfLine {
    std::vector<std::string> keys;       // as key_name says them
    std::vector<std::string> actions;    // the engine's own names: Input.is_action_pressed("jump")
};

KeysOfLine keys_of_line(const std::string& line) {
    KeysOfLine out;
    const auto low = lower(line);
    const auto add = [&](const std::string& said) {
        if (const auto key = key_name(said); !key.empty()) out.keys.push_back(key);
    };
    const auto all = [&](const char* wanted, const auto& each) {
        const std::string word = wanted;
        for (size_t at = low.find(word); at != std::string::npos; at = low.find(word, at + 1)) each(at + word.size());
    };
    if (low.find("createcursorkeys") != std::string::npos) out.keys.push_back("Arrows");
    // Phaser: keyboard.addKey('SPACE'), addKeys('W,A,S,D')
    for (const char* call : {"addkey(", "addkeys("}) {
        all(call, [&](size_t after) {
            std::istringstream names(quoted_at(line, after));
            for (std::string name; std::getline(names, name, ',');) add(name);
        });
    }
    // KeyCodes.SPACE, KeyCode.Space, and the bare names a key event gives: KeyW, ArrowLeft, Digit1, KEY_SPACE.
    for (size_t at = 0; at < line.size();) {
        if (!word_char(line[at])) { ++at; continue; }
        size_t stop = at;
        while (stop < line.size() && word_char(line[stop])) ++stop;
        const auto word = line.substr(at, stop - at);
        const bool code = word == "KeyCodes" || word == "KeyCode";
        if (code && stop < line.size() && line[stop] == '.') {
            size_t end = stop + 1;
            while (end < line.size() && word_char(line[end])) ++end;
            add(line.substr(stop + 1, end - stop - 1));
            stop = end;
        } else if ((word.size() == 4 && word.compare(0, 3, "Key") == 0 && std::isupper(static_cast<unsigned char>(word[3]))) || word.rfind("Arrow", 0) == 0 ||
                   (word.size() == 6 && word.compare(0, 5, "Digit") == 0) || (word.size() > 4 && word.compare(0, 4, "KEY_") == 0)) {
            add(word);
        }
        at = stop;
    }
    // What a key event is compared with: e.key === ' ', love.keyboard.isDown("space"). A lone letter only
    // where the line reads a key, since any other line is full of them.
    const bool reads_key = low.find(".key") != std::string::npos || low.find("isdown(") != std::string::npos || low.find("getkey") != std::string::npos;
    if (reads_key || low.find(".code") != std::string::npos || low.find("keyboard") != std::string::npos || low.find("keydown") != std::string::npos || low.find("keyup") != std::string::npos) {
        for (size_t at = 0; at < line.size(); ++at) {
            if (line[at] != '\'' && line[at] != '"') continue;
            const auto close = line.find(line[at], at + 1);
            if (close == std::string::npos) break;
            const auto said = line.substr(at + 1, close - at - 1);
            if (said.size() <= 16 && (said.size() > 1 || reads_key) && said.find(',') == std::string::npos) add(said);
            at = close;
        }
    }
    // Godot and Unity ask for an action by name; the key is in the engine's own settings.
    for (const char* call : {"is_action_pressed(", "is_action_just_pressed(", "is_action_just_released(", "get_action_strength(", "getbutton(", "getbuttondown("}) {
        all(call, [&](size_t after) {
            if (const auto name = quoted_at(line, after); !name.empty() && name.size() <= 40) out.actions.push_back(name);
        });
    }
    std::vector<std::string> distinct;
    for (const auto& key : out.keys) if (std::find(distinct.begin(), distinct.end(), key) == distinct.end()) distinct.push_back(key);
    out.keys = distinct;
    return out;
}

// The action a line names; "" when it names none.
std::string action_in(std::string low) {
    // (the keys' own names say no direction: ShiftLeft is not a move to the left)
    for (const char* name : {"shiftleft", "shiftright", "controlleft", "controlright"}) {
        for (auto at = low.find(name); at != std::string::npos; at = low.find(name)) low.erase(at, std::string(name).size());
    }
    for (const char* word : {"jump", "shoot", "dash", "interact", "pause", "left", "right", "move"}) if (low.find(word) != std::string::npos) return word;
    return {};
}

// Keys as a person reads them: the four arrows are "Arrows", W A S D are "WASD".
std::string keys_words(const std::vector<std::string>& keys) {
    std::vector<std::string> names;
    for (const auto& key : keys) {
        auto name = key_name(key);
        if (name.empty()) name = trim(key);
        if (!name.empty() && std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    }
    const auto has = [&](const char* name) { return std::find(names.begin(), names.end(), name) != names.end(); };
    const auto fold = [&](std::initializer_list<const char*> parts, const char* as) {
        bool placed = false;
        std::vector<std::string> kept;
        for (const auto& name : names) {
            const bool part = std::find_if(parts.begin(), parts.end(), [&](const char* one) { return name == one; }) != parts.end();
            if (!part) kept.push_back(name);
            else if (!placed && !has(as)) kept.push_back(as), placed = true;
        }
        names = kept;
    };
    if ((has("Left") && has("Right")) || has("Arrows")) fold({"Left", "Right", "Up", "Down"}, "Arrows");
    if (has("W") && has("A") && has("S") && has("D")) fold({"W", "A", "S", "D"}, "WASD");
    std::string out;
    for (const auto& name : names) out += (out.empty() ? "" : "/") + name;
    return out;
}

std::vector<std::string> strings_of(const json& item, const char* name) {
    std::vector<std::string> out;
    if (!item.contains(name)) return out;
    const auto& said = item[name];
    if (said.is_string()) out.push_back(said.get<std::string>());
    else if (said.is_array()) for (const auto& one : said) if (one.is_string() && out.size() < 12) out.push_back(one.get<std::string>());
    return out;
}

// ---- Notes -----------------------------------------------------------------------------------------

json note_json(const MomentNote& note) {
    return {{"when", note.when}, {"build", note.build}, {"seconds", note.seconds}, {"x", note.x}, {"y", note.y}, {"words", note.words}, {"photo", note.photo}};
}

// "at the top left of the screen"; "" when the place is not known.
std::string place_words(double x, double y) {
    const bool has_x = x >= 0 && x <= 1, has_y = y >= 0 && y <= 1;
    if (!has_x && !has_y) return {};
    const std::string across = !has_x || (x >= 1.0 / 3 && x <= 2.0 / 3) ? "" : x < 1.0 / 3 ? "left" : "right";
    const std::string down = !has_y || (y >= 1.0 / 3 && y <= 2.0 / 3) ? "" : y < 1.0 / 3 ? "top" : "bottom";
    if (across.empty() && down.empty()) return has_x && has_y ? "in the middle of the screen" : "";
    return "at the " + down + (down.empty() || across.empty() ? "" : " ") + across + " of the screen";
}

std::string bytes_words(std::int64_t bytes) {
    if (bytes < 1024) return std::to_string(bytes) + " B";
    if (bytes < 1024 * 1024) return std::to_string(static_cast<long long>(std::llround(bytes / 1024.0))) + " KB";
    return one_decimal(bytes / (1024.0 * 1024.0)) + " MB";
}

} // namespace

// ---- The build strip ---------------------------------------------------------------------------------

fs::path builds_folder(const fs::path& root) { return root / "notes" / "builds"; }
fs::path builds_file(const fs::path& root) { return builds_folder(root) / "builds.json"; }

std::vector<BuildEntry> read_builds(const fs::path& root) {
    std::vector<BuildEntry> out;
    const auto said = parse_file(builds_file(root));
    if (!said.is_array()) return out;
    for (const auto& item : said) {
        if (!item.is_object() || !item.contains("number") || !item["number"].is_number()) continue;
        BuildEntry entry;
        entry.number = static_cast<int>(item["number"].get<double>());
        if (entry.number <= 0) continue;
        entry.checkpoint = text_of(item, "checkpoint");
        entry.when = static_cast<std::int64_t>(number_of(item, "when", 0));
        entry.title = text_of(item, "title");
        entry.files = static_cast<int>(number_of(item, "files", 0));
        entry.photo = name_only(text_of(item, "photo"));
        entry.flat = number_of(item, "flat", -1);
        if (entry.flat > 1) entry.flat = 1;
        if (entry.flat < 0) entry.flat = -1;
        entry.note = text_of(item, "note");
        out.push_back(std::move(entry));
    }
    std::stable_sort(out.begin(), out.end(), [](const BuildEntry& a, const BuildEntry& b) { return a.number < b.number; });
    if (out.size() > kBuildsKept) out.erase(out.begin(), out.end() - static_cast<std::ptrdiff_t>(kBuildsKept));
    return out;
}

int record_build(const fs::path& root, BuildEntry entry) {
    auto entries = read_builds(root);
    if (!entry.checkpoint.empty()) {
        for (auto& kept : entries) {
            if (kept.checkpoint != entry.checkpoint) continue;
            if (!entry.title.empty()) kept.title = entry.title;
            if (entry.when > 0) kept.when = entry.when;
            kept.files = entry.files;
            if (!entry.photo.empty()) kept.photo = name_only(entry.photo);
            if (entry.flat >= 0) kept.flat = std::min(entry.flat, 1.0);
            if (!entry.note.empty()) kept.note = entry.note;
            return save_builds(root, entries).empty() ? kept.number : 0;
        }
    }
    // The next number: one past the highest there has been. The oldest are the ones dropped, so none comes back.
    entry.number = entries.empty() ? 1 : entries.back().number + 1;
    if (entry.when <= 0) entry.when = now_seconds();
    entry.photo = name_only(entry.photo);
    entry.flat = entry.flat < 0 ? -1 : std::min(entry.flat, 1.0);
    const int number = entry.number;
    entries.push_back(std::move(entry));
    std::vector<std::string> dropped;
    while (entries.size() > kBuildsKept) {
        if (!entries.front().photo.empty()) dropped.push_back(entries.front().photo);
        entries.erase(entries.begin());
    }
    if (!save_builds(root, entries).empty()) return 0;
    for (const auto& photo : dropped) {
        // (a photograph goes with its build, unless a build that stays shows the same one)
        const bool used = std::any_of(entries.begin(), entries.end(), [&](const BuildEntry& kept) { return kept.photo == photo; });
        std::error_code error;
        if (!used) fs::remove(builds_folder(root) / photo, error);
    }
    return number;
}

double flat_share(const std::uint8_t* rgba, int width, int height) {
    if (!rgba || width <= 0 || height <= 0) return -1;
    // About two hundred thousand samples are enough to say "this is one colour".
    const int step = std::max(1, static_cast<int>(std::sqrt(static_cast<double>(width) * height / 200000.0)));
    std::unordered_map<std::uint32_t, int> seen;
    int most = 0, total = 0;
    for (int y = 0; y < height; y += step) {
        for (int x = 0; x < width; x += step) {
            const auto* pixel = rgba + (static_cast<size_t>(y) * width + x) * 4;
            // (five bits a channel: the grain of a gradient or of a compressed frame is still one colour)
            const std::uint32_t colour = (static_cast<std::uint32_t>(pixel[0] >> 3) << 10) | (static_cast<std::uint32_t>(pixel[1] >> 3) << 5) | (pixel[2] >> 3);
            most = std::max(most, ++seen[colour]);
            ++total;
        }
    }
    return total ? static_cast<double>(most) / total : -1;
}

std::string set_build_photo(const fs::path& root, const std::string& checkpoint, const std::uint8_t* rgba, int width, int height) {
    if (!rgba || width <= 0 || height <= 0 || static_cast<std::int64_t>(width) * height > 64ll * 1024 * 1024) return "Not a picture";
    auto entries = read_builds(root);
    const auto entry = std::find_if(entries.begin(), entries.end(), [&](const BuildEntry& kept) { return !checkpoint.empty() && kept.checkpoint == checkpoint; });
    if (entry == entries.end()) return "No build of that checkpoint";
    char name[32];
    std::snprintf(name, sizeof name, "build-%04d.png", entry->number);
    try {
        write_file(builds_folder(root) / name, encode_png(rgba, width, height));
    } catch (const std::exception& error) {
        return error.what();
    }
    entry->photo = name;
    entry->flat = flat_share(rgba, width, height);
    return save_builds(root, entries);
}

std::string set_build_note(const fs::path& root, int number, const std::string& words) {
    auto entries = read_builds(root);
    for (auto& entry : entries) {
        if (entry.number != number) continue;
        entry.note = trim(words);
        return save_builds(root, entries);
    }
    return "No build " + std::to_string(number);
}

fs::path build_photo_path(const fs::path& root, const BuildEntry& entry) {
    const auto name = name_only(entry.photo);
    return name.empty() ? fs::path() : builds_folder(root) / name;
}

// ---- The controls --------------------------------------------------------------------------------------

GameControls read_controls(const fs::path& root) {
    GameControls out;
    for (const char* place : {"controls.json", "data/controls.json"}) {
        const auto said = parse_file(root / place);
        const json* list = said.is_array() ? &said : said.is_object() && said.contains("controls") && said["controls"].is_array() ? &said["controls"] : nullptr;
        if (!list) continue;
        out.found = true;
        for (const auto& item : *list) {
            if (!item.is_object() || out.controls.size() >= 60) continue;
            GameControl control;
            control.action = trim(text_of(item, "action"));
            control.keys = strings_of(item, "keys");
            control.pad = strings_of(item, "pad");
            if (control.action.empty() && control.keys.empty() && control.pad.empty()) continue;
            out.controls.push_back(std::move(control));
        }
        return out;
    }
    return out;
}

std::vector<GameControl> guess_controls(const fs::path& root) {
    // Each key once, in the order met, with the first action a line near it names.
    std::vector<std::pair<std::string, std::string>> keys;
    std::vector<std::string> asked;      // the engine's own action names
    const auto note = [&](const std::string& key, const std::string& action) {
        for (auto& kept : keys) {
            if (kept.first != key) continue;
            if (kept.second.empty()) kept.second = action;
            return;
        }
        if (keys.size() < 40) keys.push_back({key, action});
    };
    for (const auto& file : game_code_files(root)) {
        std::string text;
        try { text = read_file(file); } catch (const std::exception&) { continue; }
        std::vector<std::string> lines;
        std::istringstream in(text);
        for (std::string line; std::getline(in, line);) lines.push_back(line.size() > 2000 ? std::string() : line);
        for (size_t i = 0; i < lines.size(); ++i) {
            const auto found = keys_of_line(lines[i]);
            for (const auto& name : found.actions) if (asked.size() < 40 && std::find(asked.begin(), asked.end(), name) == asked.end()) asked.push_back(name);
            if (found.keys.empty()) continue;
            // The line itself, then the one before and the one after.
            auto action = action_in(lower(lines[i]));
            if (action.empty() && i > 0) action = action_in(lower(lines[i - 1]));
            if (action.empty() && i + 1 < lines.size()) action = action_in(lower(lines[i + 1]));
            for (const auto& key : found.keys) {
                const bool arrow = key == "Left" || key == "Right" || key == "Up" || key == "Down";
                // A line that reads several keys names one of them at most: the arrows move, whatever it says.
                if (key == "Arrows" || (arrow && (action.empty() || found.keys.size() > 1))) note(key, "move");
                else note(key, action == "left" || action == "right" ? "move" : action);
            }
        }
    }
    std::vector<GameControl> out;
    const auto line_of = [&](const std::string& action) -> GameControl& {
        for (auto& control : out) if (!action.empty() && control.action == action) return control;
        GameControl control;
        control.action = action, control.guessed = true;
        out.push_back(std::move(control));
        return out.back();
    };
    for (const auto& [key, action] : keys) line_of(action).keys.push_back(key);
    for (const auto& name : asked) {
        // "ui_left" is the left arrow in Godot; "move_left" is the game's own word and its key is not in the code.
        std::string action = lower(name);
        const bool engine = action.rfind("ui_", 0) == 0;
        if (engine) action.erase(0, 3);
        std::replace(action.begin(), action.end(), '_', ' ');
        const auto key = engine ? key_name(name) : std::string();
        const bool arrow = key == "Left" || key == "Right" || key == "Up" || key == "Down";
        auto& control = line_of(arrow ? "move" : action);
        if (!key.empty() && std::find(control.keys.begin(), control.keys.end(), key) == control.keys.end()) control.keys.push_back(key);
    }
    return out;
}

std::string controls_line(const std::vector<GameControl>& controls) {
    // One part for each action, in the order given; an action said twice is one part.
    std::vector<std::pair<std::string, GameControl>> parts;
    for (const auto& control : controls) {
        if (control.keys.empty() && control.pad.empty()) continue;
        const auto action = lower(trim(control.action));
        auto kept = std::find_if(parts.begin(), parts.end(), [&](const auto& part) { return !action.empty() && part.first == action; });
        if (kept == parts.end()) { parts.push_back({action, control}); continue; }
        kept->second.keys.insert(kept->second.keys.end(), control.keys.begin(), control.keys.end());
        kept->second.pad.insert(kept->second.pad.end(), control.pad.begin(), control.pad.end());
    }
    std::string out;
    int count = 0;
    for (const auto& [action, control] : parts) {
        if (count >= 6) break;
        std::string keys = keys_words(control.keys);
        if (keys.empty()) {
            for (const auto& button : control.pad) keys += (keys.empty() ? "pad " : "/") + trim(button);
        }
        if (keys.empty()) continue;
        out += (count++ ? " \xC2\xB7 " : "") + keys + (action.empty() ? "" : " " + action);
    }
    return out;
}

std::string lay_out_build(const fs::path& root, const CheckpointStore& store, const std::string& checkpoint, const fs::path& into) {
    const auto& all = store.checkpoints();   // newest first
    size_t at = all.size();
    for (size_t i = 0; i < all.size(); ++i) if (all[i].id == checkpoint) at = i;
    if (at == all.size()) return "Stellar no longer keeps what that build changed, so it cannot be laid out again";
    std::error_code error;
    if (into.empty() || fs::equivalent(into, root, error)) return "A build is laid out beside the game, never over it";
    fs::remove_all(into, error);
    fs::create_directories(into, error);
    if (error) return "The folder for the build could not be made: " + error.message();
    // The game as it is now.
    size_t files = 0;
    std::uintmax_t bytes = 0;
    const auto copy = [&](const auto& self, const fs::path& from, const fs::path& to, int depth) -> std::string {
        std::error_code ec;
        for (fs::directory_iterator it(from, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            const auto name = it->path().filename().string();
            if (depth == 0 && (name == ".git" || name == ".stellar")) continue;
            if (depth == 1 && name == "builds" && from.filename() == "notes") continue;
            std::error_code one;
            if (name == "node_modules" || name == ".venv" || name == "venv") {
                // (what the game was installed with is heavy and is not the game: the build borrows it)
                fs::create_directory_symlink(it->path(), to / name, one);
                continue;
            }
            if (it->is_symlink(one)) { fs::copy_symlink(it->path(), to / name, one); continue; }
            if (it->is_directory(one)) {
                if (depth > 24) continue;
                fs::create_directory(to / name, one);
                if (const auto problem = self(self, it->path(), to / name, depth + 1); !problem.empty()) return problem;
            } else if (it->is_regular_file(one)) {
                bytes += it->file_size(one);
                if (++files > 40000 || bytes > (std::uintmax_t{2} << 30)) return "The game is too large to lay out twice (more than 40,000 files or 2 GB)";
                fs::copy_file(it->path(), to / name, fs::copy_options::overwrite_existing, one);
                if (one) return name + " could not be copied: " + one.message();
            }
        }
        return {};
    };
    if (const auto problem = copy(copy, root, into, 0); !problem.empty()) { fs::remove_all(into, error); return problem; }
    // Then every later task undone, the newest first: what it added goes, what it changed or removed is as it was.
    for (size_t i = 0; i < at; ++i) for (const auto& change : all[i].changes) {
        const auto relative = fs::path(change.path).lexically_normal();
        if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") continue;
        const auto file = into / relative;
        try {
            if (change.kind == CheckpointChangeKind::Added) fs::remove(file, error);
            else write_file(file, store.texts(all[i].id, change.path).before);
        } catch (const std::exception& problem) {
            fs::remove_all(into, error);
            return change.path + " could not be put back as it was: " + problem.what();
        }
    }
    return {};
}

std::string command_at_port(const std::string& command, int port, bool& named) {
    named = false;
    std::string out = command;
    for (size_t i = 0; i < out.size();) {
        if (!std::isdigit(static_cast<unsigned char>(out[i]))) { ++i; continue; }
        size_t end = i;
        while (end < out.size() && std::isdigit(static_cast<unsigned char>(out[end]))) ++end;
        // (a number of its own: after a space, an equals sign or a colon, before the end or a space)
        const bool begins = i == 0 || out[i - 1] == ' ' || out[i - 1] == '=' || out[i - 1] == ':';
        const bool ends = end == out.size() || out[end] == ' ' || out[end] == '\n' || out[end] == '/' || out[end] == '"' || out[end] == '\'';
        if (begins && ends && end - i >= 4 && end - i <= 5) {
            const int value = std::atoi(out.substr(i, end - i).c_str());
            if (value >= 1024 && value <= 65535) {
                out.replace(i, end - i, std::to_string(port));
                named = true;
                break;
            }
        }
        i = end;
    }
    return "export PORT=" + std::to_string(port) + "\n" + out;
}

std::string controls_prompt() {
    return "Use the engine-engineer subagent. Write controls.json at the game's root, so the Stage can tell a person how to play: "
           "{\"controls\": [{\"action\": \"Jump\", \"keys\": [\"Space\", \"W\"], \"pad\": [\"A\"]}]}. "
           "One entry for each thing the player can do, in the order a new player needs them (moving first, pause last). "
           "Read the keys and the pad buttons out of the game's input code, not from memory: name a key as the keyboard does "
           "(Space, Enter, Esc, Shift, Left, Right, Up, Down, or the letter) and a pad button by its face (A, B, X, Y, Start, Left stick). "
           "Leave \"pad\" empty when the game reads no pad. Keep the file true whenever the input code changes. "
           "And let the Stage keep a person's own plays beside the playtester's: when a play ends (won, fell, or left), the game prints one line, "
           "console.log('stellar:run ' + JSON.stringify({seconds: 41, end: 'won', points: [[t, x, y], ...]})), "
           "with end as won, fell or quit and points as the player's place a few times a second (t in seconds, x and y in the level's pixels). "
           "If the game already prints it, leave it as it is.";
}

// ---- The person's own plays ----------------------------------------------------------------------------

fs::path own_runs_file(const fs::path& root) { return root / "notes" / "playtests" / "yours.jsonl"; }

std::string append_own_run(const fs::path& root, const OwnRun& run) {
    const auto file = own_runs_file(root);
    int kept = 0;
    {
        std::ifstream in(file);
        for (std::string line; std::getline(in, line);) kept += trim(line).empty() ? 0 : 1;
    }
    json points = json::array();
    // (a long play is thinned, not cut: the end of the path is where it ended)
    const size_t step = run.points.size() > kPointsKept ? (run.points.size() + kPointsKept - 1) / kPointsKept : 1;
    const auto rounded = [](float value) { return std::round(static_cast<double>(value) * 1000.0) / 1000.0; };
    for (size_t i = 0; i < run.points.size(); ++i) {
        if (i % step != 0 && i + 1 != run.points.size()) continue;
        const auto& point = run.points[i];
        if (!std::isfinite(point[0]) || !std::isfinite(point[1]) || !std::isfinite(point[2])) continue;
        points.push_back({rounded(point[0]), rounded(point[1]), rounded(point[2])});
    }
    const std::string end = run.end == "won" || run.end == "fell" ? run.end : "quit";
    json line = {{"run", kept + 1}, {"strategy", "you"}, {"by", "you"}, {"seconds", std::isfinite(run.seconds) ? std::round(run.seconds * 100.0) / 100.0 : 0.0},
                 {"end", end}, {"when", run.when > 0 ? run.when : now_seconds()}, {"points", points}};
    if (run.build > 0) line["build"] = run.build;
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    std::ofstream out(file, std::ios::binary | std::ios::app);
    if (!out) return "Cannot write " + file.string();
    out << line.dump() << '\n';
    out.close();
    return out ? std::string() : "Cannot write " + file.string();
}

std::vector<OwnRun> read_own_runs(const fs::path& root) {
    std::vector<OwnRun> out;
    std::ifstream in(own_runs_file(root));
    for (std::string line; std::getline(in, line);) {
        const auto item = json::parse(line, nullptr, false);
        if (!item.is_object() || !item.contains("points") || !item["points"].is_array()) continue;
        OwnRun run;
        run.run = static_cast<int>(number_of(item, "run", static_cast<double>(out.size()) + 1));
        run.seconds = number_of(item, "seconds", 0);
        run.end = text_of(item, "end");
        run.when = static_cast<std::int64_t>(number_of(item, "when", 0));
        run.build = static_cast<int>(number_of(item, "build", 0));
        for (const auto& point : item["points"]) {
            if (!point.is_array() || point.size() < 3 || !point[0].is_number() || !point[1].is_number() || !point[2].is_number()) continue;
            run.points.push_back({point[0].get<float>(), point[1].get<float>(), point[2].get<float>()});
        }
        out.push_back(std::move(run));
        // (the newest are kept: the oldest falls off as each new one is read)
        if (out.size() > kRunsRead) out.erase(out.begin());
    }
    return out;
}

fs::path moment_notes_file(const fs::path& root) { return root / "notes" / "playtests" / "moments.json"; }

std::vector<MomentNote> read_moment_notes(const fs::path& root) {
    std::vector<MomentNote> out;
    const auto said = parse_file(moment_notes_file(root));
    if (!said.is_array()) return out;
    for (const auto& item : said) {
        if (!item.is_object() || out.size() >= kNotesKept) continue;
        MomentNote note;
        note.when = static_cast<std::int64_t>(number_of(item, "when", 0));
        note.build = static_cast<int>(number_of(item, "build", 0));
        note.seconds = number_of(item, "seconds", 0);
        note.x = number_of(item, "x", -1);
        note.y = number_of(item, "y", -1);
        note.words = text_of(item, "words");
        note.photo = name_only(text_of(item, "photo"));
        out.push_back(std::move(note));
    }
    return out;
}

std::string add_moment_note(const fs::path& root, const MomentNote& note) {
    auto notes = read_moment_notes(root);
    MomentNote added = note;
    if (added.when <= 0) added.when = now_seconds();
    added.words = trim(added.words);
    added.photo = name_only(added.photo);
    notes.insert(notes.begin(), std::move(added));
    std::vector<std::string> dropped;
    while (notes.size() > kNotesKept) {
        if (!notes.back().photo.empty()) dropped.push_back(notes.back().photo);
        notes.pop_back();
    }
    json all = json::array();
    for (const auto& kept : notes) all.push_back(note_json(kept));
    if (const auto problem = save(moment_notes_file(root), all); !problem.empty()) return problem;
    for (const auto& photo : dropped) {
        const bool used = std::any_of(notes.begin(), notes.end(), [&](const MomentNote& kept) { return kept.photo == photo; });
        std::error_code error;
        if (!used) fs::remove(moment_notes_file(root).parent_path() / photo, error);
    }
    return {};
}

std::string moment_note_prompt(const MomentNote& note) {
    std::string out = note.build > 0 ? "While playing build " + std::to_string(note.build) : std::string("While playing the game");
    if (note.seconds > 0) out += ", " + short_number(note.seconds) + " s in";
    if (const auto place = place_words(note.x, note.y); !place.empty()) out += ", " + place;
    auto words = trim(note.words);
    if (words.empty()) words = "look at this moment";
    out += ": " + words;
    if (words.back() != '.' && words.back() != '!' && words.back() != '?') out += ".";
    if (const auto photo = name_only(note.photo); !photo.empty()) out += " The picture of that moment is notes/playtests/" + photo + ".";
    return out;
}

// ---- What the game says while it runs --------------------------------------------------------------------

void add_console_line(GameRuntime& runtime, const std::string& level, const std::string& message, const std::string& source, int line) {
    const auto said = trim(message);
    if (said.rfind("stellar:fps", 0) == 0) {
        std::istringstream in(said.substr(11));
        double average = 0, low = 0, frames = 0;
        if (in >> average >> low && average >= 0 && low >= 0) {
            runtime.fps_average = average, runtime.fps_low = low;
            if (in >> frames && frames >= 0) runtime.frames = static_cast<int>(frames);
        }
        return;
    }
    if (said.rfind("stellar:load", 0) == 0) {
        std::istringstream in(said.substr(12));
        double bytes = 0, ms = 0;
        if (in >> bytes >> ms && bytes >= 0 && ms >= 0) runtime.load_bytes = static_cast<std::int64_t>(bytes), runtime.load_ms = ms;
        return;
    }
    const auto kind = lower(trim(level));
    if (kind != "error" && kind != "severe" && said.rfind("Uncaught", 0) != 0) return;
    if (said.empty()) return;
    const auto text = said.size() > 2000 ? said.substr(0, 2000) : said;
    for (auto& error : runtime.errors) {
        if (error.message != text || error.source != source || error.line != line) continue;
        ++error.count;
        return;
    }
    if (runtime.errors.size() < kErrorsKept) runtime.errors.push_back({text, source, line, 1});
}

std::string runtime_line(const GameRuntime& runtime) {
    std::string out;
    const auto part = [&](const std::string& words) { out += (out.empty() ? "" : " \xC2\xB7 ") + words; };
    if (runtime.fps_average > 0) {
        const auto average = std::llround(runtime.fps_average), low = std::llround(runtime.fps_low);
        part(std::to_string(average) + " fps" + (runtime.fps_low > 0 ? " (low " + std::to_string(low) + ")" : ""));
    }
    if (runtime.load_bytes > 0) part(bytes_words(runtime.load_bytes));
    const auto errors = runtime.errors.size();
    part(errors == 0 ? "no errors" : errors == 1 ? "1 error" : std::to_string(errors) + " errors");
    return out;
}

std::string runtime_probe_js() {
    // The low figure is the slowest single frame of the two seconds, as frames a second. A page that is
    // not drawn gets no frames, so a timer ends the measure at four seconds with what there is.
    return R"js((function () {
  if (window.__stellarProbe) return;
  window.__stellarProbe = true;
  var first = 0, last = 0, frames = 0, worst = 0, finished = false;
  function done(now) {
    if (finished) return;
    finished = true;
    var span = now - first;
    var average = first && frames > 0 && span > 0 ? frames * 1000 / span : 0;
    var low = worst > 0 ? 1000 / worst : 0;
    console.log('stellar:fps ' + average.toFixed(1) + ' ' + low.toFixed(1) + ' ' + frames);
    var bytes = 0, ms = 0;
    try {
      var page = performance.getEntriesByType('navigation')[0];
      if (page) {
        bytes += page.transferSize || page.encodedBodySize || 0;
        ms = page.loadEventEnd || page.domContentLoadedEventEnd || 0;
      }
      performance.getEntriesByType('resource').forEach(function (entry) {
        bytes += entry.transferSize || entry.encodedBodySize || 0;
        if (!page && entry.responseEnd > ms) ms = entry.responseEnd;
      });
    } catch (error) {}
    console.log('stellar:load ' + Math.round(bytes) + ' ' + Math.round(ms));
    window.__stellarProbe = false;
  }
  function frame(now) {
    if (finished) return;
    if (!first) {
      first = last = now;
    } else {
      var took = now - last;
      last = now;
      frames++;
      if (took > worst) worst = took;
    }
    if (now - first >= 2000) done(now);
    else requestAnimationFrame(frame);
  }
  requestAnimationFrame(frame);
  setTimeout(function () { done(performance.now()); }, 4000);
})();
)js";
}

std::string crash_prompt(const GameRuntime& runtime) {
    if (runtime.errors.empty()) return {};
    const auto& first = runtime.errors.front();
    std::string out = "The game stopped on the Stage with an error: " + first.message;
    if (!first.source.empty()) out += " (" + first.source + (first.line > 0 ? ":" + std::to_string(first.line) : "") + ")";
    out += ".";
    if (first.count > 1) out += " It was said " + std::to_string(first.count) + " times.";
    if (runtime.errors.size() > 1) {
        const auto others = runtime.errors.size() - 1;
        out += others == 1 ? " One other error followed it, likely from the same cause." : " " + std::to_string(others) + " other errors followed it, likely from the same cause.";
    }
    out += " Find the cause in the code, fix it, run the game to see it gone, and say in one line what it was.";
    return out;
}

} // namespace stellar
