#pragma once

#include <filesystem>
#include <optional>
#include <string>

// Releases and the updates that follow them. A release installs itself under one folder,
//   ~/.local/share/stellar/versions/<version>/{bin,share}   and   current -> versions/<version>
// and only a program running from there updates itself: a build from source or a distribution's
// package is left to whoever built it. An update is a signed archive from the project's releases:
// it is downloaded, checked against the key this binary was built with, unpacked beside the running
// version and made current; the running program goes on with its own files until it starts again.
namespace stellar {

// The version this binary was built as ("0.3.0"), and the commit it was built from ("" if unknown).
const char* app_version();
const char* app_commit();
std::string version_text();  // "0.3.0 (1a2b3c4)"

// This program's file, and a program shipped beside it (the knowledge helper), else `fallback`.
std::filesystem::path current_executable();
std::filesystem::path beside_executable(const std::string& name, const std::filesystem::path& fallback);

// Three dotted numbers, compared number by number: 0.10.0 is newer than 0.9.3.
bool valid_version(const std::string& version);
bool version_newer(const std::string& candidate, const std::string& than);

struct UpdateOptions {
    std::filesystem::path root;   // where releases are installed
    std::string releases_url;     // …/releases of the project
    std::string public_key;       // "ssh-ed25519 AAAA…": the key releases are signed with; empty in a build without one
    std::string running;          // the version of the program asking
    std::string platform;         // "linux-x86_64"
};
UpdateOptions default_update_options();

// Why this program does not update itself, in words for the interface; empty when it does.
std::string update_unavailable(const UpdateOptions& options, const std::filesystem::path& executable);

// What a login service or a restart should start: through `current`, so that the next start is the
// version current then. `executable` itself outside a release install.
std::filesystem::path launch_path(const UpdateOptions& options, const std::filesystem::path& executable);

struct Release {
    std::string version;
    std::string notes;  // what changed, a few lines of plain text
};

// What a releases manifest offers this platform, when it is newer than `than` and is not `skipped`.
std::optional<Release> parse_manifest(const std::string& text, const std::string& platform, const std::string& than,
                                      const std::string& skipped);

// Asks the project's releases (curl) and checks the manifest's signature. Nothing newer is no error.
std::optional<Release> latest_release(const UpdateOptions& options, std::string& error);

// Downloads the release, verifies its signature (ssh-keygen), unpacks it, starts it once to see
// that it runs, and makes it current. The running program is untouched.
bool install_release(const UpdateOptions& options, const Release& release, std::string& error);

// The version `current` points at: newer than the running one while an update waits for a restart.
std::string current_version(const UpdateOptions& options);

// Marks the running version as in use for as long as this program lives: versions are removed
// after an update, but not one that another window or a server still runs.
void hold_running_version(const UpdateOptions& options);

// The release that is installed and waits for this program to start again, if there is one.
std::optional<Release> waiting_release(const UpdateOptions& options);

// A version starting for the first time after its update: its number and notes, once. Versions
// older than the one before it are removed then.
std::optional<Release> update_started(const UpdateOptions& options);

// Back to the version before the last update, which is not offered again.
bool rollback_release(const UpdateOptions& options, std::string& error);

// When the releases were last asked, in seconds since the epoch; note_update_check sets it to now.
long long last_update_check(const UpdateOptions& options);
void note_update_check(const UpdateOptions& options);

// Whether releases are looked for and installed without being asked: yes until turned off in Settings.
bool automatic_updates(const UpdateOptions& options);
void set_automatic_updates(const UpdateOptions& options, bool on);

// `stellar-ide update [--check | --rollback]`. Returns the process exit code.
int update_main(int argc, char** argv);

} // namespace stellar
