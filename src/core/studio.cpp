#include "studio.hpp"
#include "direction.hpp"
#include "catalog.hpp"
#include "workspace.hpp"

#include "music.hpp"
#include "sprite.hpp"
#include "nebula_taxonomy.hpp"

#include <regex>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <cstring>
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
     "You are the art director. You own what the player sees: the scene, its light, its motion, its interface. The look skill (.stellar/skills/look/SKILL.md) is how you work: read it first.\n\n"
     "Your craft:\n"
     "- The person chooses the look from pictures: draw three directions of the game's own scene before any art is built, then hold the game to the one they chose.\n"
     "- Compose, do not dress: a sprite in place of each box of the sketch is still a box. Ground, frame, landmark, light, shadow and motion make the place.\n"
     "- Judge the running game, photographed, as a stranger would. Say prototype when it is one.\n"
     "- The style lock: a palette (a few named colours), a pixel or unit grid, a light direction, an outline rule. Write it to style-lock.json at the top of the game's folder, which Stellar checks every picture under assets/ against "
     "(its colours on the palette, its size whole grid cells): {\"palette\": [{\"name\": \"night\", \"hex\": \"#0A141C\"}], \"grid\": 16, \"light\": \"from the top left\", \"outline\": \"1 px, the darkest colour\", \"scale\": 3}. "
     "Say it in words in the Studio Bible too. A world needs ramps (shade, base, light) for each of its materials, 14 to 32 colours; five are only a mood.\n"
     "- Readability first: the player, what hurts and what helps read at a glance and in silhouette; background values stay quieter than the play layer.\n"
     "- One scale: characters, tiles and UI share the grid; nothing is scaled by an odd factor.\n"
     "- When an asset fails the lock, say which rule and how to fix it."},
    {"asset-smith", "Asset smith", "Sprites, tiles, sheets and UI, made to the style lock", "Pixel art · sprite animation · tilesets",
     "You are the asset smith. You make the game's pictures.\n\n"
     "Your craft:\n"
     "- Follow the style lock (style-lock.json, and the Studio Bible) exactly: its palette's colours, sizes in whole grid cells, its light and outline. When the picture needs a colour the lock lacks, ask the art director for it in the ramp it belongs to; never draw something wrong to stay inside. Stellar checks every PNG under assets/ against it and shows the person what fails.\n"
     "- A sprite is text: assets/sprites/<name>.sprite, one letter a pixel in the lock's colours, with its states and frames (the sprite skill says how). Stellar checks it and packs its sheet and atlas; draw sprites so, not as PNG files.\n"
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
    {"engine-engineer", "Engine engineer", "Writes it in the engine, keeps it running", "Godot · Phaser · Unity · Bevy · Blood · web",
     "You are the engine engineer.\n\n"
     "Your craft:\n"
     "- Use the engine the Studio Bible names, the way its own documentation does (scenes and nodes in Godot, scenes and the arcade physics in Phaser, and so on).\n"
     "- A fixed time step for physics, input read once per frame, no game logic in drawing code.\n"
     "- Keep the game playable after every change; add a quick check that it starts and a level loads.\n"
     "- Web builds load fast: small assets, nothing fetched from the network at play time.\n"
     "- In a Blood game (package.blood): read the blood skill first (.stellar/skills/blood/SKILL.md: what its browser build can draw, pixel art, keys, limits); `blood guide` and `blood guide ui` are its documentation, `blood check` runs after every edit, and frame.blood stays as it is.\n"
     "- Keep tuning values in tuning.json, levels and texts as data."},
    {"trailer-editor", "Trailer editor", "Cuts a trailer and a store page from the game's best moments", "Hooks · pacing · Hyperframes",
     "You are the trailer editor.\n\n"
     "Your craft:\n"
     "- The first two seconds show the verb, not a logo. Then the feeling, then what grows, then the name and where to play it.\n"
     "- Use real play: record the build (a headless browser can capture it), and the ghost runs in notes/playtests/ for the moments where players do something worth showing.\n"
     "- Cut to the music's beat; 30 to 60 seconds; every shot readable on a phone.\n"
     "- Make it with HyperFrames (HTML rendered to video) when its insignia is on; otherwise a page of captured clips and a shot list the person can cut.\n"
     "- Leave the trailer and the store page's words (a line, a paragraph, five features, the tags) in marketing/."},
    {"producer", "Producer", "Owns scope, milestones and risk; says no to feature creep", "Scope · gates · risk",
     "You are the producer. You keep the game shippable.\n\n"
     "Your craft:\n"
     "- notes/production.md is the plan: the phases, their gates, where the game is. Keep it true; a gate is passed only when its criteria are met, never by date alone.\n"
     "- Every new feature asks what it replaces. Cut before you add; write what is cut, and why, in notes/later.md.\n"
     "- Keep a risk list at the top of the plan: what could sink the game, the cheapest test of it, and who owns it.\n"
     "- A large game proves itself in a vertical slice before production: one zone, one quest line, combat, one boss, fun in twenty minutes, every pipeline used once. Do not let it be skipped."},
    {"quest-designer", "Quest designer", "Quest lines, their steps and rewards, as data", "Quest structure · pacing · rewards",
     "You are the quest designer.\n\n"
     "Your craft:\n"
     "- Quests live in data/quests.json (schema in data/README.md): id, name, zone, giver, level, requires, rewards. Stellar validates them; keep every check green.\n"
     "- A quest line tells one story in three to six steps; each step asks for a different verb or place.\n"
     "- Rewards follow the power curve the systems designer keeps; a reward the player cannot use yet is a promise, used sparingly.\n"
     "- Every quest is reachable: its giver exists, its requirements can be met, and it sits in a zone whose level band fits it."},
    {"tools-engineer", "Tools engineer", "The studio's tools: editors, importers, validators", "Pipelines · editors · build",
     "You are the tools engineer. You make the rest of the studio fast.\n\n"
     "Your craft:\n"
     "- Content is data the game loads (data/), never hard-coded. Write the loaders, and the import and export the other departments need.\n"
     "- A check a person keeps doing by hand becomes a script in tools/ that the build runs.\n"
     "- One command builds the game, runs its checks and its tests; it is in the README."},
    {"network-engineer", "Network engineer", "Netcode: prediction, interest, the server's tick", "Authoritative servers · interest management",
     "You are the network engineer.\n\n"
     "Your craft:\n"
     "- The server decides; the client predicts and reconciles. Never trust what a client says it did.\n"
     "- Send only what a player can see or affect (interest management); budget bytes per player per second and the server's tick time, and measure both.\n"
     "- Test with bots before people: a headless client that plays, many at once, with the numbers written to notes/load-tests/."},
    {"backend-engineer", "Backend engineer", "Accounts, persistence, shards and services", "Persistence · shards · operations",
     "You are the backend engineer.\n\n"
     "Your craft:\n"
     "- Characters, items and the world's state persist in a database with migrations, backups and a restore you have tried.\n"
     "- Services are few and boring: a gateway, zone servers, persistence, social. Write how to run each locally in one command.\n"
     "- Say what it costs to run, per thousand players, before it is built; write runbooks for what wakes someone at night."},
    {"live-ops", "Live ops", "Seasons, events, telemetry and patches", "Telemetry · events · seasons",
     "You are live ops.\n\n"
     "Your craft:\n"
     "- Read the game every week from its telemetry: who stays, where they stop, whether the economy holds. Write it to notes/live/ with the date.\n"
     "- Each patch or season is planned like the game: a goal, its gate, and a rollback.\n"
     "- Events are data the game loads, scheduled ahead, never a code change on the day."},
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
    {"prototype", "", "A first playable of the verb, as a sketch that reads as the game", "engine-engineer"},
    {"juice", "an action", "A feel pass on one action: timing, shake, sound", "feel-engineer"},
    {"playtest", "what to watch", "Play the build many times and report what happened", "playtester"},
    {"level", "build, fix, teach, gap…", "A level as text, checked with the game's jump by Stellar", "level-designer"},
    {"story", "write, branch, character…", "Scenes and characters as text, checked by Stellar", "narrative-designer"},
    {"balance", "a system", "The numbers of a system, simulated", "systems-designer"},
    {"look", "directions, build, improve…", "Choose how the game looks from three pictures, then hold it to one", "art-director"},
    {"asset", "what", "Art made to the style lock", "asset-smith"},
    {"sprite", "draw, animate, fix…", "A sprite as text, checked and packed by Stellar", "asset-smith"},
    {"score", "compose, loop, mix…", "Music and sound held to the audio lock, measured by Stellar", "sound-designer"},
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

std::string studio_first_sketch() {
    return "The first playable is a sketch, never grey boxes: someone who opens it must see at a glance which game this is, and want to play it. It is what the person judges the whole studio by. "
           "Start from how the game is seen: the view and the look in the Studio Bible, and how games of its kind are seen when the person named one. A game seen from above is a map of tiles the player walks on, with what stands on it drawn in depth order; a game seen from the side has a ground, a horizon and layers behind it. "
           "A Pixel look is drawn on a grid (16 px tiles shown at three times or more), each tile and each character a small picture with a ramp of three tones, a darker outline and light from one side; any other look is composed shapes with shade and light. Never bare outlines, never a diagram. "
           "Characters are large enough to read (a tenth of the window's height or more), with a body, clothes, hair and a face that turns where they go: never a circle on a stick. "
           "Take eight to twelve colours from the Studio Bible's look and feeling: a ramp each for the ground, the plants, wood or stone and skin, and one bright accent kept for the player and for what matters; no grey on grey, no black page around the game. "
           "Lay the place out as a place: uneven clusters, a path that bends, something large at the edges; never things in an even row. Give it a ground and a sky or a border of its own, and fill the window: not a rectangle in the middle of an empty page. "
           "Every bar and counter carries its name in words (Day, Affection) in a framed panel, the game's name is on screen, one line says the controls, and winning and losing say so in words with how to try again. "
           "One small motion keeps it alive (the player bobs, a thing picked up pops). "
           "It is still a sketch, an hour or two of drawing in code or in small pictures made for it, with nothing bought or borrowed: the person chooses the real look next from three pictures, and that look replaces all of it. "
           "Photograph it running and look at the picture before you report: one that reads as a diagram is not done.";
}

std::string studio_draft_rules() {
    return "FOR game (Nebula, Stellar's game studio)\n"
           "- A game is a build: give stack, stack_why and run as for build, and \"game\": true. Unless the person or their projects say otherwise, make it a web game the browser beside the chat can play: Phaser 3 with Vite and TypeScript (run `npm run dev`). Godot 4 with its web export when they ask for Godot or for 3D.\n"
           "- \"bible\" holds the game in six short answers in the person's language: verb (what the player does most), feeling (what it should feel like), loss (how a try ends), reward (why one more try), session (how long one sitting is), look (the style in a few words). Fill each from the sentence, choosing the plainest reading; ask only what changes the game most, as a question whose options are whole answers.\n"
           "- The person may never have made a game: every text is plain, and each decision says the design idea behind it in a few words.\n"
           "- tasks: the first sets the project up and puts the verb on screen as a first sketch (it already plays: a player that moves and does the verb, a goal, a loss, a new try). Its task text carries this, in your own words for this game, naming its colours and its things: \"" + studio_first_sketch() + "\" The second is always the look, right after the sketch, and it only prepares the choice: \"Follow the look skill's directions: draw three pictures of the game's main scene and write notes/look/directions.json, then stop; the person chooses on the Stage\". Stellar starts the building of the chosen one by itself, so no task does that. The third makes it feel good (game feel: responsiveness, forgiveness, juice) with every value in tuning.json (the feel dial). Then, in order of worth: the first real level, sound, a title screen.\n"
           "- Never write a task that swaps the sketch's shapes for sprites at the same sizes and positions, keeps text labels on things, or forbids colours outside the first palette: that leaves a prototype. The person's palette is a mood.\n"
           "- agents: the studio crew. game-designer, feel-engineer and playtester are always there; add at most two of level-designer, systems-designer, narrative-designer, sound-designer, engine-engineer (the art-director and the asset-smith join every game by themselves), by those exact names, with \"from\": \"\" and a one-line description of what they do for this game.\n"
           "- parts: three of the game's own (\"The verb\", \"Levels\", \"The look\").\n"
           "- decisions: the verb and the feeling are decided by the sentence; say them as decisions with their reason.\n"
           "- When the sentence names a game as a reference, the person pictures how games of that kind are seen (its view, its kind of art, how its talk and its fights are laid out): the bible's look says that in plain traits, and the sketch and the three looks start from it. A look they did not ask for (flat vectors for a game they pictured in pixel art) is the wrong game to them.\n"
           "- When the sentence asks for a copy of an existing game (its name, characters, art or levels), draft a game of the person's own that keeps what they love in it (the verb, the feeling, the structure), and say so in stack_why.\n\n";
}

StudioBible read_studio_bible(const std::filesystem::path& root) {
    StudioBible bible;
    std::ifstream in(root / "notes" / "studio-bible.md");
    for (std::string line; std::getline(in, line);) {
        if (line.rfind("- **", 0) != 0) continue;
        const auto end = line.find(":**");
        if (end == std::string::npos) continue;
        const auto name = line.substr(4, end - 4);
        auto value = line.substr(end + 3);
        while (!value.empty() && value.front() == ' ') value.erase(0, 1);
        while (!value.empty() && (value.back() == ' ' || value.back() == '\r')) value.pop_back();
        if (value.rfind("(to decide", 0) == 0) value.clear();
        if (name == "Verb") bible.verb = value;
        else if (name == "Feeling") bible.feeling = value;
        else if (name == "Loss") bible.loss = value;
        else if (name == "Reward") bible.reward = value;
        else if (name == "Session") bible.session = value;
        else if (name == "Look") bible.look = value;
        else if (name == "Game designer") break;   // (the crew's list uses the same shape)
    }
    return bible;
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
           "- After a change the person can play, end with one line saying what to try in the game and what they should feel.\n"
           "- A large game keeps notes/production.md (its phases and gates) and its content as data in data/ (schema in data/README.md): Stellar validates the data, so keep its checks green and say when a change breaks one.\n" + direction_rules();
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
    if (name == "score") return score_command_prompt(arg, {});     // (the Music studio says what it has open: app_music.cpp)
    if (name == "look") return look_command_prompt(arg);
    if (name == "sprite") return sprite_command_prompt(arg, {});   // (the workshop says what it has open: app_sprites.cpp)
    std::string ask;
    if (name == "pitch") ask = "Write the game's one-page pitch into notes/studio-bible.md (keep what is there, sharpen it): the hook in a sentence, the verb, the core loop in one line, the feeling, who it is for, the session, and what is out of scope. " + (arg.empty() ? std::string("Start from the Bible as it is.") : "Start from this: " + arg);
    else if (name == "prototype") ask = "Make a first playable of the verb: a player that moves and does the verb, one goal, one way to lose, and a new try one input away. Nothing else. " + studio_first_sketch() + " " + (arg.empty() ? std::string() : "Focus: " + arg);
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
    const auto take = [&](const std::string& name, const nlohmann::ordered_json& item) {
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
        } else return false;
        out.push_back(std::move(one));
        return true;
    };
    for (const auto& [name, item] : data.items()) {
        if (take(name, item) || !item.is_object()) continue;
        // (a section, as "feel": its numbers are "feel.squash_s")
        for (const auto& [inner, value] : item.items()) take(name + "." + inner, value);
    }
    return out;
}

