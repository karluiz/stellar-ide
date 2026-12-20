#include "sprite.hpp"

#include "sprite_skill.hpp"
#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>

namespace stellar {
namespace fs = std::filesystem;
using json = nlohmann::ordered_json;

namespace {

constexpr int kMaxSide = 256;      // of a frame
constexpr int kMaxFrames = 256;    // of a sprite
constexpr const char* kLetters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

std::string lower(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string trim(std::string text) {
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.pop_back();
    const auto first = text.find_first_not_of(" \t");
    return first == std::string::npos ? std::string() : text.substr(first);
}

std::vector<std::string> words_of(const std::string& line) {
    std::vector<std::string> out;
    std::istringstream in(line);
    for (std::string word; in >> word;) out.push_back(word);
    return out;
}

bool pixel_letter(char c) { return c == '.' || std::isalnum(static_cast<unsigned char>(c)); }

bool whole(const std::string& text, int& value) {
    if (text.empty() || text.size() > 6 || text.find_first_not_of("0123456789") != std::string::npos) return false;
    value = std::stoi(text);
    return true;
}

bool number(const std::string& text, double& value) {
    if (text.empty() || text.find_first_not_of("0123456789.") != std::string::npos) return false;
    try { value = std::stod(text); } catch (const std::exception&) { return false; }
    return true;
}

bool parse_hex(std::string hex, std::uint8_t& r, std::uint8_t& g, std::uint8_t& b) {
    if (!hex.empty() && hex[0] == '#') hex.erase(0, 1);
    if (hex.size() != 6 || hex.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
    const auto value = std::stoul(hex, nullptr, 16);
    r = static_cast<std::uint8_t>(value >> 16), g = static_cast<std::uint8_t>(value >> 8), b = static_cast<std::uint8_t>(value);
    return true;
}

std::string hex_of(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    static const char* digits = "0123456789ABCDEF";
    std::string out = "#";
    for (const auto v : {r, g, b}) out += digits[v >> 4], out += digits[v & 15];
    return out;
}

int distance2(int r, int g, int b, const StyleColour& colour) {
    const int dr = r - colour.r, dg = g - colour.g, db = b - colour.b;
    return dr * dr + dg * dg + db * db;
}

// (as check_style: a colour this near one of the lock's is the lock's)
const StyleColour* on_lock(const StyleLock& lock, int r, int g, int b) {
    for (const auto& colour : lock.palette) if (distance2(r, g, b, colour) <= 12 * 12) return &colour;
    return nullptr;
}

double luminance(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    const auto channel = [](double v) { v /= 255.0; return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * channel(r) + 0.7152 * channel(g) + 0.0722 * channel(b);
}

double contrast(double a, double b) { return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05); }

bool opaque(const Sprite& sprite, const SpriteFrame& frame, int x, int y) {
    if (x < 0 || y < 0 || x >= sprite.width || y >= static_cast<int>(frame.rows.size())) return false;
    const auto& row = frame.rows[static_cast<size_t>(y)];
    return x < static_cast<int>(row.size()) && row[static_cast<size_t>(x)] != '.';
}

// The last row a frame draws on; -1 when it draws nothing.
int feet_of(const Sprite& sprite, const SpriteFrame& frame) {
    for (int y = static_cast<int>(frame.rows.size()) - 1; y >= 0; --y)
        for (int x = 0; x < sprite.width; ++x) if (opaque(sprite, frame, x, y)) return y;
    return -1;
}

bool airborne(const std::string& state) {
    const auto name = lower(state);
    for (const char* word : {"jump", "fall", "fly", "air", "swim", "float", "hover", "climb"}) if (name.find(word) != std::string::npos) return true;
    return false;
}

std::string capital(std::string text) {
    if (!text.empty()) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    return text;
}

std::string count_of(size_t count, const char* one, const char* many) { return std::to_string(count) + " " + (count == 1 ? one : many); }

char free_letter(const std::string& name, const std::string& used) {
    for (const char c : name) {
        if (!std::isalpha(static_cast<unsigned char>(c))) continue;
        for (const char candidate : {static_cast<char>(std::tolower(static_cast<unsigned char>(c))), static_cast<char>(std::toupper(static_cast<unsigned char>(c)))})
            if (used.find(candidate) == std::string::npos) return candidate;
        break;   // (only its first letter says it: after that, the next free one)
    }
    for (const char* c = kLetters; *c; ++c) if (used.find(*c) == std::string::npos) return *c;
    return 0;
}

std::string play_word(SpritePlay play) { return play == SpritePlay::Once ? "once" : play == SpritePlay::Holds ? "holds" : "loops"; }

std::string short_number(double value) {
    std::ostringstream out;
    out << value;
    return out.str();
}

std::uint32_t crc32(const std::string& bytes, size_t from) {
    static std::uint32_t table[256];
    static bool made = false;
    if (!made) {
        for (std::uint32_t n = 0; n < 256; ++n) {
            auto c = n;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[n] = c;
        }
        made = true;
    }
    std::uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = from; i < bytes.size(); ++i) crc = table[(crc ^ static_cast<std::uint8_t>(bytes[i])) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

void put32(std::string& out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) out += static_cast<char>((value >> shift) & 0xFF);
}

void chunk(std::string& out, const char* type, const std::string& data) {
    put32(out, static_cast<std::uint32_t>(data.size()));
    const auto from = out.size();
    out += type;
    out += data;
    put32(out, crc32(out, from));
}

} // namespace

int Sprite::frame_count() const {
    int count = 0;
    for (const auto& one : states) count += static_cast<int>(one.frames.size());
    return count;
}

const SpriteColour* Sprite::colour(char letter) const {
    for (const auto& one : colours) if (one.letter == letter) return &one;
    return nullptr;
}

const SpriteState* Sprite::state(const std::string& wanted) const {
    for (const auto& one : states) if (one.name == wanted) return &one;
    return nullptr;
}

fs::path sprites_folder(const fs::path& root) {
    std::error_code error;
    if (!fs::is_directory(root / "assets", error) && fs::is_directory(root / "public" / "assets", error)) return root / "public" / "assets" / "sprites";
    return root / "assets" / "sprites";
}

std::vector<fs::path> sprite_files(const fs::path& root) {
    std::vector<fs::path> out;
    std::error_code error;
    for (const auto& folder : {root / "assets" / "sprites", root / "public" / "assets" / "sprites"}) {
        if (!fs::is_directory(folder, error)) continue;
        for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, error), end; it != end && out.size() < 200; it.increment(error)) {
            if (error) break;
            if (it->is_regular_file(error) && lower(it->path().extension().string()) == ".sprite") out.push_back(it->path());
        }
    }
    std::sort(out.begin(), out.end(), [](const fs::path& a, const fs::path& b) { return a.stem() < b.stem(); });
    return out;
}

Sprite parse_sprite(const std::string& text, const std::string& name) {
    Sprite sprite;
    sprite.name = name;
    std::istringstream in(text);
    SpriteFrame* frame = nullptr;
    int number_of_line = 0, frames = 0;
    bool titled = false;
    const auto problem = [&](const std::string& words) { if (sprite.problems.size() < 12) sprite.problems.push_back("line " + std::to_string(number_of_line) + ": " + words); };
    const auto close = [&] {
        if (frame && static_cast<int>(frame->rows.size()) < sprite.height) {
            problem("the frame before has " + count_of(frame->rows.size(), "row", "rows") + ", the size says " + std::to_string(sprite.height));
            frame->rows.resize(static_cast<size_t>(sprite.height), std::string(static_cast<size_t>(sprite.width), '.'));
        }
        frame = nullptr;
    };
    for (std::string raw; std::getline(in, raw);) {
        ++number_of_line;
        const auto line = trim(raw);
        if (line.empty()) continue;
        if (line[0] == '#') {
            if (!titled) sprite.title = trim(line.substr(1)), titled = true;
            continue;
        }
        // A row: as many letters as the size says, while the frame still wants rows.
        if (frame && static_cast<int>(frame->rows.size()) < sprite.height && line.find_first_of(" \t") == std::string::npos &&
            std::all_of(line.begin(), line.end(), pixel_letter)) {
            auto row = line;
            if (static_cast<int>(row.size()) != sprite.width) {
                problem("a row of " + std::to_string(row.size()) + ", the size says " + std::to_string(sprite.width));
                row.resize(static_cast<size_t>(sprite.width), '.');
            }
            for (auto& c : row) if (c != '.' && !sprite.colour(c)) {
                problem(std::string("the letter ") + c + " has no colour");
                c = '.';
            }
            frame->rows.push_back(row);
            continue;
        }
        const auto words = words_of(line);
        const auto key = lower(words[0]);
        if (key == "size") {
            int w = 0, h = 0;
            if (words.size() != 3 || !whole(words[1], w) || !whole(words[2], h) || w < 1 || h < 1 || w > kMaxSide || h > kMaxSide) problem("size takes a width and a height, up to " + std::to_string(kMaxSide));
            else if (frames) problem("the size is said once, before the frames");
            else sprite.width = w, sprite.height = h;
        } else if (key == "colour" || key == "color") {
            if (words.size() < 3 || words[1].size() != 1 || !std::isalnum(static_cast<unsigned char>(words[1][0]))) { problem("colour takes a letter and a colour: colour k night"); continue; }
            if (sprite.colour(words[1][0])) { problem(std::string("the letter ") + words[1][0] + " is said twice"); continue; }
            SpriteColour colour;
            colour.letter = words[1][0];
            size_t from = 2;
            if (words[2][0] == '#') {
                if (!parse_hex(words[2], colour.r, colour.g, colour.b)) { problem(words[2] + " is not a colour: #RRGGBB"); continue; }
                colour.hex = hex_of(colour.r, colour.g, colour.b);
                colour.known = true;
                from = 3;
            }
            for (size_t i = from; i < words.size(); ++i) colour.name += (colour.name.empty() ? "" : " ") + words[i];
            sprite.colours.push_back(colour);
        } else if (key == "kind") {
            if (words.size() < 2 || lower(words[1]) != "tile") { problem("kind takes tile: kind tile, or kind tile joins left right"); continue; }
            sprite.tile = true;
            sprite.joins.clear();
            for (size_t i = 2; i < words.size(); ++i) {
                const auto word = lower(words[i]);
                if (word == "joins") continue;
                const char side = word == "left" ? 'l' : word == "right" ? 'r' : word == "top" ? 't' : word == "bottom" ? 'b' : 0;
                if (!side) problem(words[i] + " is not a side: left, right, top or bottom");
                else if (sprite.joins.find(side) == std::string::npos) sprite.joins += side;
            }
            if (sprite.joins.empty()) sprite.joins = "lrtb";
        } else if (key == "hitbox") {
            int values[4] = {};
            bool good = words.size() == 5;
            for (int i = 0; good && i < 4; ++i) good = whole(words[static_cast<size_t>(i) + 1], values[i]);
            if (!good) problem("hitbox takes x y width height");
            else sprite.has_hitbox = true, sprite.hit_x = values[0], sprite.hit_y = values[1], sprite.hit_w = values[2], sprite.hit_h = values[3];
        } else if (key == "state") {
            close();
            if (words.size() < 2) { problem("state takes a name"); continue; }
            if (sprite.state(words[1])) problem("the state " + words[1] + " is said twice");
            SpriteState state;
            state.name = words[1];
            for (size_t i = 2; i < words.size(); ++i) {
                const auto word = lower(words[i]);
                if (word == "loops") state.play = SpritePlay::Loops;
                else if (word == "once") state.play = SpritePlay::Once;
                else if (word == "holds") state.play = SpritePlay::Holds;
                else if ((word == "fps" || word == "ms") && i + 1 < words.size() && number(words[i + 1], word == "fps" ? state.fps : state.ms)) ++i;
                else if (word == "from" && i + 1 < words.size()) state.from = words[++i];
                else problem("state " + state.name + ": " + words[i] + " is not loops, once, holds, fps N, ms N or from NAME");
            }
            sprite.states.push_back(state);
        } else if (key == "frame") {
            close();
            if (sprite.width < 1) { problem("the size comes before the frames"); continue; }
            if (frames >= kMaxFrames) { problem("more than " + std::to_string(kMaxFrames) + " frames"); continue; }
            if (sprite.states.empty()) sprite.states.push_back({"idle", SpritePlay::Loops, 0, 0, {}, {}});
            SpriteFrame one;
            one.moment = trim(line.substr(5));
            sprite.states.back().frames.push_back(one);
            frame = &sprite.states.back().frames.back();
            ++frames;
        } else if (frame && std::all_of(line.begin(), line.end(), pixel_letter)) {
            problem("a row more than the size says");
        } else {
            problem("not understood: " + (line.size() > 40 ? line.substr(0, 40) + "…" : line));
        }
    }
    ++number_of_line;
    close();
    if (sprite.width < 1) sprite.problems.insert(sprite.problems.begin(), "no size: the file begins with size W H");
    if (sprite.title.empty()) {
        sprite.title = name;
        std::replace(sprite.title.begin(), sprite.title.end(), '-', ' ');
        sprite.title = capital(sprite.title);
    }
    return sprite;
}

Sprite read_sprite(const fs::path& file) {
    std::string text;
    try { text = read_file(file); } catch (const std::exception&) {}
    auto sprite = parse_sprite(text, file.stem().string());
    sprite.file = file;
    return sprite;
}

std::string sprite_text(const Sprite& sprite) {
    std::string out = "# " + sprite.title + "\n";
    out += "size " + std::to_string(sprite.width) + " " + std::to_string(sprite.height) + "\n";
    for (const auto& colour : sprite.colours) {
        out += std::string("colour ") + colour.letter;
        if (!colour.hex.empty()) out += " " + colour.hex;
        if (!colour.name.empty()) out += " " + colour.name;
        out += "\n";
    }
    if (sprite.tile) {
        out += "kind tile";
        if (sprite.joins != "lrtb" && !sprite.joins.empty()) {
            out += " joins";
            for (const char side : sprite.joins) out += side == 'l' ? " left" : side == 'r' ? " right" : side == 't' ? " top" : " bottom";
        }
        out += "\n";
    }
    if (sprite.has_hitbox) out += "hitbox " + std::to_string(sprite.hit_x) + " " + std::to_string(sprite.hit_y) + " " + std::to_string(sprite.hit_w) + " " + std::to_string(sprite.hit_h) + "\n";
    for (const auto& state : sprite.states) {
        out += "\nstate " + state.name + " " + play_word(state.play);
        if (!state.from.empty()) out += " from " + state.from;
        else if (state.ms > 0) out += " ms " + short_number(state.ms);
        else if (state.fps > 0) out += " fps " + short_number(state.fps);
        out += "\n";
        for (const auto& frame : state.frames) {
            out += "frame" + (frame.moment.empty() ? std::string() : " " + frame.moment) + "\n";
            for (const auto& row : frame.rows) out += row + "\n";
        }
    }
    return out;
}

void resolve_sprite(Sprite& sprite, const StyleLock& lock) {
    for (auto& colour : sprite.colours) {
        colour.locked = false;
        if (!colour.hex.empty()) {
            colour.known = parse_hex(colour.hex, colour.r, colour.g, colour.b);
            colour.locked = colour.known && on_lock(lock, colour.r, colour.g, colour.b);
            continue;
        }
        colour.known = false;
        for (const auto& one : lock.palette) {
            if (lower(one.name) != lower(colour.name)) continue;
            colour.r = one.r, colour.g = one.g, colour.b = one.b;
            colour.known = colour.locked = true;
            break;
        }
    }
}

std::string new_sprite_text(const std::string& title, int width, int height, const StyleLock& lock) {
    Sprite sprite;
    sprite.title = title.empty() ? "New sprite" : title;
    sprite.width = std::clamp(width, 1, kMaxSide);
    sprite.height = std::clamp(height, 1, kMaxSide);
    std::string used;
    if (lock.known) {
        for (const auto& one : lock.palette) {
            SpriteColour colour;
            colour.letter = free_letter(one.name, used);
            if (!colour.letter) break;
            used += colour.letter;
            if (!one.name.empty() && one.name[0] == '#') colour.hex = hex_of(one.r, one.g, one.b);
            else colour.name = one.name;
            sprite.colours.push_back(colour);
        }
    } else {
        // (no lock yet: four colours to begin a placeholder with)
        static const char* const starters[4][3] = {{"k", "#1B1B1F", "ink"}, {"m", "#8A8F98", "mid"}, {"w", "#F2F2EE", "light"}, {"a", "#E8C36A", "accent"}};
        for (const auto& one : starters) {
            SpriteColour colour;
            colour.letter = one[0][0], colour.hex = one[1], colour.name = one[2];
            sprite.colours.push_back(colour);
        }
    }
    SpriteState idle;
    idle.name = "idle";
    idle.fps = 2;
    idle.frames.push_back({"", std::vector<std::string>(static_cast<size_t>(sprite.height), std::string(static_cast<size_t>(sprite.width), '.'))});
    sprite.states.push_back(idle);
    return sprite_text(sprite);
}

std::string sprite_file_name(const fs::path& root, const std::string& title) {
    std::string slug;
    for (const char c : title) {
        if (std::isalnum(static_cast<unsigned char>(c))) slug += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        else if (!slug.empty() && slug.back() != '-') slug += '-';
    }
    while (!slug.empty() && slug.back() == '-') slug.pop_back();
    if (slug.empty()) slug = "sprite";
    if (slug.size() > 40) slug.resize(40);
    const auto folder = sprites_folder(root);
    std::error_code error;
    auto name = slug;
    for (int n = 2; fs::exists(folder / (name + ".sprite"), error) && n < 1000; ++n) name = slug + "-" + std::to_string(n);
    return name;
}

std::vector<std::uint8_t> render_sprite_frame(const Sprite& sprite, const SpriteFrame& frame) {
    std::vector<std::uint8_t> out(static_cast<size_t>(std::max(0, sprite.width)) * static_cast<size_t>(std::max(0, sprite.height)) * 4, 0);
    for (int y = 0; y < sprite.height && y < static_cast<int>(frame.rows.size()); ++y) {
        const auto& row = frame.rows[static_cast<size_t>(y)];
        for (int x = 0; x < sprite.width && x < static_cast<int>(row.size()); ++x) {
            const auto* colour = row[static_cast<size_t>(x)] == '.' ? nullptr : sprite.colour(row[static_cast<size_t>(x)]);
            if (!colour || !colour->known) continue;
            auto* pixel = out.data() + (static_cast<size_t>(y) * static_cast<size_t>(sprite.width) + static_cast<size_t>(x)) * 4;
            pixel[0] = colour->r, pixel[1] = colour->g, pixel[2] = colour->b, pixel[3] = 255;
        }
    }
    return out;
}

double sprite_frame_ms(const SpriteState& state, const std::vector<TuningValue>& tuning) {
    const double frames = static_cast<double>(std::max<size_t>(1, state.frames.size()));
    if (!state.from.empty()) {
        for (const auto& value : tuning) if (value.name == state.from && value.value > 0) return value.value / frames;
        return 0;
    }
    if (state.ms > 0) return state.ms / frames;
    if (state.fps > 0) return 1000.0 / state.fps;
    return 0;
}

// ---- Checks ---------------------------------------------------------------------------------------

std::vector<StyleColour> sprite_grounds(const fs::path& root, const StyleLock& lock) {
    std::vector<StyleColour> out;
    std::ifstream in(style_lock_file(root));
    const auto data = nlohmann::json::parse(in, nullptr, false);
    if (!data.is_object() || !data.contains("grounds") || !data["grounds"].is_array()) return out;
    for (const auto& item : data["grounds"]) {
        if (!item.is_string() || out.size() >= 6) continue;
        const auto wanted = item.get<std::string>();
        StyleColour ground;
        if (!wanted.empty() && wanted[0] == '#' && parse_hex(wanted, ground.r, ground.g, ground.b)) {
            ground.name = wanted;
            out.push_back(ground);
            continue;
        }
        for (const auto& one : lock.palette) if (lower(one.name) == lower(wanted)) { out.push_back(one); break; }
    }
    return out;
}

std::map<std::string, std::set<std::string>> sprite_states_asked(const fs::path& root, const std::vector<std::string>& sprites) {
    std::map<std::string, std::set<std::string>> out;
    if (sprites.empty()) return out;
    static const std::set<std::string> kinds = {".js", ".ts", ".jsx", ".tsx", ".mjs", ".gd", ".cs", ".lua", ".py"};
    static const std::set<std::string> skipped = {"node_modules", ".git", ".stellar", "build", "dist", "assets", "notes", "marketing", "vendor", "third_party"};
    std::error_code error;
    int files = 0;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error), end; it != end && files < 400; it.increment(error)) {
        if (error) break;
        const auto name = it->path().filename().string();
        if (it->is_directory(error)) {
            if (skipped.count(name) || (!name.empty() && name[0] == '.')) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(error) || !kinds.count(lower(it->path().extension().string()))) continue;
        if (it->file_size(error) > 512 * 1024) continue;
        ++files;
        std::string text;
        try { text = read_file(it->path()); } catch (const std::exception&) { continue; }
        for (const auto& sprite : sprites) {
            const auto key = sprite + "-";
            for (size_t at = text.find(key); at != std::string::npos; at = text.find(key, at + 1)) {
                if (at == 0) continue;
                const char quote = text[at - 1];
                if (quote != '\'' && quote != '"' && quote != '`') continue;
                size_t stop = at + key.size();
                while (stop < text.size() && (std::isalnum(static_cast<unsigned char>(text[stop])) || text[stop] == '_')) ++stop;
                if (stop == at + key.size() || stop >= text.size() || text[stop] != quote) continue;
                out[sprite].insert(text.substr(at + key.size(), stop - at - key.size()));
            }
        }
    }
    return out;
}

