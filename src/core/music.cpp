#include "music.hpp"

#include "score_skill.hpp"
#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

namespace stellar {
namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

std::string lower(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string trim(std::string text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.pop_back();
    const auto first = text.find_first_not_of(" \t\r\n");
    return first == std::string::npos ? std::string() : text.substr(first);
}

bool sound_file(const fs::path& file) {
    static const std::set<std::string> kinds = {".wav", ".ogg", ".mp3", ".flac", ".m4a", ".opus"};
    return kinds.count(lower(file.extension().string())) > 0;
}

std::uint32_t u32(const std::string& bytes, size_t at) {
    return static_cast<std::uint8_t>(bytes[at]) | (static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[at + 1])) << 8) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[at + 2])) << 16) | (static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[at + 3])) << 24);
}
std::uint16_t u16(const std::string& bytes, size_t at) {
    return static_cast<std::uint16_t>(static_cast<std::uint8_t>(bytes[at]) | (static_cast<std::uint8_t>(bytes[at + 1]) << 8));
}

std::string one_decimal(double value) {
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(1);
    out << value;
    return out.str();
}

std::string rate_words(int rate) {
    return rate % 1000 == 0 ? std::to_string(rate / 1000) + " kHz" : one_decimal(rate / 1000.0) + " kHz";
}

} // namespace

fs::path audio_lock_file(const fs::path& root) { return root / "audio-lock.json"; }

AudioLock read_audio_lock(const fs::path& root) {
    AudioLock out;
    std::ifstream in(audio_lock_file(root));
    const auto data = json::parse(in, nullptr, false);
    if (!data.is_object()) return out;
    if (data.contains("key") && data["key"].is_string()) out.key = data["key"].get<std::string>().substr(0, 40);
    if (data.contains("tempo") && data["tempo"].is_number()) out.tempo = std::clamp(data["tempo"].get<double>(), 0.0, 400.0);
    if (data.contains("level") && data["level"].is_number()) out.level = std::clamp(data["level"].get<double>(), -60.0, 0.0);
    if (data.contains("instruments") && data["instruments"].is_array()) for (const auto& item : data["instruments"])
        if (item.is_string() && out.instruments.size() < 24) out.instruments.push_back(item.get<std::string>().substr(0, 60));
    out.known = !out.key.empty() || out.tempo > 0 || !out.instruments.empty() || out.level < 0;
    return out;
}

const char* cue_kind_word(CueKind kind) {
    switch (kind) {
        case CueKind::Loop: return "Loop";
        case CueKind::Stinger: return "Stinger";
        case CueKind::Ambience: return "Ambience";
        default: return "Effect";
    }
}

CueKind cue_kind(const fs::path& place) {
    const auto said = lower(place.generic_string());
    const auto has = [&](const char* word) { return said.find(word) != std::string::npos; };
    if (has("sting") || has("jingle") || has("fanfare")) return CueKind::Stinger;
    if (has("amb") || has("atmos") || has("room-tone")) return CueKind::Ambience;
    if (has("sfx") || has("effects/") || has("fx/")) return CueKind::Effect;
    if (has("music") || has("loop") || has("theme") || has("bgm") || has("song") || has("layer") || has("stem")) return CueKind::Loop;
    return CueKind::Effect;
}

std::vector<fs::path> cue_files(const fs::path& root) {
    std::vector<fs::path> out;
    std::error_code error;
    for (const char* base : {"assets", "public/assets", "src/assets"}) for (const char* place : {"audio", "music", "sfx", "sounds", "sound", "stingers"}) {
        const auto folder = root / base / place;
        if (!fs::is_directory(folder, error)) continue;
        for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, error), end; it != end && out.size() < 300; it.increment(error)) {
            if (error) break;
            if (it->is_regular_file(error) && sound_file(it->path())) out.push_back(it->path());
        }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