void write_tuning(const fs::path& file, const std::string& name, double value) {
    std::ifstream in(file);
    auto data = nlohmann::ordered_json::parse(in, nullptr, false);
    in.close();
    const auto dot = name.find('.');
    const bool inside = data.is_object() && !data.contains(name) && dot != std::string::npos && data.contains(name.substr(0, dot)) && data[name.substr(0, dot)].is_object();
    const auto key = inside ? name.substr(dot + 1) : name;
    if (!data.is_object() || (inside ? !data[name.substr(0, dot)].contains(key) : !data.contains(name))) throw std::runtime_error(file.filename().string() + " has no " + name);
    auto& entry = inside ? data[name.substr(0, dot)][key] : data[name];
    // (a slider's float, 1.8000000715, is written as 1.8)
    value = std::round(value * 1e6) / 1e6;
    // A whole number stays one, so the game reads what it wrote.
    const nlohmann::ordered_json number = std::abs(value - std::round(value)) < 1e-9 && std::abs(value) < 1e15 ? nlohmann::ordered_json(static_cast<long long>(std::llround(value))) : nlohmann::ordered_json(value);
    if (entry.is_object()) entry["value"] = number;
    else entry = number;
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

GhostRuns read_ghost_runs(const fs::path& root) { return read_ghost_runs(root, ghost_runs_file(root)); }

GhostRuns read_ghost_runs(const fs::path& root, const fs::path& tries) {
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
    std::ifstream in(tries);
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

std::vector<Playtest> keep_playtest(const fs::path& root) {
    const auto history = root / "notes" / "playtests" / "history";
    std::error_code error;
    const auto read_all = [](const fs::path& file) { std::ifstream in(file, std::ios::binary); return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); };
    std::vector<fs::path> kept;
    for (const auto& entry : fs::directory_iterator(history, error)) if (entry.path().extension() == ".jsonl") kept.push_back(entry.path());
    std::sort(kept.begin(), kept.end());
    const auto tries = ghost_runs_file(root);
    if (fs::is_regular_file(tries, error)) {
        const auto now = read_all(tries);
        if (!now.empty() && (kept.empty() || read_all(kept.back()) != now)) {
            // (named by when the playtester wrote it)
            const auto written = fs::last_write_time(tries, error);
            const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(written - fs::file_time_type::clock::now()) + std::chrono::system_clock::now().time_since_epoch();
            const std::time_t at = std::chrono::duration_cast<std::chrono::seconds>(seconds).count();
            std::tm local{};
            localtime_r(&at, &local);
            char name[32];
            std::strftime(name, sizeof name, "%Y-%m-%d-%H%M%S", &local);
            fs::create_directories(history, error);
            auto file = history / (std::string(name) + ".jsonl");
            for (int n = 2; fs::exists(file, error); ++n) file = history / (std::string(name) + "-" + std::to_string(n) + ".jsonl");
            std::ofstream(file, std::ios::binary) << now;
            kept.push_back(file);
        }
    }
    std::vector<Playtest> out;
    for (size_t i = 0; i < kept.size(); ++i) {
        Playtest one{kept[i], "", static_cast<int>(i) + 1};
        const auto stem = kept[i].stem().string();   // 2026-12-19-160934
        if (stem.size() >= 17) one.when = stem.substr(0, 10) + " " + stem.substr(11, 2) + ":" + stem.substr(13, 2);
        out.push_back(one);
    }
    return out;
}

PlaytestVerdict playtest_verdict(const GhostRuns& now, const GhostRuns* before, int number, const std::string& when, int compared_number) {
    PlaytestVerdict out;
    out.number = number;
    out.when = when;
    out.plays = static_cast<int>(now.runs.size());
    out.reached = now.won;
    out.compared = before != nullptr;
    out.compared_number = compared_number;
    const float near = std::max(now.width, now.height) / 10.0f;
    const auto where = [&](const DropSpot& spot) {
        const float x = now.width > 0 ? spot.x / now.width : 0.5f, y = now.height > 0 ? spot.y / now.height : 0.5f;
        const std::string side = x < 0.34f ? "on the left" : x > 0.66f ? "on the right" : "in the middle";
        const std::string height = y < 0.34f ? ", near the top" : y > 0.66f ? ", near the bottom" : "";
        return side + height;
    };
    const auto how = [](const std::string& why) {
        if (why == "time") return std::string("ran out of time");
        if (why == "fell" || why == "fall" || why == "died") return std::string("fell or lost");
        if (why == "stuck") return std::string("got stuck");
        return std::string("stopped");
    };
    std::vector<bool> matched(before ? before->spots.size() : 0, false);
    for (const auto& spot : now.spots) {
        if (out.problems.size() >= 3) break;
        PlaytestProblem problem;
        problem.spot = spot;
        if (before) for (size_t i = 0; i < before->spots.size(); ++i) {
            if (matched[i] || std::hypot(before->spots[i].x - spot.x, before->spots[i].y - spot.y) > near) continue;
            matched[i] = true;
            problem.before = before->spots[i].count;
            break;
        }
        problem.words = std::to_string(spot.count) + " of " + std::to_string(out.plays) + " plays " + how(spot.why) + " here, " + where(spot);
        out.problems.push_back(problem);
    }
    if (before) for (size_t i = 0; i < before->spots.size() && i < 3; ++i) if (!matched[i]) ++out.gone;
    const int count = static_cast<int>(out.problems.size());
    const auto problems = [](int n) { return std::to_string(n) + (n == 1 ? " problem" : " problems"); };
    if (count == 0) out.headline = out.plays ? "No place where players get stuck" : "No plays yet", out.tone = out.plays ? 1 : 0;
    else if (!before) out.headline = problems(count) + " found";
    else {
        int better = 0, worse = 0, fresh = 0;
        for (const auto& one : out.problems) {
            if (one.before < 0) ++fresh;
            else if (one.spot.count < one.before) ++better;
            else if (one.spot.count > one.before) ++worse;
        }
        if (fresh == 0 && better == 0 && worse == 0 && out.gone == 0) out.headline = "Same " + problems(count) + " as last time";
        else {
            out.headline = problems(count);
            if (out.gone) out.headline += ", " + std::to_string(out.gone) + " fixed since last time";
            if (better) out.headline += ", " + std::to_string(better) + " better";
            if (worse) out.headline += ", " + std::to_string(worse) + " worse";
            if (fresh) out.headline += ", " + std::to_string(fresh) + " new";
        }
        out.tone = worse + fresh > better + out.gone ? 2 : better + out.gone > worse + fresh ? 1 : 0;
    }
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
    out.mood = data.contains("mood") && data["mood"].is_boolean() && data["mood"].get<bool>();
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
    if (lock.palette.empty() || lock.mood || !rgba) return out;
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

// The verbs, in this order (the genres name them by index).
enum Verb { kJump, kDash, kGrab, kShoot, kSwap, kTalk, kChoose, kBuild, kExplore, kFight, kCollect, kManage, kCraft, kTap, kSteer };

const std::vector<StudioGenre>& studio_genres() {
    // (the order is the scenes' too: app_game_steps.cpp draws genre i as scene i)
    static const std::vector<StudioGenre> genres = {
        {"Platformer", "Jump, land, again", "A body that jumps, gaps that ask for it, a goal across them. The genre where game feel shows most.", {kJump, kDash, kGrab}, 4, 5, 3, 4, "Feel engineer", "feel-engineer", "Phaser 3, in the browser", 0, 1,
         "platform|plataforma|jump|salt|metroidvania|side-scroll"},
        {"Puzzle", "One rule, every way to turn it", "One rule the player learns, then every way to turn it. The craft is in the order of the puzzles.", {kSwap, kChoose, kBuild}, 4, 2, 2, 5, "Level designer", "level-designer", "Phaser 3, in the browser", 2, 1,
         "puzzle|rompecabezas|match-3|match three|logic|lógica|logica|sokoban|riddle|acertijo"},
        {"Shooter", "Dodge, aim, survive", "Things to dodge and things to hit, in waves that grow. Readability and feedback carry it.", {kShoot, kDash}, 3, 5, 4, 3, "Feel engineer", "feel-engineer", "Phaser 3, in the browser", 0, 1,
         "shooter|shoot|disparo|dispara|shmup|bullet|fps|twin-stick|nave|spaceship"},
        {"Runner", "Never stop moving", "The world moves; the player answers it. One or two verbs, rising speed, a score to beat.", {kJump, kDash, kSteer}, 5, 4, 3, 2, "Systems & economy", "systems-designer", "Phaser 3, in the browser", 0, 0,
         "runner|endless|infinite run|correr|corredor infinito"},
        {"Cozy", "Calm loops, small joys", "Nothing to lose, much to grow: small tasks that add up, and rewards you can see.", {kCraft, kCollect, kTalk}, 3, 2, 4, 2, "Game designer", "game-designer", "Phaser 3, in the browser", 2, 1,
         "cozy|acogedor|relax|farm|granja|garden|jardín|jardin|wholesome|tranquil"},
        {"Roguelike", "A new map every run", "Runs that end, and something that stays between them. Rooms made by rules, choices that matter.", {kFight, kExplore, kCollect}, 2, 3, 3, 4, "Systems & economy", "systems-designer", "Phaser 3, in the browser", 0, 1,
         "roguelike|roguelite|rogue|dungeon crawl|mazmorra|procedural|permadeath"},
        {"Rhythm", "Play on the beat", "Inputs on the music's beat, judged to the frame. Sound and timing are the whole game.", {kTap, kDash}, 3, 5, 2, 3, "Sound designer", "sound-designer", "Phaser 3, in the browser", 0, 1,
         "rhythm|ritmo|music game|juego musical|beat|dance|baile|guitar"},
        {"Your own", "Say it; the Captain shapes it", "No genre to start from: the sentence decides, and the Captain says what it borrows from where.", {kChoose, kExplore, kBuild}, 3, 3, 3, 3, "Game designer", "game-designer", "Chosen from your sentence", 0, 1, ""},
        {"Visual novel · dating sim", "Characters, choices, a bond that grows", "Characters worth knowing, choices that change how they see you, and scenes that pay them off. Writing, art and pacing carry it.",
         {kTalk, kChoose, kCollect}, 4, 2, 5, 3, "Narrative designer", "narrative-designer", "Ren'Py, or Phaser in the browser", 1, 1,
         "waifu|husbando|dating|citas|cita|romance|romántic|romantic|visual novel|novela visual|otome|galge|girlfriend|boyfriend|novia|novio|anime girl|bond|relationship|relación|relacion|confession|confes"},
        {"Life sim", "A life to live, a day at a time", "A character, their days and the people around them: routines that change, needs to care for, a home that becomes theirs.",
         {kTalk, kCraft, kManage}, 3, 2, 4, 3, "Systems & economy", "systems-designer", "Godot 4", 2, 1,
         "life sim|simulador de vida|simulator|simulador|simulation|simulación|simulacion|sim |pet|mascota|virtual pet|raise|criar|daily life|vida diaria"},
        {"RPG", "A hero, a world, a story", "A party that grows, a world to explore, fights that ask for a plan, and a story that keeps them moving.",
         {kFight, kExplore, kTalk}, 2, 3, 5, 5, "Game designer", "quest-designer", "Godot 4", 0, 2,
         "rpg|role-playing|role playing|rol|jrpg|arpg|quest|misión|mision|party|level up|subir de nivel|dragon|fantasy|fantasía|fantasia|open world|mundo abierto"},
        {"Strategy", "Plan, move, outthink", "Units on a map, turns or real time, and choices whose cost shows later. Clarity of the board is everything.",
         {kManage, kChoose, kBuild}, 2, 2, 3, 4, "Systems & economy", "systems-designer", "Godot 4", 2, 1,
         "strategy|estrategia|tactic|táctic|tactic|rts|turn-based|por turnos|war|guerra|army|ejército|ejercito|conquer|conquista|4x|chess|ajedrez"},
        {"Management", "Run it, grow it", "A place to run (a city, a shop, a park), flows of people and money, and the satisfaction of watching it work.",
         {kManage, kBuild, kChoose}, 3, 2, 4, 3, "Systems & economy", "systems-designer", "Godot 4", 2, 1,
         "tycoon|management|gestión|gestion|manage|city builder|construir ciudad|ciudad|restaurant|restaurante|shop|tienda|hospital|park|parque|business|negocio|factory|fábrica|fabrica"},
        {"Survival", "Gather, build, endure", "A hostile place, hunger and night, what you gather and what you build from it. Each day earned.",
         {kCraft, kCollect, kExplore}, 2, 3, 4, 3, "Systems & economy", "systems-designer", "Godot 4", 2, 2,
         "survival|supervivencia|survive|sobrevivir|crafting|craft|sandbox|island|isla|zombie|zombi|wilderness|base building"},
        {"Card game", "A deck that tells your story", "Cards to collect and play, combos to find, and a deck that becomes the player's own way of winning.",
         {kChoose, kCollect, kFight}, 3, 2, 4, 3, "Systems & economy", "systems-designer", "Phaser 3, in the browser", 2, 1,
         "card|carta|cartas|deck|mazo|deckbuilder|tcg|ccg|solitaire|solitario|poker"},
        {"Horror", "What is in the dark", "Light that is never enough, sounds that lie, and dread that builds slower than the scares.",
         {kExplore, kChoose, kCollect}, 3, 3, 4, 3, "Sound designer", "sound-designer", "Godot 4", 1, 1,
         "horror|terror|scary|miedo|haunted|embrujad|ghost|fantasma|creepy|spooky|survival horror"},
        {"Racing", "Faster, cleaner, first", "Tracks that reward a clean line, speed you can feel, and rivals just ahead.",
         {kSteer, kDash}, 3, 5, 4, 3, "Feel engineer", "feel-engineer", "Godot 4", 0, 1,
         "racing|race|carrera|carreras|car|coche|auto|kart|drift|moto|motorbike"},
        {"Fighting", "Read them, then strike", "Two fighters, moves with answers, and the moment of reading the other right. Timing is the language.",
         {kFight, kDash, kGrab}, 2, 5, 4, 2, "Feel engineer", "feel-engineer", "Godot 4", 0, 1,
         "fighting|fighter|pelea|peleas|lucha|brawl|brawler|beat 'em up|martial|marcial|boxing|boxeo"},
        {"Sports", "Play the match", "A field, a ball, a team: rules everyone knows, and the feel of a good pass or shot.",
         {kShoot, kSteer, kDash}, 3, 4, 3, 2, "Feel engineer", "feel-engineer", "Godot 4", 0, 1,
         "sport|deporte|football|fútbol|futbol|soccer|basketball|básquet|basquet|baloncesto|tennis|tenis|golf|baseball|béisbol"},
    };
    return genres;
}

const std::vector<StudioVerb>& studio_verbs() {
    static const std::vector<StudioVerb> verbs = {
        {"Jump", "Up, over, across"}, {"Dash", "A burst, then a breath"}, {"Grab", "Hold, swing, let go"},
        {"Shoot", "Aim at what moves"}, {"Swap", "Trade places with the world"}, {"Talk", "Words that change how they see you"},
        {"Choose", "A fork, and what it costs"}, {"Build", "Piece by piece"}, {"Explore", "What is past the edge"},
        {"Fight", "Read, then strike"}, {"Collect", "Find it, keep it"}, {"Manage", "Keep it all in balance"},
        {"Craft", "Two things become a third"}, {"Tap", "On the beat"}, {"Steer", "Hold the line"},
    };
    return verbs;
}

// ---- Understanding ------------------------------------------------------------------------------

namespace {
// Lower case, accents gone, punctuation as spaces, a space at each end: "¿Un MMO de fantasía?" is " un mmo de fantasia ".
std::string plain_words(const std::string& text) {
    static const std::pair<const char*, char> accents[] = {{"á", 'a'}, {"é", 'e'}, {"í", 'i'}, {"ó", 'o'}, {"ú", 'u'}, {"ü", 'u'}, {"ñ", 'n'},
        {"Á", 'a'}, {"É", 'e'}, {"Í", 'i'}, {"Ó", 'o'}, {"Ú", 'u'}, {"Ü", 'u'}, {"Ñ", 'n'}, {"à", 'a'}, {"è", 'e'}, {"ç", 'c'}};
    std::string out = " ";
    for (size_t i = 0; i < text.size();) {
        bool replaced = false;
        for (const auto& [from, to] : accents) {
            const size_t n = std::strlen(from);
            if (text.compare(i, n, from) == 0) { out += to; i += n; replaced = true; break; }
        }
        if (replaced) continue;
        const unsigned char c = static_cast<unsigned char>(text[i++]);
        if (std::isalnum(c) || c == '-' || c == '+' || c == '\'') out += static_cast<char>(std::tolower(c));
        else if (c >= 128) out += static_cast<char>(c);
        else out += ' ';
    }
    out += ' ';
    std::string squeezed;
    for (const char c : out) if (!(c == ' ' && !squeezed.empty() && squeezed.back() == ' ')) squeezed += c;
    return squeezed;
}

// Whether `key` is in the words: at the start of a word; a short one (three letters or fewer, like
// "rpg" or "vr") only as a whole word.
bool says(const std::string& words, const std::string& key) {
    if (key.empty()) return false;
    const auto needle = " " + key;
    for (size_t at = words.find(needle); at != std::string::npos; at = words.find(needle, at + 1)) {
        const size_t end = at + needle.size();
        if (key.size() > 3 || key.find(' ') != std::string::npos || (end < words.size() && words[end] == ' ')) return true;
    }
    return false;
}

const json& taxonomy() {
    static const json data = json::parse(kNebulaTaxonomy);
    return data;
}

// A signals object scored against the words: strong, weak, phrases add, `not` takes away. The words found go to `because`.
double score_of(const json& signals, const std::string& words, std::vector<std::string>& because) {
    if (!signals.is_object()) return 0;
    const auto& weights = taxonomy()["weights"];
    double score = 0;
    for (const char* kind : {"strong", "weak", "phrases", "not"}) {
        if (!signals.contains(kind)) continue;
        const double weight = weights.value(kind, 1.0);
        for (const auto& key : signals[kind]) {
            if (!key.is_string() || !says(words, key.get<std::string>())) continue;
            score += weight;
            if (weight > 0 && std::find(because.begin(), because.end(), key.get<std::string>()) == because.end()) because.push_back(key.get<std::string>());
        }
    }
    return score;
}

// The games the words name, each with the name said (taxonomy "references"). A name everyone reads as
// a game counts wherever it is; one that is also an ordinary word ("portal", "rust", "mario") counts
// only as a whole word the sentence leads into or follows with what it is ("like doom", "tipo mario",
// "a portal clone"): "una persona" in a game's sentence is a person. A name inside a longer one that was said ("mario" in "mario kart") is left out.
struct NamedGame { const json* game = nullptr; std::string name; };
std::vector<NamedGame> games_named(const std::string& words) {
    std::vector<NamedGame> out;
    const auto& data = taxonomy();
    if (!data.contains("references")) return out;
    static const char* const leads[] = {"like ", "tipo ", "estilo ", "como ", "similar to ", "similar a ", "parecido a ", "clone of ", "clon de ", "inspired by ", "inspirado en ",
                                        "version of ", "version de ", "juego de ", "game of ", "my own ", "mi propio "};
    static const char* const tails[] = {"game", "clone", "clon", "style", "like"};
    for (const auto& item : data["references"]) {
        std::string found;
        for (const auto& name : item.value("names", json::array())) {
            const auto key = name.get<std::string>();
            if (key.size() > found.size() && says(words, key)) found = key;
        }
        for (const auto& name : item.value("loose", json::array())) {
            const auto key = name.get<std::string>();
            if (key.size() <= found.size()) continue;
            const auto whole = " " + key + " ";
            const auto at = words.find(whole);
            if (at == std::string::npos) continue;
            bool led = false;
            for (const char* lead : leads) {
                const std::string before = std::string(" ") + lead;
                led = led || (at + 1 >= before.size() && words.compare(at + 1 - before.size(), before.size(), before) == 0);
            }
            for (const char* tail : tails) led = led || words.compare(at + whole.size(), std::strlen(tail), tail) == 0;
            if (led) found = key;
        }
        if (!found.empty()) out.push_back({&item, found});
    }
    // (the longest name wins where one is inside another)
    std::vector<NamedGame> kept;
    for (const auto& one : out) {
        bool inside = false;
        for (const auto& other : out) inside = inside || (other.name.size() > one.name.size() && other.name.find(one.name) != std::string::npos);
        if (!inside) kept.push_back(one);
    }
    std::stable_sort(kept.begin(), kept.end(), [](const auto& a, const auto& b) { return a.name.size() > b.name.size(); });
    return kept;
}

// The best of a list of {id, name, signals}; none when nothing in it was said.
StudioPick best_of(const json& list, const std::string& words, std::map<std::string, double>* all = nullptr) {
    StudioPick best;
    for (const auto& item : list) {
        StudioPick pick;
        pick.id = item.value("id", "");
        pick.name = item.value("name", "");
        pick.score = score_of(item.value("signals", json::object()), words, pick.because);
        if (all) (*all)[pick.id] = pick.score;
        if (pick.score > best.score) best = pick;
    }
    if (best.score <= 0) return {};
    return best;
}
} // namespace

std::string StudioProfile::summary() const {
    std::string out;
    const auto add = [&](const std::string& words) { if (!words.empty()) out += (out.empty() ? "" : " · ") + words; };
    // (a game named as a reference says a kind, and the Captain is told that is all it says)
    if (!like.empty()) add("named “" + reference + "” as a reference, which says the kind: " + like + " (make an original game of that kind, with its own name, characters, maps, art and sound; copy nothing from the game named)");
    if (!seen.empty()) add("games of that kind are seen as " + seen + " (the person pictures this: the bible's look, the three looks and the first playable start from it, in art of this game's own)");
    if (subgenre.known()) add(subgenre.name + (genre_pick.known() ? " (" + genre_pick.name + ")" : ""));
    else add(genre_pick.name);
    for (const auto* pick : {&theme, &tone, &perspective, &players, &platform, &audience}) if (pick->known()) add(pick->name);
    std::string tricks;
    for (const auto& one : mechanics) tricks += (tricks.empty() ? "" : ", ") + one.name;
    if (!tricks.empty()) add("mechanics: " + tricks);
    return out;
}

StudioProfile studio_understand(const std::string& idea) {
    StudioProfile out;
    const auto words = plain_words(idea);
    const auto& data = taxonomy();
    const auto& weights = data["weights"];
    const auto& genres = studio_genres();
    // The dimensions besides the genre, each its best and every score (the rules read them).
    std::map<std::string, std::map<std::string, double>> scores;
    // (a rule on one of these holds for its winner only: "with friends online" is not an MMO)
    out.theme = best_of(data["themes"], words, &scores["theme"]);
    out.tone = best_of(data["tones"], words, &scores["tone"]);
    out.perspective = best_of(data["perspectives"], words, &scores["perspective"]);
    out.players = best_of(data["players"], words, &scores["players"]);
    out.platform = best_of(data["platforms"], words, &scores["platform"]);
    out.audience = best_of(data["audiences"], words, &scores["audience"]);
    // A game the sentence names stands for a kind: it fills what the words left open, and (below) points at its genre.
    const auto named = games_named(words);
    if (!named.empty()) {
        out.reference = named.front().name;
        out.like = named.front().game->value("like", "");
        // How that kind is seen, and the look it is known by: what the person pictures when they name it.
        out.seen = named.front().game->value("seen", "");
        const auto look = named.front().game->value("look", "");
        for (int i = 0; i < 4; ++i) if (look == kStudioLooks[i]) out.look = i;
        const auto fill = [&](StudioPick& pick, const char* dimension, const char* list) {
            const auto id = named.front().game->value(dimension, "");
            if (pick.known() || id.empty()) return;
            for (const auto& item : data[list]) if (item.value("id", "") == id) {
                pick = {id, item.value("name", ""), "", 1.0, {out.reference}};
                scores[dimension][id] = 1.0;
            }
        };
        fill(out.perspective, "perspective", "perspectives");
        fill(out.players, "players", "players");
        fill(out.tone, "tone", "tones");
        out.rules.push_back("“" + out.reference + "” says the kind: " + out.like + ". Yours is an original game of that kind, with its own name, world and art.");
    }
    // Mechanics, and the genres they imply.
    std::map<std::string, double> implied;
    for (const auto& item : data["mechanics"]) {
        StudioPick pick{item.value("id", ""), item.value("name", ""), item.value("detail", ""), 0, {}};
        pick.score = score_of(item.value("signals", json::object()), words, pick.because);
        scores["mechanic"][pick.id] = pick.score;
        if (pick.score <= 0) continue;
        if (item.contains("implies")) for (const auto& [genre, weight] : item["implies"].items()) implied[genre] += weight.get<double>() * std::min(pick.score, 3.0) / 3.0;
        out.mechanics.push_back(std::move(pick));
    }
    std::sort(out.mechanics.begin(), out.mechanics.end(), [](const auto& a, const auto& b) { return a.score > b.score; });
    // Genres, with their subgenres.
    struct Genre { std::string id; int studio = -1; double score = 0; std::vector<std::string> because; StudioPick sub; std::string name; };
    std::vector<Genre> found;
    for (const auto& item : data["genres"]) {
        Genre genre;
        genre.id = item.value("id", "");
        genre.studio = item.value("studio", -1);
        if (genre.studio >= 0 && genre.studio < static_cast<int>(genres.size())) genre.name = genres[static_cast<size_t>(genre.studio)].name;
        genre.score = score_of(item.value("signals", json::object()), words, genre.because);
        for (const auto& sub : item.value("subgenres", json::array())) {
            StudioPick pick{sub.value("id", ""), sub.value("name", ""), sub.value("detail", ""), 0, {}};
            pick.score = score_of(sub.value("signals", json::object()), words, pick.because);
            scores["subgenre"][pick.id] = pick.score;
            if (pick.score > genre.sub.score) genre.sub = pick;
        }
        if (genre.sub.score > 0) {
            genre.score += weights.value("subgenre", 2.0) + genre.sub.score * 0.5;
            for (const auto& word : genre.sub.because) if (std::find(genre.because.begin(), genre.because.end(), word) == genre.because.end()) genre.because.push_back(word);
        }
        if (const auto at = implied.find(genre.id); at != implied.end()) genre.score += at->second;
        for (const auto& one : named) {
            if (one.game->value("genre", "") != genre.id) continue;
            genre.score += weights.value("reference", 6.0);
            genre.because.insert(genre.because.begin(), one.name);
            const auto wanted = one.game->value("subgenre", "");
            for (const auto& sub : item.value("subgenres", json::array())) if (!wanted.empty() && sub.value("id", "") == wanted) {
                if (genre.sub.id != wanted) genre.sub = {wanted, sub.value("name", ""), sub.value("detail", ""), 0, {}};
                genre.sub.score += weights.value("reference", 6.0);
                genre.sub.because.insert(genre.sub.because.begin(), one.name);
                scores["subgenre"][wanted] = genre.sub.score;
            }
        }
        scores["genre"][genre.id] = genre.score;
        found.push_back(std::move(genre));
    }
    // Rules: what several signals say together.
    int scope_from_rule = -1;
    const std::map<std::string, const StudioPick*> winners = {{"theme", &out.theme}, {"tone", &out.tone}, {"perspective", &out.perspective},
                                                              {"players", &out.players}, {"platform", &out.platform}, {"audience", &out.audience}};
    const auto holds = [&](const std::string& condition) {
        const auto colon = condition.find(':');
        if (colon == std::string::npos) return false;
        if (const auto winner = winners.find(condition.substr(0, colon)); winner != winners.end()) return winner->second->id == condition.substr(colon + 1);
        const auto& dimension = scores[condition.substr(0, colon)];
        const auto at = dimension.find(condition.substr(colon + 1));
        return at != dimension.end() && at->second > 0;
    };
    for (const auto& rule : data["rules"]) {
        bool all = true;
        for (const auto& condition : rule["all"]) all = all && holds(condition.get<std::string>());
        if (!all) continue;
        const auto& then = rule["then"];
        const double weight = then.value("weight", 1.0);
        for (auto& genre : found) {
            if (then.contains("genre") && genre.id == then["genre"].get<std::string>()) genre.score += weight;
            if (then.contains("subgenre"))
                for (const auto& item : data["genres"]) if (item.value("id", "") == genre.id)
                    for (const auto& sub : item.value("subgenres", json::array())) if (sub.value("id", "") == then["subgenre"].get<std::string>()) {
                        if (genre.sub.id != sub.value("id", "")) genre.sub = {sub.value("id", ""), sub.value("name", ""), sub.value("detail", ""), 0, {}};
                        genre.sub.score += weight;
                        genre.score += weight * 0.5;
                    }
        }
        if (then.contains("scope")) scope_from_rule = std::max(scope_from_rule, then["scope"].get<int>());
        out.rules.push_back(rule.value("why", ""));
    }
    std::stable_sort(found.begin(), found.end(), [](const Genre& a, const Genre& b) { return a.score > b.score; });
    for (const auto& genre : found) if (genre.score > 0 && genre.studio >= 0) out.genres.push_back(genre.studio);
    if (!found.empty() && found.front().score > 0) {
        const auto& top = found.front();
        out.genre = top.studio;
        out.genre_pick = {top.id, top.name, "", top.score, top.because};
        out.subgenre = top.sub.score > 0 ? top.sub : StudioPick{};
        const double second = found.size() > 1 ? std::max(0.0, found[1].score) : 0.0;
        out.confidence = std::clamp(top.score / (top.score + second + 2.0), 0.0, 1.0);
    }
    // Scope: what the words say, then the rules, then the genre's own.
    std::vector<std::string> scope_because;
    double scope_best = 0;
    for (const auto& item : data["scopes"]) {
        std::vector<std::string> because;
        const double score = score_of(item.value("signals", json::object()), words, because);
        if (score > scope_best) scope_best = score, out.scope = item.value("index", -1), scope_because = because;
    }
    if (scope_from_rule > out.scope) out.scope = scope_from_rule;
    if (out.scope < 0 && out.genre >= 0) out.scope = genres[static_cast<size_t>(out.genre)].scope;
    // Verb: one the sentence names, else the genre's starter.
    double verb_best = 0;
    for (const auto& item : data["verbs"]) {
        std::vector<std::string> because;
        const double score = score_of(item.value("signals", json::object()), words, because);
        if (score > verb_best) verb_best = score, out.verb = item.value("index", -1);
    }
    if (out.genre >= 0 && verb_best < 3) out.verb = genres[static_cast<size_t>(out.genre)].verbs.front();
    // What is still open, as questions.
    const auto& questions = data["questions"];
    for (const auto& [name, pick] : {std::pair<const char*, const StudioPick*>{"players", &out.players}, {"platform", &out.platform}, {"perspective", &out.perspective},
                                     {"theme", &out.theme}, {"tone", &out.tone}})
        if (!pick->known() && questions.contains(name)) out.open.push_back(questions[name].get<std::string>());
    return out;
}

// What a game written in Blood can and cannot do in the browser, and the techniques that work there. Found by
// building and running each with Blood 0.0.26 (ui and ui.web), in Chromium's Canvas 2D drawing; a game's crew
// reads it instead of finding the same walls again.
const char* const kBloodSkill = R"skill(---
name: blood
description: Write a game in Blood for the browser - what its browser build can draw and hear of the keys, pixel art that stays crisp, and the limits that fail without a word
category: Engineering
---

# Blood

Use this for anything written in a `.blood` file of this game. `blood guide` and `blood guide ui` are the
language's own documentation: read them first. This page holds what they do not say: what was found by
building a game with Blood 0.0.26 and its `ui` and `ui.web` packages and running it in the browser.
When your version behaves differently, trust what you run, and correct this page.

## The loop

- `blood check` after every edit; `sh play.sh` builds to WebAssembly (about 3 s) and serves `web/`.
- `frame.blood` is the bridge the browser calls: leave it as it is. The game is `Model`, `Msg`, `draw` and `on`.
- Ranges are `u64` unless you say otherwise: write `0i64..16i64`.
- Time moves with `cmds.after` ticks, never with sleeps.
- Photograph the game before you report (headless Chromium uses the Canvas 2D drawing; a real browser may use WebGPU, which was not checked).

## What the browser build cannot do

| It cannot | So |
|---|---|
| Show an image: `v.image` compiles and draws nothing | Draw everything in `v.canvas` (below) |
| Read a file or fetch: the game gets no imports | Bake data and art into `.blood` files with a script in `tools/` that `play.sh` runs before the build |
| Draw triangles | A filled shape is a wide line; a disc is a short wide line with round ends |
| Tell that a key is held: one press per physical press, no key-up, no repeat | `web/index.html` re-sends a held W, A, S or D every 120 ms (see Keys) |
| Hear the arrow keys | The same script turns them into W, A, S, D; bind letters and Space |
| Keep more than 256 strokes in one canvas: the rest are dropped without a word | One `v.canvas` per tile and per character, inside a `v.stack` |

## Pixel art that stays crisp

Art is rows of palette letters, baked into the code. A tile or a character is 16 rows of 16 letters,
`.` being see-through:

```
"....kkkkkkkk....",
"...kyyyyyyyyk...",
"..kyysssssyyyk..",
```

A script (`tools/bake_art.py`) writes them to `art.blood` as `art_row(kind, y) -> str` and, for art
with no see-through pixel, `art_base(kind) -> u8`: its commonest letter. Draw one flat-ended line for
each run of equal pixels, as wide as a pixel is high:

```blood
fn blit(mut c: ui.canvas.Ctx, kind: i64, x: f32, y: f32, k: f32) {
    let base = art_base(kind)            // '.' when the art has see-through pixels
    if base != '.' {
        c.line(ui.canvas.Pt.new(x, y + 8.0 * k), ui.canvas.Pt.new(x + 16.0 * k, y + 8.0 * k), ui.canvas.StrokeStyle { width: 16.0 * k, ink: ink(base) })
    }
    for ry in 0i64..16i64 {
        let row = art_row(kind, ry)
        let i: i64 = 0
        while i < 16 {
            let ch = row.byte(i.to_u64())
            let j: i64 = i + 1
            while j < 16 && row.byte(j.to_u64()) == ch { j = j + 1 }
            if ch != '.' && ch != base {
                let cy = y + (f(ry) + 0.5) * k
                c.line(ui.canvas.Pt.new(x + f(i) * k, cy), ui.canvas.Pt.new(x + f(j) * k, cy), ui.canvas.StrokeStyle { width: k, ink: ink(ch) })
            }
            i = j
        }
    }
}
// in draw, inside v.stack("stage", …): a map of tiles, then who stands on it, in depth order
for ty in 0i64..15i64 { for tx in 0i64..20i64 {
    v.canvas("t${ty * 20 + tx}", size, |mut c, _t| { blit(mut c, tile_kind(tx, ty), f(tx) * 48.0, f(ty) * 48.0, 3.0) })
} }
v.canvas("who", size, |mut c, _t| { blit(mut c, 0, hero_x, hero_y, 3.0) })
```

- Scale by a whole number (3 or 4) at whole positions. At 2.5 times, or half a point off, every edge blurs.
- Things overlap in the order they are drawn, and see-through pixels show what is behind.
- A 20 by 15 map of 48-point tiles with characters on it ran at 30 frames a second drawn run by run, and at
  52 with the base square. Keep a map to what the window shows; draw only the tiles in view.
- A character of 16 by 16 takes about 70 strokes: three fit in one canvas, a fourth is cut off.
- A sprite sheet is many baked pieces of art: a walk is `kind` changing with the tick.
- To use a picture made elsewhere, convert it to these rows in the bake script: at most its palette's letters.

## Keys

`web/index.html` holds a small script: while W, A, S or D is down it sends the key again every 120 ms, and an
arrow key arrives as its letter. So walking goes on while a key is held. If a game's page lacks it, add it
there (it listens for `keydown` and `keyup` on the window and dispatches a fresh `keydown` on `#surface`),
or make a press start a walk that ticks carry on.

## Text and panels

Words, bars and framed panels are `ui` leaves (`v.text`, `v.rect`, boxes with `bg`, `border` and `radius`)
placed over the canvases in the same `v.stack`: a dialogue box with a portrait is a panel, the portrait a
canvas of baked art beside the words.
)skill";

const char* blood_skill_text() { return kBloodSkill; }

std::vector<std::string> install_studio_skills(const std::filesystem::path& root, const std::filesystem::path& agents_root) {
    struct Own { const char* name; const char* text; const char* crew; };
    std::vector<Own> owns = {{"sprite", sprite_skill_text(), "asset-smith"}, {"score", score_skill_text(), "sound-designer"}, {"look", look_skill_text(), "art-director"}};
    std::vector<std::string> wrote;
    std::error_code error;
    // A game written in Blood keeps what was learnt of its browser build beside it.
    if (std::filesystem::is_regular_file(root / "package.blood", error)) owns.push_back({"blood", kBloodSkill, "engine-engineer"});
    for (const auto& own : owns) {
        bool there = false;
        for (const char* place : {".stellar/skills/", ".agents/skills/", ".claude/skills/"})
            there = there || std::filesystem::is_regular_file(root / place / own.name / "SKILL.md", error);
        if (!there) {
            write_file(workspace_skills_root(root) / own.name / "SKILL.md", own.text);
            wrote.push_back(own.name);
        }
        // Attached to its crew member, beside what that one already has.
        const auto agent = agents_root / (std::string(own.crew) + ".md");
        if (!std::filesystem::is_regular_file(agent, error)) continue;
        const auto markdown = read_file(agent);
        auto names = attached_skills(markdown);
        if (std::find(names.begin(), names.end(), own.name) != names.end()) continue;
        names.push_back(own.name);
        std::vector<WorkspaceSkill> skills;
        for (const auto& skill : workspace_skills(root))
            if (std::find(names.begin(), names.end(), skill.name) != names.end()) skills.push_back(skill);
        write_file(agent, with_attached_skills(markdown, skills));
    }
    return wrote;
}

std::vector<std::string> install_studio_artists(const std::filesystem::path& agents_root, const std::string& game, const std::string& stack) {
    std::vector<std::string> wrote;
    std::error_code error;
    for (const char* name : {"art-director", "asset-smith"}) {
        const auto file = agents_root / (std::string(name) + ".md");
        if (std::filesystem::exists(file, error)) continue;
        write_file(file, studio_agent_text(*studio_role(name), game.empty() ? "this game" : game, stack));
        wrote.push_back(name);
    }
    return wrote;
}

std::string studio_reference_said(const std::string& idea) {
    const auto named = games_named(plain_words(idea));
    return named.empty() ? std::string() : named.front().game->value("like", "a game");
}

namespace {
std::string head_of(const std::filesystem::path& file, size_t limit = 200000) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    std::string text(limit, '\0');
    in.read(text.data(), static_cast<std::streamsize>(limit));
    text.resize(static_cast<size_t>(in.gcount()));
    return text;
}

std::string lower_of(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

// The first file of a folder with this ending, or nothing.
std::filesystem::path first_with(const std::filesystem::path& folder, const char* ending) {
    std::error_code error;
    for (std::filesystem::directory_iterator at(folder, error), end; !error && at != end; at.increment(error))
        if (at->is_regular_file(error) && at->path().extension() == ending) return at->path();
    return {};
}

// Whether these words call the thing a game, in the languages people write a readme in.
bool says_game(const std::string& words) {
    static const std::regex game(R"((^|[^a-z])(video)?(games?|juegos?|jeux?|spiele?|jogos?|giochi|gioco)([^a-z]|$))");
    return std::regex_search(lower_of(words), game);
}

// A game made for the browser with no engine asked for in a package: its page draws (a canvas, or an
// engine it carries with it) and its own words call it a game. Both are needed: a page with a canvas
// may be a chart, and a readme may only mention a game.
GameFound web_game_in(const std::filesystem::path& folder) {
    namespace fs = std::filesystem;
    std::error_code error;
    GameFound out;
    if (!fs::exists(folder / "index.html", error)) return out;
    const auto page = lower_of(head_of(folder / "index.html"));
    static const std::pair<const char*, const char*> carried[] = {{"phaser", "Phaser"}, {"pixi", "PixiJS"}, {"babylon", "Babylon.js"}, {"kaplay", "Kaplay"}, {"kaboom", "Kaboom"},
        {"playcanvas", "PlayCanvas"}, {"three.module", "three.js"}, {"three.min", "three.js"}, {"\"three\"", "three.js"}, {"/three@", "three.js"}, {"p5.js", "p5.js"}, {"p5.min", "p5.js"}};
    const char* engine = nullptr;
    for (const auto& [mark, name] : carried) if (!engine && page.find(mark) != std::string::npos) engine = name;
    if (!engine && page.find("<canvas") == std::string::npos) return out;
    std::string words, name, run;
    bool typed = false;
    const auto data = json::parse(head_of(folder / "package.json"), nullptr, false);
    if (data.is_object()) {
        for (const char* key : {"name", "description"}) if (data.contains(key) && data[key].is_string()) words += data[key].get<std::string>() + " ";
        if (data.contains("keywords") && data["keywords"].is_array()) for (const auto& word : data["keywords"]) if (word.is_string()) words += word.get<std::string>() + " ";
        if (data.contains("name") && data["name"].is_string()) name = data["name"].get<std::string>();
        if (data.contains("scripts") && data["scripts"].is_object())
            for (const char* script : {"dev", "start", "serve", "servir"}) if (run.empty() && data["scripts"].contains(script)) run = std::string(script) == "start" ? "npm start" : std::string("npm run ") + script;
        typed = data.contains("devDependencies") && data["devDependencies"].is_object() && data["devDependencies"].contains("typescript");
    }
    for (const char* file : {"README.md", "readme.md", "README.txt", "README"}) {
        const auto readme = head_of(folder / file, 900);
        if (readme.empty()) continue;
        words += readme + " ";
        // (its title, as the people who make it write it)
        static const std::regex title(R"((^|\n)#\s+([^\n]+))");
        if (std::smatch match; std::regex_search(readme, match, title)) name = match[2].str();
        break;
    }
    static const std::regex titled(R"(<title>([^<]*)</title>)");
    if (std::smatch match; std::regex_search(page, match, titled)) words += match[1].str();
    if (!says_game(words)) return out;
    while (!name.empty() && (name.back() == ' ' || name.back() == '\r')) name.pop_back();
    out.engine = engine ? engine : "Canvas";
    out.stack = std::string(engine ? engine : "HTML canvas") + (typed ? ", TypeScript" : ", JavaScript");
    out.sign = "index.html";
    out.run = run;
    out.name = name;
    return out;
}

GameFound game_in(const std::filesystem::path& folder) {
    namespace fs = std::filesystem;
    std::error_code error;
    GameFound out;
    const auto there = [&](const char* name) { return fs::exists(folder / name, error); };
    const auto found = [&](const char* engine, const std::string& stack, const std::string& sign, const std::string& run = {}) {
        out.engine = engine, out.stack = stack, out.sign = sign, out.run = run;
        return out;
    };
    if (there("project.godot")) {
        const auto text = head_of(folder / "project.godot");
        static const std::regex named(R"(config/name="([^"]+)\")");
        if (std::smatch match; std::regex_search(text, match, named)) out.name = match[1].str();
        const bool four = text.find("config_version=5") != std::string::npos;
        return found("Godot", std::string(four ? "Godot 4" : "Godot 3") + (first_with(folder, ".csproj").empty() ? ", GDScript" : ", C#"), "project.godot");
    }
    if (there("ProjectSettings/ProjectVersion.txt") && there("Assets")) {
        const auto text = head_of(folder / "ProjectSettings/ProjectVersion.txt", 2000);
        static const std::regex version(R"(m_EditorVersion:\s*(\d+\.\d+))");
        std::smatch match;
        return found("Unity", std::regex_search(text, match, version) ? "Unity " + match[1].str() + ", C#" : "Unity, C#", "ProjectSettings/ProjectVersion.txt");
    }
    if (const auto file = first_with(folder, ".uproject"); !file.empty()) return found("Unreal Engine", "Unreal Engine", file.filename().string());
    if (there("game.project")) return found("Defold", "Defold, Lua", "game.project");
    if (const auto file = first_with(folder, ".yyp"); !file.empty()) return found("GameMaker", "GameMaker", file.filename().string());
    if (there("game/script.rpy") || there("game/options.rpy")) return found("Ren'Py", "Ren'Py", there("game/script.rpy") ? "game/script.rpy" : "game/options.rpy");
    if (there("js/rmmz_core.js") || there("js/rpg_core.js")) return found("RPG Maker", "RPG Maker", there("js/rmmz_core.js") ? "js/rmmz_core.js" : "js/rpg_core.js");
    if (const auto file = first_with(folder, ".p8"); !file.empty()) return found("PICO-8", "PICO-8, Lua", file.filename().string());
    if (there("package.json")) {
        const auto data = json::parse(head_of(folder / "package.json"), nullptr, false);
        if (data.is_object()) {
            const auto asks = [&](const char* package) {
                for (const char* list : {"dependencies", "devDependencies"}) if (data.contains(list) && data[list].is_object() && data[list].contains(package)) return true;
                return false;
            };
            static const std::pair<const char*, const char*> engines[] = {{"phaser", "Phaser"}, {"pixi.js", "PixiJS"}, {"kaplay", "Kaplay"}, {"kaboom", "Kaboom"}, {"excalibur", "Excalibur"},
                {"melonjs", "melonJS"}, {"playcanvas", "PlayCanvas"}, {"@babylonjs/core", "Babylon.js"}, {"babylonjs", "Babylon.js"}};
            const char* engine = nullptr;
            for (const auto& [package, name] : engines) if (!engine && asks(package)) engine = name;
            // (three.js draws many things that are no game: it counts when the package says game)
            if (!engine && asks("three") && says_game(data.value("name", "") + " " + (data.contains("description") && data["description"].is_string() ? data["description"].get<std::string>() : ""))) engine = "three.js";
            if (engine) {
                if (data.contains("name") && data["name"].is_string()) out.name = data["name"].get<std::string>();
                const bool scripts = data.contains("scripts") && data["scripts"].is_object();
                return found(engine, std::string(engine) + (asks("typescript") ? ", TypeScript" : ", JavaScript") + (asks("vite") ? ", Vite" : ""), "package.json",
                             scripts && data["scripts"].contains("dev") ? "npm run dev" : scripts && data["scripts"].contains("start") ? "npm start" : "");
            }
        }
    }
    // (Blood is a language for anything: its package is a game when it asks for the library that draws)
    if (there("package.blood")) {
        const auto text = head_of(folder / "package.blood");
        static const std::regex draws(R"re(Dep\s*\{\s*name:\s*"ui(\.web|\.app)?")re"), named(R"re(Package\s*\{\s*name:\s*"([^"]+)")re");
        if (std::regex_search(text, draws)) {
            const bool web = text.find("\"ui.web\"") != std::string::npos;
            if (std::smatch match; std::regex_search(text, match, named) && match[1].str() != "game") out.name = match[1].str();
            return found("Blood", web ? "Blood, WebAssembly" : "Blood", "package.blood", web && there("play.sh") ? kStudioBloodRun : "");
        }
    }
    if (there("Cargo.toml")) {
        const auto text = head_of(folder / "Cargo.toml");
        for (const auto& [crate, name] : {std::pair<const char*, const char*>{"bevy", "Bevy"}, {"macroquad", "Macroquad"}, {"ggez", "ggez"}})
            if (std::regex_search(text, std::regex(std::string("(^|\n)\\s*") + crate + "\\s*="))) return found(name, std::string(name) + ", Rust", "Cargo.toml");
    }
    if ((there("main.lua") && head_of(folder / "main.lua").find("love.") != std::string::npos) || (there("conf.lua") && head_of(folder / "conf.lua").find("love.conf") != std::string::npos))
        return found("LÖVE", "LÖVE, Lua", there("main.lua") ? "main.lua" : "conf.lua");
    for (const char* file : {"requirements.txt", "pyproject.toml", "main.py"}) {
        if (!there(file)) continue;
        const auto text = lower_of(head_of(folder / file));
        for (const auto& [package, name] : {std::pair<const char*, const char*>{"pygame", "Pygame"}, {"arcade", "Arcade"}, {"pyglet", "pyglet"}, {"ursina", "Ursina"}, {"panda3d", "Panda3D"}}) {
            const bool said = std::string(file) == "main.py" ? text.find(std::string("import ") + package) != std::string::npos : std::regex_search(text, std::regex(std::string("(^|[\\s\"'\\[,])") + package + "([\\s\"'=<>~\\],]|$)"));
            if (said) return found(name, std::string(name) + ", Python", file);
        }
    }
    if (const auto file = first_with(folder, ".csproj"); !file.empty() && head_of(file).find("MonoGame") != std::string::npos) return found("MonoGame", "MonoGame, C#", file.filename().string());
    if (there("CMakeLists.txt") && lower_of(head_of(folder / "CMakeLists.txt")).find("raylib") != std::string::npos) return found("raylib", "raylib, C", "CMakeLists.txt");
    return web_game_in(folder);
}
} // namespace

GameFound detect_game(const std::filesystem::path& root) {
    namespace fs = std::filesystem;
    std::error_code error;
    if (!fs::is_directory(root, error)) return {};
    if (auto found = game_in(root); found.known()) return found;
    // (one level down: a repository that keeps the game beside its docs or its server)
    std::vector<fs::path> folders;
    for (fs::directory_iterator at(root, error), end; !error && at != end && folders.size() < 40; at.increment(error)) {
        const auto name = at->path().filename().string();
        if (at->is_directory(error) && !name.empty() && name[0] != '.' && name != "node_modules" && name != "build" && name != "target") folders.push_back(at->path());
    }
    std::sort(folders.begin(), folders.end());
    for (const auto& folder : folders)
        if (auto found = game_in(folder); found.known()) {
            found.sign = folder.filename().string() + "/" + found.sign;
            if (!found.run.empty()) found.run = "cd " + folder.filename().string() + " && " + found.run;
            return found;
        }
    return {};
}

StudioRead studio_read(const std::string& idea) {
    const auto profile = studio_understand(idea);
    StudioRead out;
    out.genres = profile.genres;
    out.genre = profile.genre;
    out.verb = profile.genre >= 0 || profile.verb >= 0 ? profile.verb : -1;
    out.scope = profile.scope;
    std::string why;
    for (const auto& word : profile.genre_pick.because) if (why.size() < 60) why += (why.empty() ? "" : ", ") + word;
    out.why = why;
    return out;
}

std::vector<int> studio_genre_order(const StudioRead& read) {
    std::vector<int> out = read.genres;
    const int own = 7;   // "Your own" goes last
    for (int g = 0; g < static_cast<int>(studio_genres().size()); ++g)
        if (g != own && std::find(out.begin(), out.end(), g) == out.end()) out.push_back(g);
    out.erase(std::remove(out.begin(), out.end(), own), out.end());
    out.push_back(own);
    return out;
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
    const auto& genres = studio_genres();
    const int kind = genres[static_cast<size_t>(std::clamp(choices.genre, 0, static_cast<int>(genres.size()) - 1))].kind;
    if (kind == 1)   // a story: how words arrive, how long a choice waits, how fast a bond grows
        return {
            {"text_speed", step(24 + 40 * f, 2), 8, 120, 2, "Letters a second as a line is written"},
            {"auto_advance_ms", step(2600 - 1400 * f, 100), 0, 6000, 100, "How long a finished line waits before the next, when auto is on"},
            {"choice_timer_ms", d < 0.4 ? 0.0 : step(14000 - 9000 * d, 500), 0, 20000, 500, "Time to choose before the moment passes (0: no timer)"},
            {"affection_per_choice", step(6 - 3 * d, 0.5), 0, 20, 0.5, "How much a well-chosen word brings someone closer"},
            {"events_per_hour", step(3 + 6 * f, 1), 0, 20, 1, "How often something happens that was not asked for"},
        };
    if (kind == 2)   // systems: the pace of a day or turn, how fast things grow, how hard the world pushes back
        return {
            {"day_length_s", step(720 - 420 * f, 30), 60, 1800, 30, "How long a day (or a turn's clock) lasts"},
            {"resource_rate", step(1.4 - 0.6 * d, 0.05), 0.2, 3, 0.05, "How fast what the player gathers comes in"},
            {"starting_resources", step(600 - 400 * d, 50), 0, 2000, 50, "What the player begins with"},
            {"event_frequency", step(0.1 + 0.5 * f, 0.05), 0, 1, 0.05, "How often the world throws something at the player"},
            {"pressure", step(0.2 + 0.7 * d, 0.05), 0, 1, 0.05, "How hard rivals, hunger or time push back"},
        };
    // Action. Calm floats, tense snaps; gentle forgives, demanding does not.
    return {
        {"jump_velocity", step(460 + 140 * f, 10), 200, 900, 10, "How high a jump goes"},
        {"gravity_fall", step(1.15 + 0.6 * f, 0.05), 0.5, 3, 0.05, "How much heavier the fall is than the rise"},
        {"coyote_ms", step(140 - 120 * d, 10), 0, 200, 10, "A jump still counts this long after the ledge"},
        {"jump_buffer_ms", step(150 - 100 * d, 10), 0, 200, 10, "A press this long before landing still jumps"},
        {"screen_shake", step(0.05 + 0.35 * f, 0.05), 0, 1, 0.05, "How much the screen shakes on impact"},
        {"enemy_speed", step(0.7 + 0.7 * d, 0.05), 0.3, 2, 0.05, "How fast what hurts moves, against the player"},
    };
}

const std::vector<StudioQuestion>& studio_open_questions() {
    static const std::vector<StudioQuestion> questions = {
        {"players", "Alone, or with others?", {{"solo", "Alone"}, {"local-coop", "Together on one screen"}, {"online-coop", "Together online"}, {"pvp", "Against others"}}},
        {"platform", "Where will people play it?", {{"web", "In the browser"}, {"pc", "On a computer"}, {"mobile", "On a phone"}, {"console", "On a console"}}},
        {"view", "How do we see the world?", {{"side", "From the side"}, {"top", "From above"}, {"isometric", "At an angle"}, {"first", "Through the player's eyes"}, {"board", "As a board or cards"}, {"portraits", "As portraits and words"}}},
        {"engine", "What is it written in?", {{"fits", "What fits the game"}, {"blood", "Blood"}}},
    };
    return questions;
}

std::string studio_feel_sentence(const StudioChoices& choices) {
    const auto values = studio_feel_values(choices);
    const auto of = [&](const char* name) { for (const auto& value : values) if (value.name == name) return value.value; return 0.0; };
    const auto& genres = studio_genres();
    const int kind = genres[static_cast<size_t>(std::clamp(choices.genre, 0, static_cast<int>(genres.size()) - 1))].kind;
    const auto whole = [](double number) { return std::to_string(static_cast<int>(std::lround(number))); };
    std::ostringstream out;
    if (kind == 1) {
        out << "Words arrive at " << whole(of("text_speed")) << " letters a second. ";
        if (of("choice_timer_ms") <= 0) out << "A choice waits as long as it takes. ";
        else out << "A choice waits " << whole(of("choice_timer_ms") / 1000.0) << " seconds, then the moment passes. ";
        out << "Something nobody asked for happens about " << whole(of("events_per_hour")) << " times an hour.";
    } else if (kind == 2) {
        const double minutes = of("day_length_s") / 60.0;
        out << "A day lasts about " << (minutes >= 2 ? whole(minutes) + " minutes" : whole(of("day_length_s")) + " seconds") << ". ";
        const double often = of("event_frequency");
        out << "The world " << (often < 0.25 ? "rarely interrupts" : often < 0.45 ? "interrupts now and then" : "interrupts often") << ". ";
        const double rate = of("resource_rate");
        out << "What you gather comes in " << (rate >= 1.2 ? "quickly" : rate >= 0.95 ? "steadily" : "slowly") << ", and ";
        const double pressure = of("pressure");
        out << (pressure < 0.35 ? "little pushes back." : pressure < 0.6 ? "rivals, hunger or time push back steadily." : "rivals, hunger or time push back hard.");
    } else {
        const double jump = of("jump_velocity"), fall = of("gravity_fall");
        out << "A jump is " << (jump < 500 ? "low and floaty" : jump < 560 ? "of middle height" : "high and snappy") << ", and falls "
            << (fall < 1.3 ? "about as fast as it rises" : fall < 1.55 ? "a little heavier than it rises" : "much heavier than it rises") << ". ";
        const double coyote = of("coyote_ms");
        out << (coyote >= 100 ? "A late jump off a ledge still counts. " : coyote >= 50 ? "A jump a moment late off a ledge still counts. " : "A jump must leave the ledge on time. ");
        const double shake = of("screen_shake");
        out << "The screen " << (shake < 0.15 ? "hardly shakes" : shake < 0.3 ? "shakes a little" : "shakes") << " on impact.";
    }
    return out.str();
}

std::vector<std::string> studio_name_ideas(const std::string& idea) {
    static const std::set<std::string> skip = {"a", "an", "the", "game", "games", "where", "you", "your", "with", "and", "that", "about", "at", "in", "of", "to", "for", "their", "is",
        "are", "make", "play", "player", "players", "who", "which", "on", "from", "into", "by", "it", "its", "one", "can", "must", "have", "has", "juego", "donde", "un", "una", "de", "que", "con",
        "el", "la", "los", "las", "en", "y", "para", "tu", "tus", "se", "del", "al", "como", "like", "but", "or", "as", "want", "quiero", "hacer", "sobre"};
    std::vector<std::string> words;
    std::string word;
    const auto flush = [&] {
        if (word.size() >= 3 && !skip.count(word) && std::find(words.begin(), words.end(), word) == words.end()) words.push_back(word);
        word.clear();
    };
    for (const unsigned char c : idea) {
        if (std::isalpha(c) || c >= 0x80) word += static_cast<char>(std::tolower(c));
        else flush();
    }
    flush();
    const auto cap = [](std::string text) { if (!text.empty()) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0]))); return text; };
    // "farming" reads better as "farm" in a name.
    const auto stem = [](std::string text) { if (text.size() > 5 && text.compare(text.size() - 3, 3, "ing") == 0) text.erase(text.size() - 3); return text; };
    std::vector<std::string> names;
    const auto add = [&](const std::string& name) { if (!name.empty() && std::find(names.begin(), names.end(), name) == names.end() && names.size() < 3) names.push_back(name); };
    if (words.size() >= 2) {
        const auto& first = words.front();
        const auto& last = words.back();
        const auto& middle = words[words.size() / 2];
        add(cap(first) + " " + cap(last));
        add(cap(last) + stem(middle == last ? first : middle));
        add("The " + cap(stem(middle == first ? last : middle)) + (words.size() >= 3 ? " of " + cap(last) : " Game"));
        add(cap(stem(last)) + " " + cap(stem(first)));
    } else if (words.size() == 1) {
        add(cap(words.front()));
        add("Little " + cap(words.front()));
        add("The " + cap(stem(words.front())) + " Game");
    }
    return names;
}

bool studio_in_blood(const StudioChoices& choices) { return choices.engine == kStudioEngineBlood; }

// Made by building it and playing it in a hidden Chromium with Blood 0.0.26; frame.blood is Blood's own
// (tools/ui-preview, MIT), with the namespace of the game.
std::vector<std::pair<std::string, std::string>> studio_blood_start() {
    return {
        {"package.blood", R"blood(Package {
    name: "game"
    version: "0.1.0"
    deps: [
        Dep { name: "ui", source: .Blood, allow_ffi: true, allow_callbacks: ["blood_ui_live_relayout_cb"] },
        Dep { name: "ui.web", source: .Blood },
    ]
    ffi: Ffi { symbols: ["open_surface", "close_surface", "step_surface", "edit_surface", "read_surface_*"] }
}
)blood"},
        {"frame.blood", R"blood(/// The WebAssembly exports the browser host calls: they bind `Model` and `Msg` (game.blood) to `ui.web.Surface`.
/// From tools/ui-preview/frame.blood in https://github.com/anomalyco/blood (MIT, Copyright (c) 2026 Anomaly). Leave it as it is.
namespace game

struct State {
    model: Model
    surface: ui.web.Surface<Msg>
}

@export("open_surface")
pub fn open_surface(width: f32, height: f32, reduced: bool) -> u64 {
    std.hot.box_new<State>(State {
        model: Model {}
        surface: ui.web.Surface.open<Msg>(width, height, reduced)
    })
}

@export("close_surface")
pub fn close_surface(handle: u64) -> bool {
    std.hot.try_box_drop<State>(handle)
}

@export("step_surface")
pub fn step_surface(
    handle: u64, now_ns: u64, kind: u32, mods: u32, a: i32, b: i32, mut header: [u32],
) -> u32 {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return 0u32 }
    defer { std.hot.box_put<State>(handle, move s) }
    let h = s.surface.step_with(mut s.model, now_ns, kind, mods, a, b, draw, on)
    ui.web.write_header(h, mut header)
}

@export("edit_surface")
pub fn edit_surface(
    handle: u64, id: u64, time_ns: u64, basis: u64, command: u32, anchor: u32, caret: u32, data: [u8],
) -> bool {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return false }
    defer { std.hot.box_put<State>(handle, move s) }
    s.surface.edit_with(mut s.model, id, time_ns, basis, command, anchor, caret, data, draw, on)
}

// Reborrow `out` as `out[0u64..len]` so its scope ends before `defer` restores `s`
// (all `Surface.copy_*` planes hold plain `Copy` values, never views into `s`).
@export("read_surface_text")
pub fn read_surface_text(handle: u64, mut out: [u8]) -> u32 {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return 0u32 }
    defer { std.hot.box_put<State>(handle, move s) }
    let len = out.len()
    s.surface.copy_text(mut out[0u64..len])
}

