#include "update.hpp"

#include "build_info.hpp"
#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <iostream>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

extern char** environ;

namespace stellar {
namespace {

// The name releases are signed under, as ssh-keygen's identity and namespace.
constexpr const char* signer = "stellar-release";

// curl, tar and ssh-keygen from the system's own folders: a PATH set up by someone else is not asked.
std::string tool(const char* name) {
    for (const char* folder : {"/usr/bin", "/bin", "/usr/local/bin", "/opt/homebrew/bin"}) {
        std::error_code error;
        const auto candidate = fs::path(folder) / name;
        if (fs::is_regular_file(candidate, error)) return candidate.string();
    }
    return {};
}

// Runs a program with these arguments, without a shell, and waits for it. `input` is its standard
// input; what it prints goes to `output`. Returns its exit code, -1 when it did not run to an end.
int run(std::vector<std::string> arguments, const fs::path& input = {}, std::string* output = nullptr) {
    // Made before the fork: the child of a program with threads only calls what is safe after one.
    std::vector<char*> argv;
    for (auto& argument : arguments) argv.push_back(argument.data());
    argv.push_back(nullptr);
    // The system's own PATH for what these programs start themselves (tar runs gzip).
    std::vector<std::string> variables{"PATH=/usr/bin:/bin:/usr/local/bin:/opt/homebrew/bin"};
    for (char** variable = environ; variable && *variable; ++variable) {
        const std::string entry = *variable;
        if (entry.rfind("PATH=", 0) != 0 && entry.rfind("TAR_OPTIONS=", 0) != 0) variables.push_back(entry);
    }
    std::vector<char*> environment;
    for (auto& variable : variables) environment.push_back(variable.data());
    environment.push_back(nullptr);
    const long limit = std::min(sysconf(_SC_OPEN_MAX), 65536L);

    int out[2];
    if (pipe(out) != 0) return -1;
    fcntl(out[0], F_SETFD, FD_CLOEXEC);
    fcntl(out[1], F_SETFD, FD_CLOEXEC);
    const pid_t child = fork();
    if (child < 0) {
        close(out[0]);
        close(out[1]);
        return -1;
    }
    if (child == 0) {
        // Stellar blocks SIGINT/SIGTERM for its own shutdown; the mask is inherited.
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, nullptr);
        const int in = open(input.empty() ? "/dev/null" : input.c_str(), O_RDONLY);
        if (in < 0) _exit(126);
        dup2(in, STDIN_FILENO);
        dup2(out[1], STDOUT_FILENO);
        dup2(out[1], STDERR_FILENO);
        // An agent's pipes stay with the agent: a download holding one open would keep its turn from ending.
        for (int descriptor = 3; descriptor < limit; ++descriptor) close(descriptor);
        execve(argv[0], argv.data(), environment.data());
        _exit(127);
    }
    close(out[1]);
    std::array<char, 4096> chunk;
    for (;;) {
        const auto got = read(out[0], chunk.data(), chunk.size());
        if (got > 0 && output) output->append(chunk.data(), static_cast<size_t>(got));
        if (got == 0 || (got < 0 && errno != EINTR)) break;
    }
    close(out[0]);
    int status = 0;
    pid_t waited;
    while ((waited = waitpid(child, &status, 0)) < 0 && errno == EINTR) {}
    return waited == child && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

std::string trimmed(std::string text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.pop_back();
    size_t start = 0;
    while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start]))) ++start;
    return text.substr(start);
}

std::array<long, 3> numbers(const std::string& version) {
    std::array<long, 3> parts{};
    size_t at = 0;
    for (auto& part : parts) {
        part = std::strtol(version.c_str() + at, nullptr, 10);
        at = version.find('.', at);
        if (at == std::string::npos) break;
        ++at;
    }
    return parts;
}

bool key_usable(const std::string& key) {
    return key.rfind("ssh-ed25519 ", 0) == 0 && key.find_first_of("\r\n\"") == std::string::npos;
}

bool managed(const UpdateOptions& options, const fs::path& executable) {
    if (options.root.empty()) return false;
    std::error_code error;
    const auto versions = fs::weakly_canonical(options.root / "versions", error);
    const auto relative = error ? std::string() : fs::weakly_canonical(executable, error).lexically_relative(versions).generic_string();
    return !error && !relative.empty() && relative.rfind("..", 0) != 0 && relative != ".";
}

