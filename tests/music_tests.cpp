// The music studio's core (core/music): the audio lock, measuring a WAV, a cue's checks, what the code plays, /score.
#include "music.hpp"
#include "workspace.hpp"

#include <algorithm>
#include <cmath>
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

void put(std::string& out, std::uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) out += static_cast<char>((value >> (8 * i)) & 0xFF);
}

// A 16-bit WAV of a sine: `seconds` long, then `tail` seconds of silence.
std::string wav(double seconds, double amplitude, int rate = 44100, int channels = 1, double tail = 0, double hertz = 441.0) {
    const auto frames = static_cast<std::uint32_t>(std::llround((seconds + tail) * rate));
    const auto loud = static_cast<std::uint32_t>(std::llround(seconds * rate));
    std::string data;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double value = i < loud ? amplitude * std::sin(2.0 * M_PI * hertz * i / rate) : 0.0;
        const auto sample = static_cast<std::int16_t>(std::lround(std::clamp(value, -1.0, 1.0) * 32767.0));
        for (int c = 0; c < channels; ++c) put(data, static_cast<std::uint16_t>(sample), 2);
    }
    std::string out = "RIFF";
    put(out, static_cast<std::uint32_t>(36 + data.size()), 4);
    out += "WAVEfmt ";
    put(out, 16, 4); put(out, 1, 2); put(out, static_cast<std::uint32_t>(channels), 2); put(out, static_cast<std::uint32_t>(rate), 4);
    put(out, static_cast<std::uint32_t>(rate * channels * 2), 4); put(out, static_cast<std::uint32_t>(channels * 2), 2); put(out, 16, 2);
    out += "data";
    put(out, static_cast<std::uint32_t>(data.size()), 4);
    return out + data;
}

const CueCheck& check(const std::vector<CueCheck>& all, const std::string& id) {
    for (const auto& one : all) if (one.id == id) return one;
    throw std::runtime_error("no check " + id);
}

void measure_tests() {
    Cue cue;
    expect(measure_wav(wav(2.0, 0.5, 44100, 2), cue), "a WAV is measured: " + cue.problem);
    expect(cue.rate == 44100 && cue.channels == 2 && cue.bits == 16 && cue.frames == 88200, "its format");
    expect(std::fabs(cue.seconds - 2.0) < 0.001 && std::fabs(cue.peak - 0.5) < 0.01, "its length and peak");
    expect(std::fabs(cue.level - (-9.03)) < 0.2, "a half-scale sine is about -9 dB: " + std::to_string(cue.level));
    expect(cue.clipped == 0 && cue.tail_ms < 5 && cue.seam < 0.05 && cue.peaks.size() == 600, "no clipping, no tail, a clean seam");
    expect(cue.peaks[10].second > 0.4f && cue.peaks[10].first < -0.4f, "the picture's slices");

    expect(measure_wav(wav(1.0, 0.5, 44100, 1, 0.25), cue) && std::fabs(cue.tail_ms - 250) < 5, "a tail of silence: " + std::to_string(cue.tail_ms));
    expect(measure_wav(wav(0.5, 1.5), cue) && cue.clipped > 100, "a sine past full scale clips");
    expect(measure_wav(wav(0.50025, 0.8, 44100, 1, 0, 1000.0), cue) && cue.seam > 0.12, "a loop cut mid-wave has a seam: " + std::to_string(cue.seam));
    expect(!measure_wav("RIFFxxxxOGG ", cue) && !cue.problem.empty() && !cue.measured, "what is not a WAV says so");
    expect(cue_length_words(12.52) == "12.5 s" && cue_length_words(64) == "1:04", "lengths in words");
}

void check_tests() {
    AudioLock lock;
    lock.tempo = 120, lock.level = -9, lock.known = true;
    Cue cue;
    cue.name = "marsh-theme", cue.file = "assets/audio/music/marsh-theme.wav", cue.kind = CueKind::Loop;
    measure_wav(wav(8.0, 0.5), cue);   // four bars at 120
    CuesAsked asked;
    asked.used.insert("marsh-theme.wav");
    const std::string credits = "# Credits\n- marsh-theme.wav · written by the studio · CC0\n- jumper.wav · x\n";
    auto checks = check_cue(cue, lock, credits, asked);
    expect(cue_checks_failing(checks) == 0, "a good loop fails " + std::to_string(cue_checks_failing(checks)));
    expect(check(checks, "bars").words == "4 bars at 120.0 bpm" && check(checks, "used").words == "The code plays it", "bars and use");
    expect(check(checks, "source").words.find("CC0") != std::string::npos, "the credit line is shown");

    expect(!check(check_cue(cue, lock, "", asked), "source").passes, "no credits, no source");
    Cue jump = cue;
    jump.name = "jump", jump.file = "assets/audio/sfx/jump.wav";
    expect(credit_of(credits, jump).empty(), "jump is not jumper");

    measure_wav(wav(7.0, 0.5), cue);
    expect(!check(check_cue(cue, lock, credits, asked), "bars").passes, "3.5 bars is not a loop");
    measure_wav(wav(8.0, 0.05), cue);
    expect(!check(check_cue(cue, lock, credits, asked), "level").passes, "far under the lock's level");
    measure_wav(wav(7.8, 0.5, 44100, 1, 0.2), cue);
    expect(!check(check_cue(cue, lock, credits, asked), "tail").passes && check(check_cue(cue, lock, credits, asked), "bars").passes, "a tail of silence gaps the loop");
    measure_wav(wav(8.0, 0.5, 22050), cue);
    expect(!check(check_cue(cue, lock, credits, asked), "format").passes, "22 kHz is not a rate engines want");

    Cue ogg;
    ogg.name = "wind", ogg.file = "assets/audio/ambience/wind.ogg", ogg.kind = CueKind::Ambience;
    checks = check_cue(ogg, lock, credits, {});
    expect(check(checks, "format").passes && check(checks, "format").words.find("WAV") != std::string::npos && !check(checks, "source").passes, "an ogg is not measured, and says so");

    expect(cue_kind("assets/audio/music/theme.wav") == CueKind::Loop && cue_kind("assets/audio/sfx/jump.wav") == CueKind::Effect, "kinds by place");
    expect(cue_kind("assets/audio/stingers/win.wav") == CueKind::Stinger && cue_kind("assets/audio/ambience/marsh.ogg") == CueKind::Ambience, "stingers and ambience");
}