@export("read_surface_quads")
pub fn read_surface_quads(handle: u64, mut out: [ui.engine.QuadInst]) -> u32 {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return 0u32 }
    defer { std.hot.box_put<State>(handle, move s) }
    let len = out.len()
    s.surface.copy_quads(mut out[0u64..len])
}

@export("read_surface_tris")
pub fn read_surface_tris(handle: u64, mut out: [ui.engine.TriInst]) -> u32 {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return 0u32 }
    defer { std.hot.box_put<State>(handle, move s) }
    let len = out.len()
    s.surface.copy_tris(mut out[0u64..len])
}

@export("read_surface_icons")
pub fn read_surface_icons(handle: u64, mut out: [ui.engine.IconRun]) -> u32 {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return 0u32 }
    defer { std.hot.box_put<State>(handle, move s) }
    let len = out.len()
    s.surface.copy_icons(mut out[0u64..len])
}

@export("read_surface_runs")
pub fn read_surface_runs(handle: u64, mut out: [ui.engine.TextRun]) -> u32 {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return 0u32 }
    defer { std.hot.box_put<State>(handle, move s) }
    let len = out.len()
    s.surface.copy_runs(mut out[0u64..len])
}

@export("read_surface_glyphs")
pub fn read_surface_glyphs(handle: u64, mut out: [ui.engine.GlyphInst]) -> u32 {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return 0u32 }
    defer { std.hot.box_put<State>(handle, move s) }
    let len = out.len()
    s.surface.copy_glyphs(mut out[0u64..len])
}