std::string archive_name(const UpdateOptions& options, const std::string& version) {
    return "stellar-" + version + "-" + options.platform;
}

bool download(const UpdateOptions& options, const std::string& url, const fs::path& to, std::string& error) {
    const auto curl = tool("curl");
    if (curl.empty()) {
        error = "curl is not installed";
        return false;
    }
    // -q: no curlrc. A folder of releases on this machine (file://) is what the tests update from.
    const bool local = options.releases_url.rfind("file://", 0) == 0;
    std::string said;
    if (run({curl, "-q", "--fail", "--silent", "--show-error", "--location", "--proto", local ? "=file" : "=https",
             "--proto-redir", "=https", "--connect-timeout", "15", "--max-time", "900", "--output", to.string(), url},
            {}, &said) == 0) return true;
    error = said.empty() ? "the download failed" : trimmed(said);
    return false;
}

bool verified(const UpdateOptions& options, const fs::path& file, const fs::path& scratch, std::string& error) {
    const auto keygen = tool("ssh-keygen");
    if (keygen.empty()) {
        error = "ssh-keygen is not installed";
        return false;
    }
    const auto allowed = scratch / "allowed_signers";
    write_file(allowed, std::string(signer) + " namespaces=\"" + signer + "\" " + options.public_key + "\n");
    if (run({keygen, "-Y", "verify", "-f", allowed.string(), "-I", signer, "-n", signer, "-s", file.string() + ".sig"}, file) == 0) {
        return true;
    }
    error = file.filename().string() + " is not signed with the release key";
    return false;
}

// A private folder under the install root for what is downloaded and unpacked; removed at the end.
struct Scratch {
    fs::path path;
    explicit Scratch(const fs::path& root) {
        std::error_code error;
        fs::create_directories(root / "staging", error);
        fs::permissions(root / "staging", fs::perms::owner_all, error);
        auto pattern = (root / "staging" / "XXXXXX").string();
        if (mkdtemp(pattern.data())) path = pattern;
    }
    ~Scratch() {
        std::error_code error;
        if (!path.empty()) fs::remove_all(path, error);
    }
};

