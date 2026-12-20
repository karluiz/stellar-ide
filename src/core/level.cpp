#include "level.hpp"

#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <sstream>

namespace stellar {
namespace fs = std::filesystem;
using json = nlohmann::ordered_json;

namespace {

constexpr int kMaxSide = 512;      // of a level, in cells
constexpr int kMaxProblems = 24;   // said of one file
constexpr int kMaxJump = 64;       // cells, either way
constexpr int kFirstScreen = 20;   // columns from the start
constexpr const char* kTileLetters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";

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

bool whole(const std::string& text, int& value) {
    if (text.empty() || text.size() > 6 || text.find_first_not_of("0123456789") != std::string::npos) return false;
    value = std::stoi(text);
    return true;
}

// A letter a cell can hold, other than '.'.
bool cell_letter(char c) { return c > 32 && c < 127 && c != '.'; }

std::string capital(std::string text) {
    if (!text.empty()) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    return text;
}

std::string count_of(int n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

// "column 14, row 9", counted from 1 as a person does.
std::string place(int x, int y) { return "column " + std::to_string(x + 1) + ", row " + std::to_string(y + 1); }

bool standable(const Level& level, int x, int y) {
    return level.inside(x, y) && !level.solid(x, y) && !level.deadly(x, y) && level.solid(x, y + 1) && !level.deadly(x, y + 1);
}

// Where the player gets to. `stand` marks the cells it can rest in, `touched` every cell it passes.
struct Reach {
    int width = 0, height = 0;
    std::vector<char> stand, touched;
    bool stands(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height && stand[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)]; }
    bool touches(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height && touched[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)]; }
};

// Falls from a cell to the one it comes to rest in. -1 when the fall ends the try: a deadly tile, or
// the bottom of the level.
int fall(const Level& level, int x, int y, Reach* reach) {
    const auto touch = [&](int ty) { if (reach && level.inside(x, ty)) reach->touched[static_cast<size_t>(ty) * static_cast<size_t>(level.width) + static_cast<size_t>(x)] = 1; };
    if (level.deadly(x, y)) return -1;
    touch(y);
    for (;;) {
        if (y + 1 >= level.height) return -1;
        if (level.solid(x, y + 1)) return level.deadly(x, y + 1) ? -1 : y;
        ++y;
        if (level.deadly(x, y)) return -1;
        touch(y);
    }
}

Reach reach_of(const Level& level, const LevelPhysics& physics, int start_x, int start_y) {
    Reach reach;
    reach.width = level.width, reach.height = level.height;
    const auto cells = static_cast<size_t>(std::max(0, level.width)) * static_cast<size_t>(std::max(0, level.height));
    reach.stand.assign(cells, 0), reach.touched.assign(cells, 0);
    if (!level.inside(start_x, start_y)) return reach;
    const auto index = [&](int x, int y) { return static_cast<size_t>(y) * static_cast<size_t>(level.width) + static_cast<size_t>(x); };
    const auto open = [&](int x, int y) { return level.inside(x, y) && !level.solid(x, y) && !level.deadly(x, y); };
    std::vector<std::pair<int, int>> queue;
    const auto rest = [&](int x, int y) {
        if (reach.stand[index(x, y)]) return;
        reach.stand[index(x, y)] = 1, reach.touched[index(x, y)] = 1;
        queue.push_back({x, y});
    };

    if (physics.topdown) {
        // No gravity: a flood through the cells that do not block and do not end the try.
        if (open(start_x, start_y)) rest(start_x, start_y);
        for (size_t at = 0; at < queue.size(); ++at) {
            const auto [x, y] = queue[at];
            static const int ways[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (const auto& way : ways) if (open(x + way[0], y + way[1])) rest(x + way[0], y + way[1]);
        }
        return reach;
    }

    // A platformer: from a cell the player stands in, it walks a cell, or it jumps: up to `up` cells
    // straight up, then over at most `across` cells to the one after, falling from wherever it leaves
    // the row. Every cell of the way must be open.
    const int up = std::clamp(physics.jump_cells_up, 0, kMaxJump), across = std::clamp(physics.jump_cells_across, 0, kMaxJump);
    const int landed = fall(level, start_x, start_y, &reach);
    if (landed >= 0 && !level.solid(start_x, start_y)) rest(start_x, landed);
    for (size_t at = 0; at < queue.size(); ++at) {
        const auto [x, y] = queue[at];
        for (int rise = 0; rise <= up; ++rise) {
            const int row = y - rise;
            if (rise > 0) {
                if (!open(x, row)) break;
                reach.touched[index(x, row)] = 1;
            }
            const int far = rise == 0 ? 1 : across + 1;
            for (const int way : {1, -1}) {
                for (int step = 1; step <= far; ++step) {
                    const int column = x + way * step;
                    if (!open(column, row)) break;
                    const int lands = fall(level, column, row, &reach);
                    if (lands >= 0) rest(column, lands);
                }
            }
        }
    }
    return reach;
}

// A gap in the ground: between two cells the player can stand in, in one row, nothing to stand on.
struct Gap { int x = 0, y = 0, width = 0; bool from_left = false, from_right = false; };

std::vector<Gap> gaps_of(const Level& level, const Reach* reach) {
    std::vector<Gap> out;
    for (int y = 0; y < level.height; ++y) {
        for (int x = 0; x < level.width; ++x) {
            if (!standable(level, x, y)) continue;
            int end = x + 1;
            while (end < level.width && !level.solid(end, y) && !standable(level, end, y)) ++end;
            if (end == x + 1 || end >= level.width || !standable(level, end, y)) continue;
            Gap gap;
            gap.x = x + 1, gap.y = y, gap.width = end - x - 1;
            gap.from_left = !reach || reach->stands(x, y), gap.from_right = !reach || reach->stands(end, y);
            out.push_back(gap);
            x = end - 1;
        }
    }
    return out;
}

void add_problem(Level& level, const std::string& words) {
    if (static_cast<int>(level.problems.size()) < kMaxProblems) level.problems.push_back(words);
}

std::string slug_of(const std::string& title, const char* fallback) {
    std::string slug;
    for (const char c : title) {
        if (std::isalnum(static_cast<unsigned char>(c))) slug += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        else if (!slug.empty() && slug.back() != '-') slug += '-';
    }
    while (!slug.empty() && slug.back() == '-') slug.pop_back();
    if (slug.empty()) slug = fallback;
    if (slug.size() > 40) slug.resize(40);
    while (!slug.empty() && slug.back() == '-') slug.pop_back();
    return slug;
}

std::string one_line(std::string text) {
    for (auto& c : text) if (c == '\n' || c == '\r') c = ' ';
    return trim(text);
}

// The last part of a tuning value's name: "player.jump_velocity" → "jump_velocity".
std::string tuning_leaf(const std::string& name) {
    const auto dot = name.rfind('.');
    return lower(dot == std::string::npos ? name : name.substr(dot + 1));
}

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

} // namespace

const LevelTile* Level::tile(char letter) const {
    for (const auto& one : tiles) if (one.letter == letter) return &one;
    return nullptr;
}

const LevelThing* Level::thing(char letter) const {
    for (const auto& one : things) if (one.letter == letter) return &one;
    return nullptr;
}

char Level::at(int x, int y) const {
    if (!inside(x, y) || y >= static_cast<int>(rows.size())) return '.';
    const auto& row = rows[static_cast<size_t>(y)];
    return x < static_cast<int>(row.size()) ? row[static_cast<size_t>(x)] : '.';
}

bool Level::solid(int x, int y) const {
    const auto* one = tile(at(x, y));
    return one && one->solid;
}

bool Level::deadly(int x, int y) const {
    const auto* one = tile(at(x, y));
    return one && one->deadly;
}

fs::path levels_folder(const fs::path& root) {
    std::error_code error;
    if (fs::is_directory(root / "levels", error)) return root / "levels";
    for (const char* inside : {"public", "src"}) if (fs::is_directory(root / inside / "levels", error)) return root / inside / "levels";
    return root / "levels";
}

std::vector<fs::path> level_files(const fs::path& root) {
    std::vector<fs::path> out;
    std::error_code error;
    for (const auto& folder : {root / "levels", root / "public" / "levels", root / "src" / "levels"}) {
        if (!fs::is_directory(folder, error)) continue;
        for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, error), end; it != end && out.size() < 200; it.increment(error)) {
            if (error) break;
            if (it->is_regular_file(error) && lower(it->path().extension().string()) == ".level") out.push_back(it->path());
        }
    }
    std::sort(out.begin(), out.end(), [](const fs::path& a, const fs::path& b) { return a.stem() < b.stem(); });
    return out;
}

