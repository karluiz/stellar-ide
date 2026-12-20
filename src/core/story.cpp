#include "story.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <deque>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace stellar {
namespace fs = std::filesystem;
using json = nlohmann::ordered_json;

namespace {

constexpr size_t kMaxScenes = 300;
constexpr int kShortWords = 14;         // a `short` speaker's line, at most
constexpr int kWordsAMinute = 200;
constexpr size_t kMaxCodeFiles = 400;

std::string lower(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string trim(std::string text) {
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n')) text.pop_back();
    const auto first = text.find_first_not_of(" \t");
    return first == std::string::npos ? std::string() : text.substr(first);
}

int words_in(const std::string& text) {
    int count = 0;
    std::istringstream in(text);
    for (std::string word; in >> word;) ++count;
    return count;
}

std::string capital(std::string text) {
    if (!text.empty()) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    return text;
}

std::string count_of(size_t count, const char* one, const char* many) { return std::to_string(count) + " " + (count == 1 ? one : many); }

std::string short_number(double value) {
    std::ostringstream out;
    out << std::round(value * 10) / 10;
    return out.str();
}

// "a, b and c"; past `most`, "a, b and 3 more".
std::string listed(const std::vector<std::string>& names, size_t most = 4) {
    std::string out;
    const size_t shown = names.size() > most ? most - 1 : names.size();
    for (size_t i = 0; i < shown; ++i) {
        if (i > 0) out += i + 1 == shown && shown == names.size() ? " and " : ", ";
        out += names[i];
    }
    if (shown < names.size()) out += " and " + std::to_string(names.size() - shown) + " more";
    return out;
}

std::string slug_of(const std::string& title, const char* otherwise) {
    std::string slug;
    for (const char c : title) {
        if (std::isalnum(static_cast<unsigned char>(c))) slug += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        else if (!slug.empty() && slug.back() != '-') slug += '-';
    }
    while (!slug.empty() && slug.back() == '-') slug.pop_back();
    if (slug.size() > 40) slug.resize(40);
    while (!slug.empty() && slug.back() == '-') slug.pop_back();
    if (slug.empty()) slug = otherwise;
    if (slug == "end") slug = "the-end";   // (`end` is where a story stops, never a scene)
    return slug;
}

bool read_all(const fs::path& file, std::string& text) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::ostringstream all;
    all << in.rdbuf();
    text = all.str();
    return true;
}

// The first word of what follows `->`.
std::string target_of(const std::string& rest) {
    std::istringstream in(rest);
    std::string word;
    in >> word;
    return word;
}

void put_line(std::string& out, const StoryLine& line, const char* indent) {
    out += indent;
    out += line.speaker + ": " + line.words + "\n";
}

int lines_words(const std::vector<StoryLine>& lines) {
    int count = 0;
    for (const auto& line : lines) count += words_in(line.words);
    return count;
}

// Where a scene goes, in the order it says so: each choice that leads somewhere, then the fall-through.
struct Way { std::string to, label; int beat = -1; };
std::vector<Way> ways_of(const StoryScene& scene) {
    std::vector<Way> out;
    for (size_t b = 0; b < scene.beats.size(); ++b) {
        const auto& beat = scene.beats[b];
        if (beat.kind == StoryBeatKind::Choice && !beat.choice.leads.empty()) out.push_back({beat.choice.leads, beat.choice.label, static_cast<int>(b)});
    }
    if (!scene.next.empty()) out.push_back({scene.next, "", -1});
    return out;
}

// The scenes by id (the first of a name wins), as indices.
std::map<std::string, size_t> index_of(const Story& story) {
    std::map<std::string, size_t> out;
    for (size_t i = 0; i < story.scenes.size(); ++i) out.emplace(story.scenes[i].id, i);
    return out;
}

// Every scene the start reaches, and whether `end` is among what it reaches.
std::set<std::string> reached_from_start(const Story& story, bool& ends) {
    std::set<std::string> seen;
    ends = false;
    const auto* first = story.start();
    if (!first) return seen;
    std::deque<const StoryScene*> queue{first};
    seen.insert(first->id);
    while (!queue.empty()) {
        const auto* scene = queue.front();
        queue.pop_front();
        for (const auto& way : ways_of(*scene)) {
            if (way.to == "end") { ends = true; continue; }
            const auto* next = story.scene(way.to);
            if (next && seen.insert(next->id).second) queue.push_back(next);
        }
    }
    return seen;
}

// "'" for the typographic apostrophe too, in lower case.
std::string plain(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text.compare(i, 3, "\xE2\x80\x99") == 0) out += '\'', i += 2;
        else out += static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
    }
    return out;
}

bool letter(char c) { return std::isalpha(static_cast<unsigned char>(c)) || (static_cast<unsigned char>(c) & 0x80); }

// `word` in `text` with no letter on either side of it.
bool has_word(const std::string& text, const std::string& word) {
    if (word.empty()) return false;
    for (auto at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) {
        const bool before = at == 0 || !letter(text[at - 1]);
        const bool after = at + word.size() >= text.size() || !letter(text[at + word.size()]);
        if (before && after) return true;
    }
    return false;
}