bool measure_wav(const std::string& bytes, Cue& cue, int slices) {
    cue.measured = false;
    cue.peaks.clear();
    if (bytes.size() < 44 || bytes.compare(0, 4, "RIFF") != 0 || bytes.compare(8, 4, "WAVE") != 0) { cue.problem = "Not a WAV file"; return false; }
    int format = 0, block = 0;
    size_t data_at = 0, data_size = 0;
    for (size_t at = 12; at + 8 <= bytes.size();) {
        const size_t size = u32(bytes, at + 4);
        const auto name = bytes.substr(at, 4);
        if (name == "fmt " && size >= 16 && at + 8 + 16 <= bytes.size()) {
            format = u16(bytes, at + 8);
            cue.channels = u16(bytes, at + 10);
            cue.rate = static_cast<int>(u32(bytes, at + 12));
            block = u16(bytes, at + 20);
            cue.bits = u16(bytes, at + 22);
            if (format == 0xFFFE && size >= 26) format = u16(bytes, at + 8 + 24);   // (extensible: the real format follows)
        } else if (name == "data") {
            data_at = at + 8;
            data_size = std::min(size, bytes.size() - data_at);
            break;
        }
        at += 8 + size + (size & 1);
    }
    const bool integer = format == 1 && (cue.bits == 8 || cue.bits == 16 || cue.bits == 24 || cue.bits == 32);
    const bool real = format == 3 && cue.bits == 32;
    if (!data_at || cue.channels < 1 || cue.channels > 8 || cue.rate < 1000 || (!integer && !real)) { cue.problem = "A WAV Stellar does not measure (compressed, or an unusual format)"; return false; }
    const int wide = cue.bits / 8;
    if (block < wide * cue.channels) block = wide * cue.channels;
    cue.frames = data_size / static_cast<size_t>(block);
    cue.seconds = static_cast<double>(cue.frames) / cue.rate;
    const auto sample = [&](std::uint64_t frame, int channel) -> double {
        const size_t at = data_at + static_cast<size_t>(frame) * static_cast<size_t>(block) + static_cast<size_t>(channel * wide);
        if (real) { float value; std::memcpy(&value, bytes.data() + at, 4); return value; }
        if (wide == 1) return (static_cast<std::uint8_t>(bytes[at]) - 128) / 128.0;
        if (wide == 2) return static_cast<std::int16_t>(u16(bytes, at)) / 32768.0;
        if (wide == 3) {
            std::int32_t value = static_cast<std::uint8_t>(bytes[at]) | (static_cast<std::uint8_t>(bytes[at + 1]) << 8) | (static_cast<std::int8_t>(bytes[at + 2]) << 16);
            return value / 8388608.0;
        }
        return static_cast<std::int32_t>(u32(bytes, at)) / 2147483648.0;
    };
    if (slices < 1) slices = 1;
    cue.peaks.assign(static_cast<size_t>(std::min<std::uint64_t>(static_cast<std::uint64_t>(slices), std::max<std::uint64_t>(1, cue.frames))), {0.0f, 0.0f});
    double squares = 0;
    cue.peak = 0, cue.clipped = 0;
    std::uint64_t first_loud = cue.frames, last_loud = 0;
    constexpr double quiet = 0.001;   // -60 dB: below it, silence
    for (std::uint64_t frame = 0; frame < cue.frames; ++frame) {
        double low = 0, high = 0;
        for (int channel = 0; channel < cue.channels; ++channel) {
            const double value = sample(frame, channel);
            const double size = std::fabs(value);
            squares += value * value;
            if (size > cue.peak) cue.peak = size;
            if (size >= 0.9999) ++cue.clipped;
            low = std::min(low, value), high = std::max(high, value);
        }
        if (std::max(-low, high) > quiet) { if (first_loud == cue.frames) first_loud = frame; last_loud = frame; }
        auto& slice = cue.peaks[static_cast<size_t>(frame * cue.peaks.size() / cue.frames)];
        slice.first = std::min(slice.first, static_cast<float>(low)), slice.second = std::max(slice.second, static_cast<float>(high));
    }
    const double count = static_cast<double>(cue.frames) * cue.channels;
    const double rms = count > 0 ? std::sqrt(squares / count) : 0;
    cue.level = rms > 0.000001 ? 20.0 * std::log10(rms) : -120.0;
    cue.lead_ms = cue.frames && first_loud < cue.frames ? first_loud * 1000.0 / cue.rate : 0;
    cue.tail_ms = cue.frames && first_loud < cue.frames ? (cue.frames - 1 - last_loud) * 1000.0 / cue.rate : 0;
    cue.seam = 0;
    if (cue.frames > 1) for (int channel = 0; channel < cue.channels; ++channel) cue.seam = std::max(cue.seam, std::fabs(sample(cue.frames - 1, channel) - sample(0, channel)));
    cue.measured = true;
    cue.problem.clear();
    return true;
}