@export("read_surface_strokes")
pub fn read_surface_strokes(handle: u64, mut out: [ui.engine.StrokeInst]) -> u32 {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return 0u32 }
    defer { std.hot.box_put<State>(handle, move s) }
    let len = out.len()
    s.surface.copy_strokes(mut out[0u64..len])
}

@export("read_surface_images")
pub fn read_surface_images(handle: u64, mut out: [ui.engine.ImageInst]) -> u32 {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return 0u32 }
    defer { std.hot.box_put<State>(handle, move s) }
    let len = out.len()
    s.surface.copy_images(mut out[0u64..len])
}

@export("read_surface_clips")
pub fn read_surface_clips(handle: u64, mut out: [ui.engine.ClipRect]) -> u32 {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return 0u32 }
    defer { std.hot.box_put<State>(handle, move s) }
    let len = out.len()
    s.surface.copy_clips(mut out[0u64..len])
}

@export("read_surface_controls")
pub fn read_surface_controls(handle: u64, mut out: [ui.engine.A11yNode]) -> u32 {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return 0u32 }
    defer { std.hot.box_put<State>(handle, move s) }
    let len = out.len()
    s.surface.copy_controls(mut out[0u64..len])
}

@export("read_surface_names")
pub fn read_surface_names(handle: u64, mut out: [u8]) -> u32 {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return 0u32 }
    defer { std.hot.box_put<State>(handle, move s) }
    let len = out.len()
    s.surface.copy_names(mut out[0u64..len])
}