// The first contraction of a line ("don't", "i'm", "it's"), "" when it has none. A possessive is not one.
std::string contraction_in(const std::string& said) {
    const auto text = plain(said);
    for (size_t at = text.find('\''); at != std::string::npos; at = text.find('\'', at + 1)) {
        if (at == 0 || !letter(text[at - 1])) continue;
        size_t from = at, to = at + 1;
        while (from > 0 && letter(text[from - 1])) --from;
        while (to < text.size() && letter(text[to])) ++to;
        const auto head = text.substr(from, at - from), tail = text.substr(at + 1, to - at - 1);
        bool is = false;
        if (tail == "t") is = head.back() == 'n';
        else if (tail == "m" || tail == "re" || tail == "ve" || tail == "ll" || tail == "d") is = true;
        else if (tail == "s") for (const char* one : {"it", "that", "what", "he", "she", "there", "here", "let", "who", "where"}) is = is || head == one;
        if (is) return text.substr(from, to - from);
    }
    return {};
}

// What follows each "never says" of a sheet, up to the next comma, semicolon, full stop or line.
std::vector<std::string> never_said(const std::string& speaks) {
    std::vector<std::string> out;
    const std::string key = "never says";
    for (auto at = speaks.find(key); at != std::string::npos; at = speaks.find(key, at + 1)) {
        const auto from = at + key.size();
        auto to = speaks.find_first_of(",;.\n", from);
        if (to == std::string::npos) to = speaks.size();
        auto word = trim(speaks.substr(from, to - from));
        while (!word.empty() && (word.front() == '"' || word.front() == '\'' || word.front() == '`')) word.erase(0, 1);
        while (!word.empty() && (word.back() == '"' || word.back() == '\'' || word.back() == '`')) word.pop_back();
        word = trim(word);
        if (!word.empty()) out.push_back(word);
    }
    return out;
}

// A quoted text that reads as a sentence for a player: four words or more, begins with a letter, and
// is made of words and plain punctuation (no path, no markup, no code).
bool reads_as_sentence(const std::string& text) {
    if (text.size() < 12 || text.size() > 400 || !std::isalpha(static_cast<unsigned char>(text[0]))) return false;
    if (text.find_first_of("{}<>=;/\\_$#@|[]()^~*+&%") != std::string::npos) return false;
    if (text.find("  ") != std::string::npos) return false;
    int words = 0, plain_words = 0;
    std::istringstream in(text);
    for (std::string word; in >> word;) {
        ++words;
        if (std::isalpha(static_cast<unsigned char>(word[0])) || (static_cast<unsigned char>(word[0]) & 0x80)) ++plain_words;
    }
    return words >= 4 && plain_words * 4 >= words * 3;
}

bool code_file(const fs::path& file) {
    const auto extension = lower(file.extension().string());
    return extension == ".js" || extension == ".ts" || extension == ".gd" || extension == ".cs";
}

// The words of a scene on the way through it: what is said outside the choices, and every choice's label.
int through_words(const StoryScene& scene) {
    int count = 0;
    for (const auto& beat : scene.beats) count += beat.kind == StoryBeatKind::Line ? words_in(beat.line.words) : words_in(beat.choice.label);
    return count;
}

struct LongestWalk {
    const Story& story;
    const std::map<std::string, size_t>& index;
    std::vector<bool> on;
    int best = 0;
    int steps = 0;

    void from(size_t at, int before) {
        if (++steps > 200000) return;   // (a story this tangled is measured as far as this goes)
        const auto& scene = story.scenes[at];
        const int through = through_words(scene);
        int longest_choice = 0, longest_open = 0;   // of all the choices; of those that fall through
        for (const auto& beat : scene.beats) {
            if (beat.kind != StoryBeatKind::Choice) continue;
            const int words = lines_words(beat.choice.lines);
            longest_choice = std::max(longest_choice, words);
            if (beat.choice.leads.empty()) longest_open = std::max(longest_open, words);
        }
        best = std::max(best, before + through + longest_choice);
        on[at] = true;
        const auto go = [&](const std::string& to, int more) {
            const auto found = index.find(to);
            if (found != index.end() && !on[found->second]) from(found->second, before + through + more);
        };
        for (const auto& beat : scene.beats)
            if (beat.kind == StoryBeatKind::Choice && !beat.choice.leads.empty()) go(beat.choice.leads, lines_words(beat.choice.lines));
        if (!scene.next.empty()) go(scene.next, longest_open);
        on[at] = false;
    }
};

json line_json(const StoryLine& line) { return {{"speaker", line.speaker}, {"words", line.words}}; }

} // namespace

// ---- The scene as text ----------------------------------------------------------------------------

int StoryScene::line_count() const {
    int count = 0;
    for (const auto& beat : beats) count += beat.kind == StoryBeatKind::Line ? 1 : static_cast<int>(beat.choice.lines.size());
    return count;
}

int StoryScene::choice_count() const {
    return static_cast<int>(std::count_if(beats.begin(), beats.end(), [](const StoryBeat& beat) { return beat.kind == StoryBeatKind::Choice; }));
}

fs::path story_folder(const fs::path& root) {
    std::error_code error;
    for (const char* place : {"story", "public/story", "src/story", "data/story"})
        if (fs::is_directory(root / place, error)) return root / place;
    return root / "story";
}

