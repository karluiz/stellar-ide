#include "voice.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#ifndef _WIN32
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace stellar {

namespace {

namespace fs = std::filesystem;

std::string trimmed(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool on_path(const char* program) {
    const char* path = std::getenv("PATH");
    std::string folders = path ? path : "";
    for (size_t start = 0; start <= folders.size();) {
        const auto end = std::min(folders.find(':', start), folders.size());
        std::error_code error;
        if (end > start && fs::exists(fs::path(folders.substr(start, end - start)) / program, error)) return true;
        start = end + 1;
    }
    return false;
}

// Where Voxtype keeps its state, its pid and the outcome of the last dictation.
fs::path runtime_folder() {
    if (const char* runtime = std::getenv("XDG_RUNTIME_DIR"); runtime && *runtime) return fs::path(runtime) / "voxtype";
#ifndef _WIN32
    return fs::path("/run/user") / std::to_string(getuid()) / "voxtype";
#else
    return {};
#endif
}

// Runs voxtype with these arguments and does not wait for it (it only signals the daemon).
void run_voxtype(std::vector<std::string> arguments) {
#ifndef _WIN32
    const pid_t child = fork();
    if (child != 0) {
        if (child > 0) waitpid(child, nullptr, 0);   // (the middle process leaves at once)
        return;
    }
    if (fork() != 0) _exit(0);
    const int null = open("/dev/null", O_RDWR);
    if (null >= 0) { dup2(null, 0); dup2(null, 1); dup2(null, 2); }
    std::vector<char*> argv;
    static char program[] = "voxtype";
    argv.push_back(program);
    for (auto& argument : arguments) argv.push_back(argument.data());
    argv.push_back(nullptr);
    execvp(program, argv.data());
    _exit(127);
#else
    (void)arguments;
#endif
}

std::string output_of(const char* command) {
    std::string out;
#ifndef _WIN32
    if (FILE* pipe = popen(command, "r")) {
        std::array<char, 4096> chunk{};
        while (const auto count = fread(chunk.data(), 1, chunk.size(), pipe)) out.append(chunk.data(), count);
        pclose(pipe);
    }
#else
    (void)command;
#endif
    return out;
}

std::int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// Lower case, accents off, everything but letters, digits, "/" and "@" turned to spaces.
std::string plain(const std::string& text) {
    static const std::pair<const char*, const char*> accents[] = {
        {"á", "a"}, {"é", "e"}, {"í", "i"}, {"ó", "o"}, {"ú", "u"}, {"ü", "u"}, {"ñ", "n"},
        {"Á", "a"}, {"É", "e"}, {"Í", "i"}, {"Ó", "o"}, {"Ú", "u"}, {"Ü", "u"}, {"Ñ", "n"}, {"¿", " "}, {"¡", " "}};
    std::string out = text;
    for (const auto& [from, to] : accents) {
        for (size_t at = 0; (at = out.find(from, at)) != std::string::npos; at += std::char_traits<char>::length(to)) out.replace(at, std::char_traits<char>::length(from), to);
    }
    for (auto& c : out) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x80) c = std::isalnum(u) ? static_cast<char>(std::tolower(u)) : ' ';
    }
    return out;
}

std::vector<std::string> words_of(const std::string& text) {
    std::vector<std::string> words;
    std::istringstream in(text);
    for (std::string word; in >> word;) words.push_back(word);
    return words;
}

// The small words of an order, in both languages, that say nothing about which command is meant.
const std::unordered_set<std::string>& small_words() {
    static const std::unordered_set<std::string> words = {
        "a", "al", "el", "la", "los", "las", "un", "una", "de", "del", "en", "y", "por", "favor", "me", "mi", "que", "con", "para", "lo",
        "the", "an", "to", "of", "on", "in", "and", "please", "my", "me", "it", "for", "with", "this", "that",
        "abre", "abrir", "abreme", "ve", "ir", "vamos", "muestra", "mostrar", "muestrame", "ensena", "pon", "haz", "quiero", "stellar",
        "open", "go", "show", "do", "make", "take", "switch", "cambia", "cambiar", "pasa"};
    return words;
}

// Spanish words of an order as the commands spell them.
const std::unordered_map<std::string, std::string>& english() {
    static const std::unordered_map<std::string, std::string> words = {
        {"ajustes", "settings"}, {"configuracion", "settings"}, {"preferencias", "settings"}, {"archivos", "files"}, {"archivo", "file"},
        {"revision", "review"}, {"revisa", "review"}, {"revisar", "review"}, {"niveles", "levels"}, {"nivel", "level"}, {"sonido", "sound"},
        {"musica", "sound"}, {"historia", "story"}, {"capitan", "captain"}, {"nuevo", "new"}, {"nueva", "new"}, {"espacio", "workspace"},
        {"espacios", "workspace"}, {"juego", "game"}, {"reinicia", "restart"}, {"reiniciar", "restart"}, {"inicia", "start"}, {"iniciar", "start"},
        {"empieza", "start"}, {"deten", "stop"}, {"detener", "stop"}, {"para", "stop"}, {"tema", "theme"}, {"oscuro", "dark"}, {"claro", "light"},
        {"pestana", "tab"}, {"siguiente", "next"}, {"anterior", "previous"}, {"cierra", "close"}, {"cerrar", "close"}, {"misiones", "missions"},
        {"mision", "mission"}, {"compara", "compare"}, {"comparar", "compare"}, {"conocimiento", "knowledge"}, {"agentes", "agents"},
        {"agente", "agent"}, {"tripulacion", "crew"}, {"envia", "send"}, {"enviar", "send"}, {"paleta", "palette"}, {"busca", "search"},
        {"buscar", "search"}, {"guardar", "save"}, {"guarda", "save"}, {"conversacion", "chat"}, {"archiva", "archive"}, {"archivar", "archive"},
        {"renombra", "rename"}, {"modo", "mode"}, {"construir", "build"}, {"pregunta", "ask"}, {"preguntar", "ask"}, {"servidor", "server"},
        {"servidores", "servers"}, {"remoto", "remote"}, {"lienzo", "canvas"}, {"diseno", "design"}, {"escenario", "stage"}, {"voz", "voice"},
        {"crea", "create"}, {"crear", "create"}, {"nota", "note"}, {"cambios", "changes"}, {"codigo", "code"}, {"barra", "sidebar"},
        {"lateral", "sidebar"}, {"actividad", "activity"}, {"memoria", "memory"}, {"skills", "skills"}, {"habilidades", "skills"},
        {"arboles", "worktrees"}, {"ramas", "worktrees"}, {"compacta", "compact"}, {"recuerda", "recall"}, {"prompts", "prompts"}};
    return words;
}

std::vector<std::string> order_words(const std::string& heard) {
    std::vector<std::string> words;
    for (auto& word : words_of(plain(heard))) {
        if (const auto found = english().find(word); found != english().end()) word = found->second;
        else if (small_words().count(word)) continue;
        words.push_back(word);
    }
    return words;
}

// "settings" fits "settings" and "setting"; a short word must be the same word.
bool fits(const std::string& said, const std::string& written) {
    if (said == written) return true;
    const auto shorter = std::min(said.size(), written.size());
    return shorter >= 4 && said.compare(0, shorter, written, 0, shorter) == 0 && std::max(said.size(), written.size()) - shorter <= 2;
}

} // namespace