// ---- Drawing ---------------------------------------------------------------------------------------

namespace {
char* pixel_at(SpriteFrame& frame, int width, int height, int x, int y) {
    if (x < 0 || y < 0 || x >= width || y >= height || y >= static_cast<int>(frame.rows.size()) || x >= static_cast<int>(frame.rows[static_cast<size_t>(y)].size())) return nullptr;
    return &frame.rows[static_cast<size_t>(y)][static_cast<size_t>(x)];
}
} // namespace

void sprite_fill(SpriteFrame& frame, int width, int height, int x, int y, char letter) {
    const auto* first = pixel_at(frame, width, height, x, y);
    if (!first || *first == letter) return;
    const char from = *first;
    std::vector<std::pair<int, int>> open{{x, y}};
    while (!open.empty()) {
        const auto [px, py] = open.back();
        open.pop_back();
        auto* pixel = pixel_at(frame, width, height, px, py);
        if (!pixel || *pixel != from) continue;
        *pixel = letter;
        open.push_back({px + 1, py}), open.push_back({px - 1, py}), open.push_back({px, py + 1}), open.push_back({px, py - 1});
    }
}

void sprite_line(SpriteFrame& frame, int width, int height, int x0, int y0, int x1, int y1, char letter) {
    const int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int error = dx + dy;
    for (int guard = 0; guard < 4096; ++guard) {
        if (auto* pixel = pixel_at(frame, width, height, x0, y0)) *pixel = letter;
        if (x0 == x1 && y0 == y1) break;
        const int twice = 2 * error;
        if (twice >= dy) error += dy, x0 += sx;
        if (twice <= dx) error += dx, y0 += sy;
    }
}

