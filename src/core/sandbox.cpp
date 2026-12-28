#include "sandbox.hpp"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace stellar {
namespace fs = std::filesystem;
namespace {

bool on_path(const char* tool) {
    const char* path = std::getenv("PATH");
    if (!path) return false;
    std::istringstream parts(path);
    for (std::string part; std::getline(parts, part, ':');) {
        if (!part.empty() && access((fs::path(part) / tool).c_str(), X_OK) == 0) return true;
    }
    return false;
}

// The folder Git keeps for a worktree (its index and HEAD), from the worktree's .git file.
fs::path git_folder_of(const fs::path& worktree) {
    std::ifstream file(worktree / ".git");
    std::string line;
    if (!file || !std::getline(file, line) || line.rfind("gitdir: ", 0) != 0) return {};
    return fs::path(line.substr(8));
}

// What of the person's must not be there at all: keys, tokens, wallets, browsers.
const char* const kSecrets[] = {
    ".ssh", ".gnupg", ".aws", ".azure", ".kube", ".docker", ".netrc", ".npmrc", ".pypirc", ".git-credentials", ".password-store",
    ".config/gh", ".config/gh-accounts", ".config/gcloud", ".config/git/credentials", ".config/op", ".config/rclone", ".config/stellar-ide",
    ".config/google-chrome", ".config/chromium", ".config/BraveSoftware", ".config/microsoft-edge", ".mozilla",
    ".local/share/keyrings", ".local/share/kwalletd", ".local/share/stellar-ide/remote",
};
// What of the harness's own folder an agent could use to run something as the person later: read-only.
const char* const kHarnessRules[] = {"settings.json", "settings.local.json", "CLAUDE.md", "skills", "plugins", "agents", "commands", "hooks", "keybindings.json"};
// What the environment carries that opens a door.
const char* const kDoors[] = {"SSH_AUTH_SOCK", "GH_TOKEN", "GITHUB_TOKEN", "GH_ENTERPRISE_TOKEN", "DBUS_SESSION_BUS_ADDRESS", "AWS_ACCESS_KEY_ID", "AWS_SECRET_ACCESS_KEY",
                              "AWS_SESSION_TOKEN", "NPM_TOKEN", "GOOGLE_APPLICATION_CREDENTIALS", "KUBECONFIG", "WAYLAND_DISPLAY", "DISPLAY"};

}  // namespace

std::string sandbox_key(Sandbox level) { return level == Sandbox::Sealed ? "sealed" : level == Sandbox::Fenced ? "fenced" : "open"; }

Sandbox sandbox_from_key(const std::string& key, Sandbox otherwise) {
    return key == "sealed" ? Sandbox::Sealed : key == "fenced" ? Sandbox::Fenced : key == "open" ? Sandbox::Open : otherwise;
}

bool sandbox_can_fence() {
    static const bool can = on_path("bwrap");
    return can;
}

bool sandbox_can_seal() {
    static const bool can = on_path("docker");
    return can;
}

std::string sandbox_shell(const std::vector<std::string>& wrap) {
    std::string text;
    for (const auto& part : wrap) {
        text += '\'';
        for (const char c : part) text += c == '\'' ? std::string("'\\''") : std::string(1, c);
        text += "' ";
    }
    return text;
}

// Where each other harness keeps its sign-in and its sessions, under the person's home. Claude Code's
// own folder is handled apart: what in it could run something as the person later stays read-only.
static std::vector<std::string> harness_folders(const std::string& harness) {
    if (harness == "kimi") return {".kimi-code", ".kimi"};
    if (harness == "codex") return {".codex"};
    if (harness == "copilot") return {".copilot", ".config/github-copilot"};
    if (harness == "grok") return {".grok"};
    if (harness == "cursor") return {".cursor", ".config/cursor"};
    if (harness == "antigravity") return {".gemini", ".antigravity"};
    return {};
}