Cue read_cue(const fs::path& root, const fs::path& file) {
    Cue cue;
    cue.file = file;
    cue.name = file.stem().string();
    cue.title = cue.name;
    std::replace(cue.title.begin(), cue.title.end(), '-', ' ');
    std::replace(cue.title.begin(), cue.title.end(), '_', ' ');
    if (!cue.title.empty()) cue.title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(cue.title[0])));
    std::error_code error;
    cue.place = fs::relative(file, root, error).generic_string();
    if (error || cue.place.empty()) cue.place = file.filename().string();
    cue.kind = cue_kind(cue.place);
    cue.bytes = fs::file_size(file, error);
    if (lower(file.extension().string()) != ".wav") return cue;
    if (cue.bytes > 200u * 1024u * 1024u) { cue.problem = "Too large to measure (over 200 MB)"; return cue; }
    try { measure_wav(read_file(file), cue); } catch (const std::exception& problem) { cue.problem = problem.what(); }
    return cue;
}

CuesAsked cues_asked(const fs::path& root, const std::vector<Cue>& cues) {
    CuesAsked out;
    static const std::set<std::string> kinds = {".js", ".ts", ".jsx", ".tsx", ".mjs", ".gd", ".cs", ".lua", ".py", ".json", ".tscn"};
    static const std::set<std::string> skipped = {"node_modules", ".git", ".stellar", "build", "dist", "assets", "notes", "marketing", "vendor", "third_party"};
    std::set<std::string> have;
    for (const auto& cue : cues) have.insert(lower(cue.file.filename().string()));
    std::set<std::string> missing;
    std::error_code error;
    int files = 0;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error), end; it != end && files < 400; it.increment(error)) {
        if (error) break;
        const auto name = it->path().filename().string();
        if (it->is_directory(error)) {
            if (skipped.count(name) || (!name.empty() && name[0] == '.')) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(error) || !kinds.count(lower(it->path().extension().string())) || it->file_size(error) > 512 * 1024) continue;
        if (name == "package-lock.json" || name == "audio-lock.json") continue;
        ++files;
        std::string text;
        try { text = read_file(it->path()); } catch (const std::exception&) { continue; }
        // Every quoted string that ends as a sound file does: its last part is the cue the code plays.
        for (const char* ending : {".wav", ".ogg", ".mp3", ".flac", ".m4a", ".opus"}) {
            const std::string wanted = ending;
            for (size_t at = text.find(wanted); at != std::string::npos; at = text.find(wanted, at + 1)) {
                const size_t stop = at + wanted.size();
                if (stop >= text.size() || (text[stop] != '\'' && text[stop] != '"' && text[stop] != '`')) continue;
                size_t from = at;
                while (from > 0 && text[from - 1] != text[stop] && text[from - 1] != '/' && text[from - 1] != '\n' && at - from < 80) --from;
                if (from == 0 || (text[from - 1] != text[stop] && text[from - 1] != '/')) continue;
                const auto file = lower(text.substr(from, stop - from));
                if (file.size() <= wanted.size() || file.find_first_of(" ${}*") != std::string::npos) continue;
                if (have.count(file)) out.used.insert(file);
                else missing.insert(file);
            }
        }
    }
    out.missing.assign(missing.begin(), missing.end());
    if (out.missing.size() > 20) out.missing.resize(20);
    return out;
}