void sprite_rect(SpriteFrame& frame, int width, int height, int x0, int y0, int x1, int y1, char letter) {
    sprite_line(frame, width, height, x0, y0, x1, y0, letter);
    sprite_line(frame, width, height, x0, y1, x1, y1, letter);
    sprite_line(frame, width, height, x0, y0, x0, y1, letter);
    sprite_line(frame, width, height, x1, y0, x1, y1, letter);
}

void sprite_flip(SpriteFrame& frame, int width) {
    for (auto& row : frame.rows) {
        row.resize(static_cast<size_t>(std::max(0, width)), '.');
        std::reverse(row.begin(), row.end());
    }
}

void sprite_shift(SpriteFrame& frame, int width, int height, int dx, int dy) {
    if (width < 1 || height < 1) return;
    std::vector<std::string> rows(static_cast<size_t>(height), std::string(static_cast<size_t>(width), '.'));
    for (int y = 0; y < height && y < static_cast<int>(frame.rows.size()); ++y)
        for (int x = 0; x < width && x < static_cast<int>(frame.rows[static_cast<size_t>(y)].size()); ++x)
            rows[static_cast<size_t>(((y + dy) % height + height) % height)][static_cast<size_t>(((x + dx) % width + width) % width)] = frame.rows[static_cast<size_t>(y)][static_cast<size_t>(x)];
    frame.rows = std::move(rows);
}

