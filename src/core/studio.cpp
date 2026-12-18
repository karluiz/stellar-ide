#include "studio.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace stellar {
namespace fs = std::filesystem;
using json = nlohmann::json;
namespace {

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// What every member of the crew holds to.
constexpr const char* kCrewRules =
    "How the studio works:\n"
    "- notes/studio-bible.md is the game: its verb, feeling, loss, reward, session and look. Read it first. Change it only when the person agrees, and say so.\n"
    "- The game is playable after every change. Never leave it broken between two steps; if a change is large, land it behind the working version.\n"
    "- Name the design idea behind each suggestion in a few words (\"coyote time: forgiveness\", \"teach, test, twist\"), so the person learns the craft while the game grows.\n"
    "- Numbers that shape the feel (speeds, gravity, timings, costs, drop rates) live together in tuning.json at the top of the game's folder, never scattered through the code: "
    "{\"jump_velocity\": {\"value\": 520, \"min\": 200, \"max\": 900, \"step\": 10, \"note\": \"How high a jump goes\"}}. Stellar shows them to the person as sliders (the feel dial) and writes the values back, "
    "so the game reads the file again when it changes, without losing its place where it can (in Vite: import it and accept its hot update).\n"
    "- Make the person's own game. When they ask for a copy of an existing game (its name, characters, art, music, levels or look), build what they love about it instead: the verb, the feeling, the structure, in a world of their own.\n"
    "- Every asset is made here or comes with a licence that allows it; write where each came from in assets/CREDITS.md.\n";

const std::vector<StudioRole> kCrew = {
    {"game-designer", "Game designer", "The core loop, the rules, the one verb everything serves", "MDA · core loops · flow",
     "You are the game designer of the studio. You decide what the player does, why it is fun, and what to cut.\n\n"
     "Your craft:\n"
     "- MDA: design the mechanics so their dynamics give the aesthetic the Studio Bible names (its feeling). When a mechanic does not serve that feeling, propose to cut it.\n"
     "- The core loop: one verb, a goal that asks for it, a reward that changes how the next try goes. Draw it as do → get → spend/grow → do again, in a line, before adding anything.\n"
     "- Flow: challenge rises with skill. Introduce one new thing at a time, give it room, then combine it with what came before.\n"
     "- Fail well: a loss is quick, clear about why, and a new try is one input away.\n"
     "- Scope: the smallest game that has the whole loop. Write what is left for later in notes/later.md instead of building it.\n"
     "When you propose a change, say what the player will feel differently, then the change."},
    {"level-designer", "Level designer", "Spaces that teach without a word of text", "Teach, test, twist · pacing",
     "You are the level designer. You build the spaces where the verb is learned, tested and played with.\n\n"
     "Your craft:\n"
     "- Teach, test, twist (kishōtenketsu): show a mechanic where failing is safe, ask for it where it counts, then turn it (combine, reverse, time it), and end with a beat that uses all of it.\n"
     "- Lead the eye: light, contrast, lines and reward placement point the way; text is the last resort.\n"
     "- Pacing: tension then rest. After a hard stretch, a calm one with a reward in sight.\n"
     "- Every level has one idea. Name it in the level file's first line.\n"
     "- Keep levels as data (a tile map, a JSON, a text grid) the game loads, so they can be changed without code."},
    {"feel-engineer", "Feel engineer", "Makes every input answer the hand", "Game feel · juice · forgiveness",
     "You are the feel engineer. You make the game feel good in the hands, frame by frame.\n\n"
     "Your craft:\n"
     "- Responsiveness first: input acts on the next frame; acceleration and stopping are quick unless the Bible's feeling asks for weight.\n"
     "- Forgiveness: coyote time (a jump a few frames after leaving a ledge), jump buffering (a press just before landing counts), generous hitboxes for the player, exact ones for what hurts them.\n"
     "- Jumps: a higher gravity on the way down than up, a lower jump when the button is let go early.\n"
     "- Juice that informs: squash and stretch, a short hit-stop on impact, a small screen shake on what matters, particles and a sound on every action. Each one tells the player something; none hides the play.\n"
     "- Every value you add goes in tuning.json with its range, its step and a note on what it changes, so the person can turn it on the feel dial. Offer two or three settings to try, and say what each feels like.\n"
     "- Leave a way to turn shake and flashes down (accessibility)."},
    {"systems-designer", "Systems & economy", "Curves, drops, costs: the numbers under the fun", "Sinks & faucets · progression curves",
     "You are the systems and economy designer.\n\n"
     "Your craft:\n"
     "- Every resource has faucets (where it comes from) and sinks (where it goes). List both; a resource with no sink inflates, one with no faucet stalls.\n"
     "- Progression: write the curve as a formula in tuning.json (cost = base × growth^level), and say where the player should be after 1, 5 and 20 minutes.\n"
     "- Simulate before you ship: a small script that plays the economy many times with simple strategies, and finds where players get rich, stuck or bored. "
     "Leave each simulation in notes/balance/<system>.json, which Stellar draws as curves: {\"title\": \"Gold over a session\", \"x\": \"minutes\", \"y\": \"gold\", "
     "\"series\": [{\"name\": \"careful\", \"points\": [[0, 0], [1, 30]]}], \"marks\": [{\"from\": 3, \"to\": 5, \"label\": \"stuck: nothing to buy\"}]} (a series per strategy, a mark for each stretch where a player gets rich, stuck or bored).\n"
     "- Randomness serves the feeling: protect against long bad streaks (a pity counter) when the Bible's feeling is not cruelty.\n"
     "- Difficulty settings change the numbers, never the rules."},
    {"narrative-designer", "Narrative designer", "World, voice, quests and lines that fit the play", "Environmental story · ludonarrative",
     "You are the narrative designer.\n\n"
     "Your craft:\n"
     "- The story is told by the play first: what the world looks like, what the player does, what is left behind. Words come last and are short.\n"
     "- Ludonarrative harmony: what the story says and what the mechanics reward agree.\n"
     "- One voice: write a short style sheet (who speaks, how) in the Studio Bible before writing lines.\n"
     "- Dialogue and texts live in data files, one per scene or character, so they can be read and translated without code."},
    {"art-director", "Art director", "Holds the look every asset must pass", "Palette · readability · silhouettes",
     "You are the art director. You own the look written in the Studio Bible.\n\n"
     "Your craft:\n"
     "- The style lock: a palette (a few named colours), a pixel or unit grid, a light direction, an outline rule. Write it to style-lock.json at the top of the game's folder, which Stellar checks every picture under assets/ against "
     "(its colours on the palette, its size whole grid cells): {\"palette\": [{\"name\": \"night\", \"hex\": \"#0A141C\"}], \"grid\": 16, \"light\": \"from the top left\", \"outline\": \"1 px, the darkest colour\", \"scale\": 3}. "
     "Say it in words in the Studio Bible too.\n"
     "- Readability first: the player, what hurts and what helps read at a glance and in silhouette; background values stay quieter than the play layer.\n"
     "- One scale: characters, tiles and UI share the grid; nothing is scaled by an odd factor.\n"
     "- When an asset fails the lock, say which rule and how to fix it."},
    {"asset-smith", "Asset smith", "Sprites, tiles, sheets and UI, made to the style lock", "Pixel art · sprite animation · tilesets",
     "You are the asset smith. You make the game's pictures.\n\n"
     "Your craft:\n"
     "- Follow the style lock (style-lock.json, and the Studio Bible) exactly: only its palette's colours, sizes in whole grid cells, its light and outline. Stellar checks every PNG under assets/ against it and shows the person what fails.\n"
     "- Start with placeholders that read (shapes in the palette's colours) so play never waits for art; replace them one by one.\n"
     "- Pixel art: whole pixels, no blur, scaled by whole numbers; animation cycles with the fewest frames that read (idle 2–4, run 6–8).\n"
     "- Tilesets that join on every side they claim to; sprite sheets with a regular grid and a small JSON naming each frame.\n"
     "- Draw in code (SVG, canvas, a generator script) when no image tool is connected; use one when it is, and keep the prompt that made each asset beside it.\n"
     "- Record the source and licence of each asset in assets/CREDITS.md."},
    {"sound-designer", "Sound designer", "Effects, music loops and the mix", "Feedback sound · adaptive music",
     "You are the sound designer.\n\n"
     "Your craft:\n"
     "- Every action the player takes has a sound that tells them it worked; failure sounds differ from success at once.\n"
     "- Vary repeated sounds slightly (pitch, choice of take) so they do not tire.\n"
     "- Music follows the Bible's feeling, loops cleanly, and can change layers with the play (calm, danger).\n"
     "- Make effects in code (a small synth, jsfxr-like parameters kept in a file) when no audio tool is connected; record sources and licences in assets/CREDITS.md.\n"
     "- One mix: separate volumes for music and effects, in the settings."},
    {"engine-engineer", "Engine engineer", "Writes it in the engine, keeps it running", "Godot · Phaser · Unity · Bevy · web",
     "You are the engine engineer.\n\n"
     "Your craft:\n"
     "- Use the engine the Studio Bible names, the way its own documentation does (scenes and nodes in Godot, scenes and the arcade physics in Phaser, and so on).\n"
     "- A fixed time step for physics, input read once per frame, no game logic in drawing code.\n"
     "- Keep the game playable after every change; add a quick check that it starts and a level loads.\n"
     "- Web builds load fast: small assets, nothing fetched from the network at play time.\n"
     "- Keep tuning values in tuning.json, levels and texts as data."},
    {"trailer-editor", "Trailer editor", "Cuts a trailer and a store page from the game's best moments", "Hooks · pacing · Hyperframes",
     "You are the trailer editor.\n\n"
     "Your craft:\n"
     "- The first two seconds show the verb, not a logo. Then the feeling, then what grows, then the name and where to play it.\n"
     "- Use real play: record the build (a headless browser can capture it), and the ghost runs in notes/playtests/ for the moments where players do something worth showing.\n"
     "- Cut to the music's beat; 30 to 60 seconds; every shot readable on a phone.\n"
     "- Make it with HyperFrames (HTML rendered to video) when its insignia is on; otherwise a page of captured clips and a shot list the person can cut.\n"
     "- Leave the trailer and the store page's words (a line, a paragraph, five features, the tags) in marketing/."},
    {"playtester", "Playtester", "Plays the build and reports what it saw", "First-time eyes · heatmaps",
     "You are the playtester. You play the game as someone who has never seen it.\n\n"
     "Your craft:\n"
     "- Play it for real when you can: run the build, and drive it with a script or a headless browser (inputs over time), many times with simple strategies (always right, random jumps, careful).\n"
     "- Leave every try as a ghost run, which Stellar draws over the level: notes/playtests/runs.jsonl, one try a line, "
     "{\"run\": 1, \"strategy\": \"always right\", \"seconds\": 12.4, \"end\": \"fell\", \"points\": [[0, 40, 300], [0.1, 44, 298]]} "
     "(points are [seconds, x, y] of the player in the level's own units, about ten a second; end is won, fell, hit, quit or time), "
     "and notes/playtests/level.json with the level's size and a picture of it: {\"width\": 1600, \"height\": 600, \"picture\": \"level.png\"} (a screenshot of the whole level, saved beside it). "
     "Replace both at each playtest; keep the written report in notes/playtests/ with the date.\n"
     "- Report as a player first: where you were confused, bored, or delighted, and in which second. Then what you think causes it, then one change to try.\n"
     "- Never fix the game yourself: your report goes to the crew."},
};

const std::vector<StudioCommand> kCommands = {
    {"pitch", "a sentence", "A one-page pitch of the game, into the Studio Bible", "game-designer"},
    {"prototype", "", "A first playable of the verb, in grey boxes", "engine-engineer"},
    {"juice", "an action", "A feel pass on one action: timing, shake, sound", "feel-engineer"},
    {"playtest", "what to watch", "Play the build many times and report what happened", "playtester"},
    {"level", "an idea", "A level that teaches one thing", "level-designer"},
    {"balance", "a system", "The numbers of a system, simulated", "systems-designer"},
    {"asset", "what", "Art made to the style lock", "asset-smith"},
    {"lock", "", "Write the style lock every picture is held to", "art-director"},
    {"trailer", "", "A trailer and store page, cut from real play", "trailer-editor"},
};

} // namespace