Level parse_level(const std::string& text, const std::string& name) {
    Level level;
    level.name = name;
    bool in_rows = false, sized = false, too_many = false;
    std::vector<int> row_lines;
    std::istringstream in(text);
    int number = 0;
    for (std::string raw; std::getline(in, raw);) {
        ++number;
        const std::string at = "Line " + std::to_string(number) + ": ";
        if (in_rows) {
            // Everything after `rows` is the level: only what trails a row is taken off.
            while (!raw.empty() && (raw.back() == ' ' || raw.back() == '\t' || raw.back() == '\r')) raw.pop_back();
            if (raw.empty()) continue;
            if (static_cast<int>(level.rows.size()) >= kMaxSide) {
                if (!too_many) add_problem(level, at + "a level has at most " + std::to_string(kMaxSide) + " rows");
                too_many = true;
                continue;
            }
            level.rows.push_back(raw), row_lines.push_back(number);
            continue;
        }
        const auto line = trim(raw);
        if (line.empty()) continue;
        if (line[0] == '#') {
            if (level.title.empty()) level.title = trim(line.substr(1));
            continue;
        }
        const auto words = words_of(line);
        const auto& word = words[0];
        if (word == "rows") {
            in_rows = true;
        } else if (word == "size") {
            int w = 0, h = 0;
            if (words.size() < 3 || !whole(words[1], w) || !whole(words[2], h) || w < 1 || h < 1 || w > kMaxSide || h > kMaxSide) add_problem(level, at + "size takes the columns and the rows, 1 to " + std::to_string(kMaxSide));
            else level.width = w, level.height = h, sized = true;
        } else if (word == "cell") {
            int px = 0;
            if (words.size() < 2 || !whole(words[1], px) || px < 1 || px > kMaxSide) add_problem(level, at + "cell takes the pixels of a cell, 1 to " + std::to_string(kMaxSide));
            else level.cell = px;
        } else if (word == "tile" || word == "thing") {
            if (words.size() < 3 || words[1].size() != 1 || !cell_letter(words[1][0])) {
                add_problem(level, at + word + " takes one letter (not .) and a name");
                continue;
            }
            const char letter = words[1][0];
            if (level.tile(letter) || level.thing(letter)) {
                add_problem(level, at + "the letter " + std::string(1, letter) + " is already taken");
                continue;
            }
            if (word == "thing") {
                level.things.push_back({letter, words[2]});
                if (words.size() > 3) add_problem(level, at + "a thing is a letter and one word");
                continue;
            }
            LevelTile tile;
            tile.letter = letter, tile.name = words[2];
            for (size_t i = 3; i < words.size(); ++i) {
                if (words[i] == "solid") tile.solid = true;
                else if (words[i] == "deadly") tile.deadly = true;
                else add_problem(level, at + "a tile is solid, deadly or neither, not " + words[i]);
            }
            level.tiles.push_back(tile);
        } else {
            add_problem(level, at + "does not know `" + word + "`");
        }
    }
    if (level.title.empty()) level.title = name;
    if (!in_rows) add_problem(level, "No rows: the level's cells come after a line that says `rows`");

    if (!sized) {
        add_problem(level, "No size: say `size` with the columns and the rows");
        for (const auto& row : level.rows) level.width = std::max(level.width, std::min(static_cast<int>(row.size()), kMaxSide));
        level.height = static_cast<int>(level.rows.size());
    }
    if (sized && static_cast<int>(level.rows.size()) != level.height && in_rows)
        add_problem(level, "The level has " + count_of(static_cast<int>(level.rows.size()), "row", "rows") + ", its size says " + std::to_string(level.height));
    level.rows.resize(static_cast<size_t>(level.height), std::string());
    std::string unknown;
    for (size_t y = 0; y < level.rows.size(); ++y) {
        auto& row = level.rows[y];
        const std::string at = y < row_lines.size() ? "Line " + std::to_string(row_lines[y]) + ": " : std::string();
        if (y < row_lines.size() && static_cast<int>(row.size()) != level.width && sized)
            add_problem(level, at + "the row has " + count_of(static_cast<int>(row.size()), "letter", "letters") + ", the level is " + std::to_string(level.width) + " wide");
        row.resize(static_cast<size_t>(level.width), '.');
        for (auto& c : row) {
            if (c == '.' || level.tile(c) || level.thing(c)) continue;
            if (!cell_letter(c)) {
                add_problem(level, at + "a cell holds one plain letter, and a space is not one");
                c = '.';
            } else if (unknown.find(c) == std::string::npos) {
                unknown += c;
                add_problem(level, at + "no tile or thing has the letter " + std::string(1, c));
            }
        }
    }
    return level;
}