std::vector<fs::path> story_files(const fs::path& root) {
    std::vector<fs::path> out;
    std::error_code error;
    const auto folder = story_folder(root);
    if (!fs::is_directory(folder, error)) return out;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        if (it->path().extension() == ".story" && it->is_regular_file(error)) out.push_back(it->path());
    std::sort(out.begin(), out.end());
    if (out.size() > kMaxScenes) out.resize(kMaxScenes);
    return out;
}

StoryScene parse_story(const std::string& text, const std::string& name) {
    StoryScene scene;
    scene.id = name;
    bool titled = false, in_choice = false;
    int number_of_line = 0;
    const auto problem = [&](const std::string& words) { if (scene.problems.size() < 12) scene.problems.push_back("line " + std::to_string(number_of_line) + ": " + words); };

    std::istringstream in(text);
    for (std::string raw; std::getline(in, raw);) {
        ++number_of_line;
        const bool indented = !raw.empty() && (raw[0] == ' ' || raw[0] == '\t');
        const auto line = trim(raw);
        if (line.empty()) continue;

        if (line[0] == '#') {
            if (!titled) scene.title = trim(line.substr(1)), titled = true;
            continue;
        }
        if (line.rfind("->", 0) == 0) {
            const auto target = target_of(line.substr(2));
            if (target.empty()) { problem("-> names no scene (a scene's id, or end)"); continue; }
            if (indented && in_choice) {
                auto& choice = scene.beats.back().choice;
                if (!choice.leads.empty()) problem("the choice \"" + choice.label + "\" already leads to " + choice.leads);
                else choice.leads = target;
            } else {
                if (indented) problem("an indented -> belongs under a choice; read as the scene's own");
                if (!scene.next.empty()) problem("the scene already goes to " + scene.next);
                else scene.next = target;
                in_choice = false;
            }
            continue;
        }
        if (line[0] == '?') {
            StoryBeat beat;
            beat.kind = StoryBeatKind::Choice;
            beat.choice.label = trim(line.substr(1));
            beat.at = number_of_line;
            if (beat.choice.label.empty()) problem("a choice with no words");
            scene.beats.push_back(beat);
            in_choice = true;
            continue;
        }
        const auto colon = line.find(':');
        if (colon == std::string::npos) {
            const auto space = line.find_first_of(" \t");
            const auto word = line.substr(0, space);
            const auto rest = space == std::string::npos ? std::string() : trim(line.substr(space + 1));
            if (word == "start" && rest.empty()) scene.start = true;
            else if (word == "scene" && !rest.empty()) {
                scene.id = target_of(rest), scene.id_said = true;
                if (scene.id == "end") problem("end is where a story stops: a scene cannot be named so");
            }
            else problem("\"" + (line.size() > 40 ? line.substr(0, 40) + "…" : line) + "\" is not a line (who speaks, a colon, the words), a choice (?) or a way out (->)");
            continue;
        }
        StoryLine said{trim(line.substr(0, colon)), trim(line.substr(colon + 1))};
        if (said.words.empty()) { problem(said.speaker.empty() ? std::string("a line with no words") : said.speaker + " says nothing"); continue; }
        if (said.speaker.size() > 40) problem("the speaker's name is over 40 letters: is the colon in the words?");
        if (indented && in_choice) scene.beats.back().choice.lines.push_back(said);
        else {
            if (!scene.next.empty()) problem("a line after the scene's ->: nobody reads it");
            StoryBeat beat;
            beat.line = said;
            beat.at = number_of_line;
            scene.beats.push_back(beat);
            in_choice = false;
        }
    }
    if (scene.title.empty()) scene.title = scene.id;
    return scene;
}

StoryScene read_story(const fs::path& file) {
    std::string text;
    const bool read = read_all(file, text);
    auto scene = parse_story(read ? text : std::string(), file.stem().string());
    scene.file = file;
    if (!read) scene.problems.push_back("The file cannot be read");
    return scene;
}

std::string story_text(const StoryScene& scene) {
    std::string out;
    if (!scene.title.empty() && scene.title != scene.id) out += "# " + scene.title + "\n";
    if (scene.id_said || (!scene.file.empty() && scene.file.stem().string() != scene.id)) out += "scene " + scene.id + "\n";
    if (scene.start) out += "start\n";
    bool was_choice = false;
    for (size_t b = 0; b < scene.beats.size(); ++b) {
        const auto& beat = scene.beats[b];
        const bool choice = beat.kind == StoryBeatKind::Choice;
        if (!out.empty() && (b == 0 || choice != was_choice)) out += "\n";   // (the header, the talk and the choices stand apart)
        if (choice) {
            out += "? " + beat.choice.label + "\n";
            for (const auto& line : beat.choice.lines) put_line(out, line, "  ");
            if (!beat.choice.leads.empty()) out += "  -> " + beat.choice.leads + "\n";
        } else put_line(out, beat.line, "");
        was_choice = choice;
    }
    if (!scene.next.empty()) out += std::string(out.empty() ? "" : "\n") + "-> " + scene.next + "\n";
    return out;
}