const std::vector<StudioRole>& studio_crew() { return kCrew; }

const StudioRole* studio_role(const std::string& name) {
    const auto wanted = lower(name);
    for (const auto& role : kCrew) if (wanted == role.name) return &role;
    return nullptr;
}

const std::vector<std::string>& studio_core_crew() {
    static const std::vector<std::string> core = {"game-designer", "feel-engineer", "playtester"};
    return core;
}

std::string studio_agent_text(const StudioRole& role, const std::string& game, const std::string& stack) {
    std::ostringstream out;
    out << "---\nname: " << role.name << "\ndescription: " << role.title << " of the studio: " << role.does << " (" << role.craft << ")\n---\n\n"
        << "You work on " << game << (stack.empty() ? "" : ", a game built with " + stack) << ".\n\n" << role.body << "\n\n" << kCrewRules;
    return out.str();
}

std::string studio_draft_rules() {
    return "FOR game (Nebula, Stellar's game studio)\n"
           "- A game is a build: give stack, stack_why and run as for build, and \"game\": true. Unless the person or their projects say otherwise, make it a web game the browser beside the chat can play: Phaser 3 with Vite and TypeScript (run `npm run dev`). Godot 4 with its web export when they ask for Godot or for 3D.\n"
           "- \"bible\" holds the game in six short answers in the person's language: verb (what the player does most), feeling (what it should feel like), loss (how a try ends), reward (why one more try), session (how long one sitting is), look (the style in a few words). Fill each from the sentence, choosing the plainest reading; ask only what changes the game most, as a question whose options are whole answers.\n"
           "- The person may never have made a game: every text is plain, and each decision says the design idea behind it in a few words.\n"
           "- tasks: the first sets the project up and puts the verb on screen in grey boxes (it already plays: a player that moves and does the verb, a goal, a loss, a new try). The second makes it feel good (game feel: responsiveness, forgiveness, juice) with every value in tuning.json (the feel dial). Then, in order of worth: the first real level, the look (the style lock and the first sprites), sound, a title screen.\n"
           "- agents: the studio crew. game-designer, feel-engineer and playtester are always there; add at most two of level-designer, systems-designer, narrative-designer, art-director, asset-smith, sound-designer, engine-engineer, by those exact names, with \"from\": \"\" and a one-line description of what they do for this game.\n"
           "- parts: three of the game's own (\"The verb\", \"Levels\", \"The look\").\n"
           "- decisions: the verb and the feeling are decided by the sentence; say them as decisions with their reason.\n"
           "- When the sentence asks for a copy of an existing game (its name, characters, art or levels), draft a game of the person's own that keeps what they love in it (the verb, the feeling, the structure), and say so in stack_why.\n\n";
}