Level read_level(const fs::path& file) {
    Level level;
    try {
        level = parse_level(read_file(file), file.stem().string());
    } catch (const std::exception& error) {
        level.name = level.title = file.stem().string();
        level.problems.push_back(error.what());
    }
    level.file = file;
    return level;
}

std::string level_text(const Level& level) {
    std::ostringstream out;
    out << "# " << one_line(level.title.empty() ? level.name : level.title) << "\n";
    out << "size " << level.width << " " << level.height << "\n";
    out << "cell " << level.cell << "\n";
    if (!level.tiles.empty() || !level.things.empty()) out << "\n";
    for (const auto& tile : level.tiles) out << "tile " << tile.letter << " " << tile.name << (tile.solid ? " solid" : "") << (tile.deadly ? " deadly" : "") << "\n";
    for (const auto& thing : level.things) out << "thing " << thing.letter << " " << thing.what << "\n";
    out << "\nrows\n";
    for (int y = 0; y < level.height; ++y) {
        std::string row = y < static_cast<int>(level.rows.size()) ? level.rows[static_cast<size_t>(y)] : std::string();
        row.resize(static_cast<size_t>(std::max(0, level.width)), '.');
        out << row << "\n";
    }
    return out.str();
}

std::string new_level_text(const std::string& title, int width, int height) {
    Level level;
    level.title = one_line(title).empty() ? std::string("A new level") : one_line(title);
    level.width = width > 0 ? std::min(width, kMaxSide) : 40;
    level.height = height > 0 ? std::min(height, kMaxSide) : 12;
    level.tiles.push_back({'#', "ground", true, false});
    level.things.push_back({'S', "start"});
    level.things.push_back({'G', "goal"});
    level.rows.assign(static_cast<size_t>(level.height), std::string(static_cast<size_t>(level.width), '.'));
    if (level.height >= 2) level.rows.back().assign(static_cast<size_t>(level.width), '#');
    auto& row = level.rows[static_cast<size_t>(std::max(0, level.height - 2))];
    const int start = std::min(2, level.width - 1), goal = std::max(0, level.width - 3);
    if (goal != start) row[static_cast<size_t>(goal)] = 'G';
    row[static_cast<size_t>(start)] = 'S';
    return level_text(level);
}

std::string level_file_name(const fs::path& root, const std::string& title) {
    const auto slug = slug_of(title, "level");
    const auto folder = levels_folder(root);
    std::error_code error;
    auto name = slug;
    for (int n = 2; fs::exists(folder / (name + ".level"), error) && n < 1000; ++n) name = slug + "-" + std::to_string(n);
    return name;
}

// ---- Painting -------------------------------------------------------------------------------------

bool set_level_cell(Level& level, int x, int y, char letter) {
    if (!level.inside(x, y)) return false;
    const auto* thing = level.thing(letter);
    if (letter != '.' && !thing && !level.tile(letter)) return false;
    level.rows.resize(static_cast<size_t>(level.height), std::string());
    for (auto& row : level.rows) row.resize(static_cast<size_t>(level.width), '.');
    if (thing && thing->what == "start") {
        for (auto& row : level.rows) for (auto& c : row) {
            const auto* other = level.thing(c);
            if (other && other->what == "start") c = '.';
        }
    }
    level.rows[static_cast<size_t>(y)][static_cast<size_t>(x)] = letter;
    return true;
}

std::vector<LevelSpot> level_things(const Level& level) {
    std::vector<LevelSpot> out;
    for (int y = 0; y < level.height; ++y) for (int x = 0; x < level.width; ++x) {
        const char c = level.at(x, y);
        if (c == '.') continue;
        if (const auto* thing = level.thing(c)) out.push_back({thing->what, x, y});
    }
    return out;
}

namespace {
bool find_thing(const Level& level, const char* what, int& x, int& y) {
    for (const auto& spot : level_things(level)) if (spot.what == what) {
        x = spot.x, y = spot.y;
        return true;
    }
    return false;
}
} // namespace

bool level_start(const Level& level, int& x, int& y) { return find_thing(level, "start", x, y); }
bool level_goal(const Level& level, int& x, int& y) { return find_thing(level, "goal", x, y); }

void resize_level(Level& level, int width, int height) {
    level.width = std::clamp(width, 1, kMaxSide), level.height = std::clamp(height, 1, kMaxSide);
    level.rows.resize(static_cast<size_t>(level.height), std::string());
    for (auto& row : level.rows) row.resize(static_cast<size_t>(level.width), '.');
}

// ---- Checks ---------------------------------------------------------------------------------------