std::string new_story_text(const std::string& title) {
    const auto name = trim(title).empty() ? std::string("A new scene") : trim(title);
    return "# " + name + "\nscene " + slug_of(name, "scene") + "\n\n: What the player sees first.\n\n-> end\n";
}

std::string story_file_name(const fs::path& root, const std::string& title) {
    const auto slug = slug_of(title, "scene");
    const auto folder = story_folder(root);
    std::error_code error;
    auto name = slug;
    for (int n = 2; fs::exists(folder / (name + ".story"), error) && n < 1000; ++n) name = slug + "-" + std::to_string(n);
    return name;
}

// ---- Characters -----------------------------------------------------------------------------------

std::vector<StoryCharacter> read_characters(const fs::path& root, std::string* problem) {
    std::vector<StoryCharacter> out;
    if (problem) problem->clear();
    const auto file = story_folder(root) / "characters.json";
    std::error_code error;
    if (!fs::exists(file, error)) return out;
    std::string text;
    if (!read_all(file, text)) { if (problem) *problem = "characters.json cannot be read"; return out; }
    const auto parsed = json::parse(text, nullptr, false);
    const json* list = parsed.is_array() ? &parsed : parsed.is_object() && parsed.contains("characters") && parsed["characters"].is_array() ? &parsed["characters"] : nullptr;
    if (!list) { if (problem) *problem = "characters.json is not a list of sheets"; return out; }
    const auto word = [](const json& one, const char* key) { return one.contains(key) && one[key].is_string() ? one[key].get<std::string>() : std::string(); };
    for (const auto& one : *list) {
        if (!one.is_object()) continue;
        StoryCharacter character{trim(word(one, "name")), word(one, "wants"), word(one, "speaks"), word(one, "sprite")};
        if (character.name.empty()) { if (problem && problem->empty()) *problem = "characters.json has a sheet with no name"; continue; }
        out.push_back(character);
    }
    return out;
}

std::string characters_json(const std::vector<StoryCharacter>& characters) {
    json list = json::array();
    for (const auto& one : characters) list.push_back({{"name", one.name}, {"wants", one.wants}, {"speaks", one.speaks}, {"sprite", one.sprite}});
    return list.dump(2, ' ', false, json::error_handler_t::replace) + "\n";
}

std::vector<std::string> story_voice_breaks(const StoryCharacter& character, const std::string& words) {
    std::vector<std::string> out;
    const auto speaks = plain(character.speaks), said = plain(words);
    if (has_word(speaks, "short")) {
        const int count = words_in(words);
        if (count > kShortWords) out.push_back("speaks short (" + std::to_string(kShortWords) + " words at most) and this line has " + std::to_string(count));
    }
    if (has_word(speaks, "no questions") && said.find('?') != std::string::npos) out.push_back("asks no questions and this line asks one");
    if (has_word(speaks, "formal")) {
        const auto found = contraction_in(words);
        if (!found.empty()) out.push_back("is formal and says \"" + found + "\"");
    }
    for (const auto& word : never_said(speaks)) if (has_word(said, word)) out.push_back("never says \"" + word + "\" and says it");
    return out;
}

// ---- The whole story ------------------------------------------------------------------------------

const StoryScene* Story::scene(const std::string& id) const {
    for (const auto& one : scenes) if (one.id == id) return &one;
    return nullptr;
}

const StoryScene* Story::start() const {
    for (const auto& one : scenes) if (one.start) return &one;
    return nullptr;
}

const StoryCharacter* Story::character(const std::string& name) const {
    const auto wanted = lower(trim(name));
    for (const auto& one : characters) if (lower(one.name) == wanted) return &one;
    return nullptr;
}

Story read_whole_story(const fs::path& root) {
    Story story;
    story.root = root;
    story.folder = story_folder(root);
    for (const auto& file : story_files(root)) story.scenes.push_back(read_story(file));
    story.characters = read_characters(root, &story.characters_problem);
    return story;
}

std::vector<std::string> story_speakers_without_sheet(const Story& story) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    const auto meet = [&](const StoryLine& line) {
        if (line.speaker.empty() || story.character(line.speaker)) return;
        if (seen.insert(lower(line.speaker)).second) out.push_back(line.speaker);
    };
    for (const auto& scene : story.scenes) for (const auto& beat : scene.beats) {
        if (beat.kind == StoryBeatKind::Line) meet(beat.line);
        else for (const auto& line : beat.choice.lines) meet(line);
    }
    return out;
}

const StoryNode* StoryGraph::node(const std::string& id) const {
    for (const auto& one : nodes) if (one.id == id) return &one;
    return nullptr;
}