std::string read_credits(const fs::path& root) {
    std::error_code error;
    for (const char* place : {"assets/CREDITS.md", "public/assets/CREDITS.md", "CREDITS.md"}) {
        if (!fs::is_regular_file(root / place, error) || fs::file_size(root / place, error) > 2u * 1024u * 1024u) continue;
        try { return read_file(root / place); } catch (const std::exception&) {}
    }
    return {};
}

std::string credit_of(const std::string& credits, const Cue& cue) {
    if (credits.empty() || cue.name.empty()) return {};
    const auto whole = lower(credits);
    auto at = whole.find(lower(cue.file.filename().string()));
    if (at == std::string::npos) {
        // (the name alone counts only as a word of its own: "jump" is not "jumper")
        const auto name = lower(cue.name);
        for (at = whole.find(name); at != std::string::npos; at = whole.find(name, at + 1)) {
            const bool before = at == 0 || !(std::isalnum(static_cast<unsigned char>(whole[at - 1])) || whole[at - 1] == '-' || whole[at - 1] == '_');
            const size_t stop = at + name.size();
            const bool after = stop >= whole.size() || !(std::isalnum(static_cast<unsigned char>(whole[stop])) || whole[stop] == '-' || whole[stop] == '_');
            if (before && after) break;
        }
    }
    if (at == std::string::npos) return {};
    const auto from = credits.rfind('\n', at);
    const auto to = credits.find('\n', at);
    auto line = trim(credits.substr(from == std::string::npos ? 0 : from + 1, to == std::string::npos ? std::string::npos : to - (from == std::string::npos ? 0 : from + 1)));
    while (!line.empty() && (line[0] == '-' || line[0] == '*' || line[0] == '|' || line[0] == ' ')) line.erase(0, 1);
    return line.size() > 200 ? line.substr(0, 200) + "…" : line;
}

std::string cue_length_words(double seconds) {
    if (seconds < 60) return one_decimal(seconds) + " s";
    const int whole = static_cast<int>(std::lround(seconds));
    return std::to_string(whole / 60) + ":" + (whole % 60 < 10 ? "0" : "") + std::to_string(whole % 60);
}