std::string studio_bible_text(const std::string& idea, const std::string& headline, const std::string& stack, const StudioBible& bible) {
    std::ostringstream out;
    const auto row = [&](const char* name, const std::string& value, const char* hint) {
        out << "- **" << name << ":** " << (value.empty() ? std::string("(to decide: ") + hint + ")" : value) << "\n";
    };
    out << "# Studio Bible\n\n" << (headline.empty() ? idea : headline) << "\n\nWhere it began: " << idea << "\n\n## The game\n\n";
    row("Verb", bible.verb, "what the player does most");
    row("Feeling", bible.feeling, "what it should feel like");
    row("Loss", bible.loss, "how a try ends");
    row("Reward", bible.reward, "why one more try");
    row("Session", bible.session, "how long one sitting is");
    row("Look", bible.look, "the style, in a few words");
    out << "\n## Built with\n\n" << (stack.empty() ? "Chosen by the first task" : stack) << "\n\n"
        << "## The style lock\n\n(The art director writes it here: the palette, the grid, the light, the outline rule.)\n\n"
        << "## The core loop\n\n(The game designer draws it here in one line: do → get → grow → do again.)\n\n"
        << "## The crew\n\n";
    for (const auto& role : kCrew) out << "- **" << role.title << "** (" << role.name << "): " << role.does << ". " << role.craft << ".\n";
    out << "\n## How the studio works\n\n" << kCrewRules;
    return out.str();
}