StoryGraph story_graph(const Story& story) {
    StoryGraph graph;
    const auto index = index_of(story);
    bool ends = false;
    const auto reached = reached_from_start(story, ends);

    bool any_end = false;
    for (const auto& scene : story.scenes) {
        StoryNode node;
        node.id = scene.id, node.title = scene.title;
        node.words = story_word_count(scene), node.lines = scene.line_count();
        node.start = &scene == story.start();
        node.reachable = reached.count(scene.id) > 0;
        node.column = -1;
        graph.nodes.push_back(node);
        if (index.at(scene.id) != graph.nodes.size() - 1) continue;   // (a second scene of the same id: drawn, with no ways of its own)
        for (const auto& way : ways_of(scene)) {
            StoryEdge edge{scene.id, way.to, way.label, way.beat, false};
            edge.broken = way.to != "end" && !index.count(way.to);
            any_end = any_end || way.to == "end";
            graph.edges.push_back(edge);
        }
    }

    // Columns: breadth first from the start, then from each scene nothing has reached yet.
    std::vector<int> rows_of;   // how many nodes a column holds so far
    const auto place = [&](size_t at, int column) {
        if (static_cast<int>(rows_of.size()) <= column) rows_of.resize(static_cast<size_t>(column) + 1, 0);
        graph.nodes[at].column = column, graph.nodes[at].row = rows_of[static_cast<size_t>(column)]++;
    };
    const auto walk = [&](size_t root) {
        std::deque<size_t> queue{root};
        place(root, 0);
        while (!queue.empty()) {
            const auto at = queue.front();
            queue.pop_front();
            if (index.at(story.scenes[at].id) != at) continue;
            for (const auto& way : ways_of(story.scenes[at])) {
                const auto found = index.find(way.to);
                if (found == index.end() || graph.nodes[found->second].column >= 0) continue;
                place(found->second, graph.nodes[at].column + 1);
                queue.push_back(found->second);
            }
        }
    };
    if (const auto* first = story.start()) walk(static_cast<size_t>(first - story.scenes.data()));
    for (size_t i = 0; i < graph.nodes.size(); ++i) if (graph.nodes[i].column < 0) walk(i);

    if (any_end) {
        StoryNode node;
        node.id = "end", node.title = "End", node.end = true, node.reachable = ends;
        node.column = static_cast<int>(rows_of.size()), node.row = 0;
        rows_of.push_back(1);
        graph.nodes.push_back(node);
    }
    graph.columns = static_cast<int>(rows_of.size());
    for (const int rows : rows_of) graph.rows = std::max(graph.rows, rows);
    return graph;
}

// ---- Words and time -------------------------------------------------------------------------------

int story_word_count(const StoryScene& scene) {
    int count = through_words(scene);
    for (const auto& beat : scene.beats) if (beat.kind == StoryBeatKind::Choice) count += lines_words(beat.choice.lines);
    return count;
}

int story_word_count(const Story& story) {
    int count = 0;
    for (const auto& scene : story.scenes) count += story_word_count(scene);
    return count;
}

double story_reading_minutes(int words) { return words <= 0 ? 0.0 : static_cast<double>(words) / kWordsAMinute; }

int story_longest_words(const Story& story) {
    if (story.scenes.empty()) return 0;
    const auto index = index_of(story);
    LongestWalk walk{story, index, std::vector<bool>(story.scenes.size(), false)};
    const auto* first = story.start();
    walk.from(first ? index.at(first->id) : 0, 0);
    return walk.best;
}

// ---- Strings still in the code --------------------------------------------------------------------

StoryStrings story_strings_in_code(const fs::path& root) {
    StoryStrings out;
    out.scanned = true;
    std::error_code error;
    const auto source = root / "src";
    if (!fs::is_directory(source, error)) return out;
    const auto own = story_folder(root);
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(source, fs::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error)) {
        const auto name = it->path().filename().string();
        if (it->is_directory(error)) {
            if (name == "node_modules" || name == "vendor" || name == "lib" || (!name.empty() && name[0] == '.') || it->path() == own) it.disable_recursion_pending();
            continue;
        }
        if (code_file(it->path()) && it->is_regular_file(error)) files.push_back(it->path());
        if (files.size() >= kMaxCodeFiles * 4) break;
    }
    std::sort(files.begin(), files.end());
    if (files.size() > kMaxCodeFiles) files.resize(kMaxCodeFiles);

    for (const auto& file : files) {
        if (fs::file_size(file, error) > 512 * 1024 || error) { error.clear(); continue; }
        std::string text;
        if (!read_all(file, text)) continue;
        std::istringstream in(text);
        int number_of_line = 0;
        for (std::string raw; std::getline(in, raw);) {
            ++number_of_line;
            const auto line = trim(raw);
            if (line.empty() || line.rfind("//", 0) == 0 || line[0] == '#' || line[0] == '*' || line.rfind("/*", 0) == 0) continue;
            bool skip = false;
            for (const char* word : {"import ", "require(", "console.", "print(", "printerr(", "push_error(", "push_warning(", "Debug.Log", "throw ", "Error(", "Exception(", "assert"})
                skip = skip || line.find(word) != std::string::npos;
            if (skip) continue;
            for (size_t at = 0; at < line.size(); ++at) {
                const char quote = line[at];
                if (quote != '"' && quote != '\'' && quote != '`') continue;
                size_t close = at + 1;
                while (close < line.size() && line[close] != quote) close += line[close] == '\\' ? 2 : 1;
                if (close >= line.size()) break;
                const auto said = line.substr(at + 1, close - at - 1);
                if (reads_as_sentence(said)) {
                    ++out.count;
                    if (out.examples.size() < 5) out.examples.push_back(fs::relative(file, root, error).generic_string() + ":" + std::to_string(number_of_line) + ": " + said);
                }
                at = close;
            }
        }
    }
    return out;
}

// ---- Checks ---------------------------------------------------------------------------------------

