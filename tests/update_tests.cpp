// Releases and updates: version order, the manifest, and a whole update from a folder of signed
// releases on this machine: installed, refused when tampered with, and gone back from.
#include "update.hpp"
#include "workspace.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void shell(const std::string& command) {
    if (std::system(command.c_str()) != 0) throw std::runtime_error("a test command failed: " + command);
}

void version_tests() {
    expect(stellar::valid_version("0.3.0") && stellar::valid_version("12.0.107"), "a version was refused");
    expect(!stellar::valid_version("v0.3.0") && !stellar::valid_version("0.3") && !stellar::valid_version("0.3.0-beta") &&
           !stellar::valid_version("0..3") && !stellar::valid_version("../0.3.0") && !stellar::valid_version(""),
           "something that is not a version was accepted");
    expect(stellar::version_newer("0.10.0", "0.9.3") && stellar::version_newer("1.0.0", "0.99.99"), "versions were compared as text");
    expect(!stellar::version_newer("0.3.0", "0.3.0") && !stellar::version_newer("0.2.9", "0.3.0"), "an older version was taken for an update");
    expect(stellar::version_newer("0.1.0", ""), "any release is newer than no version");
}

void manifest_tests() {
    const std::string text = R"({"version": "0.4.0", "notes": "  Faster start.\n", "platforms": ["linux-x86_64"]})";
    const auto release = stellar::parse_manifest(text, "linux-x86_64", "0.3.0", "");
    expect(release && release->version == "0.4.0" && release->notes == "Faster start.", "the manifest was not read");
    expect(!stellar::parse_manifest(text, "macos-arm64", "0.3.0", ""), "a release was offered to a platform it is not built for");
    expect(!stellar::parse_manifest(text, "linux-x86_64", "0.4.0", ""), "the installed version was offered as an update");
    expect(!stellar::parse_manifest(text, "linux-x86_64", "0.3.0", "0.4.0"), "a version gone back from was offered again");
    expect(!stellar::parse_manifest(R"({"version": "0.4.0; rm -rf ~", "platforms": ["linux-x86_64"]})", "linux-x86_64", "0.3.0", ""),
           "a version that is not a number was accepted");
    expect(!stellar::parse_manifest("not json", "linux-x86_64", "0.3.0", ""), "a broken manifest was accepted");
}

// A release as the release workflow publishes it, with a program that only says its version.
void publish(const fs::path& releases, const fs::path& key, const std::string& version, const std::string& platform, bool latest) {
    const auto name = "stellar-" + version + "-" + platform;
    const auto folder = releases / "download" / ("v" + version);
    const auto tree = folder / name;
    fs::create_directories(tree / "bin");
    stellar::write_file(tree / "VERSION", version + "\n");
    stellar::write_file(tree / "bin" / "stellar-ide", "#!/bin/sh\necho \"Stellar " + version + "\"\n");
    fs::permissions(tree / "bin" / "stellar-ide", fs::perms::owner_all);
    const auto archive = (folder / (name + ".tar.gz")).string();
    shell("tar -czf '" + archive + "' -C '" + folder.string() + "' '" + name + "'");
    shell("ssh-keygen -q -Y sign -f '" + key.string() + "' -n stellar-release '" + archive + "' 2>/dev/null");
    fs::remove_all(tree);
    if (!latest) return;
    const auto manifest = releases / "latest" / "download" / "manifest.json";
    fs::remove(fs::path(manifest.string() + ".sig"));
    stellar::write_file(manifest, R"({"version": ")" + version + R"(", "notes": "Notes of )" + version + R"(", "platforms": [")" + platform + R"("]})");
    shell("ssh-keygen -q -Y sign -f '" + key.string() + "' -n stellar-release '" + manifest.string() + "' 2>/dev/null");
}

