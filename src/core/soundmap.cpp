#include "soundmap.hpp"

#include "music.hpp"
#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>

namespace stellar {
namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

// How far after a moment the code may play its sound and still count as playing it.
constexpr int kNear = 12;
// An effect must sit this far above the bed to be heard over it.
constexpr double kMargin = 3.0;

std::string lower(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string trim(std::string text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.pop_back();
    const auto first = text.find_first_not_of(" \t\r\n");
    return first == std::string::npos ? std::string() : text.substr(first);
}

bool word_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

bool sound_name(const std::string& text) {
    static const std::set<std::string> kinds = {".wav", ".ogg", ".mp3", ".flac", ".m4a", ".opus"};
    const auto dot = text.rfind('.');
    return dot != std::string::npos && dot > 0 && kinds.count(lower(text.substr(dot))) > 0;
}

std::string one_decimal(double value) {
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(1);
    out << value;
    return out.str();
}

// The quoted text that begins at `at` (spaces skipped); "" when none does. `end` is set past its closing quote.
std::string quoted_at(const std::string& line, size_t at, size_t* end = nullptr) {
    while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) ++at;
    if (at >= line.size() || (line[at] != '\'' && line[at] != '"' && line[at] != '`')) return {};
    const auto close = line.find(line[at], at + 1);
    if (close == std::string::npos || close - at > 200) return {};
    if (end) *end = close + 1;
    return line.substr(at + 1, close - at - 1);
}

// "onPlayerHurt" and "_on_coin_collected" as their words, lowered.
std::vector<std::string> words_of(const std::string& name) {
    std::vector<std::string> out;
    std::string word;
    for (size_t i = 0; i < name.size(); ++i) {
        const char c = name[i];
        if (!std::isalnum(static_cast<unsigned char>(c))) {
            if (!word.empty()) out.push_back(word), word.clear();
            continue;
        }
        if (std::isupper(static_cast<unsigned char>(c)) && !word.empty() && i > 0 && std::islower(static_cast<unsigned char>(name[i - 1]))) out.push_back(word), word.clear();
        word += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (!word.empty()) out.push_back(word);
    return out;
}

// The moment a word names: "pickup" is collect, "damage" is hurt, "died" is lose. "" when it names none.
std::string moment_of_word(const std::string& word) {
    static const std::map<std::string, std::string> known = {
        {"jump", "jump"}, {"land", "land"}, {"collect", "collect"}, {"pickup", "collect"}, {"hurt", "hurt"}, {"damage", "hurt"},
        {"die", "lose"}, {"death", "lose"}, {"dead", "lose"}, {"lose", "lose"}, {"lost", "lose"}, {"gameover", "lose"},
        {"fall", "fall"}, {"fell", "fall"}, {"win", "win"}, {"won", "win"}, {"shoot", "shoot"}, {"shot", "shoot"}, {"hit", "hit"},
        {"select", "select"}, {"pause", "pause"}, {"start", "start"}, {"footstep", "footstep"}, {"door", "door"}, {"music", "music"}};
    if (const auto found = known.find(word); found != known.end()) return found->second;
    for (const char* ending : {"ing", "ed", "d", "s"}) {
        const std::string tail = ending;
        if (word.size() <= tail.size() + 2 || word.compare(word.size() - tail.size(), tail.size(), tail) != 0) continue;
        if (const auto found = known.find(word.substr(0, word.size() - tail.size())); found != known.end()) return found->second;
    }
    return {};
}

std::string moment_of_name(const std::string& name) {
    const auto words = words_of(name);
    for (size_t i = 0; i < words.size(); ++i) {
        // (two words that are one moment)
        if (i + 1 < words.size() && ((words[i] == "game" && words[i + 1] == "over") || (words[i] == "pick" && words[i + 1] == "up"))) return words[i] == "game" ? "lose" : "collect";
        if (const auto moment = moment_of_word(words[i]); !moment.empty()) return moment;
    }
    return {};
}

// A name the code gives a sound, as a plain word: "sfx/coin-pickup.wav" is "coin pickup".
std::string plain_word(const std::string& key) {
    std::string stem = key;
    if (const auto slash = stem.find_last_of("/\\"); slash != std::string::npos) stem.erase(0, slash + 1);
    if (sound_name(stem)) stem.erase(stem.rfind('.'));
    std::string out;
    for (const auto& word : words_of(stem)) out += (out.empty() ? "" : " ") + word;
    return out.empty() ? lower(stem) : out;
}

struct Played { int line = 0; std::string key; bool sure = false; };
struct Definition { int line = 0; std::string moment; bool function = false; };
struct Scanned {
    std::string place;
    std::vector<Played> played;          // every place a sound is played by name
    std::vector<int> heard;              // lines that play a sound with no name Stellar can read
    std::vector<Definition> moments;     // functions and events that look like moments
    std::vector<int> functions;          // every function's first line
};

bool starts_with(const std::string& text, const char* word) { return text.rfind(word, 0) == 0; }

// The name of the function a line begins, "" when it begins none.
std::string function_name(const std::string& line) {
    const auto text = trim(line);
    const auto name_at = [&](size_t at) {
        while (at < text.size() && text[at] == ' ') ++at;
        size_t stop = at;
        while (stop < text.size() && (word_char(text[stop]) || text[stop] == '.' || text[stop] == ':')) ++stop;
        auto name = text.substr(at, stop - at);
        // (Lua's Player:jump and Player.jump: the last part)
        if (const auto dot = name.find_last_of(".:"); dot != std::string::npos) name.erase(0, dot + 1);
        return name;
    };
    for (const char* word : {"function ", "func ", "def "}) {
        const auto at = text.find(word);
        if (at == std::string::npos || (at > 0 && word_char(text[at - 1]))) continue;
        if (const auto name = name_at(at + std::string(word).size()); !name.empty()) return name;
    }
    // C#: "void Jump()", "public void OnHurt(int amount)"
    for (const char* word : {"void ", "IEnumerator "}) {
        const auto at = text.find(word);
        if (at == std::string::npos || text.find(';') != std::string::npos || (at > 0 && word_char(text[at - 1]))) continue;
        const auto name = name_at(at + std::string(word).size());
        if (!name.empty() && text.find('(', at) != std::string::npos) return name;
    }
    // JavaScript: "jump() {", "async collect(player, coin) {", "const jump = () => {", "hurt: function () {"
    std::string rest = text;
    for (const char* word : {"export ", "static ", "async ", "const ", "let ", "var ", "this."}) if (starts_with(rest, word)) rest.erase(0, std::string(word).size());
    size_t stop = 0;
    while (stop < rest.size() && word_char(rest[stop])) ++stop;
    if (stop == 0 || std::isdigit(static_cast<unsigned char>(rest[0]))) return {};
    const auto name = rest.substr(0, stop);
    static const std::set<std::string> not_names = {"if", "for", "while", "switch", "catch", "return", "else", "function", "new", "super", "await", "do", "try", "typeof"};
    if (not_names.count(name)) return {};
    const auto after = trim(rest.substr(stop));
    if (!after.empty() && after[0] == '(') {
        // (the brace must follow the name's own brackets: "wait(function () {" begins no function called wait)
        int depth = 0;
        size_t close = 0;
        for (; close < after.size(); ++close) {
            if (after[close] == '(') ++depth;
            else if (after[close] == ')' && --depth == 0) break;
        }
        const auto body = close < after.size() ? trim(after.substr(close + 1)) : std::string();
        return !body.empty() && body[0] == '{' ? name : std::string();
    }
    if (!after.empty() && (after[0] == '=' || after[0] == ':') && (after.size() < 2 || after[1] != '=') &&
        (after.find("=>") != std::string::npos || after.find("function") != std::string::npos)) return name;
    return {};
}

void scan_line(const std::string& line, int number, bool csharp, Scanned& out, std::map<std::string, std::string>& loads) {
    const auto text = trim(line);
    if (text.empty() || starts_with(text, "//") || starts_with(text, "#") || starts_with(text, "*") || starts_with(text, "--")) return;
    const auto low = lower(line);
    const auto all = [&](const char* wanted, const auto& each) {
        const std::string word = wanted;
        for (size_t at = low.find(word); at != std::string::npos; at = low.find(word, at + 1)) each(at, at + word.size());
    };

    // What Phaser loads: load.audio('coin', 'assets/audio/sfx/coin.wav'), or a list of files, the first of which counts.
    all("load.audio(", [&](size_t, size_t after) {
        size_t next = 0;
        const auto key = quoted_at(line, after, &next);
        if (key.empty()) return;
        auto comma = line.find_first_not_of(" \t", next);
        if (comma == std::string::npos || line[comma] != ',') return;
        auto file = line.find_first_not_of(" \t[", comma + 1);
        if (file == std::string::npos) return;
        const auto path = quoted_at(line, file);
        if (!path.empty() && !loads.count(key)) loads[key] = path;
    });

    // The function or event this line begins.
    const auto name = function_name(line);
    const bool defines = !name.empty();
    if (defines) {
        out.functions.push_back(number);
        // (Unity calls Start on every object: it is not the game's start)
        const auto moment = csharp && name == "Start" ? std::string() : moment_of_name(name);
        if (!moment.empty()) out.moments.push_back({number, moment, true});
    }
    for (const char* event : {".on(", ".once(", "emit(", "emit_signal(", "addeventlistener(", "connect("}) {
        all(event, [&](size_t, size_t after) {
            const auto said = quoted_at(line, after);
            if (said.empty() || said.size() > 40) return;
            if (const auto moment = moment_of_name(said); !moment.empty()) out.moments.push_back({number, moment, false});
        });
    }
    if (starts_with(text, "signal ")) {
        if (const auto moment = moment_of_name(text.substr(7)); !moment.empty()) out.moments.push_back({number, moment, false});
    }

    // Every place a sound is played.
    const auto sounds_like = [&](size_t until) {
        const auto before = low.substr(0, until);
        for (const char* word : {"sound", "audio", "sfx", "music", "snd"}) if (before.find(word) != std::string::npos) return true;
        return false;
    };
    all(".play(", [&](size_t at, size_t after) {
        const auto key = quoted_at(line, after);
        const bool sure = sounds_like(at);
        if (!key.empty()) out.played.push_back({number, key, sure || sound_name(key)});
        else if (sure) out.heard.push_back(number);
    });
    all("sound.add(", [&](size_t, size_t after) {
        if (const auto key = quoted_at(line, after); !key.empty()) out.played.push_back({number, key, true});
    });
    if (!defines) {
        for (const char* call : {"playsound(", "play_sound(", "playsfx(", "play_sfx(", "playmusic(", "play_music("}) {
            all(call, [&](size_t, size_t after) {
                const auto key = quoted_at(line, after);
                if (!key.empty()) out.played.push_back({number, key, true});
                else out.heard.push_back(number);
            });
        }
    }
    all("new audio(", [&](size_t, size_t after) {
        const auto key = quoted_at(line, after);
        if (!key.empty()) out.played.push_back({number, key, true});
        else out.heard.push_back(number);
    });
    // Godot's load("res://audio/jump.ogg") and preload(…); not Phaser's load.audio, which is read above.
    all("load(", [&](size_t, size_t after) {
        if (const auto key = quoted_at(line, after); sound_name(key)) out.played.push_back({number, key, true});
    });
    all("new howl(", [&](size_t, size_t after) {
        for (size_t at = after; at < line.size(); ++at) {
            size_t next = 0;
            const auto key = quoted_at(line, at, &next);
            if (key.empty()) continue;
            if (sound_name(key)) { out.played.push_back({number, key, true}); return; }
            at = next - 1;
        }
        out.heard.push_back(number);
    });
    for (const char* word : {"audiostreamplayer", "playoneshot(", "love.audio.play("}) if (low.find(word) != std::string::npos) out.heard.push_back(number);
}

struct Found { std::string cue; bool exists = false; };

// The file a name stands for: what the code loads under it, the name itself when it is a file, or the
// cue under assets/audio whose name it is.
Found find_cue(const fs::path& root, const std::string& key, const std::map<std::string, std::string>& loads, const std::vector<fs::path>& cues) {
    Found out;
    std::error_code error;
    const auto place = [&](const fs::path& file) { return file.lexically_relative(root).generic_string(); };
    std::string path;
    if (const auto loaded = loads.find(key); loaded != loads.end()) path = loaded->second;
    else if (sound_name(key)) path = key;
    if (path.empty()) {
        for (const auto& cue : cues) {
            if (lower(cue.stem().string()) != lower(key)) continue;
            out.cue = place(cue), out.exists = true;
            break;
        }
        return out;
    }
    if (starts_with(path, "res://")) path.erase(0, 6);
    while (starts_with(path, "./")) path.erase(0, 2);
    while (!path.empty() && path[0] == '/') path.erase(0, 1);
    const auto asked = fs::path(path).lexically_normal();
    if (asked.empty() || asked.is_absolute() || *asked.begin() == "..") return out;
    for (const char* base : {"", "public", "src", "assets", "static"}) {
        const auto file = root / base / asked;
        if (!fs::is_regular_file(file, error)) continue;
        out.cue = place(file), out.exists = true;
        return out;
    }
    for (const auto& cue : cues) {
        if (lower(cue.filename().string()) != lower(asked.filename().string())) continue;
        out.cue = place(cue), out.exists = true;
        return out;
    }
    out.cue = asked.generic_string();
    return out;
}

bool file_there(const fs::path& root, const std::string& cue) {
    if (cue.empty()) return false;
    const auto asked = fs::path(cue).lexically_normal();
    if (asked.is_absolute() || *asked.begin() == "..") return false;
    std::error_code error;
    return fs::is_regular_file(root / asked, error);
}

// What the map file says: its moments, in its order.
std::vector<SoundMoment> read_map_file(const fs::path& root) {
    std::vector<SoundMoment> out;
    std::ifstream in(sound_map_file(root));
    if (!in) return out;
    const auto said = json::parse(in, nullptr, false);
    if (!said.is_object() || !said.contains("moments") || !said["moments"].is_array()) return out;
    for (const auto& item : said["moments"]) {
        if (!item.is_object() || !item.contains("moment") || !item["moment"].is_string() || out.size() >= 400) continue;
        SoundMoment moment;
        moment.moment = trim(item["moment"].get<std::string>());
        if (moment.moment.empty()) continue;
        if (item.contains("cue") && item["cue"].is_string()) moment.cue = fs::path(trim(item["cue"].get<std::string>())).generic_string();
        if (item.contains("key") && item["key"].is_string()) moment.key = item["key"].get<std::string>();
        if (item.contains("level") && item["level"].is_number()) moment.level_db = item["level"].get<double>(), moment.has_level = true;
        moment.exists = file_there(root, moment.cue);
        out.push_back(std::move(moment));
    }
    return out;
}

// What the code says: the moments it plays a sound at, then those it plays nothing at.
std::vector<SoundMoment> read_code(const fs::path& root) {
    std::vector<Scanned> files;
    std::map<std::string, std::string> loads;
    for (const auto& file : game_code_files(root)) {
        std::string text;
        try { text = read_file(file); } catch (const std::exception&) { continue; }
        Scanned scanned;
        scanned.place = file.lexically_relative(root).generic_string();
        const bool csharp = lower(file.extension().string()) == ".cs";
        std::istringstream lines(text);
        int number = 0;
        for (std::string line; std::getline(lines, line);) {
            ++number;
            if (line.size() > 2000) continue;   // (a packed file: nobody wrote this line)
            scan_line(line, number, csharp, scanned, loads);
        }
        if (!scanned.played.empty() || !scanned.heard.empty() || !scanned.moments.empty()) files.push_back(std::move(scanned));
    }

    const auto cues = cue_files(root);
    std::set<std::string> stems;
    for (const auto& cue : cues) stems.insert(lower(cue.stem().string()));

    std::vector<SoundMoment> out;
    std::set<std::string> have;        // moment and key, so one sound played in five places is one line
    std::set<std::string> voiced;      // moments that play something
    struct Quiet { std::string moment, where; };
    std::vector<Quiet> quiet;
    for (auto& file : files) {
        // A bare .play('walk') is as likely an animation: it counts when the name is a sound the game has.
        std::vector<Played> played;
        for (const auto& one : file.played) if (one.sure || loads.count(one.key) || stems.count(lower(one.key))) played.push_back(one);
        std::vector<int> heard = file.heard;
        for (const auto& one : played) heard.push_back(one.line);
        std::sort(heard.begin(), heard.end());
        // The last line that still belongs to what begins at `line`: twelve on, or where the next function begins.
        const auto reach = [&](int line) {
            int last = line + kNear;
            for (const int begins : file.functions) if (begins > line && begins - 1 < last) last = begins - 1;
            return last;
        };
        for (const auto& one : played) {
            const auto found = find_cue(root, one.key, loads, cues);
            // The moment: a bed is music; else the function it is played in; else what its name says.
            std::string moment;
            const auto kind = cue_kind(found.cue.empty() ? fs::path(one.key) : fs::path(found.cue));
            if (kind == CueKind::Loop) moment = "music";
            else if (kind == CueKind::Ambience) moment = "ambience";
            if (moment.empty()) {
                for (const auto& begins : file.moments) if (begins.line <= one.line && one.line <= reach(begins.line)) moment = begins.moment;
            }
            if (moment.empty()) moment = moment_of_name(plain_word(one.key));
            if (moment.empty()) moment = plain_word(one.key);
            voiced.insert(moment);
            if (!have.insert(moment + "\n" + one.key).second) continue;
            SoundMoment item;
            item.moment = moment, item.key = one.key, item.cue = found.cue, item.exists = found.exists;
            item.where = file.place + ":" + std::to_string(one.line);
            out.push_back(std::move(item));
        }
        for (const auto& begins : file.moments) {
            const int last = reach(begins.line);
            const auto next = std::lower_bound(heard.begin(), heard.end(), begins.line);
            if (next != heard.end() && *next <= last) voiced.insert(begins.moment);
            else quiet.push_back({begins.moment, file.place + ":" + std::to_string(begins.line)});
        }
    }
    for (const auto& one : quiet) {
        // (silent only when nowhere in the code is this moment given a sound)
        if (voiced.count(one.moment) || !have.insert(one.moment + "\n").second) continue;
        SoundMoment item;
        item.moment = one.moment, item.where = one.where;
        out.push_back(std::move(item));
    }
    return out;
}

std::string capital(std::string text) {
    if (!text.empty()) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    return text;
}

bool is_bed(const SoundMoment& moment) {
    const auto word = lower(moment.moment);
    if (word == "music" || word == "ambience" || word == "ambient" || word == "theme") return true;
    const auto kind = cue_kind(fs::path(moment.cue));
    return kind == CueKind::Loop || kind == CueKind::Ambience;
}

} // namespace

std::vector<fs::path> game_code_files(const fs::path& root) {
    static const std::set<std::string> kinds = {".js", ".ts", ".jsx", ".tsx", ".gd", ".cs", ".lua", ".py"};
    static const std::set<std::string> skipped = {"node_modules", "build", "dist", "out", "assets", "notes", "marketing", "vendor", "third_party", "addons", "bin", "obj", "Library", "Temp"};
    std::vector<fs::path> out;
    std::error_code error;
    // (looked at: ten times what is kept, so a folder of thousands of files does not hold the studio up)
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error), end; it != end && out.size() < 4000; it.increment(error)) {
        if (error) break;
        const auto name = it->path().filename().string();
        if (it->is_directory(error)) {
            if (skipped.count(name) || (!name.empty() && name[0] == '.')) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(error) || !kinds.count(lower(it->path().extension().string())) || it->file_size(error) > 512u * 1024u) continue;
        if (name.size() > 7 && name.compare(name.size() - 7, 7, ".min.js") == 0) continue;
        out.push_back(it->path());
    }
    std::sort(out.begin(), out.end());
    if (out.size() > 400) out.resize(400);
    return out;
}