std::vector<StoryCheck> check_story(const Story& story, double session_minutes, const StoryStrings& strings) {
    std::vector<StoryCheck> out;
    const auto index = index_of(story);
    bool ends = false;
    const auto reached = reached_from_start(story, ends);
    const auto add = [&](const char* id, const char* title) -> StoryCheck& {
        out.push_back({});
        out.back().id = id, out.back().title = title;
        return out.back();
    };
    const auto fail = [](StoryCheck& check, const std::string& words, const std::string& scene = {}, int beat = -1) {
        if (!check.passes) return;   // (the first thing wrong is the one said)
        check.passes = false, check.words = capital(words), check.scene = scene, check.beat = beat;
    };

    {   // Every file reads.
        auto& check = add("text", "Text");
        size_t wrong = 0;
        for (const auto& scene : story.scenes) wrong += scene.problems.size();
        for (const auto& scene : story.scenes) {
            if (scene.problems.empty()) continue;
            const auto name = scene.file.empty() ? scene.id : scene.file.filename().string();
            fail(check, name + ", " + scene.problems.front() + (wrong > 1 ? " (and " + std::to_string(wrong - 1) + " more)" : ""), scene.id);
        }
        for (size_t i = 0; i < story.scenes.size(); ++i)
            if (index.at(story.scenes[i].id) != i) fail(check, "two files are the scene " + story.scenes[i].id, story.scenes[i].id);
        if (!story.characters_problem.empty()) fail(check, story.characters_problem);
        if (check.passes) check.words = story.scenes.empty() ? "No scenes yet" : capital(count_of(story.scenes.size(), "scene reads", "scenes read"));
    }
    {   // Exactly one scene says start.
        auto& check = add("start", "Start");
        std::vector<std::string> starts;
        for (const auto& scene : story.scenes) if (scene.start) starts.push_back(scene.id);
        if (starts.empty()) fail(check, story.scenes.empty() ? "no scene to start from" : "no scene says start", story.scenes.empty() ? "" : story.scenes.front().id);
        else if (starts.size() > 1) fail(check, count_of(starts.size(), "scene says", "scenes say") + " start: " + listed(starts), starts[1]);
        else check.words = "The story starts at " + starts.front(), check.scene = starts.front();
    }
    {   // Every scene can be reached.
        auto& check = add("reach", "Reach");
        std::vector<std::string> lost;
        for (const auto& scene : story.scenes) if (!reached.count(scene.id)) lost.push_back(scene.id);
        if (!story.start()) fail(check, "nothing can be reached: no scene says start");
        else if (!lost.empty()) fail(check, "nobody can reach " + listed(lost), lost.front());
        else check.words = "Every scene can be reached";
    }
    {   // Every way out leads somewhere.
        auto& check = add("leads", "Leads");
        std::vector<std::string> wrong;
        std::string scene_of;
        int beat_of = -1;
        const auto name = [&](const std::string& words, const std::string& scene, int beat) {
            if (wrong.empty()) scene_of = scene, beat_of = beat;
            wrong.push_back(words);
        };
        for (size_t i = 0; i < story.scenes.size(); ++i) {
            const auto& scene = story.scenes[i];
            if (index.at(scene.id) != i) continue;
            const auto ways = ways_of(scene);
            for (const auto& way : ways)
                if (way.to != "end" && !index.count(way.to)) name(scene.id + " -> " + way.to + " (no such scene)", scene.id, way.beat);
            if (ways.empty()) { name(scene.id + " has no way out", scene.id, -1); continue; }
            if (!scene.next.empty()) continue;
            for (size_t b = 0; b < scene.beats.size(); ++b)
                if (scene.beats[b].kind == StoryBeatKind::Choice && scene.beats[b].choice.leads.empty())
                    name("\"" + scene.beats[b].choice.label + "\" in " + scene.id + " leads nowhere", scene.id, static_cast<int>(b));
        }
        if (!wrong.empty()) fail(check, listed(wrong, 3), scene_of, beat_of);
        else check.words = "Every choice and scene leads somewhere";
    }
    {   // The story can end.
        auto& check = add("ending", "Ending");
        if (!story.start()) fail(check, "no way to an end: no scene says start");
        else if (!ends) fail(check, "no way from " + story.start()->id + " reaches end", story.start()->id);
        else check.words = "The story can end";
    }
    {   // Every speaker has a sheet, and keeps to it.
        auto& check = add("voices", "Voices");
        const auto without = story_speakers_without_sheet(story);
        int said = 0;
        std::vector<std::string> breaks;
        std::string scene_of;
        int beat_of = -1;
        for (const auto& scene : story.scenes) for (size_t b = 0; b < scene.beats.size(); ++b) {
            const auto& beat = scene.beats[b];
            const auto hear = [&](const StoryLine& line) {
                if (line.speaker.empty()) return;
                ++said;
                const auto* sheet = story.character(line.speaker);
                if (!sheet) return;
                for (const auto& one : story_voice_breaks(*sheet, line.words)) {
                    if (breaks.empty()) scene_of = scene.id, beat_of = static_cast<int>(b);
                    breaks.push_back(sheet->name + " " + one + " (" + scene.id + ")");
                }
            };
            if (beat.kind == StoryBeatKind::Line) hear(beat.line);
            else for (const auto& line : beat.choice.lines) hear(line);
        }
        if (!breaks.empty()) fail(check, listed(breaks, 3), scene_of, beat_of);
        if (!without.empty()) {
            std::string scene_id;
            int at = -1;
            for (const auto& scene : story.scenes) {
                for (size_t b = 0; b < scene.beats.size() && at < 0; ++b) {
                    const auto& beat = scene.beats[b];
                    bool here = beat.kind == StoryBeatKind::Line && lower(beat.line.speaker) == lower(without.front());
                    if (beat.kind == StoryBeatKind::Choice) for (const auto& line : beat.choice.lines) here = here || lower(line.speaker) == lower(without.front());
                    if (here) scene_id = scene.id, at = static_cast<int>(b);
                }
                if (at >= 0) break;
            }
            fail(check, listed(without) + (without.size() == 1 ? " has" : " have") + " no character sheet", scene_id, at);
        }
        if (check.passes) check.words = said == 0 ? "Nobody speaks yet" : capital(count_of(story.characters.size(), "character keeps", "characters keep")) + " to the sheet";
    }
    {   // The longest way through fits the session.
        auto& check = add("length", "Length");
        const double minutes = story_reading_minutes(story_longest_words(story));
        const auto reads = short_number(minutes) + (short_number(minutes) == "1" ? " minute" : " minutes");
        if (session_minutes <= 0) check.words = "The longest way through reads in " + reads + " (the Bible promises no session length)";
        else if (minutes > session_minutes) fail(check, "the longest way through reads in " + reads + ": over the session of " + short_number(session_minutes), story.start() ? story.start()->id : std::string());
        else check.words = "The longest way through reads in " + reads + " of a session of " + short_number(session_minutes);
    }
    {   // The words are in story files, not in the code.
        auto& check = add("strings", "Strings");
        const int lines = [&] { int count = 0; for (const auto& scene : story.scenes) count += scene.line_count(); return count; }();
        if (lines == 0) fail(check, "no line is in a story file yet");
        if (strings.count > 0)
            fail(check, count_of(static_cast<size_t>(strings.count), "sentence looks", "sentences look") + " written into the code" + (strings.examples.empty() ? std::string() : ", as " + strings.examples.front()));
        if (check.passes) check.words = capital(count_of(static_cast<size_t>(lines), "line", "lines")) + " in story files" + (strings.scanned ? ", none found in the code" : "");
    }
    return out;
}