std::vector<SpriteCheck> check_sprite(const Sprite& sprite, const StyleLock& lock, const std::vector<StyleColour>& grounds, const std::set<std::string>& asked) {
    std::vector<SpriteCheck> out;
    // A tile joins itself on the sides it claims: where its edge has a pixel, the edge it meets has one too.
    if (sprite.tile) {
        std::string broken;
        int state_at = -1, frame_at = -1;
        for (size_t s = 0; s < sprite.states.size() && broken.empty(); ++s) for (size_t f = 0; f < sprite.states[s].frames.size() && broken.empty(); ++f) {
            const auto& rows = sprite.states[s].frames[f].rows;
            const auto at = [&](int x, int y) { return y >= 0 && y < static_cast<int>(rows.size()) && x >= 0 && x < static_cast<int>(rows[static_cast<size_t>(y)].size()) ? rows[static_cast<size_t>(y)][static_cast<size_t>(x)] : '.'; };
            const bool across = sprite.joins.find('l') != std::string::npos || sprite.joins.find('r') != std::string::npos;
            const bool down = sprite.joins.find('t') != std::string::npos || sprite.joins.find('b') != std::string::npos;
            int gaps_across = 0, gaps_down = 0;
            if (across) for (int y = 0; y < sprite.height; ++y) gaps_across += (at(0, y) == '.') != (at(sprite.width - 1, y) == '.');
            if (down) for (int x = 0; x < sprite.width; ++x) gaps_down += (at(x, 0) == '.') != (at(x, sprite.height - 1) == '.');
            if (gaps_across) broken = "Left and right do not meet in " + std::to_string(gaps_across) + (gaps_across == 1 ? " row" : " rows") + ": laid side by side it shows a seam";
            else if (gaps_down) broken = "Top and bottom do not meet in " + std::to_string(gaps_down) + (gaps_down == 1 ? " column" : " columns") + ": stacked it shows a seam";
            if (!broken.empty()) state_at = static_cast<int>(s), frame_at = static_cast<int>(f);
        }
        out.push_back({"joins", broken.empty(), "Joins itself", broken.empty() ? "Its edges meet on the sides it claims" : broken, state_at, frame_at});
    }
    if (!sprite.problems.empty()) {
        out.push_back({"text", false, "The file", sprite.problems.front() + (sprite.problems.size() > 1 ? " (and " + std::to_string(sprite.problems.size() - 1) + " more)" : ""), -1, -1});
    }

    // Palette: every colour a frame uses is one of the lock's.
    std::string used;
    for (const auto& state : sprite.states) for (const auto& frame : state.frames) for (const auto& row : frame.rows)
        for (const char c : row) if (c != '.' && used.find(c) == std::string::npos) used += c;
    if (!lock.known) out.push_back({"palette", true, "Palette", count_of(used.size(), "colour", "colours") + " · no style lock yet: /lock writes one", -1, -1});
    else {
        std::string off;
        for (const char c : used) if (const auto* colour = sprite.colour(c); !colour || !colour->locked) off += (off.empty() ? "" : ", ") + std::string(1, c) + (colour && !colour->name.empty() ? " (" + colour->name + ")" : "");
        const auto off_count = static_cast<size_t>(std::count(off.begin(), off.end(), ',')) + (off.empty() ? 0 : 1);
        out.push_back(off.empty() ? SpriteCheck{"palette", true, "Palette", count_of(used.size(), "colour", "colours") + ", all in the lock", -1, -1}
                                  : SpriteCheck{"palette", false, "Palette", count_of(off_count, "colour is", "colours are") + " not in the lock: " + off, -1, -1});
    }

    // Grid: the size a whole number of the lock's cells, as every picture under assets/ is held to.
    const auto size = std::to_string(sprite.width) + " × " + std::to_string(sprite.height);
    if (lock.grid > 0 && (sprite.width % lock.grid != 0 || sprite.height % lock.grid != 0)) out.push_back({"grid", false, "Grid and size", size + " is off the " + std::to_string(lock.grid) + " grid", -1, -1});
    else out.push_back({"grid", true, "Grid and size", lock.grid > 0 ? size + ", on the " + std::to_string(lock.grid) + " grid" : size, -1, -1});

    // Feet: every frame of a grounded state stands on the same row.
    {
        int line = -1;
        SpriteCheck found{"feet", true, "Feet", "", -1, -1};
        for (size_t s = 0; s < sprite.states.size() && found.passes; ++s) {
            if (airborne(sprite.states[s].name)) continue;
            for (size_t f = 0; f < sprite.states[s].frames.size(); ++f) {
                const int feet = feet_of(sprite, sprite.states[s].frames[f]);
                if (feet < 0) continue;
                if (line < 0) { line = feet; continue; }
                if (feet == line) continue;
                const int by = std::abs(feet - line);
                found = {"feet", false, "Feet", capital(sprite.states[s].name) + " frame " + std::to_string(f + 1) + (feet < line ? " lifts the feet " : " drops the feet ") + std::to_string(by) + " px: it will shiver", static_cast<int>(s), static_cast<int>(f)};
                break;
            }
        }
        if (found.passes) found.words = line < 0 ? "Nothing drawn yet" : "Every grounded frame stands on one line";
        out.push_back(found);
    }

    // Readable: the silhouette's edge still shows over each ground the lock names.
    if (grounds.empty()) out.push_back({"readable", true, "Readable", "No grounds said in the lock yet (\"grounds\": names of its colours)", -1, -1});
    else {
        std::string lost;
        for (const auto& ground : grounds) {
            const double under = luminance(ground.r, ground.g, ground.b);
            int edge = 0, faint = 0;
            for (const auto& state : sprite.states) for (const auto& frame : state.frames)
                for (int y = 0; y < sprite.height; ++y) for (int x = 0; x < sprite.width; ++x) {
                    if (!opaque(sprite, frame, x, y)) continue;
                    if (opaque(sprite, frame, x - 1, y) && opaque(sprite, frame, x + 1, y) && opaque(sprite, frame, x, y - 1) && opaque(sprite, frame, x, y + 1)) continue;
                    const auto* colour = sprite.colour(frame.rows[static_cast<size_t>(y)][static_cast<size_t>(x)]);
                    if (!colour || !colour->known) continue;
                    ++edge;
                    if (contrast(luminance(colour->r, colour->g, colour->b), under) < 1.25) ++faint;
                }
            if (edge > 0 && faint * 10 >= edge * 6) lost += (lost.empty() ? "" : ", ") + ground.name;
        }
        out.push_back(lost.empty() ? SpriteCheck{"readable", true, "Readable", "The edge shows over " + count_of(grounds.size(), "ground", "grounds"), -1, -1}
                                   : SpriteCheck{"readable", false, "Readable", "The edge is lost on " + lost, -1, -1});
    }

    // Hitbox: inside the picture, and the body is what it holds.
    if (!sprite.has_hitbox) out.push_back({"hitbox", true, "Hitbox", "None said: the game's own box is used", -1, -1});
    else if (sprite.hit_w < 1 || sprite.hit_h < 1 || sprite.hit_x + sprite.hit_w > sprite.width || sprite.hit_y + sprite.hit_h > sprite.height)
        out.push_back({"hitbox", false, "Hitbox", "It reaches outside the " + size + " picture", -1, -1});
    else {
        int inside = 0, all = 0;
        const SpriteFrame* first = nullptr;
        for (const auto& state : sprite.states) if (!first && !state.frames.empty()) first = &state.frames.front();
        if (first) for (int y = 0; y < sprite.height; ++y) for (int x = 0; x < sprite.width; ++x) {
            if (!opaque(sprite, *first, x, y)) continue;
            ++all;
            if (x >= sprite.hit_x && x < sprite.hit_x + sprite.hit_w && y >= sprite.hit_y && y < sprite.hit_y + sprite.hit_h) ++inside;
        }
        const int box = sprite.hit_w * sprite.hit_h;
        const auto said = std::to_string(sprite.hit_w) + " × " + std::to_string(sprite.hit_h);
        if (all > 0 && inside * 10 < all * 6) out.push_back({"hitbox", false, "Hitbox", said + " holds less than two thirds of the body: hits will miss what is drawn", -1, -1});
        else if (all > 0 && inside * 10 < box * 3) out.push_back({"hitbox", false, "Hitbox", said + " is mostly air: the player is hit where nothing is drawn", -1, -1});
        else out.push_back({"hitbox", true, "Hitbox", said + ", the body inside it", -1, -1});
    }

    // States: frames for every state the game plays.
    {
        std::string missing;
        for (const auto& name : asked) if (const auto* state = sprite.state(name); !state || state->frames.empty()) missing += (missing.empty() ? "" : ", ") + name;
        int empty = -1;
        for (size_t s = 0; s < sprite.states.size(); ++s) if (sprite.states[s].frames.empty() && !asked.count(sprite.states[s].name) && empty < 0) empty = static_cast<int>(s);
        if (!missing.empty()) out.push_back({"states", false, "States", "The game plays " + missing + ": no frames yet", -1, -1});
        else if (empty >= 0) out.push_back({"states", false, "States", capital(sprite.states[static_cast<size_t>(empty)].name) + " has no frames", empty, -1});
        else out.push_back({"states", true, "States", asked.empty() ? count_of(sprite.states.size(), "state", "states") + ", " + count_of(static_cast<size_t>(sprite.frame_count()), "frame", "frames")
                                                                     : "Every state the game plays has frames", -1, -1});
    }
    return out;
}