fs::path sound_map_file(const fs::path& root) {
    std::error_code error;
    const auto kept = root / "data" / "sounds.json";
    if (fs::is_regular_file(kept, error)) return kept;
    const auto other = root / "assets" / "audio" / "map.json";
    return fs::is_regular_file(other, error) ? other : kept;
}

SoundMap read_sound_map(const fs::path& root) {
    SoundMap out;
    out.moments = read_map_file(root);
    const size_t written = out.moments.size();
    for (auto& found : read_code(root)) {
        // The map file's line for this moment, when it has one: the file says the cue, the code says where.
        SoundMoment* line = nullptr;
        for (size_t i = 0; i < written && !line; ++i) {
            auto& kept = out.moments[i];
            if (lower(kept.moment) == lower(found.moment) && (kept.key.empty() || found.key.empty() || kept.key == found.key)) line = &kept;
        }
        if (!line) { out.moments.push_back(std::move(found)); continue; }
        if (line->where.empty()) line->where = found.where;
        if (line->key.empty()) line->key = found.key;
        if (line->cue.empty()) line->cue = found.cue, line->exists = found.exists;
    }
    for (const auto& moment : out.moments) out.silent += moment.silent() ? 1 : 0;
    return out;
}

std::string write_sound_map(const fs::path& root, const SoundMap& map) {
    json moments = json::array();
    for (const auto& moment : map.moments) {
        if (trim(moment.moment).empty()) continue;
        json item = {{"moment", trim(moment.moment)}, {"cue", fs::path(moment.cue).generic_string()}};
        if (!moment.key.empty()) item["key"] = moment.key;
        if (moment.has_level) item["level"] = moment.level_db;
        moments.push_back(std::move(item));
    }
    try {
        write_file(root / "data" / "sounds.json", json{{"moments", moments}}.dump(2, ' ', false, json::error_handler_t::replace) + "\n");
    } catch (const std::exception& error) {
        return error.what();
    }
    return {};
}