int story_checks_failing(const std::vector<StoryCheck>& checks) {
    return static_cast<int>(std::count_if(checks.begin(), checks.end(), [](const StoryCheck& check) { return !check.passes; }));
}

// ---- What the game loads --------------------------------------------------------------------------

std::string story_json(const Story& story) {
    json out;
    out["start"] = story.start() ? story.start()->id : std::string();
    json scenes = json::object();
    for (const auto& scene : story.scenes) {
        if (scenes.contains(scene.id)) continue;
        json one;
        one["title"] = scene.title;
        json beats = json::array();
        for (const auto& beat : scene.beats) {
            if (beat.kind == StoryBeatKind::Line) { beats.push_back(line_json(beat.line)); continue; }
            json lines = json::array();
            for (const auto& line : beat.choice.lines) lines.push_back(line_json(line));
            beats.push_back({{"choice", beat.choice.label}, {"lines", lines}, {"leads", beat.choice.leads.empty() ? scene.next : beat.choice.leads}});
        }
        one["beats"] = beats;
        one["next"] = scene.next;
        scenes[scene.id] = one;
    }
    out["scenes"] = scenes;
    json characters = json::array();
    for (const auto& one : story.characters) characters.push_back({{"name", one.name}, {"wants", one.wants}, {"speaks", one.speaks}, {"sprite", one.sprite}});
    out["characters"] = characters;
    return out.dump(2, ' ', false, json::error_handler_t::replace) + "\n";
}

std::string export_story(const fs::path& root, const Story& story) {
    if (story.scenes.empty()) return "Nothing to pack: the story has no scenes";
    const auto folder = story_folder(root);
    std::error_code error;
    fs::create_directories(folder, error);
    std::ofstream out(folder / "story.json", std::ios::binary | std::ios::trunc);
    if (!out) return "story.json cannot be written in " + folder.string();
    out << story_json(story);
    out.close();
    return out ? std::string() : "story.json cannot be written in " + folder.string();
}

bool story_export_stale(const fs::path& root) {
    const auto files = story_files(root);
    if (files.empty()) return false;
    const auto folder = story_folder(root);
    std::error_code error;
    const auto packed = fs::last_write_time(folder / "story.json", error);
    if (error) return true;
    auto sources = files;
    if (fs::exists(folder / "characters.json", error)) sources.push_back(folder / "characters.json");
    for (const auto& file : sources) {
        const auto written = fs::last_write_time(file, error);
        if (!error && written > packed) return true;
    }
    return false;
}