LevelPhysics level_physics(const std::vector<TuningValue>& tuning, int cell) {
    LevelPhysics out;
    const double size = cell > 0 ? cell : 16;
    double jump = 0, jump_height = 0, gravity = 0, speed = 0;
    bool multiplier_only = false;
    int speed_rank = 99;
    static const char* const speeds[] = {"run_speed", "move_speed", "walk_speed", "player_speed", "max_speed", "speed"};
    for (const auto& value : tuning) {
        const auto leaf = tuning_leaf(value.name);
        const double v = std::fabs(value.value);
        if (v <= 0) continue;
        if (has(leaf, "gravity")) {
            // (a small number is a multiplier, as the feel dial's gravity_fall is: not an acceleration)
            if (gravity == 0 && v > 20 && !has(leaf, "fall") && !has(leaf, "scale") && !has(leaf, "mult")) gravity = v;
            else if (v <= 20) multiplier_only = true;
        } else if (has(leaf, "jump")) {
            if (has(leaf, "height")) { if (jump_height == 0) jump_height = v; }
            else if (leaf == "jump" || has(leaf, "velocity") || has(leaf, "speed") || has(leaf, "force") || has(leaf, "impulse") || has(leaf, "power") || has(leaf, "strength")) { if (jump == 0) jump = v; }
        } else {
            for (int rank = 0; rank < 6 && rank < speed_rank; ++rank) if (leaf == speeds[rank]) speed = v, speed_rank = rank;
        }
    }
    // A jump speed with no gravity in pixels: the fall most web engines give a small game (1200 px/s²).
    if (gravity == 0 && jump > 0 && (multiplier_only || jump_height == 0)) gravity = 1200;
    if (!tuning.empty() && gravity == 0 && jump == 0 && jump_height == 0) {
        out.topdown = true;
        return out;
    }
    const auto cells = [&](double pixels) { return std::clamp(static_cast<int>(std::floor(pixels / size + 1e-6)), 1, kMaxJump); };
    if (gravity > 0 && jump == 0 && jump_height > 0) jump = std::sqrt(2 * gravity * jump_height);
    if (jump_height == 0 && gravity > 0 && jump > 0) jump_height = jump * jump / (2 * gravity);
    if (jump_height > 0) out.jump_cells_up = cells(jump_height), out.from_tuning = true;
    if (gravity > 0 && jump > 0 && speed > 0) out.jump_cells_across = cells(speed * 2 * jump / gravity), out.from_tuning = true;
    return out;
}