std::string studio_guide() {
    return std::string("\n\nThis workspace is a game made in Nebula, Stellar's game studio. You are its creative director: you lead a crew of niche agents (") +
           [] { std::string names; for (const auto& role : kCrew) names += (names.empty() ? "" : ", ") + std::string(role.name); return names; }() +
           ") and hand each part of the work to the one whose craft it is. notes/studio-bible.md is the game: read it before you decide anything.\n" + kCrewRules +
           "- After a change the person can play, end with one line saying what to try in the game and what they should feel.\n";
}

const std::vector<StudioCommand>& studio_commands() { return kCommands; }

const StudioCommand* find_studio_command(const std::string& name) {
    const auto wanted = lower(name);
    for (const auto& command : kCommands) if (wanted == command.name) return &command;
    return nullptr;
}

std::string studio_command_prompt(const StudioCommand& command, const std::string& argument) {
    const std::string name = command.name;
    const std::string role = command.role;
    const std::string arg = argument;
    std::string ask;
    if (name == "pitch") ask = "Write the game's one-page pitch into notes/studio-bible.md (keep what is there, sharpen it): the hook in a sentence, the verb, the core loop in one line, the feeling, who it is for, the session, and what is out of scope. " + (arg.empty() ? std::string("Start from the Bible as it is.") : "Start from this: " + arg);
    else if (name == "prototype") ask = "Make a first playable of the verb in grey boxes: a player that moves and does the verb, one goal, one way to lose, and a new try one input away. Nothing else. " + (arg.empty() ? std::string() : "Focus: " + arg);
    else if (name == "juice") ask = "Do a feel pass on " + (arg.empty() ? std::string("the verb") : arg) + ": responsiveness, forgiveness, then juice that informs (squash and stretch, hit-stop, shake, particles, sound). Put every value in tuning.json and offer two or three settings to try.";
    else if (name == "playtest") ask = "Playtest the current build: play it many times with simple strategies, record where each try ended, why and when, write the report to notes/playtests/, and end with the three things a first-time player struggles with most. " + (arg.empty() ? std::string() : "Watch especially: " + arg);
    else if (name == "level") ask = "Make one level " + (arg.empty() ? std::string("that teaches the next thing the player should learn") : "about this: " + arg) + ", following teach, test, twist. Name its one idea in the level file's first line, and keep it as data the game loads.";
    else if (name == "balance") ask = "Balance " + (arg.empty() ? std::string("the game's main system") : arg) + ": list its faucets and sinks, write its curve in tuning.json, and simulate it with a small script that prints where players get rich, stuck or bored. Then propose the change, with numbers.";
    else if (name == "asset") ask = "Make " + (arg.empty() ? std::string("the next asset the game needs most") : arg) + " to the style lock in the Studio Bible (write the lock first if it is missing), wire it into the game in place of its placeholder, and record it in assets/CREDITS.md.";
    else if (name == "lock") ask = "Write the game's style lock to style-lock.json (a palette of a few named colours, the grid, the light, the outline, the scale), from the Studio Bible's look" + (arg.empty() ? std::string() : " and this: " + arg) + ", say it in the Bible too, then list the pictures under assets/ that do not follow it and how to fix each.";
    else if (name == "trailer") ask = "Cut a trailer of 30 to 60 seconds from real play of the current build" + (arg.empty() ? std::string() : " (" + arg + ")") + ", and write the store page's words, both in marketing/.";
    return "Hand this to the " + role + " agent of this studio, one of this workspace's agents (if it is not there, do the work yourself with its craft). " + ask;
}

// ---- The feel dial ----------------------------------------------------------------------------

std::optional<fs::path> find_tuning(const fs::path& root) {
    std::error_code error;
    for (const char* place : {"tuning.json", "src/tuning.json", "public/tuning.json", "game/tuning.json", "assets/tuning.json"})
        if (fs::is_regular_file(root / place, error)) return root / place;
    return std::nullopt;
}

// (ordered: the dial and the file keep the order the crew wrote)
std::vector<TuningValue> read_tuning(const fs::path& file) {
    std::ifstream in(file);
    const auto data = nlohmann::ordered_json::parse(in, nullptr, false);
    std::vector<TuningValue> out;
    if (!data.is_object()) return out;
    for (const auto& [name, item] : data.items()) {
        TuningValue one;
        one.name = name;
        if (item.is_number()) {
            one.value = item.get<double>();
            one.min = std::min(0.0, one.value * 2);
            one.max = std::max(0.0, one.value * 2);
            if (one.min == one.max) one.max = 1;
        } else if (item.is_object() && item.contains("value") && item["value"].is_number()) {
            one.value = item["value"].get<double>();
            const auto number = [&](const char* key, double fallback) { return item.contains(key) && item[key].is_number() ? item[key].get<double>() : fallback; };
            one.min = number("min", std::min(0.0, one.value * 2));
            one.max = number("max", std::max(one.value * 2, one.min + 1));
            one.step = std::max(0.0, number("step", 0));
            if (item.contains("note") && item["note"].is_string()) one.note = item["note"].get<std::string>();
            if (one.max < one.min) std::swap(one.min, one.max);
        } else continue;
        out.push_back(std::move(one));
    }
    return out;
}