std::vector<CueCheck> check_cue(const Cue& cue, const AudioLock& lock, const std::string& credits, const CuesAsked& asked) {
    std::vector<CueCheck> out;
    // Source: where it came from and under what licence, in the credits.
    if (const auto line = credit_of(credits, cue); !line.empty()) out.push_back({"source", true, "Source", line});
    else out.push_back({"source", false, "Source", credits.empty() ? "No assets/CREDITS.md: where it came from and its licence are not recorded" : "Not in assets/CREDITS.md: its source and licence are not recorded"});

    if (!cue.measured) {
        const auto kind = lower(cue.file.extension().string());
        out.push_back({"format", kind != ".wav", "Format", kind == ".wav" ? (cue.problem.empty() ? "It could not be read" : cue.problem)
                                                                         : kind.substr(1) + " · Stellar measures WAV files: keep a WAV master beside it to have it checked"});
    } else {
        const auto said = rate_words(cue.rate) + " · " + (cue.channels == 1 ? "mono" : cue.channels == 2 ? "stereo" : std::to_string(cue.channels) + " channels") + " · " + std::to_string(cue.bits) + " bit";
        if (cue.frames == 0) out.push_back({"format", false, "Format", "The file holds no sound"});
        else if (cue.rate != 44100 && cue.rate != 48000) out.push_back({"format", false, "Format", said + ": engines want 44.1 or 48 kHz"});
        else if (cue.channels > 2) out.push_back({"format", false, "Format", said + ": mono or stereo"});
        else out.push_back({"format", true, "Format", said});

        if (cue.clipped > 2) out.push_back({"clipping", false, "Clipping", std::to_string(cue.clipped) + " samples at full scale: it distorts"});
        else out.push_back({"clipping", true, "Clipping", cue.peak > 0 ? "Peak " + one_decimal(20.0 * std::log10(std::max(cue.peak, 0.000001))) + " dB" : "Silent"});

        const auto level = one_decimal(cue.level) + " dB";
        if (cue.level <= -100) out.push_back({"level", false, "Level", "Silent"});
        else if (lock.level < 0 && cue.kind != CueKind::Effect && std::fabs(cue.level - lock.level) > 4.0)
            out.push_back({"level", false, "Level", level + (cue.level > lock.level ? ", louder" : ", quieter") + " than the lock's " + one_decimal(lock.level) + " dB"});
        else out.push_back({"level", true, "Level", lock.level < 0 && cue.kind != CueKind::Effect ? level + ", at the lock's " + one_decimal(lock.level) + " dB" : level + " on average"});

        if (cue.kind == CueKind::Loop || cue.kind == CueKind::Ambience) {
            if (cue.kind == CueKind::Loop) {
                // A loop is a whole number of bars at the lock's tempo (four beats a bar).
                if (lock.tempo <= 0) out.push_back({"bars", true, "Bars", cue_length_words(cue.seconds) + " · no tempo in the audio lock to count bars by"});
                else {
                    const double bars = cue.seconds * lock.tempo / 60.0 / 4.0;
                    const double off = std::fabs(bars - std::round(bars));
                    const auto tempo = one_decimal(lock.tempo) + " bpm";
                    if (std::round(bars) < 1 || off > 0.02) out.push_back({"bars", false, "Bars", one_decimal(bars) + " bars at " + tempo + ": a loop is a whole number of bars, or it drifts off the beat"});
                    else out.push_back({"bars", true, "Bars", std::to_string(static_cast<int>(std::round(bars))) + (std::round(bars) == 1 ? " bar at " : " bars at ") + tempo});
                }
            }
            if (cue.tail_ms > 40) out.push_back({"tail", false, "Tail", std::to_string(static_cast<int>(std::lround(cue.tail_ms))) + " ms of silence at the end: the loop will gap"});
            else if (cue.lead_ms > 40) out.push_back({"tail", false, "Tail", std::to_string(static_cast<int>(std::lround(cue.lead_ms))) + " ms of silence at the start: the loop will gap"});
            else out.push_back({"tail", true, "Tail", "No silence at either end"});
            if (cue.seam > 0.12) out.push_back({"seam", false, "Seam", "The last sample jumps to the first: it will click each time around"});
            else out.push_back({"seam", true, "Seam", "The end meets the start"});
        } else if (cue.lead_ms > 30) {
            out.push_back({"tail", false, "Start", std::to_string(static_cast<int>(std::lround(cue.lead_ms))) + " ms of silence before it sounds: it will feel late"});
        }
    }
    // Used: the game's code names it.
    const bool used = asked.used.count(lower(cue.file.filename().string())) > 0;
    out.push_back({"used", true, "In the game", used ? "The code plays it" : "The code does not name it yet"});
    return out;
}

int cue_checks_failing(const std::vector<CueCheck>& checks) {
    return static_cast<int>(std::count_if(checks.begin(), checks.end(), [](const CueCheck& one) { return !one.passes; }));
}

// ---- The skill ------------------------------------------------------------------------------------

const char* score_skill_text() { return kScoreSkill; }

const std::vector<ScoreCommand>& score_commands() {
    static const std::vector<ScoreCommand> commands = {
        {"compose", "what", "A new music cue, held to the lock"},
        {"loop", "cue", "Make it close cleanly, on the bar"},
        {"layer", "cue", "Stems that play together"},
        {"stinger", "moment", "A short cue for one moment"},
        {"sfx", "what", "An effect made in code"},
        {"mix", "", "Levels across every cue"},
        {"master", "cue", "To the lock's level and format"},
        {"critique", "cue", "Listen as an audio director"},
    };
    return commands;
}