std::vector<LevelCheck> check_level(const Level& level, const LevelPhysics& physics) {
    std::vector<LevelCheck> out;
    const auto add = [&](const char* id, const char* title, bool passes, const std::string& words, int x = -1, int y = -1) {
        LevelCheck check;
        check.id = id, check.title = title, check.passes = passes, check.words = words, check.x = x, check.y = y;
        out.push_back(check);
    };
    const auto things = level_things(level);

    // text
    if (level.problems.empty()) add("text", "Text", true, std::to_string(level.width) + " by " + std::to_string(level.height) + " cells, " + count_of(static_cast<int>(level.tiles.size()), "tile", "tiles") + ", " + count_of(static_cast<int>(things.size()), "thing", "things"));
    else add("text", "Text", false, level.problems.front() + (level.problems.size() > 1 ? " (and " + std::to_string(level.problems.size() - 1) + " more)" : ""));

    // start
    int starts = 0, goals = 0, start_x = -1, start_y = -1, goal_x = -1, goal_y = -1, second_x = -1, second_y = -1;
    for (const auto& spot : things) {
        if (spot.what == "start") {
            if (starts == 0) start_x = spot.x, start_y = spot.y;
            else if (starts == 1) second_x = spot.x, second_y = spot.y;
            ++starts;
        } else if (spot.what == "goal") {
            if (goals == 0) goal_x = spot.x, goal_y = spot.y;
            ++goals;
        }
    }
    if (starts == 1 && goals >= 1) add("start", "Start and goal", true, "One start, " + count_of(goals, "goal", "goals"), start_x, start_y);
    else if (starts > 1) add("start", "Start and goal", false, std::to_string(starts) + " starts: a level begins in one place", second_x, second_y);
    else if (starts == 0) add("start", "Start and goal", false, goals == 0 ? "No start and no goal" : "No start: the player has nowhere to begin");
    else add("start", "Start and goal", false, "No goal: the level cannot be won", start_x, start_y);

    // walls
    {
        int shut = 0, x = -1, y = -1;
        std::string what;
        const auto wall = [&](int cx, int cy) { return !level.inside(cx, cy) || level.solid(cx, cy); };
        for (const auto& spot : things) {
            if (!(wall(spot.x - 1, spot.y) && wall(spot.x + 1, spot.y) && wall(spot.x, spot.y - 1) && wall(spot.x, spot.y + 1))) continue;
            if (shut++ == 0) x = spot.x, y = spot.y, what = spot.what;
        }
        if (shut == 0) add("walls", "Walls", true, things.empty() ? "Nothing is placed yet" : "Nothing is placed inside a wall");
        else add("walls", "Walls", false, capital(what) + " at " + place(x, y) + " is shut inside a wall" + (shut > 1 ? " (and " + std::to_string(shut - 1) + " more)" : ""), x, y);
    }

    const bool has_start = starts >= 1;
    const Reach reach = has_start ? reach_of(level, physics, start_x, start_y) : Reach{};

    // ground
    if (!has_start) add("ground", "Ground", false, "No start to stand anywhere");
    else if (physics.topdown) {
        const bool safe = !level.deadly(start_x, start_y);
        add("ground", "Ground", safe, safe ? "A top-down level: the start needs no ground" : "The start is on a deadly tile", start_x, start_y);
    } else if (standable(level, start_x, start_y)) {
        const auto* under = level.tile(level.at(start_x, start_y + 1));
        add("ground", "Ground", true, "The start stands on " + (under ? under->name : std::string("the ground")), start_x, start_y);
    } else {
        const int lands = fall(level, start_x, start_y, nullptr);
        if (lands < 0) add("ground", "Ground", false, "The start has no ground under it: the player falls to the end of the try", start_x, start_y);
        else add("ground", "Ground", false, "The start hangs " + count_of(lands - start_y, "cell", "cells") + " above the ground", start_x, start_y);
    }

    // reach
    const std::string jump = "a jump of " + std::to_string(physics.jump_cells_up) + " up and " + std::to_string(physics.jump_cells_across) + " across" + (physics.from_tuning ? "" : " (assumed: tuning.json gives none)");
    bool reached = false;
    if (!has_start || goals == 0) {
        add("reach", "Reach", false, !has_start ? "No start to set out from" : "No goal to reach", start_x, start_y);
    } else {
        int near_x = start_x, near_y = start_y, near = -1, left = 0, miss_x = goal_x, miss_y = goal_y;
        for (const auto& spot : things) {
            if (spot.what != "goal") continue;
            if (reach.touches(spot.x, spot.y)) reached = true;
            else if (left++ == 0) miss_x = spot.x, miss_y = spot.y;
        }
        if (reached) {
            add("reach", "Reach", true, (physics.topdown ? std::string("The goal is reached on foot") : "The goal is reached with " + jump) + (left > 0 ? "; " + count_of(left, "other goal is", "other goals are") + " not" : ""), goal_x, goal_y);
        } else {
            for (int y = 0; y < level.height; ++y) for (int x = 0; x < level.width; ++x) {
                if (!reach.stands(x, y)) continue;
                const int far = std::abs(x - miss_x) + std::abs(y - miss_y);
                if (near < 0 || far < near) near = far, near_x = x, near_y = y;
            }
            add("reach", "Reach", false, "The goal cannot be reached" + (physics.topdown ? std::string() : " with " + jump) + ": the player gets as far as " + place(near_x, near_y), near_x, near_y);
        }
    }

    // gaps
    if (physics.topdown) {
        add("gaps", "Gaps", true, "A top-down level has no gaps to jump");
    } else {
        const auto gaps = gaps_of(level, has_start ? &reach : nullptr);
        const Gap* widest = nullptr;
        const Gap* stops = nullptr;
        int on_route = 0;
        for (const auto& gap : gaps) {
            if (!gap.from_left && !gap.from_right) continue;
            ++on_route;
            if (!widest || gap.width > widest->width) widest = &gap;
            // Too wide, and the far side is not reached some other way.
            const bool crossed = has_start && gap.from_left && gap.from_right;
            if (gap.width > physics.jump_cells_across && !crossed && (!stops || gap.width > stops->width)) stops = &gap;
        }
        const std::string crosses = "the jump crosses " + std::to_string(physics.jump_cells_across);
        if (stops) add("gaps", "Gaps", false, "The gap at " + place(stops->x, stops->y) + " is " + count_of(stops->width, "cell", "cells") + " wide; " + crosses, stops->x, stops->y);
        else if (!widest) add("gaps", "Gaps", true, "No gaps on the way");
        else add("gaps", "Gaps", true, capital(count_of(on_route, "gap", "gaps")) + ", the widest " + count_of(widest->width, "cell", "cells") + " at " + place(widest->x, widest->y) + "; " + crosses, widest->x, widest->y);
    }

    // teaches
    if (!has_start) {
        add("teaches", "First screen", false, "No start, so no first screen");
    } else {
        const int way = goals > 0 && goal_x < start_x ? -1 : 1;
        const auto deadly_before = [&](int column, int& dx, int& dy) {
            for (int x = start_x; x != column; x += way) for (int y = 0; y < level.height; ++y) if (level.deadly(x, y)) {
                dx = x, dy = y;
                return true;
            }
            return false;
        };
        int at_x = -1, at_y = -1;           // the first obstacle
        bool kills = false, ends = false;   // it ends the try; the walk ended on something deadly
        std::string kind;
        if (physics.topdown) {
            for (int step = 1; step < kFirstScreen && at_x < 0; ++step) {
                const int x = start_x + way * step;
                if (x < 0 || x >= level.width) break;
                for (int y = 0; y < level.height && at_x < 0; ++y) {
                    const auto* thing = level.thing(level.at(x, y));
                    const bool border = x == 0 || y == 0 || x == level.width - 1 || y == level.height - 1;
                    if ((thing && thing->what != "start" && thing->what != "goal") || (level.solid(x, y) && !border)) at_x = x, at_y = y, kind = thing ? thing->what : "wall";
                }
            }
        } else {
            int x = start_x, y = fall(level, start_x, start_y, nullptr);
            if (y < 0) y = start_y;
            for (int step = 1; step < kFirstScreen; ++step) {
                const int next = x + way;
                if (next < 0 || next >= level.width) break;
                if (level.solid(next, y)) { at_x = next, at_y = y, kind = "step"; break; }
                if (level.deadly(next, y)) { at_x = next, at_y = y, ends = true; break; }
                if (standable(level, next, y)) { x = next; continue; }
                // No ground: a gap when there is ground again at this height within the jump, else a way down.
                bool again = false;
                for (int far = 2; far <= physics.jump_cells_across + 1 && !again; ++far) {
                    if (level.solid(next + way * (far - 1), y)) break;
                    again = standable(level, next + way * (far - 1), y);
                }
                const int lands = fall(level, next, y, nullptr);
                if (again || lands < 0) { at_x = next, at_y = y, kind = "gap", kills = lands < 0; break; }
                x = next, y = lands;
            }
        }
        int dx = -1, dy = -1;
        if (ends) add("teaches", "First screen", false, "A deadly tile at " + place(at_x, at_y) + " comes before anything teaches the player", at_x, at_y);
        else if (at_x < 0) add("teaches", "First screen", false, "The first " + std::to_string(kFirstScreen) + " columns from the start ask nothing of the player", start_x, start_y);
        else if (deadly_before(at_x, dx, dy)) add("teaches", "First screen", false, "A deadly tile at " + place(dx, dy) + " comes before the first " + kind + ", at column " + std::to_string(at_x + 1), dx, dy);
        else if (kills) add("teaches", "First screen", false, "The first gap, at column " + std::to_string(at_x + 1) + ", ends the try: teach the jump where a fall costs nothing", at_x, at_y);
        else add("teaches", "First screen", true, "The first " + kind + " comes at column " + std::to_string(at_x + 1) + ", with nothing deadly before it", at_x, at_y);
    }
    return out;
}