int sprite_checks_failing(const std::vector<SpriteCheck>& checks) {
    return static_cast<int>(std::count_if(checks.begin(), checks.end(), [](const SpriteCheck& one) { return !one.passes; }));
}

// ---- The sheet ------------------------------------------------------------------------------------

SpriteSheet pack_sprite_sheet(const Sprite& sprite) {
    SpriteSheet sheet;
    const int total = sprite.frame_count();
    if (total < 1 || sprite.width < 1 || sprite.height < 1) return sheet;
    sheet.columns = std::min(total, 8);
    const int rows = (total + sheet.columns - 1) / sheet.columns;
    sheet.width = sheet.columns * sprite.width;
    sheet.height = rows * sprite.height;
    sheet.rgba.assign(static_cast<size_t>(sheet.width) * static_cast<size_t>(sheet.height) * 4, 0);
    int at = 0;
    for (size_t s = 0; s < sprite.states.size(); ++s) for (size_t f = 0; f < sprite.states[s].frames.size(); ++f, ++at) {
        SpriteSheet::Cell cell{static_cast<int>(s), static_cast<int>(f), (at % sheet.columns) * sprite.width, (at / sheet.columns) * sprite.height};
        const auto pixels = render_sprite_frame(sprite, sprite.states[s].frames[f]);
        for (int y = 0; y < sprite.height; ++y)
            std::copy_n(pixels.begin() + static_cast<std::ptrdiff_t>(y) * sprite.width * 4, static_cast<size_t>(sprite.width) * 4,
                        sheet.rgba.begin() + (static_cast<std::ptrdiff_t>(cell.y + y) * sheet.width + cell.x) * 4);
        sheet.cells.push_back(cell);
    }
    return sheet;
}