SandboxPlan sandbox_plan(const SandboxAsk& ask) {
    const bool claude = ask.harness.empty() || ask.harness == "claude";
    SandboxPlan plan;
    if (ask.level == Sandbox::Open) return plan;
    std::error_code error;
    const fs::path home = !ask.home.empty() ? ask.home : fs::path(std::getenv("HOME") ? std::getenv("HOME") : "/");
    const fs::path directory = ask.directory.empty() ? ask.root : ask.directory;
    const fs::path git_folder = ask.writable.empty() ? fs::path() : git_folder_of(ask.writable);
    std::vector<fs::path> also;
    for (const auto& path : ask.also_writable) {
        const auto text = path.string();
        const auto real = text.rfind("~/", 0) == 0 ? home / text.substr(2) : path;
        if (real.is_absolute() && fs::exists(real, error)) also.push_back(real);
    }
    auto level = ask.level;
    if (level == Sandbox::Sealed && (ask.image.empty() || !sandbox_can_seal())) {
        plan.note = ask.image.empty() ? "Sealed needs a Docker image for this workspace: it is fenced instead." : "Docker is not on this machine: it is fenced instead.";
        level = Sandbox::Fenced;
    }
    if (level == Sandbox::Fenced && !sandbox_can_fence()) {
        plan.note = "bubblewrap (bwrap) is not on this machine: it runs in the open.";
        return plan;
    }
    plan.level = level;
    auto& w = plan.wrap;
    if (level == Sandbox::Fenced) {
        w = {"bwrap", "--ro-bind", "/", "/", "--dev", "/dev", "--proc", "/proc", "--tmpfs", "/tmp", "--tmpfs", "/run/user/" + std::to_string(getuid())};
        // (a workspace kept under /tmp is still there to read)
        if (ask.root.string().rfind("/tmp/", 0) == 0) w.insert(w.end(), {"--ro-bind", ask.root.string(), ask.root.string()});
        for (const char* secret : kSecrets) {
            const auto path = home / secret;
            if (fs::is_directory(path, error)) w.insert(w.end(), {"--tmpfs", path.string()});
            else if (fs::exists(path, error)) w.insert(w.end(), {"--ro-bind", "/dev/null", path.string()});
        }
        // (the workspace's own secrets: a .env at its top is not for them)
        for (fs::directory_iterator entry(ask.root, error), end; !error && entry != end; entry.increment(error)) {
            const auto name = entry->path().filename().string();
            if (name.rfind(".env", 0) == 0 && entry->is_regular_file(error)) w.insert(w.end(), {"--ro-bind", "/dev/null", entry->path().string()});
        }
        // The harness signs in from its own folder, and keeps its sessions there.
        for (const auto& folder : harness_folders(ask.harness)) {
            if (fs::is_directory(home / folder, error)) w.insert(w.end(), {"--bind", (home / folder).string(), (home / folder).string()});
        }
        if (claude && fs::is_directory(home / ".claude", error)) {
            w.insert(w.end(), {"--bind", (home / ".claude").string(), (home / ".claude").string()});
            for (const char* rule : kHarnessRules) {
                const auto path = home / ".claude" / rule;
                if (fs::exists(path, error)) w.insert(w.end(), {"--ro-bind", path.string(), path.string()});
            }
        }
        if (claude) w.insert(w.end(), {"--bind-try", (home / ".claude.json").string(), (home / ".claude.json").string()});
        if (!ask.writable.empty()) {
            w.insert(w.end(), {"--bind", ask.writable.string(), ask.writable.string()});
            if (!git_folder.empty() && fs::is_directory(git_folder, error)) w.insert(w.end(), {"--bind", git_folder.string(), git_folder.string()});
        }
        for (const auto& path : also) w.insert(w.end(), {"--bind", path.string(), path.string()});
        for (const char* door : kDoors) w.insert(w.end(), {"--unsetenv", door});
        w.insert(w.end(), {"--unshare-pid", "--unshare-ipc", "--die-with-parent", "--chdir", directory.string(), "--"});
        return plan;
    }
    // Sealed: a container that has the workspace to read, its worktree to change, and the harness's folder.
    const auto mount = [&](const fs::path& path, bool read_only) { w.insert(w.end(), {"-v", path.string() + ":" + path.string() + (read_only ? ":ro" : "")}); };
    w = {"docker", "run", "--rm", "-i", "--init", "--user", std::to_string(getuid()) + ":" + std::to_string(getgid()),
         "--cap-drop", "ALL", "--security-opt", "no-new-privileges", "-e", "HOME=" + home.string()};
    if (!ask.network.empty()) {
        // What it can reach: a network with no way out, and the filter beside it for the hosts its person allows.
        w.insert(w.end(), {"--network", ask.network});
        if (!ask.proxy.empty()) {
            for (const char* name : {"HTTPS_PROXY", "HTTP_PROXY", "https_proxy", "http_proxy"}) w.insert(w.end(), {"-e", std::string(name) + "=" + ask.proxy});
            for (const char* name : {"NO_PROXY", "no_proxy"}) w.insert(w.end(), {"-e", std::string(name) + "=localhost,127.0.0.1"});
        }
    }
    mount(ask.root, true);
    for (fs::directory_iterator entry(ask.root, error), end; !error && entry != end; entry.increment(error)) {
        const auto name = entry->path().filename().string();
        if (name.rfind(".env", 0) == 0 && entry->is_regular_file(error)) w.insert(w.end(), {"-v", "/dev/null:" + entry->path().string() + ":ro"});
    }
    for (const auto& folder : harness_folders(ask.harness)) {
        if (fs::is_directory(home / folder, error)) mount(home / folder, false);
    }
    if (claude && fs::is_directory(home / ".claude", error)) {
        mount(home / ".claude", false);
        for (const char* rule : kHarnessRules) {
            if (fs::exists(home / ".claude" / rule, error)) mount(home / ".claude" / rule, true);
        }
    }
    if (claude && fs::exists(home / ".claude.json", error)) mount(home / ".claude.json", false);
    if (!ask.writable.empty()) {
        mount(ask.writable, false);
        if (!git_folder.empty() && fs::is_directory(git_folder, error)) mount(git_folder, false);
    }
    for (const auto& path : also) mount(path, false);
    w.insert(w.end(), {"-w", directory.string(), ask.image});
    return plan;
}

}  // namespace stellar