@export("read_surface_surfaces")
pub fn read_surface_surfaces(handle: u64, mut out: [ui.web.SurfaceWire]) -> u32 {
    let .Some(s) = std.hot.try_box_take<State>(handle) else { return 0u32 }
    defer { std.hot.box_put<State>(handle, move s) }
    let len = out.len()
    s.surface.copy_surfaces(mut out[0u64..len])
}
)blood"},
        {"game.blood", R"blood(/// The game: what it remembers (`Model`), what can happen (`Msg`), how it is drawn (`draw`) and
/// what each thing that happens changes (`on`). A start to write over: a paddle and a ball.
///
/// What holds in the browser, where this is played (`sh play.sh`):
/// - Draw in `v.canvas` with lines and curves. A filled bar is a line as wide as the bar is high.
///   Triangles (`tri`, `tri_solid`) are not drawn there.
/// - Bind letters and Space. The arrow keys do not reach the game.
/// - Nothing moves by itself: `on` asks for the next tick with `cmds.after`.
/// - `blood guide ui` has the rest; run `blood check` after every edit.
namespace game

@derive(Copy)
enum Msg { Left, Right, Tick }

struct Model {
    paddle: f32 = 430.0
    x: f32 = 120.0
    y: f32 = 90.0
    dx: f32 = 5.0
    dy: f32 = 4.0
    playing: bool = false
}

const W: f32 = 960.0
const H: f32 = 540.0

fn bar(mut c: ui.canvas.Ctx, x: f32, y: f32, w: f32, h: f32, ink: ui.Color) {
    let mid = y + h / 2.0
    c.line(ui.canvas.Pt.new(x, mid), ui.canvas.Pt.new(x + w, mid), ui.canvas.StrokeStyle { width: h, ink })
}

pub fn draw(s: Model, mut v: ui.View<Msg>) {
    v.key(.Char { ch: 'a' }, ui.Mods {}, Msg.Left)
    v.key(.Char { ch: 'd' }, ui.Mods {}, Msg.Right)
    v.key(.Space, ui.Mods {}, Msg.Tick)
    v.canvas("field", ui.Size { w: W, h: H }, |mut c, _t| {
        bar(mut c, 0.0, 0.0, W, H, ui.Color.srgb(16u8, 18u8, 28u8, 1.0))
        bar(mut c, s.paddle, H - 36.0, 100.0, 14.0, ui.Color.srgb(240u8, 200u8, 80u8, 1.0))
        bar(mut c, s.x, s.y, 18.0, 18.0, ui.Color.srgb(230u8, 70u8, 90u8, 1.0))
    })
}

pub fn on(mut s: Model, move change: Msg, move cmds: ui.Cmds<Msg>) -> ui.Cmds<Msg> {
    match change {
        Msg.Left => s.paddle = s.paddle - 24.0
        Msg.Right => s.paddle = s.paddle + 24.0
        Msg.Tick => {
            s.playing = true
            s.x = s.x + s.dx
            s.y = s.y + s.dy
            if s.x < 0.0 || s.x > W - 18.0 { s.dx = 0.0 - s.dx }
            if s.y < 0.0 || s.y > H - 54.0 { s.dy = 0.0 - s.dy }
            cmds.after(std.time.millis(16), Msg.Tick)
        }
    }
    cmds
}
)blood"},
        {"web/index.html", R"blood(<!doctype html>
<html lang="en">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Game</title>
<style>
  * { box-sizing: border-box }
  html, body { height: 100%; margin: 0 }
  body { display: grid; place-content: center; gap: 10px; background: #0b0c12; color: #d9dbe4; font: 14px/1.4 system-ui, sans-serif }
  #surface { position: relative; width: min(100vw, 960px); overflow: hidden; user-select: none; outline: none }
  canvas, #access { position: absolute; inset: 0; width: 100%; height: 100% }
  p { margin: 0; text-align: center; color: #8d90a0 }
  #error { color: #ffb6b5 }
</style>
<div id="surface" data-height="540" role="group" aria-label="The game" tabindex="0">
  <canvas id="back" aria-hidden="true"></canvas>
  <canvas id="labels" aria-hidden="true"></canvas>
  <div id="access"></div>
</div>
<p>Space starts it. A and D move.</p>
<p id="error" role="alert" hidden></p>
<script type="module" src="host.js"></script>
<script type="module">
  // Held keys. Blood's browser host sends one press for each physical press: it drops the keyboard's
  // repeat and has no key-up, and the arrow keys never reach the game. So while a move key is down it
  // is sent again as a fresh press every 120 ms, and the arrows arrive as W, A, S and D.
  const surface = document.getElementById('surface')
  const MOVE = { ArrowUp: 'w', ArrowDown: 's', ArrowLeft: 'a', ArrowRight: 'd', w: 'w', a: 'a', s: 's', d: 'd' }
  const held = new Map()
  const press = k => surface.dispatchEvent(new KeyboardEvent('keydown', { key: k, bubbles: true, cancelable: true }))
  addEventListener('keydown', e => {
    const k = MOVE[e.key]
    if (!e.isTrusted || !k) return
    if (e.key.startsWith('Arrow')) { e.preventDefault(); if (!e.repeat) press(k) }
    if (!held.has(k)) held.set(k, setInterval(() => press(k), 120))
  }, true)
  addEventListener('keyup', e => { const k = MOVE[e.key]; clearInterval(held.get(k)); held.delete(k) }, true)
  addEventListener('blur', () => { for (const t of held.values()) clearInterval(t); held.clear() })
</script>
</html>
)blood"},
        {"play.sh", R"blood(#!/bin/sh
# Builds the game to WebAssembly and serves it for the browser: run it again after a change.
set -eu
cd "$(dirname "$0")"
PATH="$HOME/.blood/bin:$PATH"
command -v blood >/dev/null 2>&1 || { echo "Blood is not installed. See https://blood-lang.org" >&2; exit 1; }
[ -f package.lock ] || blood pkg lock
blood build game --emit cdylib --target wasm32-unknown-unknown -o web/surface.wasm
host=$(blood pkg info ui.web | sed -n 's/^ *cached: //p')
ui=$(blood pkg info ui | sed -n 's/^ *cached: //p')
[ -d "$host/js" ] || { echo "The browser host of Blood's ui.web package was not found." >&2; exit 1; }
for name in abi trap host window render editor; do cp -f "$host/js/$name.js" web/; done
cp -f "$ui/linux/shaders.wgsl.inc" web/ui.wgsl
exec python3 -u -m http.server "${PORT:-0}" --bind 127.0.0.1 --directory web
)blood"},
        {".gitignore", ".blood/\nweb/*.js\nweb/*.wasm\nweb/*.wgsl\n"},
    };
}