std::string sprite_atlas_json(const Sprite& sprite, const SpriteSheet& sheet, const std::vector<TuningValue>& tuning) {
    json frames = json::object(), animations = json::array();
    for (const auto& cell : sheet.cells) {
        const auto& state = sprite.states[static_cast<size_t>(cell.state)];
        json one;
        one["frame"] = {{"x", cell.x}, {"y", cell.y}, {"w", sprite.width}, {"h", sprite.height}};
        one["rotated"] = false;
        one["trimmed"] = false;
        one["spriteSourceSize"] = {{"x", 0}, {"y", 0}, {"w", sprite.width}, {"h", sprite.height}};
        one["sourceSize"] = {{"w", sprite.width}, {"h", sprite.height}};
        if (const double ms = sprite_frame_ms(state, tuning); ms > 0) one["duration"] = std::round(ms * 10) / 10;
        frames[state.name + "/" + std::to_string(cell.frame)] = one;
    }
    for (const auto& state : sprite.states) {
        if (state.frames.empty()) continue;
        json one;
        one["key"] = sprite.name + "-" + state.name;
        json names = json::array(), moments = json::array();
        bool any_moment = false;
        for (size_t f = 0; f < state.frames.size(); ++f) {
            names.push_back(state.name + "/" + std::to_string(f));
            moments.push_back(state.frames[f].moment);
            any_moment = any_moment || !state.frames[f].moment.empty();
        }
        one["frames"] = names;
        if (const double ms = sprite_frame_ms(state, tuning); ms > 0) one["frameRate"] = std::round(1000.0 / ms * 100) / 100;
        one["repeat"] = state.play == SpritePlay::Loops ? -1 : 0;
        if (state.play == SpritePlay::Holds) one["holds"] = true;
        if (!state.from.empty()) one["from"] = state.from;
        if (any_moment) one["moments"] = moments;
        animations.push_back(one);
    }
    json data;
    data["frames"] = frames;
    data["animations"] = animations;
    if (sprite.has_hitbox) data["hitbox"] = {{"x", sprite.hit_x}, {"y", sprite.hit_y}, {"w", sprite.hit_w}, {"h", sprite.hit_h}};
    data["meta"] = {{"app", "Stellar"}, {"image", sprite.name + ".png"}, {"format", "RGBA8888"}, {"size", {{"w", sheet.width}, {"h", sheet.height}}}, {"scale", "1"}, {"source", sprite.name + ".sprite"}};
    return data.dump(2) + "\n";
}