void release_tests(const fs::path& given) {
    const auto root = fs::canonical(given);   // macOS keeps its temporary folder behind a link
    if (std::system("command -v ssh-keygen curl tar >/dev/null 2>&1") != 0) {
        std::cout << "update tests: ssh-keygen, curl or tar is missing; the update itself was not tested\n";
        return;
    }
    const auto releases = root / "releases";
    const auto key = root / "release-key", other = root / "other-key";
    fs::create_directories(releases);
    shell("ssh-keygen -q -t ed25519 -N '' -C '' -f '" + key.string() + "'");
    shell("ssh-keygen -q -t ed25519 -N '' -C '' -f '" + other.string() + "'");

    stellar::UpdateOptions options;
    options.root = root / "install";
    options.releases_url = "file://" + releases.string();
    options.public_key = stellar::read_file(fs::path(key.string() + ".pub"));
    while (!options.public_key.empty() && std::isspace(static_cast<unsigned char>(options.public_key.back()))) options.public_key.pop_back();
    options.running = "0.1.0";
    options.platform = "linux-x86_64";

    const auto program = options.root / "versions" / "0.1.0" / "bin" / "stellar-ide";
    fs::create_directories(program.parent_path());
    expect(stellar::update_unavailable(options, program).empty(), "a release install was told it cannot update");
    expect(!stellar::update_unavailable(options, root / "build" / "stellar-ide").empty(), "a build from source was allowed to update itself");
    auto keyless = options;
    keyless.public_key.clear();
    expect(!stellar::update_unavailable(keyless, program).empty(), "a build without the release key was allowed to update");
    expect(stellar::launch_path(options, program) == options.root / "current" / "bin" / "stellar-ide", "a release is not started through current");
    expect(stellar::launch_path(options, "/usr/bin/stellar-ide") == "/usr/bin/stellar-ide", "a packaged program was sent elsewhere");

    publish(releases, key, "0.2.0", options.platform, true);
    std::string error;
    auto release = stellar::latest_release(options, error);
    expect(release && error.empty() && release->version == "0.2.0" && release->notes == "Notes of 0.2.0", "the newest release was not found");
    expect(stellar::last_update_check(options) > 0, "the check was not remembered");
    expect(stellar::install_release(options, *release, error), "a signed release was not installed");
    expect(stellar::current_version(options) == "0.2.0" && fs::is_regular_file(options.root / "current" / "bin" / "stellar-ide"),
           "the installed release is not the current one");
    expect(!fs::exists(options.root / "staging") || fs::is_empty(options.root / "staging"), "the download was left behind");
    expect(!stellar::latest_release(options, error) && error.empty(), "a release already installed was offered while it waits for a restart");
    expect(!stellar::update_started(options), "the old version was greeted as updated");
    const auto waiting = stellar::waiting_release(options);
    expect(waiting && waiting->version == "0.2.0" && waiting->notes == "Notes of 0.2.0", "the installed release does not wait for a restart");
    expect(stellar::automatic_updates(options), "updates are not automatic from the start");
    stellar::set_automatic_updates(options, false);
    expect(!stellar::automatic_updates(options) && stellar::waiting_release(options), "turning updates off was not kept, or lost the waiting release");
    stellar::set_automatic_updates(options, true);

    // Two older versions are left over; a window still runs one of them.
    for (const char* old : {"0.0.4", "0.0.5"}) stellar::write_file(options.root / "versions" / old / "VERSION", std::string(old) + "\n");
    auto window = options;
    window.running = "0.0.5";
    stellar::hold_running_version(window);

    options.running = "0.2.0";
    expect(!stellar::waiting_release(options), "the running version waits for itself");
    const auto started = stellar::update_started(options);
    expect(started && started->version == "0.2.0" && started->notes == "Notes of 0.2.0", "the first start after an update was not noticed");
    expect(!stellar::update_started(options), "the update was announced twice");
    expect(!fs::exists(options.root / "versions" / "0.0.4") && fs::exists(options.root / "versions" / "0.0.5") &&
           fs::exists(options.root / "versions" / "0.1.0"), "the wrong versions were removed after the update");

    // A signed archive that is altered, or one signed with another key, changes nothing.
    publish(releases, key, "0.3.0", options.platform, true);
    const auto archive = releases / "download" / "v0.3.0" / "stellar-0.3.0-linux-x86_64.tar.gz";
    const auto good = stellar::read_file(archive);
    stellar::write_file(archive, good + "x");
    release = stellar::latest_release(options, error);
    expect(release && release->version == "0.3.0", "the next release was not found");
    expect(!stellar::install_release(options, *release, error) && !error.empty() && stellar::current_version(options) == "0.2.0",
           "an altered archive was installed");
    stellar::write_file(archive, good);
    auto stranger = options;
    stranger.public_key = stellar::read_file(fs::path(other.string() + ".pub"));
    error.clear();
    expect(!stellar::latest_release(stranger, error) && !error.empty(), "a manifest signed with another key was trusted");
    error.clear();
    expect(!stellar::install_release(stranger, *release, error) && !error.empty(), "an archive signed with another key was installed");

    // An older signed archive under a newer name is still the older version.
    const auto fake = releases / "download" / "v0.9.0";
    fs::create_directories(fake);
    fs::copy_file(archive, fake / "stellar-0.9.0-linux-x86_64.tar.gz");
    fs::copy_file(fs::path(archive.string() + ".sig"), fake / "stellar-0.9.0-linux-x86_64.tar.gz.sig");
    error.clear();
    expect(!stellar::install_release(options, {"0.9.0", ""}, error) && stellar::current_version(options) == "0.2.0",
           "an archive was installed under a version it is not");

    error.clear();
    expect(stellar::install_release(options, *release, error) && stellar::current_version(options) == "0.3.0", "the next release was not installed");
    expect(stellar::rollback_release(options, error) && stellar::current_version(options) == "0.2.0", "the version before was not brought back");
    expect(!stellar::latest_release(options, error) && error.empty(), "the version gone back from was offered again");
    error.clear();
    expect(!stellar::rollback_release(options, error) && !error.empty(), "there was a second version to go back to");
}

} // namespace

int main() {
    const auto root = fs::temp_directory_path() / ("stellar-update-tests-" + std::to_string(getpid()));
    fs::remove_all(root);
    fs::create_directories(root);
    int result = 0;
    try {
        version_tests();
        manifest_tests();
        release_tests(root);
    } catch (const std::exception& error) {
        std::cerr << "update tests failed: " << error.what() << "\n";
        result = 1;
    }
    fs::remove_all(root);
    return result;
}