int level_checks_failing(const std::vector<LevelCheck>& checks) {
    return static_cast<int>(std::count_if(checks.begin(), checks.end(), [](const LevelCheck& check) { return !check.passes; }));
}

// ---- The data the game loads ---------------------------------------------------------------------

std::string level_json(const Level& level) {
    // Written by hand so that a row of the level is a line of the file.
    const auto layer = [&](const char* name, const auto& cell) {
        std::string out = std::string("    \"") + name + "\": [";
        for (int y = 0; y < level.height; ++y) {
            json row = json::array();
            for (int x = 0; x < level.width; ++x) row.push_back(cell(x, y));
            out += std::string(y ? "," : "") + "\n      " + row.dump();
        }
        return out + (level.height > 0 ? "\n    ]" : "]");
    };
    std::string out = "{\n";
    out += "  \"name\": " + json(level.name).dump() + ",\n";
    out += "  \"title\": " + json(level.title).dump() + ",\n";
    out += "  \"width\": " + std::to_string(level.width) + ",\n  \"height\": " + std::to_string(level.height) + ",\n  \"cell\": " + std::to_string(level.cell) + ",\n";
    out += "  \"layers\": {\n";
    out += layer("tiles", [&](int x, int y) { const auto* tile = level.tile(level.at(x, y)); return tile ? json(tile->name) : json(nullptr); }) + ",\n";
    out += layer("solid", [&](int x, int y) { return json(level.solid(x, y)); }) + ",\n";
    out += layer("deadly", [&](int x, int y) { return json(level.deadly(x, y)); }) + "\n  },\n";
    out += "  \"things\": [";
    const auto things = level_things(level);
    for (size_t i = 0; i < things.size(); ++i) {
        const auto& spot = things[i];
        const json thing = {{"name", spot.what}, {"x", spot.x * level.cell}, {"y", spot.y * level.cell}, {"col", spot.x}, {"row", spot.y}};
        out += std::string(i ? "," : "") + "\n    " + thing.dump();
    }
    out += things.empty() ? "]\n}\n" : "\n  ]\n}\n";
    return out;
}

std::string export_level(const Level& level) {
    if (level.file.empty()) return "The level has no file yet";
    if (level.width < 1 || level.height < 1) return "Nothing to pack: the level has no cells";
    try {
        auto data = level.file;
        write_file(data.replace_extension(".json"), level_json(level));
    } catch (const std::exception& error) {
        return error.what();
    }
    return {};
}

bool level_export_stale(const Level& level) {
    std::error_code error;
    auto data = level.file;
    data.replace_extension(".json");
    if (!fs::is_regular_file(data, error)) return true;
    return fs::last_write_time(data, error) < fs::last_write_time(level.file, error);
}

// ---- Bringing a Tiled map in ---------------------------------------------------------------------

namespace {

int whole_of(const json& object, const char* key, int otherwise) {
    if (!object.is_object() || !object.contains(key) || !object[key].is_number()) return otherwise;
    const double value = object[key].get<double>();
    return value < -1e9 || value > 1e9 ? otherwise : static_cast<int>(value);
}

std::string string_of(const json& object, const char* key) {
    return object.is_object() && object.contains(key) && object[key].is_string() ? object[key].get<std::string>() : std::string();
}

// A Tiled property that is set: true, or a number that is not 0.
bool property_set(const json& object, std::initializer_list<const char*> names) {
    if (!object.is_object() || !object.contains("properties") || !object["properties"].is_array()) return false;
    for (const auto& property : object["properties"]) {
        const auto name = lower(string_of(property, "name"));
        if (std::none_of(names.begin(), names.end(), [&](const char* one) { return name == one; }) || !property.contains("value")) continue;
        const auto& value = property["value"];
        if ((value.is_boolean() && value.get<bool>()) || (value.is_number() && value.get<double>() != 0)) return true;
    }
    return false;
}

} // namespace

