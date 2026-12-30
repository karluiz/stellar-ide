#include "direction.hpp"

#include "studio.hpp"
#include "workspace.hpp"
#include "look_skill.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace stellar {
namespace fs = std::filesystem;
using json = nlohmann::json;
using ordered = nlohmann::ordered_json;
namespace {

constexpr std::uintmax_t kLargest = 512 * 1024;   // an agent's file larger than this is not one of these

template <class Json> Json read_json(const fs::path& file) {
    std::error_code error;
    if (!fs::is_regular_file(file, error) || fs::file_size(file, error) > kLargest) return Json(nullptr);
    std::ifstream in(file);
    return Json::parse(in, nullptr, false);
}

// One line of an agent's file, never longer than a card can say.
template <class Json> std::string words(const Json& data, const char* key, size_t most) {
    if (!data.is_object() || !data.contains(key) || !data[key].is_string()) return {};
    auto text = data[key].template get<std::string>();
    for (auto& c : text) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    const auto from = text.find_first_not_of(' ');
    if (from == std::string::npos) return {};
    text = text.substr(from, text.find_last_not_of(' ') - from + 1);
    if (text.size() <= most) return text;
    while (most > 0 && (static_cast<unsigned char>(text[most]) & 0xC0) == 0x80) --most;   // never half a letter
    return text.substr(0, most) + "…";
}

template <class Json> bool flag(const Json& data, const char* key) { return data.is_object() && data.contains(key) && data[key].is_boolean() && data[key].template get<bool>(); }

std::string hex_of(std::string text) {
    if (!text.empty() && text[0] == '#') text.erase(0, 1);
    if (text.size() != 6 || text.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return {};
    for (auto& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return "#" + text;
}

void write_json(const fs::path& file, const ordered& data) {
    const auto temporary = fs::path(file.string() + ".stellar");
    {
        std::ofstream out(temporary, std::ios::trunc);
        out << data.dump(2) << "\n";
        if (!out) throw std::runtime_error("Could not write " + file.filename().string());
    }
    fs::rename(temporary, file);
}

// The list itself, or under "decisions".
template <class Json> Json* decision_list(Json& data) {
    if (data.is_array()) return &data;
    if (data.is_object() && data.contains("decisions") && data["decisions"].is_array()) return &data["decisions"];
    return nullptr;
}

std::string decision_id(const std::string& id, const std::string& question) { return id.empty() ? question : id; }

} // namespace

// ---- The look ------------------------------------------------------------------------------------

const LookOption* LookBoard::pick() const {
    for (const auto& one : options) if (!chosen.empty() && one.id == chosen) return &one;
    return nullptr;
}

fs::path look_board_file(const fs::path& root) { return root / "notes" / "look" / "directions.json"; }

LookBoard read_look_board(const fs::path& root) {
    LookBoard out;
    const auto data = read_json<json>(look_board_file(root));
    if (!data.is_object() || !data.contains("options") || !data["options"].is_array()) return out;
    out.scene = words(data, "scene", 120);
    std::set<std::string> seen;
    for (const auto& item : data["options"]) {
        if (out.options.size() >= 3) break;
        LookOption one;
        one.id = words(item, "id", 24);
        one.name = words(item, "name", 40);
        one.why = words(item, "why", 180);
        one.cost = words(item, "cost", 160);
        one.light = words(item, "light", 80);
        one.outline = words(item, "outline", 80);
        one.recommended = flag(item, "recommended");
        // (its own picture, beside the file: never one from somewhere else)
        const auto picture = fs::path(words(item, "picture", 120)).filename();
        std::error_code error;
        if (one.id.empty() || picture.empty() || !seen.insert(one.id).second) continue;
        one.picture = look_board_file(root).parent_path() / picture;
        if (!fs::is_regular_file(one.picture, error)) continue;
        if (one.name.empty()) one.name = one.id;
        if (item.contains("palette") && item["palette"].is_array()) for (const auto& colour : item["palette"]) {
            const auto hex = hex_of(colour.is_string() ? colour.get<std::string>() : words(colour, "hex", 9));
            if (hex.empty() || one.palette.size() >= 64) continue;
            const auto name = words(colour, "name", 32);
            one.palette.emplace_back(name.empty() ? hex : name, hex);
        }
        out.options.push_back(std::move(one));
    }
    out.chosen = words(data, "chosen", 24);
    if (!out.pick()) out.chosen.clear();
    return out;
}

void choose_look(const fs::path& root, const std::string& id) {
    auto board = read_look_board(root);
    board.chosen = id;
    const auto* pick = board.pick();
    if (!pick) throw std::runtime_error("That look is not there any more");
    // The lock keeps what is its own (the grid, the scale); the look gives the rest.
    auto lock = read_json<ordered>(style_lock_file(root));
    if (!lock.is_object()) lock = ordered::object();
    if (!pick->palette.empty()) {
        lock["palette"] = ordered::array();
        for (const auto& [name, hex] : pick->palette) lock["palette"].push_back({{"name", name}, {"hex", hex}});
    }
    lock.erase("mood");
    if (!pick->light.empty()) lock["light"] = pick->light;
    if (!pick->outline.empty()) lock["outline"] = pick->outline;
    lock["target"] = fs::relative(pick->picture, root).generic_string();
    write_json(style_lock_file(root), lock);
    auto data = read_json<ordered>(look_board_file(root));
    data["chosen"] = id;
    write_json(look_board_file(root), data);
    // What was said of the game before was said without a picture to compare with.
    std::error_code error;
    fs::remove(root / "notes" / "look" / "review.json", error);
    const auto bible = root / "notes" / "studio-bible.md";
    if (fs::is_regular_file(bible, error)) {
        auto text = read_file(bible);
        const std::string head = "## The style lock\n";
        const auto said = "\n**" + pick->name + "**, chosen by eye: " + lock["target"].get<std::string>() + (pick->why.empty() ? "" : ". " + pick->why) + "\n\n";
        const auto at = text.find(head);
        if (at == std::string::npos) text += "\n" + head + said;
        else {
            const auto next = text.find("\n## ", at + head.size());
            text.replace(at + head.size(), (next == std::string::npos ? text.size() : next + 1) - at - head.size(), said);
        }
        write_file(bible, text);
    }
}

LookReview read_look_review(const fs::path& root) {
    LookReview out;
    const auto data = read_json<json>(root / "notes" / "look" / "review.json");
    const auto said = words(data, "verdict", 20);
    out.verdict = said == "prototype" ? LookVerdict::Prototype : said == "close" ? LookVerdict::Close : said == "there" ? LookVerdict::There : LookVerdict::None;
    if (out.verdict == LookVerdict::None) return out;
    out.why = words(data, "why", 180);
    if (data.contains("gaps") && data["gaps"].is_array()) for (const auto& gap : data["gaps"])
        if (gap.is_string() && out.gaps.size() < 3) if (auto text = words(json{{"gap", gap}}, "gap", 120); !text.empty()) out.gaps.push_back(std::move(text));
    return out;
}

SceneMeasure measure_scene(const std::uint8_t* rgba, int width, int height) {
    SceneMeasure out;
    if (!rgba || width < 8 || height < 8) return out;
    const auto at = [&](int x, int y) { return rgba + (static_cast<size_t>(y) * width + x) * 4; };
    const auto black = [&](const std::uint8_t* p) { return p[3] < 16 || p[0] + p[1] + p[2] < 12; };
    // The bars an engine leaves round a game that keeps its shape are not the game.
    int left = 0, right = width, top = 0, bottom = height;
    const auto row_black = [&](int y) { for (int x = 0; x < width; x += 4) if (!black(at(x, y))) return false; return true; };
    const auto column_black = [&](int x) { for (int y = 0; y < height; y += 4) if (!black(at(x, y))) return false; return true; };
    while (top < bottom && row_black(top)) ++top;
    while (bottom > top && row_black(bottom - 1)) --bottom;
    while (left < right && column_black(left)) ++left;
    while (right > left && column_black(right - 1)) --right;
    if (bottom - top < 8 || right - left < 8) { out.blank = true; out.flat = 1; return out; }
    std::map<std::uint32_t, int> bins;
    int all = 0;
    const int step = std::max(1, (right - left) / 320);
    for (int y = top; y < bottom; y += step) for (int x = left; x < right; x += step) {
        const auto* p = at(x, y);
        ++bins[(static_cast<std::uint32_t>(p[0]) << 16) | (static_cast<std::uint32_t>(p[1]) << 8) | p[2]];
        ++all;
    }
    // The commonest colour, with what a web page's compression makes of it.
    const auto most = std::max_element(bins.begin(), bins.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
    int same = 0;
    for (const auto& [colour, count] : bins) {
        const auto apart = [&](int shift) { return std::abs(static_cast<int>((colour >> shift) & 255) - static_cast<int>((most >> shift) & 255)); };
        if (apart(16) <= 3 && apart(8) <= 3 && apart(0) <= 3) same += count;
    }
    out.flat = static_cast<float>(same) / static_cast<float>(all);
    out.blank = out.flat > 0.995f;
    return out;
}

// ---- Your call -----------------------------------------------------------------------------------

fs::path decisions_file(const fs::path& root) { return root / "notes" / "decisions.json"; }

std::vector<Decision> read_decisions(const fs::path& root) {
    std::vector<Decision> out;
    const auto data = read_json<json>(decisions_file(root));
    const auto* list = decision_list(data);
    if (!list) return out;
    std::set<std::string> seen;
    for (const auto& item : *list) {
        Decision one;
        one.question = words(item, "question", 160);
        one.id = decision_id(words(item, "id", 160), one.question);
        one.why = words(item, "why", 200);
        one.answer = words(item, "answer", 200);
        one.sent = flag(item, "sent");
        if (one.question.empty() || !item.contains("options") || !item["options"].is_array()) continue;
        for (const auto& option : item["options"]) {
            DecisionOption choice{words(option, "label", 40), words(option, "effect", 120), flag(option, "recommended"), flag(option, "current")};
            if (option.is_string()) choice.label = words(json{{"label", option}}, "label", 40);
            if (!choice.label.empty() && one.options.size() < 3) one.options.push_back(std::move(choice));
        }
        if (one.options.size() < 2 || !seen.insert(one.id).second) continue;
        out.push_back(std::move(one));
    }
    return out;
}

void answer_decision(const fs::path& root, const std::string& id, const std::string& label) {
    auto data = read_json<ordered>(decisions_file(root));
    if (auto* list = decision_list(data)) for (auto& item : *list) {
        if (decision_id(words(item, "id", 160), words(item, "question", 160)) != id) continue;
        item["answer"] = label;
        item["sent"] = false;
        return write_json(decisions_file(root), data);
    }
    throw std::runtime_error("That question is not there any more");
}

bool offer_decision(const fs::path& root, const Decision& one) {
    auto data = read_json<ordered>(decisions_file(root));
    if (!decision_list(data)) data = ordered::array();
    auto* list = decision_list(data);
    const auto id = decision_id(one.id, one.question);
    for (const auto& item : *list) if (decision_id(words(item, "id", 160), words(item, "question", 160)) == id) return false;
    ordered item;
    item["id"] = id;
    item["question"] = one.question;
    if (!one.why.empty()) item["why"] = one.why;
    item["options"] = ordered::array();
    for (const auto& option : one.options) {
        ordered choice;
        choice["label"] = option.label;
        if (!option.effect.empty()) choice["effect"] = option.effect;
        if (option.recommended) choice["recommended"] = true;
        if (option.current) choice["current"] = true;
        item["options"].push_back(std::move(choice));
    }
    list->push_back(std::move(item));
    std::error_code error;
    fs::create_directories(decisions_file(root).parent_path(), error);
    write_json(decisions_file(root), data);
    return true;
}

std::string decisions_prompt(const std::vector<Decision>& decisions, bool& changes) {
    changes = false;
    std::string out;
    for (const auto& one : decisions) {
        if (one.open() || one.sent) continue;
        bool current = false;
        std::string effect;
        for (const auto& option : one.options) if (option.label == one.answer) current = option.current, effect = option.effect;
        changes = changes || !current;
        out += "- " + one.question + " → " + one.answer + (effect.empty() ? "" : " (" + effect + ")") + (current ? " · as it is now" : "") + "\n";
    }
    if (out.empty()) return out;
    return "The person decided, on the Stage:\n" + out + "\nMake the game so, keep it playable and its tests green, and write in notes/studio-bible.md what changes the game's rules or look. Do not ask these again.";
}

void decisions_were_sent(const fs::path& root) {
    auto data = read_json<ordered>(decisions_file(root));
    auto* list = decision_list(data);
    if (!list) return;
    for (auto& item : *list) if (!words(item, "answer", 200).empty()) item["sent"] = true;
    write_json(decisions_file(root), data);
}

// ---- One next move -------------------------------------------------------------------------------

NextMove studio_next_move(const StudioState& state) {
    using Kind = NextMove::Kind;
    if (state.board.waits())
        return {Kind::ChooseLook, "Choose how it looks", std::to_string(state.board.options.size()) + " pictures of your game are ready. The crew builds the one you choose.", "See them", ""};
    if (state.builds == 0 && !state.photographed) return {};   // (nothing to look at yet)
    const auto* look = state.board.pick();
    const auto flat = "One flat colour covers " + std::to_string(static_cast<int>(state.scene.flat * 100.0f + 0.5f)) + "% of the screen";
    if (!look)
        return {Kind::Prompt, "Choose how it looks",
                (state.photographed && state.scene.empty() ? flat + ": it still looks like a prototype. " : std::string()) + "Nobody has chosen a look yet. The art director draws three pictures of your game and you choose one.",
                "Draw three looks", "/look directions"};
    if (state.review.verdict == LookVerdict::None)
        return {Kind::Prompt, "Build the look you chose", "You chose " + look->name + ". The game has not been held to it yet.", "Build it", "/look build"};
    if (state.review.verdict == LookVerdict::Prototype || (state.photographed && state.scene.empty()))
        return {Kind::Prompt, "It still looks like a prototype", state.review.verdict == LookVerdict::Prototype && !state.review.why.empty() ? state.review.why : flat + ".", "Bring it closer", "/look improve"};
    if (state.plays > 0 && state.stuck > 0)
        return {Kind::Playtest, state.stuck == 1 ? "Players get stuck in one place" : "Players get stuck in " + std::to_string(state.stuck) + " places", "The last playtest shows where, and can have each one fixed.", "See where", ""};
    if (!state.task.empty()) return {Kind::Task, state.task, state.task_note, "Start it", ""};
    if (state.plays == 0)
        return {Kind::Prompt, "See if people can finish it", "Nobody has played it yet. A playtest plays it many times and shows where players get stuck.", "Playtest it", "/playtest"};
    if (state.review.verdict == LookVerdict::Close)
        return {Kind::Prompt, "Closer to " + look->name, state.review.why.empty() ? "It is close to the picture you chose." : state.review.why, "Bring it closer", "/look improve"};
    return {};
}

// ---- /look --------------------------------------------------------------------------------------

const char* look_skill_text() { return kLookSkill; }

std::string look_command_prompt(const std::string& said) {
    const auto from = said.find_first_not_of(" \t\n");
    const auto all = from == std::string::npos ? std::string() : said.substr(from);
    const auto space = all.find_first_of(" \t\n");
    auto command = all.substr(0, space);
    auto rest = space == std::string::npos ? std::string() : all.substr(space + 1);
    if (command != "directions" && command != "build" && command != "improve" && command != "check") rest = all, command = all.empty() ? "directions" : "improve";
    std::string ask;
    if (command == "directions") ask = "Draw three directions for how this game could look, for the person to choose from: three pictures of its main scene and notes/look/directions.json, as the skill's `directions` says. " + (rest.empty() ? std::string() : "The person wishes: " + rest + ". ") + "Replace what notes/look holds. Build nothing in the game yet.";
    else if (command == "build") ask = "Build the look the person chose, as the skill's `build` says: style-lock.json names its picture (target) and holds its palette. Compose the scene anew; do not dress the first sketch. " + (rest.empty() ? std::string() : "The person adds: " + rest + ". ") + "End with the skill's `check`.";
    else if (command == "improve") ask = "Make one pass on the game's look, as the skill's `improve` says: " + (rest.empty() ? std::string("what notes/look/review.json and the chosen picture say is furthest off") : rest) + ". End with the skill's `check`.";
    else ask = "Check the game's look, as the skill's `check` says: photograph the running build, compare it with the chosen picture, write notes/look/review.json, and change nothing.";
    return "Hand this to the art-director agent of this studio, with the asset-smith for the pictures (if they are not there, do the work yourself with their craft). Read the look skill first, all of it: .stellar/skills/look/SKILL.md (or where this workspace keeps its skills).\n\n" + ask +
           "\n\nThe person sees the result on the Stage, so keep your last message to three sentences: what can be seen now, what is still weak, and what you need from them.";
}

std::string direction_rules() {
    return "- The person directs; you bring them choices. They look at the Stage, not at your report. When something is theirs to decide (a rule you added, a number you guessed, a trade of the design, a wish the look cannot hold), write it to notes/decisions.json instead of burying it in your answer: "
           "{\"decisions\": [{\"id\": \"seeds-run-out\", \"question\": \"Should the seeds run out?\", \"why\": \"It makes a lost crop matter, but a bad start cannot be saved\", \"options\": [{\"label\": \"Keep them scarce\", \"effect\": \"21 seeds a day\", \"current\": true, \"recommended\": true}, {\"label\": \"Endless seeds\", \"effect\": \"Only the clock can beat you\"}]}]}. "
           "At most three open at a time, the ones that change the game most; two or three options each, in plain words and the person's language, for someone who never made a game; `current` is what the game does now, `recommended` the one you would choose. Stellar shows them as cards and writes the `answer`; keep the answered ones and never ask them again. Go on with your recommendation meanwhile: a question never stops the work.\n"
           "- What the player sees follows the look skill (.stellar/skills/look/SKILL.md): the person chooses the look from pictures (notes/look/directions.json) before the art is built. Until they have, the palette in style-lock.json is only a mood, and what is on screen is the first sketch. " + studio_first_sketch() + " A game that still shows grey boxes on an empty page is brought to that sketch with the next change to what is seen, whatever the task. A task that asks to dress the sketch (same sizes and positions, labels kept, no new colours) is done as the skill's `directions` first.\n"
           "- In a game written in Blood (package.blood), read the blood skill (.stellar/skills/blood/SKILL.md) before you draw or read a key: its browser build shows no images and drops what it cannot do without a word, and the skill holds what works.\n"
           "- After a change to what is seen, photograph the running game, look at the picture, and write the honest verdict to notes/look/review.json as the skill says. Never call a prototype finished.\n"
           "- tuning.json holds only numbers the game reads: when you use another name for one, remove the old entry.\n"
           "- Keep the last message short: what can be seen or felt now, and what is still weak. Figures, file lists and test output only when something failed.\n";
}

std::vector<std::string> unused_tuning(const fs::path& root, const std::vector<TuningValue>& values) {
    static const std::set<std::string> code = {".gd", ".ts", ".tsx", ".js", ".jsx", ".mjs", ".cs", ".py", ".rs", ".lua", ".rpy", ".cpp", ".hpp", ".h", ".html", ".vue", ".svelte"};
    static const std::set<std::string> aside = {"node_modules", "build", "dist", "tests", "test", "target", "notes", "addons"};
    std::string all;
    std::error_code error;
    int files = 0;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error), end; !error && it != end && files < 400 && all.size() < 8u << 20; it.increment(error)) {
        const auto name = it->path().filename().string();
        if (it->is_directory(error)) { if (name.empty() || name[0] == '.' || aside.count(name)) it.disable_recursion_pending(); continue; }
        if (!it->is_regular_file(error) || !code.count(it->path().extension().string()) || fs::file_size(it->path(), error) > kLargest) continue;
        std::ifstream in(it->path());
        all.append((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        all += '\n', ++files;
    }
    const auto read = [&](const std::string& name) {
        const auto letter = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
        for (auto at = all.find(name); at != std::string::npos; at = all.find(name, at + 1))
            if ((at == 0 || !letter(all[at - 1])) && (at + name.size() >= all.size() || !letter(all[at + name.size()]))) return true;
        return false;
    };
    std::vector<std::string> out;
    for (const auto& value : values) if (const auto dot = value.name.rfind('.'); !read(dot == std::string::npos ? value.name : value.name.substr(dot + 1))) out.push_back(value.name);
    // (none is named: the code reads them some other way, and nothing can be said)
    if (out.size() == values.size()) out.clear();
    return out;
}

} // namespace stellar