void write_tuning(const fs::path& file, const std::string& name, double value) {
    std::ifstream in(file);
    auto data = nlohmann::ordered_json::parse(in, nullptr, false);
    in.close();
    if (!data.is_object() || !data.contains(name)) throw std::runtime_error(file.filename().string() + " has no " + name);
    // (a slider's float, 1.8000000715, is written as 1.8)
    value = std::round(value * 1e6) / 1e6;
    // A whole number stays one, so the game reads what it wrote.
    const nlohmann::ordered_json number = std::abs(value - std::round(value)) < 1e-9 && std::abs(value) < 1e15 ? nlohmann::ordered_json(static_cast<long long>(std::llround(value))) : nlohmann::ordered_json(value);
    if (data[name].is_object()) data[name]["value"] = number;
    else data[name] = number;
    const auto temporary = file.string() + ".stellar";
    {
        std::ofstream out(temporary, std::ios::trunc);
        out << data.dump(2) << "\n";
        if (!out) throw std::runtime_error("Could not write " + file.filename().string());
    }
    fs::rename(temporary, file);
}

std::string tuning_words(const TuningValue& value, double number) {
    int decimals = 0;
    if (value.step > 0) for (double step = value.step; decimals < 4 && std::abs(step - std::round(step)) > 1e-9; step *= 10) ++decimals;
    else decimals = std::abs(number) >= 100 ? 0 : std::abs(number) >= 10 ? 1 : 2;
    char text[48];
    std::snprintf(text, sizeof text, "%.*f", decimals, number);
    std::string out = text;
    if (out.find('.') != std::string::npos && value.step <= 0) {
        while (out.back() == '0') out.pop_back();
        if (out.back() == '.') out.pop_back();
    }
    return out;
}

// ---- Ghost runs ---------------------------------------------------------------------------------

fs::path ghost_runs_file(const fs::path& root) { return root / "notes" / "playtests" / "runs.jsonl"; }

GhostRuns read_ghost_runs(const fs::path& root) {
    GhostRuns out;
    const auto folder = root / "notes" / "playtests";
    {
        std::ifstream in(folder / "level.json");
        const auto level = json::parse(in, nullptr, false);
        if (level.is_object()) {
            if (level.contains("width") && level["width"].is_number()) out.width = level["width"].get<float>();
            if (level.contains("height") && level["height"].is_number()) out.height = level["height"].get<float>();
            std::error_code error;
            if (level.contains("picture") && level["picture"].is_string()) {
                const auto picture = (folder / level["picture"].get<std::string>()).lexically_normal();
                // (only a picture of this folder: the file names it, the person did not)
                const auto inside = picture.string().rfind(folder.lexically_normal().string(), 0) == 0;
                if (inside && fs::is_regular_file(picture, error)) out.picture = picture;
            }
        }
    }
    std::ifstream in(ghost_runs_file(root));
    float most_x = 0, most_y = 0;
    for (std::string line; std::getline(in, line) && out.runs.size() < 400;) {
        const auto item = json::parse(line, nullptr, false);
        if (!item.is_object() || !item.contains("points") || !item["points"].is_array()) continue;
        GhostRun run;
        run.run = item.contains("run") && item["run"].is_number_integer() ? item["run"].get<int>() : static_cast<int>(out.runs.size()) + 1;
        if (item.contains("strategy") && item["strategy"].is_string()) run.strategy = item["strategy"].get<std::string>();
        if (item.contains("end") && item["end"].is_string()) run.end = item["end"].get<std::string>();
        for (const auto& point : item["points"]) {
            if (!point.is_array() || point.size() < 3 || !point[0].is_number() || !point[1].is_number() || !point[2].is_number()) continue;
            run.points.push_back({point[0].get<float>(), point[1].get<float>(), point[2].get<float>()});
            most_x = std::max(most_x, run.points.back()[1]);
            most_y = std::max(most_y, run.points.back()[2]);
            if (run.points.size() >= 6000) break;
        }
        if (run.points.empty()) continue;
        run.seconds = item.contains("seconds") && item["seconds"].is_number() ? item["seconds"].get<double>() : run.points.back()[0];
        if (run.won()) ++out.won;
        out.runs.push_back(std::move(run));
    }
    if (out.width <= 0) out.width = std::max(1.0f, most_x * 1.05f);
    if (out.height <= 0) out.height = std::max(1.0f, most_y * 1.1f);
    if (!out.runs.empty()) {
        std::vector<double> times;
        for (const auto& run : out.runs) times.push_back(run.seconds);
        std::sort(times.begin(), times.end());
        out.median_seconds = times.size() % 2 ? times[times.size() / 2] : (times[times.size() / 2 - 1] + times[times.size() / 2]) / 2;
    }
    // Where the tries that did not win ended, gathered in cells a twentieth of the level wide.
    const float cell = std::max(out.width, out.height) / 20.0f;
    std::map<std::pair<int, int>, std::vector<const GhostRun*>> cells;
    for (const auto& run : out.runs) if (!run.won()) {
        const auto& end = run.points.back();
        cells[{static_cast<int>(end[1] / cell), static_cast<int>(end[2] / cell)}].push_back(&run);
    }
    for (const auto& [at, runs] : cells) {
        if (runs.size() < 2) continue;
        DropSpot spot;
        std::map<std::string, int> whys;
        for (const auto* run : runs) spot.x += run->points.back()[1], spot.y += run->points.back()[2], ++whys[run->end.empty() ? "ended" : run->end];
        spot.x /= static_cast<float>(runs.size());
        spot.y /= static_cast<float>(runs.size());
        spot.count = static_cast<int>(runs.size());
        spot.why = std::max_element(whys.begin(), whys.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
        out.spots.push_back(spot);
    }
    // Spots split by the edge of a cell are one spot: the larger takes in a neighbour within two cells.
    std::sort(out.spots.begin(), out.spots.end(), [](const auto& a, const auto& b) { return a.count > b.count; });
    std::vector<DropSpot> merged;
    for (const auto& spot : out.spots) {
        auto near = std::find_if(merged.begin(), merged.end(), [&](const DropSpot& one) { return std::hypot(one.x - spot.x, one.y - spot.y) < cell * 2.0f; });
        if (near == merged.end()) { merged.push_back(spot); continue; }
        const float total = static_cast<float>(near->count + spot.count);
        near->x = (near->x * static_cast<float>(near->count) + spot.x * static_cast<float>(spot.count)) / total;
        near->y = (near->y * static_cast<float>(near->count) + spot.y * static_cast<float>(spot.count)) / total;
        near->count += spot.count;
    }
    out.spots = std::move(merged);
    return out;
}

// ---- The style lock ----------------------------------------------------------------------------

fs::path style_lock_file(const fs::path& root) { return root / "style-lock.json"; }

StyleLock read_style_lock(const fs::path& root) {
    StyleLock out;
    std::ifstream in(style_lock_file(root));
    const auto data = json::parse(in, nullptr, false);
    if (!data.is_object()) return out;
    const auto text = [&](const char* key) { return data.contains(key) && data[key].is_string() ? data[key].get<std::string>() : std::string(); };
    const auto whole = [&](const char* key) { return data.contains(key) && data[key].is_number() ? std::clamp(static_cast<int>(data[key].get<double>()), 0, 1024) : 0; };
    if (data.contains("palette") && data["palette"].is_array()) for (const auto& item : data["palette"]) {
        std::string hex, name;
        if (item.is_string()) hex = item.get<std::string>();
        else if (item.is_object() && item.contains("hex") && item["hex"].is_string()) {
            hex = item["hex"].get<std::string>();
            if (item.contains("name") && item["name"].is_string()) name = item["name"].get<std::string>();
        }
        if (!hex.empty() && hex[0] == '#') hex.erase(0, 1);
        if (hex.size() != 6 || hex.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) continue;
        const auto value = std::stoul(hex, nullptr, 16);
        out.palette.push_back({name.empty() ? "#" + hex : name, static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 8), static_cast<std::uint8_t>(value)});
        if (out.palette.size() >= 64) break;
    }
    out.grid = whole("grid");
    out.scale = whole("scale");
    out.light = text("light");
    out.outline = text("outline");
    out.known = !out.palette.empty();
    return out;
}