bool game_has_words(const fs::path& root, const std::string& idea_and_genre) {
    if (!story_files(root).empty()) return true;
    auto text = lower(idea_and_genre);
    for (const auto& [upper_case, lower_case] : {std::pair<const char*, const char*>{"Á", "á"}, {"É", "é"}, {"Í", "í"}, {"Ó", "ó"}})
        for (auto at = text.find(upper_case); at != std::string::npos; at = text.find(upper_case, at)) text.replace(at, 2, lower_case);
    for (const char* word : {"visual novel", "dating sim", "rpg", "jrpg", "role-playing", "role playing", "roleplaying", "narrative", "story", "stories",
                             "story-driven", "dialogue", "dialogues", "dialog", "adventure", "interactive fiction", "text adventure",
                             "novela visual", "simulador de citas", "historia", "historias", "narrativa", "narrativo", "diálogo", "diálogos",
                             "dialogo", "dialogos", "aventura", "aventuras", "rol", "ficción interactiva", "ficcion interactiva"})
        if (has_word(text, word)) return true;
    return false;
}

// ---- The crew's command ---------------------------------------------------------------------------

const std::vector<StoryCommand>& story_commands() {
    static const std::vector<StoryCommand> commands = {
        {"write", "scene", "Lines for a scene, in each speaker's voice"},
        {"branch", "choice", "A choice, and the scenes it leads to"},
        {"character", "name", "A sheet: what they want, how they speak"},
        {"voice", "name", "Bring their lines back to the sheet"},
        {"trim", "scene", "Cut to the session the Bible promises"},
        {"strings", "", "Move the words out of the code"},
        {"critique", "scene", "Read it as a narrative director"},
    };
    return commands;
}

std::string story_command_prompt(const std::string& said, const StoryContext& context) {
    const auto all = trim(said);
    const auto space = all.find_first_of(" \t\n");
    auto command = lower(all.substr(0, space));
    auto rest = space == std::string::npos ? std::string() : trim(all.substr(space + 1));
    const bool named = std::any_of(story_commands().begin(), story_commands().end(), [&](const StoryCommand& one) { return command == one.name; });
    if (!named) command.clear(), rest = all;
    const std::string folder = context.folder.empty() ? std::string("story") : context.folder;
    const std::string open = context.scene.empty() ? std::string() : "the scene " + context.scene + " (under " + folder + "/)";
    const std::string target = open.empty() ? std::string("the scene the person means") : open;
    const std::string sheets = folder + "/characters.json";

    std::string ask;
    if (command == "write") ask = "Write " + (rest.empty() ? target : "the scene: " + rest) + ". Every line in its speaker's voice, as the sheet in " + sheets + " says they speak; a speaker with no sheet gets one first. Keep the lines the scene has unless they are placeholders, and give it a way out.";
    else if (command == "branch") ask = "Branch " + target + (rest.empty() ? std::string(": add the choice the scene is asking for") : ": add the choice " + rest) + ". Each answer leads somewhere: write the scenes it leads to as new .story files when they are not there, and see that every one of them can reach an end.";
    else if (command == "character") ask = "Write the character sheet of " + (rest.empty() ? std::string("each speaker that has none") : rest) + " in " + sheets + ": name, what they want, how they speak, their sprite. Say how they speak in words the check can read where they fit (short, no questions, formal, never says X) and in plain prose beside them. Change no scene.";
    else if (command == "voice") ask = "Bring the lines of " + (rest.empty() ? std::string("every character whose voice has drifted") : rest) + " back to the sheet in " + sheets + ": rewrite only the lines that break it, keeping what each one tells the player.";
    else if (command == "trim") ask = "Trim " + (rest.empty() ? (open.empty() ? std::string("the longest way through the story") : open) : rest) + " until the story reads within the session the Bible promises. Cut words before lines and lines before choices; lose nothing the player needs to know.";
    else if (command == "strings") ask = "Move every sentence a player reads out of the game's code and into " + folder + "/ (lines into .story files, the rest into a strings file beside them), and have the code read them by id from the packed " + folder + "/story.json, so that a second language is a file and not a rewrite.";
    else if (command == "critique") ask = "Critique " + (rest.empty() ? target : rest) + " as a narrative director: what each character wants in it, whether the choices are real, the pace, the voices against the sheets. Change nothing; end with the three changes worth making.";
    else ask = (open.empty() ? std::string("For the game's story: ") : "For " + open + ": ") + rest;

    std::string out = "Hand this to the narrative-designer agent of this studio, one of this workspace's agents (if it is not there, do the work yourself with its craft). " + ask;
    if (!context.scene.empty()) {
        out += "\n\nStory has " + open + " open";
        if (context.beat >= 0) out += ", on beat " + std::to_string(context.beat + 1);
        out += ".";
    }
    if (!context.failing.empty()) out += "\nChecks that fail now:\n" + context.failing;
    out += "\nScenes are .story text files under " + folder + "/, one scene a file: `# title`, `scene <id>`, `start` on the one scene the story begins at, "
           "`Name: words` for a line, `: words` for narration, `? words` for a choice with its lines and its `-> <scene id>` indented under it, "
           "and a last `-> <scene id>` (or `-> end`) for where the scene goes. The characters are sheets in " + sheets +
           " ([{\"name\",\"wants\",\"speaks\",\"sprite\"}]). Stellar packs " + folder + "/story.json itself: do not write it.";
    return out;
}

} // namespace stellar