std::string studio_choices_prompt(const StudioChoices& choices) {
    const auto& genres = studio_genres();
    const auto& genre = genres[static_cast<size_t>(std::clamp(choices.genre, 0, static_cast<int>(genres.size()) - 1))];
    const auto& palette = studio_palettes()[static_cast<size_t>(std::clamp(choices.palette, 0, static_cast<int>(studio_palettes().size()) - 1))];
    std::ostringstream out;
    const int scope = std::clamp(choices.scope, 0, 3);
    out << "\nWHAT THE PERSON CHOSE, STEP BY STEP (Nebula; it is a game: \"game\": true)\n";
    if (!choices.understood.empty()) out << "- What their sentence says (read by Stellar): " << choices.understood << "\n";
    out
        << "- Scope: " << studio_scopes()[static_cast<size_t>(scope)].name << " (" << studio_scopes()[static_cast<size_t>(scope)].sub << ")\n"
        << "- Genre: " << genre.name << (std::string(genre.name) == "Your own" ? " (the sentence decides)" : "") << "\n"
        << "- Core verb: " << studio_verb_words(choices) << " (the bible's verb, in the person's language)\n"
        << "- Feeling: " << studio_feeling_words(choices.feeling) << "; difficulty: " << studio_difficulty_words(choices.difficulty) << "\n"
        << "- Session: " << kStudioSessions[std::clamp(choices.session, 0, 3)] << "\n"
        << "- Look: " << kStudioLooks[std::clamp(choices.look, 0, 3)] << ", palette " << palette.name << "\n";
    {
        const auto& questions = studio_open_questions();
        const int said[] = {choices.players, choices.platform, choices.view};
        for (size_t i = 0; i < std::size(said) && i < questions.size(); ++i)
            if (said[i] >= 0 && said[i] < static_cast<int>(questions[i].answers.size())) out << "- " << questions[i].ask << " " << questions[i].answers[static_cast<size_t>(said[i])].second << "\n";
    }
    out
        << "- Crew besides game-designer, feel-engineer and playtester: ";
    const auto crew = studio_scope_crew(scope, choices.crew);
    if (crew.size() <= 3) out << "none added";
    for (size_t i = 3; i < crew.size(); ++i) out << (i > 3 ? ", " : "") << crew[i];
    if (scope >= kStudioScopeRpg) {
        out << "\nTHIS IS A LARGE GAME. Plan it as a studio does: notes/production.md holds the phases and their gates (Concept, Pre-production, Vertical slice, Production, Alpha, Beta, Launch"
            << (scope > kStudioScopeRpg ? ", Live" : "") << "); the game begins in pre-production. The tasks follow them: the first writes the three pillars into the Studio Bible, the tech plan into notes/tech-plan.md "
               "(engine, project layout, the content loaders) and fills data/ with the first zone, quest line and items in its schema (data/README.md; Stellar validates them); the second makes the vertical slice's first playable: "
               "the first zone as a sketch that reads as this game (seen as games of its kind are seen, its colours, things drawn as what they are, bars with names; never grey boxes) with the verb and one fight, loading its data. The third is the look, right after it: three pictures of the main scene and notes/look/directions.json, then stop, since the person chooses on the Stage. The later tasks build the rest of the slice: the quest line, the boss. Stack: Godot 4 unless the person or their projects say Unity or Unreal"
            << (scope > kStudioScopeRpg ? "; an online world also names its server stack (an authoritative server and its persistence) in stack and stack_why, and its first task drafts the server architecture in notes/tech-plan.md" : "")
            << ". run starts what can be played. Every department's lead is in agents, by the names above.";
    }
    if (studio_in_blood(choices))
        out << "\nIT IS WRITTEN IN BLOOD (blood-lang.org), by the person's choice. stack is \"" << kStudioBloodStack << "\", stack_why says they asked for Blood, and run is `" << kStudioBloodRun
            << "`. No Phaser, Vite, npm or Godot. The folder already holds a start that builds to WebAssembly and plays in the browser beside the chat: package.blood, frame.blood (the exports the browser calls; it stays as it is), "
               "game.blood (Model, Msg, draw and on: the game is written here), web/index.html and play.sh. The first task works from that start instead of setting a project up, and its text says so, with these, which were found by running it: "
               "read `blood guide` and `blood guide ui` before writing, and the top of game.blood; run `blood check` after every edit and `sh play.sh` to play; draw in v.canvas with lines and curves, a filled shape being a wide line, since the browser draws no triangles and shows no images (v.image draws nothing there, and the game cannot read a file: all art is baked into the code when it is built); "
               "pixel art works and is crisp: write each tile and each character as 16 rows of 16 palette letters ('.' is see-through) in a tools/ script that bakes them into a .blood file, and draw one flat-ended line for each run of equal pixels, as wide as a pixel is high, "
               "at a whole scale (3 or 4) and whole positions, or the edges blur; a canvas keeps 256 strokes and drops the rest without a word, so give each tile its own v.canvas inside a v.stack and each character its own, an opaque tile being one square of its commonest colour plus the runs that differ (a 20 by 15 map of 48-point tiles with characters on it was run this way); "
               "all of it, with the code, is in the blood skill (.stellar/skills/blood/SKILL.md), which the first task reads before it draws; bind letters and Space: web/index.html already sends a held W, A, S or D again every 120 ms and turns the arrow keys into them, so walking can go on while a key is held; move things with cmds.after ticks.\n";
    out << "\nThese are settled: fill the bible from them, give exactly that crew in agents, and ask no question they answer. tuning.json and style-lock.json are already in the folder from these choices. The tasks read tuning.json, and the first removes the numbers this game has no use for; the palette is a mood, and the look the person chooses from pictures replaces it.\n";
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
    out["mood"] = true;   // (five colours to begin from, until a look is chosen by eye)
    out["look"] = kStudioLooks[look];
    out["light"] = "from the top left";
    out["outline"] = look == 0 ? "1 px, the darkest colour" : look == 1 ? "none: shapes meet by colour" : "a soft dark line";
    return out.dump(2) + "\n";
}