LevelImport import_tiled_json(const std::string& title, const std::string& json_text) {
    LevelImport out;
    const auto map = json::parse(json_text, nullptr, false);
    if (!map.is_object() || !map.contains("layers") || !map["layers"].is_array()) {
        out.problem = "This is not a Tiled map: it has no layers";
        return out;
    }
    const auto orientation = string_of(map, "orientation");
    if (!orientation.empty() && orientation != "orthogonal") {
        out.problem = "The map is " + orientation + ": only orthogonal maps become levels";
        return out;
    }
    if (map.contains("infinite") && ((map["infinite"].is_boolean() && map["infinite"].get<bool>()) || (map["infinite"].is_number() && map["infinite"].get<double>() != 0))) {
        out.problem = "The map is infinite: give it a size in Tiled (Map, Map Properties) and save it again";
        return out;
    }
    const json* layer = nullptr;
    for (const auto& one : map["layers"]) if (string_of(one, "type") == "tilelayer") { layer = &one; break; }
    if (!layer) {
        out.problem = "The map has no tile layer";
        return out;
    }
    const int width = whole_of(*layer, "width", whole_of(map, "width", 0)), height = whole_of(*layer, "height", whole_of(map, "height", 0));
    if (width < 1 || height < 1 || width > kMaxSide || height > kMaxSide) {
        out.problem = "The map's size is not 1 to " + std::to_string(kMaxSide) + " cells a side";
        return out;
    }
    if (!layer->contains("data") || !(*layer)["data"].is_array()) {
        out.problem = "The tile layer's data is encoded: save the map with the CSV tile layer format";
        return out;
    }
    const auto& data = (*layer)["data"];
    const int tile_width = std::max(1, whole_of(map, "tilewidth", 16)), tile_height = std::max(1, whole_of(map, "tileheight", tile_width));

    // What the tilesets say of their tiles.
    std::map<std::uint32_t, std::pair<bool, bool>> said;   // gid → solid, deadly
    if (map.contains("tilesets") && map["tilesets"].is_array()) for (const auto& tileset : map["tilesets"]) {
        if (!tileset.is_object() || !tileset.contains("tiles") || !tileset["tiles"].is_array()) continue;
        const int first = whole_of(tileset, "firstgid", 1);
        for (const auto& tile : tileset["tiles"]) {
            const bool solid = property_set(tile, {"solid", "collides", "collide", "collision", "blocks", "wall"});
            const bool deadly = property_set(tile, {"deadly", "kills", "hazard", "lethal", "death"});
            if (solid || deadly) said[static_cast<std::uint32_t>(first + whole_of(tile, "id", 0))] = {solid, deadly};
        }
    }
    const auto layer_name = lower(string_of(*layer, "name"));
    bool layer_solid = property_set(*layer, {"solid", "collides", "collide", "collision", "blocks"});
    for (const char* hint : {"ground", "solid", "wall", "collision", "collide", "platform", "terrain"}) layer_solid = layer_solid || has(layer_name, hint);

    Level level;
    level.title = one_line(title).empty() ? (string_of(*layer, "name").empty() ? std::string("A level from Tiled") : one_line(string_of(*layer, "name"))) : one_line(title);
    level.width = width, level.height = height, level.cell = std::min(tile_width, kMaxSide);
    level.rows.assign(static_cast<size_t>(height), std::string(static_cast<size_t>(width), '.'));
    std::map<std::uint32_t, char> letters;
    std::map<std::uint32_t, bool> past;
    const size_t letter_count = std::string(kTileLetters).size();
    for (size_t i = 0; i < data.size() && i < static_cast<size_t>(width) * static_cast<size_t>(height); ++i) {
        if (!data[i].is_number()) continue;
        const double raw = data[i].get<double>();
        if (raw < 1 || raw > 4294967295.0) continue;
        // (the top bits say how the tile is turned, not which it is)
        const auto gid = static_cast<std::uint32_t>(raw) & 0x0FFFFFFFu;
        if (gid == 0) continue;
        auto found = letters.find(gid);
        if (found == letters.end()) {
            if (letters.size() >= letter_count) {
                if (!past[gid]) past[gid] = true, ++out.dropped;
                continue;
            }
            const char letter = kTileLetters[letters.size()];
            found = letters.emplace(gid, letter).first;
            LevelTile tile;
            tile.letter = letter, tile.name = "tile-" + std::to_string(gid);
            const auto known = said.find(gid);
            tile.solid = layer_solid || (known != said.end() && known->second.first);
            tile.deadly = known != said.end() && known->second.second;
            level.tiles.push_back(tile);
        }
        level.rows[i / static_cast<size_t>(width)][i % static_cast<size_t>(width)] = found->second;
        ++out.cells;
    }
    out.tiles = static_cast<int>(level.tiles.size());

    // The objects, by name: start, goal, and the others a digit each.
    std::map<std::string, char> thing_letters;
    int outside = 0, unnamed = 0, crowded = 0;
    for (const auto& group : map["layers"]) {
        if (string_of(group, "type") != "objectgroup" || !group.contains("objects") || !group["objects"].is_array()) continue;
        for (const auto& object : group["objects"]) {
            if (!object.is_object()) continue;
            auto name = string_of(object, "name");
            if (name.empty()) name = string_of(object, "type");
            if (name.empty()) name = string_of(object, "class");
            name = slug_of(name, "");
            if (name.empty()) { ++unnamed, ++out.dropped; continue; }
            const auto real = [&](const char* key) { return object.contains(key) && object[key].is_number() ? object[key].get<double>() : 0.0; };
            // A tile object hangs from its bottom left corner; the others are taken at their middle.
            double x = real("x") + real("width") / 2, y = real("y") + real("height") / 2;
            if (object.contains("gid")) y = real("y") - real("height") / 2;
            const int cx = static_cast<int>(std::floor(x / tile_width)), cy = static_cast<int>(std::floor(y / tile_height));
            if (!level.inside(cx, cy)) { ++outside, ++out.dropped; continue; }
            auto found = thing_letters.find(name);
            if (found == thing_letters.end()) {
                char letter = 0;
                if (name == "start") letter = '@';
                else if (name == "goal") letter = '*';
                else {
                    int others = 0;
                    for (const auto& [known, used] : thing_letters) if (used != '@' && used != '*') ++others;
                    if (others < 10) letter = static_cast<char>('0' + others);
                }
                if (!letter) { ++crowded, ++out.dropped; continue; }
                found = thing_letters.emplace(name, letter).first;
                level.things.push_back({letter, name});
            }
            level.rows[static_cast<size_t>(cy)][static_cast<size_t>(cx)] = found->second;
            ++out.things;
        }
    }

    const auto note = [&](const std::string& words) { out.notes += (out.notes.empty() ? "" : "\n") + words; };
    if (!level.tiles.empty() && std::none_of(level.tiles.begin(), level.tiles.end(), [](const LevelTile& tile) { return tile.solid; }))
        note("The map does not say which tiles block: add `solid` to their tile lines");
    if (!level.tiles.empty()) note("The tiles are named tile-<gid>: give each the name of the game's sprite or tile");
    if (!past.empty()) note(capital(count_of(static_cast<int>(past.size()), "tile", "tiles")) + " past the 52 letters a level has were left out");
    if (outside) note(capital(count_of(outside, "object lies", "objects lie")) + " outside the map and " + (outside == 1 ? "was" : "were") + " left out");
    if (unnamed) note(capital(count_of(unnamed, "object has", "objects have")) + " no name and " + (unnamed == 1 ? "was" : "were") + " left out");
    if (crowded) note(capital(count_of(crowded, "object", "objects")) + " past the ten kinds of thing an import letters " + (crowded == 1 ? "was" : "were") + " left out");
    if (!thing_letters.count("start")) note("No object is named start: place the start");
    if (!thing_letters.count("goal")) note("No object is named goal: place the goal");
    out.width = width, out.height = height;
    out.text = level_text(level);
    return out;
}