void file_tests() {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("stellar-music-tests-" + std::to_string(getpid()));
    fs::remove_all(root);
    fs::create_directories(root / "assets" / "audio" / "music");
    fs::create_directories(root / "assets" / "audio" / "sfx");
    fs::create_directories(root / "src");
    write_file(root / "audio-lock.json", R"({"key":"D minor","tempo":96,"instruments":["felt piano","bowed glass"],"level":-16})");
    write_file(root / "assets" / "audio" / "music" / "marsh-theme.wav", wav(1.0, 0.5));
    write_file(root / "assets" / "audio" / "sfx" / "jump.ogg", "OggS");
    write_file(root / "assets" / "CREDITS.md", "- marsh-theme.wav: ours\n");
    write_file(root / "src" / "game.js", "load.audio('theme', 'assets/audio/music/marsh-theme.wav'); load.audio('land', \"audio/sfx/land.ogg\"); const x = `${name}.wav`;");

    const auto lock = read_audio_lock(root);
    expect(lock.known && lock.key == "D minor" && lock.tempo == 96 && lock.instruments.size() == 2 && lock.level == -16, "the audio lock");
    expect(!read_audio_lock(root / "src").known, "no lock, not known");
    const auto files = cue_files(root);
    expect(files.size() == 2, "both cues are found");
    std::vector<Cue> cues;
    for (const auto& file : files) cues.push_back(read_cue(root, file));
    expect(cues[0].place == "assets/audio/music/marsh-theme.wav" && cues[0].measured && cues[0].kind == CueKind::Loop && cues[0].title == "Marsh theme", "a WAV cue");
    expect(!cues[1].measured && cues[1].kind == CueKind::Effect && cues[1].bytes == 4, "an ogg cue");
    const auto asked = cues_asked(root, cues);
    expect(asked.used == std::set<std::string>{"marsh-theme.wav"}, "what the code plays");
    expect(asked.missing == std::vector<std::string>{"land.ogg"}, "and what it plays that is not there");
    expect(!credit_of(read_credits(root), cues[0]).empty() && credit_of(read_credits(root), cues[1]).empty(), "credits by file");
    fs::remove_all(root);
}

void skill_tests() {
    const std::string skill = score_skill_text();
    expect(skill.find("name: score") != std::string::npos, "the skill is compiled in");
    for (const auto& command : score_commands()) expect(skill.find("| `" + std::string(command.name)) != std::string::npos, std::string("the skill's table names ") + command.name);
    ScoreContext context;
    context.cue = "assets/audio/music/marsh-theme.wav", context.failing = "- Tail: 200 ms of silence at the end\n", context.lock = true;
    auto prompt = score_command_prompt("loop", context);
    expect(prompt.find("sound-designer") != std::string::npos && prompt.find("Make assets/audio/music/marsh-theme.wav loop cleanly") != std::string::npos, "loop names the open cue");
    expect(prompt.find("200 ms of silence") != std::string::npos && prompt.find("THE SCORE SKILL") != std::string::npos, "with what fails and the skill");
    expect(prompt.find("no audio lock yet") == std::string::npos, "and no word about a lock that exists");
    context.skill_file = ".stellar/skills/score/SKILL.md", context.lock = false;
    prompt = score_command_prompt("something warmer", context);
    expect(prompt.find("THE SCORE SKILL") == std::string::npos && prompt.find("something warmer") != std::string::npos && prompt.find("no audio lock yet") != std::string::npos, "plain words, the copy, and the missing lock");
    expect(score_command_prompt("compose a night theme", {}).find("makes no audio itself") != std::string::npos, "compose is honest about what Stellar does");
}

} // namespace

int main() {
    try {
        measure_tests();
        check_tests();
        file_tests();
        skill_tests();
        std::cout << "All music tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