// One update at a time on this machine, the app's or the command line's.
struct InstallLock {
    int file = -1;
    explicit InstallLock(const fs::path& root) {
        std::error_code error;
        fs::create_directories(root, error);
        file = open((root / "update.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (file >= 0 && flock(file, LOCK_EX | LOCK_NB) != 0) {
            close(file);
            file = -1;
        }
    }
    ~InstallLock() {
        if (file >= 0) close(file);
    }
};

struct UpdateState {
    std::string previous;  // the version before the last update, kept on disk to go back to
    std::string pending;   // an updated version that has not started yet
    std::string notes;     // its notes, for the notice after the restart
    std::string skipped;   // a version this machine went back from
    long long checked_at = 0;
    bool automatic = true;
};

UpdateState load_state(const UpdateOptions& options) {
    UpdateState state;
    try {
        const auto data = nlohmann::json::parse(read_file(options.root / "update.json"));
        state.previous = data.value("previous", "");
        state.pending = data.value("pending", "");
        state.notes = data.value("notes", "");
        state.skipped = data.value("skipped", "");
        state.checked_at = data.value("checked_at", 0LL);
        state.automatic = data.value("automatic", true);
    } catch (const std::exception&) {}
    return state;
}

// update.json is shared by the app, a second window and the command line: each change reads it
// again under this lock, so none writes back what another has replaced. False when it was not kept.
template <typename Change> bool change_state(const UpdateOptions& options, Change change) {
    std::error_code error;
    fs::create_directories(options.root, error);
    const int lock = open((options.root / "update.json.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock >= 0) flock(lock, LOCK_EX);
    auto state = load_state(options);
    change(state);
    bool kept = true;
    try {
        const nlohmann::json data{{"previous", state.previous}, {"pending", state.pending}, {"notes", state.notes},
                                  {"skipped", state.skipped}, {"checked_at", state.checked_at}, {"automatic", state.automatic}};
        write_file(options.root / "update.json", data.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) + "\n");
    } catch (const std::exception&) {
        kept = false;
    }
    if (lock >= 0) close(lock);
    return kept;
}

// Whether no program holds this version open (hold_running_version); it is locked while asked.
bool unused(const fs::path& version) {
    const int file = open((version / "VERSION").c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0) return true;
    const bool free = flock(file, LOCK_EX | LOCK_NB) == 0;
    close(file);
    return free;
}

bool make_current(const UpdateOptions& options, const std::string& version, std::string& error) {
    std::error_code failed;
    const auto fresh = options.root / "current.new";
    fs::remove(fresh, failed);
    fs::create_directory_symlink(fs::path("versions") / version, fresh, failed);
    if (!failed) fs::rename(fresh, options.root / "current", failed);
    if (failed) error = "cannot make " + version + " the current version: " + failed.message();
    return !failed;
}

// The newest of the running version and the installed one: nothing at or below it is an update.
std::string newest_here(const UpdateOptions& options) {
    const auto current = current_version(options);
    return version_newer(current, options.running) ? current : options.running;
}

} // namespace

const char* app_version() { return STELLAR_IDE_VERSION; }
const char* app_commit() { return STELLAR_IDE_COMMIT; }

std::string version_text() {
    const std::string commit = app_commit();
    return app_version() + (commit.empty() ? std::string() : " (" + commit + ")");
}

fs::path current_executable() {
#ifdef __APPLE__
    char buffer[4096];
    std::uint32_t size = sizeof(buffer);
    if (_NSGetExecutablePath(buffer, &size) == 0) return fs::weakly_canonical(buffer);
#else
    std::error_code error;
    if (auto path = fs::read_symlink("/proc/self/exe", error).string(); !error) {
        if (const std::string gone = " (deleted)"; path.ends_with(gone)) path.resize(path.size() - gone.size());
        return path;
    }
#endif
    return "stellar-ide";
}

fs::path beside_executable(const std::string& name, const fs::path& fallback) {
    std::error_code error;
    const auto beside = current_executable().parent_path() / name;
    return fs::is_regular_file(beside, error) ? beside : fallback;
}

bool valid_version(const std::string& version) {
    int dots = 0;
    for (size_t i = 0; i < version.size(); ++i) {
        const bool edge = i == 0 || i + 1 == version.size() || version[i - 1] == '.';
        if (version[i] == '.') {
            if (edge || ++dots > 2) return false;
        } else if (!std::isdigit(static_cast<unsigned char>(version[i]))) {
            return false;
        }
    }
    return dots == 2 && version.size() <= 32;
}

bool version_newer(const std::string& candidate, const std::string& than) {
    if (!valid_version(candidate)) return false;
    return !valid_version(than) || numbers(candidate) > numbers(than);
}

UpdateOptions default_update_options() {
    UpdateOptions options;
    const char* data = std::getenv("XDG_DATA_HOME");
    const char* home = std::getenv("HOME");
    if (data && *data) options.root = fs::path(data) / "stellar";
    else if (home && *home) options.root = fs::path(home) / ".local" / "share" / "stellar";
    options.releases_url = STELLAR_IDE_RELEASES_URL;
    // (a folder of releases on this machine; they are checked against the same key)
    if (const char* elsewhere = std::getenv("STELLAR_IDE_RELEASES_URL"); elsewhere && *elsewhere) options.releases_url = elsewhere;
    options.public_key = trimmed(STELLAR_IDE_RELEASE_KEY);
    options.running = app_version();
#if defined(__linux__) && defined(__x86_64__)
    options.platform = "linux-x86_64";
#elif defined(__linux__) && defined(__aarch64__)
    options.platform = "linux-aarch64";
#elif defined(__APPLE__) && defined(__aarch64__)
    options.platform = "macos-arm64";
#elif defined(__APPLE__)
    options.platform = "macos-x86_64";
#endif
    return options;
}

std::string update_unavailable(const UpdateOptions& options, const fs::path& executable) {
    if (!managed(options, executable)) return "This Stellar was not installed from a release, so it does not update itself.";
    if (!key_usable(options.public_key) || options.releases_url.empty()) return "Updates are not set up in this build.";
    return {};
}

fs::path launch_path(const UpdateOptions& options, const fs::path& executable) {
    return managed(options, executable) ? options.root / "current" / "bin" / executable.filename() : executable;
}

std::optional<Release> parse_manifest(const std::string& text, const std::string& platform, const std::string& than,
                                      const std::string& skipped) {
    try {
        const auto data = nlohmann::json::parse(text);
        Release release;
        release.version = data.value("version", "");
        release.notes = trimmed(data.value("notes", ""));
        if (size_t cut = 4000; release.notes.size() > cut) {
            while (cut > 0 && (static_cast<unsigned char>(release.notes[cut]) & 0xC0) == 0x80) --cut;
            release.notes.resize(cut);
        }
        bool built = false;
        if (data.contains("platforms") && data["platforms"].is_array()) {
            for (const auto& item : data["platforms"]) built = built || (item.is_string() && item.get<std::string>() == platform);
        }
        if (!built || release.version == skipped || !version_newer(release.version, than)) return std::nullopt;
        return release;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::optional<Release> latest_release(const UpdateOptions& options, std::string& error) {
    Scratch scratch(options.root);
    if (scratch.path.empty()) {
        error = "cannot write in " + options.root.string();
        return std::nullopt;
    }
    const auto manifest = scratch.path / "manifest.json";
    const auto url = options.releases_url + "/latest/download/manifest.json";
    if (!download(options, url, manifest, error) || !download(options, url + ".sig", fs::path(manifest.string() + ".sig"), error) ||
        !verified(options, manifest, scratch.path, error)) {
        return std::nullopt;
    }
    note_update_check(options);
    return parse_manifest(read_file(manifest), options.platform, newest_here(options), load_state(options).skipped);
}

bool install_release(const UpdateOptions& options, const Release& release, std::string& error) {
    InstallLock lock(options.root);
    if (lock.file < 0) {
        error = "another update is being installed";
        return false;
    }
    // Asked under the lock: another window may have installed it, or a newer one, meanwhile.
    if (!version_newer(release.version, newest_here(options))) {
        error = release.version + " is not newer than what is installed";
        return false;
    }
    // What an update that never finished left behind (the window was closed on it).
    std::error_code stale;
    for (const auto& entry : fs::directory_iterator(options.root / "staging", stale)) {
        if (fs::file_time_type::clock::now() - entry.last_write_time(stale) > std::chrono::hours(1)) fs::remove_all(entry.path(), stale);
    }
    Scratch scratch(options.root);
    if (scratch.path.empty()) {
        error = "cannot write in " + options.root.string();
        return false;
    }
    const auto name = archive_name(options, release.version);
    const auto archive = scratch.path / (name + ".tar.gz");
    const auto url = options.releases_url + "/download/v" + release.version + "/" + name + ".tar.gz";
    if (!download(options, url, archive, error) || !download(options, url + ".sig", fs::path(archive.string() + ".sig"), error) ||
        !verified(options, archive, scratch.path, error)) {
        return false;
    }
    const auto tar = tool("tar");
    std::string said;
    if (tar.empty() || run({tar, "-xzf", archive.string(), "-C", scratch.path.string()}, {}, &said) != 0) {
        error = tar.empty() ? "tar is not installed" : "the release could not be unpacked: " + trimmed(said);
        return false;
    }
    // The archive says which version it is: a signed older one under a newer name is refused.
    const auto unpacked = scratch.path / name;
    std::string inside;
    try { inside = trimmed(read_file(unpacked / "VERSION")); } catch (const std::exception&) {}
    if (inside != release.version) {
        error = "the release is not the version it was announced as";
        return false;
    }
    said.clear();
    if (run({(unpacked / "bin" / "stellar-ide").string(), "--version"}, {}, &said) != 0 || said.find(release.version) == std::string::npos) {
        error = "the new version does not start on this computer" + (trimmed(said).empty() ? std::string() : ": " + trimmed(said));
        return false;
    }
    std::error_code failed;
    const auto home = options.root / "versions" / release.version;
    fs::create_directories(home.parent_path(), failed);
    fs::remove_all(home, failed);
    fs::rename(unpacked, home, failed);
    if (failed) {
        error = "cannot install in " + home.string() + ": " + failed.message();
        return false;
    }
    const auto before = current_version(options);
    if (!make_current(options, release.version, error)) return false;
    change_state(options, [&](UpdateState& state) {
        state.previous = before.empty() ? options.running : before;
        state.pending = release.version;
        state.notes = release.notes;
    });
    return true;
}

std::string current_version(const UpdateOptions& options) {
    std::error_code error;
    const auto version = fs::read_symlink(options.root / "current", error).filename().string();
    return !error && valid_version(version) ? version : std::string();
}

std::optional<Release> waiting_release(const UpdateOptions& options) {
    const auto current = current_version(options);
    if (!version_newer(current, options.running)) return std::nullopt;
    const auto state = load_state(options);
    return Release{current, state.pending == current ? state.notes : std::string()};
}

void hold_running_version(const UpdateOptions& options) {
    if (options.root.empty()) return;
    // Left open on purpose: the lock ends with the program.
    const int file = open((options.root / "versions" / options.running / "VERSION").c_str(), O_RDONLY | O_CLOEXEC);
    if (file >= 0) flock(file, LOCK_SH);
}

std::optional<Release> update_started(const UpdateOptions& options) {
    std::optional<Release> release;
    std::string previous;
    change_state(options, [&](UpdateState& state) {
        if (state.pending.empty() || state.pending != options.running) return;
        release = Release{state.pending, state.notes};
        previous = state.previous;
        state.pending.clear();
        state.notes.clear();
    });
    // Older versions go, unless an update is under way or a program still runs one of them.
    InstallLock lock(options.root);
    if (!release || lock.file < 0) return release;
    const auto current = current_version(options);
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(options.root / "versions", error)) {
        const auto version = entry.path().filename().string();
        if (!valid_version(version) || version == options.running || version == previous || version == current) continue;
        if (unused(entry.path())) fs::remove_all(entry.path(), error);
    }
    return release;
}

bool rollback_release(const UpdateOptions& options, std::string& error) {
    InstallLock lock(options.root);
    const auto previous = load_state(options).previous;
    std::error_code failed;
    if (lock.file < 0) error = "an update is being installed";
    else if (previous.empty() || !fs::is_directory(options.root / "versions" / previous, failed)) error = "there is no earlier version to go back to";
    if (!error.empty()) return false;
    const auto left = current_version(options);
    if (!make_current(options, previous, error)) return false;
    change_state(options, [&](UpdateState& state) {
        state.skipped = left;
        state.previous.clear();
        state.pending.clear();
        state.notes.clear();
    });
    return true;
}

long long last_update_check(const UpdateOptions& options) { return load_state(options).checked_at; }

void note_update_check(const UpdateOptions& options) {
    change_state(options, [](UpdateState& state) { state.checked_at = static_cast<long long>(std::time(nullptr)); });
}

bool automatic_updates(const UpdateOptions& options) { return load_state(options).automatic; }

void set_automatic_updates(const UpdateOptions& options, bool on) {
    change_state(options, [on](UpdateState& state) { state.automatic = on; });
}

namespace {

int update_command(int argc, char** argv) {
    bool check = false, back = false;
    for (int i = 0; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--check") check = true;
        else if (argument == "--rollback") back = true;
        else {
            std::cout << "Usage: stellar-ide update [--check | --rollback]\n\n"
                         "Installs the newest release of Stellar. --check only says whether there is one;\n"
                         "--rollback goes back to the version before the last update.\n";
            return argument == "--help" ? 0 : 2;
        }
    }
    const auto options = default_update_options();
    if (const auto reason = update_unavailable(options, current_executable()); !reason.empty()) {
        std::cerr << reason << "\n";
        return 1;
    }
    std::string error;
    if (back) {
        if (!rollback_release(options, error)) {
            std::cerr << "Stellar did not go back: " << error << "\n";
            return 1;
        }
        std::cout << "Stellar " << current_version(options) << " is current again. Restart Stellar to use it.\n";
        return 0;
    }
    const auto release = latest_release(options, error);
    if (!error.empty()) {
        std::cerr << "Stellar could not look for updates: " << error << "\n";
        return 1;
    }
    if (!release) {
        const auto installed = current_version(options);
        if (version_newer(installed, options.running)) std::cout << "Stellar " << installed << " is installed. Restart Stellar to use it.\n";
        else std::cout << "Stellar " << options.running << " is up to date.\n";
        return 0;
    }
    if (check) {
        std::cout << "Stellar " << release->version << " is available (this is " << options.running << ").\n";
        return 0;
    }
    std::cout << "Installing Stellar " << release->version << "…" << std::endl;
    if (!install_release(options, *release, error)) {
        std::cerr << "Stellar was not updated: " << error << "\n";
        return 1;
    }
    std::cout << "Stellar " << release->version << " is installed. Restart Stellar to use it.\n";
    return 0;
}

} // namespace

int update_main(int argc, char** argv) {
    try {
        return update_command(argc, argv);
    } catch (const std::exception& failure) {
        std::cerr << "Stellar was not updated: " << failure.what() << "\n";
        return 1;
    }
}

} // namespace stellar