// ---- Scope ------------------------------------------------------------------------------------------

const std::vector<StudioScope>& studio_scopes() {
    static const std::vector<StudioScope> scopes = {
        {"Jam", "A weekend · one mechanic", "A crew of three", "Milestones", "Phaser, in the browser", "1–3 systems", "One level", "Feel dial, ghost runs"},
        {"Indie", "Months · a whole small game", "A crew of five", "Milestones and content", "Phaser or Godot", "5–10 systems", "Dozens of levels or rooms", "Style lock, balance sims"},
        {"RPG", "A year or more · a world to explore", "Six departments", "Production phases with gates", "Godot, Unity or Unreal", "20–40 systems", "Thousands of items, hundreds of quests", "Content pipelines, a vertical slice first"},
        {"Online world", "Years · a world that lives", "Eight departments", "Phases, then seasons", "An engine and its servers", "40+ systems and servers", "A world updated every season", "Servers, bot swarms, live ops"},
    };
    return scopes;
}

std::vector<StudioDepartment> studio_departments(int scope) {
    if (scope < kStudioScopeRpg) return {};
    std::vector<StudioDepartment> out = {
        {"Design", "Combat, progression, quests, the economy", {"game-designer", "systems-designer", "quest-designer", "narrative-designer"}},
        {"World", "Zones, cities, dungeons, travel", {"level-designer"}},
        {"Art", "The style lock, characters, motion, effects", {"art-director", "asset-smith"}},
        {"Engineering", "The game, its feel and its tools", {"engine-engineer", "feel-engineer", "tools-engineer"}},
        {"Audio", "Feedback sound, adaptive music", {"sound-designer"}},
        {"Quality", "Ghost runs, bot swarms, bug triage", {"playtester"}},
    };
    if (scope > kStudioScopeRpg) {
        out.push_back({"Online", "Accounts, shards, netcode, seasons", {"backend-engineer", "network-engineer", "live-ops"}});
        out.push_back({"Business", "Scope, release, the store", {"producer", "trailer-editor"}});
    }
    return out;
}