// ---- The playtest's marks ------------------------------------------------------------------------

std::vector<LevelMark> level_marks(const Level& level, const GhostRuns& runs) {
    std::vector<LevelMark> out;
    if (level.width < 1 || level.height < 1) return out;
    const double wide = runs.width > 0 ? runs.width : static_cast<double>(level.width) * level.cell;
    const double high = runs.height > 0 ? runs.height : static_cast<double>(level.height) * level.cell;
    if (wide <= 0 || high <= 0) return out;
    for (const auto& spot : runs.spots) {
        LevelMark mark;
        mark.x = std::clamp(static_cast<int>(std::floor(spot.x / wide * level.width)), 0, level.width - 1);
        mark.y = std::clamp(static_cast<int>(std::floor(spot.y / high * level.height)), 0, level.height - 1);
        mark.count = spot.count, mark.why = spot.why;
        const auto same = std::find_if(out.begin(), out.end(), [&](const LevelMark& one) { return one.x == mark.x && one.y == mark.y; });
        if (same == out.end()) {
            out.push_back(mark);
            continue;
        }
        // Two spots of one cell are one mark, said as the larger of them.
        if (mark.count > same->count) same->why = mark.why;
        same->count += mark.count;
    }
    std::stable_sort(out.begin(), out.end(), [](const LevelMark& a, const LevelMark& b) { return a.count > b.count; });
    return out;
}

// ---- The command ----------------------------------------------------------------------------------

const std::vector<LevelCommand>& level_commands() {
    static const std::vector<LevelCommand> commands = {
        {"build", "idea", "A level that teaches one thing"},
        {"fix", "check", "Repair what a check found"},
        {"teach", "verb", "A first screen that teaches before it tests"},
        {"gap", "", "Every gap fit to the jump"},
        {"import", "file", "Bring a Tiled map or a grid in"},
        {"critique", "level", "Read it as a level designer"},
    };
    return commands;
}

std::string level_command_prompt(const std::string& said, const LevelContext& context) {
    const auto all = trim(said);
    const auto space = all.find_first_of(" \t\n");
    auto command = lower(all.substr(0, space));
    auto rest = space == std::string::npos ? std::string() : trim(all.substr(space + 1));
    const bool named = std::any_of(level_commands().begin(), level_commands().end(), [&](const LevelCommand& one) { return command == one.name; });
    if (!named) command.clear(), rest = all;
    const std::string folder = (context.folder.empty() ? std::string("levels") : context.folder) + "/";
    const std::string open = context.level.empty() ? std::string() : folder + context.level + ".level";
    const std::string target = open.empty() ? std::string("the level the person means") : open;

    std::string ask;
    if (command == "build") ask = "Build a new level: " + (rest.empty() ? std::string("the one that teaches the next thing the player should learn") : rest) + ". Write it as a .level file in " + folder + ", its one idea in the first line, following teach, test, twist: the first screen shows the verb where a mistake costs nothing, the middle asks for it, the end turns it. Use the tiles and things the game has, and make every check pass.";
    else if (command == "fix") ask = "Fix " + target + (rest.empty() ? std::string(": every check that fails") : ": the " + rest + " check") + ". Change as few cells as the fix needs, and keep the level's idea.";
    else if (command == "teach") ask = "Rework the first screen of " + target + " so that it teaches " + (rest.empty() ? std::string("the verb") : rest) + " before it tests it: the first obstacle within 20 columns of the start, nothing deadly before it, and a mistake there costs nothing. Leave the rest of the level as it is.";
    else if (command == "gap") ask = "Go over the gaps of " + target + (rest.empty() ? std::string() : " (" + rest + ")") + ": each one crossed by the jump tuning.json gives, the easy ones first and the widest kept for where the level tests. Move the ground, not the jump: the feel dial is not yours to turn.";
    else if (command == "import") ask = "Bring " + (rest.empty() ? std::string("the map the person means") : rest) + " in as a .level file in " + folder + ": one letter a tile, each named for the game's sprite or tile, `solid` and `deadly` said where they hold, the start and the goal placed. Stellar imports a Tiled map (.json, .tmj) itself; any other grid is yours to write as text.";
    else if (command == "critique") ask = "Critique " + (rest.empty() ? target : rest) + " as a level designer: what it teaches and where, the pacing between rest and test, where the eye is led, where a new player would be lost or bored. Change nothing; end with the three changes worth making.";
    else ask = (open.empty() ? std::string("For the game's levels: ") : "For " + open + ": ") + rest;

    std::string out = "Hand this to the level-designer agent of this studio, one of this workspace's agents (if it is not there, do the work yourself with its craft). " + ask;
    if (!context.level.empty()) {
        out += "\n\nThe Levels room has " + open + " open";
        if (context.x >= 0 && context.y >= 0) out += ", at the cell of " + place(context.x, context.y) + " (counted from 1 at the top left)";
        out += ".";
    }
    if (!context.problem.empty()) out += "\nThe playtest's problem there:\n" + trim(context.problem);
    if (!context.failing.empty()) out += "\nChecks that fail now:\n" + context.failing;
    out += "\nLevels are .level text files under " + folder + ": a first line `# the level's one idea`, `size COLUMNS ROWS`, `cell PIXELS`, "
           "a line `tile LETTER name [solid] [deadly]` for each tile and `thing LETTER what` for each thing (start, goal, or a sprite's name), "
           "then `rows` and the level, one letter a cell with . for nothing, every row as wide as the size says. "
           "One start, a goal at least. Stellar checks the level with the jump of tuning.json and packs the <name>.json the game loads itself: do not write that file.";
    return out;
}

} // namespace stellar