std::string encode_png(const std::uint8_t* rgba, int width, int height) {
    std::string out("\x89PNG\r\n\x1a\n", 8);
    if (!rgba || width < 1 || height < 1) return {};
    std::string header;
    put32(header, static_cast<std::uint32_t>(width));
    put32(header, static_cast<std::uint32_t>(height));
    header += std::string("\x08\x06\x00\x00\x00", 5);   // 8 bits, RGBA
    chunk(out, "IHDR", header);
    std::string raw;
    raw.reserve(static_cast<size_t>(height) * (static_cast<size_t>(width) * 4 + 1));
    for (int y = 0; y < height; ++y) {
        raw += '\0';   // (no filter)
        raw.append(reinterpret_cast<const char*>(rgba) + static_cast<size_t>(y) * static_cast<size_t>(width) * 4, static_cast<size_t>(width) * 4);
    }
    std::string data("\x78\x01", 2);   // zlib, stored blocks
    std::uint32_t a = 1, b = 0;
    for (size_t at = 0; at < raw.size() || at == 0;) {
        const size_t count = std::min<size_t>(65535, raw.size() - at);
        data += static_cast<char>(at + count >= raw.size() ? 1 : 0);
        data += static_cast<char>(count & 0xFF), data += static_cast<char>(count >> 8);
        data += static_cast<char>(~count & 0xFF), data += static_cast<char>((~count >> 8) & 0xFF);
        data.append(raw, at, count);
        for (size_t i = at; i < at + count; ++i) a = (a + static_cast<std::uint8_t>(raw[i])) % 65521, b = (b + a) % 65521;
        at += count;
        if (count == 0) break;
    }
    put32(data, (b << 16) | a);
    chunk(out, "IDAT", data);
    chunk(out, "IEND", {});
    return out;
}

std::string export_sprite(const Sprite& sprite, const std::vector<TuningValue>& tuning) {
    if (sprite.file.empty()) return "The sprite has no file yet";
    const auto sheet = pack_sprite_sheet(sprite);
    if (sheet.cells.empty()) return "Nothing to pack: the sprite has no frames";
    try {
        auto picture = sprite.file, atlas = sprite.file;
        write_file(picture.replace_extension(".png"), encode_png(sheet.rgba.data(), sheet.width, sheet.height));
        write_file(atlas.replace_extension(".json"), sprite_atlas_json(sprite, sheet, tuning));
    } catch (const std::exception& error) {
        return error.what();
    }
    return {};
}

bool sprite_sheet_stale(const Sprite& sprite) {
    std::error_code error;
    auto picture = sprite.file, atlas = sprite.file;
    picture.replace_extension(".png"), atlas.replace_extension(".json");
    if (!fs::is_regular_file(picture, error) || !fs::is_regular_file(atlas, error)) return true;
    const auto written = fs::last_write_time(sprite.file, error);
    return fs::last_write_time(picture, error) < written || fs::last_write_time(atlas, error) < written;
}

// ---- Bringing a picture in -----------------------------------------------------------------------