std::vector<MixGroup> sound_mix(const SoundMap& map, const std::map<std::string, double>& levels, double lock_level_db) {
    std::vector<MixLine> beds, effects;
    std::set<std::string> seen;
    for (const auto& moment : map.moments) {
        if (moment.cue.empty() || !seen.insert(moment.cue).second) continue;
        MixLine line;
        line.moment = moment.moment, line.cue = moment.cue, line.bed = is_bed(moment);
        line.level_db = moment.has_level ? moment.level_db : 0;
        if (const auto measured = levels.find(moment.cue); measured != levels.end()) line.level_db += measured->second, line.measured = true;
        // Hotter than the lock: the lock's level is the loudest a cue should average.
        if (line.measured && lock_level_db < 0 && line.level_db > lock_level_db + 0.05) {
            line.hot = true;
            line.words = "The " + line.moment + " is hotter than the lock: " + one_decimal(line.level_db) + " dB against " + one_decimal(lock_level_db) + " dB";
        }
        (line.bed ? beds : effects).push_back(std::move(line));
    }
    std::vector<MixGroup> out;
    const auto count = [](MixGroup& group) {
        for (const auto& line : group.lines) group.flagged += line.buried || line.hot ? 1 : 0;
    };
    if (beds.empty()) {
        if (effects.empty()) return out;
        MixGroup group;
        group.title = "Effects", group.lines = effects;
        count(group);
        out.push_back(std::move(group));
        return out;
    }
    for (const auto& bed : beds) {
        MixGroup group;
        group.title = capital(bed.moment) + (effects.empty() ? "" : " against the effects");
        group.has_bed = true, group.bed_db = bed.level_db;
        group.lines.push_back(bed);
        for (auto line : effects) {
            const double above = line.level_db - bed.level_db;
            if (line.measured && bed.measured && above < kMargin) {
                line.buried = true;
                const auto how = above >= 0 ? one_decimal(above) + " dB above it" : one_decimal(-above) + " dB under it";
                const std::string buries = "The " + bed.moment + " buries the " + line.moment + ": " + how + ", " + one_decimal(kMargin) + " dB above wanted";
                line.words = line.words.empty() ? buries : buries + ". " + line.words;
            }
            group.lines.push_back(std::move(line));
        }
        count(group);
        out.push_back(std::move(group));
    }
    return out;
}

std::string silent_moments_prompt(const SoundMap& map) {
    std::string named;
    int count = 0;
    for (const auto& moment : map.moments) {
        if (!moment.silent() || count >= 30) continue;
        named += (count++ ? ", " : "") + moment.moment + (moment.where.empty() ? "" : " (" + moment.where + ")");
    }
    if (count == 0) return {};
    return std::string("sfx ") + (count == 1 ? "this moment of the game that plays nothing: " : "these moments of the game that play nothing: ") + named +
           ". One effect for each, named after its moment, played at the place named, and written with its cue into data/sounds.json";
}

} // namespace stellar