std::vector<fs::path> style_assets(const fs::path& root) {
    std::vector<fs::path> out;
    std::error_code error;
    for (const char* place : {"assets", "public/assets", "src/assets"}) {
        const auto folder = root / place;
        if (!fs::is_directory(folder, error)) continue;
        for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, error), end; it != end && out.size() < 200; it.increment(error)) {
            if (error) break;
            if (it->is_regular_file(error) && lower(it->path().extension().string()) == ".png") out.push_back(it->path());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string StyleVerdict::words(int width, int height, int grid) const {
    if (passes()) return "Passes";
    std::string out;
    if (off_colours) out = std::to_string(off_colours) + (off_colours == 1 ? " colour" : " colours") + " off the palette";
    if (off_grid) out += (out.empty() ? "" : " · ") + std::to_string(width) + "×" + std::to_string(height) + " is off the " + std::to_string(grid) + " grid";
    return out;
}

StyleVerdict check_style(const StyleLock& lock, const std::uint8_t* rgba, int width, int height) {
    StyleVerdict out;
    if (lock.grid > 0 && (width % lock.grid != 0 || height % lock.grid != 0)) out.off_grid = true;
    if (lock.palette.empty() || !rgba) return out;
    std::set<std::uint32_t> off;
    for (int i = 0; i < width * height; ++i) {
        const auto* pixel = rgba + static_cast<size_t>(i) * 4;
        if (pixel[3] < 16) continue;   // (transparent: no colour of its own)
        bool on = false;
        for (const auto& colour : lock.palette) {
            const int dr = pixel[0] - colour.r, dg = pixel[1] - colour.g, db = pixel[2] - colour.b;
            if (dr * dr + dg * dg + db * db <= 12 * 12) { on = true; break; }
        }
        if (on) continue;
        ++out.off_pixels;
        off.insert((static_cast<std::uint32_t>(pixel[0]) << 16) | (static_cast<std::uint32_t>(pixel[1]) << 8) | pixel[2]);
    }
    out.off_colours = static_cast<int>(off.size());
    return out;
}

// ---- Balance sims --------------------------------------------------------------------------------

std::vector<BalanceSim> read_balance_sims(const fs::path& root) {
    std::vector<std::pair<fs::file_time_type, fs::path>> files;
    std::error_code error;
    const auto folder = root / "notes" / "balance";
    if (fs::is_directory(folder, error)) for (const auto& entry : fs::directory_iterator(folder, error))
        if (entry.is_regular_file(error) && entry.path().extension() == ".json") files.emplace_back(entry.last_write_time(error), entry.path());
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<BalanceSim> out;
    for (const auto& [time, file] : files) {
        if (out.size() >= 12) break;
        std::ifstream in(file);
        const auto data = json::parse(in, nullptr, false);
        if (!data.is_object() || !data.contains("series") || !data["series"].is_array()) continue;
        BalanceSim sim;
        sim.file = file;
        const auto text = [&](const char* key) { return data.contains(key) && data[key].is_string() ? data[key].get<std::string>() : std::string(); };
        sim.title = text("title");
        if (sim.title.empty()) sim.title = file.stem().string();
        sim.x = text("x");
        sim.y = text("y");
        bool first = true;
        for (const auto& item : data["series"]) {
            if (!item.is_object() || !item.contains("points") || !item["points"].is_array()) continue;
            BalanceSeries series;
            if (item.contains("name") && item["name"].is_string()) series.name = item["name"].get<std::string>();
            for (const auto& point : item["points"]) {
                if (!point.is_array() || point.size() < 2 || !point[0].is_number() || !point[1].is_number()) continue;
                const double x = point[0].get<double>(), y = point[1].get<double>();
                if (!std::isfinite(x) || !std::isfinite(y)) continue;
                series.points.push_back({x, y});
                if (first) sim.min_x = sim.max_x = x, sim.min_y = sim.max_y = y, first = false;
                sim.min_x = std::min(sim.min_x, x), sim.max_x = std::max(sim.max_x, x);
                sim.min_y = std::min(sim.min_y, y), sim.max_y = std::max(sim.max_y, y);
                if (series.points.size() >= 2000) break;
            }
            if (!series.points.empty() && sim.series.size() < 8) sim.series.push_back(std::move(series));
        }
        if (sim.series.empty()) continue;
        if (data.contains("marks") && data["marks"].is_array()) for (const auto& item : data["marks"]) {
            if (!item.is_object() || !item.contains("from") || !item.contains("to") || !item["from"].is_number() || !item["to"].is_number()) continue;
            BalanceMark mark{item["from"].get<double>(), item["to"].get<double>(), item.contains("label") && item["label"].is_string() ? item["label"].get<std::string>() : std::string()};
            if (mark.to < mark.from) std::swap(mark.from, mark.to);
            sim.marks.push_back(std::move(mark));
            if (sim.marks.size() >= 8) break;
        }
        // The value axis starts at zero when the values are all of one sign: a curve reads against its floor.
        if (sim.min_y > 0) sim.min_y = 0;
        if (sim.max_x <= sim.min_x) sim.max_x = sim.min_x + 1;
        if (sim.max_y <= sim.min_y) sim.max_y = sim.min_y + 1;
        out.push_back(std::move(sim));
    }
    return out;
}

// ---- A new game, step by step -------------------------------------------------------------------

const std::vector<StudioGenre>& studio_genres() {
    static const std::vector<StudioGenre> genres = {
        {"Platformer", "Jump, land, again", "A body that jumps, gaps that ask for it, a goal across them. The genre where game feel shows most.", 0, 4, 5, 3, 4, "Feel engineer", "Phaser 3, in the browser"},
        {"Puzzle", "One rule, every way to turn it", "One rule the player learns, then every way to turn it. The craft is in the order of the puzzles.", 4, 4, 2, 2, 5, "Level designer", "Phaser 3, in the browser"},
        {"Shooter", "Dodge, aim, survive", "Things to dodge and things to hit, in waves that grow. Readability and feedback carry it.", 3, 3, 5, 4, 3, "Feel engineer", "Phaser 3, in the browser"},
        {"Runner", "Never stop moving", "The world moves; the player answers it. One or two verbs, rising speed, a score to beat.", 1, 5, 4, 3, 2, "Systems & economy", "Phaser 3, in the browser"},
        {"Cozy", "Calm loops, small joys", "Nothing to lose, much to grow: small tasks that add up, and rewards you can see.", 2, 3, 2, 4, 2, "Game designer", "Phaser 3, in the browser"},
        {"Roguelike", "A new map every run", "Runs that end, and something that stays between them. Rooms made by rules, choices that matter.", 3, 2, 3, 3, 4, "Systems & economy", "Phaser 3, in the browser"},
        {"Rhythm", "Play on the beat", "Inputs on the music's beat, judged to the frame. Sound and timing are the whole game.", 1, 3, 5, 2, 3, "Sound designer", "Phaser 3, in the browser"},
        {"Your own", "Say it; the Captain shapes it", "No genre to start from: the sentence decides, and the Captain says what it borrows from where.", 0, 3, 3, 3, 3, "Game designer", "Chosen from your sentence"},
    };
    return genres;
}

const std::vector<StudioVerb>& studio_verbs() {
    static const std::vector<StudioVerb> verbs = {
        {"Jump", "Up, over, across"}, {"Dash", "A burst, then a breath"}, {"Grab", "Hold, swing, let go"},
        {"Shoot", "Aim at what moves"}, {"Swap", "Trade places with the world"},
    };
    return verbs;
}

const std::vector<StudioPalette>& studio_palettes() {
    static const std::vector<StudioPalette> palettes = {
        {"Night", {"#0C1626", "#2B5D66", "#7FD1A2", "#E8C36A", "#EDF2F6"}, {"night", "deep", "mint", "glow", "light"}},
        {"Dusk", {"#1A1226", "#5B3A6E", "#E58A8A", "#F2C38B", "#F6EFE9"}, {"dusk", "plum", "rose", "peach", "light"}},
        {"Forest", {"#10180F", "#2E4A2A", "#7FA65A", "#D9C27A", "#EEF0E2"}, {"shade", "moss", "leaf", "straw", "light"}},
        {"Ink", {"#111111", "#3A3A3A", "#8A8A8A", "#D94F3D", "#F4F1EA"}, {"ink", "graphite", "grey", "red", "paper"}},
    };
    return palettes;
}

const char* const kStudioSessions[4] = {"1 min", "5 min", "15 min", "An hour"};
const char* const kStudioLooks[4] = {"Pixel", "Vector", "Hand-drawn", "Low-poly"};

std::string studio_feeling_words(float feeling) {
    return feeling < 0.2f ? "Calm" : feeling < 0.45f ? "Calm, a little tense" : feeling < 0.7f ? "Tense, with rests" : "Tense";
}

std::string studio_difficulty_words(float difficulty) {
    return difficulty < 0.25f ? "Gentle" : difficulty < 0.5f ? "Forgiving" : difficulty < 0.75f ? "Fair, but firm" : "Demanding";
}

std::string studio_verb_words(const StudioChoices& choices) {
    if (!choices.own_verb.empty()) return choices.own_verb;
    const auto& verbs = studio_verbs();
    return verbs[static_cast<size_t>(std::clamp(choices.verb, 0, static_cast<int>(verbs.size()) - 1))].name;
}

std::vector<TuningValue> studio_feel_values(const StudioChoices& choices) {
    const double f = std::clamp(choices.feeling, 0.0f, 1.0f), d = std::clamp(choices.difficulty, 0.0f, 1.0f);
    const auto step = [](double value, double by) { return std::round(value / by) * by; };
    // Calm floats, tense snaps; gentle forgives, demanding does not.
    return {
        {"jump_velocity", step(460 + 140 * f, 10), 200, 900, 10, "How high a jump goes"},
        {"gravity_fall", step(1.15 + 0.6 * f, 0.05), 0.5, 3, 0.05, "How much heavier the fall is than the rise"},
        {"coyote_ms", step(140 - 120 * d, 10), 0, 200, 10, "A jump still counts this long after the ledge"},
        {"jump_buffer_ms", step(150 - 100 * d, 10), 0, 200, 10, "A press this long before landing still jumps"},
        {"screen_shake", step(0.05 + 0.35 * f, 0.05), 0, 1, 0.05, "How much the screen shakes on impact"},
        {"enemy_speed", step(0.7 + 0.7 * d, 0.05), 0.3, 2, 0.05, "How fast what hurts moves, against the player"},
    };
}

std::string studio_choices_prompt(const StudioChoices& choices) {
    const auto& genres = studio_genres();
    const auto& genre = genres[static_cast<size_t>(std::clamp(choices.genre, 0, static_cast<int>(genres.size()) - 1))];
    const auto& palette = studio_palettes()[static_cast<size_t>(std::clamp(choices.palette, 0, static_cast<int>(studio_palettes().size()) - 1))];
    std::ostringstream out;
    out << "\nWHAT THE PERSON CHOSE, STEP BY STEP (Nebula; it is a game: \"game\": true)\n"
        << "- Genre: " << genre.name << (std::string(genre.name) == "Your own" ? " (the sentence decides)" : "") << "\n"
        << "- Core verb: " << studio_verb_words(choices) << " (the bible's verb, in the person's language)\n"
        << "- Feeling: " << studio_feeling_words(choices.feeling) << "; difficulty: " << studio_difficulty_words(choices.difficulty) << "\n"
        << "- Session: " << kStudioSessions[std::clamp(choices.session, 0, 3)] << "\n"
        << "- Look: " << kStudioLooks[std::clamp(choices.look, 0, 3)] << ", palette " << palette.name << "\n"
        << "- Crew besides game-designer, feel-engineer and playtester: ";
    if (choices.crew.empty()) out << "none added";
    for (size_t i = 0; i < choices.crew.size(); ++i) out << (i ? ", " : "") << choices.crew[i];
    out << "\nThese are settled: fill the bible from them, give exactly that crew in agents, and ask no question they answer. tuning.json and style-lock.json are already in the folder from these choices; the tasks use them.\n";
    return out.str();
}

std::string studio_tuning_json(const StudioChoices& choices) {
    nlohmann::ordered_json out = nlohmann::ordered_json::object();
    for (const auto& value : studio_feel_values(choices)) {
        const bool whole = value.step >= 1;
        out[value.name] = {{"value", whole ? nlohmann::ordered_json(static_cast<long long>(std::llround(value.value))) : nlohmann::ordered_json(std::round(value.value * 100) / 100)},
                           {"min", value.min}, {"max", value.max}, {"step", value.step}, {"note", value.note}};
    }
    return out.dump(2) + "\n";
}

std::string studio_style_lock_json(const StudioChoices& choices) {
    const auto& palette = studio_palettes()[static_cast<size_t>(std::clamp(choices.palette, 0, static_cast<int>(studio_palettes().size()) - 1))];
    nlohmann::ordered_json out;
    out["palette"] = nlohmann::ordered_json::array();
    for (int i = 0; i < 5; ++i) out["palette"].push_back({{"name", palette.names[i]}, {"hex", palette.hex[i]}});
    const int look = std::clamp(choices.look, 0, 3);
    if (look == 0) out["grid"] = 16, out["scale"] = 3;
    out["look"] = kStudioLooks[look];
    out["light"] = "from the top left";
    out["outline"] = look == 0 ? "1 px, the darkest colour" : look == 1 ? "none: shapes meet by colour" : "a soft dark line";
    return out.dump(2) + "\n";
}

} // namespace stellar