SpriteImport import_sprite_pixels(const std::string& title, const std::uint8_t* rgba, int width, int height, int cell, const StyleLock& lock) {
    SpriteImport out;
    if (!rgba || width < 1 || height < 1) return out;
    if (cell < 1 || cell > width || width % cell != 0) cell = width;
    if (cell > kMaxSide || height > kMaxSide) return out;
    Sprite sprite;
    sprite.title = title.empty() ? "Imported" : title;
    sprite.width = cell, sprite.height = height;
    std::set<std::uint32_t> before;
    std::map<std::uint32_t, char> letter_of;   // the colour a pixel becomes → its letter
    std::string used;
    const auto letter_for = [&](std::uint8_t r, std::uint8_t g, std::uint8_t b) -> char {
        // The colour it becomes: the lock's nearest, or itself while there is room.
        const StyleColour* nearest = nullptr;
        if (lock.known) {
            int best = 1 << 30;
            for (const auto& one : lock.palette) if (const int d = distance2(r, g, b, one); d < best) best = d, nearest = &one;
        }
        const std::uint32_t key = nearest ? (static_cast<std::uint32_t>(nearest->r) << 16) | (static_cast<std::uint32_t>(nearest->g) << 8) | nearest->b
                                          : (static_cast<std::uint32_t>(r) << 16) | (static_cast<std::uint32_t>(g) << 8) | b;
        if (const auto found = letter_of.find(key); found != letter_of.end()) return found->second;
        if (!nearest && sprite.colours.size() >= 40) {
            // (no lock and no room: the nearest colour already taken)
            int best = 1 << 30;
            char letter = sprite.colours.front().letter;
            for (const auto& one : sprite.colours) {
                const int dr = r - one.r, dg = g - one.g, db = b - one.b;
                if (const int d = dr * dr + dg * dg + db * db; d < best) best = d, letter = one.letter;
            }
            return letter;
        }
        SpriteColour colour;
        colour.letter = free_letter(nearest ? nearest->name : std::string(), used);
        if (!colour.letter) return '.';
        used += colour.letter;
        if (nearest && !(nearest->name.size() > 0 && nearest->name[0] == '#')) colour.name = nearest->name;
        else colour.hex = nearest ? hex_of(nearest->r, nearest->g, nearest->b) : hex_of(r, g, b);
        colour.r = nearest ? nearest->r : r, colour.g = nearest ? nearest->g : g, colour.b = nearest ? nearest->b : b;
        colour.known = true;
        sprite.colours.push_back(colour);
        letter_of[key] = colour.letter;
        return colour.letter;
    };
    SpriteState state;
    state.name = "idle";
    state.fps = width / cell > 1 ? 8 : 2;
    for (int f = 0; f < width / cell && f < kMaxFrames; ++f) {
        SpriteFrame frame;
        for (int y = 0; y < height; ++y) {
            std::string row;
            for (int x = 0; x < cell; ++x) {
                const auto* pixel = rgba + (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(f * cell + x)) * 4;
                if (pixel[3] < 128) { row += '.'; continue; }
                before.insert((static_cast<std::uint32_t>(pixel[0]) << 16) | (static_cast<std::uint32_t>(pixel[1]) << 8) | pixel[2]);
                row += letter_for(pixel[0], pixel[1], pixel[2]);
            }
            frame.rows.push_back(row);
        }
        state.frames.push_back(frame);
    }
    sprite.states.push_back(state);
    out.text = sprite_text(sprite);
    out.colours_before = static_cast<int>(before.size());
    out.colours_after = static_cast<int>(sprite.colours.size());
    out.frames = static_cast<int>(state.frames.size());
    return out;
}

// ---- The skill ------------------------------------------------------------------------------------

const char* sprite_skill_text() { return kSpriteSkill; }

const std::vector<SpriteCommand>& sprite_commands() {
    static const std::vector<SpriteCommand> commands = {
        {"draw", "what", "Four candidates, in the lock"},
        {"animate", "state", "Frames on the motion's moments"},
        {"variants", "n", "More like the one chosen"},
        {"fix", "check", "Repair what a check found"},
        {"retime", "", "Follow tuning.json again"},
        {"import", "file", "Bring a PNG in, moved to the lock"},
        {"sheet", "", "Check the sheet and atlas, wire them in"},
        {"critique", "sprite", "Read it as an art director"},
    };
    return commands;
}

std::string sprite_command_prompt(const std::string& said, const SpriteContext& context) {
    const auto all = trim(said);
    const auto space = all.find_first_of(" \t\n");
    auto command = lower(all.substr(0, space));
    auto rest = space == std::string::npos ? std::string() : trim(all.substr(space + 1));
    const bool named = std::any_of(sprite_commands().begin(), sprite_commands().end(), [&](const SpriteCommand& one) { return command == one.name; });
    if (!named) command.clear(), rest = all;
    const std::string open = context.sprite.empty() ? std::string() : "assets/sprites/" + context.sprite + ".sprite";
    const std::string target = open.empty() ? std::string("the sprite the person means") : open;

    std::string ask;
    if (command == "draw") ask = "Draw a new sprite: " + (rest.empty() ? std::string("the one the game needs most") : rest) + ". Write four candidates as four .sprite files (<name>-1 to <name>-4), each a different idea of it, each passing the checks, and say in a line what each is. The person picks one; do not wire any into the game yet.";
    else if (command == "animate") ask = "Animate " + target + ": frames for the state " + (rest.empty() ? std::string("the game plays and it lacks") : rest) + ", each frame on a moment of the motion and named for it. Keep the frames it has.";
    else if (command == "variants") ask = "Make " + (rest.empty() ? std::string("three") : rest) + " variants of " + target + ": the same idea other ways, as new .sprite files beside it (<name>-b, <name>-c, …).";
    else if (command == "fix") ask = "Fix " + target + (rest.empty() ? std::string(": every check that fails") : ": the " + rest + " check") + ". Change as few pixels as the fix needs.";
    else if (command == "retime") ask = "Retime " + (open.empty() ? std::string("every sprite") : open) + ": each state whose length the feel dial decides should say `from NAME` with a tuning.json value in milliseconds (add the value to tuning.json when the game has it only in code). Do not redraw a pixel.";
    else if (command == "import") ask = "Bring " + (rest.empty() ? std::string("the picture the person means") : rest) + " in as a .sprite: every colour moved to the nearest of the lock's, one frame a cell, and record its source and licence in assets/CREDITS.md.";
    else if (command == "sheet") ask = "Check that the game loads " + (open.empty() ? std::string("each sprite's") : context.sprite + "'s") + " packed sheet and atlas (<name>.png and <name>.json beside the .sprite, written by Stellar) and plays its states as <sprite>-<state>; wire them in where a placeholder still stands.";
    else if (command == "critique") ask = "Critique " + (rest.empty() ? target : rest) + " as an art director: the silhouette at game size, the values, the motion, the fit with the other sprites. Change nothing; end with the three changes worth making.";
    else ask = (open.empty() ? std::string("For the game's sprites: ") : "For " + open + ": ") + rest;

    std::string out = "Hand this to the asset-smith agent of this studio, one of this workspace's agents (if it is not there, do the work yourself with its craft). Use the sprite skill";
    out += context.skill_file.empty() ? std::string(", written below") : ": its instructions are in " + context.skill_file;
    out += ". " + ask;
    if (!context.sprite.empty()) {
        out += "\n\nThe Sprites workshop has " + open + " open";
        if (!context.state.empty()) out += ", on the state " + context.state + (context.frame >= 0 ? ", frame " + std::to_string(context.frame + 1) : "");
        out += ".";
    }
    if (!context.failing.empty()) out += "\nChecks that fail now:\n" + context.failing;
    out += "\nSprites are .sprite text files under assets/sprites/. Stellar packs each one's PNG sheet and atlas itself: do not write those.";
    if (context.skill_file.empty()) out += "\n\nTHE SPRITE SKILL:\n" + std::string(kSpriteSkill);
    return out;
}

} // namespace stellar