std::string score_command_prompt(const std::string& said, const ScoreContext& context) {
    const auto all = trim(said);
    const auto space = all.find_first_of(" \t\n");
    auto command = lower(all.substr(0, space));
    auto rest = space == std::string::npos ? std::string() : trim(all.substr(space + 1));
    const bool named = std::any_of(score_commands().begin(), score_commands().end(), [&](const ScoreCommand& one) { return command == one.name; });
    if (!named) command.clear(), rest = all;
    const std::string target = !rest.empty() ? rest : context.cue.empty() ? std::string("the cue the person means") : context.cue;

    std::string ask;
    if (command == "compose") ask = "Compose a new music cue: " + (rest.empty() ? std::string("the one the game needs most") : rest) + ". Hold it to the audio lock, offer a few takes as <name>-1, <name>-2… under assets/audio/music/ and say in a line what each is. The person picks; do not wire any into the game yet. If no tool or service that makes music is connected, say so, write the cue as a description (motif, instruments, bars) the person can take to one, and make nothing that pretends to be it.";
    else if (command == "loop") ask = "Make " + target + " loop cleanly: a whole number of bars at the lock's tempo, no silence at either end, no click at the seam. Keep a copy of the file as it was.";
    else if (command == "layer") ask = "Layer " + target + ": stems that play together and are the same length to the sample, each useful alone, with the rule that brings each in written against a tuning.json value.";
    else if (command == "stinger") ask = "Make a stinger for " + (rest.empty() ? std::string("the moment of the game that most needs one") : rest) + ": short, in the lock's key, ending on a note of the key, under assets/audio/stingers/.";
    else if (command == "sfx") ask = "Make a sound effect for " + (rest.empty() ? std::string("the action that most needs one") : rest) + " in code: jsfxr-like parameters kept as data beside the file (assets/audio/sfx/<name>.json), the WAV rendered from them, and the game playing it.";
    else if (command == "mix") ask = "Mix the game's sound: set the level of every cue so music sits under effects and nothing clips, bring what is off to the lock's level, and say what you changed with the numbers.";
    else if (command == "master") ask = "Master " + target + ": to the lock's level, 44.1 or 48 kHz, no clipping, without changing what it is. Keep a copy of the file as it was.";
    else if (command == "critique") ask = "Critique " + target + " as an audio director: what it says, how it sits under play, where it tires on the tenth loop, how it fits the other cues. Change nothing; end with the three changes worth making.";
    else ask = (context.cue.empty() ? std::string("For the game's sound: ") : "For " + context.cue + ": ") + rest;

    std::string out = "Hand this to the sound-designer agent of this studio, one of this workspace's agents (if it is not there, do the work yourself with its craft). Use the score skill";
    out += context.skill_file.empty() ? std::string(", written below") : ": its instructions are in " + context.skill_file;
    out += ". " + ask;
    if (!context.cue.empty()) out += "\n\nThe Music studio has " + context.cue + " open" + (context.measured.empty() ? std::string() : " (" + context.measured + ")") + ".";
    if (!context.failing.empty()) out += "\nChecks that fail now:\n" + context.failing;
    if (!context.missing.empty()) out += "\nThe game's code plays these and there is no such file:\n" + context.missing;
    if (!context.lock) out += "\nThere is no audio lock yet: write audio-lock.json (key, tempo, instruments, level) from the Studio Bible's feeling first, and say it in the Bible.";
    out += "\nCues are files under assets/audio/. Record each one's source, licence and the prompt that made it in assets/CREDITS.md. Stellar measures WAV files and checks them: it makes no audio itself.";
    if (context.skill_file.empty()) out += "\n\nTHE SCORE SKILL:\n" + std::string(kScoreSkill);
    return out;
}

} // namespace stellar