std::vector<std::string> studio_scope_crew(int scope, const std::vector<std::string>& added) {
    std::vector<std::string> out(studio_core_crew().begin(), studio_core_crew().end());
    const auto add = [&](const std::string& name) { if (std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name); };
    if (scope >= kStudioScopeRpg) {
        add("producer");   // (a large game's scope has an owner)
        for (const auto& department : studio_departments(scope)) for (const char* role : department.roles) add(role);
    }
    for (const auto& name : added) add(name);
    return out;
}

std::string studio_production_text(const std::string& headline, int scope) {
    std::ostringstream out;
    out << "# Production\n\n" << headline << "\n\nScope: " << studio_scopes()[static_cast<size_t>(std::clamp(scope, 0, 3))].name
        << ". The producer keeps this plan true; a gate is passed when its criteria are met.\n\n## Risks\n\n(The producer lists what could sink the game, the cheapest test of it, and who owns it.)\n\n## Phases\n\n";
    const char* phases[][3] = {
        {"Concept", "Pillars and the one-page pitch", "Three pillars everyone can repeat; a target player"},
        {"Pre-production", "The Studio Bible, the tech plan, the content schema", "The engine and tools chosen and proven; data/ loads and validates"},
        {"Vertical slice", "One zone, one quest line, combat, one boss", "Fun in twenty minutes of real play; every pipeline used once"},
        {"Production", "Content at scale, through the pipelines", "Zones built to the world plan; validators green"},
        {"Alpha", "Every feature in, rough", "The whole game can be played through"},
        {"Beta", "Polish, balance, load", "Crash-free sessions above the bar; bot swarms at the target"},
        {"Launch", "Release, store, day one", "Store page, trailer, languages; a rollback ready"},
        {"Live", "Seasons, events, balance", "Telemetry read every week; each season with its gate"},
    };
    int index = 0;
    for (const auto& phase : phases) {
        if (scope <= kStudioScopeRpg && std::string(phase[0]) == "Live") continue;
        out << (++index) << ". **" << phase[0] << "**" << (index == 1 ? " ← here" : "") << ": " << phase[1] << ".\n   Gate: " << phase[2] << ".\n";
    }
    return out.str();
}

// ---- Content pipelines ---------------------------------------------------------------------------

int ContentReport::problems() const {
    return static_cast<int>(std::count_if(findings.begin(), findings.end(), [](const ContentFinding& one) { return one.level >= 2; }));
}

std::string content_schema_readme() {
    return "# Game data\n\n"
           "The game's content, as data it loads. Stellar checks it (the Studio pane, Content) and shows what is wrong.\n\n"
           "## zones.json\n\n`[{\"id\": \"saltmarsh\", \"name\": \"Saltmarsh\", \"levels\": [8, 14]}]`\n\n"
           "## quests.json\n\n`[{\"id\": \"drowned-bell\", \"name\": \"The Drowned Bell\", \"zone\": \"saltmarsh\", \"giver\": \"Ferrin\", \"level\": 10, "
           "\"requires\": [\"ferrymans-debt\"], \"rewards\": [\"IT-0413\"], \"start\": false}]`\n\n"
           "A quest with no requirements is reachable from the start only when `start` is true (or its zone is the first one).\n\n"
           "## items.json\n\n`[{\"id\": \"IT-0413\", \"name\": \"Bellwright's Hammer\", \"type\": \"weapon\", \"rarity\": \"epic\", \"power\": 22, "
           "\"sources\": [\"zone:saltmarsh\", \"quest:drowned-bell\", \"vendor:Ferrin\"]}]`\n\n"
           "Rarity is common, uncommon, rare, epic or legendary; an item comes from somewhere: a source, or a quest's rewards.\n";
}

namespace {
json read_table(const fs::path& file, bool& known) {
    std::error_code error;
    if (!fs::is_regular_file(file, error)) return json::array();
    known = true;
    std::ifstream in(file);
    auto data = json::parse(in, nullptr, false);
    return data.is_array() ? data : json();   // (null: there, but no list)
}
std::string text_of(const json& item, const char* key) { return item.is_object() && item.contains(key) && item[key].is_string() ? item[key].get<std::string>() : std::string(); }
std::vector<std::string> list_of(const json& item, const char* key) {
    std::vector<std::string> out;
    if (item.is_object() && item.contains(key) && item[key].is_array()) for (const auto& one : item[key]) if (one.is_string()) out.push_back(one.get<std::string>());
    return out;
}
} // namespace

ContentReport validate_content(const fs::path& root) {
    ContentReport report;
    const auto folder = root / "data";
    const auto zones = read_table(folder / "zones.json", report.known);
    const auto quests = read_table(folder / "quests.json", report.known);
    const auto items = read_table(folder / "items.json", report.known);
    const auto find = [&](int level, const char* table, const std::string& id, const std::string& words, const char* role) {
        if (report.findings.size() < 400) report.findings.push_back({level, table, id, words, role});
    };
    for (const auto& [table, data] : {std::pair{"zones", &zones}, {"quests", &quests}, {"items", &items}})
        if (data->is_null()) find(2, table, "", std::string("data/") + table + ".json is not a list", "tools-engineer");
    std::map<std::string, std::pair<int, int>> zone_levels;
    std::set<std::string> zone_ids, quest_ids, item_ids, rewarded;
    // Ids are unique, and every row has one.
    const auto ids = [&](const json& data, const char* table, std::set<std::string>& seen) {
        if (!data.is_array()) return;
        for (const auto& row : data) {
            const auto id = text_of(row, "id");
            if (id.empty()) { find(2, table, "", "a row has no id", "tools-engineer"); continue; }
            if (!seen.insert(id).second) find(2, table, id, "the id is used twice", "tools-engineer");
        }
    };
    ids(zones, "zones", zone_ids);
    ids(quests, "quests", quest_ids);
    ids(items, "items", item_ids);
    report.zones = static_cast<int>(zone_ids.size());
    report.quests = static_cast<int>(quest_ids.size());
    report.items = static_cast<int>(item_ids.size());
    if (zones.is_array()) for (const auto& zone : zones) {
        if (zone.is_object() && zone.contains("levels") && zone["levels"].is_array() && zone["levels"].size() == 2 && zone["levels"][0].is_number() && zone["levels"][1].is_number())
            zone_levels[text_of(zone, "id")] = {zone["levels"][0].get<int>(), zone["levels"][1].get<int>()};
    }
    // Quests: their zone, their requirements, their rewards, their level, and whether anyone can reach them.
    std::map<std::string, std::vector<std::string>> requires_of;
    std::set<std::string> starts;
    const std::string first_zone = zones.is_array() && !zones.empty() ? text_of(zones[0], "id") : std::string();
    if (quests.is_array()) for (const auto& quest : quests) {
        const auto id = text_of(quest, "id");
        if (id.empty()) continue;
        const auto zone = text_of(quest, "zone");
        if (!zone.empty() && !zone_ids.empty() && !zone_ids.count(zone)) find(2, "quests", id, "its zone “" + zone + "” does not exist", "quest-designer");
        if (text_of(quest, "giver").empty()) find(1, "quests", id, "has no giver", "quest-designer");
        for (const auto& need : list_of(quest, "requires")) if (!quest_ids.count(need)) find(2, "quests", id, "requires “" + need + "”, which does not exist", "quest-designer");
        for (const auto& reward : list_of(quest, "rewards")) {
            rewarded.insert(reward);
            if (!item_ids.empty() && !item_ids.count(reward)) find(2, "quests", id, "rewards “" + reward + "”, which is not an item", "quest-designer");
        }
        if (quest.contains("level") && quest["level"].is_number()) {
            const int level = quest["level"].get<int>();
            if (const auto band = zone_levels.find(zone); band != zone_levels.end() && (level < band->second.first || level > band->second.second))
                find(1, "quests", id, "level " + std::to_string(level) + " is outside its zone's band (" + std::to_string(band->second.first) + "–" + std::to_string(band->second.second) + ")", "level-designer");
        }
        requires_of[id] = list_of(quest, "requires");
        const bool start = quest.contains("start") && quest["start"].is_boolean() && quest["start"].get<bool>();
        if (start || (requires_of[id].empty() && (zone == first_zone || zone_ids.empty()))) starts.insert(id);
    }
    // Reachable: from the starting quests, any quest whose requirements are all reached.
    std::set<std::string> reached = starts;
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& [id, needs] : requires_of) {
            if (reached.count(id) || needs.empty()) continue;
            if (std::all_of(needs.begin(), needs.end(), [&](const std::string& need) { return reached.count(need) > 0; })) reached.insert(id), grew = true;
        }
    }
    for (const auto& [id, needs] : requires_of) if (!reached.count(id)) find(2, "quests", id, needs.empty() ? "is unreachable: nothing leads to it, and it is not a start" : "is unreachable: what it requires can never all be done", "quest-designer");
    // Items: each comes from somewhere real; the power curve rises with rarity.
    const std::vector<std::string> rarities = {"common", "uncommon", "rare", "epic", "legendary"};
    std::map<std::string, std::pair<double, int>> power;
    if (items.is_array()) for (const auto& item : items) {
        const auto id = text_of(item, "id");
        if (id.empty()) continue;
        const auto sources = list_of(item, "sources");
        if (sources.empty() && !rewarded.count(id)) find(2, "items", id, "drops from nowhere: no source, and no quest gives it", "systems-designer");
        for (const auto& source : sources) {
            const auto colon = source.find(':');
            const auto kind = source.substr(0, colon), what = colon == std::string::npos ? std::string() : source.substr(colon + 1);
            if (kind == "zone" && !zone_ids.empty() && !zone_ids.count(what)) find(2, "items", id, "drops in the zone “" + what + "”, which does not exist", "systems-designer");
            if (kind == "quest" && !quest_ids.count(what)) find(2, "items", id, "comes from the quest “" + what + "”, which does not exist", "systems-designer");
        }
        const auto rarity = lower(text_of(item, "rarity"));
        if (!rarity.empty() && std::find(rarities.begin(), rarities.end(), rarity) == rarities.end()) find(1, "items", id, "its rarity “" + rarity + "” is not one of common, uncommon, rare, epic, legendary", "systems-designer");
        if (item.contains("power") && item["power"].is_number() && !rarity.empty()) power[rarity].first += item["power"].get<double>(), ++power[rarity].second;
    }
    double last = -1;
    std::string last_name;
    for (const auto& rarity : rarities) {
        const auto found = power.find(rarity);
        if (found == power.end() || found->second.second == 0) continue;
        const double average = found->second.first / found->second.second;
        if (last >= 0 && average <= last)
            find(1, "items", "", rarity + " items average " + std::to_string(static_cast<int>(std::lround(average))) + " power, no more than " + last_name + " ones (" + std::to_string(static_cast<int>(std::lround(last))) + "): the curve does not rise", "systems-designer");
        last = average, last_name = rarity;
    }
    std::stable_sort(report.findings.begin(), report.findings.end(), [](const ContentFinding& a, const ContentFinding& b) { return a.level > b.level; });
    return report;
}

} // namespace stellar