VoiceStatus voice_status() {
    VoiceStatus status;
    status.installed = on_path("voxtype");
    if (!status.installed) return status;
    const auto folder = runtime_folder();
    status.state = trimmed(read_file(folder / "state"));
    status.version = trimmed(read_file(folder / "version"));
#ifndef _WIN32
    const auto pid = std::atol(trimmed(read_file(folder / "pid")).c_str());
    status.running = pid > 0 && (kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM);
#endif
    if (!status.running) status.state.clear();
    return status;
}

VoiceStatus voice_details() {
    auto status = voice_status();
    if (!status.installed) return status;
    if (status.version.empty()) {
        const auto said = trimmed(output_of("voxtype --version 2>/dev/null"));
        status.version = said.rfind("voxtype ", 0) == 0 ? said.substr(8) : said;
    }
    if (!status.running) return status;
    try {
        const auto data = nlohmann::json::parse(output_of("voxtype status --format json --extended 2>/dev/null"));
        status.model = data.value("model", std::string());
        status.device = data.value("device", std::string());
        status.backend = data.value("backend", std::string());
    } catch (const std::exception&) {
    }
    return status;
}

std::string voice_composer_text(const std::string& heard) {
    auto words = words_of(trimmed(heard));
    std::string out;
    for (size_t i = 0; i < words.size(); ++i) {
        const auto key = plain(words[i]);
        const auto word = trimmed(key);
        const bool slash = word == "barra" || word == "slash", at = word == "arroba";
        if ((slash || at) && i + 1 < words.size()) {
            // The command or the file's name follows as one word, without the full stop of a sentence's end.
            auto next = words[++i];
            std::string tail;
            while (!next.empty() && (next.back() == '.' || next.back() == ',')) { tail.insert(tail.begin(), next.back()); next.pop_back(); }
            if (slash) std::transform(next.begin(), next.end(), next.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            out += (out.empty() ? "" : " ") + std::string(slash ? "/" : "@") + next + (tail == "." && i + 1 == words.size() ? "" : tail);
            continue;
        }
        out += (out.empty() ? "" : " ") + words[i];
    }
    return out;
}

VoiceMatch voice_match(const std::string& heard, const std::vector<VoiceCommand>& commands) {
    VoiceMatch match;
    const auto said = order_words(heard);
    for (const auto& word : said) match.query += (match.query.empty() ? "" : " ") + word;
    if (said.empty()) return match;
    double best = 0.0, next = 0.0;
    int index = -1;
    for (size_t i = 0; i < commands.size(); ++i) {
        const auto name = words_of(plain(commands[i].name)), detail = words_of(plain(commands[i].detail));
        if (name.empty()) continue;
        int in_name = 0, in_detail = 0;
        for (const auto& word : said) {
            if (std::any_of(name.begin(), name.end(), [&](const auto& one) { return fits(word, one); })) ++in_name;
            else if (std::any_of(detail.begin(), detail.end(), [&](const auto& one) { return fits(word, one); })) ++in_detail;
        }
        // Mostly how much of what was said names the command, then how much of the name was said.
        const double score = 0.6 * in_name / static_cast<double>(said.size()) + 0.4 * std::min<double>(in_name, name.size()) / static_cast<double>(name.size())
            + 0.15 * in_detail / static_cast<double>(said.size());
        if (score > best) next = best, best = score, index = static_cast<int>(i);
        else if (score > next) next = score;
    }
    match.score = best;
    if (index >= 0 && best >= 0.75 && best - next >= 0.12) match.index = index;
    return match;
}

VoiceTo voice_addressed(const std::string& heard, std::string& rest) {
    rest = trimmed(heard);
    const auto end = rest.find_first_of(" \t\n");
    if (end == std::string::npos) return VoiceTo::Text;
    const auto name = trimmed(plain(rest.substr(0, end)));
    const auto to = name == "stellar" || name == "estelar" || name == "stelar" ? VoiceTo::Stellar : name == "capitan" || name == "captain" ? VoiceTo::Captain : VoiceTo::Text;
    if (to != VoiceTo::Text) rest = trimmed(rest.substr(end));
    return to;
}

bool voice_action_asks(const std::string& action) {
    for (const char* word : {"close", "archive", "delete", "remove", "forget", "send", "submit", "stop", "gather", "discard", "revert", "reset", "quit", "pair", "plain", "retry", "share", "import", "export"}) {
        if (action.find(word) != std::string::npos) return true;
    }
    return false;
}

Voice::Voice(std::filesystem::path scratch) : scratch_(std::move(scratch)) {
#ifndef _WIN32
    if (scratch_.empty()) scratch_ = runtime_folder().parent_path() / ("stellar-ide-voice-" + std::to_string(getpid()) + ".txt");
#endif
}

bool Voice::start(std::string& error) {
    const auto status = voice_status();
    if (!status.installed) {
        error = "Voxtype was not found. Install it (voxtype.io), then try again.";
        return false;
    }
    if (!status.running) {
        error = "Voxtype is not running. Start it with `systemctl --user start voxtype`, then try again.";
        return false;
    }
    if (phase_ == Phase::Listening) return true;
    std::error_code ignored;
    fs::create_directories(scratch_.parent_path(), ignored);
    fs::remove(scratch_, ignored);
    started_ms_ = now_ms();
    began_ = std::chrono::steady_clock::now();
    run_voxtype({"record", "start", "--file=" + scratch_.string()});
    phase_ = Phase::Listening;
    return true;
}

void Voice::stop() {
    if (phase_ != Phase::Listening) return;
    run_voxtype({"record", "stop"});
    phase_ = Phase::Writing;
    stopped_ = std::chrono::steady_clock::now();
}

void Voice::cancel() {
    if (phase_ == Phase::Idle) return;
    run_voxtype({"record", "cancel"});
    phase_ = Phase::Idle;
}

double Voice::seconds() const {
    return phase_ == Phase::Listening ? std::chrono::duration<double>(std::chrono::steady_clock::now() - began_).count() : 0.0;
}

Voice::Heard Voice::poll(std::string& text) {
    if (phase_ == Phase::Idle) return Heard::Nothing;
    const auto folder = runtime_folder();
    if (phase_ == Phase::Listening) {
        // Voxtype stops by itself at its longest recording, or when its own key ends it: what was said still comes.
        if (seconds() < 1.5 || trimmed(read_file(folder / "state")) == "recording") return Heard::Nothing;
        phase_ = Phase::Writing;
        stopped_ = std::chrono::steady_clock::now();
    }
    try {
        const auto outcome = nlohmann::json::parse(read_file(folder / "outcome.json"));
        if (outcome.value("at_ms", std::int64_t{0}) >= started_ms_ && outcome.value("session_started_at_ms", started_ms_) >= started_ms_ - 2000) {
            phase_ = Phase::Idle;
            text = outcome.value("outcome", std::string()) == "ok" ? trimmed(read_file(scratch_)) : std::string();
            std::error_code ignored;
            fs::remove(scratch_, ignored);
            return text.empty() ? Heard::Silence : Heard::Text;
        }
    } catch (const std::exception&) {
    }
    if (std::chrono::steady_clock::now() - stopped_ > std::chrono::seconds(45)) {
        phase_ = Phase::Idle;
        return Heard::Failed;
    }
    return Heard::Nothing;
}

}
