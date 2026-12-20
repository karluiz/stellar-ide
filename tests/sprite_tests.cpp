// A sprite as text (core/sprite): reading and writing the file, the checks, the sheet and atlas, bringing a picture in.
#include "sprite.hpp"
#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unistd.h>

namespace {

using namespace stellar;

void expect(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

const char* kCrab =
    "# Marsh crab\n"
    "size 4 4\n"
    "colour k night\n"
    "colour m moss\n"
    "hitbox 0 1 4 3\n"
    "\n"
    "state idle loops fps 2\n"
    "frame\n"
    "....\n"
    ".kk.\n"
    "kmmk\n"
    "k..k\n"
    "\n"
    "state jump once from jump_ms\n"
    "frame take-off\n"
    ".kk.\n"
    "kmmk\n"
    "k..k\n"
    "....\n"
    "frame the top\n"
    ".kk.\n"
    "kmmk\n"
    ".kk.\n"
    "....\n";

StyleLock lock() {
    StyleLock out;
    out.palette = {{"night", 16, 20, 30}, {"moss", 90, 140, 80}, {"fog", 220, 225, 230}};
    out.grid = 4;
    out.known = true;
    return out;
}

const SpriteCheck& check(const std::vector<SpriteCheck>& all, const std::string& id) {
    for (const auto& one : all) if (one.id == id) return one;
    throw std::runtime_error("no check " + id);
}

void format_tests() {
    auto sprite = parse_sprite(kCrab, "marsh-crab");
    expect(sprite.problems.empty(), "a good file has problems: " + (sprite.problems.empty() ? "" : sprite.problems[0]));
    expect(sprite.title == "Marsh crab" && sprite.width == 4 && sprite.height == 4, "title and size");
    expect(sprite.colours.size() == 2 && sprite.has_hitbox && sprite.hit_h == 3, "colours and hitbox");
    expect(sprite.states.size() == 2 && sprite.frame_count() == 3, "states and frames");
    expect(sprite.states[1].play == SpritePlay::Once && sprite.states[1].from == "jump_ms", "a state's play and timing");
    expect(sprite.states[1].frames[1].moment == "the top", "a frame's moment");
    expect(sprite_text(sprite) == kCrab, "writing gives the same text back:\n" + sprite_text(sprite));

    resolve_sprite(sprite, lock());
    expect(sprite.colour('k')->locked && sprite.colour('m')->r == 90, "colours come from the lock by name");
    const auto pixels = render_sprite_frame(sprite, sprite.states[0].frames[0]);
    expect(pixels.size() == 64 && pixels[3] == 0 && pixels[(4 + 1) * 4] == 16 && pixels[(4 + 1) * 4 + 3] == 255, "a frame's pixels");

    const std::vector<TuningValue> tuning = [] { TuningValue v; v.name = "jump_ms"; v.value = 300; return std::vector<TuningValue>{v}; }();
    expect(sprite_frame_ms(sprite.states[0], tuning) == 500, "fps 2 is 500 ms a frame");
    expect(sprite_frame_ms(sprite.states[1], tuning) == 150, "a state follows its tuning value");
    expect(sprite_frame_ms(sprite.states[1], {}) == 0, "an unknown tuning value says no time");

    const auto bad = parse_sprite("size 4 2\ncolour k night\nframe\nkk\nkzzk\nwhat is this\n", "bad");
    expect(bad.problems.size() >= 3, "a short row, an unknown letter and stray words are problems");
    expect(bad.states.size() == 1 && bad.states[0].frames[0].rows.size() == 2 && bad.states[0].frames[0].rows[1] == "k..k", "and the frame is still whole");
    expect(!parse_sprite("", "empty").problems.empty(), "an empty file says it has no size");

    const auto fresh = parse_sprite(new_sprite_text("Lantern bearer", 8, 8, lock()), "lantern-bearer");
    expect(fresh.problems.empty() && fresh.colours.size() == 3 && fresh.frame_count() == 1 && fresh.colour('n') && fresh.colour('f'), "a new sprite letters the lock's colours");
    expect(parse_sprite(new_sprite_text("", 8, 8, {}), "x").colours.size() == 4, "and has four of its own without a lock");
}

void check_tests() {
    auto sprite = parse_sprite(kCrab, "marsh-crab");
    resolve_sprite(sprite, lock());
    auto checks = check_sprite(sprite, lock(), {}, {"idle", "jump"});
    expect(sprite_checks_failing(checks) == 0, "a good sprite fails: " + std::to_string(sprite_checks_failing(checks)));
    expect(check(checks, "states").words == "Every state the game plays has frames", "states words");

    checks = check_sprite(sprite, lock(), {}, {"idle", "dash"});
    expect(!check(checks, "states").passes && check(checks, "states").words.find("dash") != std::string::npos, "a state the game plays with no frames");

    auto off = sprite;
    off.colours.push_back({'x', "pink", "#FF00FF", 255, 0, 255, true, false});
    off.states[0].frames[0].rows[1] = ".xk.";
    resolve_sprite(off, lock());
    expect(!check(check_sprite(off, lock(), {}, {}), "palette").passes, "a colour off the lock");
    expect(check(check_sprite(off, {}, {}, {}), "palette").passes, "no lock, no palette failure");

    auto odd = sprite;
    odd.width = 5;
    expect(!check(check_sprite(odd, lock(), {}, {}), "grid").passes, "a size off the grid");

    auto shiver = sprite;
    shiver.states[0].frames.push_back({"", {".kk.", "kmmk", "k..k", "...."}});
    const auto feet = check(check_sprite(shiver, lock(), {}, {}), "feet");
    expect(!feet.passes && feet.state == 0 && feet.frame == 1, "a grounded frame off the line: " + feet.words);
    expect(check(check_sprite(sprite, lock(), {}, {}), "feet").passes, "a jump may leave the ground");

    expect(check(check_sprite(sprite, lock(), {{"fog", 220, 225, 230}}, {}), "readable").passes, "dark on light reads");
    expect(!check(check_sprite(sprite, lock(), {{"night", 16, 20, 30}}, {}), "readable").passes, "an outline the colour of the ground is lost");

    auto box = sprite;
    box.hit_w = 9;
    expect(!check(check_sprite(box, lock(), {}, {}), "hitbox").passes, "a hitbox outside the picture");
    box.hit_x = 0, box.hit_y = 0, box.hit_w = 1, box.hit_h = 1;
    expect(!check(check_sprite(box, lock(), {}, {}), "hitbox").passes, "a hitbox that misses the body");
}

void sheet_tests() {
    auto sprite = parse_sprite(kCrab, "marsh-crab");
    resolve_sprite(sprite, lock());
    const auto sheet = pack_sprite_sheet(sprite);
    expect(sheet.width == 12 && sheet.height == 4 && sheet.cells.size() == 3 && sheet.cells[2].x == 8, "three frames in a row");
    expect(sheet.rgba[(0 * 12 + 4 + 1) * 4 + 3] == 255, "the second frame's first row is drawn");

    TuningValue jump;
    jump.name = "jump_ms", jump.value = 300;
    const auto atlas = nlohmann::json::parse(sprite_atlas_json(sprite, sheet, {jump}));
    expect(atlas["frames"].size() == 3 && atlas["frames"]["jump/1"]["frame"]["x"] == 8, "the atlas places every frame");
    expect(atlas["animations"].size() == 2 && atlas["animations"][1]["key"] == "marsh-crab-jump", "animations are <sprite>-<state>");
    expect(atlas["animations"][0]["frameRate"] == 2 && atlas["animations"][0]["repeat"] == -1, "a loop's rate");
    expect(atlas["animations"][1]["repeat"] == 0 && atlas["animations"][1]["moments"][0] == "take-off", "a once state and its moments");
    expect(atlas["meta"]["image"] == "marsh-crab.png" && atlas["hitbox"]["h"] == 3, "the sheet's name and the hitbox");

    const auto png = encode_png(sheet.rgba.data(), sheet.width, sheet.height);
    expect(png.size() > 60 && png.substr(1, 3) == "PNG" && png.substr(12, 4) == "IHDR" && png.substr(png.size() - 8, 4) == "IEND", "a PNG's shape");
    expect(static_cast<unsigned char>(png[19]) == 12 && static_cast<unsigned char>(png[23]) == 4, "and its size");
    expect(encode_png(nullptr, 4, 4).empty(), "no pixels, no PNG");
}

void file_tests() {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("stellar-sprite-tests-" + std::to_string(getpid()));
    fs::remove_all(root);
    fs::create_directories(root / "assets" / "sprites");
    fs::create_directories(root / "src");
    write_file(root / "style-lock.json", R"({"palette":[{"name":"night","hex":"#10141E"},{"name":"moss","hex":"#5A8C50"}],"grid":4,"grounds":["moss","#FFFFFF","nothing"]})");
    write_file(root / "assets" / "sprites" / "marsh-crab.sprite", kCrab);
    write_file(root / "src" / "game.js", "this.anims.play('marsh-crab-idle'); play(\"marsh-crab-dash\"); const x = 'marsh-crab-'; // marsh-crab-walk");

    expect(sprites_folder(root) == root / "assets" / "sprites", "where sprites live");
    const auto files = sprite_files(root);
    expect(files.size() == 1, "the sprite is found");
    auto sprite = read_sprite(files[0]);
    const auto lock = read_style_lock(root);
    resolve_sprite(sprite, lock);
    expect(sprite.name == "marsh-crab" && sprite.colour('k')->locked, "read and resolved");
    expect(sprite_grounds(root, lock).size() == 2, "grounds by name or hex");
    const auto asked = sprite_states_asked(root, {"marsh-crab"});
    expect(asked.count("marsh-crab") && asked.at("marsh-crab") == std::set<std::string>{"idle", "dash"}, "the states the code plays");

    expect(sprite_sheet_stale(sprite), "no sheet yet");
    expect(export_sprite(sprite, {}).empty(), "the sheet is written");
    expect(fs::is_regular_file(root / "assets" / "sprites" / "marsh-crab.png") && fs::is_regular_file(root / "assets" / "sprites" / "marsh-crab.json"), "png and atlas beside it");
    expect(!sprite_sheet_stale(sprite), "and it is fresh");
    expect(sprite_file_name(root, "Marsh Crab!") == "marsh-crab-2" && sprite_file_name(root, "  ") == "sprite", "file names");
    fs::remove_all(root);
}

void import_tests() {
    // Two 2×2 frames side by side: near-night, near-moss, and clear.
    const std::uint8_t pixels[] = {
        18, 22, 28, 255,   0, 0, 0, 0,     95, 135, 85, 255,  95, 135, 85, 255,
        18, 22, 28, 255,   200, 220, 240, 255,  0, 0, 0, 0,   18, 22, 28, 255,
    };
    const auto in = import_sprite_pixels("Pebble", pixels, 4, 2, 2, lock());
    expect(in.frames == 2 && in.colours_before == 3 && in.colours_after == 3, "frames and colours");
    auto sprite = parse_sprite(in.text, "pebble");
    resolve_sprite(sprite, lock());
    expect(sprite.problems.empty() && sprite.width == 2 && sprite.states[0].frames.size() == 2, "it reads back");
    expect(check(check_sprite(sprite, lock(), {}, {}), "palette").passes, "and every colour is the lock's now");
    expect(sprite.states[0].frames[0].rows[0] == "n.", "nothing stays nothing: " + sprite.states[0].frames[0].rows[0]);
    const auto own = import_sprite_pixels("Pebble", pixels, 4, 2, 0, {});
    expect(own.frames == 1 && own.text.find("#121C1C") == std::string::npos && own.text.find("#12161C") != std::string::npos, "without a lock it keeps its colours:\n" + own.text);
}

void skill_tests() {
    const std::string skill = sprite_skill_text();
    expect(skill.find("name: sprite") != std::string::npos && skill.find("| `draw [what]` |") != std::string::npos, "the skill is compiled in, with its commands");
    for (const auto& command : sprite_commands()) expect(skill.find("| `" + std::string(command.name)) != std::string::npos, std::string("the skill's table names ") + command.name);

    SpriteContext context;
    context.sprite = "marsh-crab", context.state = "jump", context.frame = 1;
    context.failing = "Feet: Idle frame 2 lifts the feet 1 px";
    auto prompt = sprite_command_prompt("fix feet", context);
    expect(prompt.find("asset-smith") != std::string::npos && prompt.find("assets/sprites/marsh-crab.sprite: the feet check") != std::string::npos, "fix names the sprite and the check");
    expect(prompt.find("state jump, frame 2") != std::string::npos && prompt.find("lifts the feet") != std::string::npos, "and carries what is open and what fails");
    expect(prompt.find("THE SPRITE SKILL") != std::string::npos, "with the skill's text when the workspace has no copy");
    context.skill_file = ".stellar/skills/sprite/SKILL.md";
    prompt = sprite_command_prompt("a heron that fishes", context);
    expect(prompt.find("THE SPRITE SKILL") == std::string::npos && prompt.find(".stellar/skills/sprite/SKILL.md") != std::string::npos, "or where the copy is");
    expect(prompt.find("a heron that fishes") != std::string::npos, "plain words are passed on");
    expect(sprite_command_prompt("draw a heron", {}).find("four candidates") != std::string::npos, "draw asks for four");
}

} // namespace

void tool_tests() {
    SpriteFrame frame;
    frame.rows = {"....", "....", "....", "...."};
    sprite_rect(frame, 4, 4, 0, 0, 3, 3, 'k');
    expect(frame.rows[0] == "kkkk" && frame.rows[1] == "k..k" && frame.rows[3] == "kkkk", "a rectangle is its outline");
    sprite_fill(frame, 4, 4, 1, 1, 'g');
    expect(frame.rows[1] == "kggk" && frame.rows[2] == "kggk" && frame.rows[0] == "kkkk", "a fill stops at another colour");
    sprite_fill(frame, 4, 4, 9, 9, 'g');   // (outside: nothing happens)
    frame.rows = {"....", "....", "....", "...."};
    sprite_line(frame, 4, 4, 0, 0, 3, 3, 'k');
    expect(frame.rows[0] == "k..." && frame.rows[1] == ".k.." && frame.rows[3] == "...k", "a line goes corner to corner");
    sprite_flip(frame, 4);
    expect(frame.rows[0] == "...k" && frame.rows[3] == "k...", "flipped left for right");
    sprite_shift(frame, 4, 4, 1, 0);
    expect(frame.rows[0] == "k..." && frame.rows[3] == ".k..", "shifted by a pixel, round the edge");

    auto tile = parse_sprite("# Ground\nkind tile joins left right\nsize 4 2\ncolour k #101010 night\n\nstate idle holds\nframe still\nkkkk\nk...\n", "ground");
    expect(tile.tile && tile.joins == "lr" && tile.problems.empty(), "a tile says its kind and the sides it joins on");
    expect(sprite_text(tile).find("kind tile joins left right") != std::string::npos, "and the text keeps it");
    auto checks = check_sprite(tile, {}, {}, {});
    bool found = false, passes = true;
    for (const auto& check : checks) if (check.id == "joins") found = true, passes = check.passes;
    expect(found && !passes, "a tile whose left edge has a pixel its right edge lacks does not join");
    tile.states[0].frames[0].rows[1] = "k..k";
    for (const auto& check : check_sprite(tile, {}, {}, {})) if (check.id == "joins") passes = check.passes;
    expect(passes, "and joins once both edges meet");
    auto whole = parse_sprite("# Wall\nkind tile\nsize 2 2\ncolour k #101010 night\n\nstate idle holds\nframe still\nkk\n..\n", "wall");
    expect(whole.joins == "lrtb", "with no side named, all four");
    for (const auto& check : check_sprite(whole, {}, {}, {})) if (check.id == "joins") passes = check.passes;
    expect(!passes, "top and bottom are held too");
}

int main() {
    try {
        tool_tests();
        format_tests();
        check_tests();
        sheet_tests();
        file_tests();
        import_tests();
        skill_tests();
        std::cout << "All sprite tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
