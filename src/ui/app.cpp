#include "app.hpp"
#include "review.hpp"
#include "automata.hpp"
#include "antigravity.hpp"
#include "empty_signs.hpp"
#include "controls.hpp"
#include "living_light.hpp"
#include "folders.hpp"
#include "app_icon.hpp"
#include "platform.hpp"
#include "shortcut_text.hpp"
#include "tesseract_export.hpp"
#include "watchdog.hpp"
#include <raven_web.h>
#include <fstream>
#include <thread>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <regex>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace stellar {

// An installed binary that read the source tree's layout broke whenever the tree moved ahead of it
// (a layout naming widgets the old code never shows). Only a binary run from its build folder
// reads the source tree; either falls back to the other copy when its own is missing.
std::filesystem::path ui_dir() {
    static const std::filesystem::path chosen = [] {
        const std::filesystem::path source = STELLAR_IDE_UI_DIR, installed = STELLAR_IDE_INSTALLED_UI_DIR;
        std::error_code error;
        const auto self = current_executable();
        const auto build = std::filesystem::weakly_canonical(STELLAR_IDE_BUILD_DIR, error);
        if (std::filesystem::weakly_canonical(self.parent_path(), error) == build && std::filesystem::exists(source / "main.xml")) return source;
        // A release carries its own copy beside its bin/, wherever it was unpacked.
        const auto shipped = self.parent_path().parent_path() / "share" / "stellar-ide" / "ui";
        for (const auto& folder : {shipped, installed}) {
            if (std::filesystem::exists(folder / "main.xml")) return folder;
        }
        return source;
    }();
    return chosen;
}

// A button is the primary action only while it can act (a Save with something to save, an Add with
// something picked); otherwise it is a plain statement, not a dimmed call to action.
static void set_primary_live(Rid button, bool live) { controls::primary_live(button, live); }

namespace {

std::string lowercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

// Every palette row is this tall, so the list can be sized to a whole number of rows.
constexpr float palette_row_height = 46.0f;
constexpr float palette_heading_height = 28.0f;
constexpr float palette_heading_gap = 8.0f;   // above every group's heading but the first, so it belongs to the rows below

// Keeps the end of a path (the file name, the line number) and elides the start, on a code point
// boundary so the result stays valid UTF-8.
std::string front_shortened(const std::string& value, size_t length) {
    const auto continuation = [](char byte) { return (static_cast<unsigned char>(byte) & 0xC0) == 0x80; };
    size_t characters = 0;
    for (const char byte : value) characters += continuation(byte) ? 0 : 1;
    if (characters <= length || length == 0) return value;
    size_t cut = 0;
    for (size_t skip = characters - (length - 1); cut < value.size(); ++cut) {
        if (continuation(value[cut])) continue;
        if (skip-- == 0) break;
    }
    return "…" + value.substr(cut);
}

// Shortens to at most `length` characters, counting UTF-8 code points so a multi-byte character is
// never split (a split sequence is invalid UTF-8 and cannot be saved as JSON), and preferring a word
// boundary so titles do not end mid-word.
std::string shortened(const std::string& value, size_t length) {
    const auto continuation = [](char byte) { return (static_cast<unsigned char>(byte) & 0xC0) == 0x80; };
    size_t characters = 0;
    for (const char byte : value) characters += continuation(byte) ? 0 : 1;
    if (characters <= length || length == 0) return value;
    size_t cut = 0;
    for (size_t seen = 0; cut < value.size(); ++cut) {
        if (continuation(value[cut])) continue;
        if (seen++ == length - 1) break;
    }
    const auto space = value.rfind(' ', cut);
    if (space != std::string::npos && space >= cut * 2 / 3) cut = space;
    while (cut > 0 && (value[cut - 1] == ' ' || value[cut - 1] == ',' || value[cut - 1] == ';' || value[cut - 1] == ':')) --cut;
    return value.substr(0, cut) + "…";
}

// "1 file", "3 files": status and review copy never shows a parenthesised plural.
// Compact age for list rows: "now", "5m", "3h", "2d".
std::string relative_age(std::int64_t timestamp) {
    if (timestamp <= 0) return "";
    const auto seconds = std::max<std::int64_t>(0, static_cast<std::int64_t>(std::time(nullptr)) - timestamp);
    return seconds < 60 ? "now" : seconds < 3600 ? std::to_string(seconds / 60) + "m"
        : seconds < 86400 ? std::to_string(seconds / 3600) + "h" : std::to_string(seconds / 86400) + "d";
}

// Agents Stellar ships and relies on; they can be edited but not deleted.
bool builtin_agent(const std::filesystem::path& path) {
    const auto filename = path.filename();
    return filename == "orchestrator.md" || filename == "code-reviewer.md" || filename == "wiki-curator.md";
}

std::string counted(size_t count, const char* noun) {
    return std::to_string(count) + " " + noun + (count == 1 ? "" : "s");
}

int theme_family(int index) {
    if (index >= 19 && index <= 21) return 5;
    if (index >= 12 && index <= 14) return 0;
    if (index == 3 || index == 8 || index == 15) return 1;
    if (index == 4 || index == 9 || index == 16) return 2;
    if (index == 5 || index == 10 || index == 17) return 3;
    return 4;
}

int theme_finish(int index) {
    if (index >= 14 && index <= 18) return 2;
    if (index >= 19 && index <= 21) return index - 19;
    return index == 4 || index == 5 || index == 8 || index == 11 || index == 13 ? 1 : 0;
}

int theme_index(int family, int finish) {
    static const int indices[6][3] = {
        {12, 13, 14}, {3, 8, 15}, {9, 4, 16}, {10, 5, 17}, {6, 11, 18}, {19, 20, 21}
    };
    return indices[std::clamp(family, 0, 5)][std::clamp(finish, 0, 2)];
}

std::string join(const std::vector<std::string>& values, const std::string& separator) {
    std::string result;
    for (const auto& value : values) {
        if (!result.empty()) result += separator;
        result += value;
    }
    return result;
}

struct ShortcutDefinition {
    const char* action;
    const char* combination;
};

const std::vector<ShortcutDefinition>& shortcut_definitions() {
    static const std::vector<ShortcutDefinition> definitions = {
        {"run.send", "Ctrl+Enter"}, {"file.save", "Ctrl+S"}, {"thread.new", "Ctrl+N"},
        {"agent.new", "Ctrl+Alt+A"}, {"wiki.new", "Ctrl+Shift+N"}, {"proposal.open", "Ctrl+Shift+R"},
        {"checkpoint.review", "Ctrl+Shift+D"}, {"proposal.accept", "Ctrl+Shift+Enter"},
        {"wiki.preview", "Ctrl+P"}, {"palette.commands", "Ctrl+Shift+P"}, {"palette.files", "Ctrl+Shift+O"},
        {"palette.search", "Ctrl+Shift+F"}, {"composer.focus", "Ctrl+L"}, {"recall.open", "Ctrl+R"}, {"run.setup.toggle", "Ctrl+Shift+E"}, {"knowledge.open_tab", "Ctrl+K"},
        {"memory.open", "Ctrl+M"}, {"theme.browser", "Ctrl+Shift+T"}, {"sidebar.left", "Ctrl+B"},
        {"sidebar.right", "Ctrl+Shift+B"}, {"browse.open", "Ctrl+Shift+L"}, {"settings.toggle", "Ctrl+,"},
        {"project.new", "Ctrl+T"}, {"workspace.open", "Ctrl+O"}, {"project.clone", "Ctrl+Shift+G"}, {"workspace.close", "Ctrl+Shift+W"},
        {"workspace.next", "Ctrl+Tab"}, {"workspace.previous", "Ctrl+Shift+Tab"},
        {"encore.toggle", "Ctrl+Alt+E"}, {"encore.rename", "F2"}, {"nav.remote", "Ctrl+Alt+R"},
        {"encore.focus.1", "Alt+1"}, {"encore.focus.2", "Alt+2"}, {"encore.focus.3", "Alt+3"}, {"encore.focus.4", "Alt+4"}, {"captain.open", "Ctrl+J"}, {"workspace.menu", "Alt+T"},
        // Voice: held, so App::voice_key answers them itself and the window never registers them.
        {"voice.dictate", "Ctrl+Space"}, {"voice.order", "Ctrl+Alt+Space"}, {"voice.captain", "Ctrl+Shift+Space"}
    };
    return definitions;
}

std::string key_name(RKey key) {
    if ((key >= R_KEY_A && key <= R_KEY_Z) || (key >= R_KEY_0 && key <= R_KEY_9)) {
        return std::string(1, static_cast<char>(key));
    }
    if (key >= R_KEY_F1 && key <= R_KEY_F12) return "F" + std::to_string(key - R_KEY_F1 + 1);
    switch (key) {
        case R_KEY_ENTER: return "Enter";
        case R_KEY_KP_ENTER: return "Enter";
        case R_KEY_COMMA: return ",";
        case R_KEY_MINUS: return "Minus";
        case R_KEY_EQUAL: return "Plus";
        case R_KEY_SPACE: return "Space";
        case R_KEY_TAB: return "Tab";
        case R_KEY_PERIOD: return ".";
        case R_KEY_SLASH: return "/";
        default: return {};
    }
}

bool parse_shortcut(const std::string& combination, RKey& key, Ruint& modifiers) {
    key = R_KEY_UNKNOWN;
    modifiers = 0;
    std::stringstream input(combination);
    std::string part;
    while (std::getline(input, part, '+')) {
        const auto name = lowercase(part);
        if (name == "ctrl" || name == "control") modifiers |= R_MOD_CTRL;
        else if (name == "shift") modifiers |= R_MOD_SHIFT;
        else if (name == "alt") modifiers |= R_MOD_ALT;
        else if (name == "super") modifiers |= R_MOD_SUPER;
        else if (part.size() == 1 && std::isalnum(static_cast<unsigned char>(part[0]))) {
            key = static_cast<RKey>(std::toupper(static_cast<unsigned char>(part[0])));
        } else if (name == "enter") key = R_KEY_ENTER;
        else if (name == ",") key = R_KEY_COMMA;
        else if (name == "minus") key = R_KEY_MINUS;
        else if (name == "plus" || name == "equal") key = R_KEY_EQUAL;
        else if (name == "space") key = R_KEY_SPACE;
        else if (name == "tab") key = R_KEY_TAB;
        else if (name == ".") key = R_KEY_PERIOD;
        else if (name == "/") key = R_KEY_SLASH;
        else if (name.size() >= 2 && name[0] == 'f') {
            const int function = std::atoi(name.c_str() + 1);
            if (function < 1 || function > 12) return false;
            key = static_cast<RKey>(R_KEY_F1 + function - 1);
        } else return false;
    }
    return key != R_KEY_UNKNOWN;
}

// A voice key is held while speaking and let go to finish, which a registered shortcut cannot say:
// the window's hook answers those (App::voice_key).
void register_shortcut(Rid window, RKey key, Ruint modifiers, const char* action) {
    if (std::string_view(action).rfind("voice.", 0) != 0) Rwindow_register_shortcut(window, key, modifiers, action);
}

std::string event_shortcut(const REvent* event);

std::string event_shortcut(const REvent* event) {
    std::string result;
    const auto modifier = [&](Ruint flag, const char* name) {
        if (!(event->modifiers & flag)) return;
        if (!result.empty()) result += "+";
        result += name;
    };
    modifier(R_MOD_CTRL, "Ctrl");
    modifier(R_MOD_SHIFT, "Shift");
    modifier(R_MOD_ALT, "Alt");
    modifier(R_MOD_SUPER, "Super");
    const auto key = key_name(static_cast<RKey>(event->key));
    if (key.empty()) return {};
    if (!result.empty()) result += "+";
    return result + key;
}

std::string agent_body(const std::string& content) {
    if (content.rfind("---", 0) != 0) return content;
    const auto end = content.find("\n---", 3);
    return end == std::string::npos ? content : content.substr(end + 4);
}

std::string shell_quote(std::string value) {
    std::string result = "'";
    for (const char c : value) result += c == '\'' ? "'\\''" : std::string(1, c);
    return result + "'";
}

std::string tool_action(const ClaudeEvent& event) {
    if (event.kind == EventKind::SubagentStarted) return "Delegate to " + event.name;
    const auto name = lowercase(event.name);
    if (name == "read") return "Read";
    if (name == "edit" || name == "multiedit") return "Edit";
    if (name == "write") return "Write";
    if (name == "bash") return "Run";
    if (name == "grep") return "Search code";
    if (name == "glob") return "Find files";
    if (name == "websearch") return "Search the web";
    if (name == "fetchurl" || name == "webfetch") return "Fetch";
    if (name == "todolist") return "Update plan";
    return event.name.empty() ? "Use tool" : event.name;
}

// The noun a step is counted under in the panel's title.
std::string activity_noun(const ClaudeEvent& event) {
    if (event.kind == EventKind::SubagentStarted) return "delegation";
    const auto name = lowercase(event.name);
    if (name == "read") return "read";
    if (name == "edit" || name == "multiedit") return "edit";
    if (name == "write") return "write";
    if (name == "bash") return "command";
    if (name == "grep" || name == "glob") return "search";
    if (name == "websearch") return "web search";
    if (name == "fetchurl" || name == "webfetch") return "fetch";
    if (name == "todolist") return "plan update";
    return "tool call";
}

std::filesystem::path tool_icon(const ClaudeEvent& event) {
    const auto name = lowercase(event.name);
    std::string icon = "tool";
    if (event.kind == EventKind::SubagentStarted) icon = "delegate";
    else if (name == "read") icon = "read";
    else if (name == "write") icon = "write";
    else if (name == "edit" || name == "multiedit") icon = "edit";
    else if (name == "bash") icon = "run";
    else if (name == "grep" || name == "glob" || name == "websearch") icon = "search";
    return ui_dir() / "icons" / (icon + ".png");
}

std::string url_encode(const std::string& value) {
    std::string encoded;
    const char* hex = "0123456789ABCDEF";
    for (const unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') encoded.push_back(static_cast<char>(c));
        else {
            encoded.push_back('%');
            encoded.push_back(hex[c >> 4]);
            encoded.push_back(hex[c & 15]);
        }
    }
    return encoded;
}

std::string url_decode(const std::string& value) {
    std::string decoded;
    const auto hex = [](char c) {
        return c <= '9' ? c - '0' : std::tolower(static_cast<unsigned char>(c)) - 'a' + 10;
    };
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && i + 2 < value.size() && std::isxdigit(static_cast<unsigned char>(value[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(value[i + 2]))) {
            decoded.push_back(static_cast<char>((hex(value[i + 1]) << 4) | hex(value[i + 2])));
            i += 2;
        } else decoded.push_back(value[i]);
    }
    return decoded;
}

struct EditorReference {
    std::filesystem::path path;
    int line = 0;
};

std::optional<EditorReference> editor_reference(const std::filesystem::path& workspace, std::string detail) {
    const auto first = detail.find_first_not_of(" \t\r\n");
    const auto last = detail.find_last_not_of(" \t\r\n");
    if (first == std::string::npos) return std::nullopt;
    detail = detail.substr(first, last - first + 1);
    if (detail.size() > 4096) return std::nullopt;
    int line = 0;
    const auto colon = detail.rfind(':');
    if (colon != std::string::npos && colon + 1 < detail.size() &&
        std::all_of(detail.begin() + colon + 1, detail.end(), [](unsigned char c) { return std::isdigit(c); })) {
        try {
            line = std::clamp(std::stoi(detail.substr(colon + 1)), 1, 1'000'000);
            detail.erase(colon);
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }
    if (detail.empty()) return std::nullopt;
    std::error_code error;
    const auto root = std::filesystem::weakly_canonical(workspace, error);
    if (error) return std::nullopt;
    const auto input = std::filesystem::path(detail);
    const auto candidate = std::filesystem::weakly_canonical(input.is_absolute() ? input : root / input, error);
    if (error || !std::filesystem::is_regular_file(candidate) ||
        (candidate != root && std::mismatch(root.begin(), root.end(), candidate.begin()).first != root.end())) {
        return std::nullopt;
    }
    return EditorReference{candidate, line};
}

std::string activity_detail(const std::filesystem::path& workspace, const std::string& detail) {
    if (!editor_reference(workspace, detail)) return detail;
    std::string label;
    for (const char c : detail) {
        if (c == '\\' || c == '[' || c == ']') label.push_back('\\');
        label.push_back(c);
    }
    return "[" + label + "](file:" + url_encode(detail) + ")";
}

const std::vector<CompletionItem>& system_commands() {
    static const std::vector<CompletionItem> commands = {
        {"new", "Start a fresh session"}, {"compact", "Compact session context"},
        {"plan", "Toggle plan mode"}, {"init", "Generate AGENTS.md"},
        {"model", "Choose a model"}, {"permission", "Choose permission mode"},
        {"usage", "Show session usage"}, {"status", "Show session status"},
        {"help", "Show Kimi Code help"}
    };
    return commands;
}

bool is_system_command(const std::string& name) {
    const auto& commands = system_commands();
    return std::any_of(commands.begin(), commands.end(), [&](const auto& command) {
        return command.text == name;
    });
}

struct PaletteCommand {
    const char* name;
    const char* detail;
    const char* action;
    const char* icon;   // ui/icons, in the orbital line
    const char* group;  // the heading it sits under while the search is empty
};

const std::vector<PaletteCommand>& palette_commands() {
    static const std::vector<PaletteCommand> commands = {
        {"Ask the Captain", "What was done, where things are, and what to do next", "captain.open", "mark", "Go to"},
        {"Voice command", "Say what Stellar should do: hold its key, speak, let go", "voice.order", "mic", "Run"},
        {"Talk to the Captain", "Ask the Captain aloud: hold its key, speak, let go", "voice.captain", "mic", "Run"},
        {"Live", "Talk with this chat and hear its answers read aloud", "live.toggle", "live", "Run"},
        {"New chat", "Start an empty conversation", "thread.new", "new-chat", "Chat"},
        {"Archive chat", "Move the open conversation to Archived", "thread.archive", "archive", "Chat"},
        {"Rename chat", "Give the open conversation a name of your own", "thread.rename", "edit", "Chat"},
        {"Show archived chats", "Switch active and archived conversation views", "thread.view", "chats-archived", "Chat"},
        {"Open workspace", "Open another workspace root in a new tab", "workspace.open", "plus", "Workspace"},
        {"Move Stellar's files into .stellar", "For a project whose agents, wiki or missions git still tracks in folders of its own", "workspace.gather", "nav-files", "Workspace"},
        {"Close workspace tab", "Close the current workspace and show its neighbour", "workspace.close", "close", "Workspace"},
        {"Next workspace tab", "Switch to the workspace on the right", "workspace.next", "chevron-right", "Workspace"},
        {"Previous workspace tab", "Switch to the workspace on the left", "workspace.previous", "chevron-right", "Workspace"},
        {"Build mode", "Implement, verify, and review changes", "mode.build", "kind-build", "Run"},
        {"Ask mode", "Read-only answers without side effects", "mode.ask", "nav-chat", "Run"},
        {"Review mode", "Read-only findings without side effects", "mode.review", "nav-review", "Run"},
        {"Create agent", "Add a shared agent definition", "agent.new", "nav-agents", "Create"},
        {"Create wiki note", "Add a workspace Markdown note", "wiki.new", "note-add", "Create"},
        {"Save active editor", "Write the current file, agent, or note", "file.save", "write", "Create"},
        {"Compact conversation", "Keep task and recent messages for the next session", "context.compact", "collapse", "Chat"},
        {"Recall prompts", "Reuse and pin saved prompts", "recall.open", "recall", "Chat"},
        {"Review code changes", "Open checkpoints and verification", "checkpoint.review", "nav-review", "Go to"},
        {"Worktrees", "Create, review, and apply isolated Git tasks", "mission.open", "nav-worktrees", "Go to"},
        {"Memory Universe", "Inspect reviewed run memories", "memory.open", "nav-knowledge", "Go to"},
        {"Design canvas", "Create and refine interfaces with the agent", "tesseract.open", "nav-canvas", "Go to"},
        {"Compare runs", "Run one task through two agents and keep the better result", "nav.compare", "nav-compare", "Go to"},
        {"Automata", "Who lives in this workspace, each with a purpose and a life of its own", "nav.automata", "nav-workflows", "Go to"},
        {"Remote servers", "Chats and missions on a paired Stellar server", "nav.remote", "nav-remote", "Remote"},
        {"Share this computer over Tailscale", "Serve this workspace to your paired devices, or stop", "share.toggle", "nav-remote", "Remote"},
        {"Pair a device", "Name a device and copy its link (sharing first)", "nav.settings", "nav-settings", "Remote"},
        {"Export the design canvas to React", "React + Tailwind code for the selected frame, or every frame", "tesseract.export", "nav-canvas", "Create"},
        {"Missions", "Plan and launch recurring multi-agent missions", "endurance.open", "nav-workflows", "Go to"},
        {"Knowledge", "Browse accepted entities, relations, and run memories", "knowledge.open_tab", "nav-knowledge", "Go to"},
        {"Activity", "Inspect live agent work and run details", "activity.open", "activity", "View"},
        {"Alerts", "Open notification history", "alerts.view", "activity-dim", "View"},
        {"New space", "A project, a talk, a question: say it to the Captain", "project.new", "compass", "Go to"},
        {"solo", "Your chats, each in its folder, where you left them", "solo.open", "mark-star", "Go to"},
        {"Next chat that waits for you", "Goes to the chat on the wall that needs you (Alt+J)", "solo.next", "mark-star", "Go to"},
        {"This chat's harness, or its talk", "The harness's own program in the place of the talk, and back (Alt+T in solo)", "solo.harness", "mark-star", "Go to"},
        {"Clone a repository", "From GitHub, or any Git address", "project.clone", "clone", "Go to"},
        {"Open this space as a game in Nebula", "Your call, whatever Stellar found: a studio crew and the game's pages, its files untouched", "project.import", "game", "Workspace"},
        {"Leave Nebula: back to a plain project", "Chat, Files and Review without the studio; what the studio wrote stays", "project.plain", "files", "Workspace"},
        {"Run this project", "Start it and show its page beside the chat", "project.run", "run", "View"},
        {"Open a page", "A browser beside the chat: what runs here, or any address", "browse.open", "page-screen", "View"},
        {"Choose your world", "Open the planet theme gallery", "theme.browser", "worlds", "View"},
        {"Settings", "Appearance, harness, zoom, and keyboard", "settings.toggle", "nav-settings", "View"},
        {"Show or fold navigation", "Toggle the left sidebar", "sidebar.left", "panels", "View"},
        {"Show or fold context panel", "Toggle the right sidebar", "sidebar.right", "panels", "View"},
        {"Stop current run", "Cancel active work and queued follow-up", "run.stop", "stop", "Run"},
        {"Retry last run", "Repeat the previous prompt", "run.retry", "run", "Run"}
    };
    return commands;
}

} // namespace

// A step's verb and icon, for the places that draw a run's steps outside the live chat (app_encore.cpp).
std::string step_action(const ClaudeEvent& event) { return tool_action(event); }
std::filesystem::path step_icon(const ClaudeEvent& event) { return tool_icon(event); }

App::App(std::filesystem::path workspace, bool demo)
    : workspace_(std::move(workspace)), thread_store_(workspace_.root()), recall_store_(workspace_.root()), checkpoint_store_(workspace_.root()), mission_store_(workspace_.root()),
      endurance_(workspace_, checkpoint_store_, mission_store_,
                 knowledge_binary(), {}),
      endurance_store_(workspace_.root()), compare_(workspace_, mission_store_), recovery_store_(workspace_.root()),
      catalog_(ui_dir() / "catalog"),
      session_(demo ? std::filesystem::path() : SessionStore::default_file()), demo_(demo) {}

App::~App() {
    try {
        restore_notes();
        if (!active_checkpoint_id_.empty()) checkpoint_store_.finish(active_checkpoint_id_, "interrupted", active_checks_);
        flush_autosave();
        remember_place();
        save_thread();
        save_profile();
    } catch (const std::exception&) {
    }
    Rset_frame_callback(nullptr, nullptr);
    lead_process_->stop();
    wiki_process_->stop();
    for (auto& run : detached_runs_) finalize_detached_run(*run);
    detached_runs_.clear();
    finalize_encore_runs({});
    for (auto& textures : image_strip_textures_) for (const auto texture : textures) if (Rtexture_is_valid(texture)) Rtexture_destroy(texture);
    for (const auto& [port, seen] : local_seen_) if (Rtexture_is_valid(seen.picture)) Rtexture_destroy(seen.picture);
    for (const auto texture : transcript_textures_) if (Rtexture_is_valid(texture)) Rtexture_destroy(texture);
    if (Rtexture_is_valid(folder_icon_)) Rtexture_destroy(folder_icon_);
    if (Rtexture_is_valid(copy_icon_)) Rtexture_destroy(copy_icon_);
    if (Rtexture_is_valid(copied_icon_)) Rtexture_destroy(copied_icon_);
    if (Rtexture_is_valid(file_icon_)) Rtexture_destroy(file_icon_);
}

std::filesystem::path App::knowledge_binary() {
    std::error_code error;
    return beside_executable("stellar-ide-knowledge",
        std::filesystem::exists(STELLAR_IDE_INSTALLED_KNOWLEDGE_BIN, error) ? STELLAR_IDE_INSTALLED_KNOWLEDGE_BIN : STELLAR_IDE_KNOWLEDGE_BIN);
}

Rid App::id(const char* name) const { return Rwidget_find(window_, name); }

Rid App::window() const { return window_; }

// Height for a prompt editor from its wrapped rows (defined below).
float composer_editor_height(Rid editor, float maximum = 140.0f);

bool App::create() {
    ThemeGallery::icons = [this](const char* name) { return icon_texture(name); };
    session_.load();
    // The very first run says once where the words go (refresh_chat_empty); every later one knows.
    first_run_ = session_.first_run();
    session_.privacy_seen = true;
    load_profile();
    static const char* actions[] = {
        "solo.open", "solo.tab", "solo.panel", "solo.new", "solo.new.stack", "solo.next", "solo.harness", "agent.build.send", "agent.build.start", "agent.build.self", "agent.captain.send", "agent.captain.toggle",
        "live.toggle", "live.hush", "live.hold",
        "voice.toggle", "voice.dictate", "voice.order", "voice.captain", "voice.check", "voice.fix", "voice.key.dictate", "voice.key.order", "voice.key.captain",
        "run.send", "composer.submit", "run.stop", "run.retry", "run.setup.toggle", "run.setup.close", "queue.cancel", "workspace.open", "workspace.menu", "workspace.gather", "workspace.close", "workspace.next", "workspace.previous", "thread.new", "thread.new.outside", "code.origin.chat", "code.origin.change", "code.attach", "code.browser", "code.full", "code.fold.menu", "code.selection.mention", "code.selection.explain", "code.selection.fix", "code.selection.find", "code.selection.copy", "selection.copy", "selection.quote", "selection.new", "thread.rename", "thread.view", "thread.archive", "agent.new", "agent.open", "agent.save", "agent.delete",
        "wiki.new", "wiki.open", "wiki.save", "proposal.open", "proposal.accept",
        "proposal.discard", "checkpoint.review", "checkpoint.history_changed", "checkpoint.open", "checkpoint.restore", "review.mode.split", "review.mode.unified", "review.previous", "review.next", "review.comment", "review.undo", "review.keep", "review.keep.all", "review.redo", "review.chat", "review.prove", "review.page.code", "review.page.knowledge", "review.page.changed", "review.part.changes", "review.part.checks",
        "code.annotate", "notes.add", "notes.now", "notes.cancel", "notes.retype",
        "project.new", "project.clone", "project.import", "project.plain", "project.enter", "project.chat", "project.run", "project.close", "project.full", "project.browser", "project.make",
        "project.next.start", "project.next.change", "project.next.aside", "project.show", "project.annotate", "nav.more",
        "browse.open", "browse.back", "browse.forward", "browse.reload", "browse.full", "browse.tablet", "browse.phone", "browse.note", "browse.wide", "browse.swap", "terminal.toggle", "terminal.new", "browse.close",
        "browse.keep", "browse.ask", "browse.fix", "browse.note.add", "browse.note.cancel", "browse.line.send",
        "browse.feel", "feel.ask", "studio.fix.1", "studio.fix.2", "studio.fix.3", "stage.builds.show", "stage.builds.fold", "ghosts.open", "ghosts.close", "ghosts.again", "ghosts.pause", "ghosts.all", "studio.guide.toggle", "studio.side", "studio.tab.ghosts", "studio.tab.look", "studio.tab.balance", "studio.tab.content", "nav.stage", "nav.music", "music.add", "music.outside", "music.lock", "music.credits", "music.skill", "music.delete", "music.send", "music.play", "music.map.fill", "music.mix.play", "stage.milestone.move", "stage.decisions", "nav.levels", "nav.story", "nav.ship", "place.send", "stage.builds.beside", "stage.builds.play", "stage.builds.latest", "stage.builds.review", "stage.builds.close", "stage.crash", "nav.sprites", "sprites.new", "sprites.import", "sprites.tool.draw", "sprites.tool.erase", "sprites.tool.pick", "sprites.tool.fill", "sprites.tool.line", "sprites.tool.rect", "sprites.tool.move", "sprites.tool.select", "sprites.mirror", "sprites.flip", "sprites.onion", "sprites.beside", "sprites.undo", "sprites.play", "sprites.text", "sprites.skill", "sprites.delete", "sprites.send", "stage.review", "stage.point", "stage.feel", "studio.call.go", "studio.call.aside", "trouble.command", "trouble.copy", "proposal.source", "stage.restart", "stage.stop", "stage.more", "stage.outside", "stage.start", "stage.make", "stage.send",
        "verification.fix", "watch.open", "watch.close", "watch.live", "watch.play", "watch.review", "watch.continue", "watch.back",
        "review.note.cancel", "review.note.add", "review.comments.clear", "review.comments.send",
        "verification.open_diagnostic", "verification.rerun", "verification.watch",
        "graph.fit", "graph.toggle", "file.save", "wiki.view", "wiki.preview", "harness.changed", "run.mode.changed", "model.changed", "lead.agent.open", "agent.docs.toggle", "effort.changed", "context.clear", "context.compact", "composer.focus", "composer.image.paste",
        "agent.blank", "agent.skills.open", "catalog.search", "skills.filter.catalog", "skills.filter.workspace", "skills.filter.attached", "catalog.agent.add", "catalog.skill.install", "catalog.skill.attach",
        "files.fold", "palette.commands", "palette.files", "palette.search", "palette.changed", "palette.open", "palette.close",
        "captain.open", "captain.hail.yes", "captain.hail.no", "captain.hail.dismiss", "captain.set",
        "endurance.brief.edit", "recall.open", "recall.close", "recall.changed", "recall.use", "recall.pin", "recall.erase",
        "knowledge.search", "knowledge.search.clear", "settings.search", "knowledge.open", "knowledge.open_tab", "navigation.search", "code.save", "code.mode.edit", "code.mode.preview", "code.width.centered", "code.width.wide", "agent.mode.card", "agent.mode.source", "sidebar.left", "sidebar.right",
        "files.column.toggle", "agents.column.toggle", "tesseract.prompt.hide", "tesseract.prompt.show", "picture.previous", "picture.next", "picture.files", "nav.chat", "nav.canvas", "nav.workflows", "nav.compare", "nav.files", "nav.agents", "nav.review", "review.start_build", "nav.knowledge", "nav.worktrees", "nav.settings", "activity.open", "alerts.view", "context.close",
        "compare.start", "compare.stop", "compare.discard", "compare.history", "compare.a.keep", "compare.b.keep", "compare.a.review", "compare.b.review", "compare.git.init",
        "mission.create", "mission.review", "mission.apply", "mission.apply_hunk", "mission.discard", "mission.return", "mission.enter", "mission.land", "mission.sync", "mission.review.active", "mission.open", "mission.git.init",
        "settings.toggle", "settings.close", "settings.harness.changed", "settings.vector", "settings.chatter", "settings.motion", "settings.cues", "settings.font", "activity.live", "compare.new", "compare.a.show.answer", "compare.a.show.diff", "compare.b.show.answer", "compare.b.show.diff", "status.go", "knowledge.how", "appearance.flip", "appearance.toggle",
        "settings.interface.decrease", "settings.interface.reset", "settings.interface.increase",
        "settings.editor.decrease", "settings.editor.reset", "settings.editor.increase",
        "alerts.open", "alerts.clear", "settings.store.copy", "settings.store.backups.remove", "status.undo",
        "shortcut.changed", "shortcut.rebind", "shortcut.reset",
        "theme.earth", "theme.earth.light", "theme.earth.glass", "theme.miller", "theme.miller.light", "theme.miller.glass", "theme.mann", "theme.mann.dark", "theme.mann.glass",
        "theme.edmunds", "theme.edmunds.dark", "theme.edmunds.glass", "theme.gargantua", "theme.gargantua.light", "theme.gargantua.glass",
        "theme.browser", "theme.gallery.close", "theme.gallery.previous", "theme.gallery.next",
        "theme.gallery.dark", "theme.gallery.light", "theme.gallery.glass", "memory.open", "memory.fit", "memory.center", "memory.closer", "memory.farther", "memory.forget", "memory.conflict", "memory.play", "splash.skip", "splash.sound",
        "tesseract.open", "tesseract.export", "tesseract.pages", "tesseract.page.new", "tesseract.fit", "tesseract.replay", "tesseract.variations", "tesseract.import", "tesseract.zoom.in", "tesseract.zoom.out", "tesseract.zoom.reset", "tesseract.selection.clear", "composer.quote.clear",
        "endurance.open", "endurance.yaml.show", "endurance.step.first", "endurance.workflow", "endurance.new", "endurance.duplicate", "endurance.validate", "endurance.more", "endurance.run", "endurance.view",
        "endurance.recurrence.toggle", "endurance.schedule.enabled", "endurance.schedule.day", "endurance.schedule.time", "endurance.schedule.cron",
        "endurance.schedule.kind.at", "endurance.schedule.kind.hourly", "endurance.schedule.kind.rule", "endurance.schedule.zone.local", "endurance.schedule.zone.utc",
        "endurance.schedule.overlap.skip", "endurance.schedule.overlap.queue", "endurance.schedule.missed.skip", "endurance.schedule.missed.once",
        "endurance.graph.fit", "endurance.graph.zoom.in", "endurance.graph.zoom.out", "endurance.graph.zoom.reset", "endurance.graph.layout", "endurance.step.add", "endurance.step.duplicate", "endurance.step.delete", "endurance.step.changed",
        "endurance.run.open", "endurance.run.select", "endurance.run.stop", "endurance.run.resume", "endurance.approval.accept", "endurance.approval.reject", "endurance.log.toggle", "endurance.clock.toggle",
        "encore.toggle", "encore.group.new", "encore.selection.open", "encore.selection.stack", "encore.selection.clear", "encore.rename",
        "encore.focus.1", "encore.focus.2", "encore.focus.3", "encore.focus.4",
        "automaton.form.save", "automaton.face.open", "automaton.file.save", "automaton.tab", "turn.stop", "turn.chat", "turn.close", "turn.follow",
        "nav.automata", "automata.toggle", "automata.limits", "automata.check", "automata.image", "automata.allowed", "automata.gear", "automata.fold", "automata.unfold", "automata.wake", "automata.stop", "automata.service", "automata.new",
        "nav.remote", "remote.server", "remote.connect", "remote.forget", "remote.pair", "remote.new", "remote.send", "remote.stop",
        "share.toggle", "share.copy", "share.copy.web", "share.pair", "share.service", "settings.pair",
        "update.open", "update.later", "update.restart", "update.check", "update.notes", "settings.updates",
        "remote.archive", "remote.chip", "remote.files", "remote.files.up", "remote.mission.run", "remote.mission.stop", "remote.mission.approve", "remote.mission.reject"
    };
    for (const auto* name : actions) Raction_bind(name, action, this);

    Rset_ui_scale(interface_zoom_);
    const std::string main_ui_path = (ui_dir() / "main.xml").string();
    const char* main_ui = main_ui_path.c_str();
    window_ = Rwindow_create_from_xml_file(main_ui);
    if (window_ == R_INVALID_ID) return false;
    theme_gallery_.load_palettes(std::filesystem::path(main_ui).parent_path() / "themes");
    apply_platform_conventions();
    {
        const auto icons = std::filesystem::path(main_ui).parent_path() / "icons";
        copy_icon_ = Rtexture_create_from_file((icons / "copy.png").string().c_str());
        copied_icon_ = Rtexture_create_from_file((icons / "check.png").string().c_str());
    }
    // The hidden browser draws WebGL through OpenGL by default. On Linux with NVIDIA's driver that path
    // drops a mesh from a frame now and then (a three.js game lost its ground about once every ten
    // seconds, seen as a flash of sky); through Vulkan it does not. So with that driver and its Vulkan
    // part installed the browser is asked for Vulkan. Arguments from the environment are left alone.
#if defined(__linux__)
    if (!std::getenv("RAVEN_WEB_ARGUMENTS")) {
        std::error_code missing;
        const bool nvidia = std::filesystem::exists("/proc/driver/nvidia/version", missing);
        const bool vulkan = std::filesystem::exists("/usr/share/vulkan/icd.d/nvidia_icd.json", missing) || std::filesystem::exists("/etc/vulkan/icd.d/nvidia_icd.json", missing);
        if (nvidia && vulkan) Rweb_set_browser_arguments("--use-angle=vulkan");
    }
#endif
    const auto ui_directory = std::filesystem::path(main_ui).parent_path();
    splash_.load(ui_directory);
    opening_audio_.load(ui_directory / "audio" / "do-not-go-gentle.wav");
    update_splash_sound_control();
    Rwindow_set_icon(window_, app_icon::rgba, app_icon::width, app_icon::height);
    update_interface_density();

    Rwindow_set_event_hook(window_, window_event, this);
    setup_terminal();
    setup_voice();
    setup_agent_maker();
    setup_solo();
    setup_live();
    Rlist_view_set_selection_changed_callback(id("agents"), list_selection, this);
    // Each definition leads with the sign of its kind, quiet: the name stays the loudest thing.
    Rlist_view_set_item_icon_callback(id("agents"), [](Rid, int index, void* user) -> Rid {
        auto& app = *static_cast<App*>(user);
        if (index < 0 || index >= static_cast<int>(app.agent_rows_.size())) return R_INVALID_ID;
        const auto& agent = app.agents_[static_cast<std::size_t>(app.agent_rows_[static_cast<std::size_t>(index)])];
        return app.agent_sign(agent);
    }, 14.0f, 0.75f, this);
    // Scripted runs cannot type, so a screenshot of a filtered Skills list starts from this (see PRODUCT.md).
    if (const char* search = std::getenv("STELLAR_IDE_SKILL_SEARCH")) Rtext_input_set_text(id("catalog.skills.search"), search);
    Rlist_view_set_selection_changed_callback(id("wiki"), list_selection, this);
    Rlist_view_set_selection_changed_callback(id("knowledge.results"), list_selection, this);
    setup_knowledge_kinds();
    Rtree_view_set_multi_select(id("workspace.files"), R_TRUE);
    Rtree_view_set_selection_changed_callback(id("workspace.files"), file_tree_selected, this);
    Rtree_view_set_context_callback(id("workspace.files"), file_tree_context, this);
    Rtree_view_set_drag_type(id("workspace.files"), "stellar/file");
    Rwidget_set_drop_callback(id("workspace.files"), file_tree_drop, this);
    update_file_tree_icons();
    Rnode_graph_set_selection_callback(id("graph"), live_graph_selected, this);
    const auto splash = id("splash.screen");
    Rcustom_set_paint_callback(splash, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->splash_.paint(widget, painter, width, height);
    }, this);
    Rwidget_set_event_callback(splash, [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (app.splash_.event(event)) app.dismiss_splash();
        return R_TRUE;
    }, this);
    Rwidget_set_focusable(splash, R_TRUE);
    // The opening is one scene in every theme: near-black, ivory and the score's gold. Its controls wear
    // the scene's colours, not the theme's (a theme's raised grey or teal fill sat on the night like a
    // sticker, and a light theme's muted ink could not be read on it). Skip is a hairline of gold that
    // fills a little when pointed at.
    for (const char* name : {"splash.skip", "splash.sound"}) {
        const auto control = id(name);
        Rwidget_set_color(control, R_COLOR_TEXT, 0.94f, 0.93f, 0.89f, 0.86f);
        Rwidget_set_color(control, R_COLOR_CONTROL, 1.0f, 0.90f, 0.64f, 0.0f);
        Rwidget_set_color(control, R_COLOR_CONTROL_HOVERED, 1.0f, 0.90f, 0.64f, 0.10f);
        Rwidget_set_color(control, R_COLOR_CONTROL_PRESSED, 1.0f, 0.90f, 0.64f, 0.18f);
        Rwidget_set_color(control, R_COLOR_FOCUS, 1.0f, 0.90f, 0.64f, 0.70f);
    }
    Rwidget_set_color(id("splash.skip"), R_COLOR_CONTROL_BORDER, 1.0f, 0.90f, 0.64f, 0.30f);
    Rwidget_set_color(id("splash.sound.on"), R_COLOR_TEXT, 0.94f, 0.93f, 0.89f, 0.80f);
    Rwidget_set_color(id("splash.sound.off"), R_COLOR_TEXT, 0.94f, 0.93f, 0.89f, 0.80f);
    Rwidget_set_color(id("splash.sound.title"), R_COLOR_TEXT, 0.67f, 0.65f, 0.59f, 1.0f);
    // Pages cross-fade as the sidebar switches them (still under reduced motion).
    for (const char* switcher : {"center.tabs", "more.tabs"}) {
        const auto pages = id(switcher);
        for (int i = 0; i < Rwidget_get_child_count(pages); ++i) Rwidget_set_transition(Rwidget_get_child(pages, i), R_TRANSITION_FADE, 0.0f);
    }
    // File-type tiles are loaded up front: a code block's header asks for one while it paints, and a
    // texture made during a paint shows only from the next frame.
    {
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(catalog_.directory().parent_path() / "icons", error)) {
            const auto name = entry.path().stem().string();
            if (entry.path().extension() == ".png" && name.rfind("ft-", 0) == 0) icon_texture(name);
        }
    }
    Rcustom_set_paint_callback(id("composer.moment"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_moment(widget, painter, width, height);
    }, this);
    Rcustom_set_paint_callback(id("transcript.caret"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_stream_caret(widget, painter, width, height);
    }, this);
    Rcustom_set_paint_callback(id("activity.orbit"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->paint_crew_orbit(widget, painter, width, height);
    }, this);
    Rcustom_set_paint_callback(id("knowledge.sky"), [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        paint_knowledge_sky(widget, painter, width, height, app.knowledge_sky_records_, app.scene_view(widget), app.knowledge_growth_);
    }, this);
    keycap_shortcut_reference();
    setup_review();
    setup_light();
    setup_fold_buttons();
    setup_nav_icons();
    bind_icon_buttons();
    // (on a primary's fill the sign is in the fill's ink)
    wear_icon("activity.review.code", "review", true);
    wear_icon("activity.review.knowledge", "review", true);
    // What takes something away wears the danger colour one way, in every theme (controls::danger).
    for (const char* name : {"run.stop", "automata.stop", "endurance.run.stop", "agent.delete", "knowledge.forget", "remote.forget", "remote.stop",
                             "remote.mission.stop", "checkpoint.restore", "compare.task.stop", "compare.discard", "proposal.discard.all", "alerts.clear", "settings.store.backups.remove", "sprites.delete", "music.delete", "recall.erase"})
        controls::danger(id(name));
    // Every tab bar wears signs (DESIGN.md, Tabs): the page's words, each with the sign of what it shows.
    dress_tabs("endurance.views", {{"Flight plan", "missions"}, {"YAML", "space-code"}, {"Flights", "launch"}});
    dress_tabs("agents.views", {{"Definition", "guide"}, {"Agent marketplace", "team"}, {"Skills", "skill"}});
    dress_tabs("knowledge.tabs", {{"Records", "knowledge"}, {"Notes", "space-report"}});
    dress_tabs("wiki.tabs", {{"Edit", "annotate"}, {"Preview", "watch"}});
    dress_tabs("automaton.tabs", {{"Chat", "chat"}, {"Who it is", "skill"}, {"Its goals", "compass"}, {"Its journal", "space-report"}});
    dress_tabs("review.tabs", {{"Code changes", "space-code"}, {"Proposals", "knowledge"}});
    setup_endurance_icon();
    setup_run_orbit();
    setup_note_actions();
    setup_insignia();
    setup_take();
    setup_mark();
    setup_columns();
    setup_captain();
    setup_image_viewer();
    setup_paste();
    setup_turn_sheet();
    setup_project();
    setup_notes();
    setup_browse();
    setup_universe();
    setup_watch();
    setup_studio();
    setup_stage();
    setup_sprites();
    setup_music();
    setup_rooms();
    key_layout_tooltips(Rwindow_get_content(window_));
    for (const char* combo : {"harness", "settings.harness", "remote.harness"}) mark_brand_items(id(combo));
    // A status note that leads somewhere opens it on a click.
    Rwidget_set_event_callback(id("status"), [](Rid label, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type != R_EVENT_MOUSE_DOWN || app.status_action_.empty()) return R_FALSE;
        const auto action_name = app.status_action_;
        app.set_status("");
        App::action(label, action_name.c_str(), &app);
        return R_TRUE;
    }, this);
    // Each empty state's drawn sign; its name after "sign." says which (src/ui/empty_signs.cpp).
    for (const char* kind : {"files", "runs", "worktrees", "mission", "knowledge", "notes", "remote", "review", "proposal", "compare", "alerts", "lost", "orbit"}) {
        const auto sign = id((std::string("sign.") + kind).c_str());
        if (!Rwidget_is_valid(sign)) continue;
        Rwidget_set_user_handle(sign, const_cast<char*>(kind));
        Rcustom_set_paint_callback(sign, [](Rid widget, RPainter* painter, float width, float height, void* user) {
            paint_empty_sign(static_cast<const char*>(Rwidget_get_user_handle(widget)), widget, painter, width, height, static_cast<App*>(user)->scene_view(widget));
        }, this);
    }
    // (Compare before its first run plays the same scene as Compare without Git: two ships round one star)
    // (and a task that changed no file plays Review's own scene where its diff would be)
    for (const char* twin : {"sign.versus", "sign.nochange"}) if (const auto sign = id(twin); Rwidget_is_valid(sign)) {
        Rwidget_set_user_handle(sign, const_cast<char*>(std::string_view(twin) == "sign.nochange" ? "review" : "compare"));
        Rcustom_set_paint_callback(sign, [](Rid widget, RPainter* painter, float width, float height, void* user) {
            paint_empty_sign(static_cast<const char*>(Rwidget_get_user_handle(widget)), widget, painter, width, height, static_cast<App*>(user)->scene_view(widget));
        }, this);
    }
    for (const char* page : {"review", "proposal", "knowledge", "compare", "worktrees", "remote", "mission"}) {
        Rcustom_set_paint_callback(id((std::string("field.") + page).c_str()), [](Rid widget, RPainter* painter, float width, float height, void* user) {
            paint_star_field(widget, painter, width, height, static_cast<App*>(user)->scene_view(widget));
        }, this);
    }
    const auto current_preview = id("theme.current.art");
    Rwidget_set_user_handle(current_preview, reinterpret_cast<void*>(static_cast<intptr_t>(13)));
    // The status bar's planet turns while its button is pointed at, and rests where it stopped.
    Rcustom_set_paint_callback(current_preview, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto now = std::chrono::steady_clock::now();
        const bool hovered = Rwidget_is_hovered(app.id("theme.current")) && !Raccessibility_get_reduce_motion();
        if (hovered && app.planet_hover_last_.time_since_epoch().count() != 0)
            app.planet_spin_ += std::min(0.1f, std::chrono::duration<float>(now - app.planet_hover_last_).count()) * 0.9f;
        app.planet_hover_last_ = hovered ? now : std::chrono::steady_clock::time_point{};
        app.theme_gallery_.paint_at(widget, painter, width, height, app.planet_spin_);
        if (hovered) Rwindow_request_redraw(Rwidget_get_window(widget));
    }, this);
    // (pointing at the button repaints the planet, which then keeps itself turning)
    Rwidget_set_event_callback(id("theme.current"), [](Rid, const REvent* event, void* user) -> int {
        if (event->type == R_EVENT_MOUSE_ENTER || event->type == R_EVENT_MOUSE_LEAVE)
            Rwidget_invalidate(static_cast<App*>(user)->id("theme.current.art"));
        return R_FALSE;
    }, this);
    const auto carousel = id("theme.carousel");
    Rcustom_set_paint_callback(carousel, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->theme_gallery_.paint_carousel(widget, painter, width, height);
    }, this);
    Rwidget_set_event_callback(carousel, [](Rid widget, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        const int direction = app.theme_gallery_.event(widget, event);
        if (direction == ThemeGallery::kChooseWorld) app.choose_theme_gallery();
        else if (direction != 0) app.move_theme_gallery(direction);
        return direction != 0 || event->type == R_EVENT_MOUSE_DOWN || event->type == R_EVENT_MOUSE_MOVE ||
            event->type == R_EVENT_MOUSE_UP || event->type == R_EVENT_MOUSE_WHEEL ? R_TRUE : R_FALSE;
    }, this);
    Rwidget_set_focusable(carousel, R_TRUE);
    const auto memory_canvas = id("memory.canvas");
    Rcustom_set_paint_callback(memory_canvas, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->memory_.paint(widget, painter, width, height);
    }, this);
    Rwidget_set_event_callback(memory_canvas, [](Rid widget, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        const int handled = app.memory_.event(widget, event);
        if (event->type == R_EVENT_MOUSE_UP || event->type == R_EVENT_KEY_DOWN) app.universe_changed();
        return handled;
    }, this);
    Rwidget_set_focusable(memory_canvas, R_TRUE);
    Rwidget_set_accessible_name(memory_canvas, "Memory Universe");
    Rwidget_set_accessible_description(memory_canvas, "What was accepted, by the part of the project it is about. Drag to pan, scroll to zoom, arrow keys to pan, zero for every part. Page Down and Page Up choose the next and previous record and show what it says; Escape goes back.");
    const auto tesseract_canvas = id("tesseract.canvas");
    Rcustom_set_paint_callback(tesseract_canvas, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        static_cast<App*>(user)->tesseract_.paint(widget, painter, width, height);
        static_cast<App*>(user)->paint_canvas_focus(widget, painter, width, height);
    }, this);
    Rwidget_set_event_callback(tesseract_canvas, [](Rid widget, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type == R_EVENT_MOUSE_DOWN && Rwidget_get_visibility(app.id("tesseract.inline.editor")) == R_VISIBLE) {
            app.finish_tesseract_text_edit(true);
        }
        if (event->type == R_EVENT_MOUSE_DOWN) watchdog::note("tesseract mouse down");
        else if (event->type == R_EVENT_MOUSE_UP) watchdog::note("tesseract mouse up");
        else if (event->type == R_EVENT_MOUSE_WHEEL) watchdog::note("tesseract wheel");
        else if (event->type == R_EVENT_KEY_DOWN) watchdog::note("tesseract key " + std::to_string(static_cast<int>(event->key)));
        const int handled = app.tesseract_.event(widget, event);
        if (app.tesseract_.consume_text_edit_request()) app.begin_tesseract_text_edit();
        if (event->type == R_EVENT_MOUSE_UP || event->type == R_EVENT_KEY_DOWN) app.refresh_tesseract_chrome();
        return handled;
    }, this);
    Rwidget_set_focusable(tesseract_canvas, R_TRUE);
    lead_agent_label_ = make_chip(id("lead.agent"), false);
    run_setup_summary_ = make_chip(id("run.setup.toggle"), true);
    run_setup_mark_ = lead_with_mark(run_setup_summary_);
    setup_composers();
    // A narrow window: the header's actions keep their glyphs and drop their words, then the
    // chat's title goes; the composer's setup chip keeps its harness mark, then Recall goes; a
    // flight strip drops the action, then the clock.
    // Narrower still, the tabs would run under the actions: the light switch goes (the
    // theme is in the status line), then Activity and New chat (both are in the palette and on keys).
    fit_row(id("app.header"), {{id("captain.word"), id("encore.toggle.label"), id("header.new.label"), id("header.activity.label")}, {id("run.title")},
                               {Rwidget_get_parent(id("appearance.toggle"))}, {id("header.activity")}, {id("header.new")}});
    fit_row(id("composer.controls"), {{run_setup_summary_}, {Rwidget_get_parent(id("recall.open"))}});
    tesseract_set_display_font(display_font());
    // The status line: short of room the zoom chips keep their sign, then the theme its planet.
    fit_row(id("status.words"), {{id("zoom.interface.chip.label"), id("zoom.editor.chip.label")}, {id("theme.current.label")}}, id("status.bar"));
    fit_row(id("tesseract.controls"), {{tesseract_setup_label_}, {Rwidget_get_parent(id("tesseract.recall"))}});
    fit_row(id("sprite.controls"), {{sprite_setup_label_}, {Rwidget_get_parent(id("sprite.recall"))}});
    fit_row(id("stage.controls"), {{stage_setup_label_}, {Rwidget_get_parent(id("stage.recall"))}});
    fit_row(id("place.controls"), {{place_setup_label_}, {Rwidget_get_parent(id("place.recall"))}});
    // The agent card's tools: the guide goes, then the line about skills.
    {
        const auto word = [this](const char* button) { return Rwidget_get_child(Rwidget_get_child(id(button), 0), 1); };
        fit_row(Rwidget_get_parent(id("agent.docs.toggle")), {{id("agent.docs.toggle")}, {id("agent.skills")}});
    }
    // The sprite workshop's and the music studio's bars: short of room the file's name goes, then the
    // buttons' words (their signs and tooltips stay).
    {
        const auto word = [this](const char* button) { return Rwidget_get_child(Rwidget_get_child(id(button), 0), 1); };
        fit_row(id("sprites.heading.line"), {{id("sprites.meta")},
            {word("sprites.text"), word("sprites.skill"), word("sprites.play"), word("sprites.delete")},
            {id("sprites.text"), id("sprites.skill")}}, id("sprites.bar"));
        fit_row(id("music.heading.line"), {{id("music.meta")},
            {word("music.outside"), word("music.lock"), word("music.credits")}, {word("music.skill"), word("music.delete")},
            {id("music.outside"), id("music.lock")}}, id("music.bar"));
    }
    fit_row(id("score.controls"), {{score_setup_label_}, {Rwidget_get_parent(id("score.recall"))}});
    for (const char* prefix : {"composer", "tesseract", "endurance"}) {
        const std::string name = prefix;
        fit_row(Rwidget_get_parent(id((name + ".strip.state").c_str())), {{id((name + ".strip.action").c_str())}, {id((name + ".strip.time").c_str())}},
                id((name + ".strip").c_str()));
    }
    Rtext_input_set_committed_callback(id("tesseract.inline.editor"), [](Rid, const char*, void* user) {
        static_cast<App*>(user)->finish_tesseract_text_edit(true);
    }, this);
    Rwidget_set_event_callback(id("tesseract.inline.editor"), [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type == R_EVENT_KEY_DOWN && event->key == R_KEY_ESCAPE) {
            app.finish_tesseract_text_edit(false);
            return R_TRUE;
        }
        if (event->type == R_EVENT_FOCUS_LOST && Rwidget_get_visibility(app.id("tesseract.inline.editor")) == R_VISIBLE) {
            app.finish_tesseract_text_edit(true);
            return R_TRUE;
        }
        return R_FALSE;
    }, this);
    // The left navigation reads as a list: Up and Down move between destinations as Tab does, and
    // Enter or Space opens the focused one (the button's own behaviour).
    for (const char* name : {"nav.chat", "nav.workflows", "nav.automata", "nav.compare", "nav.worktrees", "nav.canvas", "nav.files", "nav.review", "nav.knowledge", "nav.agents", "nav.remote"}) {
        Rwidget_set_event_callback(id(name), [](Rid button, const REvent* event, void* user) -> int {
            if (event->type != R_EVENT_KEY_DOWN || (event->key != R_KEY_DOWN && event->key != R_KEY_UP)) return R_FALSE;
            if (event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER | R_MOD_SHIFT)) return R_FALSE;
            auto& app = *static_cast<App*>(user);
            static const char* order[] = {"nav.chat", "nav.workflows", "nav.automata", "nav.compare", "nav.worktrees", "nav.canvas", "nav.files", "nav.review", "nav.knowledge", "nav.agents", "nav.remote"};
            const int count = static_cast<int>(std::size(order));
            int at = 0;
            while (at < count && app.id(order[at]) != button) ++at;
            const int step = event->key == R_KEY_DOWN ? 1 : -1;
            int to = at + step;
            while (to >= 0 && to < count && Rwidget_get_visibility(app.id(order[to])) != R_VISIBLE) to += step;   // (folded away)
            if (at < count && to >= 0 && to < count) Rwidget_focus(app.id(order[to]));
            return R_TRUE;
        }, this);
    }
    Rwidget_set_color(id("composer"), R_COLOR_FOCUS, 0.0f, 0.0f, 0.0f, 0.0f);
    Rwidget_set_color(id("composer"), R_COLOR_ROW_HOVERED, 0.0f, 0.0f, 0.0f, 0.0f);
    Rwidget_set_color(id("tesseract.composer"), R_COLOR_FOCUS, 0.0f, 0.0f, 0.0f, 0.0f);
    Rwidget_set_color(id("tesseract.composer"), R_COLOR_ROW_HOVERED, 0.0f, 0.0f, 0.0f, 0.0f);
    Rwidget_set_event_callback(id("tesseract.composer"), [](Rid editor, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type == R_EVENT_FOCUS_GAINED || event->type == R_EVENT_FOCUS_LOST) app.update_composer_focus();
        if (app.composer_tab_key(editor, event)) return R_TRUE;
        if (app.mention_chip_key(editor, event)) return R_TRUE;
        if (event->type == R_EVENT_KEY_DOWN && (event->key == R_KEY_ENTER || event->key == R_KEY_KP_ENTER) &&
            !(event->modifiers & R_MOD_SHIFT)) {
            app.start_run((event->modifiers & R_MOD_ALT) != 0);
            return R_TRUE;
        }
        return R_FALSE;
    }, this);
    Rbutton_set_clicked_callback(id("tesseract.send"), [](Rid, void* user) {
        static_cast<App*>(user)->submit_composer();
    }, this);
    Rtext_input_set_changed_callback(id("remote.search"), [](Rid, const char*, void* user) {
        static_cast<App*>(user)->remote_render_threads();
    }, this);
    // The search glyph sits over the field's start (main.xml); the text begins after it.
    Rtext_input_set_leading_inset(id("navigation.search"), 22.0f);
    Rtext_input_set_changed_callback(id("settings.search"), [](Rid, const char*, void* user) {
        static_cast<App*>(user)->filter_settings();
    }, this);
    Rtext_input_set_changed_callback(id("navigation.search"), [](Rid, const char*, void* user) {
        static_cast<App*>(user)->refresh_lists();
    }, this);
    // The field's OnChanged action alone did not filter the note list as you type.
    Rtext_input_set_changed_callback(id("notes.search"), [](Rid, const char*, void* user) {
        static_cast<App*>(user)->refresh_lists();
    }, this);
    Rtext_input_set_changed_callback(id("palette.search"), [](Rid, const char*, void* user) {
        static_cast<App*>(user)->palette_changed();
    }, this);
    Rtext_input_set_committed_callback(id("palette.search"), [](Rid, const char*, void* user) {
        static_cast<App*>(user)->open_palette_result();
    }, this);
    Rtext_input_set_changed_callback(id("recall.search"), [](Rid, const char*, void* user) {
        static_cast<App*>(user)->refresh_recall();
    }, this);
    Rtext_input_set_committed_callback(id("recall.search"), [](Rid, const char*, void* user) {
        static_cast<App*>(user)->use_recall();
    }, this);
    // The Tesseract prompt grows with its text (wrapped rows included) up to 220px, then scrolls.
    Rtext_editor_set_changed_callback(id("tesseract.composer"), [](Rid editor, void* user) {
        auto& app = *static_cast<App*>(user);
        app.refresh_mention_chips(editor);
        Rwidget_set_size(editor, -1.0f, composer_editor_height(editor, 220.0f));
        app.offer_files_after_at(editor);
        Rwindow_request_redraw(app.window_);
    }, this);
    Rtext_editor_set_changed_callback(id("composer"), [](Rid, void* user) {
        static_cast<App*>(user)->composer_changed();
    }, this);
    {
        // Prompts are plain text except for bracketed tokens such as [Image #1], which take the
        // editor's annotation colour so a pasted image reads as one unit in the sentence.
        RLanguageDesc prompt{};
        prompt.name = "Stellar prompt";
        prompt.annotation = "[";
        // (an id or a version in a sentence is words, not numbers to colour: "e8def15d-c21e-43ba-…")
        prompt.flags = R_LANGUAGE_PLAIN_NUMBERS;
        Rlanguage_register(&prompt);
        // A language switches an editor to the fixed-width font; prompts stay in the interface font.
        const auto font = Rfont_is_valid(Rtheme_get_font()) ? Rtheme_get_font() : Rfont_get_default();
        for (const char* name : {"composer", "tesseract.composer"}) {
            Rtext_editor_set_language(id(name), "Stellar prompt");
            Rtext_editor_set_font(id(name), font, 0.0f);
        }
    }
    {
        // The toolkit has no YAML. This one colours comments, quoted text, true/false/null and the
        // keys a workflow file uses; .yaml and .yml files opened from Files get it as well.
        RLanguageDesc yaml{};
        yaml.name = "YAML";
        yaml.extensions = "yaml;yml";
        yaml.keywords = "version name description defaults concurrency inputs steps id type agent harness model effort mode "
                        "isolation needs position prompt required default retries timeout_seconds "
                        "trigger expression timezone enabled overlap missed_runs";
        yaml.types = "kimi claude string number boolean";
        yaml.constants = "true false null yes no on off";
        yaml.line_comment = "#";
        yaml.string_quotes = "\"'";
        Rlanguage_register(&yaml);
        Rtext_editor_set_language(id("endurance.yaml"), "YAML");
    }
    Rtext_editor_set_completion_callback(id("composer"), [](Rid, const char* prefix, void* user) {
        static_cast<App*>(user)->complete_composer(prefix);
    }, this);
    // The @ and / lists open above the whole composer, like its pickers, never over the prompt.
    Rtext_editor_set_completion_clear_of(id("composer"), id("composer.shell"));
    Rtext_editor_set_completion_icon_tint(id("composer"), R_TRUE);   // its icons are one-colour glyphs
    Rtext_editor_set_changed_callback(id("code.editor"), [](Rid, void* user) {
        static_cast<App*>(user)->code_modified();
    }, this);
    Rtext_editor_set_completion_callback(id("agent.editor"), [](Rid, const char* prefix, void* user) {
        static_cast<App*>(user)->complete_agent(prefix);
    }, this);
    Rtext_editor_set_changed_callback(id("agent.editor"), [](Rid, void* user) {
        static_cast<App*>(user)->agent_modified();
    }, this);
    Rtext_editor_set_changed_callback(id("note.editor"), [](Rid, void* user) {
        static_cast<App*>(user)->note_modified();
    }, this);
    Rtext_editor_set_live_markdown(id("note.editor"), R_TRUE);
    Rtab_view_set_changed_callback(id("wiki.tabs"), tab_changed, this);
    setup_keyboard();
    Rwidget_set_event_callback(id("composer"), [](Rid editor, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type == R_EVENT_FOCUS_GAINED || event->type == R_EVENT_FOCUS_LOST) app.update_composer_focus();
        if (app.composer_tab_key(editor, event)) return R_TRUE;
        if (app.mention_chip_key(editor, event)) return R_TRUE;
        if (event->type == R_EVENT_KEY_DOWN && (event->key == R_KEY_ENTER || event->key == R_KEY_KP_ENTER) &&
            !(event->modifiers & R_MOD_SHIFT)) {
            app.start_run((event->modifiers & R_MOD_ALT) != 0);
            return R_TRUE;
        }
        return R_FALSE;
    }, this);
    Rwidget_set_event_callback(id("palette.search"), [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type == R_EVENT_FOCUS_GAINED || event->type == R_EVENT_FOCUS_LOST) {
            app.update_palette_placeholder();
            return R_FALSE;
        }
        if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
        if (event->key == R_KEY_ESCAPE) {
            app.close_palette();
            return R_TRUE;
        }
        if (app.palette_mode_ == PaletteMode::Spaces && app.spaces_key(event)) return R_TRUE;
        if ((event->key == R_KEY_DOWN || event->key == R_KEY_UP) && !app.palette_entries_.empty()) {
            app.move_palette_selection(event->key == R_KEY_DOWN ? 1 : -1);
            return R_TRUE;
        }
        return R_FALSE;
    }, this);
    Rwidget_set_event_callback(id("recall.search"), [](Rid, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        if (event->type == R_EVENT_FOCUS_GAINED || event->type == R_EVENT_FOCUS_LOST) {
            app.update_recall_placeholder();
            return R_FALSE;
        }
        if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
        if (event->key == R_KEY_ESCAPE) {
            app.close_recall();
            return R_TRUE;
        }
        if (event->key == R_KEY_DOWN && !app.recall_result_rows_.empty()) {
            app.set_recall_selection(0);
            Rwidget_focus(app.recall_result_rows_.front());
            return R_TRUE;
        }
        return R_FALSE;
    }, this);
    Rwidget_set_event_callback(id("proposal.diff"), [](Rid, const REvent* event, void* user) -> int {
        if (event->type == R_EVENT_KEY_DOWN && (event->key == R_KEY_ENTER || event->key == R_KEY_KP_ENTER) &&
            (event->modifiers & R_MOD_CTRL) && (event->modifiers & R_MOD_SHIFT)) {
            static_cast<App*>(user)->accept_proposal();
            return R_TRUE;
        }
        return R_FALSE;
    }, this);
    Rlabel_set_link_callback(id("note.preview"), wiki_link, this);
    Rlabel_set_link_callback(id("code.preview"), code_preview_link, this);
    Rlabel_set_selectable(id("code.preview"), R_TRUE);   // what is selected goes to the chat by file and lines
    Rlabel_set_code_copy(id("code.preview"), R_TRUE);  // and each block of code has its Copy
    update_context_summary();
    start_updates();
    Rset_frame_callback(frame, this);

    try {
        workspace_.initialize();
        refresh_workspace();
        // (the saved prompts of the first workspace were read before its store was known: read again, from it)
        recall_store_ = RecallStore(workspace_.root(), workspace_store());
        seed_recall();
        tell_moved_folders();
        load_endurance();
        tesseract_.open(workspace_.root() / ".stellar" / "tesseract.json");
        load_canvas_pages();
        refresh_tesseract_chrome();
        apply_profile();
        // Tabs from the last session come back beside the workspace this launch asked for.
        if (session_.open(workspace_.root()) < 0) {
            session_.close(0);
            session_.open(workspace_.root());
        }
        save_session();
        refresh_workspace_tabs();
        reset_session();
        if (demo_) load_demo();
        else {
            if (const auto* latest = thread_store_.latest()) open_thread(latest->id);
            open_agent(0);
            const auto home = std::find_if(notes_.begin(), notes_.end(), [](const auto& note) {
                return note.title == "Home";
            });
            open_note(home == notes_.end() ? 0 : static_cast<int>(home - notes_.begin()));
            recover();
            set_status(workspace_summary());
        }
        load_encore();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Cannot open workspace: %s\n", error.what());
        set_status(error.what());
        Rmessage_box(window_, "Cannot open workspace", error.what(), R_MESSAGE_OK);
        return false;
    }

    Rwindow_set_title(window_, ("Stellar — " + workspace_.name()).c_str());
    Rwindow_show(window_);
    // The opening plays on every launch: a fall of five seconds, met on its way by things from the
    // work here (the workspace, its branch, the chats last talked in).
    {
        std::vector<std::string> memories;
        memories.push_back(workspace_.name());
        for (const auto& thread : thread_store_.threads()) {
            if (memories.size() >= 7) break;
            if (thread.archived || thread.title.empty() || thread.title.size() > 48) continue;
            memories.push_back(workspace_.name() + " · " + thread.title);
        }
        memories.push_back(counted(agents_.size(), "agent"));
        splash_.begin(std::move(memories));
        for (const char* name : {"splash.sound.row", "splash.skip"}) Rwidget_set_visibility(id(name), R_VISIBLE);
    }
    if (splash_.drawable()) Rwidget_focus(id("splash.skip"));
    else dismiss_splash();
    return true;
}

// The status bar is one line: a Git or tool error can carry several, and each used to add a row to the bar.
void App::set_status(const std::string& text, const char* action) {
    std::string line;
    bool gap = false;
    for (const char c : text) {
        if (c == '\n' || c == '\r' || c == '\t') { gap = !line.empty(); continue; }
        if (gap) { line += " · "; gap = false; }
        line += c;
    }
    const auto status = id("status");
    status_action_ = action ? action : "";
    // A note that leads somewhere ends in what to do ("… · open it"): those last words become a small
    // button in the accent beside the note, so the way on looks like a control and the note stays muted.
    std::string go;
    if (!status_action_.empty()) {
        const auto cut = line.rfind(" · ");
        if (cut != std::string::npos) go = line.substr(cut + std::string(" · ").size()), line.erase(cut);
        if (go.empty()) go = "Open";
        go[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(go[0])));
    }
    Rlabel_set_text(status, line.c_str());
    Rwidget_clear_color(status, R_COLOR_TEXT);
    Rwidget_set_class(status, "muted");
    Rwidget_set_tooltip(status, status_action_.empty() ? "" : go.c_str());
    const auto button = id("status.go");
    Rbutton_set_text(button, go.c_str());
    Rwidget_set_accessible_name(button, go.c_str());
    Rwidget_set_color_role(button, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    Rwidget_set_visibility(button, go.empty() ? R_COLLAPSED : R_VISIBLE);
    // Failures stay put; anything else is a passing note.
    auto lowered = line;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    status_sticky_ = !status_action_.empty() || lowered.find("fail") != std::string::npos || lowered.find("error") != std::string::npos ||
        lowered.find("could not") != std::string::npos || lowered.find("couldn't") != std::string::npos ||
        lowered.find("cannot") != std::string::npos || lowered.find("not found") != std::string::npos;
    if (Rtimer_is_valid(status_timer_)) Rtimer_destroy(status_timer_);
    status_timer_ = R_INVALID_ID;
    if (line.empty() || status_sticky_) return;
    status_timer_ = Rtimer_create(8.0, R_TRUE, [](Rid, void* user) { static_cast<App*>(user)->expire_status(); }, this);
}

// Called every 8 s while a passing note shows: it goes once the window has been active to see it.
void App::expire_status() {
    if (!Rwindow_is_valid(window_) || !Rwindow_is_active(window_)) return;
    if (Rtimer_is_valid(status_timer_)) Rtimer_destroy(status_timer_);
    status_timer_ = R_INVALID_ID;
    Rlabel_set_text(id("status"), "");
    Rwidget_set_visibility(id("status.go"), R_COLLAPSED);
}

void App::announce_watchdog_reports(bool restarted) {
    if (restarted) dismiss_splash();   // straight back to the work that was interrupted
    const auto marker = watchdog::report_folder() / "last-announced";
    std::error_code error;
    auto since = std::filesystem::file_time_type::min();
    if (std::filesystem::exists(marker, error)) since = std::filesystem::last_write_time(marker, error);
    const auto report = watchdog::newest_report_since(since);
    if (report.empty()) {
        if (restarted) set_status("Stellar restarted itself · the graphics driver had stopped answering");
        return;
    }
    try {
        write_file(marker, report.string() + "\n");
    } catch (const std::exception&) {
        // Announcing the same report again next launch is harmless.
    }
    if (restarted) {
        notify_event("Stellar · Restarted itself",
                     "The graphics driver stopped answering, which can happen after the computer sleeps. Tabs and drafts are back; "
                     "agents that were working were stopped. Open this alert to read the report.", true, "watchdog", "watchdog", report.string());
        set_status("Stellar restarted itself · the graphics driver had stopped answering");
        return;
    }
    const bool memory = report.filename().string().find("-memory") != std::string::npos;
    notify_event(memory ? "Stellar · Memory ran away last session" : "Stellar · Froze last session",
                 "The watchdog saved the UI thread's backtrace and the last actions to " + report.string() +
                 ". Open this alert to read it.", true, "watchdog", "watchdog", report.string());
    set_status(std::string(memory ? "Last session used too much memory" : "Last session froze") +
               " · report saved in Alerts");
}

// Draws a label in the theme's Danger colour, or gives it back the colour of its class.
void App::set_label_danger(Rid label, bool danger) {
    if (!Rwidget_is_valid(label)) return;
    if (!danger) {
        Rwidget_clear_color(label, R_COLOR_TEXT);
        return;
    }
    Rwidget_set_color_role(label, R_COLOR_TEXT, R_COLOR_DANGER, 1.0f);
}

// Enables or disables the main action of a view. A disabled Primary button is still filled with
// the accent and reads as available, so it is drawn in the Default style until it can work.
void App::set_action_enabled(const char* name, bool enabled) {
    const auto button = id(name);
    Rbutton_set_style(button, enabled ? R_BUTTON_PRIMARY : R_BUTTON_DEFAULT);
    Rwidget_set_enabled(button, enabled ? R_TRUE : R_FALSE);
}

namespace {

// A message heading or run state that reports a failure: "RUN ERROR", "START ERROR", "ERROR".
// "RUN ERROR", "KNOWLEDGE ERROR", "Run error": a role or state that names a failure, in any case.
bool error_role(const char* role) {
    std::string text = role ? role : "";
    if (text.size() < 5) return false;
    text = text.substr(text.size() - 5);
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return text == "ERROR";
}

} // namespace

// The header and the Activity card show the same lead state; this is their only writer.
void App::set_run_state(const char* state) {
    // The run's moments: it leaves, it lands, or it fails (src/ui/moments.cpp).
    const bool was_running = run_state_ == "RUNNING" || run_state_ == "DEMO · ACTIVE";
    const std::string_view next = state;
    if (!was_running && next == "RUNNING") play_moment(Moment::Launch);
    else if (was_running && next == "COMPLETE") {
        play_moment(Moment::Landing);
        start_count_up();
        // The chat's row says "landed" for a few seconds, then its age again.
        landed_thread_ = current_thread_id_;
        landed_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        if (!thread_messages_.empty() && !thread_messages_.back().user && asks_question(thread_messages_.back().text)) light_waits();
        Rtimer_create(5.2, R_FALSE, [](Rid, void* user) { static_cast<App*>(user)->threads_dirty_ = true; }, this);
    }
    else if (was_running && (next == "ERROR" || next == "STOPPED")) play_moment(Moment::Failure);
    if (was_running && (next == "COMPLETE" || next == "ERROR")) play_cue(next == "ERROR");
    run_state_ = state;
    set_label_danger(id("run.state"), error_role(state));
    static const std::pair<const char*, const char*> lead_states[] = {
        {"READY", "Ready"}, {"RUNNING", "Running"}, {"COMPLETE", "Complete"}, {"ERROR", "Failed"},
        {"STOPPED", "Stopped"}, {"KNOWLEDGE REVIEW", "Reviewing knowledge"}, {"KNOWLEDGE ERROR", "Knowledge review failed"},
        {"DEMO · ACTIVE", "Running · demo"}
    };
    const char* lead = state;
    for (const auto& [header, label] : lead_states) {
        if (std::strcmp(header, state) == 0) lead = label;
    }
    Rlabel_set_text(id("activity.lead"), lead);
    Rlabel_set_text(id("run.state"), lead);  // the header says it in words, as Activity does
    refresh_threads();
}

std::string App::workspace_summary() const {
    const auto repositories = repositories_.size();
    return "Workspace ready · " + std::to_string(repositories) + (repositories == 1 ? " repository · " : " repositories · ") +
        counted(agents_.size(), "agent");
}

void App::play_opening_score() {
    // (begun a little into the score, so that its first swell breaks as the horizon is crossed)
    if (opening_sound_ && splash_.active()) opening_audio_.play(0.38, 0.3);
}

void App::dismiss_splash() {
    const bool finished = splash_.finished();
    splash_.dismiss();
    opening_audio_.stop(finished ? 2.6 : 0.65);   // (a fall that ran to its end lets the score ring on over the interface)
    Rwidget_set_opacity(id("splash.container"), 1.0f);
    Rwidget_set_visibility(id("splash.container"), R_COLLAPSED);
    Rwidget_focus(id("composer"));
}

void App::toggle_splash_sound() {
    opening_sound_ = !opening_sound_;
    if (opening_sound_) play_opening_score();
    else opening_audio_.stop();
    update_splash_sound_control();
    save_profile();
}

void App::update_splash_sound_control() {
    const bool audible = opening_sound_ && opening_audio_.available();
    Rwidget_set_visibility(id("splash.sound.on"), audible ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("splash.sound.off"), audible ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_enabled(id("splash.sound"), opening_audio_.available());
    const char* action = audible ? "Mute original score" : "Play original score";
    Rwidget_set_tooltip(id("splash.sound"), action);
    Rwidget_set_accessible_name(id("splash.sound"), action);
    Rlabel_set_text(id("splash.sound.title"), opening_audio_.available()
        ? "Do Not Go Gentle · Original score" : "Original score unavailable");
}

namespace {

// Times the steps of opening a workspace. A switch that takes longer than a moment is written to
// $XDG_STATE_HOME/stellar/slow-switch.log with each step's cost, so a stall can be traced afterwards.
struct SwitchClock {
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now(), last = start;
    std::string steps;
    void step(const char* name) {
        const auto now = std::chrono::steady_clock::now();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count();
        if (ms >= 5 || std::getenv("STELLAR_IDE_SWITCH_LOG")) steps += std::string(" ") + name + "=" + std::to_string(ms) + "ms";
        last = now;
    }
    void finish(const std::filesystem::path& root) {
        const auto total = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        // STELLAR_IDE_SWITCH_LOG=1 writes every switch to stderr, whatever it took.
        if (const char* always = std::getenv("STELLAR_IDE_SWITCH_LOG"); always && *always)
            std::fprintf(stderr, "switch %s total=%lldms%s\n", root.string().c_str(), static_cast<long long>(total), steps.c_str());
        if (total < 250) return;
        const char* state = std::getenv("XDG_STATE_HOME");
        const char* home = std::getenv("HOME");
        if ((!state || !*state) && !home) return;
        const auto directory = (state && *state ? std::filesystem::path(state) : std::filesystem::path(home) / ".local" / "state") / "stellar";
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        std::ofstream log(directory / "slow-switch.log", std::ios::app);
        log << std::time(nullptr) << " " << root.string() << " total=" << total << "ms" << steps << "\n";
    }
};
SwitchClock* switch_clock = nullptr;
void switch_step(const char* name) { if (switch_clock) switch_clock->step(name); }

} // namespace

void App::refresh_workspace() {
    take_undo(false);   // what it would bring back belongs to the workspace left behind
    repositories_ = workspace_.repositories();
    switch_step("repositories");
    agents_ = workspace_.agents();
    notes_ = workspace_.wiki_notes();
    switch_step("agents+notes");
    workspace_tabs_dirty_ = true;
    file_tree_expanded_.clear();
    rebuild_file_tree();
    switch_step("file-tree");
    thread_store_ = ThreadStore(workspace_.root());
    thread_store_.load();
    switch_step("threads");
    checkpoint_store_ = CheckpointStore(workspace_.root());
    checkpoint_store_.load();
    switch_step("checkpoints");
    recovery_store_ = RecoveryStore(workspace_.root());
    notification_store_ = NotificationStore(workspace_.root(), workspace_store());
    notification_store_.load();
    refresh_notifications();
    refresh_threads();
    switch_step("notifications+thread-list");
    refresh_checkpoint_history();
    switch_step("checkpoint-history");
    refresh_composer_index();
    switch_step("file-index-start");
    refresh_lists();
    switch_step("lists");
    refresh_knowledge();
    switch_step("knowledge");
    refresh_missions();
    switch_step("missions");
}

// Starts indexing the workspace's files in the background; the old index answers until it is ready.
void App::refresh_composer_index() {
    const auto root = workspace_.root();
    // A walk still running for an earlier request finishes on its own thread and is discarded.
    // A detached thread, not std::async: replacing an async future would wait for the old walk.
    std::packaged_task<ComposerIndex()> task([root] {
        ComposerIndex index;
        index.set_workspace(root);
        index.refresh();
        return index;
    });
    composer_index_pending_ = task.get_future();
    std::thread(std::move(task)).detach();
}

// A message that starts with a skill the agent cannot take as a command of its own: Claude Code's
// skills, and Stellar's insignia with any harness. It goes as a task, told which skill to use.
bool App::skill_task(const std::string& prompt) {
    finish_composer_index(true);
    for (const auto& [name, file] : composer_index_.asked_skills(prompt)) {
        if (harness_like_claude(run_harness_) || composer_index_.is_insignia(name)) return true;
    }
    return false;
}

void App::finish_composer_index(bool wait) {
    if (!composer_index_pending_.valid()) return;
    if (!wait && composer_index_pending_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    composer_index_ = composer_index_pending_.get();
    refresh_insignia();   // (the new index knows nothing of them yet)
    // Mentions typed (or restored with a draft) before the index was ready now resolve: show them.
    update_context_summary();
}

// A skill's line in the / menu: its description, then what it takes ("critique · polish · audit…"),
// which the highlighted row shows whole, and the tag Skill.
std::string App::skill_detail(const std::string& skill, const std::string& description) const {
    auto name = skill.rfind("skill:", 0) == 0 ? skill.substr(6) : skill;
    std::string takes, hint;
    int shown = 0;
    if (composer_index_.has_skill(name)) for (const auto& argument : composer_index_.skill_arguments(name)) {
        if (argument.name.empty()) { hint = argument.takes; continue; }   // (argument-hint: in its frontmatter)
        if (shown == 4) { takes += "…"; break; }
        takes += (shown++ ? " · " : "") + argument.name;
    }
    if (takes.empty()) takes = hint;
    return description + (takes.empty() ? std::string() : (description.empty() ? "Takes " : " · takes ") + takes) + "\tSkill";
}

void App::complete_composer(const char* prefix, Rid editor) {
    // @ file mentions work with every harness and in every composer; / skills and commands exist
    // only in the chat composer, for Kimi Code.
    if (!Rwidget_is_valid(editor)) editor = id("composer");
    int line_number = 0;
    int column = 0;
    Rtext_editor_get_cursor(editor, &line_number, &column);
    const char* content = Rtext_editor_get_line(editor, line_number);
    if (!content) return;
    const std::string line = content;
    const std::string query = prefix ? prefix : "";
    const int start = column - static_cast<int>(query.size());
    if (start < 0 || start > static_cast<int>(line.size())) return;

    const auto at = line.rfind('@', static_cast<size_t>(start));
    if (at != std::string::npos) {
        const auto token = line.substr(at + 1, static_cast<size_t>(start) - at - 1);
        if (token.find_first_of(" \t") == std::string::npos) {
            const auto slash = token.rfind('/');
            const auto directory = slash == std::string::npos ? "" : token.substr(0, slash + 1);
            const auto expected = static_cast<int>(at + 1 + directory.size());
            if (expected == start) {
                // In solo, @ as the first thing of a chat's first message names the folder it works in:
                // the folders come first, by any part of their name, and the files after them.
                if (at == 0 && line_number == 0 && directory.empty() && solo_offers_folders(editor)) {
                    const auto lower = [](std::string text) { for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return text; };
                    for (const auto& folder : solo_folders()) {
                        const auto name = std::filesystem::path(folder).filename().string();
                        if (lower(name).find(lower(query)) == std::string::npos) continue;
                        Rtext_editor_add_completion_icon(editor, name.c_str(), ("This chat works in " + folder).c_str(), (name + " ").c_str(), file_type_icon(name, true));   // (with the space the task is written after, which also closes the list)
                    }
                }
                for (const auto& item : composer_index_.files(directory, query)) {
                    const bool folder = !item.text.empty() && item.text.back() == '/';
                    Rtext_editor_add_completion_icon(editor, item.text.c_str(), item.detail.c_str(), nullptr,
                        file_type_icon(folder ? item.text.substr(0, item.text.size() - 1) : item.text, folder));
                }
                return;
            }
        }
    }

    const bool kimi = harness_ == Harness::KimiCode, claude = harness_like_claude(harness_);   // (both take a skill as /name)
    // Nebula's own skills, in their place and in the chat of a game: "/sprite " then draw, animate, fix…; "/score " then compose, loop, mix…
    // (the Stage's line to direct the studio offers what Chat's does)
    const bool chat_like = editor == id("composer") || editor == id("stage.prompt") || editor == id("place.prompt");
    if (project_store_.game && (chat_like || editor == id("sprite.prompt")) && line.rfind("/sprite ", 0) == 0 && start == 8) {
        for (const auto& command : sprite_commands()) {
            if (std::string(command.name).rfind(query, 0) != 0) continue;
            if (command.name == query && static_cast<size_t>(column) == line.size()) return;   // written whole
            const auto detail = (*command.takes ? "[" + std::string(command.takes) + "] · " : std::string()) + command.summary;
            Rtext_editor_add_completion(editor, command.name, detail.c_str());
        }
        return;
    }
    if (project_store_.game && (chat_like || editor == id("score.prompt")) && line.rfind("/score ", 0) == 0 && start == 7) {
        for (const auto& command : score_commands()) {
            if (std::string(command.name).rfind(query, 0) != 0) continue;
            if (command.name == query && static_cast<size_t>(column) == line.size()) return;   // written whole
            const auto detail = (*command.takes ? "[" + std::string(command.takes) + "] · " : std::string()) + command.summary;
            Rtext_editor_add_completion(editor, command.name, detail.c_str());
        }
        return;
    }
    if (editor == id("sprite.prompt") || editor == id("score.prompt")) {
        // After "/": the place's own skill first, then the workspace's other skills.
        if (start != 1 || line[0] != '/') return;
        const bool score = editor == id("score.prompt");
        const std::string own = score ? "score" : "sprite";
        if (own.rfind(query, 0) == 0 && line != "/" + own)
            Rtext_editor_add_completion_icon(editor, own.c_str(), score ? "Music and sound inside the audio lock\tSkill" : "Draw and animate sprites inside the style lock\tSkill", nullptr, icon_texture(score ? "music" : "sprite"));
        if (kimi || claude) for (const auto& item : composer_index_.skills(query, false, claude)) {
            if (item.text == own) continue;
            Rtext_editor_add_completion_icon(editor, item.text.c_str(), skill_detail(item.text, item.detail).c_str(), nullptr, skill_icon(item.text));
        }
        return;
    }
    if (!chat_like) return;
    // Stellar's own commands come first, with every harness: Stellar does them, not the agent.
    // A studio command can be named in the middle of a sentence ("ease the gap, then /playtest"): the
    // crew reads it there. Stellar's own commands are done by Stellar, so they are offered at the start only.
    const bool later = project_store_.game && start > 1 && line[static_cast<size_t>(start) - 1] == '/' &&
        std::isspace(static_cast<unsigned char>(line[static_cast<size_t>(start) - 2]));
    if (later) {
        if (find_studio_command(query)) return;   // written whole
        for (const auto& command : studio_commands()) {
            if (std::string(command.name).rfind(query, 0) != 0) continue;
            const auto detail = std::string(command.summary) + "\t" + studio_role(command.role)->title;
            Rtext_editor_add_completion_icon(editor, command.name, detail.c_str(), nullptr, icon_texture(command_icon(command.name)));
        }
    }
    if (start == 1 && line[0] == '/') {
        // A command written whole is complete: nothing is offered, so the list closes and Enter does it.
        if ((find_command(query) || (project_store_.game && find_studio_command(query))) && line.size() == query.size() + 1) return;
        // A game's space leads with its studio's commands (Nebula), then Stellar's own.
        if (project_store_.game) for (const auto& command : studio_commands()) {
            if (std::string(command.name).rfind(query, 0) != 0) continue;
            // (who does it is the row's tag, so the summary is what a long row cuts, and the highlighted row shows whole)
            const auto detail = std::string(command.summary) + "\t" + studio_role(command.role)->title;
            Rtext_editor_add_completion_icon(editor, command.name, detail.c_str(), nullptr, icon_texture(command_icon(command.name)));
        }
        for (const auto& command : stellar_commands()) {
            if (std::string(command.name).rfind(query, 0) != 0) continue;
            // /task still works, as /worktree with a task: one row says both
            if (std::string_view(command.name) == "task" && query != "task") continue;
            const auto detail = std::string(command.summary) + "\t" + command_kind_words(command.kind);
            Rtext_editor_add_completion_icon(editor, command.name, detail.c_str(), nullptr, icon_texture(command_icon(command.name)));
        }
    }
    if (!kimi && !claude) return;
    // The word after a skill: what that skill takes ("/impeccable critique"), from its SKILL.md.
    if (line.size() > 2 && line[0] == '/') {
        const auto space = line.find(' ');
        if (space != std::string::npos && start == static_cast<int>(space) + 1) {
            auto name = line.substr(1, space - 1);
            if (name.rfind("skill:", 0) == 0) name = name.substr(6);
            const auto arguments = composer_index_.has_skill(name) ? composer_index_.skill_arguments(name) : std::vector<ComposerIndex::SkillArgument>{};
            for (const auto& argument : arguments) {
                if (argument.name.empty() || argument.name.rfind(query, 0) != 0) continue;
                if (argument.name == query && static_cast<size_t>(column) == line.size()) return;  // written whole
                const auto detail = (argument.takes.empty() ? "" : argument.takes + " · ") + argument.detail;
                Rtext_editor_add_completion(editor, argument.name.c_str(), detail.c_str());
            }
            if (!arguments.empty()) return;
        }
    }
    const auto colon = start - 1;
    const bool namespaced = colon >= 6 && line[colon] == ':' && line.compare(static_cast<size_t>(colon - 6), 6, "/skill") == 0 &&
        (colon == 6 || std::isspace(static_cast<unsigned char>(line[colon - 7])));
    const bool shorthand = start > 0 && line[start - 1] == '/' &&
        (start == 1 || std::isspace(static_cast<unsigned char>(line[start - 2])));
    if (!namespaced && !shorthand) return;
    for (const auto& item : composer_index_.skills(query, namespaced, claude)) {
        Rtext_editor_add_completion_icon(editor, item.text.c_str(), skill_detail(item.text, item.detail).c_str(), nullptr, skill_icon(item.text));
    }
    if (!namespaced && kimi) {
        for (const auto& command : system_commands()) {
            if (command.text.rfind(query, 0) == 0) {
                Rtext_editor_add_completion_icon(editor, command.text.c_str(), command.detail.c_str(), nullptr, icon_texture("command"));
            }
        }
    }
}

bool App::composer_token_complete() const {
    const auto editor = id("composer");
    int line_number = 0;
    int column = 0;
    Rtext_editor_get_cursor(editor, &line_number, &column);
    const char* content = Rtext_editor_get_line(editor, line_number);
    if (!content) return false;
    const std::string before = std::string(content).substr(0, static_cast<size_t>(column));
    const auto space = before.find_last_of(" \t");
    const auto token = before.substr(space == std::string::npos ? 0 : space + 1);
    if (token.rfind("@", 0) == 0) return composer_index_.has_file(token.substr(1));
    if (token.rfind("/skill:", 0) == 0) return composer_index_.has_skill(token.substr(7));
    if (token.rfind("/", 0) == 0) {
        const auto name = token.substr(1);
        return composer_index_.has_skill(name) || is_system_command(name) || find_command(name);
    }
    return false;
}

// Rows the text occupies once wrapped to the editor's width, not just its newline-separated lines,
// so a long paragraph grows the box too.
int wrapped_rows(Rid editor) {
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
    Rwidget_get_rect(editor, &x, &y, &width, &height);
    const float available = std::max(60.0f, width - 16.0f);
    const float size = Rwidget_get_metric(editor, R_METRIC_FONT_SIZE);
    int rows = 0;
    for (int line = 0; line < Rtext_editor_get_line_count(editor); ++line) {
        const char* text = Rtext_editor_get_line(editor, line);
        float text_width = 0.0f, text_height = 0.0f;
        if (text && *text) Rfont_measure_text(Rfont_get_default(), size > 0.0f ? size : 13.0f, text, &text_width, &text_height);
        rows += std::max(1, static_cast<int>(std::ceil(text_width / available)));
    }
    return std::max(rows, 1);
}

float composer_editor_height(Rid editor, float maximum) {
    return std::clamp(22.0f + 22.0f * static_cast<float>(wrapped_rows(editor)), 44.0f, maximum);
}

void App::composer_changed() {
    refresh_mention_chips(id("composer"));
    Rwidget_set_size(id("composer"), -1.0f, composer_editor_height(id("composer")));
    update_context_summary();
    schedule_recovery_save();
    if (composer_token_complete()) {
        composer_completion_pending_ = false;
        Rwindow_close_popups(window_);
    } else {
        composer_completion_pending_ = true;
    }
}

void App::update_context_summary() {
    const auto attachments = composer_index_.mention_details(Rtext_editor_get_text(id("composer")));
    Rwidget_set_visibility(id("context.bar"), attachments.empty() ? R_COLLAPSED : R_VISIBLE);
    std::vector<std::string> paths;
    std::uintmax_t total = 0;
    for (const auto& attachment : attachments) {
        paths.push_back(std::filesystem::relative(attachment.path, workspace_.root()).generic_string());
        total += attachment.tokens;
    }
    Rlabel_set_text(id("context.summary"), attachments.empty() ? "" : ("~" + std::to_string(total) + " tokens").c_str());
    {
        std::string files;
        for (size_t i = 0; i < paths.size(); ++i) files += (i ? "\n" : "") + paths[i] + " · ~" + std::to_string(attachments[i].tokens) + " tokens";
        Rwidget_set_tooltip(id("context.summary"), files.c_str());
    }
    Rwidget_set_visibility(id("context.clear"), attachments.size() > 1 ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_enabled(id("context.compact"), thread_messages_.size() > 4);
    // This runs on every keystroke: the chips are only built again when the files change.
    if (paths == context_attachment_paths_) return;
    context_attachment_paths_ = paths;
    const auto chips = id("context.chips");
    Rwidget_clear_children(chips);
    for (size_t i = 0; i < attachments.size(); ++i) {
        const auto& relative = paths[i];
        const auto name = std::filesystem::path(relative).filename().string();
        const auto chip = Rwidget_add_child(chips, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_class(chip, "section-header");
        Rborder_set_padding(chip, 10.0f, 2.0f, 4.0f, 2.0f);
        Rborder_set_corner_radius(chip, 8.0f, 8.0f, 8.0f, 8.0f);
        Rborder_set_outline(chip, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        Rslot_set_valign(chip, R_VALIGN_CENTER);
        Rwidget_set_tooltip(chip, (relative + " · ~" + std::to_string(attachments[i].tokens) + " tokens").c_str());
        const auto row = Rwidget_add_child(chip, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 2.0f);
        const auto label = Rwidget_add_child(row, Rlabel_create(name.c_str()));
        Rlabel_set_text_size(label, 12);
        Rslot_set_valign(label, R_VALIGN_CENTER);
        const auto remove = Rwidget_add_child(row, controls::button("", controls::Button::Glyph));
        Rwidget_set_opacity(remove, 0.7f);
        Rslot_set_valign(remove, R_VALIGN_CENTER);
        {
            // The × is the project's close glyph, tinted like the text and as quiet as the chevrons.
            const auto cross = Rwidget_add_child(remove, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(cross, 10.0f, 10.0f);
            Rimage_set_tint_text(cross, R_TRUE);
            Rwidget_set_hit_testable(cross, R_FALSE);
            Rwidget_set_accessible_hidden(cross, R_TRUE);
            Rslot_set_halign(cross, R_HALIGN_CENTER);
            Rslot_set_valign(cross, R_VALIGN_CENTER);
            if (const auto texture = icon_texture("close"); texture != R_INVALID_ID) Rimage_set_texture(cross, texture);
        }
        Rwidget_set_tooltip(remove, ("Take " + name + " out of this prompt").c_str());
        Rwidget_set_accessible_name(remove, ("Remove " + relative).c_str());
        Rwidget_set_user_handle(remove, reinterpret_cast<void*>(static_cast<std::uintptr_t>(i)));
        Rbutton_set_clicked_callback(remove, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            if (at < app.context_attachment_paths_.size()) app.remove_context_file(std::string(app.context_attachment_paths_[at]));
        }, this);
    }
}

// Image bytes stay outside text editors and recovery JSON.
std::vector<App::ImageAttachment>& App::images_for(bool tesseract) {
    return tesseract ? tesseract_images_ : composer_images_;
}

// The pasted images whose token is in the prompt, in the order the prompt mentions them.
std::vector<App::ImageAttachment> App::sent_images(bool tesseract, const std::string& prompt) {
    std::vector<ImageAttachment> result;
    const auto& pasted = images_for(tesseract);
    if (pasted.empty()) return result;
    for (const int number : image_tokens(prompt)) {
        const auto found = std::find_if(pasted.begin(), pasted.end(), [&](const auto& image) { return image.number == number; });
        if (found != pasted.end()) result.push_back(*found);
    }
    return result;
}

void App::clear_transcript() {
    Rwidget_clear_children(id("transcript"));
    sent_pastes_.clear();
    reaction_hosts_.clear();
    clear_quote();   // a quote belongs to the chat it was taken from
    rail_entries_.clear();
    rail_dirty_ = true;
    hover_actions_.clear();
    answer_bodies_.clear();
    hide_take();
    transcript_following_ = true;
    transcript_followed_offset_ = -1.0f;
    turn_widgets_.clear();
    latest_turn_ = {};
    run_close_figures_ = run_close_failed_ = run_close_usage_ = run_close_changes_ = run_close_knowledge_ = R_INVALID_ID;
    chat_empty_ = chat_empty_spacer_ = chat_empty_after_ = chat_empty_title_ = chat_empty_line_ = chat_empty_examples_ = R_INVALID_ID;
    for (const auto texture : transcript_textures_) if (Rtexture_is_valid(texture)) Rtexture_destroy(texture);
    transcript_textures_.clear();
}

// What a chat with no messages shows: one line saying who answers and what they will do here, and
// up to three example tasks, held just above the composer by a flexible spacer. An example only
// fills the composer; nothing is sent. add_message removes it as soon as the chat has a message.
void App::show_chat_empty() {
    hide_chat_empty();
    // A talk with Automata does not open as a chat does: it is met, not asked a question about a folder.
    chat_empty_automata_ = lead_agent_ == "automata" && !solo_.solo;
    if (chat_empty_automata_) return show_automata_empty();
    // Like every empty page (DESIGN.md, "Empty states: the map"): a scene, a title at 22, one line at 14 and
    // what can be done, as one group above the middle of the room over the composer. Chat's scene is its
    // own by rule: the world of the theme on screen, turning, with its moon.
    chat_empty_spacer_ = Rwidget_add_child(id("transcript"), Rwidget_create(R_WIDGET_SPACER));
    Rslot_set_fill(chat_empty_spacer_, 0.38f);
    chat_empty_ = Rwidget_add_child(id("transcript"), Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(chat_empty_, 4);
    Rslot_set_padding(chat_empty_, 4, 0, 4, 0);
    float room_x = 0.0f, room_y = 0.0f, room_w = 0.0f, room_h = 0.0f;
    Rwidget_get_rect(id("transcript.scroll"), &room_x, &room_y, &room_w, &room_h);
    chat_empty_room_[0] = room_w;
    chat_empty_room_[1] = room_h;
    const float wide = room_w > 8.0f ? std::clamp(room_w - 24.0f, 200.0f, 500.0f) : 500.0f;
    const float radius = 58.0f;   // (refresh_chat_empty gives it the room the words and the starters leave)
    const auto planet = Rwidget_add_child(chat_empty_, Rwidget_create(R_WIDGET_CUSTOM));
    Rwidget_set_size(planet, wide, std::round(radius * 3.5f));
    Rwidget_set_hit_testable(planet, R_FALSE);
    Rwidget_set_accessible_hidden(planet, R_TRUE);
    Rslot_set_padding(planet, 0, 0, 0, 10);
    Rslot_set_halign(planet, R_HALIGN_CENTER);
    Rwidget_set_user_handle(planet, reinterpret_cast<void*>(static_cast<intptr_t>(theme_index_ + 1)));
    Rcustom_set_paint_callback(planet, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto view = app.scene_view(widget);
        const float world = height / 3.5f, x = width * 0.5f, y = height * 0.5f;
        paint_moon(widget, painter, x, y, world, view, false);
        app.theme_gallery_.paint_planet_only(widget, painter, x, y, world, view.still ? 0.0f : view.time);
        paint_moon(widget, painter, x, y, world, view, true);
    }, this);
    const auto words = [&](float size, const char* cls) {
        const auto made = Rwidget_add_child(chat_empty_, Rlabel_create(""));
        Rlabel_set_text_size(made, size);
        Rwidget_set_class(made, cls);
        Rlabel_set_wrap(made, R_TRUE);
        Rlabel_set_text_align(made, R_TEXT_ALIGN_CENTER);
        Rslot_set_halign(made, R_HALIGN_FILL);
        return made;
    };
    chat_empty_title_ = words(22.0f, "title display");
    Rlabel_set_font(chat_empty_title_, display_font());
    chat_empty_line_ = words(14.0f, "muted");
    if (first_run_) {
        // The first question a careful developer asks, answered before it is asked (first run only).
        const auto privacy = words(12.0f, "muted");
        Rlabel_set_text(privacy, "Stellar sends your words to a coding agent on this computer. Nothing leaves it unless that agent does.");
        Rslot_set_padding(privacy, 0, 4, 0, 0);
    }
    // The starters: cards in a row, which go to a second row or a column where the room is narrow. The rows are made
    // here for the room there is (refresh_chat_empty): a wrap box keeps the width it last had, so one that was narrow
    // for a moment (a pane sliding in) stayed a column in a room wide enough for a row.
    chat_empty_examples_ = Rwidget_add_child(chat_empty_, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(chat_empty_examples_, 12);
    Rslot_set_halign(chat_empty_examples_, R_HALIGN_CENTER);
    Rslot_set_padding(chat_empty_examples_, 0, 18, 0, 0);
    chat_empty_after_ = Rwidget_add_child(id("transcript"), Rwidget_create(R_WIDGET_SPACER));
    Rslot_set_fill(chat_empty_after_, 0.62f);
    refresh_chat_empty();
}

void App::hide_chat_empty() {
    if (Rwidget_is_valid(chat_empty_)) Rwidget_destroy(chat_empty_);
    if (Rwidget_is_valid(chat_empty_spacer_)) Rwidget_destroy(chat_empty_spacer_);
    if (Rwidget_is_valid(chat_empty_after_)) Rwidget_destroy(chat_empty_after_);
    if (Rwidget_is_valid(chat_empty_examples_)) Rwidget_destroy(chat_empty_examples_);   // (Automata's lights stand outside chat_empty_)
    chat_empty_ = chat_empty_spacer_ = chat_empty_after_ = chat_empty_title_ = chat_empty_line_ = chat_empty_examples_ = R_INVALID_ID;
}

// The line and the examples follow the chat's agent, the workspace and the mode: Ask and Review
// change nothing, so they neither promise a change nor suggest one.
void App::refresh_chat_empty() {
    if (!Rwidget_is_valid(chat_empty_)) return;
    if ((lead_agent_ == "automata" && !solo_.solo) != chat_empty_automata_) return show_chat_empty();   // it changed hands
    if (chat_empty_automata_) return refresh_automata_empty();
    // The planet follows the theme on screen.
    const auto planet = Rwidget_get_child(chat_empty_, 0);
    Rwidget_set_user_handle(planet, reinterpret_cast<void*>(static_cast<intptr_t>(theme_index_ + 1)));
    Rwidget_invalidate(planet);
    const auto root = workspace_.root();
    // In a Solo session the chat is asked about the folder it works in.
    const auto place = solo_.solo ? solo_.folder(current_thread_id_) : root;
    const auto workspace = solo_.solo && place == root ? std::string("the Scratch") :
        shortened(place.filename().empty() ? place.string() : place.filename().string(), 40);
    const auto* lead = lead_agent();
    const auto who = lead ? lead->name : std::string("the agent");
    std::string title, line;
    switch (run_mode_) {
    case RunMode::Build:
        title = "What should change in " + workspace + "?";
        line = who + " reads the code, makes the change, and runs the checks"
            + (lead && lead->orchestrator ? ", handing parts to other agents when that helps." : ".");
        break;
    case RunMode::Ask:
        title = "What do you want to know about " + workspace + "?";
        line = who + " reads the code and answers. Ask mode changes no files.";
        break;
    case RunMode::Review:
        title = "What should " + who + " review in " + workspace + "?";
        line = who + " reads the code and reports findings. Review mode changes no files.";
        break;
    }
    const bool start = root == SessionStore::normalize(SessionStore::start_place());
    if (start) {
        title = "Where do you want to work?";
        line = "Open a folder and an agent works in it with you. Or say what you want to make, and Stellar sets the space up.";
    }
    // A game's chat is with its studio: the question is the crew's next thing, not a change to a folder.
    if (!start && project_store_.game && run_mode_ == RunMode::Build) {
        std::string game_name = project_store_.name.empty() ? workspace : project_store_.name;
        for (auto& c : game_name) if (c == '-' || c == '_') c = ' ';
        if (!game_name.empty()) game_name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(game_name[0])));
        title = "What should the crew do next on " + game_name + "?";
        line = "The creative director reads the Studio Bible, hands each part to the crew member whose craft it is, and the game plays on the Stage.";
    }
    if (!line.empty()) line[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(line[0])));
    Rlabel_set_text(chat_empty_title_, title.c_str());
    Rlabel_set_text(chat_empty_line_, line.c_str());

    // A starter: its sign (drawn, moving under the pointer), what it is for, and the words it puts in the composer.
    struct Starter { const char *sign, *name, *words; };
    static const Starter build[] = {
        {"search", "Understand", "Explain how this workspace is organised and where its main entry points are."},
        {"annotate", "Change", "Add a test for the least-covered part of the code, then run the test suite."},
        {"keep", "Check", "Review the most recent changes and list any bugs or risks you find."},
    };
    static const Starter ask[] = {
        {"search", "Understand", "Explain how this workspace is organised and where its main entry points are."},
        {"files", "Where to touch", "Which files would I need to touch to add a new feature, and why?"},
        {"terminal", "Build and test", "How do I build this project and run its tests?"},
    };
    static const Starter review[] = {
        {"review", "Recent changes", "Review the most recent changes and list any bugs or risks you find."},
        {"watch", "Error handling", "Find error handling that is missing or swallowed, with file and line."},
        {"keep", "Missing tests", "Which parts of the code have no tests?"},
    };
    // A game's own next things, in the words of someone who plays it.
    static const Starter game[] = {
        {"gamepad", "Play it", "Play the game and tell me the one thing that would make it more fun."},
        {"watch", "The first minute", "Make the first minute clearer for someone who has never played it."},
        {"plus", "A surprise", "Add a surprise I would want to show a friend."},
    };
    static const Starter places[] = {
        {"files", "Open a folder", "Work in a folder that is already on this computer."},
        {"plus", "Make something new", "Say what you want to make, and Stellar sets the space up."},
        {"copy", "Clone a repository", "Bring a repository here from its address."},
    };
    const auto* examples = start ? places : run_mode_ == RunMode::Build ? (project_store_.game ? game : build) : run_mode_ == RunMode::Ask ? ask : review;
    // The first card knows the person: the newest chat here whose last run failed, or that was left with
    // a message unanswered, in the last week. It opens that chat.
    const ConversationThread* left = nullptr;
    if (!start && !solo_.solo) {
        const auto now = static_cast<std::int64_t>(std::time(nullptr));
        for (const auto& thread : thread_store_.threads()) {
            if (thread.archived || thread.settled || thread.id == current_thread_id_ || built_in_agent(thread.agent) || automaton_talk(thread) || thread.messages.empty()) continue;
            if (now - thread.updated_at > 7 * 86400) continue;
            if (!thread.failed && thread.messages.back().role != "YOU") continue;
            if (!left || thread.updated_at > left->updated_at) left = &thread;
        }
    }
    chat_empty_left_ = left ? left->id : std::string();
    const std::string left_words = left ? "\xE2\x80\x9C" + shortened(left->title, 34) + "\xE2\x80\x9D " + (left->failed ? "ended in an error " : "was left unanswered ") + time_ago(left->updated_at) + ". Open it and go on." : std::string();
    const int count = left ? 4 : 3;
    float room_x = 0.0f, room_y = 0.0f, room_w = 0.0f, room_h = 0.0f;
    Rwidget_get_rect(id("transcript.scroll"), &room_x, &room_y, &room_w, &room_h);
    // What the cards have is the transcript's column: the scroll box less the margins on both sides (24 in a
    // place of the wall, 16 elsewhere) and this group's own 4. Measured wider, the third card ran past a place's edge.
    const float margins = (encore_.on && encore_.active_group() != nullptr ? 48.0f : 32.0f) + 8.0f;
    const float room = room_w > 8.0f ? room_w - margins : 760.0f;
    // As many in a row as the room holds, all of one width; a narrow chat gets them in a column.
    const int across = room >= count * 172.0f + (count - 1) * 12.0f ? count : room >= 2 * 200.0f + 12.0f ? 2 : 1;
    const float width = across == 1 ? std::min(room, 420.0f) : std::min(236.0f, std::floor((std::min(room, 760.0f) - (across - 1) * 12.0f) / across));
    const float tall = across == 1 ? 76.0f : width < 200.0f ? 122.0f : 104.0f;
    {   // A short room keeps the words and the starters: the world shrinks first, and leaves when there is none for it.
        const int rows = (count + across - 1) / across;
        const float left_over = room_h > 8.0f ? room_h - (across == 1 ? 215.0f : 170.0f) - (first_run_ ? 30.0f : 0.0f) - rows * (tall + 12.0f) : 400.0f;
        const float world = std::min({58.0f, std::clamp(room, 200.0f, 500.0f) * 0.116f, left_over / 3.5f});
        const auto planet = Rwidget_get_child(chat_empty_, 0);
        Rwidget_set_visibility(planet, world >= 20.0f ? R_VISIBLE : R_COLLAPSED);
        if (world >= 20.0f) Rwidget_set_size(planet, std::clamp(room, 200.0f, 500.0f), std::round(world * 3.5f));
    }
    Rwidget_clear_children(chat_empty_examples_);
    Rid starters_row = R_INVALID_ID;
    int placed = 0;
    for (int index = left ? -1 : 0; index < 3; ++index) {
        const Starter one = index < 0 ? Starter{"retry", "Pick it up", left_words.c_str()} : examples[index];
        if (placed++ % across == 0) {
            starters_row = Rwidget_add_child(chat_empty_examples_, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(starters_row, 12);
            Rslot_set_halign(starters_row, R_HALIGN_LEFT);   // a last row that is not full starts under the first
        }
        const auto card = Rwidget_add_child(starters_row, controls::button("", controls::Button::Quiet));
        Rwidget_set_size(card, width, tall);
        Rwidget_set_metric(card, R_METRIC_PADDING_X, 14.0f);
        Rwidget_set_metric(card, R_METRIC_PADDING_Y, 12.0f);
        Rwidget_set_metric(card, R_METRIC_CORNER_RADIUS, 12.0f);
        Rwidget_set_tooltip(card, index < 0 ? "Open that chat" : start ? "" : "Put this in the message box without sending");
        Rwidget_set_accessible_name(card, (std::string(one.name) + ": " + one.words).c_str());
        const auto lines = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(lines, 6);
        Rwidget_set_hit_testable(lines, R_FALSE);
        Rslot_set_halign(lines, R_HALIGN_FILL);
        Rslot_set_valign(lines, R_VALIGN_TOP);
        const auto head = Rwidget_add_child(lines, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(head, 8);
        const auto sign = Rwidget_add_child(head, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(sign, 18.0f, 18.0f);
        Rslot_set_valign(sign, R_VALIGN_CENTER);
        bind_moving_icon(sign, card, "starter:" + std::to_string(index), one.sign);
        const auto name = Rwidget_add_child(head, Rlabel_create(one.name));
        Rlabel_set_text_size(name, 14);
        Rlabel_set_ellipsis(name, R_TRUE);
        Rslot_set_fill(name, 1);
        Rslot_set_valign(name, R_VALIGN_CENTER);
        if (index < 0) colour_label(name, R_COLOR_ACCENT);   // (the one that is about this person's own work)
        const auto text = Rwidget_add_child(lines, Rlabel_create(one.words));
        Rlabel_set_text_size(text, 12.5f);
        Rwidget_set_class(text, "muted");
        Rlabel_set_wrap(text, R_TRUE);
        Rwidget_set_user_handle(card, reinterpret_cast<void*>(static_cast<intptr_t>(index + 1)));
        Rbutton_set_clicked_callback(card, [](Rid clicked, void* user) {
            auto& app = *static_cast<App*>(user);
            const int index = static_cast<int>(reinterpret_cast<intptr_t>(Rwidget_get_user_handle(clicked))) - 1;
            if (index < 0) {
                const auto chat = app.chat_empty_left_;
                if (!chat.empty()) app.encore_pending_.push_back([&app, chat] { app.open_thread(chat); });
                return;
            }
            const bool start = app.workspace_.root() == SessionStore::normalize(SessionStore::start_place());
            if (start) {
                app.encore_pending_.push_back([&app, index] { index == 0 ? app.open_workspace() : index == 1 ? app.begin_project() : app.begin_clone(); });
                return;
            }
            const auto* examples = app.run_mode_ == RunMode::Build ? (app.project_store_.game ? game : build) : app.run_mode_ == RunMode::Ask ? ask : review;
            app.draft_prompt(examples[index].words);
        }, this);
    }
}

// The strip above a composer: one small preview per image the prompt mentions. Called every frame
// (see pump) and rebuilt only when that set changes, never from inside one of its own buttons.
void App::refresh_image_attachment(bool tesseract) {
    auto& key = image_strip_key_[tesseract ? 1 : 0];
    if (images_for(tesseract).empty() && key.empty()) return;
    const char* text = Rtext_editor_get_text(id(tesseract ? "tesseract.composer" : "composer"));
    const auto shown = sent_images(tesseract, text ? text : "");
    std::string wanted;
    for (const auto& image : shown) wanted += std::to_string(image.number) + "=" + image.path.string() + "|";
    if (wanted == key) return;
    key = wanted;
    const auto bar = id(tesseract ? "tesseract.image.bar" : "composer.image.bar");
    Rwidget_clear_children(bar);
    auto& textures = image_strip_textures_[tesseract ? 1 : 0];
    for (const auto texture : textures) if (Rtexture_is_valid(texture)) Rtexture_destroy(texture);
    textures.clear();
    Rwidget_set_visibility(bar, shown.empty() ? R_COLLAPSED : R_VISIBLE);
    for (const auto& image : shown) {
        const auto item = Rwidget_add_child(bar, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(item, 8);
        const auto preview = Rwidget_add_child(item, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(preview, 44.0f, 34.0f);
        Rimage_set_stretch(preview, R_STRETCH_COVER);
        Rimage_set_corner_radius(preview, 8.0f);
        Rslot_set_valign(preview, R_VALIGN_CENTER);
        const auto token = image_token(image.number);
        Rwidget_set_accessible_name(preview, (token + " preview").c_str());
        const auto texture = Rtexture_create_from_file_async(image.path.string().c_str());
        textures.push_back(texture);
        Rimage_set_texture(preview, texture);
        const auto kilobytes = std::max<std::uintmax_t>(1, (image.bytes + 1023) / 1024);
        const auto details = std::to_string(image.width) + " × " + std::to_string(image.height) + " · " + std::to_string(kilobytes) + " KB";
        Rwidget_set_tooltip(preview, (details + " · click to see it large").c_str());
        make_viewable(preview, image.path.string(), token + " · " + details);
        const auto name = Rwidget_add_child(item, Rlabel_create(("Image #" + std::to_string(image.number)).c_str()));
        Rlabel_set_text_size(name, 12);
        Rwidget_set_class(name, "muted");
        Rslot_set_valign(name, R_VALIGN_CENTER);
        // The project's close icon, not a × character.
        const auto remove_holder = Rwidget_add_child(item, controls::icon_button(icon_texture("close"), "Remove", controls::Button::Glyph));
        Rslot_set_valign(remove_holder, R_VALIGN_CENTER);
        const auto remove = Rwidget_get_child(remove_holder, 0);
        Rwidget_set_tooltip(remove, ("Remove " + token + " from the prompt").c_str());
        Rwidget_set_accessible_name(remove, ("Remove " + token).c_str());
        Rwidget_set_user_handle(remove, reinterpret_cast<void*>(static_cast<std::uintptr_t>(image.number * 2 + (tesseract ? 1 : 0))));
        Rbutton_set_clicked_callback(remove, [](Rid button, void* user) {
            const auto packed = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            auto& app = *static_cast<App*>(user);
            app.pending_image_removal_ = packed;
        }, this);
    }
    if (tesseract) refresh_tesseract_chrome();
}

bool App::paste_image(bool tesseract) {
    // The encoded bytes, not decoded pixels: the attachment is saved as the file that was copied.
    size_t size = 0;
    char* data = nullptr;
    for (const char* mime : {"image/png", "image/jpeg", "image/bmp", "image/tga"}) {
        if ((data = Rclipboard_get_data(mime, &size))) break;
    }
    if (!data) return false;
    if (size > 20 * 1024 * 1024) {
        Rmemory_free(data);
        set_status("Image is too large · paste an image smaller than 20 MB");
        return true;
    }
    int width = 0;
    int height = 0;
    auto* pixels = Rimage_decode(data, size, &width, &height);
    if (!pixels || width <= 0 || height <= 0 || static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) > 40'000'000) {
        Rpixels_free(pixels);
        Rmemory_free(data);
        // (some clipboard owners answer a request for a picture with the text they hold: that is a
        // paste of text, not a picture that cannot be read)
        if (const char* words = Rclipboard_get_text(); words && *words) return false;
        set_status("Clipboard image is not a supported PNG, JPEG, BMP, or TGA image");
        return true;
    }
    Rpixels_free(pixels);

    std::string extension = ".png";
    std::string mime_type = "image/png";
    if (size >= 3 && static_cast<unsigned char>(data[0]) == 0xff && static_cast<unsigned char>(data[1]) == 0xd8 &&
        static_cast<unsigned char>(data[2]) == 0xff) {
        extension = ".jpg";
        mime_type = "image/jpeg";
    } else if (size >= 2 && data[0] == 'B' && data[1] == 'M') {
        extension = ".bmp";
        mime_type = "image/bmp";
    } else if (!(size >= 8 && static_cast<unsigned char>(data[0]) == 0x89 &&
                 std::string_view(reinterpret_cast<const char*>(data) + 1, 3) == "PNG")) {
        extension = ".tga";
        mime_type = "image/tga";
    }
    static std::uint64_t sequence = 0;
    const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
    const auto path = workspace_.root() / ".stellar" / "attachments" /
        ("pasted-" + std::to_string(stamp) + "-" + std::to_string(++sequence) + extension);
    try {
        write_file(path, std::string(reinterpret_cast<const char*>(data), size));
    } catch (const std::exception& error) {
        Rmemory_free(data);
        set_status(std::string("Could not save pasted image · ") + error.what());
        return true;
    }
    Rmemory_free(data);
    const auto editor = id(tesseract ? "tesseract.composer" : "composer");
    auto& images = images_for(tesseract);
    const char* text = Rtext_editor_get_text(editor);
    // Numbering starts again once the prompt mentions no image.
    if (sent_images(tesseract, text ? text : "").empty()) images.clear();
    if (images.size() >= 12) {
        set_status("This prompt already holds 12 images · remove one before pasting another");
        return true;
    }
    int number = 1;
    for (const auto& image : images) number = std::max(number, image.number + 1);
    images.push_back(ImageAttachment{number, path, mime_type, width, height, size});
    // The token goes where the caret is, so the sentence can point at the image.
    Rtext_editor_insert_text(editor, (image_token(number) + " ").c_str());
    Rwidget_focus(editor);
    set_status(image_token(number) + " attached · delete its token to remove it");
    return true;
}

void App::remove_image(bool tesseract, int number) {
    const auto editor = id(tesseract ? "tesseract.composer" : "composer");
    const char* text = Rtext_editor_get_text(editor);
    Rtext_editor_set_text(editor, strip_image_token(text ? text : "", number).c_str());
    auto& images = images_for(tesseract);
    images.erase(std::remove_if(images.begin(), images.end(), [&](const auto& image) { return image.number == number; }), images.end());
    if (!tesseract) composer_changed();
    Rwidget_focus(editor);
    set_status(image_token(number) + " removed");
}

void App::clear_images() {
    composer_images_.clear();
    tesseract_images_.clear();
    queued_images_.clear();
    last_images_.clear();
}

void App::clear_context() {
    Rtext_editor_set_text(id("composer"), composer_index_.strip_mentions(Rtext_editor_get_text(id("composer"))).c_str());
    Rwindow_close_popups(window_);
    update_context_summary();
    Rwidget_focus(id("composer"));
    set_status("Workspace file attachments cleared");
}

void App::remove_context_file(const std::string& relative) {
    Rtext_editor_set_text(id("composer"), composer_index_.strip_mention(Rtext_editor_get_text(id("composer")), relative).c_str());
    Rwindow_close_popups(window_);
    update_context_summary();
    Rwidget_focus(id("composer"));
    set_status("Removed attachment · " + relative);
}

void App::compact_context() {
    if (thread_messages_.size() <= 4) {
        set_status("There is not enough conversation to compact");
        return;
    }
    std::vector<ThreadMessage> retained;
    for (const auto& message : thread_messages_) {
        if (message.user) {
            retained.push_back(message);
            break;
        }
    }
    const auto recent_start = thread_messages_.size() > 6 ? thread_messages_.size() - 6 : 0;
    for (size_t i = recent_start; i < thread_messages_.size(); ++i) {
        if (thread_messages_[i].has_close) continue;
        if (retained.empty() || thread_messages_[i].text != retained.front().text) retained.push_back(thread_messages_[i]);
    }
    transcript_text_ = "CONTEXT COMPACTED LOCALLY: original task and recent messages retained.\n";
    for (const auto& message : retained) transcript_text_ += "\n\n" + message.role + ":\n" + message.text;
    session_id_.clear();
    set_status("Context compacted · full thread preserved; next run uses the task and " + counted(retained.size(), "message"));
}

void App::seed_recall() {
    if (recall_store_.storage_exists()) return;
    for (const auto& thread : thread_store_.threads()) {
        for (const auto& message : thread.messages) {
            if (message.user) recall_store_.remember(message.text, thread.updated_at, false);
        }
    }
    recall_store_.save();
}

void App::open_recall(Rid sender) {
    // Recall fills the composer whose button opened it, or (from Ctrl+R) the one on screen.
    int composer = composer_of(sender);
    if (composer < 0) composer = visible_composer();
    if (!*composer_recall(composer)) composer = 0;
    recall_composer_ = composer;
    close_chip_picker();
    remember_overlay_focus();
    Rwidget_set_visibility(id("run.setup"), R_COLLAPSED);
    Rwidget_set_visibility(id("agent.picker"), R_COLLAPSED);
    Rwidget_set_visibility(id("command.palette"), R_COLLAPSED);
    Rwidget_set_visibility(id("theme.gallery"), R_COLLAPSED);
    Rwindow_close_popups(window_);
    if (composer == 0) set_active_view(id("center.tabs"), 0);
    Rtext_input_set_text(id("recall.search"), "");
    refresh_recall();
    place_composer_panel("recall.palette", composer_recall(composer), composer_shell(composer), true);
    Rwidget_set_visibility(id("recall.palette"), R_VISIBLE);
    Rwidget_focus(id("recall.search"));
    update_recall_placeholder();
}

void App::close_recall() {
    if (Rwidget_get_visibility(id("recall.palette")) != R_VISIBLE) return;
    Rwidget_set_visibility(id("recall.palette"), R_COLLAPSED);
    if (!restore_overlay_focus()) Rwidget_focus(id(composer_editor(recall_composer_)));
}

void App::refresh_recall() {
    update_recall_placeholder();
    const std::string selected_id = recall_selected_ >= 0 && recall_selected_ < static_cast<int>(recall_rows_.size()) ? recall_rows_[recall_selected_] : "";
    const auto prompts = recall_store_.recommend(Rtext_input_get_text(id("recall.search")));
    recall_rows_.clear();
    recall_result_rows_.clear();
    recall_selected_ = -1;
    Rwidget_clear_children(id("recall.rows"));
    Rscroll_box_set_offset(id("recall.results"), 0.0f, 0.0f);
    int selection = prompts.empty() ? -1 : 0;
    for (std::size_t i = 0; i < prompts.size(); ++i) {
        const auto* prompt = prompts[i];
        recall_rows_.push_back(prompt->id);
        if (prompt->id == selected_id) selection = static_cast<int>(i);
        auto preview = prompt->text;
        std::replace(preview.begin(), preview.end(), '\n', ' ');

        const auto row = Rwidget_add_child(id("recall.rows"), controls::row_button(36.0f, 12.0f, true));
        recall_result_rows_.push_back(row);
        Rwidget_set_user_handle(row, reinterpret_cast<void*>(static_cast<std::uintptr_t>(i)));
        Rwidget_set_tooltip(row, prompt->text.c_str());
        Rwidget_set_accessible_name(row, preview.c_str());

        const auto content = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(content, 12.0f);
        Rwidget_set_hit_testable(content, R_FALSE);
        Rslot_set_halign(content, R_HALIGN_FILL);
        Rslot_set_valign(content, R_VALIGN_CENTER);
        const auto text = Rwidget_add_child(content, Rlabel_create(shortened(preview, compact_interface_ ? 46 : 72).c_str()));
        Rlabel_set_text_size(text, 14);
        Rwidget_set_hit_testable(text, R_FALSE);
        Rwidget_set_clipping(text, R_TRUE);
        Rslot_set_fill(text, 1.0f);
        Rslot_set_valign(text, R_VALIGN_CENTER);
        const auto meta = prompt->pinned ? std::string("pinned") : relative_age(prompt->last_used);
        if (!meta.empty()) {
            const auto age = Rwidget_add_child(content, Rlabel_create(meta.c_str()));
            Rlabel_set_text_size(age, 12);
            Rwidget_set_class(age, "muted");
            Rwidget_set_hit_testable(age, R_FALSE);
            Rslot_set_valign(age, R_VALIGN_CENTER);
        }
        Rbutton_set_clicked_callback(row, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            app.set_recall_selection(static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
            app.use_recall();
        }, this);
        Rwidget_set_event_callback(row, [](Rid button, const REvent* event, void* user) -> int {
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            if (event->type == R_EVENT_FOCUS_GAINED) {
                app.set_recall_selection(at);
                return R_FALSE;
            }
            if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
            if (event->key == R_KEY_ESCAPE) {
                app.close_recall();
                return R_TRUE;
            }
            if (event->key == R_KEY_DOWN || event->key == R_KEY_UP) {
                const auto next = std::clamp(at + (event->key == R_KEY_DOWN ? 1 : -1), 0, static_cast<int>(app.recall_result_rows_.size()) - 1);
                app.set_recall_selection(next);
                Rwidget_focus(app.recall_result_rows_[next]);
                return R_TRUE;
            }
            return R_FALSE;
        }, this);
    }
    Rwidget_set_visibility(id("recall.results"), prompts.empty() ? R_COLLAPSED : R_VISIBLE);
    const float maximum = compact_interface_ ? 144.0f : 288.0f;
    Rwidget_set_size(id("recall.results"), -1.0f, std::min(maximum, static_cast<float>(prompts.size()) * 36.0f) + 6.0f);   // (and the 3 px around the rows)
    set_recall_selection(selection);
    const auto status = recall_store_.entries().empty()
        ? std::string("Run a prompt once and it will appear here. Pin favorites to keep them first.")
        : prompts.empty() ? std::string("No saved prompts match this search.")
        : std::to_string(prompts.size()) + " saved prompt" + (prompts.size() == 1 ? "" : "s") + " · Enter to reuse · Esc to close";
    Rlabel_set_text(id("recall.status"), status.c_str());
}

void App::update_recall_placeholder() {
    const auto input = id("recall.search");
    const char* text = Rtext_input_get_text(input);
    const bool show = Rwidget_is_focused(input) && (!text || !*text);
    Rwidget_set_visibility(id("recall.placeholder"), show ? R_VISIBLE : R_COLLAPSED);
}

void App::set_recall_selection(int index) {
    if (recall_rows_.empty()) index = -1;
    else index = std::clamp(index, 0, static_cast<int>(recall_rows_.size()) - 1);
    recall_selected_ = index;
    for (size_t row = 0; row < recall_result_rows_.size(); ++row) {
        const bool selected = static_cast<int>(row) == index;
        Rwidget_set_color_role(recall_result_rows_[row], R_COLOR_CONTROL, R_COLOR_SELECTION, selected ? 1.0f : 0.0f);
        Rwidget_set_color_role(recall_result_rows_[row], R_COLOR_CONTROL_HOVERED, selected ? R_COLOR_SELECTION : R_COLOR_ROW_HOVERED, 1.0f);
        Rwidget_set_color(recall_result_rows_[row], R_COLOR_CONTROL_BORDER, 0.0f, 0.0f, 0.0f, 0.0f);
    }
    if (index >= 0) Rwidget_scroll_into_view(recall_result_rows_[index]);
    const auto* current = index >= 0 ? recall_store_.find(recall_rows_[index]) : nullptr;
    Rwidget_set_enabled(id("recall.pin"), current != nullptr);
    Rwidget_set_enabled(id("recall.erase"), current != nullptr);
    Rbutton_set_text(id("recall.pin"), current && current->pinned ? "Unpin" : "Pin");
}

void App::use_recall() {
    const auto selected = recall_selected_;
    if (selected < 0 || selected >= static_cast<int>(recall_rows_.size())) return;
    const auto* prompt = recall_store_.find(recall_rows_[selected]);
    if (!prompt) return;
    const auto editor = id(composer_editor(recall_composer_));
    Rtext_editor_set_text(editor, prompt->text.c_str());
    if (recall_composer_ == 0) composer_changed();
    close_recall();
    Rwidget_focus(editor);  // the prompt is there now, whichever control opened Recall
    set_status("Prompt restored from Recall · review it, then send");
}

void App::toggle_recall_pin() {
    const auto selected = recall_selected_;
    if (selected < 0 || selected >= static_cast<int>(recall_rows_.size())) return;
    const auto pinned = recall_store_.toggle_pin(recall_rows_[selected]);
    refresh_recall();
    set_status(pinned ? "Prompt pinned to the top of Recall" : "Prompt unpinned");
}

void App::erase_recall() {
    const auto selected = recall_selected_;
    if (selected < 0 || selected >= static_cast<int>(recall_rows_.size())) return;
    const auto* prompt = recall_store_.find(recall_rows_[selected]);
    if (!prompt) return;
    if (!confirm("Forget this prompt?", "Remove this prompt from Recall? The conversation history will not change.", "Forget prompt", true)) return;
    recall_store_.erase(prompt->id);
    refresh_recall();
    set_status("Prompt removed from Recall");
}

void App::open_palette(PaletteMode mode) {
    remember_overlay_focus();
    palette_return_tab_ = active_view(id("center.tabs"));
    palette_mode_ = mode;
    palette_scope_.clear();
    palette_search_pending_ = false;
    Rwidget_set_visibility(id("run.setup"), R_COLLAPSED);
    Rwidget_set_visibility(id("recall.palette"), R_COLLAPSED);
    Rwidget_set_visibility(id("theme.gallery"), R_COLLAPSED);
    Rwindow_close_popups(window_);
    static const char* titles[] = {"Command palette", "Open workspace file", "Search workspace", "Spaces"};
    static const char* placeholders[] = {"Search commands…", "Search workspace files…", "Search workspace content…", "Find a space, or paste a folder or a Git address"};
    place_palette();
    const auto index = static_cast<int>(palette_mode_);
    Rlabel_set_text(id("palette.title"), titles[index]);
    // Every mode opens on its search field; the placeholder says what is being searched.
    Rwidget_set_visibility(id("palette.title.row"), R_COLLAPSED);
    Rlabel_set_text(id("palette.placeholder"), placeholders[index]);
    Rtext_input_set_placeholder(id("palette.search"), placeholders[index]);
    Rwidget_set_color_role(id("palette.placeholder"), R_COLOR_TEXT, R_COLOR_TEXT_PLACEHOLDER, 1.0f);
    Rtext_input_set_text(id("palette.search"), "");
    Rwidget_set_visibility(id("command.palette"), R_VISIBLE);
    refresh_palette();
    Rwidget_focus(id("palette.search"));
    Rtext_input_select_all(id("palette.search"));
    update_palette_placeholder();
}

// The commands as voice hears them (src/core/voice.hpp), without voice's own.
std::vector<VoiceCommand> App::palette_voice_commands() const {
    std::vector<VoiceCommand> commands;
    for (const auto& command : palette_commands())
        if (std::string_view(command.action).rfind("voice.", 0) != 0) commands.push_back({command.name, command.detail, command.action});
    return commands;
}

// The command palette, open on these words: all of them if they find something, else the first word
// that does, else every command.
void App::open_palette_on(const std::string& query) {
    open_palette(PaletteMode::Commands);
    std::vector<std::string> tries{query};
    std::istringstream words(query);
    for (std::string word; words >> word;) tries.push_back(word);
    tries.push_back("");
    for (const auto& text : tries) {
        Rtext_input_set_text(id("palette.search"), text.c_str());
        refresh_palette();
        if (!palette_entries_.empty()) break;
    }
    update_palette_placeholder();
}

void App::close_palette() {
    if (Rwidget_get_visibility(id("command.palette")) != R_VISIBLE) return;
    palette_search_pending_ = false;
    Rwidget_set_visibility(id("command.palette"), R_COLLAPSED);
    if (restore_overlay_focus()) return;
    switch (palette_return_tab_) {
    case 1: Rwidget_focus(id(current_code_path_.empty() ? "workspace.files" : "code.editor")); break;
    case 2: Rwidget_focus(id("graph")); break;
    case 4: Rwidget_focus(id("proposal.diff")); break;
    case 5: Rwidget_focus(id("tesseract.composer")); break;
    case 3:
        switch (active_view(id("more.tabs"))) {
        case 0: Rwidget_focus(id("agent.editor")); break;
        case 1: Rwidget_focus(id("settings.close")); break;
        case 2: Rwidget_focus(id("memory.canvas")); break;
        case 3: Rwidget_focus(id("mission.cards.scroll")); break;
        case 4: Rwidget_focus(id(knowledge_records_.empty() ? "knowledge.search" : "knowledge.results")); break;
        }
        break;
    default: Rwidget_focus(id("composer")); break;
    }
}

void App::palette_changed() {
    update_palette_placeholder();
    if (palette_mode_ != PaletteMode::Content) {
        refresh_palette();
        return;
    }
    palette_search_pending_ = true;
    palette_search_due_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
    Rlabel_set_text(id("palette.status"), "Searching…");
}

void App::set_palette_selection(int index) {
    if (palette_entries_.empty()) index = -1;
    else index = std::clamp(index, 0, static_cast<int>(palette_entries_.size()) - 1);
    palette_selected_ = index;
    for (size_t row = 0; row < palette_command_rows_.size(); ++row) {
        const bool selected = static_cast<int>(row) == index;
        Rwidget_set_color_role(palette_command_rows_[row], R_COLOR_CONTROL, R_COLOR_SELECTION, selected ? 1.0f : 0.0f);
        Rwidget_set_color_role(palette_command_rows_[row], R_COLOR_CONTROL_HOVERED, selected ? R_COLOR_SELECTION : R_COLOR_ROW_HOVERED, 1.0f);
        Rwidget_set_color(palette_command_rows_[row], R_COLOR_CONTROL_BORDER, 0.0f, 0.0f, 0.0f, 0.0f);
    }
    if (index >= 0 && index < static_cast<int>(palette_command_rows_.size())) {
        Rwidget_scroll_into_view(palette_command_rows_[index]);
    }
}

void App::move_palette_selection(int delta) {
    if (palette_entries_.empty()) return;
    // Typing keeps going to the search field in all three palettes while the arrows move the row.
    set_palette_selection(palette_selected_ + delta);
    Rwidget_focus(id("palette.search"));
}

void App::update_palette_placeholder() {
    const auto input = id("palette.search");
    const char* text = Rtext_input_get_text(input);
    const bool show = Rwidget_is_focused(input) && (!text || !*text);
    Rwidget_set_visibility(id("palette.placeholder"), show ? R_VISIBLE : R_COLLAPSED);
}

// One row for any of the three palettes: the name, a muted line under it, and an optional
// right-aligned shortcut. ListView rows are text-only, so the rows are buttons in a scroll box.
void App::add_palette_row(const std::string& name_text, const std::string& detail_text, const std::string& trailing,
                          const std::string& full, Rid icon, bool tinted) {
    const auto row_index = palette_command_rows_.size();
    const auto row = Rwidget_add_child(id("palette.command.rows"), controls::row_button(palette_row_height, 12.0f, true));
    palette_command_rows_.push_back(row);
    Rwidget_set_metric(row, R_METRIC_PADDING_Y, 4.0f);
    Rwidget_set_user_handle(row, reinterpret_cast<void*>(static_cast<std::uintptr_t>(row_index)));
    if (!full.empty()) Rwidget_set_tooltip(row, (full + (trailing.empty() ? "" : " · " + trailing)).c_str());
    Rwidget_set_accessible_name(row, (name_text + ", " + detail_text + (trailing.empty() ? "" : ", " + trailing)).c_str());

    const auto content = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(content, 12.0f);
    Rwidget_set_hit_testable(content, R_FALSE);
    Rslot_set_halign(content, R_HALIGN_FILL);
    Rslot_set_valign(content, R_VALIGN_CENTER);
    // Files and matches lead with their file type's icon, as in the explorer.
    if (Rtexture_is_valid(icon)) {
        const auto glyph = Rwidget_add_child(content, Rwidget_create(R_WIDGET_IMAGE));
        Rimage_set_texture(glyph, icon);
        // Commands' icons are line icons in the text colour, a step quieter; files keep their tile.
        if (tinted) {
            Rimage_set_tint_text(glyph, R_TRUE);
            Rwidget_set_opacity(glyph, 0.75f);
        }
        Rwidget_set_size(glyph, tinted ? 16.0f : 20.0f, tinted ? 16.0f : 20.0f);
        if (tinted) Rslot_set_padding(glyph, 2, 0, 2, 0);
        Rwidget_set_hit_testable(glyph, R_FALSE);
        Rslot_set_valign(glyph, R_VALIGN_CENTER);
    }
    const auto text = Rwidget_add_child(content, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(text, 2.0f);
    Rwidget_set_hit_testable(text, R_FALSE);
    Rslot_set_fill(text, 1.0f);
    const auto name = Rwidget_add_child(text, Rlabel_create(name_text.c_str()));
    Rwidget_set_hit_testable(name, R_FALSE);
    const auto detail = Rwidget_add_child(text, Rlabel_create(detail_text.c_str()));
    Rlabel_set_text_size(detail, 12);
    Rwidget_set_class(detail, "muted");
    Rwidget_set_hit_testable(detail, R_FALSE);
    if (!trailing.empty()) {
        // The shortcut as keycaps.
        const auto keys = Rwidget_add_child(content, controls::keycaps(window_, trailing));
        Rslot_set_valign(keys, R_VALIGN_CENTER);
    }
    wire_palette_row(row);
}

// A press opens the row; focus selects it; the arrows and Esc work from a row as from the field.
void App::wire_palette_row(Rid row) {
    Rbutton_set_clicked_callback(row, [](Rid button, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
        app.set_palette_selection(static_cast<int>(at));
        app.open_palette_result();
    }, this);
    Rwidget_set_event_callback(row, [](Rid button, const REvent* event, void* user) -> int {
        auto& app = *static_cast<App*>(user);
        const auto at = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
        if (event->type == R_EVENT_FOCUS_GAINED) {
            app.set_palette_selection(at);
            return R_FALSE;
        }
        if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
        if (event->key == R_KEY_ESCAPE) {
            app.close_palette();
            return R_TRUE;
        }
        if (event->key == R_KEY_DOWN || event->key == R_KEY_UP) {
            app.move_palette_selection(event->key == R_KEY_DOWN ? 1 : -1);
            return R_TRUE;
        }
        return R_FALSE;
    }, this);
}

// The list is as tall as its rows, up to a whole number of them, so a short result set leaves no
// empty box and a long one never cuts a row in half.
void App::fit_palette_list() {
    if (palette_mode_ == PaletteMode::Spaces) {
        // (its rows are of two heights, with headings and rules between: as tall as they are, up to the window)
        int window_width = 0, window_height = 0;
        Rwindow_get_size(window_, &window_width, &window_height);
        const auto scroller = id("palette.command.scroller");
        Rwidget_set_visibility(scroller, palette_list_height_ > 0.0f ? R_VISIBLE : R_COLLAPSED);
        Rwidget_set_size(scroller, -1, std::min(palette_list_height_, std::max(160.0f, static_cast<float>(window_height) - 190.0f)));
        return;
    }
    const auto rows = std::min<size_t>(palette_command_rows_.size(), compact_interface_ ? 4 : 8);
    const auto scroller = id("palette.command.scroller");
    Rwidget_set_visibility(scroller, rows == 0 ? R_COLLAPSED : R_VISIBLE);
    // (the group headings above the first rows take their share of the height)
    const auto headings = rows == 0 ? 0 : std::min<size_t>(palette_headings_, 2);
    Rwidget_set_size(scroller, -1, static_cast<float>(rows) * palette_row_height + static_cast<float>(headings) * palette_heading_height +
                                       (headings > 1 ? static_cast<float>(headings - 1) * palette_heading_gap : 0.0f));
}

void App::refresh_palette() {
    palette_entries_.clear();
    palette_command_rows_.clear();
    palette_selected_ = -1;
    Rwidget_clear_children(id("palette.command.rows"));
    palette_headings_ = 0;
    Rscroll_box_set_offset(id("palette.command.scroller"), 0.0f, 0.0f);
    const std::string query = Rtext_input_get_text(id("palette.search"));
    palette_list_height_ = 0.0f;
    palette_numbered_.clear();
    if (palette_mode_ == PaletteMode::Spaces) return refresh_spaces_menu(query);
    if (palette_mode_ == PaletteMode::Commands) {
        const auto needle = lowercase(query);
        // With nothing typed the commands sit under their groups, in this order; a search lists the
        // matches alone, each still with its icon.
        std::vector<const PaletteCommand*> listed;
        for (const auto& command : palette_commands()) {
            if (!needle.empty() && lowercase(std::string(command.name) + " " + command.detail).find(needle) == std::string::npos) continue;
            listed.push_back(&command);
        }
        static const char* groups[] = {"Chat", "Run", "Go to", "Create", "View", "Workspace", "Remote"};
        const auto rank = [&](const PaletteCommand* command) {
            for (size_t i = 0; i < std::size(groups); ++i) if (std::strcmp(groups[i], command->group) == 0) return i;
            return std::size(groups);
        };
        if (needle.empty()) std::stable_sort(listed.begin(), listed.end(), [&](auto* a, auto* b) { return rank(a) < rank(b); });
        palette_headings_ = 0;
        const char* heading = nullptr;
        for (const auto* entry : listed) {
            const auto& command = *entry;
            if (needle.empty() && (!heading || std::strcmp(heading, command.group) != 0)) {
                heading = command.group;
                const auto label = Rwidget_add_child(id("palette.command.rows"), Rlabel_create(heading));
                Rwidget_set_class(label, "section");
                Rlabel_set_text_size(label, 12);
                Rwidget_set_size(label, -1.0f, palette_heading_height);
                Rslot_set_padding(label, 12, palette_headings_ > 0 ? static_cast<int>(palette_heading_gap) : 0, 0, 0);
                Rwidget_set_accessible_hidden(label, R_TRUE);
                ++palette_headings_;
            }
            palette_entries_.push_back({command.action, {}, 0});
            std::string shortcut;
            for (const auto& definition : shortcut_definitions()) {
                if (std::strcmp(command.action, definition.action) != 0) continue;
                const auto custom = profile_store_.data.shortcuts.find(definition.action);
                shortcut = native_shortcut_text(custom == profile_store_.data.shortcuts.end() ? definition.combination : custom->second);
                break;
            }

            // The tooltip only when the row cuts its line short: otherwise it repeats the row word for word.
            const std::string detail = command.detail;
            add_palette_row(command.name, shortened(detail, 62), shortcut,
                            detail.size() > 62 ? std::string(command.name) + " · " + detail : std::string(), icon_texture(command.icon), true);
        }
    } else if (palette_mode_ == PaletteMode::Files) {
        for (const auto& file : composer_index_.search_files(query)) {
            palette_entries_.push_back({"", workspace_.root() / file.text, 0});
            // The name people look for leads; its folder is said once, muted, underneath.
            const std::filesystem::path relative(file.text);
            const auto folder = relative.parent_path().generic_string();
            add_palette_row(relative.filename().string(), folder.empty() ? "Workspace folder" : front_shortened(folder, 76), "", file.text,
                            file_type_icon(relative, false));
        }
    } else {
        const auto clean = query;
        if (clean.size() < 2) {
            Rlabel_set_text(id("palette.status"), "Type at least 2 characters · Enter opens the match · Esc closes");
            fit_palette_list();
            return;
        }
        // Find in folder reads further and keeps the matches under that folder.
        const auto scope = palette_scope_.empty() ? std::string() : palette_scope_ + "/";
        size_t kept = 0;
        for (const auto& match : composer_index_.search_content(clean, scope.empty() ? 80 : 4000)) {
            if (!scope.empty() && match.path.compare(0, scope.size(), scope) != 0) continue;
            if (++kept > 80) break;
            PaletteEntry entry;
            entry.path = workspace_.root() / match.path;
            entry.line = match.line;
            palette_entries_.push_back(std::move(entry));
            const auto place = match.path + ":" + std::to_string(match.line);
            auto line = match.text;
            line.erase(0, line.find_first_not_of(" \t"));
            add_palette_row(front_shortened(place, 64), shortened(line, 84), "", place + " · " + line,
                            file_type_icon(std::filesystem::path(match.path), false));
        }
    }
    fit_palette_list();
    set_palette_selection(palette_entries_.empty() ? -1 : 0);
    const auto status = palette_entries_.empty() ? "No matching results" :
        std::to_string(palette_entries_.size()) + " result" + (palette_entries_.size() == 1 ? "" : "s") + " · Enter to open · Esc to close";
    Rlabel_set_text(id("palette.status"), status.c_str());
}

void App::open_palette_result() {
    const auto index = palette_selected_;
    if (index < 0 || index >= static_cast<int>(palette_entries_.size())) return;
    const auto entry = palette_entries_[index];
    close_palette();
    if (!entry.space.empty()) return open_workspace_tab(entry.space);
    if (!entry.address.empty()) {
        // A Git address pasted in the + menu is cloned at once, in the Captain's clone page.
        new_project_.address = entry.address;
        begin_clone();
        if (captain_open() && captain_view_ == CaptainView::Clone) clone_project();
        return;
    }
    if (!entry.idea.empty()) {
        if (!new_project_.working && !new_project_.drafted) new_project_.idea = entry.idea;
        return begin_project();
    }
    if (!entry.action.empty()) action(id("palette.search"), entry.action.c_str(), this);
    else open_code_file(entry.path, entry.line);
}

// ---- The + menu ------------------------------------------------------------------------------------

namespace {
constexpr float space_row_height = 38.0f;

// "20 min", "3 h", "yesterday", "5 d", "3 wk", "4 mo": how long ago a folder last changed.
std::string ago_text(const std::filesystem::path& root) {
    std::error_code error;
    auto when = std::filesystem::last_write_time(root / ".stellar", error);
    if (error) when = std::filesystem::last_write_time(root, error);
    if (error) return {};
    const auto minutes = std::chrono::duration_cast<std::chrono::minutes>(std::filesystem::file_time_type::clock::now() - when).count();
    if (minutes < 2) return "now";
    if (minutes < 60) return std::to_string(minutes) + " min";
    if (minutes < 24 * 60) return std::to_string(minutes / 60) + " h";
    if (minutes < 48 * 60) return "yesterday";
    if (minutes < 14 * 24 * 60) return std::to_string(minutes / (24 * 60)) + " d";
    if (minutes < 9 * 7 * 24 * 60) return std::to_string(minutes / (7 * 24 * 60)) + " wk";
    return std::to_string(minutes / (30 * 24 * 60)) + " mo";
}

// The branch a folder's repository is on, from .git/HEAD; empty when it has none or is detached.
std::string branch_of(const std::filesystem::path& root) {
    std::ifstream head(root / ".git" / "HEAD");
    std::string line;
    if (!head || !std::getline(head, line)) return {};
    static const std::string ref = "ref: refs/heads/";
    return line.rfind(ref, 0) == 0 ? line.substr(ref.size()) : std::string();
}

std::string home_folder(const std::filesystem::path& path) {
    auto text = path.string();
    if (const char* home = std::getenv("HOME"); home && *home && text.rfind(home, 0) == 0) text = "~" + text.substr(std::string(home).size());
    return text;
}
} // namespace

// Where the palette stands: in the middle for commands, files and search; under the + button, and
// narrower, when it is the + menu.
void App::place_palette() {
    const auto panel = id("command.palette");
    if (palette_mode_ != PaletteMode::Spaces) {
        Rslot_set_halign(panel, R_HALIGN_CENTER);
        Rslot_set_padding(panel, 12, 72, 12, 0);
        Rwidget_set_size(panel, 640.0f, -1.0f);
        Rborder_set_padding(panel, 16, 16, 16, 16);
        Rwidget_set_visibility(id("palette.keys"), R_COLLAPSED);
        Rwidget_set_visibility(id("palette.status"), R_VISIBLE);
        return;
    }
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
    Rwidget_get_rect(id("workspace.add"), &x, &y, &width, &height);
    int window_width = 0, window_height = 0;
    Rwindow_get_size(window_, &window_width, &window_height);
    const float wide = std::min(480.0f, static_cast<float>(window_width) - 16.0f);
    const float left = std::clamp(x, 8.0f, std::max(8.0f, static_cast<float>(window_width) - wide - 8.0f));
    Rslot_set_halign(panel, R_HALIGN_LEFT);
    Rslot_set_padding(panel, left, y + height + 6.0f, 8, 0);
    Rwidget_set_size(panel, wide, -1.0f);
    Rborder_set_padding(panel, 10, 10, 10, 10);
    // Its keys take the status line's place, written once.
    const auto keys = id("palette.keys");
    if (Rwidget_get_child_count(keys) == 0) {
        for (const auto& [cap, what] : {std::pair<const char*, const char*>{"↑↓", "move"}, {"Enter", "open"}, {"Del", "forget"}, {"Esc", "close"}}) {
            const auto pair = Rwidget_add_child(keys, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(pair, 6.0f);
            Rslot_set_valign(Rwidget_add_child(pair, controls::keycaps(window_, cap)), R_VALIGN_CENTER);
            const auto word = Rwidget_add_child(pair, Rlabel_create(what));
            Rlabel_set_text_size(word, 12);
            Rwidget_set_class(word, "muted");
            Rslot_set_valign(word, R_VALIGN_CENTER);
        }
    }
    Rwidget_set_visibility(keys, R_VISIBLE);
    Rwidget_set_visibility(id("palette.status"), R_COLLAPSED);
}

// One line a space or a door: its sign, its name, what it is in a quieter voice, when it last
// changed, and its key (or the mark of the one on screen).
Rid App::add_space_row(const std::string& name_text, const std::string& detail_text, const std::string& when, const std::string& keys,
                       const char* icon, bool game, bool current) {
    const auto row_index = palette_command_rows_.size();
    const auto row = Rwidget_add_child(id("palette.command.rows"), controls::row_button(space_row_height, 10.0f, true));
    palette_command_rows_.push_back(row);
    palette_list_height_ += space_row_height;
    Rwidget_set_user_handle(row, reinterpret_cast<void*>(static_cast<std::uintptr_t>(row_index)));
    Rwidget_set_accessible_name(row, (name_text + (detail_text.empty() ? "" : ", " + detail_text) + (when.empty() ? "" : ", " + when) + (current ? ", on screen" : "") + (keys.empty() ? "" : ", " + keys)).c_str());
    const auto content = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(content, 10.0f);
    Rwidget_set_hit_testable(content, R_FALSE);
    Rslot_set_halign(content, R_HALIGN_FILL);
    Rslot_set_valign(content, R_VALIGN_CENTER);
    const auto quiet = [&](Rid widget) {
        Rwidget_set_hit_testable(widget, R_FALSE);
        Rslot_set_valign(widget, R_VALIGN_CENTER);
        return widget;
    };
    if (const auto texture = icon_texture(icon); Rtexture_is_valid(texture)) {
        const auto glyph = quiet(Rwidget_add_child(content, Rwidget_create(R_WIDGET_IMAGE)));
        Rimage_set_texture(glyph, texture);
        Rwidget_set_size(glyph, 16.0f, 16.0f);
        // (a game's sign is warm, so the games stand out in a list of folders)
        if (game) Rimage_set_tint_role(glyph, R_COLOR_WARNING, 0.95f);
        else Rimage_set_tint_text(glyph, R_TRUE), Rwidget_set_opacity(glyph, 0.75f);
    }
    quiet(Rwidget_add_child(content, Rlabel_create(name_text.c_str())));
    const auto detail = quiet(Rwidget_add_child(content, Rlabel_create(detail_text.c_str())));
    Rlabel_set_text_size(detail, 12);
    Rlabel_set_ellipsis(detail, R_TRUE);
    Rwidget_set_class(detail, "muted");
    Rslot_set_fill(detail, 1.0f);
    if (!when.empty()) {
        const auto time = quiet(Rwidget_add_child(content, Rlabel_create(when.c_str())));
        Rlabel_set_text_size(time, 12);
        Rwidget_set_class(time, "muted");
    }
    if (current) {
        const auto mark = quiet(Rwidget_add_child(content, Rwidget_create(R_WIDGET_IMAGE)));
        Rimage_set_texture(mark, icon_texture("check"));
        Rwidget_set_size(mark, 14.0f, 14.0f);
        Rimage_set_tint_role(mark, R_COLOR_ACCENT, 1.0f);
    }
    if (!keys.empty()) Rslot_set_valign(Rwidget_add_child(content, controls::keycaps(window_, keys)), R_VALIGN_CENTER);
    wire_palette_row(row);
    return row;
}

void App::refresh_spaces_menu(const std::string& typed) {
    const auto rows = id("palette.command.rows");
    auto query = typed;
    query.erase(0, query.find_first_not_of(" \t"));
    if (const auto last = query.find_last_not_of(" \t"); last != std::string::npos) query.erase(last + 1);
    const auto needle = lowercase(query);
    const auto& tabs = session_.tabs();
    const auto recent = session_.recent();
    const bool collapsed = workspace_tabs_collapsed() && tabs.size() > 1;
    const auto heading = [&](const std::string& text, const std::string& right) {
        const auto line = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_HBOX));
        Rwidget_set_size(line, -1.0f, palette_heading_height);
        Rslot_set_halign(line, R_HALIGN_FILL);
        Rslot_set_padding(line, 10, 0, 10, 0);
        Rwidget_set_accessible_hidden(line, R_TRUE);
        const auto name = Rwidget_add_child(line, Rlabel_create(text.c_str()));
        Rwidget_set_class(name, "section");
        Rlabel_set_text_size(name, 12);
        Rslot_set_fill(name, 1.0f);
        Rslot_set_valign(name, R_VALIGN_CENTER);
        if (!right.empty()) {
            const auto side = Rwidget_add_child(line, Rlabel_create(right.c_str()));
            Rwidget_set_class(side, "muted");
            Rlabel_set_text_size(side, 12);
            Rslot_set_valign(side, R_VALIGN_CENTER);
        }
        palette_list_height_ += palette_heading_height;
    };
    const auto rule = [&] {
        const auto line = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(line, -1.0f, 1.0f);
        Rslot_set_halign(line, R_HALIGN_FILL);
        Rslot_set_padding(line, 4, 5, 4, 5);
        Rwidget_set_color_role(line, R_COLOR_PANEL, R_COLOR_SEPARATOR, 1.0f);
        Rwidget_set_hit_testable(line, R_FALSE);
        palette_list_height_ += 11.0f;
    };
    // A space, open or recent: what it is (a game and its engine, a repository and its branch, a folder), and where.
    const auto space = [&](const std::filesystem::path& root, bool open, bool current) {
        ProjectStore store(root);
        store.load();
        std::error_code error;
        const bool repository = std::filesystem::exists(root / ".git", error);
        std::string what;
        // (a game not in Nebula yet still shows as one: its engine's file says so)
        const auto found = store.game ? GameFound{} : detect_game(root);
        const bool game = store.game || found.known();
        if (store.game) what = store.stack.substr(0, store.stack.find_first_of(" ,·(")), what = what.empty() ? "game" : what;
        else if (found.known()) what = found.engine + (repository && !branch_of(root).empty() ? " · " + branch_of(root) : "");
        else if (repository) what = branch_of(root);
        std::string state;
        if (open) {
            const auto* background = detached_run(root);
            const bool working = current ? run_working() : background && !background->finished;
            state = working ? "working" : background && background->finished ? "finished" : "";
        }
        const auto folder = home_folder(root.parent_path());
        std::string detail = open && !state.empty() ? state : what;
        if (!open) detail += (detail.empty() ? "" : " · ") + folder;
        PaletteEntry entry;
        entry.space = root;
        entry.recent = !open;
        std::string keys;
        if (!open && needle.empty() && palette_numbered_.size() < 9) {
            palette_numbered_.push_back(static_cast<int>(palette_entries_.size()));
            keys = std::to_string(palette_numbered_.size());
        }
        palette_entries_.push_back(std::move(entry));
        const auto solo = solo_label(root);
        const auto row = add_space_row(solo.empty() ? root.filename().string() : solo, detail, open ? std::string() : ago_text(root), keys, game ? "game" : repository ? "code" : "files", game, current);
        Rwidget_set_tooltip(row, home_folder(root).c_str());
    };
    const auto door = [&](const char* name, const char* detail, const char* icon, const char* action_name, bool whole) {
        PaletteEntry entry;
        entry.action = action_name;
        palette_entries_.push_back(std::move(entry));
        if (whole) {
            add_palette_row(name, detail, shortcut_label(action_name), "", icon_texture(icon), true);
            palette_list_height_ += palette_row_height;
        } else add_space_row(name, collapsed ? "" : detail, "", shortcut_label(action_name), icon, false, false);
    };
    const auto doors = [&](bool whole) {
        door("New space", whole ? "A project, a talk, a question: say it" : "Say what you want to make", "compass", "project.new", whole);
        door("solo", whole ? "Chats with no project, each where you put it" : "Chats with no project", "mark-star", "solo.open", whole);
        door("Clone a repository", whole ? "From GitHub, or any Git address" : "By its Git address", "clone", "project.clone", whole);
        door("Open a folder…", whole ? "One you already have on this computer" : "One you already have", "files", "workspace.open", whole);
    };
    if (needle.empty()) {
        if (collapsed) {
            heading("Open", shortcut_label("workspace.next"));
            for (int index = 0; index < static_cast<int>(tabs.size()); ++index) space(tabs[static_cast<size_t>(index)], true, index == session_.active());
            rule();
        }
        // (the first time there is nothing else to read: the doors say themselves in full)
        doors(recent.empty() && !collapsed);
        if (!recent.empty()) {
            rule();
            heading("Recent", "Ctrl + number");
            for (const auto& root : recent) space(root, false, false);
        }
    } else {
        // A Git address, or a folder that is there, is the first row: Enter clones or opens it.
        std::error_code error;
        auto folder = query;
        if (const char* home = std::getenv("HOME"); home && *home && folder.rfind("~", 0) == 0) folder = home + folder.substr(1);
        bool direct = false;
        if (const bool path = query[0] == '/' || query[0] == '~'; path && std::filesystem::is_directory(folder, error)) {
            direct = true;
            PaletteEntry entry;
            entry.space = std::filesystem::path(folder).lexically_normal();
            palette_entries_.push_back(std::move(entry));
            add_space_row("Open " + std::filesystem::path(folder).lexically_normal().filename().string(), home_folder(std::filesystem::path(folder).lexically_normal().parent_path()), "", "", "files", false, false);
        } else if (const auto [address, name] = clone_source(query); !path && !address.empty() && query.find('/') != std::string::npos && query.find(' ') == std::string::npos) {
            direct = true;
            PaletteEntry entry;
            entry.address = query;
            palette_entries_.push_back(std::move(entry));
            add_space_row("Clone " + name, "into " + home_folder(new_project_.parent.empty() ? project_home(tabs) : new_project_.parent), "", "", "clone", false, false);
        }
        const auto matches = [&](const std::filesystem::path& root) { return lowercase(root.filename().string()).find(needle) != std::string::npos || lowercase(home_folder(root)).find(needle) != std::string::npos; };
        for (int index = 0; index < static_cast<int>(tabs.size()); ++index)
            if (matches(tabs[static_cast<size_t>(index)])) space(tabs[static_cast<size_t>(index)], true, index == session_.active());
        for (const auto& root : recent) if (matches(root)) space(root, false, false);
        // What was typed can also be the first words of a new space (an address or a folder is neither).
        if (!direct) {
            if (!palette_entries_.empty()) rule();
            PaletteEntry entry;
            entry.idea = query;
            palette_entries_.push_back(std::move(entry));
            add_space_row("New space", "“" + shortened(query, 44) + "”", "", "", "compass", false, false);
        }
    }
    fit_palette_list();
    set_palette_selection(palette_entries_.empty() ? -1 : 0);
}

// The + menu's own keys, from its field: Ctrl+1..9 open that recent space, Delete (with nothing
// typed) takes the selected one out of the list.
bool App::spaces_key(const REvent* event) {
    if ((event->modifiers & R_MOD_CTRL) && event->key >= R_KEY_1 && event->key <= R_KEY_9) {
        const auto at = static_cast<size_t>(event->key - R_KEY_1);
        if (at >= palette_numbered_.size()) return true;
        set_palette_selection(palette_numbered_[at]);
        open_palette_result();
        return true;
    }
    if (event->key != R_KEY_DELETE) return false;
    const char* text = Rtext_input_get_text(id("palette.search"));
    if (text && *text) return false;   // (a character of what is typed, not a space)
    const int at = palette_selected_;
    if (at < 0 || at >= static_cast<int>(palette_entries_.size()) || !palette_entries_[static_cast<size_t>(at)].recent) return true;
    const auto root = palette_entries_[static_cast<size_t>(at)].space;
    session_.forget(root);
    save_session();
    refresh_palette();
    set_palette_selection(std::min(at, static_cast<int>(palette_entries_.size()) - 1));
    set_status("Forgot " + root.filename().string() + " · its folder is untouched");
    return true;
}

void App::pump_palette() {
    if (!palette_search_pending_ || std::chrono::steady_clock::now() < palette_search_due_) return;
    palette_search_pending_ = false;
    refresh_palette();
}

// The agent Chat talks to: the chosen one, else the first orchestrator, else whatever exists.
const AgentDefinition* App::lead_agent() const {
    const auto named = std::find_if(agents_.begin(), agents_.end(), [&](const auto& agent) { return agent.name == lead_agent_; });
    if (named != agents_.end()) return &*named;
    const auto leader = std::find_if(agents_.begin(), agents_.end(), [](const auto& agent) { return agent.orchestrator; });
    if (leader != agents_.end()) return &*leader;
    // (never one of Stellar's own: the forge and an automaton's turns are not who a chat falls to)
    const auto own = std::find_if(agents_.begin(), agents_.end(), [](const auto& agent) { return !built_in_agent(agent.name); });
    return own != agents_.end() ? &*own : nullptr;
}

// The forge is a talk of Automata's, not the agent of this workspace: going anywhere else to work gives the
// composer back to the agent that works. Its talk stays in the list of chats.
bool App::leave_forge() {
    if (lead_agent_ != "automata") return true;
    if (lead_process_->running() || wiki_process_->running()) return false;
    new_thread();
    lead_agent_ = working_lead_;
    session_id_.clear();
    refresh_lead_agent();
    save_profile();
    refresh_chat_empty();
    set_status("");
    return true;
}

// The composer names who the chat is with; the name opens the menu of agents.
void App::refresh_lead_agent() {
    const auto* lead = lead_agent();
    lead_agent_ = lead ? lead->name : std::string();
    if (!lead_agent_.empty() && !built_in_agent(lead_agent_)) working_lead_ = lead_agent_;
    const auto picker = id("lead.agent");
    // In a game the lead is the studio's creative director, and is called that.
    const bool director = lead && lead->orchestrator && project_store_.game && !studio_role(lead->name);
    Rlabel_set_text(lead_agent_label_, director ? "Creative director" : lead ? lead->name.c_str() : "No agent");
    const bool team = lead && lead->orchestrator;
    Rwidget_set_tooltip(picker, !lead ? "No agent definitions in this workspace"
        : team ? ("Chatting with " + lead->name + " · an orchestrator, it can delegate to the other agents · click to change").c_str()
               : ("Chatting with " + lead->name + " · it works alone · click to change").c_str());
    Rwidget_set_accessible_name(picker, ("Agent for this chat: " + (lead ? lead->name : std::string("none"))).c_str());
    Rlabel_set_text(id("run.subtitle"), ((lead ? lead->name : std::string("No agent")) + " · " + harness_name()).c_str());
    if (lead_node_ > 0 && Rnode_graph_get_node_count(id("graph")) > 0 && lead) Rnode_graph_set_node_title(id("graph"), lead_node_, lead->name.c_str());
    refresh_chat_empty();
}

// Orchestrators first, the current agent checked, and a way to the definitions.
// The agent picker is a panel like Recall and Run setup: one row per agent (orchestrators first,
// noted "Leads a team"), the current one filled quietly, then Manage agents…. Arrow keys move
// between rows, Enter picks, Escape or a press outside closes it, and so does its chip.
void App::open_lead_agent_menu(Rid sender) {
    const auto panel = id("agent.picker");
    if (Rwidget_get_visibility(panel) == R_VISIBLE) {
        close_agent_picker();
        return;
    }
    // Chat, Tesseract and Worktrees each carry the lead's chip; the picker opens over the one pressed.
    int composer = composer_of(sender);
    if (composer < 0) composer = visible_composer();
    if (!*composer_agent(composer)) composer = 0;
    agent_picker_composer_ = composer;
    close_chip_picker();
    remember_overlay_focus();
    for (const char* name : {"recall.palette", "run.setup", "command.palette", "theme.gallery"}) Rwidget_set_visibility(id(name), R_COLLAPSED);
    const auto rows = id("agent.picker.rows");
    Rwidget_clear_children(rows);
    agent_picker_rows_.clear();
    lead_agent_menu_names_.clear();
    Rid current = R_INVALID_ID;
    const auto add_row = [&](const std::string& name, const char* note, bool selected, Rid sign = R_INVALID_ID) {
        const auto row = Rwidget_add_child(rows, controls::row_button(36.0f, 12.0f, selected));
        Rwidget_set_accessible_name(row, (name.empty() ? std::string("Manage agents") : name + (selected ? ", in use" : "")).c_str());
        const auto content = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(content, 12.0f);
        Rwidget_set_hit_testable(content, R_FALSE);
        Rslot_set_halign(content, R_HALIGN_FILL);
        Rslot_set_valign(content, R_VALIGN_CENTER);
        if (!name.empty()) {
            // Every agent row keeps the sign's room, so the names line up with or without one.
            const auto glyph = Rwidget_add_child(content, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(glyph, 14.0f, 14.0f);
            if (Rtexture_is_valid(sign)) Rimage_set_texture(glyph, sign);
            Rimage_set_tint_text(glyph, R_TRUE);
            Rwidget_set_opacity(glyph, 0.75f);
            Rwidget_set_hit_testable(glyph, R_FALSE);
            Rwidget_set_accessible_hidden(glyph, R_TRUE);
            Rslot_set_valign(glyph, R_VALIGN_CENTER);
        }
        const auto label = Rwidget_add_child(content, Rlabel_create(name.empty() ? "Manage agents…" : name.c_str()));
        Rlabel_set_text_size(label, 14);
        if (name.empty()) Rwidget_set_class(label, "muted");
        Rwidget_set_hit_testable(label, R_FALSE);
        Rslot_set_fill(label, 1.0f);
        Rslot_set_valign(label, R_VALIGN_CENTER);
        if (note) {
            const auto detail = Rwidget_add_child(content, Rlabel_create(note));
            Rlabel_set_text_size(detail, 12);
            Rwidget_set_class(detail, "muted");
            Rwidget_set_hit_testable(detail, R_FALSE);
            Rslot_set_valign(detail, R_VALIGN_CENTER);
        }
        Rwidget_set_user_handle(row, reinterpret_cast<void*>(static_cast<std::uintptr_t>(agent_picker_rows_.size())));
        agent_picker_rows_.push_back(row);
        lead_agent_menu_names_.push_back(name);
        Rbutton_set_clicked_callback(row, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            if (at >= app.lead_agent_menu_names_.size()) return;
            const auto name = app.lead_agent_menu_names_[at];
            app.close_agent_picker();
            if (!name.empty()) {
                app.change_lead_agent(name);
                return;
            }
            app.set_active_view(app.id("more.tabs"), 0);
            app.set_active_view(app.id("center.tabs"), 3);
            app.set_active_view(app.id("agents.views"), 0);
        }, this);
        Rwidget_set_event_callback(row, [](Rid button, const REvent* event, void* user) -> int {
            auto& app = *static_cast<App*>(user);
            if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
            const auto at = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            if (event->key == R_KEY_ESCAPE) {
                app.close_agent_picker();
                return R_TRUE;
            }
            if (event->key == R_KEY_DOWN || event->key == R_KEY_UP) {
                const auto next = std::clamp(at + (event->key == R_KEY_DOWN ? 1 : -1), 0, static_cast<int>(app.agent_picker_rows_.size()) - 1);
                Rwidget_focus(app.agent_picker_rows_[next]);
                return R_TRUE;
            }
            return R_FALSE;
        }, this);
        if (selected) current = row;
        return row;
    };
    for (const bool orchestrators : {true, false}) {
        for (const auto& agent : agents_) {
            if (agent.orchestrator != orchestrators || built_in_agent(agent.name)) continue;
            add_row(agent.name, agent.orchestrator ? "Leads a team" : nullptr, agent.name == lead_agent_,
                    agent_sign(agent));
        }
    }
    Rwidget_add_child(rows, Rwidget_create(R_WIDGET_SEPARATOR));
    add_row("", nullptr, false);
    place_composer_panel("agent.picker", composer_agent(composer), composer_shell(composer), false);
    Rwidget_set_visibility(panel, R_VISIBLE);
    Rwidget_focus(Rwidget_is_valid(current) ? current : agent_picker_rows_.front());
}

void App::close_agent_picker() {
    if (Rwidget_get_visibility(id("agent.picker")) != R_VISIBLE) return;
    Rwidget_set_visibility(id("agent.picker"), R_COLLAPSED);
    if (!restore_overlay_focus()) Rwidget_focus(id(composer_editor(agent_picker_composer_)));
}

// Space between the composer and a panel that opens above it.
static constexpr float kComposerPopoverGap = 8.0f;

// The composer's three panels (agent, Run setup, Recall) open the same way: just above the whole
// composer, so the prompt being written stays in sight, lined up with the control that opened them
// (by its left edge, or its right edge for a control at the far end), inside the window.
void App::place_composer_panel(const char* name, const char* anchor, const char* shell, bool from_right) {
    const auto panel = id(name);
    float bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f, top = 0.0f, ignored = 0.0f;
    float px = 0.0f, py = 0.0f, pw = 0.0f, ph = 0.0f, width = 0.0f, height = 0.0f;
    Rwidget_get_rect(id(anchor), &bx, &by, &bw, &bh);
    top = by;
    if (Rwidget_get_visibility(id(shell)) == R_VISIBLE) Rwidget_get_rect(id(shell), &ignored, &top, &ignored, &ignored);
    Rwidget_get_rect(Rwidget_get_parent(panel), &px, &py, &pw, &ph);
    Rwidget_get_desired_size(panel, &width, &height);
    if (bw <= 0.0f || pw <= 0.0f) return;
    const float bottom = std::max(12.0f, py + ph - top + kComposerPopoverGap);
    const float room = std::max(12.0f, pw - width - 12.0f);
    // A composer near the top of its view (Compare, Missions, Worktrees) leaves no room above it:
    // there the panel opens just below the whole composer instead, still clear of the prompt.
    float shell_y = 0.0f, shell_h = 0.0f;
    Rwidget_get_rect(id(shell), &ignored, &shell_y, &ignored, &shell_h);
    // (a panel still collapsed measures nothing: assume a short list)
    const bool below = top - py - 12.0f < (height > 0.0f ? height : 160.0f) + kComposerPopoverGap;
    const float side = from_right ? std::clamp(px + pw - (bx + bw), 12.0f, room) : std::clamp(bx - px, 12.0f, room);
    Rslot_set_halign(panel, from_right ? R_HALIGN_RIGHT : R_HALIGN_LEFT);
    Rslot_set_valign(panel, below ? R_VALIGN_TOP : R_VALIGN_BOTTOM);
    const float top_pad = below ? std::max(12.0f, shell_y + shell_h - py + kComposerPopoverGap) : 0.0f;
    const float bottom_pad = below ? 12.0f : bottom;
    if (from_right) Rslot_set_padding(panel, 12.0f, top_pad, side, bottom_pad);
    else Rslot_set_padding(panel, side, top_pad, 12.0f, bottom_pad);
}

void App::change_lead_agent(const std::string& name) {
    if (name == lead_agent_) return;
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish the current run before switching agent");
        return;
    }
    lead_agent_ = name;
    // Another agent means another set of instructions, so it starts its own session.
    session_id_.clear();
    refresh_lead_agent();
    save_profile();
    const auto* lead = lead_agent();
    set_status(lead_agent_ + (lead && lead->orchestrator ? " selected · it can delegate to the other agents" : " selected · it works alone")
        + " · the next prompt starts a new session");
}

// Attributes and their values, proposed while typing between the two --- lines of a definition.
void App::complete_agent(const char* prefix) {
    const auto editor = id("agent.editor");
    int line_number = 0, column = 0;
    Rtext_editor_get_cursor(editor, &line_number, &column);
    const char* content = Rtext_editor_get_line(editor, line_number);
    if (!content) return;
    const std::string line = content;
    const int start = column - static_cast<int>(std::strlen(prefix ? prefix : ""));
    if (start < 0 || start > static_cast<int>(line.size())) return;
    for (const auto& item : agent_completions(Rtext_editor_get_text(editor), line_number, line.substr(0, static_cast<size_t>(start)))) {
        Rtext_editor_add_completion(editor, item.text.c_str(), item.detail.c_str());
    }
}

// The reference beside the editor; its text ships as ui/docs/agents.md.
void App::toggle_agent_docs() {
    const auto drawer = id("agent.docs");
    const bool open = Rwidget_get_visibility(drawer) != R_VISIBLE;
    if (open && !*Rlabel_get_text(id("agent.docs.text"))) {
        std::string text;
        try {
            text = read_file(catalog_.directory().parent_path() / "docs" / "agents.md");
        } catch (const std::exception&) {
            text = "The agent reference was not found in this installation.";
        }
        Rlabel_set_markdown(id("agent.docs.text"), R_TRUE);
        Rlabel_set_text(id("agent.docs.text"), text.c_str());
    }
    Rwidget_set_visibility(drawer, open ? R_VISIBLE : R_COLLAPSED);
    set_active_view(id("agents.views"), 0);
    set_status(open ? "Format guide open · Ctrl+Space in the attributes lists what can be written" : "Format guide closed");
}

void App::refresh_lists() {
    refresh_lead_agent();
    const auto agent_query = lowercase(Rtext_input_get_text(id("agent.search")));
    const auto note_query = lowercase(Rtext_input_get_text(id("notes.search")));
    agent_rows_.clear();
    note_rows_.clear();
    Rlist_view_clear_items(id("agents"));
    // The person's own first; the two Stellar keeps for Automata stand last, and say whose they are.
    for (const bool kept : {false, true}) for (int i = 0; i < static_cast<int>(agents_.size()); ++i) {
        const auto& agent = agents_[i];
        if (built_in_agent(agent.name) != kept) continue;
        if (!agent_query.empty() && lowercase(agent.name + " " + agent.description).find(agent_query) == std::string::npos) continue;
        agent_rows_.push_back(i);
        Rlist_view_add_item(id("agents"), kept ? (agent.name + "  ·  Stellar's").c_str() : agent.name.c_str());
    }
    Rlabel_set_text(id("agents.empty"), agents_.empty() ? "No agent definitions yet." : "No agent definitions match your search.");
    Rwidget_set_visibility(id("agents.empty"), agent_rows_.empty() ? R_VISIBLE : R_COLLAPSED);
    const bool no_open_agent = current_agent_ < 0 || current_agent_ >= static_cast<int>(agents_.size());
    Rwidget_set_visibility(id("agent.empty"), no_open_agent ? R_VISIBLE : R_COLLAPSED);

    Rlist_view_clear_items(id("wiki"));
    for (int i = 0; i < static_cast<int>(notes_.size()); ++i) {
        const auto& note = notes_[i];
        if (!note_query.empty() && lowercase(note.title + " " + note.content).find(note_query) == std::string::npos) continue;
        note_rows_.push_back(i);
        Rlist_view_add_item(id("wiki"), note.title.c_str());
    }
    // With no notes the list and the editor give way to a centered explanation and New note; a
    // search that finds nothing keeps the editor and says so above the empty list.
    Rwidget_set_visibility(id("notes.empty"), notes_.empty() ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("notes.body"), notes_.empty() ? R_COLLAPSED : R_VISIBLE);
    const bool no_match = !notes_.empty() && note_rows_.empty();
    if (no_match) Rlabel_set_text(id("notes.nomatch"), ("No notes match “" + shortened(Rtext_input_get_text(id("notes.search")), 24) + "”").c_str());
    Rwidget_set_visibility(id("notes.nomatch"), no_match ? R_VISIBLE : R_COLLAPSED);
    refresh_threads();
}

// A monochrome icon from ui/icons, loaded once; drawn in the text colour by the image that shows it.
Rid App::agent_kind_icon(bool orchestrator, const std::string& category) {
    if (orchestrator) return icon_texture("team");
    return category.empty() ? R_INVALID_ID : icon_texture("kind-" + lowercase(category));
}

// The sign of one agent: the one it was given, or that of its kind; one that has neither is an astronaut.
Rid App::agent_sign(const AgentDefinition& agent) {
    if (!agent.icon.empty()) return icon_texture(agent.icon);
    const auto kind = agent_kind_icon(agent.orchestrator, agent.category);
    return Rtexture_is_valid(kind) ? kind : icon_texture("nav-agents");
}

std::string App::agent_sign_name(const AgentDefinition& agent) const {
    if (!agent.icon.empty()) return agent.icon;
    if (agent.orchestrator) return "team";
    return agent.category.empty() ? std::string("nav-agents") : "kind-" + lowercase(agent.category);
}

Rid App::icon_texture(const std::string& name) {
    if (const auto found = icon_textures_.find(name); found != icon_textures_.end()) return found->second;
    Rid texture = R_INVALID_ID;
    try {
        const auto bytes = read_file(catalog_.directory().parent_path() / "icons" / (name + ".png"));
        int width = 0, height = 0;
        if (auto* pixels = Rimage_decode(bytes.data(), bytes.size(), &width, &height)) {
            texture = Rtexture_create_from_pixels(pixels, width, height);
            Rpixels_free(pixels);
        }
    } catch (const std::exception&) {
    }
    return icon_textures_[name] = texture;
}

// One row per chat: the title opens it, and each row carries its own Rename and Archive.
void App::refresh_threads() {
    // It leaves Endurance first; without Endurance the header's New chat is enough.
    Rlabel_set_text(id("threads.new.label"), "New outside");
    Rwidget_set_visibility(id("threads.new"), encore_.on && Rwidget_get_visibility(id("navigation.list.header")) == R_VISIBLE ? R_VISIBLE : R_COLLAPSED);
    threads_dirty_ = false;
    const auto list = id("threads.rows");
    if (!Rwidget_is_valid(list)) return;
    const auto query = lowercase(Rtext_input_get_text(id("navigation.search")));
    // The row that holds the keyboard focus gets it back after the rebuild, and so does a row whose
    // rename just ended; otherwise every refresh would drop a keyboard user out of the list.
    std::string focused_thread;
    bool focused_more = false;
    for (size_t row = 0; row < thread_row_widgets_.size() && row < thread_rows_.size(); ++row) {
        const auto& widgets = thread_row_widgets_[row];
        if (Rwidget_is_valid(widgets.open) && Rwidget_is_focused(widgets.open)) focused_thread = thread_rows_[row];
        else if (Rwidget_is_valid(widgets.more) && Rwidget_is_focused(widgets.more)) focused_thread = thread_rows_[row], focused_more = true;
    }
    if (Rwidget_is_valid(thread_rename_input_) && Rwidget_is_focused(thread_rename_input_)) focused_thread = thread_rename_shown_;
    thread_rename_input_ = R_INVALID_ID;
    thread_rows_.clear();
    Rwidget_clear_children(list);
    // The heading is shared with Agents and Notes; it only names chats while chats are shown.
    if (active_view(id("left.tabs")) == 0) Rlabel_set_text(id("threads.section"), show_archived_ ? "Archived" : "Recent");
    Rlabel_set_text(id("threads.view.label"), show_archived_ ? "Active" : "Archived");
    Rwidget_set_tooltip(id("threads.view"), show_archived_ ? "Show active conversations" : "Show archived conversations");
    const bool busy = lead_process_->running() || wiki_process_->running();
    const auto handle = [&](size_t row) { return reinterpret_cast<void*>(static_cast<std::uintptr_t>(row)); };
    const auto row_of = [](Rid widget) { return static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget))); };
    static_cast<void>(row_of);
    thread_row_widgets_.clear();
    for (const auto& thread : thread_store_.threads()) {
        if (thread.archived != show_archived_) continue;
        // Chats in Endurance live there (its section lists them), not in Recent chats.
        if (in_endurance(thread.id)) continue;
        // An automaton's own talks live on its page (Automata), each heartbeat with a link to its talk.
        if (automaton_talk(thread)) continue;
        if (!query.empty() && lowercase(thread.title).find(query) == std::string::npos) continue;
        const auto row = thread_rows_.size();
        thread_rows_.push_back(thread.id);
        const bool current = thread.id == current_thread_id_;
        const auto line = Rwidget_add_child(list, Rwidget_create(R_WIDGET_OVERLAY));
        if (thread.id == renaming_thread_) {
            thread_row_widgets_.push_back({});
            const auto input = Rwidget_add_child(line, Rwidget_create(R_WIDGET_TEXT_INPUT));
            Rslot_set_halign(input, R_HALIGN_FILL);
            Rwidget_set_size(input, -1.0f, 32.0f);
            Rtext_input_set_text(input, thread.title.c_str());
            Rtext_input_select_all(input);
            Rwidget_set_accessible_name(input, "New name for this chat");
            Rwidget_set_tooltip(input, "Enter saves the name · Esc keeps the old one");
            Rtext_input_set_committed_callback(input, [](Rid field, const char* text, void* user) {
                auto& app = *static_cast<App*>(user);
                static_cast<void>(field);
                app.pending_thread_rename_ = text ? text : "";
                app.threads_dirty_ = true;
            }, this);
            Rwidget_set_event_callback(input, [](Rid, const REvent* event, void* user) -> int {
                auto& app = *static_cast<App*>(user);
                if (event->type == R_EVENT_KEY_DOWN && event->key == R_KEY_ESCAPE) {
                    app.renaming_thread_.clear();
                    app.threads_dirty_ = true;
                    return R_TRUE;
                }
                return R_FALSE;
            }, this);
            Rwidget_focus(input);
            thread_rename_input_ = input;
            thread_rename_shown_ = thread.id;
            continue;
        }
        // The title and the chat's state or age; a running or failed chat reads without opening it.
        std::string suffix;
        const auto* background = encore_run(thread.id);
        const bool landed = thread.id == landed_thread_ && std::chrono::steady_clock::now() < landed_until_;
        if (current && busy) suffix = "running";
        else if (background && !background->finished) suffix = "running";
        else if (landed) suffix = "landed";
        else if (background) suffix = background->failed ? "failed" : "done";
        else if (current ? last_run_failed_ : thread.failed) suffix = "failed";
        else if (thread_asks(thread)) suffix = "needs you";
        else suffix = relative_age(thread.updated_at);
        // The open chat wears the same tint as the destination above; chats picked with Ctrl+click
        // a stronger one.
        const bool selected = thread_selected(thread.id);
        const auto open = Rwidget_add_child(line, controls::row_button(32.0f, 8.0f, current || selected));
        if (selected && !current) {
            Rwidget_set_color_role(open, R_COLOR_CONTROL, R_COLOR_SELECTION, 1.0f);
            Rwidget_set_color_role(open, R_COLOR_CONTROL_HOVERED, R_COLOR_SELECTION, 1.0f);
            Rwidget_set_color(open, R_COLOR_CONTROL_BORDER, 0.0f, 0.0f, 0.0f, 0.0f);
            Rwidget_set_metric(open, R_METRIC_BORDER_WIDTH, 0.0f);
        }
        Rslot_set_halign(open, R_HALIGN_FILL);
        // (its 8px of padding start the title 16 from the rail's edge, under the nav icons)
        const auto text = Rwidget_add_child(open, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(text, 8);
        Rwidget_set_hit_testable(text, R_FALSE);
        Rslot_set_halign(text, R_HALIGN_FILL);
        Rslot_set_valign(text, R_VALIGN_CENTER);
        const bool forged = automaton_chat_sign(text, thread) != R_INVALID_ID;
        const auto title = Rwidget_add_child(text, Rlabel_create(shortened(thread.title, forged ? 23 : 26).c_str()));
        Rslot_set_fill(title, 1);
        Rwidget_set_hit_testable(title, R_FALSE);
        // A working chat carries a small moon in orbit (paint_row_orbit); one that just landed, a check.
        if (suffix == "running" || suffix == "landed") {
            const auto sign = Rwidget_add_child(text, Rwidget_create(R_WIDGET_CUSTOM));
            Rwidget_set_size(sign, 12.0f, 12.0f);
            Rwidget_set_hit_testable(sign, R_FALSE);
            Rwidget_set_accessible_hidden(sign, R_TRUE);
            Rslot_set_valign(sign, R_VALIGN_CENTER);
            if (suffix == "running") {
                Rcustom_set_paint_callback(sign, [](Rid widget, RPainter* painter, float width, float height, void*) {
                    paint_row_orbit(widget, painter, width, height);
                }, this);
            } else {
                // It draws itself as the run lands.
                Rcustom_set_paint_callback(sign, [](Rid widget, RPainter* painter, float width, float height, void* user) {
                    float accent[4];
                    Rwidget_get_color(widget, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
                    const auto landed = static_cast<App*>(user)->landed_until_ - std::chrono::seconds(5);
                    const float t = Raccessibility_get_reduce_motion() ? 1.0f : std::chrono::duration<float>(std::chrono::steady_clock::now() - landed).count() / 0.55f;
                    paint_check(painter, width * 0.5f, height * 0.5f, 16.0f, t, accent);
                    if (t < 1.0f) Rwindow_request_redraw(Rwidget_get_window(widget));
                }, this);
            }
        }
        // (shown as "finished", the word the run's own line uses: "Finished in 6s")
        const auto age = Rwidget_add_child(text, Rlabel_create(suffix == "landed" ? "finished" : suffix.c_str()));
        Rlabel_set_text_size(age, 12);
        if (suffix == "failed") set_label_danger(age, true);
        else if (suffix == "needs you") Rwidget_set_color_role(age, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        else if (suffix == "landed") {
            Rwidget_set_color_role(age, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
        } else Rwidget_set_class(age, "muted");
        Rwidget_set_hit_testable(age, R_FALSE);
        Rslot_set_valign(age, R_VALIGN_CENTER);
        Rwidget_set_tooltip(open, thread.title.c_str());
        Rwidget_set_accessible_name(open, (thread.title + (forged ? ", a talk with the forge of Automata, " : ", ") + suffix).c_str());
        Rwidget_set_user_handle(open, handle(row));
        Rbutton_set_clicked_callback(open, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            if (at < app.thread_rows_.size()) app.pending_thread_open_ = app.thread_rows_[at];
        }, this);
        // A right click anywhere on the row opens the same menu at the pointer.
        // A left drag takes the chat to Encore; Ctrl+click selects it (thread_row_drag).
        Rwidget_set_event_callback(open, [](Rid button, const REvent* event, void* user) -> int {
            if (event->type == R_EVENT_KEY_DOWN) return thread_row_key(button, event, user);
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            if (event->button != R_MOUSE_RIGHT || event->type != R_EVENT_MOUSE_DOWN) {
                if (at >= app.thread_rows_.size()) return R_FALSE;
                const auto& thread = app.thread_rows_[at];
                const auto* saved = app.thread_store_.find(thread);
                return app.thread_row_drag(button, event, thread, saved ? saved->title : std::string("Chat"));
            }
            if (at < app.thread_rows_.size()) {
                app.pending_thread_menu_ = app.thread_rows_[at];
                app.thread_menu_at_pointer_ = true;
                app.thread_menu_x_ = event->x;
                app.thread_menu_y_ = event->y;
            }
            return R_TRUE;
        }, this);
        // Three dots take the age's place while the pointer is on the row; they open the row's menu.
        const auto more = Rwidget_add_child(line, controls::button("\xC2\xB7\xC2\xB7\xC2\xB7", controls::Button::Inline));
        Rwidget_set_size(more, 30.0f, controls::height(controls::Button::Inline));
        Rwidget_set_metric(more, R_METRIC_PADDING_X, 0.0f);
        Rslot_set_halign(more, R_HALIGN_RIGHT);
        Rslot_set_valign(more, R_VALIGN_CENTER);
        Rslot_set_padding(more, 0.0f, 0.0f, 4.0f, 0.0f);
        Rwidget_set_tooltip(more, show_archived_ ? "Restore (or press the Menu key on the chat)" : "Rename or archive (or right-click the chat, or press the Menu key)");
        Rwidget_set_accessible_name(more, ("Actions for " + thread.title).c_str());
        Rwidget_set_user_handle(more, handle(row));
        Rwidget_set_visibility(more, R_HIDDEN);
        Rbutton_set_clicked_callback(more, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            if (at < app.thread_rows_.size()) app.pending_thread_menu_ = app.thread_rows_[at];
        }, this);
        Rwidget_set_event_callback(more, thread_row_key, this);
        thread_row_widgets_.push_back({open, more, age});
        if (thread.id == focused_thread) {
            // Hidden dots cannot take the focus, so they are shown first.
            if (focused_more) Rwidget_set_visibility(more, R_VISIBLE), Rwidget_set_opacity(age, 0.0f);
            Rwidget_focus(focused_more ? more : open);
        }
    }
    const bool empty = thread_rows_.empty();
    const auto empty_text = !query.empty() ? "No matching chats" : show_archived_ ? "No archived chats"
        : encore_.on ? "No chats outside the side-by-side view · New starts one" : "No chats yet";
    Rlabel_set_text(id("threads.empty"), empty_text);
    Rwidget_set_visibility(id("threads.empty"), empty ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("threads"), empty ? R_COLLAPSED : R_VISIBLE);
    // Search and Archived wait for a first chat: with none (archived ones included) they find nothing.
    const bool any = !thread_store_.threads().empty();
    if (any != has_chats_) {
        has_chats_ = any;
        refresh_navigation();
    }
}

// The keyboard's way to a chat row's actions: the Menu key or Shift+F10 opens the row's menu under
// its dots, and F2 starts Rename. Set on the row and on its dots.
int App::thread_row_key(Rid widget, const REvent* event, void* user) {
    if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
    auto& app = *static_cast<App*>(user);
    const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(widget)));
    if (at >= app.thread_rows_.size()) return R_FALSE;
    const bool plain = !(event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER));
    if (event->key == R_KEY_MENU || (event->key == R_KEY_F10 && (event->modifiers & R_MOD_SHIFT) && plain)) {
        app.pending_thread_menu_ = app.thread_rows_[at];
        app.thread_menu_at_pointer_ = false;
        return R_TRUE;
    }
    if (event->key == R_KEY_F2 && plain && !(event->modifiers & R_MOD_SHIFT) && !app.show_archived_) {
        app.renaming_thread_ = app.thread_rows_[at];
        app.threads_dirty_ = true;
        return R_TRUE;
    }
    return R_FALSE;
}

// What a row's buttons asked for, carried out after the click has returned.
void App::pump_threads() {
    // The dots show on the row under the pointer, and stay while that row's menu is open.
    const auto hovered = Rwindow_get_hovered_widget(window_);
    for (size_t row = 0; row < thread_row_widgets_.size() && row < thread_rows_.size(); ++row) {
        const auto& widgets = thread_row_widgets_[row];
        if (!Rwidget_is_valid(widgets.more)) continue;
        // Keyboard focus on the row counts as the pointer does, so Tab reaches the dots.
        const bool show = hovered == widgets.open || hovered == widgets.more || thread_rows_[row] == thread_menu_thread_ ||
            Rwidget_is_focused(widgets.open) || Rwidget_is_focused(widgets.more);
        if ((Rwidget_get_visibility(widgets.more) == R_VISIBLE) == show) continue;
        Rwidget_set_visibility(widgets.more, show ? R_VISIBLE : R_HIDDEN);
        Rwidget_set_opacity(widgets.age, show ? 0.0f : 1.0f);
    }
    if (!thread_menu_thread_.empty() && Rwidget_is_valid(thread_menu_) && Rwidget_get_visibility(thread_menu_) != R_VISIBLE) thread_menu_thread_.clear();
    if (!pending_thread_menu_.empty()) {
        const auto thread_id = std::exchange(pending_thread_menu_, {});
        const bool at_pointer = std::exchange(thread_menu_at_pointer_, false);
        const auto found = std::find(thread_rows_.begin(), thread_rows_.end(), thread_id);
        if (found != thread_rows_.end()) {
            if (Rwidget_is_valid(thread_menu_)) Rwidget_destroy(thread_menu_);
            thread_menu_ = Rwidget_create(R_WIDGET_MENU);
            thread_menu_thread_ = thread_menu_target_ = thread_id;
            // Compact rows with an icon each, so the menu reads as part of the sidebar it opens over.
            Rwidget_set_metric(thread_menu_, R_METRIC_ROW_HEIGHT, 28.0f);
            const auto add = [&](const char* text, const char* icon, RMenuItemClickedCallback clicked) {
                const auto item = Rmenu_add_item(thread_menu_, text);
                if (const auto texture = icon_texture(icon); texture != R_INVALID_ID) Rmenu_item_set_icon(item, texture, 0.0f, 0.0f, 1.0f, 1.0f, R_TRUE);
                Rmenu_item_set_clicked_callback(item, clicked, this);
            };
            if (thread_id != current_thread_id_) {
                add("Open", "nav-chat", [](Rid, void* user) {
                    auto& app = *static_cast<App*>(user);
                    app.pending_thread_open_ = (app.thread_menu_thread_.clear(), app.thread_menu_target_);
                });
            }
            if (!show_archived_) {
                add("Open side by side", "encore", [](Rid, void* user) {
                    auto& app = *static_cast<App*>(user);
                    const auto thread = (app.thread_menu_thread_.clear(), app.thread_menu_target_);
                    app.encore_pending_.push_back([&app, thread] {
                        auto* group = app.encore_.active_group();
                        if (app.encore_.on && group && encore_show(*group, thread)) app.encore_focus(group->focus, -1);
                        else app.encore_drop(thread, -1);
                    });
                });
            }
            if (!show_archived_) {
                add("Rename", "edit", [](Rid, void* user) {
                    auto& app = *static_cast<App*>(user);
                    app.renaming_thread_ = (app.thread_menu_thread_.clear(), app.thread_menu_target_);
                    app.threads_dirty_ = true;
                });
            }
            Rmenu_add_separator(thread_menu_);
            add(show_archived_ ? "Restore" : "Archive", "archive", [](Rid, void* user) {
                auto& app = *static_cast<App*>(user);
                app.pending_thread_archive_ = (app.thread_menu_thread_.clear(), app.thread_menu_target_);
            });
            float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
            Rwidget_get_rect(thread_row_widgets_[static_cast<size_t>(found - thread_rows_.begin())].more, &x, &y, &width, &height);
            // Right-aligned under the dots, so the menu stays inside the sidebar: over the sidebar's
            // edge the resize handle below takes the click and the item never fires.
            float menu_width = 0.0f, menu_height = 0.0f;
            Rwidget_get_desired_size(thread_menu_, &menu_width, &menu_height);
            if (at_pointer) Rmenu_open(thread_menu_, window_, thread_menu_x_, thread_menu_y_);
            else Rmenu_open(thread_menu_, window_, std::max(8.0f, x + width - menu_width), y + height + 4.0f);
        }
    }
    if (!pending_thread_open_.empty()) {
        const auto thread_id = std::exchange(pending_thread_open_, {});
        renaming_thread_.clear();
        if (!encore_thread_selection_.empty()) {
            encore_thread_selection_.clear();
            refresh_thread_selection();
        }
        // In Encore a chat opens in the focused place (where it is, if it has one); outside it, a
        // chat that is working moves to the background instead of blocking the switch.
        auto* group = encore_.active_group();
        if (encore_.on && group) {
            if (encore_show(*group, thread_id)) encore_focus(group->focus, -1);
            else encore_drop(thread_id, group->focus);
        } else if (lead_process_->running() || wiki_process_->running() || encore_run(thread_id)) {
            switch_chat(thread_id);
            if (current_thread_id_ == thread_id) set_status("Opened · the chat you left keeps working; its row shows when it finishes");
        } else {
            open_thread(thread_id);
        }
    }
    if (!pending_thread_archive_.empty()) {
        renaming_thread_.clear();
        archive_thread(std::exchange(pending_thread_archive_, {}));
    }
    if (!renaming_thread_.empty() && !pending_thread_rename_.empty()) {
        rename_thread(std::exchange(renaming_thread_, {}), std::exchange(pending_thread_rename_, {}));
    }
    pending_thread_rename_.clear();
    if (threads_dirty_) refresh_threads();
}

// A name the person typed. The knowledge curator only replaces automatic titles, so it stays.
void App::rename_thread(const std::string& thread_id, const std::string& title) {
    std::string clean;
    for (const char c : title) clean += c == '\n' || c == '\r' || c == '\t' ? ' ' : c;
    const auto first = clean.find_first_not_of(' ');
    const auto last = clean.find_last_not_of(' ');
    clean = first == std::string::npos ? std::string() : clean.substr(first, last - first + 1);
    if (clean.size() > 80) clean.resize(80);
    threads_dirty_ = true;
    if (clean.empty()) return;
    if (thread_id == current_thread_id_) save_thread();
    auto* thread = thread_store_.find(thread_id);
    threads_dirty_ = true;  // saving the open chat redraws the list with the old name
    if (!thread || thread->title == clean) return;
    thread->title = clean;
    thread_store_.save();
    if (thread_id == current_thread_id_) {
        run_title_ = clean;
        Rlabel_set_text(id("run.title"), shortened(run_title_, 36).c_str());
        Rwidget_set_tooltip(id("run.title"), run_title_.c_str());
    }
    set_status("Chat renamed · " + shortened(clean, 40));
}

void App::toggle_archived_threads() {
    show_archived_ = !show_archived_;
    refresh_threads();
    set_status(show_archived_ ? "Archived conversations · select one to restore" : "Active conversations");
}

void App::archive_selected_thread() {
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish the current run before archiving or restoring conversations");
        return;
    }
    // From the command palette or a shortcut: the chat on screen.
    if (current_thread_id_.empty()) {
        set_status(show_archived_ ? "Use the restore button on an archived chat" : "Open a chat to archive it");
        return;
    }
    archive_thread(current_thread_id_);
}

void App::archive_thread(const std::string& thread_id) {
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish the current run before archiving or restoring conversations");
        return;
    }
    if (thread_id == current_thread_id_) save_thread();
    auto* thread = thread_store_.find(thread_id);
    if (!thread) return;
    if (thread->archived) {
        thread->archived = false;
        thread_store_.save();
        show_archived_ = false;
        open_thread(thread_id);
        set_status("Conversation restored to active chats");
        return;
    }
    thread->archived = true;
    thread_store_.save();
    if (thread_id == current_thread_id_) {
        current_thread_id_.clear();
        thread_messages_.clear();
        recovery_store_.clear_draft();
        reset_session();
        set_active_view(id("center.tabs"), 0);
        Rwidget_focus(id("composer"));
    }
    refresh_threads();
    set_status("Conversation archived · open Archived to restore it");
}

// Replaces an automatic title with the one the knowledge curator proposed. A title the user has
// already changed is left alone: only titles still equal to the prompt-derived one are replaced.
void App::apply_agent_title(const std::string& proposed) {
    // The title comes from model output: keep one line, collapse spacing, and cap it at six words
    // through the same cleanup as prompt-derived titles.
    auto title = proposed;
    for (auto& c : title) {
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    }
    title = conversation_title(title);
    if (title == "New conversation") return;
    while (!title.empty() && (title.back() == '.' || title.back() == ' ' || title.back() == '"')) title.pop_back();
    while (!title.empty() && (title.front() == '"' || title.front() == ' ')) title.erase(0, 1);
    if (title.empty() || thread_messages_.empty()) return;
    const auto first = std::find_if(thread_messages_.begin(), thread_messages_.end(), [](const auto& message) { return message.user; });
    if (first == thread_messages_.end() || run_title_ != shortened(conversation_title(first->text), 48)) return;
    run_title_ = shortened(title, 48);
    Rlabel_set_text(id("run.title"), shortened(run_title_, 36).c_str());
    Rwidget_set_tooltip(id("run.title"), run_title_.c_str());
    save_thread();
    try {
        // Re-stage the episode under the new name; the curator result below reads staged writes.
        workspace_.stage_run_episode(session_id_, run_title_, harness_name(), transcript_text_, "completed");
    } catch (const std::exception&) {
    }
}

void App::save_thread() {
    if (thread_messages_.empty()) return;
    if (current_thread_id_.empty()) {
        static int sequence = 0;
        current_thread_id_ = "thread-" + std::to_string(std::time(nullptr)) + "-" + std::to_string(++sequence);
    }
    ConversationThread thread;
    thread.id = current_thread_id_;
    thread.title = run_title_.empty() ? "New conversation" : run_title_;
    thread.session_id = session_id_;
    thread.transcript = transcript_text_;
    thread.harness = harness_;
    thread.agent = lead_agent_;
    thread.updated_at = std::time(nullptr);
    thread.failed = last_run_failed_;
    thread.settled = question_settled_;
    if (const auto* saved = thread_store_.find(current_thread_id_)) {
        thread.archived = saved->archived;
        // Saving on switch, close, or restore is not activity: keep the time of the last real change
        // so recency order and the "5m" age in the chat list stay truthful.
        const bool unchanged = saved->messages.size() == thread_messages_.size() && saved->title == thread.title &&
            saved->session_id == thread.session_id && saved->transcript == thread.transcript && saved->failed == thread.failed &&
            saved->has_last_run_close == stored_run_close_.has_value() &&
            (!stored_run_close_ || saved->last_run_close.checkpoint_id == stored_run_close_->checkpoint_id) &&
            saved->last_run_error == (last_run_failed_ ? thread_run_error_ : "");
        if (unchanged) thread.updated_at = saved->updated_at;
    }
    thread.messages = thread_messages_;
    thread.has_last_run_close = stored_run_close_.has_value();
    if (stored_run_close_) thread.last_run_close = *stored_run_close_;
    thread.last_run_error = last_run_failed_ ? thread_run_error_ : "";
    thread_store_.upsert(std::move(thread));
    thread_store_.save();
    core_->notify_thread_changed(current_thread_id_);
    refresh_threads();
}

void App::new_thread() {
    // A run in the chat being left keeps working in the background, as when switching chats.
    if (lead_process_->running() || wiki_process_->running()) {
        if (!active_mission_id_.empty()) {
            set_status("This chat is working in a worktree · finish it before starting a new chat");
            return;
        }
        save_thread();
        detach_run(true);
    }
    save_thread();
    current_thread_id_.clear();
    thread_messages_.clear();
    recovery_store_.clear_draft();
    reset_session();
    show_archived_ = false;
    refresh_threads();
    set_active_view(id("center.tabs"), 0);
    Rwidget_focus(id("composer"));
    set_status(encore_.on ? "New chat · your other chats keep their places"
                          : "New chat · previous conversations are saved in Recent chats");
}

void App::open_thread(const std::string& thread_id) {
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish the current run before switching threads");
        return;
    }
    // A chat whose run went on in the background comes back with that run, whichever way it is
    // opened (a tab come back to, the place restored, a row of the list). Shown from what was saved
    // instead, its next message started a second run beside the first, and each wrote the chat over
    // the other: an answer and the message after it were lost.
    const auto working = std::find_if(encore_runs_.begin(), encore_runs_.end(), [&](const auto& run) {
        return run->root == workspace_.root() && run->thread_id == thread_id;
    });
    if (working != encore_runs_.end()) {
        auto run = std::move(*working);
        encore_runs_.erase(working);
        save_thread();
        attach_run(*run);
        threads_dirty_ = true;
        return;
    }
    const auto* saved = thread_store_.find(thread_id);
    if (!saved) return;
    if (saved->archived) {
        set_status("Restore this conversation before opening it");
        return;
    }
    const bool restored_failed = saved->failed;
    show_archived_ = false;
    const auto thread = *saved;
    save_thread();
    reset_session();
    switch_step("chat:reset");
    current_thread_id_ = thread.id;
    session_id_ = thread.session_id;
    transcript_text_ = thread.transcript;
    run_title_ = thread.title;
    harness_ = thread.harness;
    // A chat saved before the picker existed was with the orchestrator.
    lead_agent_ = thread.agent.empty() ? "orchestrator" : thread.agent;
    thread_messages_ = thread.messages;
    thread_run_error_ = thread.last_run_error;
    question_settled_ = thread.settled;
    question_mark_.clear();
    stored_run_close_.reset();
    run_close_from_storage_ = false;
    run_close_checkpoint_id_.clear();
    last_prompt_.clear();
    last_images_.clear();
    for (auto it = thread_messages_.rbegin(); it != thread_messages_.rend(); ++it) {
        if (!it->user) continue;
        last_prompt_ = it->text;
        for (size_t index = 0; index < it->images.size(); ++index) {
            ImageAttachment image;
            image.path = it->images[index];
            image.number = index < it->image_numbers.size() ? it->image_numbers[index] : static_cast<int>(index) + 1;
            last_images_.push_back(std::move(image));
        }
        break;
    }
    if (restored_failed) {
        std::string error_text;
        for (const auto& message : thread_messages_) {
            if (message.role == "RUN ERROR" || message.role == "START ERROR") {
                error_text = message.text;
                break;
            }
        }
        if (error_text.empty()) error_text = thread.last_run_error;
        if (!error_text.empty()) {
            thread_run_error_ = error_text;
            const bool has_error_message = std::any_of(thread_messages_.begin(), thread_messages_.end(),
                [](const auto& message) { return message.role == "RUN ERROR" || message.role == "START ERROR"; });
            if (!has_error_message) turns::failure(thread_messages_, error_text);
        }
    }
    Rcombo_box_set_selected(id("harness"), static_cast<int>(harness_));
    Rcombo_box_set_selected(id("settings.harness"), static_cast<int>(harness_));
    switch_step("chat:state");
    clear_transcript();
    switch_step("chat:clear");
    latest_close_index_ = static_cast<size_t>(-1);
    render_thread_messages(&thread);
    switch_step("chat:render");
    // Message heights are only final after the next layout, so scroll to the end again then.
    // The chat opens at its end: the reader does not watch it scroll down from the top.
    transcript_follow_frames_ = 3;
    transcript_jump_ = true;
    update_context_summary();
    Rlabel_set_text(id("run.title"), shortened(run_title_, 36).c_str());
    Rwidget_set_tooltip(id("run.title"), run_title_.c_str());
    refresh_lead_agent();
    // A chat whose last run failed comes back as failed, not as a finished run.
    last_run_failed_ = restored_failed;
    set_run_state(thread_messages_.empty() ? "READY" : restored_failed ? "ERROR" : "COMPLETE");
    if (!thread_messages_.empty()) {
        // Usage is reported per run and is not stored with the thread.
        run_receipt_unrecorded_ = true;
        run_receipt_active_ = false;
        refresh_run_receipt();
        refresh_activity_panel();
    }
    switch_step("chat:receipt+activity");
    refresh_threads();
    switch_step("chat:thread-list");
    set_active_view(id("center.tabs"), 0);
    switch_step("chat:view");
    if (!checkpoint_store_.checkpoints().empty() && checkpoint_store_.checkpoints().front().status == "interrupted") {
        for (auto it = thread_messages_.rbegin(); it != thread_messages_.rend(); ++it) {
            if (it->user) {
                last_prompt_ = it->text;
                break;
            }
        }
        Rwidget_set_visibility(id("run.retry"), last_prompt_.empty() ? R_COLLAPSED : R_VISIBLE);
        set_status("Interrupted run recovered · Retry when ready");
        return;
    }
    set_status("Conversation restored · the next prompt resumes this thread");
}

void App::reset_session() {
    lead_process_->stop();
    wiki_process_->stop();
    clear_images();
    queued_prompt_.clear();
    queued_tesseract_ = false;
    queued_tesseract_context_.clear();
    run_tesseract_ = false;
    run_tesseract_context_.clear();
    tesseract_context_override_.reset();
    last_prompt_.clear();
    last_run_failed_ = false;
    run_elapsed_seconds_ = 0.0;
    displayed_elapsed_seconds_ = -1;
    current_action_ = "Waiting for a task";
    Rwidget_set_visibility(id("run.retry"), R_COLLAPSED);
    hide_error_retry();
    // Nothing is running after a reset; a run left working in another tab took its Stop with it.
    Rwidget_set_visibility(id("run.stop"), R_COLLAPSED);
    Rwidget_set_visibility(id("run.timing"), R_COLLAPSED);
    update_queue();
    update_run_timer();
    session_id_.clear();
    transcript_text_.clear();
    run_title_.clear();
    current_thread_id_.clear();
    thread_messages_.clear();
    current_message_ = R_INVALID_ID;
    pending_message_ = R_INVALID_ID;
    activity_expander_ = R_INVALID_ID;
    activity_failed_label_ = R_INVALID_ID;
    retire_run_close();
    stored_run_close_.reset();
    run_close_from_storage_ = false;
    run_close_checkpoint_id_.clear();
    thread_run_error_.clear();
    activity_rows_ = R_INVALID_ID;
    current_text_.clear();
    tool_activity_status_.clear();
    tool_started_.clear();
    activity_kinds_.clear();
    active_checks_.clear();
    activity_count_ = 0;
    activity_failed_ = 0;
    saw_delta_ = false;
    // A pending knowledge proposal belongs to the workspace, not to the conversation: starting or
    // switching chats keeps it, including its unreviewed wiki edits (only graph writes are stored
    // on disk, so resetting it here silently dropped the Markdown changes).
    refresh_proposal_bar();
    clear_transcript();
    show_chat_empty();
    Rlabel_set_text(id("run.title"), "New chat");
    // An empty conversation has not run yet; open_thread sets the restored state afterwards.
    set_run_state("READY");
    Rwidget_set_enabled(id("harness"), R_TRUE);
    Rwidget_set_enabled(id("run.mode"), R_TRUE); Rwidget_set_enabled(id("model.select"), R_TRUE); Rwidget_set_enabled(id("effort.select"), R_TRUE);
    reset_graph();
    if (!proposal_) {
        const auto staged = workspace_.knowledge().staged();
        // Unreviewed wiki edits saved by an earlier session come back with the staged graph writes.
        std::vector<std::pair<std::string, std::string>> saved_edits;
        std::string saved_summary;
        try {
            const auto path = workspace_.root() / ".stellar" / "pending-wiki-edits.json";
            if (std::filesystem::exists(path)) {
                const auto data = nlohmann::json::parse(read_file(path));
                saved_summary = data.value("summary", "");
                for (const auto& edit : data.at("edits")) saved_edits.emplace_back(edit.at("path"), edit.at("content"));
            }
        } catch (const std::exception&) {
            saved_edits.clear();
        }
        if (!saved_edits.empty()) {
            try {
                proposal_ = workspace_.validate_proposal(saved_summary.empty() ? "Suggested wiki updates" : saved_summary, saved_edits, staged);
                refresh_proposal_bar();
            } catch (const std::exception&) {
                proposal_.reset();
            }
        }
        if (!proposal_ && !staged.empty()) {
            const auto episodes = static_cast<size_t>(std::count_if(staged.begin(), staged.end(), [](const auto& operation) {
                return operation.entity_type == "episode";
            }));
            const auto summary = episodes == staged.size()
                ? (episodes == 1 ? std::string("1 run memory") : std::to_string(episodes) + " run memories") + " from earlier work, waiting for your review"
                : counted(staged.size(), "knowledge record") + " from earlier work, waiting for your review";
            proposal_ = workspace_.validate_proposal(summary, {}, staged);
            refresh_proposal_bar();
        }
    }
}

void App::recover() {
    if (!recovery_store_.draft().empty()) {
        Rtext_editor_set_text(id("composer"), recovery_store_.draft().c_str());
        update_context_summary();
    }
    int recovered = 0;
    int conflicts = 0;
    const auto root = std::filesystem::weakly_canonical(workspace_.root());
    for (const auto& editor : recovery_store_.editors()) {
        const auto candidate = std::filesystem::weakly_canonical(editor.path);
        if (candidate != root && std::mismatch(root.begin(), root.end(), candidate.begin()).first != root.end()) {
            ++conflicts;
            continue;
        }
        if (editor.kind == "code") {
            if (!std::filesystem::is_regular_file(candidate) || read_file(candidate) != editor.saved_content) {
                ++conflicts;
                continue;
            }
            open_code_file(candidate);
            Rtext_editor_set_text(id("code.editor"), editor.content.c_str());
            current_code_modified_ = true;
            set_primary_live(id("code.save"), true);
            code_autosave_pending_ = true;
            code_autosave_due_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(900);
            Rlabel_set_text(id("code.path"), (std::filesystem::relative(candidate, root).string() + " •").c_str());
        } else {
            if (editor.kind == "agent") {
                const auto found = std::find_if(agents_.begin(), agents_.end(), [&](const auto& agent) { return agent.path == candidate; });
                if (found == agents_.end() || found->content != editor.saved_content) {
                    ++conflicts;
                    continue;
                }
                open_agent(static_cast<int>(found - agents_.begin()));
                Rtext_editor_set_text(id("agent.editor"), editor.content.c_str());
                current_agent_modified_ = true;
                agent_autosave_pending_ = true;
                agent_autosave_due_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(900);
                Rlabel_set_text(id("agent.path"), (std::filesystem::relative(candidate, root).string() + " •").c_str());
            } else {
                const auto found = std::find_if(notes_.begin(), notes_.end(), [&](const auto& note) { return note.path == candidate; });
                if (found == notes_.end() || found->content != editor.saved_content) {
                    ++conflicts;
                    continue;
                }
                open_note(static_cast<int>(found - notes_.begin()));
                Rtext_editor_set_text(id("note.editor"), editor.content.c_str());
                current_note_modified_ = true;
                set_primary_live(id("note.save"), current_note_modified_);
                note_autosave_pending_ = true;
                note_autosave_due_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(900);
                Rlabel_set_text(id("note.path"), (std::filesystem::relative(candidate, root).string() + " •").c_str());
            }
        }
        ++recovered;
    }
    if (recovered > 0) set_status("Recovered " + counted(static_cast<size_t>(recovered), "editor backup") + " and the current draft");
    if (conflicts > 0) set_status("Recovery preserved aside · " + counted(static_cast<size_t>(conflicts), "file") + " changed on disk");
}

void App::schedule_recovery_save() {
    recovery_save_pending_ = true;
    recovery_save_due_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(900);
}

void App::pump_recovery() {
    if (!recovery_save_pending_ || std::chrono::steady_clock::now() < recovery_save_due_) return;
    recovery_save_pending_ = false;
    recovery_store_.set_draft(Rtext_editor_get_text(id("composer")));
    if (current_code_modified_ && !current_code_path_.empty()) {
        recovery_store_.set_editor("code", current_code_path_, Rtext_editor_get_text(id("code.editor")), read_file(current_code_path_));
    }
    if (current_agent_modified_ && current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size())) {
        recovery_store_.set_editor("agent", agents_[current_agent_].path, Rtext_editor_get_text(id("agent.editor")), agents_[current_agent_].content);
    }
    if (current_note_modified_ && current_note_ >= 0 && current_note_ < static_cast<int>(notes_.size())) {
        recovery_store_.set_editor("note", notes_[current_note_].path, Rtext_editor_get_text(id("note.editor")), notes_[current_note_].content);
    }
}

// Node headers and pin colours come from the theme on screen. An idle node takes the hovered-control tone, a raised
// surface, so a graph of them does not compete with the view's primary action; the accent marks a running node, and
// Success or Danger a finished one.
static void set_node_role(Rid graph, int node, Rid themed, RColorRole role) {
    float color[4];
    Rwidget_get_color(themed, role, &color[0], &color[1], &color[2], &color[3]);
    Rnode_graph_set_node_color(graph, node, color[0], color[1], color[2]);
    if (role == R_COLOR_ACCENT) Rnode_graph_set_node_active_color(graph, node, color[0], color[1], color[2]);
}

// The role of a node from its status line: "LEAD · RUNNING", "Explore · running", "LEAD · ERROR", "… · complete".
static RColorRole node_status_role(const char* status) {
    const std::string text = lowercase(status ? status : "");
    if (text.find("running") != std::string::npos) return R_COLOR_ACCENT;
    if (text.find("error") != std::string::npos || text.find("failed") != std::string::npos) return R_COLOR_DANGER;
    if (text.find("complete") != std::string::npos) return R_COLOR_SUCCESS;
    return R_COLOR_CONTROL_HOVERED;
}

void App::reset_graph() {
    crew_.clear();
    Rwidget_set_visibility(id("activity.orbit"), R_COLLAPSED);
    subagent_nodes_.clear();
    subagent_status_.clear();
    Rwidget_clear_children(id("activity.rows"));
    update_run_usage();
    Rbutton_set_text(id("graph.toggle"), "Open the crew map");
    Rlabel_set_text(id("activity.harness"), (std::string(harness_name()) + " · workspace session").c_str());
    auto graph = id("graph");
    Rnode_graph_clear(graph);
    Rnode_graph_set_read_only(graph, R_TRUE);
    Rnode_graph_set_flow_visible(graph, R_FALSE);
    float accent[4];
    Rwidget_get_color(Rwindow_get_content(window_), R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    Rnode_graph_set_type_color(graph, "agent", accent[0], accent[1], accent[2]);
    lead_node_ = Rnode_graph_add_node(graph, lead_agent_.empty() ? "Lead" : lead_agent_.c_str(), 70, 40);
    set_node_role(graph, lead_node_, Rwindow_get_content(window_), R_COLOR_CONTROL_HOVERED);
    Rnode_graph_set_node_active_color(graph, lead_node_, accent[0], accent[1], accent[2]);
    Rnode_graph_set_node_deletable(graph, lead_node_, R_FALSE);
    auto lead_content = Rwidget_create(R_WIDGET_VBOX);
    Rpanel_set_spacing(lead_content, 4);
    Rwidget_set_min_size(lead_content, 180, 0);
    auto lead_status = Rwidget_add_child(lead_content, Rlabel_create("LEAD · READY"));
    Rlabel_set_text_size(lead_status, 12);
    auto lead_detail = Rwidget_add_child(lead_content, Rlabel_create("Waiting for a task"));
    Rlabel_set_text_size(lead_detail, 12);
    Rwidget_set_color_role(lead_detail, R_COLOR_TEXT, R_COLOR_TEXT_DISABLED, 1.0f);
    Rnode_graph_set_node_content(graph, lead_node_, lead_content);
    Rlabel_set_text(id("graph.selection"), "Select an agent to see its role and status");
    lead_output_ = Rnode_graph_add_output(graph, lead_node_, "delegate", "agent");
    Rnode_graph_frame_all(graph);
    update_graph_summary();
    refresh_activity_panel();
}

void App::load_demo() {
    set_run_state("DEMO · ACTIVE");
    Rlabel_set_text(id("run.title"), "Trace the authentication boundary");
    Rlabel_set_text(id("run.subtitle"), "Demonstration data · no Claude process is running");
    add_message("YOU", "Trace token expiry across the API and core repositories, then record the decision in the wiki.", true);
    add_message("ORCHESTRATOR", "I found the expiry check in the shared session validator. I’m delegating a focused review and regression check before proposing a change.");
    ClaudeEvent review;
    review.kind = EventKind::SubagentStarted;
    review.tool_id = "demo-review";
    review.name = "code-reviewer";
    review.detail = "Inspect the session boundary";
    add_subagent(review);
    ClaudeEvent tests = review;
    tests.tool_id = "demo-tests";
    tests.name = "test-runner";
    tests.detail = "Check token expiry regressions";
    add_subagent(tests);
    Rnode_graph_set_node_badge(id("graph"), subagent_nodes_["demo-tests"], "18/24");
    Rnode_graph_set_node_active(id("graph"), lead_node_, R_TRUE);
    Rnode_graph_set_flow_visible(id("graph"), R_TRUE);

    const auto& home = notes_.front();
    proposal_ = WikiProposal{
        "Demonstration proposal: add a navigation link to the workspace Home note.",
        {{"Home.md", home.content, home.content + "\n## Recent decisions\n\n- [[Session Expiry]] — refresh at the shared authentication boundary\n"}}
    };
    refresh_proposal_bar();
    queued_prompt_ = "Run the authentication regression checks.";
    update_queue();
    set_status("Demonstration workspace · no agent or wiki process is active");
}

const char* App::harness_name() const { return harness_label(harness_); }

void App::select_harness(Harness harness) { change_harness(static_cast<int>(harness)); }

void App::select_run_mode(int index) { change_run_mode(index); }

void App::select_watch_checks(bool enabled) {
    watch_checks_ = enabled;
    Rbutton_set_text(id("verification.watch"), enabled ? "Watching" : "Watch checks");
    save_profile();
}

void App::update_composer_focus() {
    const bool glass = (theme_index_ >= 14 && theme_index_ <= 18) || theme_index_ == 21;
    const bool focused = Rwidget_is_focused(id("composer"));
    Rwidget_set_opacity(id("composer.shell"), glass && !focused ? 0.82f : 1.0f);
    // The editors draw no focus ring of their own (their Focus colour is cleared in create), so
    // the outline of the surface around them takes the theme's Focus colour instead.
    for (int composer = 0; composer < 11; ++composer) {   // (every one of kComposers, app_composer.cpp)
        const char* editor = composer_editor(composer);
        const char* shell = composer_shell(composer);
        if (Rwidget_is_focused(id(editor))) {
            // (on a light ground the full accent outline is a heavy frame: there it is a tint of it)
            const bool light = theme_index_ == 4 || theme_index_ == 5 || theme_index_ == 8 || theme_index_ == 11 || theme_index_ == 13 || theme_index_ == 20;
            Rwidget_set_color_role(id(shell), R_COLOR_BORDER, R_COLOR_FOCUS, light ? 0.45f : 1.0f);
        } else {
            Rwidget_clear_color(id(shell), R_COLOR_BORDER);
        }
    }
}

void App::select_theme(int index) {
    static const char* names[] = {
        "StellarIDE", "LedgerLight", "LedgerHighContrast", "MillerPlanet", "MannPlanet", "EdmundsPlanet",
        "Gargantua", "LedgerHighContrastLight", "MillerPlanetLight", "MannPlanetDark", "EdmundsPlanetDark", "GargantuaLight",
        "EarthPlanet", "EarthPlanetLight", "EarthPlanetGlass", "MillerPlanetGlass", "MannPlanetGlass", "EdmundsPlanetGlass", "GargantuaGlass",
        "Wormhole", "WormholeLight", "WormholeGlass"
    };
    static const char* labels[] = {
        "Ledger Dark", "Ledger Light", "High Contrast Dark", "Miller's Planet Dark", "Mann's Planet Light", "Edmunds' Planet Light",
        "Gargantua Dark", "High Contrast Light", "Miller's Planet Light", "Mann's Planet Dark", "Edmunds' Planet Dark", "Gargantua Light",
        "Earth Dark", "Earth Light", "Earth Glass", "Miller's Planet Glass", "Mann's Planet Glass", "Edmunds' Planet Glass", "Gargantua Glass",
        "Wormhole Dark", "Wormhole Light", "Wormhole Glass"
    };
    if (index < 3 || index == 7 || index > 21) {
        set_status("Only the Interstellar worlds are available");
        return;
    }
    if (!Rtheme_use(names[index])) {
        set_status("Theme could not be loaded");
        return;
    }
    {
        // The toolkit's own tooltip is dark in every base, light themes included. Stellar's tooltips
        // belong to the theme on screen: the popup surface with the theme's text colour.
        float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
        Rtheme_get_color(R_COLOR_POPUP, &r, &g, &b, &a);
        const bool glass = std::string(names[index]).find("Glass") != std::string::npos;
        Rtheme_set_color(R_COLOR_TOOLTIP, r, g, b, glass ? std::min(a, 0.8f) : 1.0f);
        Rtheme_get_color(R_COLOR_TEXT, &r, &g, &b, &a);
        Rtheme_set_color(R_COLOR_TOOLTIP_TEXT, r, g, b, 1.0f);
    }
    theme_index_ = index;
    apply_fonts();  // a theme comes with Raven's font; the chosen one goes back on
    Rwidget_set_theme(Rwindow_get_content(window_), names[index]);
    update_composer_focus();
    update_file_tree_icons();
    Rlabel_set_text(id("theme.current.label"), labels[index]);
    Rwidget_set_user_handle(id("theme.current.art"), reinterpret_cast<void*>(static_cast<intptr_t>(index + 1)));
    Rwidget_invalidate(id("theme.current.art"));
    // The empty chat's planet is the world's: it follows a change of world.
    if (Rwidget_is_valid(chat_empty_) && Rwidget_get_child_count(chat_empty_) > 0) {
        const auto planet = Rwidget_get_child(chat_empty_, 0);
        Rwidget_set_user_handle(planet, reinterpret_cast<void*>(static_cast<intptr_t>(index + 1)));
        Rwidget_invalidate(planet);
    }
    static const char* family_labels[] = {"Earth", "Miller's Planet", "Mann's Planet", "Edmunds' Planet", "Gargantua", "Wormhole"};
    const int family = theme_family(index);
    const int finish = theme_finish(index);
    if (Rwidget_get_visibility(id("theme.gallery")) != R_VISIBLE || theme_gallery_.family() != family) {
        theme_gallery_.set_family(family, Rwidget_get_visibility(id("theme.gallery")) == R_VISIBLE);
    }
    theme_gallery_.set_finish(finish);
    Rlabel_set_text(id("theme.gallery.family"), family_labels[family]);
    Rlabel_set_text(id("theme.gallery.position"), (std::to_string(family + 1) + " / 6").c_str());
    controls::set_segment(id("theme.gallery.dark"), finish == 0);
    controls::set_segment(id("theme.gallery.light"), finish == 1);
    controls::set_segment(id("theme.gallery.glass"), finish == 2);
    Rwidget_set_accessible_name(id("theme.carousel"), (family_labels[family] + std::string(" preview, ") + std::to_string(family + 1) + " of 6").c_str());
    Rwidget_invalidate(id("theme.carousel"));
    // Settings' button and the header's are one switch, between dark and light: a sun on Dark, a moon
    // otherwise. Glass is chosen under Browse themes.
    Rwidget_set_visibility(id("appearance.sun"), finish == 0 ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("appearance.moon"), finish != 0 ? R_VISIBLE : R_COLLAPSED);
    const auto words = std::string("Switch to ") + (finish == 0 ? "light" : "dark");
    Rlabel_set_text(id("settings.appearance.label"), words.c_str());
    Rwidget_set_accessible_name(id("settings.appearance.toggle"), words.c_str());
    if (const auto texture = icon_texture(finish == 0 ? "sun" : "moon"); Rtexture_is_valid(texture)) Rimage_set_texture(id("settings.appearance.icon"), texture);
    const char* flip = finish == 0 ? "Switch to the light theme" : "Switch to the dark theme";
    Rwidget_set_tooltip(id("appearance.toggle"), (std::string(flip) + " · Glass is under Browse themes in Settings").c_str());
    Rwidget_set_accessible_name(id("appearance.toggle"), flip);
    const auto content = Rwindow_get_content(window_);
    const auto transcript = id("transcript");
    for (int i = 0; i < Rwidget_get_child_count(transcript); ++i) {
        auto card = Rwidget_get_child(transcript, i);
        const auto tag = Rwidget_get_user_handle(card);
        if (tag == reinterpret_cast<void*>(2)) continue;
        // The transcript also holds the empty state, activity rows and frames; only message cards are Borders.
        if (Rwidget_get_type(card) != R_WIDGET_BORDER) continue;
        apply_message_style(card, tag != nullptr);
    }
    refresh_reactions();
    encore_layout(true);
    refresh_encore_sidebar();
    threads_dirty_ = true;
    float accent[4];
    Rwidget_get_color(content, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
    const auto graph = id("graph");
    Rnode_graph_set_type_color(graph, "agent", accent[0], accent[1], accent[2]);
    Rnode_graph_set_type_color(id("endurance.graph"), "context", accent[0], accent[1], accent[2]);
    // Each node keeps the role its status line names, in the new theme's colours.
    const auto recolor = [&](int node) {
        const auto node_content = Rnode_graph_get_node_content(graph, node);
        const bool has_status = Rwidget_is_valid(node_content) && Rwidget_get_child_count(node_content) > 0;
        set_node_role(graph, node, content, node_status_role(has_status ? Rlabel_get_text(Rwidget_get_child(node_content, 0)) : ""));
        Rnode_graph_set_node_active_color(graph, node, accent[0], accent[1], accent[2]);
    };
    if (Rnode_graph_get_node_count(graph) > lead_node_) recolor(lead_node_);
    for (const auto& [tool, node] : subagent_nodes_) {
        if (Rnode_graph_get_node_count(graph) > node) recolor(node);
    }
    update_workflow_canvas_colors();
    refresh_endurance_node_states();
    Rwidget_invalidate(id("memory.canvas"));
    Rwidget_invalidate(id("endurance.graph"));
    Rwidget_invalidate(id("graph"));
    Rwidget_invalidate(id("tesseract.canvas"));
    refresh_navigation();
    save_profile();
    workspace_tabs_dirty_ = true;  // tab status colours come from the theme
    code_origins_dirty_ = tree_dots_dirty_ = true;   // in the theme's accent
    style_diff(id("review.diff"));
    style_diff(id("watch.diff"));
    {
        Rwidget_set_color_role(id("watch.dot"), R_COLOR_PANEL, R_COLOR_ACCENT, 1.0f);
    }
    refresh_review_files();      // rows hold the colours they were built with
    refresh_review_comments();
    // The header's ground and line, as the theme gives them; the bar itself is made clear and
    // paint_workspace_glue lays them around the active workspace's tab.
    const auto header = id("app.header");
    Rwidget_clear_color(header, R_COLOR_HEADER);
    Rwidget_clear_color(header, R_COLOR_SEPARATOR);
    Rwidget_get_color(header, R_COLOR_HEADER, &header_fill_[0], &header_fill_[1], &header_fill_[2], &header_fill_[3]);
    Rwidget_get_color(header, R_COLOR_SEPARATOR, &header_line_[0], &header_line_[1], &header_line_[2], &header_line_[3]);
    Rwidget_set_color(header, R_COLOR_HEADER, 0.0f, 0.0f, 0.0f, 0.0f);
    Rwidget_set_color(header, R_COLOR_SEPARATOR, 0.0f, 0.0f, 0.0f, 0.0f);
    restyle_captain();
}

// The header's appearance button steps through the finishes of the current world: Dark, Light,
// Glass, then Dark again. The family (Earth, Miller…) stays.
void App::toggle_appearance() {
    select_theme(theme_index(theme_family(theme_index_), (theme_finish(theme_index_) + 1) % 3));
}

// The header's switch: Dark to Light, and Light or Glass back to Dark, in the same world.
void App::flip_appearance() {
    select_theme(theme_index(theme_family(theme_index_), theme_finish(theme_index_) == 0 ? 1 : 0));
}

void App::open_theme_gallery() {
    remember_overlay_focus();
    Rwidget_set_visibility(id("run.setup"), R_COLLAPSED);
    Rwidget_set_visibility(id("recall.palette"), R_COLLAPSED);
    Rwidget_set_visibility(id("command.palette"), R_COLLAPSED);
    theme_gallery_.set_family(theme_family(theme_index_), false);
    theme_gallery_.set_finish(theme_finish(theme_index_));
    Rwidget_set_visibility(id("theme.gallery"), R_VISIBLE);
    // It opens out of the status bar's planet, the control that names the world.
    {
        float gx = 0.0f, gy = 0.0f, gw = 0.0f, gh = 0.0f, px = 0.0f, py = 0.0f, pw = 0.0f, ph = 0.0f;
        Rwidget_get_rect(Rwindow_get_content(window_), &gx, &gy, &gw, &gh);
        Rwidget_get_rect(id("theme.current.art"), &px, &py, &pw, &ph);
        if (gw > 0.0f && gh > 0.0f && pw > 0.0f) {
            Rwidget_set_transition_origin(id("theme.gallery"), (px + pw * 0.5f - gx) / gw, (py + ph * 0.5f - gy) / gh);
        }
    }
    Rwidget_play_transition(id("theme.gallery"), R_TRANSITION_ZOOM, 0.0f);
    Rwidget_focus(id("theme.carousel"));
    Rwidget_invalidate(id("theme.carousel"));
}

void App::close_theme_gallery() {
    Rwidget_set_visibility(id("theme.gallery"), R_COLLAPSED);
    if (!restore_overlay_focus()) Rwidget_focus(id("theme.current"));
}

// The world in front is already on (moving applies it): choosing it closes the gallery on it.
void App::choose_theme_gallery() {
    close_theme_gallery();
    set_status(std::string(Rlabel_get_text(id("theme.gallery.family"))) + " · " +
               (theme_finish(theme_index_) == 0 ? "Dark" : theme_finish(theme_index_) == 1 ? "Light" : "Glass") + " is your world");
}

void App::move_theme_gallery(int delta) {
    const int family = theme_gallery_.move(delta, !Raccessibility_get_reduce_motion());
    select_theme(theme_index(family, theme_finish(theme_index_)));
}

std::string App::current_model() const {
    if (harness_ == Harness::Copilot) return profile_store_.data.copilot_model;
    if (harness_ == Harness::Antigravity) return profile_store_.data.antigravity_model;
    if (harness_plain(harness_)) return {};   // (Grok and Cursor: the model set in the CLI itself)
    if (harness_ == Harness::Codex) return profile_store_.data.codex_model;
    return harness_ == Harness::KimiCode ? profile_store_.data.kimi_model : profile_store_.data.claude_model;
}

std::string App::current_effort() const {
    if (harness_ == Harness::Antigravity) return profile_store_.data.antigravity_effort;
    if (harness_plain(harness_)) return {};
    if (harness_ == Harness::Codex) return profile_store_.data.codex_effort;
    return harness_ == Harness::KimiCode ? profile_store_.data.kimi_effort : profile_store_.data.claude_effort;
}

namespace {

} // namespace

// The models and efforts each harness offers. Copilot's model names change with GitHub's catalogue,
// so it offers its own default (the one set in Copilot itself) rather than names that may break; Grok
// and Cursor likewise use the model chosen in their own CLI (grok models, cursor-agent models). Codex's
// and Antigravity's are the ones their CLI last listed for the account.
std::vector<std::string> harness_models(Harness harness) {
    if (harness == Harness::KimiCode) return {"", "kimi-code/kimi-for-coding", "kimi-code/kimi-for-coding-highspeed", "kimi-code/k3", "kimi-code/k3-256k", "kimi-code/k3.1-pro", "kimi-code/k3.1-pro-highspeed"};
    if (harness == Harness::Antigravity) {
        std::vector<std::string> models{""};
        for (const auto& one : antigravity_models()) models.push_back(one.first);
        return models;
    }
    if (harness_plain(harness)) return {""};
    if (harness == Harness::Codex) {   // (the ones this account has, as Codex last listed them)
        std::vector<std::string> models{""};
        for (const auto& one : codex_models()) models.push_back(one.first);
        return models;
    }
    return {"", "sonnet", "opus", "haiku"};
}
std::vector<std::string> harness_model_labels(Harness harness) {
    if (harness == Harness::KimiCode) return {"Default model", "K2.8 Preview", "K2.7 Code Highspeed", "K3", "K3-256k", "K3.1 Pro", "K3.1 Pro Highspeed · 2x usage"};
    if (harness == Harness::Copilot) return {"Copilot's default model"};
    if (harness == Harness::Grok) return {"Grok's default model"};
    if (harness == Harness::Cursor) return {"Cursor's default model"};
    if (harness == Harness::Antigravity) {
        std::vector<std::string> labels{"Antigravity's default model"};
        for (const auto& one : antigravity_models()) labels.push_back(one.second);
        return labels;
    }
    if (harness == Harness::Codex) {
        std::vector<std::string> labels{"Default model"};
        for (const auto& one : codex_models()) labels.push_back(one.second);
        return labels;
    }
    return {"Default model", "Sonnet", "Opus", "Haiku"};
}
std::vector<std::string> harness_efforts(Harness harness) {
    if (harness == Harness::KimiCode) return {"", "low", "high", "max"};
    if (harness == Harness::Antigravity) return {"", "low", "medium", "high", "xhigh"};
    if (harness_plain(harness)) return {""};
    return {"", "low", "medium", "high", "xhigh", "max"};
}
std::vector<std::string> harness_effort_labels(Harness harness) {
    if (harness == Harness::KimiCode) return {"Default effort", "Low", "High", "Max"};
    if (harness == Harness::Antigravity) return {"Default effort", "Low", "Medium", "High", "XHigh"};
    if (harness_plain(harness)) return {"Default effort"};
    return {"Default effort", "Low", "Medium", "High", "XHigh", "Max"};
}

void App::refresh_model_controls() {
    refresh_send_button(false);
    if (harness_ == Harness::Antigravity) ask_antigravity_models();
    const auto models = harness_models(harness_);
    const auto model_labels = harness_model_labels(harness_);
    const auto efforts = harness_efforts(harness_);
    const auto effort_labels = harness_effort_labels(harness_);
    Rcombo_box_clear_items(id("model.select"));
    for (const auto& label : model_labels) Rcombo_box_add_item(id("model.select"), label.c_str());
    Rcombo_box_clear_items(id("effort.select"));
    for (const auto& label : effort_labels) Rcombo_box_add_item(id("effort.select"), label.c_str());
    const auto model = std::find(models.begin(), models.end(), current_model());
    const auto effort = std::find(efforts.begin(), efforts.end(), current_effort());
    Rcombo_box_set_selected(id("model.select"), model == models.end() ? 0 : static_cast<int>(std::distance(models.begin(), model)));
    Rcombo_box_set_selected(id("effort.select"), effort == efforts.end() ? 0 : static_cast<int>(std::distance(efforts.begin(), effort)));
    refresh_run_setup_summary();
}

// A composer control that says its current choice and opens a picker: the choice, then a small chevron.
Rid App::make_chip(Rid button, bool quiet) {
    const auto content = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(content, 6.0f);
    Rwidget_set_hit_testable(content, R_FALSE);
    Rslot_set_valign(content, R_VALIGN_CENTER);
    const auto label = Rwidget_add_child(content, Rlabel_create(""));
    if (quiet) Rwidget_set_class(label, "muted");
    Rwidget_set_hit_testable(label, R_FALSE);
    Rslot_set_valign(label, R_VALIGN_CENTER);
    const auto chevron = Rwidget_add_child(content, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(chevron, 11.0f, 11.0f);
    Rwidget_set_hit_testable(chevron, R_FALSE);
    Rwidget_set_accessible_hidden(chevron, R_TRUE);
    Rimage_set_tint_text(chevron, R_TRUE);
    Rwidget_set_opacity(chevron, 0.5f);
    Rslot_set_valign(chevron, R_VALIGN_CENTER);
    if (const auto texture = icon_texture("chevron"); texture != R_INVALID_ID) Rimage_set_texture(chevron, texture);
    return label;
}

// What the next run will use, in the words of the pickers: the model (or the harness while the
// model is its default), then the effort and the mode only when they are not the defaults.
Rid App::brand_mark_for(std::string_view text, bool* tinted) const {
    const auto starts = [&](std::string_view word) { return text.substr(0, word.size()) == word; };
    const char* name = starts("Claude") ? "third-party/claude" : starts("Kimi") ? "third-party/kimi"
        : (starts("Copilot") || starts("GitHub Copilot")) ? "third-party/copilot" : starts("Codex") ? "third-party/codex"
        : starts("Grok") ? "third-party/grok" : starts("Cursor") ? "third-party/cursor" : starts("Antigravity") ? "third-party/antigravity" : nullptr;
    if (tinted) *tinted = name && starts("Claude") == false && starts("Kimi") == false;
    return name ? const_cast<App*>(this)->icon_texture(name) : R_INVALID_ID;
}

// Each item of a list that names a harness gets that harness's mark in the open list.
void App::mark_brand_items(Rid combo) {
    if (!Rwidget_is_valid(combo)) return;
    for (int i = 0; i < Rcombo_box_get_item_count(combo); ++i) {
        bool tinted = false;
        const auto mark = brand_mark_for(Rcombo_box_get_item_text(combo, i), &tinted);
        if (Rtexture_is_valid(mark)) Rcombo_box_set_item_icon(combo, i, mark, tinted ? R_TRUE : R_FALSE);
    }
}

Rid App::harness_mark(Harness harness) {
    return icon_texture(harness == Harness::KimiCode ? "third-party/kimi" : harness == Harness::Copilot ? "third-party/copilot" : harness == Harness::Codex ? "third-party/codex"
        : harness == Harness::Grok ? "third-party/grok" : harness == Harness::Cursor ? "third-party/cursor" : harness == Harness::Antigravity ? "third-party/antigravity" : "third-party/claude");
}

// The harness's mark leads a setup chip, before the model or harness name.
Rid App::lead_with_mark(Rid label) {
    const auto mark = Rwidget_create(R_WIDGET_IMAGE);
    Rwidget_set_size(mark, 14.0f, 14.0f);
    Rwidget_set_hit_testable(mark, R_FALSE);
    Rwidget_set_accessible_hidden(mark, R_TRUE);
    Rslot_set_valign(mark, R_VALIGN_CENTER);
    Rwidget_insert_child(Rwidget_get_parent(label), mark, 0);
    return mark;
}

void App::refresh_harness_marks() {
    // Claude's and Kimi's marks keep their own colours; Copilot's and Codex's are of one colour
    // (black or white), so they are drawn white and take the theme's text colour.
    const auto apply = [&](Rid image, Harness harness) {
        const auto mark = harness_mark(harness);
        if (!Rwidget_is_valid(image) || !Rtexture_is_valid(mark)) return;
        Rimage_set_texture(image, mark);
        Rimage_set_tint_text(image, harness_mark_tinted(harness) ? R_TRUE : R_FALSE);
    };
    for (const auto image : {run_setup_mark_, tesseract_setup_mark_, sprite_setup_mark_, score_setup_mark_, stage_setup_mark_, place_setup_mark_, id("harness.mark")}) apply(image, harness_);
    const auto setting = Rcombo_box_get_selected(id("settings.harness"));
    apply(id("settings.harness.mark"), harness_at(setting));
}

// The run setup chip's words for a harness, from the stored choices: a side-by-side place whose
// chat uses another harness says that harness's model and effort, as its chip would when live.
std::string App::run_setup_summary(Harness harness) const {
    const auto& data = profile_store_.data;
    const std::string model = harness == Harness::Copilot ? data.copilot_model : harness == Harness::Antigravity ? data.antigravity_model : harness_plain(harness) ? std::string() : harness == Harness::Codex ? data.codex_model
        : harness == Harness::KimiCode ? data.kimi_model : data.claude_model;
    const std::string effort = harness == Harness::Antigravity ? data.antigravity_effort : harness_plain(harness) ? std::string() : harness == Harness::Codex ? data.codex_effort
        : harness == Harness::KimiCode ? data.kimi_effort : data.claude_effort;
    const auto label_of = [](const std::vector<std::string>& values, const std::vector<std::string>& labels,
                             const std::string& value) -> std::string {
        const auto at = std::find(values.begin(), values.end(), value);
        const auto index = at == values.end() ? 0 : static_cast<size_t>(std::distance(values.begin(), at));
        if (index == 0 || index >= labels.size()) return {};
        std::string label = labels[index];
        // "K3.1 Pro Highspeed · 2x usage": the note after the name belongs to the list, not here.
        if (const auto note = label.find(" \xC2\xB7 "); note != std::string::npos) label.erase(note);
        return label;
    };
    std::string summary = label_of(harness_models(harness), harness_model_labels(harness), model);
    if (summary.empty()) summary = harness_label(harness);
    if (const auto chosen = label_of(harness_efforts(harness), harness_effort_labels(harness), effort); !chosen.empty())
        summary += " \xC2\xB7 " + chosen;
    if (run_mode_ != RunMode::Build) summary += run_mode_ == RunMode::Ask ? " \xC2\xB7 Ask" : " \xC2\xB7 Review";
    return summary;
}

void App::refresh_run_setup_summary() {
    const std::string summary = run_setup_summary(harness_);
    Rlabel_set_text(run_setup_summary_, summary.c_str());
    // Side-by-side places keep their drawing while only moved, so their chips follow here.
    for (const auto& preview : encore_previews_)
        if (Rwidget_is_valid(preview.setup)) Rlabel_set_text(preview.setup, run_setup_summary(preview.harness).c_str());
    Rwidget_set_accessible_name(id("run.setup.toggle"), ("Run setup: " + summary).c_str());
    refresh_harness_marks();
    static const char* const modes[] = {"Changes files, runs commands and checks its work.", "Reads the project and answers. Changes nothing.", "Reads the project and reports problems. Changes nothing."};
    Rlabel_set_text(id("run.mode.words"), modes[std::clamp(static_cast<int>(run_mode_), 0, 2)]);
    fill_run_mind();
}

void App::change_model(int index) {
    if (lead_process_->running() || wiki_process_->running()) {
        refresh_model_controls();
        set_status("Finish the active run before changing model");
        return;
    }
    const auto values = harness_models(harness_);
    if (index < 0 || index >= static_cast<int>(values.size())) return;
    if (harness_ == Harness::Grok || harness_ == Harness::Cursor) return;   // (their own default is the one choice)
    auto& stored = harness_ == Harness::Copilot ? profile_store_.data.copilot_model : harness_ == Harness::Antigravity ? profile_store_.data.antigravity_model : harness_ == Harness::Codex ? profile_store_.data.codex_model
        : harness_ == Harness::KimiCode ? profile_store_.data.kimi_model : profile_store_.data.claude_model;
    stored = values[index];
    save_profile();
    set_status(index == 0 ? std::string(harness_name()) + " default model selected" : "Model selected · " + stored);
}

void App::change_effort(int index) {
    if (lead_process_->running() || wiki_process_->running()) {
        refresh_model_controls();
        set_status("Finish the active run before changing effort");
        return;
    }
    const auto values = harness_efforts(harness_);
    if (index < 0 || index >= static_cast<int>(values.size())) return;
    if (harness_plain(harness_) && harness_ != Harness::Antigravity) return;  // (Copilot, Grok and Cursor offer no effort setting here)
    auto& stored = harness_ == Harness::Antigravity ? profile_store_.data.antigravity_effort : harness_ == Harness::Codex ? profile_store_.data.codex_effort : harness_ == Harness::KimiCode ? profile_store_.data.kimi_effort : profile_store_.data.claude_effort;
    stored = values[index];
    save_profile();
    set_status(index == 0 ? "Default reasoning effort selected" : "Reasoning effort selected · " + stored);
}

void App::change_harness(int index) {
    const auto selected = harness_at(index);
    if (selected == harness_) return;
    // A pending knowledge proposal belongs to the workspace and survives a harness change.
    if (lead_process_->running() || wiki_process_->running()) {
        Rcombo_box_set_selected(id("harness"), static_cast<int>(harness_));
        Rcombo_box_set_selected(id("settings.harness"), static_cast<int>(harness_));
        set_status("Finish the current run before switching harness");
        return;
    }
    harness_ = selected;
    Rcombo_box_set_selected(id("harness"), index);
    Rcombo_box_set_selected(id("settings.harness"), index);
    session_id_.clear();
    current_message_ = R_INVALID_ID;
    current_text_.clear();
    saw_delta_ = false;
    reset_graph();
    refresh_model_controls();
    refresh_lead_agent();
    set_run_state("READY");
    save_profile();
    set_status(std::string(harness_name()) + " selected · the next prompt starts a new session");
}

void App::change_run_mode(int index) {
    index = std::clamp(index, 0, 2);
    if (lead_process_->running() || wiki_process_->running()) {
        Rcombo_box_set_selected(id("run.mode"), static_cast<int>(run_mode_));
        set_status("Finish the active run before changing mode");
        return;
    }
    const auto previous = run_mode_;
    run_mode_ = static_cast<RunMode>(index);
    Rcombo_box_set_selected(id("run.mode"), index);
    if (previous != run_mode_) session_id_.clear();
    static const char* descriptions[] = {
        "Build mode · code changes, verification, checkpoints, and memory review",
        "Ask mode · read-only answers with no checkpoint or memory review",
        "Review mode · read-only findings with no checkpoint or memory review"
    };
    save_profile();
    refresh_chat_empty();
    set_status(descriptions[index]);
}

void App::open_settings() {
    const auto current = active_view(id("center.tabs"));
    const auto current_more = active_view(id("more.tabs"));
    if (current == 3 && current_more == 1) return;
    settings_return_tab_ = current;
    settings_return_more_tab_ = current_more;
    refresh_storage();
    set_sidebar_visibility(false, false);
    Rcombo_box_set_selected(id("settings.harness"), static_cast<int>(harness_));
    Rwidget_set_enabled(id("settings.harness"), !lead_process_->running() && !wiki_process_->running());
    refresh_zoom_controls();
    refresh_voice_settings();
    refresh_share_network();
    refresh_share_service();
    refresh_share();
    set_active_view(id("more.tabs"), 1);
    set_active_view(id("center.tabs"), 3);
    Rwidget_focus(id("settings.close"));
    if (!lead_process_->running() && !wiki_process_->running()) set_status("");
}

void App::close_settings() {
    if (active_view(id("center.tabs")) != 3 || active_view(id("more.tabs")) != 1) return;
    const auto destination = settings_return_tab_ >= 0 && settings_return_tab_ <= 5 ? settings_return_tab_ : 0;
    set_active_view(id("center.tabs"), destination);
    if (destination == 3) set_active_view(id("more.tabs"), settings_return_more_tab_);
    if (destination == 0) Rwidget_focus(id("composer"));
    else if (destination == 1) Rwidget_focus(id(current_code_path_.empty() ? "workspace.files" : "code.editor"));
    else if (destination == 2) Rwidget_focus(id("graph"));
    else if (destination == 4) Rwidget_focus(id("proposal.diff"));
    else if (destination == 5) Rwidget_focus(id("tesseract.composer"));
    else if (destination == 3 && settings_return_more_tab_ == 0) Rwidget_focus(id("agent.editor"));
    else if (destination == 3 && settings_return_more_tab_ == 2) Rwidget_focus(id("memory.canvas"));
    else if (destination == 3 && settings_return_more_tab_ == 3) Rwidget_focus(id("mission.cards.scroll"));
    set_status("Settings closed");
}

void App::toggle_settings() {
    if (active_view(id("center.tabs")) == 3 && active_view(id("more.tabs")) == 1) close_settings();
    else open_settings();
}

namespace {

// The fonts Stellar ships (ui/fonts, each under the SIL Open Font License, ui/fonts/licenses), with
// a bold file for Markdown and headings. The Roboto families are Raven's own, built in.
struct FontFamily {
    const char* name;
    const char* regular;
    const char* bold;
};
constexpr FontFamily kInterfaceFonts[] = {
    {"Figtree", "Figtree-Regular.ttf", "Figtree-Bold.ttf"},
    {"Inter", "Inter-Regular.ttf", "Inter-Bold.ttf"},
    {"Geist", "Geist-Regular.ttf", "Geist-Bold.ttf"},
    {"IBM Plex Sans", "IBMPlexSans-Regular.ttf", "IBMPlexSans-Bold.ttf"},
    {"Roboto", nullptr, nullptr},
};
constexpr FontFamily kCodeFonts[] = {
    {"JetBrains Mono", "JetBrainsMono-Regular.ttf", "JetBrainsMono-Bold.ttf"},
    {"Geist Mono", "GeistMono-Regular.ttf", "GeistMono-Bold.ttf"},
    {"IBM Plex Mono", "IBMPlexMono-Regular.ttf", "IBMPlexMono-Bold.ttf"},
    {"Roboto Mono", nullptr, nullptr},
};

const FontFamily* find_family(const std::string& name) {
    for (const auto& family : kInterfaceFonts) if (name == family.name) return &family;
    for (const auto& family : kCodeFonts) if (name == family.name) return &family;
    return nullptr;
}

} // namespace

// A shipped family, loaded once: its regular file with the bold one as its bold style, and Raven's
// Roboto behind both for the characters it lacks (arrows, symbols). R_INVALID_ID for the built-in ones.
Rid App::font_family(const std::string& name) {
    if (const auto found = font_cache_.find(name); found != font_cache_.end()) return found->second;
    Rid regular = R_INVALID_ID;
    if (const auto* family = find_family(name); family && family->regular) {
        const auto folder = catalog_.directory().parent_path() / "fonts";
        regular = Rfont_create_from_file((folder / family->regular).string().c_str());
        if (Rfont_is_valid(regular)) {
            Rfont_set_fallback(regular, Rfont_get_default());
            const auto bold = Rfont_create_from_file((folder / family->bold).string().c_str());
            if (Rfont_is_valid(bold)) {
                Rfont_set_fallback(bold, Rfont_get_default());
                Rfont_set_variant(regular, R_FONT_BOLD, bold);
            }
        } else {
            regular = R_INVALID_ID;
        }
    }
    return font_cache_[name] = regular;
}

void App::apply_fonts() {
    const auto interface = font_family(interface_font_);
    Rtheme_set_font(Rfont_is_valid(interface) ? interface : Rfont_get_default());
    const auto code = font_family(code_font_);
    Rfont_set_monospace(Rfont_is_valid(code) ? code : R_INVALID_ID);
    apply_title_weight(Rwindow_is_valid(window_) ? Rwindow_get_content(window_) : R_INVALID_ID);
}

// Titles (Class "title": a view's, an inspector's, an empty state's) take the interface family's
// bold face, so hierarchy comes from weight as well as size; everything else stays regular.
Rid App::title_font() const {
    const auto base = Rtheme_get_font();
    const auto bold = Rfont_is_valid(base) ? Rfont_get_variant(base, R_FONT_BOLD) : R_INVALID_ID;
    return Rfont_is_valid(bold) ? bold : base;
}

// Page titles and empty-state headlines speak in the opening's face (Space Grotesk Light), the
// one display voice of the app; the interface family carries everything else. Loaded once.
Rid App::display_font() {
    if (const auto found = font_cache_.find("display"); found != font_cache_.end()) return found->second;
    auto font = Rfont_create_from_file((catalog_.directory().parent_path() / "fonts" / "SpaceGrotesk-Light.ttf").string().c_str());
    if (Rfont_is_valid(font)) Rfont_set_fallback(font, Rfont_get_default());
    else font = title_font();
    return font_cache_["display"] = font;
}

void App::apply_title_weight(Rid widget) {
    if (!Rwidget_is_valid(widget)) return;
    if (Rwidget_get_type(widget) == R_WIDGET_LABEL && Rwidget_has_class(widget, "title"))
        Rlabel_set_font(widget, Rwidget_has_class(widget, "display") ? display_font() : title_font());
    const int count = Rwidget_get_child_count(widget);
    for (int index = 0; index < count; ++index) apply_title_weight(Rwidget_get_child(widget, index));
}

void App::change_fonts() {
    const auto ui = Rcombo_box_get_selected(id("settings.font.ui"));
    const auto code = Rcombo_box_get_selected(id("settings.font.code"));
    const std::string interface = ui >= 0 && ui < static_cast<int>(std::size(kInterfaceFonts)) ? kInterfaceFonts[ui].name : interface_font_;
    const std::string mono = code >= 0 && code < static_cast<int>(std::size(kCodeFonts)) ? kCodeFonts[code].name : code_font_;
    // (setting the pickers from the profile lands here too: nothing changed, nothing to do)
    if (interface == interface_font_ && mono == code_font_) return;
    interface_font_ = interface;
    code_font_ = mono;
    select_theme(theme_index_);  // the theme again, with the new fonts on it: everything restyles
    save_profile();
    set_status("Fonts · " + interface_font_ + " for the interface, " + code_font_ + " for code");
}

// A tooltip that ends in its shortcut, "Start a new conversation (Ctrl+N)", shows the shortcut as
// keycaps on its right: Raven draws what follows a tab that way.
std::string keyed_tooltip(const std::string& text) {
    static const std::regex shortcut(R"(^(.*\S) \(((?:(?:Ctrl|Alt|Shift|Super|Cmd)\+)+[^ ()]+|F[0-9]+|Esc)\)$)");
    std::smatch match;
    if (!std::regex_match(text, match, shortcut)) return text;
    return match[1].str() + "\t" + match[2].str();
}

void App::set_keyed_tooltip(Rid widget, const std::string& text) {
    Rwidget_set_tooltip(widget, keyed_tooltip(text).c_str());
}

// Once at start: every tooltip of the layout that ends in its shortcut.
void App::key_layout_tooltips(Rid widget) {
    if (!Rwidget_is_valid(widget)) return;
    if (const char* tip = Rwidget_get_tooltip(widget); tip && *tip) {
        const auto keyed = keyed_tooltip(tip);
        if (keyed != tip) Rwidget_set_tooltip(widget, keyed.c_str());
    }
    for (int i = 0; i < Rwidget_get_child_count(widget); ++i) key_layout_tooltips(Rwidget_get_child(widget, i));
}

// A run that ends while Stellar is behind other windows says so, if Sound on landing is on.
void App::play_cue(bool failed) {
    if (!landing_sound_ || (Rwindow_is_valid(window_) && Rwindow_is_active(window_))) return;
    auto& cue = failed ? failure_cue_ : landing_cue_;
    if (cue.load(ui_dir() / "audio" / (failed ? "failure.wav" : "landing.wav"))) cue.play();
}

// Reduced motion is the system's setting or Settings' own switch: either keeps everything still.
void App::apply_motion() {
    RAccessibilitySettings system;
    Raccessibility_get_system_settings(&system);
    Raccessibility_set_reduce_motion(system.reduce_motion || reduce_motion_ ? R_TRUE : R_FALSE);
}

void App::toggle_mission_chatter() {
    mission_chatter_ = Rcheckbox_is_checked(id("settings.chatter"));
    save_profile();
    chatter_pulse_ = -1;
    set_status(mission_chatter_ ? "Narrate runs on · the crew narrates the run" : "Narrate runs off · a working run says Working");
}

void App::toggle_vector_recall() {
    vector_recall_ = Rcheckbox_is_checked(id("settings.vector"));
    save_profile();
    set_status(vector_recall_ ? "Offline memory search on · ranked on this computer" : "Offline memory search off · exact words only");
}

void App::load_profile() {
    if (Rwindow_is_valid(window_)) {
        for (const auto& [action, combination] : profile_store_.data.shortcuts) {
            RKey key;
            Ruint modifiers;
            if (parse_shortcut(combination, key, modifiers)) Rwindow_unregister_shortcut(window_, key, modifiers);
        }
    }
    profile_store_ = WorkspaceProfileStore(workspace_.root());
    profile_store_.load();
    const auto& profile = profile_store_.data;
    // Zoom is shared by every workspace (see SessionStore); the profile's copy seeds the first session.
    interface_zoom_ = session_.interface_zoom.value_or(profile.interface_zoom);
    editor_zoom_ = session_.editor_zoom.value_or(profile.editor_zoom);
    session_.interface_zoom = interface_zoom_;
    session_.editor_zoom = editor_zoom_;
    theme_index_ = profile.theme;
    harness_ = harness_at(profile.harness);
    lead_agent_ = built_in_agent(profile.lead_agent) ? std::string() : profile.lead_agent;   // (a forge left open is not the agent of the workspace)
    working_lead_ = lead_agent_;
    run_mode_ = static_cast<RunMode>(profile.run_mode);
    left_sidebar_visible_ = profile.left_sidebar;
    live_headphones_ = profile.live_headphones;
    columns_[0].width = profile.files_column;
    columns_[1].width = profile.agents_column;
    right_sidebar_visible_ = profile.right_sidebar;
    vector_recall_ = profile.vector_recall;
    watch_checks_ = profile.watch_checks;
    studio_guide_ = profile.studio_guide;
    opening_sound_ = profile.opening_sound;
    mission_chatter_ = profile.mission_chatter;
    reduce_motion_ = profile.reduce_motion;
    landing_sound_ = profile.landing_sound;
    review_view_ = profile.review_view;
    review_split_ = review_view_ != "unified";
    review_fit_width_ = -1.0f;
    preview_wide_ = profile.preview_wide;
    watch_wanted_ = profile.watch_code;
    interface_font_ = profile.interface_font;
    code_font_ = profile.code_font;
}

void App::apply_profile() {
    Rset_ui_scale(interface_zoom_);
    int framebuffer_width = 0, framebuffer_height = 0;
    Rwindow_get_framebuffer_size(window_, &framebuffer_width, &framebuffer_height);
    const float window_scale = Rwindow_get_scale(window_);
    const float logical_width = window_scale > 0.0f ? framebuffer_width / window_scale - 3.0f : 0.0f;
    // The panes start at their default widths once; a workspace switch keeps the widths the user
    // dragged them to (apply_profile runs again on each switch).
    if (logical_width > 300.0f && !panes_sized_) {
        panes_sized_ = true;
        // In the window's own units, as set_sidebar_visibility measures them: a share of one beside a
        // page measured in hundreds gave a panel folded since the start no width when it came back.
        left_sidebar_share_ = 300.0f;
        center_workspace_share_ = std::max(420.0f, logical_width - (left_sidebar_visible_ ? left_sidebar_share_ : 0.0f) - (right_sidebar_visible_ ? right_sidebar_share_ : 0.0f));
        Rslot_set_fill(id("left.sidebar"), left_sidebar_share_);
        Rslot_set_fill(id("center.workspace"), center_workspace_share_);
        Rslot_set_fill(id("right.sidebar"), right_sidebar_share_);
    }
    // (every composer's words are one size: the ones a task is written in follow the editor's zoom, as Chat's do)
    static const char* editors[] = {"composer", "tesseract.composer", "compare.prompt", "mission.title", "endurance.input", "endurance.step.prompt", "remote.prompt",
                                    "stage.prompt", "sprite.prompt", "score.prompt", "place.prompt",
                                    "code.editor", "agent.editor", "note.editor", "proposal.diff", "verification.detail"};
    for (const auto* editor : editors) Rtext_editor_set_zoom(id(editor), editor_zoom_);
    refresh_zoom_controls();
    Rcombo_box_set_selected(id("harness"), static_cast<int>(harness_));
    Rcombo_box_set_selected(id("settings.harness"), static_cast<int>(harness_));
    Rcombo_box_set_selected(id("run.mode"), static_cast<int>(run_mode_));
    refresh_model_controls();
    Rcheckbox_set_checked(id("settings.vector"), vector_recall_);
    Rcheckbox_set_checked(id("settings.chatter"), mission_chatter_);
    Rcheckbox_set_checked(id("settings.motion"), reduce_motion_);
    Rcheckbox_set_checked(id("settings.cues"), landing_sound_);
    refresh_captain_settings();
    apply_motion();
    for (int i = 0; i < static_cast<int>(std::size(kInterfaceFonts)); ++i) if (interface_font_ == kInterfaceFonts[i].name) Rcombo_box_set_selected(id("settings.font.ui"), i);
    for (int i = 0; i < static_cast<int>(std::size(kCodeFonts)); ++i) if (code_font_ == kCodeFonts[i].name) Rcombo_box_set_selected(id("settings.font.code"), i);
    select_watch_checks(watch_checks_);
    select_theme(theme_index_);
    refresh_columns();
    set_sidebar_visibility(true, left_sidebar_visible_);
    set_sidebar_visibility(false, right_sidebar_visible_);
    apply_custom_shortcuts();
    refresh_shortcut_editor();
    refresh_notifications();
    Rexpander_set_expanded(id("settings.keyboard.expander"), R_FALSE);
    update_interface_density();
}

void App::save_profile() {
    auto& profile = profile_store_.data;
    profile.interface_zoom = interface_zoom_;
    profile.editor_zoom = editor_zoom_;
    if (session_.interface_zoom != interface_zoom_ || session_.editor_zoom != editor_zoom_) {
        session_.interface_zoom = interface_zoom_;
        session_.editor_zoom = editor_zoom_;
        save_session();
    }
    profile.theme = theme_index_;
    profile.harness = static_cast<int>(harness_);
    profile.lead_agent = built_in_agent(lead_agent_) ? working_lead_ : lead_agent_;
    profile.run_mode = static_cast<int>(run_mode_);
    profile.live_headphones = live_headphones_;
    profile.left_sidebar = left_sidebar_visible_ || narrow_folded_;   // (folded for a narrow window is not the user's choice)
    profile.files_column = columns_[0].width;
    profile.agents_column = columns_[1].width;
    profile.right_sidebar = right_sidebar_visible_;
    profile.vector_recall = vector_recall_;
    profile.mission_chatter = mission_chatter_;
    profile.reduce_motion = reduce_motion_;
    profile.landing_sound = landing_sound_;
    profile.review_view = review_view_;
    profile.preview_wide = preview_wide_;
    profile.watch_code = watch_wanted_;
    profile.interface_font = interface_font_;
    profile.code_font = code_font_;
    profile.watch_checks = watch_checks_;
    profile.studio_guide = studio_guide_;
    profile.opening_sound = opening_sound_;
    try {
        profile_store_.save();
    } catch (const std::exception& error) {
        set_status(std::string("Workspace profile could not be saved · ") + error.what());
    }
}

void App::apply_custom_shortcuts() {
    for (const auto& definition : shortcut_definitions()) {
        RKey default_key;
        Ruint default_modifiers;
        if (!parse_shortcut(definition.combination, default_key, default_modifiers)) continue;
        Rwindow_unregister_shortcut(window_, default_key, default_modifiers);
        const auto custom = profile_store_.data.shortcuts.find(definition.action);
        if (custom == profile_store_.data.shortcuts.end()) {
            register_shortcut(window_, default_key, default_modifiers, definition.action);
            continue;
        }
        RKey key;
        Ruint modifiers;
        if (parse_shortcut(custom->second, key, modifiers) && (modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER))) {
            register_shortcut(window_, key, modifiers, definition.action);
        } else {
            register_shortcut(window_, default_key, default_modifiers, definition.action);
        }
    }    refresh_voice_keys();
}

// The custom shortcut shows as keycaps; while one is being pressed, or refused, a note takes their place.
void App::show_shortcut_keys(const std::string& combination) {
    const auto keys = id("shortcut.current.keys");
    Rwidget_clear_children(keys);
    Rwidget_add_child(keys, controls::keycaps(window_, combination));
    Rwidget_set_accessible_name(keys, combination.c_str());
    Rwidget_set_visibility(keys, R_VISIBLE);
    Rwidget_set_visibility(id("shortcut.current"), R_COLLAPSED);
}

void App::show_shortcut_note(const char* note) {
    voice_key_note_ = note;
    if (!voice_rebinding_.empty()) refresh_voice_keys();
    Rlabel_set_text(id("shortcut.current"), note);
    Rwidget_set_visibility(id("shortcut.current"), R_VISIBLE);
    Rwidget_set_visibility(id("shortcut.current.keys"), R_COLLAPSED);
}

// The default reference's shortcuts, written in the layout, become keycaps once at start.
void App::keycap_shortcut_reference() {
    const auto list = Rwidget_get_parent(id("shortcut.reference.title"));
    for (int i = 0; i < Rwidget_get_child_count(list); ++i) {
        const auto row = Rwidget_get_child(list, i);
        if (Rwidget_get_type(row) != R_WIDGET_HBOX || Rwidget_get_child_count(row) < 2) continue;
        const auto label = Rwidget_get_child(row, 0);
        if (Rwidget_get_type(label) != R_WIDGET_LABEL || !Rwidget_has_class(label, "data")) continue;
        const std::string combination = Rlabel_get_text(label);
        const auto holder = Rwidget_insert_child(row, Rwidget_create(R_WIDGET_HBOX), 0);
        Rwidget_set_min_size(holder, 168.0f, 0.0f);
        Rslot_set_valign(holder, R_VALIGN_CENTER);
        Rwidget_add_child(holder, controls::keycaps(window_, combination));
        Rwidget_set_visibility(label, R_COLLAPSED);
    }
}

void App::refresh_shortcut_editor() {
    const auto selected = Rcombo_box_get_selected(id("shortcut.action"));
    if (selected < 0 || selected >= static_cast<int>(shortcut_definitions().size())) return;
    const auto& definition = shortcut_definitions()[selected];
    const auto custom = profile_store_.data.shortcuts.find(definition.action);
    show_shortcut_keys(native_shortcut_text(custom == profile_store_.data.shortcuts.end() ? definition.combination : custom->second));
    Rbutton_set_text(id("shortcut.rebind"), "Rebind");
    capturing_shortcut_ = false;
    voice_rebinding_.clear();
    refresh_voice_keys();
}

// The keys an action answers to now: the person's own, or the ones Stellar came with ("" for none).
std::string App::shortcut_combination(const std::string& action) const {
    for (const auto& definition : shortcut_definitions()) {
        if (action != definition.action) continue;
        const auto custom = profile_store_.data.shortcuts.find(definition.action);
        return custom == profile_store_.data.shortcuts.end() ? definition.combination : custom->second;
    }
    return {};
}

// Which of voice's three keys this key press is ("voice.dictate", "voice.order", "voice.captain"), or "".
std::string App::voice_shortcut_action(const REvent* event) const {
    const auto pressed = event_shortcut(event);
    if (pressed.empty()) return {};
    for (const char* action : {"voice.dictate", "voice.order", "voice.captain"})
        if (pressed == shortcut_combination(action)) return action;
    return {};
}

// Settings, Voice: Change beside one of voice's keys records new keys for it, as the shortcut editor does.
void App::rebind_voice_key(const std::string& action) {
    const auto& definitions = shortcut_definitions();
    for (size_t i = 0; i < definitions.size(); ++i) {
        if (action != definitions[i].action) continue;
        Rcombo_box_set_selected(id("shortcut.action"), static_cast<int>(i));
        refresh_shortcut_editor();
        voice_rebinding_ = action;
        begin_shortcut_rebind();
        return;
    }
}

void App::begin_shortcut_rebind() {
    capturing_shortcut_ = true;
    show_shortcut_note("Press a new shortcut · Esc cancels");
    Rbutton_set_text(id("shortcut.rebind"), "Listening…");
    set_status("Shortcut capture · Ctrl, Alt, or Super required");
    refresh_voice_keys();
}

void App::reset_shortcut() {
    const auto selected = Rcombo_box_get_selected(id("shortcut.action"));
    if (selected < 0 || selected >= static_cast<int>(shortcut_definitions().size())) return;
    const auto& definition = shortcut_definitions()[selected];
    const auto custom = profile_store_.data.shortcuts.find(definition.action);
    if (custom != profile_store_.data.shortcuts.end()) {
        RKey key;
        Ruint modifiers;
        if (parse_shortcut(custom->second, key, modifiers)) Rwindow_unregister_shortcut(window_, key, modifiers);
        profile_store_.data.shortcuts.erase(custom);
    }
    RKey key;
    Ruint modifiers;
    if (parse_shortcut(definition.combination, key, modifiers)) {
        Rwindow_unregister_shortcut(window_, key, modifiers);
        register_shortcut(window_, key, modifiers, definition.action);
    }
    save_profile();
    refresh_shortcut_editor();
    set_status("Shortcut restored · " + native_shortcut_text(definition.combination));
}

bool App::capture_shortcut(const REvent* event) {
    if (!capturing_shortcut_) return false;
    if (event->key == R_KEY_ESCAPE) {
        refresh_shortcut_editor();
        set_status("Shortcut capture cancelled");
        return true;
    }
    const auto combination = event_shortcut(event);
    RKey key;
    Ruint modifiers;
    if (combination.empty() || !parse_shortcut(combination, key, modifiers)) return true;
    if (!(modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER))) {
#ifdef __APPLE__
        show_shortcut_note("Add ⌘ or ⌥");
#else
        show_shortcut_note("Add Ctrl, Alt, or Super");
#endif
        return true;
    }
    const bool plain_ctrl = modifiers == R_MOD_CTRL;
    const bool editor_conflict = plain_ctrl && (key == R_KEY_A || key == R_KEY_C || key == R_KEY_V || key == R_KEY_X ||
        key == R_KEY_Z || key == R_KEY_Y || key == R_KEY_F || key == R_KEY_W || key == R_KEY_Q || key == R_KEY_EQUAL || key == R_KEY_MINUS);
    if (editor_conflict) {
        show_shortcut_note((native_shortcut_text(combination) + " is reserved by the editor").c_str());
        return true;
    }
    const auto selected = Rcombo_box_get_selected(id("shortcut.action"));
    if (selected < 0 || selected >= static_cast<int>(shortcut_definitions().size())) return true;
    const auto& definition = shortcut_definitions()[selected];
    for (const auto& other : shortcut_definitions()) {
        if (std::string(other.action) == definition.action) continue;
        const auto custom = profile_store_.data.shortcuts.find(other.action);
        const auto active = custom == profile_store_.data.shortcuts.end() ? other.combination : custom->second;
        if (active == combination) {
            show_shortcut_note((native_shortcut_text(combination) + " is already assigned").c_str());
            return true;
        }
    }
    const auto previous = profile_store_.data.shortcuts.find(definition.action);
    const auto old_combination = previous == profile_store_.data.shortcuts.end() ? definition.combination : previous->second;
    RKey old_key;
    Ruint old_modifiers;
    if (parse_shortcut(old_combination, old_key, old_modifiers)) Rwindow_unregister_shortcut(window_, old_key, old_modifiers);
    register_shortcut(window_, key, modifiers, definition.action);
    profile_store_.data.shortcuts[definition.action] = combination;
    save_profile();
    refresh_shortcut_editor();
    set_status("Shortcut saved · " + combination);
    return true;
}

bool App::suppress_replaced_shortcut(const REvent* event) const {
    const auto combination = event_shortcut(event);
    if (combination.empty()) return false;
    for (const auto& definition : shortcut_definitions()) {
        const auto custom = profile_store_.data.shortcuts.find(definition.action);
        if (custom != profile_store_.data.shortcuts.end() && custom->second != definition.combination && combination == definition.combination) return true;
    }
    return false;
}

int App::active_view(Rid view) const {
    return Rwidget_get_type(view) == R_WIDGET_SWITCHER ? Rswitcher_get_index(view) : Rtab_view_get_active(view);
}

void App::set_active_view(Rid view, int index) {
    if (Rwidget_get_type(view) == R_WIDGET_SWITCHER) Rswitcher_set_index(view, index);
    else Rtab_view_set_active(view, index);
    refresh_navigation();
}

void App::refresh_navigation() {
    if (!Ris_running() || !Rwindow_is_valid(window_) || !Rwidget_is_valid(id("nav.chat"))) return;
    const int center = active_view(id("center.tabs"));
    const int more = active_view(id("more.tabs"));
    std::string selected = "chat";
    if (center == 7) selected = "stage";
    else if (center == 8) selected = "sprites";   // kSpritesView (app_sprites.cpp)
    else if (center == 9) selected = "music";     // kMusicView (app_music.cpp)
    else if (center == 10) selected = room_ == Room::Levels ? "levels" : room_ == Room::Story ? "story" : "ship";   // kRoomView (app_rooms.cpp)
    else if (center == 5) selected = "canvas";
    else if (center == 6) selected = "compare";
    else if (center == 2) selected = "workflows";
    else if (center == 4) selected = "review";
    else if (center == 1) selected = "files";
    if (center == 0 && lead_agent_ == "automata") selected = "automata";
    if (center == 3) {
        if (more == 0) selected = "agents";
        else if (more == 1) selected = "settings";
        else if (more == 2 || more == 4) selected = "knowledge";  // Memory Universe opens from Knowledge
        else if (more == 3) selected = "worktrees";
        else if (more == kRemoteView) selected = "remote";
        else if (more == kAutomatonView) selected = "automata";
        // (more == 5, the crew map, belongs to the chat it maps)
    }

    const auto content = Rwindow_get_content(window_);
    // The destination you are on is a soft tint with full-strength text; the others are quieter
    // (the theme's secondary text, which clears 4.5:1), so the work in the centre leads.
    static const char* names[] = {"chat", "canvas", "workflows", "compare", "files", "agents", "review", "knowledge", "worktrees", "remote", "automata", "settings", "stage", "sprites", "music", "levels", "story", "ship"};
    for (const auto* name : names) {
        const auto button = id((std::string("nav.") + name).c_str());
        const bool active = selected == name;
        Rwidget_set_class(button, active ? "instant-hover row-chosen" : "instant-hover row");
        Rwidget_set_color_role(button, R_COLOR_TEXT, active ? R_COLOR_TEXT : R_COLOR_TEXT_DISABLED, 1.0f);
        Rwidget_set_metric(button, R_METRIC_BORDER_WIDTH, 0.0f);
        Rwidget_set_metric(button, R_METRIC_CORNER_RADIUS, 10.0f);
        Rwidget_set_metric(button, R_METRIC_PADDING_X, 8.0f);
    }
    const bool chats_visible = center == 0;
    Rwidget_set_visibility(id("left.tabs"), chats_visible ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("navigation.bottom.spacer"), chats_visible ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("navigation.search.row"), chats_visible && has_chats_ ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("navigation.list.header"), chats_visible ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("threads.view"), chats_visible && has_chats_ ? R_VISIBLE : R_COLLAPSED);
    // (the header has New chat; this one is for a chat outside Endurance while it is on)
    Rwidget_set_visibility(id("threads.new"), chats_visible && encore_.on ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("agents.new"), R_COLLAPSED);
    Rwidget_set_visibility(id("notes.new"), R_COLLAPSED);
    Rlabel_set_text(id("threads.section"), show_archived_ ? "Archived" : "Recent");
    Rtext_input_set_placeholder(id("navigation.search"), "Search chats…");

    if (selected != status_destination_) {
        const bool first = status_destination_.empty();
        status_destination_ = selected;
        if (!first && !lead_process_->running() && !wiki_process_->running()) set_status("");
    }
}

// Callers name an inspector page by its long-standing number: 0 Activity, 3 Alerts, 4 Workflow
// step. Pages 1 and 2 were Notes and Knowledge, which are now the two tabs of the Knowledge
// destination, so those numbers open it and the pages after them sit two places earlier in the
// switcher.
void App::show_context(int index) {
    static const char* titles[] = {"Activity", "", "", "Alerts", "Mission step", "Picture"};
    const int selected = std::clamp(index, 0, 5);
    if (selected == 1 || selected == 2) {
        open_knowledge_view(selected == 1 ? 1 : 0);
        return;
    }
    set_active_view(id("right.tabs"), selected > 2 ? selected - 2 : selected);
    Rlabel_set_text(id("context.title"), titles[selected]);
    // A picture wants more room than a list of what is going on: the panel is wider while it shows one.
    if (const bool picture = selected == 5; picture != picture_pane_wide_) {
        picture_pane_wide_ = picture;
        const float want = picture ? kPicturePane : 320.0f;
        Rwidget_set_max_size(id("right.sidebar"), picture ? 700.0f : 380.0f, -1.0f);
        float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
        Rwidget_get_rect(id("right.sidebar"), &x, &y, &width, &height);
        if (right_sidebar_visible_ && width > 0.0f) {
            float centre = 0.0f;
            Rwidget_get_rect(id("center.workspace"), &x, &y, &centre, &height);
            if (centre > 0.0f) center_workspace_share_ = std::max(300.0f, centre + width - want);
            Rslot_set_fill(id("center.workspace"), center_workspace_share_);
        }
        right_sidebar_share_ = want;
        Rslot_set_fill(id("right.sidebar"), right_sidebar_share_);
    }
    // Live and Alerts are one switch; a workflow step has neither.
    Rwidget_set_visibility(id("context.switch"), selected >= 4 ? R_COLLAPSED : R_VISIBLE);
    controls::set_segment(id("context.live"), selected == 0);
    controls::set_segment(id("context.alerts"), selected == 3);
    set_sidebar_visibility(false, true);
    refresh_navigation();
}

void App::set_sidebar_visibility(bool left, bool visible) {
    auto& current = left ? left_sidebar_visible_ : right_sidebar_visible_;
    auto& target_share = left ? left_sidebar_share_ : right_sidebar_share_;
    const auto target = id(left ? "left.sidebar" : "right.sidebar");
    const auto expected = visible ? R_VISIBLE : R_COLLAPSED;
    if (current == visible && Rwidget_get_visibility(target) == expected) return;

    const auto measure_width = [](Rid pane) {
        float x, y, width, height;
        Rwidget_get_rect(pane, &x, &y, &width, &height);
        return width;
    };
    const float left_width = measure_width(id("left.sidebar"));
    const float center_width = measure_width(id("center.workspace"));
    const float right_width = measure_width(id("right.sidebar"));
    if (left_sidebar_visible_ && left_width > 0.0f) left_sidebar_share_ = left_width;
    if (center_width > 0.0f) center_workspace_share_ = center_width;
    if (right_sidebar_visible_ && right_width > 0.0f) right_sidebar_share_ = right_width;
    if (!visible) {
        center_workspace_share_ += target_share;
    } else {
        center_workspace_share_ = std::max(300.0f, center_workspace_share_ - target_share);
    }

    current = visible;
    Rslot_set_fill(id("center.workspace"), center_workspace_share_);
    Rslot_set_fill(id("left.sidebar"), left_sidebar_share_);
    Rslot_set_fill(id("right.sidebar"), right_sidebar_share_);
    Rwidget_set_visibility(target, expected);
    refresh_navigation();
}

// Each frame: under 760 the navigation takes a third of the window from the
// page, whose rows then run under each other. It folds, and is back once the window is wider; shown
// by hand in a narrow window, it stays.
void App::refresh_narrow_window() {
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
    Rwidget_get_rect(id("app.header"), &x, &y, &width, &height);
    if (width <= 1.0f || compact_interface_) return;
    const float limit = 760.0f;
    if (!narrow_window_ && width < limit) {
        narrow_window_ = true;
        if (left_sidebar_visible_) {
            set_sidebar_visibility(true, false);
            narrow_folded_ = true;
        }
    } else if (narrow_window_ && width > limit + 40.0f) {
        narrow_window_ = false;
        if (narrow_folded_ && !left_sidebar_visible_) set_sidebar_visibility(true, true);
        narrow_folded_ = false;
    }
}

void App::toggle_sidebar(bool left) {
    if (left) narrow_folded_ = false;
    auto& visible = left ? left_sidebar_visible_ : right_sidebar_visible_;
    set_sidebar_visibility(left, !visible);
    save_profile();
    set_status(std::string(left ? "Navigation" : "Context panel") + (visible ? " shown" : " folded"));
}

void App::update_interface_density() {
    const bool compact = interface_zoom_ > 1.5f;
    if (compact != compact_interface_) {
        if (compact) {
            compact_restore_left_ = left_sidebar_visible_;
            compact_restore_right_ = right_sidebar_visible_;
            set_sidebar_visibility(true, false);
            set_sidebar_visibility(false, false);
        } else {
            set_sidebar_visibility(true, compact_restore_left_);
            set_sidebar_visibility(false, compact_restore_right_);
        }
        compact_interface_ = compact;
    }
    const auto context_visibility = compact ? R_COLLAPSED : R_VISIBLE;
    Rwidget_set_visibility(id("run.title"), context_visibility);
    refresh_mission_chrome();
    workspace_tabs_dirty_ = true;
    Rwidget_set_min_size(id("theme.carousel"), -1, compact ? 150 : 240);
    Rborder_set_padding(id("theme.gallery"), compact ? 16 : 32, compact ? 12 : 24,
                        compact ? 16 : 32, compact ? 12 : 24);
    Rwidget_set_size(id("command.palette"), compact ? 500 : 640, -1);
    fit_palette_list();
    Rwidget_set_size(id("recall.palette"), compact ? 500 : 680, -1);
    if (Rwidget_get_visibility(id("recall.palette")) == R_VISIBLE) refresh_recall();
}

std::string App::role_heading(const std::string& role, const std::string& agent) const {
    if (role != "ORCHESTRATOR") return role;
    // In a game the lead is the studio's creative director, and speaks as that (as the composer names it).
    if (project_store_.game && !studio_role(agent))
        for (const auto& one : agents_) if (one.name == agent && one.orchestrator) return "Creative director";
    // The lead speaks under its own name in normal case ("Orchestrator", "Elentari"), beside its sign.
    auto name = agent.empty() ? std::string("orchestrator") : agent;
    name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    return name;
}

// A message's heading: the speaker's sign (the lead's kind, from its definition) and its name, on
// one quiet row. heading_label finds the name in it, or takes a bare label (older layouts) as is.
Rid App::add_message_heading(Rid box, const std::string& role, const std::string& agent) {
    const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(row, 6);
    if (role == "ORCHESTRATOR") {
        const auto name = agent.empty() ? std::string("orchestrator") : agent;
        const auto found = std::find_if(agents_.begin(), agents_.end(), [&](const auto& item) { return item.name == name; });
        const auto sign = found == agents_.end() ? agent_kind_icon(true, "") : agent_sign(*found);
        if (Rtexture_is_valid(sign)) {
            const auto glyph = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(glyph, 14.0f, 14.0f);
            Rimage_set_tint_text(glyph, R_TRUE);
            Rwidget_set_opacity(glyph, 0.7f);
            Rwidget_set_accessible_hidden(glyph, R_TRUE);
            Rslot_set_valign(glyph, R_VALIGN_CENTER);
            Rimage_set_texture(glyph, sign);
        }
    }
    const auto label = Rwidget_add_child(row, Rlabel_create(role_heading(role, agent).c_str()));
    Rlabel_set_text_size(label, 13);
    Rslot_set_valign(label, R_VALIGN_CENTER);
    return row;
}

Rid App::heading_label(Rid heading) {
    if (!Rwidget_is_valid(heading) || Rwidget_get_type(heading) == R_WIDGET_LABEL) return heading;
    if (Rwidget_get_type(heading) != R_WIDGET_HBOX) return R_INVALID_ID;
    const int count = Rwidget_get_child_count(heading);
    return count > 0 ? Rwidget_get_child(heading, count - 1) : R_INVALID_ID;
}

std::string App::thread_agent(const std::string& thread) const {
    if (thread.empty() || thread == current_thread_id_) return lead_agent_;
    const auto* saved = thread_store_.find(thread);
    return saved ? saved->agent : std::string();
}

Rid App::add_message(const std::string& role, const std::string& text, bool user,
                     const std::vector<std::string>& images, const std::vector<int>& image_numbers, size_t index) {
    hide_chat_empty();
    auto card = Rwidget_create(R_WIDGET_BORDER);
    // What Stellar wrote to start an automaton's turn is kept as the turn's first message, but it is not the person's
    // word: it is not their bubble. It stands at the left, outlined and unfilled, named for what it is and folded.
    const bool brief = user && text.rfind("Automata · ", 0) == 0;
    Rwidget_set_user_handle(card, reinterpret_cast<void*>(static_cast<std::uintptr_t>(brief ? 2 : user ? 1 : 0)));
    Rborder_set_padding(card, user ? 12 : 4, user ? 12 : 0, user ? 12 : 4, user ? 12 : 0);
    auto box = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(box, 8);
    // Consecutive lead messages from the same role share one heading.
    bool repeated_role = false;
    if (!user) {
        const auto transcript = id("transcript");
        int count = Rwidget_get_child_count(transcript);
        // (the mission chatter line stays last while a run works; the card before it is the previous one)
        if (count > 0 && Rwidget_get_child(transcript, count - 1) == chatter_row_) --count;
        const auto previous = count > 0 ? Rwidget_get_child(transcript, count - 1) : R_INVALID_ID;
        if (Rwidget_is_valid(previous) && Rwidget_get_type(previous) == R_WIDGET_BORDER &&
            Rwidget_get_user_handle(previous) == nullptr) {
            const auto previous_box = Rwidget_get_child(previous, 0);
            const auto previous_heading = heading_label(Rwidget_is_valid(previous_box) ? Rwidget_get_child(previous_box, 0) : R_INVALID_ID);
            const char* previous_role = Rwidget_is_valid(previous_heading) ? Rlabel_get_text(previous_heading) : nullptr;
            repeated_role = previous_role && role_heading(role, lead_agent_) == previous_role;
        }
    }
    auto heading = add_message_heading(box, role, lead_agent_);
    Rwidget_set_visibility(heading, user || repeated_role ? R_COLLAPSED : R_VISIBLE);
    if (brief) {
        const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(row, 6);
        const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(sign, 14.0f, 14.0f);
        Rslot_set_valign(sign, R_VALIGN_CENTER);
        bind_moving_icon(sign, card, "chat.brief:" + std::to_string(index), "beat");
        const auto by = Rwidget_add_child(row, Rlabel_create("STELLAR'S BRIEF · NOT YOUR WORDS"));
        Rlabel_set_text_size(by, 11);
        Rwidget_set_class(by, "section");
        Rslot_set_valign(by, R_VALIGN_CENTER);
        Rwidget_set_tooltip(row, "Stellar wrote this to start the turn: who it is, what it sees and what it may do. Nobody typed it");
    }
    // A message of yours that starts with a command or a skill shows it as it was in the composer:
    // a token on the accent, with its sign; the rest of the words follow it.
    // (one of Stellar's own asks shows the idea and its tasks, not the instructions to the crew)
    std::string shown = user ? project_prompt_shown(text) : text;
    if (user) {
        const auto call = skill_call_span(text.substr(0, text.find('\n')));
        if (call.to > 0) {
            const auto token = Rwidget_add_child(box, Rwidget_create(R_WIDGET_BORDER));
            Rborder_set_padding(token, 8, 3, 10, 3);
            Rborder_set_corner_radius(token, 10, 10, 10, 10);
            Rwidget_set_color_role(token, R_COLOR_PANEL, R_COLOR_ACCENT, 0.16f);
            Rslot_set_halign(token, R_HALIGN_LEFT);
            Rwidget_set_tooltip(token, ("/" + call.name + (call.argument.empty() ? "" : " " + call.argument)).c_str());
            const auto row = Rwidget_add_child(token, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 6.0f);
            const auto sign = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(sign, 14.0f, 14.0f);
            Rimage_set_texture(sign, call.icon);
            Rimage_set_tint_role(sign, R_COLOR_ACCENT, 1.0f);
            Rslot_set_valign(sign, R_VALIGN_CENTER);
            const auto name = Rwidget_add_child(row, Rlabel_create((call.name + (call.argument.empty() ? "" : " " + call.argument)).c_str()));
            Rlabel_set_text_size(name, 14);
            Rwidget_set_color_role(name, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
            Rslot_set_valign(name, R_VALIGN_CENTER);
            shown = text.substr(call.to);
            shown.erase(0, shown.find_first_not_of(" \t"));
        }
    }
    // A long text pasted with the message stays folded: its capsule goes under the words.
    std::vector<PastedBlock> pasted_texts;
    if (user) shown = split_pasted_texts(shown, pasted_texts);
    // (one pasted text needs no token to say which it is: its capsule is right under the words)
    if (pasted_texts.size() == 1) {
        shown = strip_paste_token(shown, pasted_texts.front().number);
        const auto last = shown.find_last_not_of(" \t\r\n");
        shown.erase(last == std::string::npos ? 0 : last + 1);
    }
    // A very long message folds the same way, pasted or not (an automaton's brief with a diff in it, a log typed
    // in): its first lines stay as words and the whole of it goes into a capsule that opens to read and copy. A
    // bubble of thousands of words is slow to lay out on every scroll, and a diff set as prose reads as nothing.
    bool folded_whole = false;
    if (brief) {
        // Its title alone; the whole of it is a press away.
        const auto whole = shown;
        shown = shown.substr(std::string("Automata · ").size(), shown.find('\n') == std::string::npos ? std::string::npos : shown.find('\n') - std::string("Automata · ").size());
        if (!shown.empty()) shown[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(shown[0])));
        pasted_texts.insert(pasted_texts.begin(), PastedBlock{1, whole});
        folded_whole = true;
    } else if (user && (shown.size() > 1800 || std::count(shown.begin(), shown.end(), '\n') > 28)) {
        const auto whole = shown;
        // (the head ends on a paragraph when it can, so a diff's or a log's first lines are not set as prose)
        size_t cut = shown.rfind("\n\n", 420);
        if (cut == std::string::npos || cut < 80) cut = shown.rfind('\n', 420);
        if (cut == std::string::npos || cut < 120) cut = shown.rfind(' ', 420);
        if (cut == std::string::npos || cut < 120) cut = 420;
        while (cut > 0 && (static_cast<unsigned char>(shown[cut]) & 0xC0) == 0x80) --cut;
        shown.erase(cut);
        shown.erase(shown.find_last_not_of(" \t\r\n") + 1);
        shown += "…";
        int number = 0;
        for (const auto& block : pasted_texts) number = std::max(number, block.number);
        pasted_texts.insert(pasted_texts.begin(), PastedBlock{number + 1, whole});
        folded_whole = true;
    }
    // A picture's token in your own words is a small badge, as it was a chip in the composer, and not
    // bare brackets in the sentence (where it is not already inside code).
    if (user && !images.empty()) {
        static const std::regex token(R"((^|[^`])\[(Image #[0-9]+)\]($|[^`]))");
        for (int pass = 0; pass < 2; ++pass) shown = std::regex_replace(shown, token, "$1`$2`$3");   // (twice: two tokens side by side share a character)
        // (a badge pasted against a word stands a space away from it)
        static const std::regex tight(R"(([^\s`])(`Image #[0-9]+`))"), tight_after(R"((`Image #[0-9]+`)([^\s`.,;:!?)]))");
        shown = std::regex_replace(std::regex_replace(shown, tight, "$1 $2"), tight_after, "$1 $2");
    }
    auto body = Rwidget_add_child(box, Rlabel_create(shown.c_str()));
    // (only a message of yours that is a command alone has no words to show; an answer starts empty and fills in)
    if (user && shown != text && shown.find_first_not_of(" \t\r\n") == std::string::npos) Rwidget_set_visibility(body, R_COLLAPSED);
    Rlabel_set_text_size(body, 14);
    apply_message_style(card, user);
    Rlabel_set_markdown(body, R_TRUE);
    Rlabel_set_link_callback(body, wiki_link, this);
    Rlabel_set_wrap(body, R_TRUE);
    Rlabel_set_hug(body, user ? R_TRUE : R_FALSE);   // a bubble is as wide as its words, also after a narrow window
    // Your messages and the lead's answers can be selected, so Quote can take part of one.
    if (user || role == "ORCHESTRATOR") {
        Rlabel_set_selectable(body, R_TRUE);
        Rlabel_set_code_copy(body, R_TRUE);   // Copy in each code block's header band
        give_code_header(body);
    }
    // Transcript labels cannot be selected, so lead answers carry a small Copy action that puts the
    // whole message (as Markdown, code blocks included) on the clipboard.
    // It is the familiar copy glyph in a 26px flat button, quiet until hovered, whose glyph lines up
    // with the text above; after a copy it shows a check for a moment.
    if (!user && role == "ORCHESTRATOR") {
        auto copy = Rwidget_add_child(box, controls::button("", controls::Button::Inline));
        Rwidget_set_size(copy, 26.0f, 26.0f);
        Rwidget_set_metric(copy, R_METRIC_PADDING_X, 0.0f);
        Rwidget_set_metric(copy, R_METRIC_PADDING_Y, 0.0f);
        Rwidget_set_tooltip(copy, "Copy this answer");
        Rwidget_set_accessible_name(copy, "Copy answer");
        Rslot_set_halign(copy, R_HALIGN_LEFT);
        Rslot_set_padding(copy, -6, 0, 0, 0);
        auto glyph = Rwidget_add_child(copy, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(glyph, 15.0f, 15.0f);
        Rwidget_set_hit_testable(glyph, R_FALSE);
        Rwidget_set_accessible_hidden(glyph, R_TRUE);
        Rimage_set_tint_text(glyph, R_TRUE);
        controls::quiet_glyph(copy, glyph);
        Rslot_set_halign(glyph, R_HALIGN_CENTER);
        Rslot_set_valign(glyph, R_VALIGN_CENTER);
        if (Rtexture_is_valid(copy_icon_)) Rimage_set_texture(glyph, copy_icon_);
        Rwidget_set_user_handle(copy, reinterpret_cast<void*>(static_cast<std::uintptr_t>(body)));
        answer_copies_.push_back({copy, body, card});   // (it stands after the last word, and shows under the pointer: tend_answer_copies)
        Rwidget_set_opacity(copy, 0.0f);
        // An answer still being written has nothing whole to copy: the action appears when it ends.
        if (text.empty()) {
            reveal_streaming_copy();
            streaming_copy_ = copy;
            Rwidget_set_visibility(copy, R_COLLAPSED);
        }
        Rbutton_set_clicked_callback(copy, [](Rid button, void* user_data) {
            auto& app = *static_cast<App*>(user_data);
            const auto label = static_cast<Rid>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
            const char* text = Rwidget_is_valid(label) ? Rlabel_get_text(label) : nullptr;
            if (!text || !*text) return;
            Rclipboard_set_text(text);
            app.set_status("Answer copied to the clipboard");
            if (Rwidget_is_valid(app.copied_image_) && Rtexture_is_valid(app.copy_icon_)) Rimage_set_texture(app.copied_image_, app.copy_icon_);
            app.copied_image_ = Rwidget_get_child(button, 0);
            if (Rtexture_is_valid(app.copied_icon_)) Rimage_set_texture(app.copied_image_, app.copied_icon_);
            Rwidget_set_tooltip(button, "Copied");
            app.copied_until_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
        }, this);
    }
    // A failed run says what happened and what can be done, once and here (app_handback.cpp).
    if (!user && (role == "RUN ERROR" || role == "START ERROR")) {
        Rwidget_set_visibility(heading, R_COLLAPSED);
        Rwidget_set_visibility(body, R_COLLAPSED);
        add_trouble_card(box, text);
    }
    // Pasted images are shown in the message itself; the [Image #N] tokens in the text refer to them.
    for (size_t index = 0; index < images.size(); ++index) {
        const auto token = image_token(index < image_numbers.size() ? image_numbers[index] : static_cast<int>(index) + 1);
        const auto texture = Rtexture_create_from_file(images[index].c_str());
        int width = 0, height = 0;
        if (Rtexture_is_valid(texture)) Rtexture_get_size(texture, &width, &height);
        if (width <= 0 || height <= 0) {
            if (Rtexture_is_valid(texture)) Rtexture_destroy(texture);
            const auto missing = Rwidget_add_child(box, Rlabel_create((token + " · the image file is no longer available").c_str()));
            Rlabel_set_text_size(missing, 12);
            Rwidget_set_class(missing, "muted");
            continue;
        }
        transcript_textures_.push_back(texture);
        const float scale = std::min({1.0f, 420.0f / static_cast<float>(width), 300.0f / static_cast<float>(height)});
        const auto picture = Rwidget_add_child(box, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(picture, std::max(24.0f, width * scale), std::max(24.0f, height * scale));
        Rimage_set_stretch(picture, R_STRETCH_FIT);
        Rimage_set_corner_radius(picture, 8.0f);
        Rimage_set_texture(picture, texture);
        Rslot_set_halign(picture, R_HALIGN_LEFT);
        Rwidget_set_accessible_name(picture, token.c_str());
        Rwidget_set_tooltip(picture, (token + " · " + std::filesystem::path(images[index]).filename().string() + " · click to see it large").c_str());
        make_viewable(picture, images[index], token + " · " + std::to_string(width) + " × " + std::to_string(height));
        if (images.size() > 1) {
            const auto caption = Rwidget_add_child(box, Rlabel_create(token.c_str()));
            Rlabel_set_text_size(caption, 12);
            Rwidget_set_class(caption, "muted");
        }
    }
    for (size_t i = 0; i < pasted_texts.size(); ++i) add_sent_paste(box, pasted_texts[i], folded_whole && i == 0);
    // A chat being opened fades in whole; an answer arriving now rises into place.
    Rwidget_set_transition(card, !user && !rendering_thread_ ? R_TRANSITION_FLY_UP : R_TRANSITION_FADE, 0.0f);
    Rwidget_add_child(id("transcript"), card);
    if (user && index != static_cast<size_t>(-1)) {
        add_user_message_footer(index);
        if (index < thread_messages_.size() && !thread_messages_[index].reaction.empty()) show_reaction(index, false);
    }
    // The rail marks what was said: your messages and the lead's answers, not errors or notes.
    if (user || role == "ORCHESTRATOR") note_rail_message(card, body, user);
    // What the person sends always shows; anything else only follows a reader who is at the end.
    follow_transcript(user);
    if (!user && role == "ORCHESTRATOR" && !rendering_thread_) run_answer_body_ = body;   // the run's answer, for its insignia
    if (!user && role == "ORCHESTRATOR") {
        answer_bodies_.push_back(body);
        // (its inline code is copied from the floating bar, not by a click of its own: one Copy)
        Rlabel_set_inline_copy(body, R_FALSE);
    }
    return body;
}

void App::show_pending(const std::string& role, const std::string& text) {
    // Starting, connected and thinking are the run's state: the composer's flight strip says it
    // (the run is said once). Only a failure to start is a message in the transcript.
    if (role != "START ERROR") {
        dismiss_pending();
        if (role == "THINKING") set_current_action("Thinking");
        else if (role == "CONNECTED") set_current_action("Connected · waiting for the agent");
        else set_current_action(std::string("Starting ") + harness_name());
        return;
    }
    if (!Rwidget_is_valid(pending_message_)) {
        pending_message_ = add_message(role, text);
        return;
    }
    Rlabel_set_text(pending_message_, text.c_str());
    const auto box = Rwidget_get_parent(pending_message_);
    const auto heading = heading_label(Rwidget_get_child(box, 0));
    if (Rwidget_is_valid(heading)) Rlabel_set_text(heading, role_heading(role, lead_agent_).c_str());
}

void App::dismiss_pending() {
    if (!Rwidget_is_valid(pending_message_)) return;
    const auto box = Rwidget_get_parent(pending_message_);
    const auto card = Rwidget_get_parent(box);
    if (Rwidget_is_valid(card)) Rwidget_destroy(card);
    pending_message_ = R_INVALID_ID;
}

void App::apply_message_style(Rid card, bool user) {
    float background[4];
    float outline[4];
    const auto content = Rwindow_get_content(window_);
    Rwidget_get_color(content, user ? R_COLOR_CONTROL : R_COLOR_WINDOW, &background[0], &background[1], &background[2], &background[3]);
    Rwidget_get_color(content, R_COLOR_BORDER, &outline[0], &outline[1], &outline[2], &outline[3]);
    Rwidget_set_material(card, user ? R_MATERIAL_DEFAULT : R_MATERIAL_SOLID);
    if (user) {
        // Your words carry a little of the accent, the colour Send wears: yours at a glance, not grey.
        float accent[4];
        Rwidget_get_color(content, R_COLOR_ACCENT, &accent[0], &accent[1], &accent[2], &accent[3]);
        for (int i = 0; i < 3; ++i) {
            background[i] += (accent[i] - background[i]) * 0.12f;
            outline[i] += (accent[i] - outline[i]) * 0.30f;
        }
    }
    Rborder_set_background(card, background[0], background[1], background[2], user ? background[3] : 0.0f);
    Rborder_set_outline(card, user ? 1 : 0, outline[0], outline[1], outline[2], outline[3]);
    // The corner by its receipt is the tight one: the bubble leans to your side.
    Rborder_set_corner_radius(card, user ? 14 : 0, user ? 14 : 0, user ? 4 : 0, user ? 14 : 0);
    Rwidget_set_max_size(card, user ? 680 : -1, -1);
    Rslot_set_halign(card, user ? R_HALIGN_RIGHT : R_HALIGN_FILL);
    // (Stellar's brief to an automaton: on the answer's side, an outline without the fill or the accent of your words)
    if (user && Rwidget_get_user_handle(card) == reinterpret_cast<void*>(static_cast<std::uintptr_t>(2))) {
        // (the text's own colour, faint: a theme's border can be as dark as its ink, and this is a quiet frame)
        Rwidget_get_color(content, R_COLOR_TEXT, &outline[0], &outline[1], &outline[2], &outline[3]);
        outline[3] *= 0.16f;
        Rwidget_set_material(card, R_MATERIAL_SOLID);
        Rborder_set_background(card, background[0], background[1], background[2], 0.0f);
        Rborder_set_outline(card, 1, outline[0], outline[1], outline[2], outline[3]);
        Rborder_set_corner_radius(card, 12, 12, 12, 12);
        Rslot_set_halign(card, R_HALIGN_LEFT);
    }
    auto box = Rwidget_get_child(card, 0);
    if (Rwidget_is_valid(box)) {
        // A message without a heading (Remote's own messages) starts with its body: that keeps the text colour.
        const auto heading = heading_label(Rwidget_get_child_count(box) > 1 ? Rwidget_get_child(box, 0) : R_INVALID_ID);
        if (Rwidget_is_valid(heading)) {
            // A failure is not the agent speaking: its heading takes Danger, not the agent's accent.
            // The agent's name is a quiet byline: the accent is kept for what acts.
            if (!user && error_role(Rlabel_get_text(heading))) set_label_danger(heading, true);
            else if (!user) Rwidget_set_class(heading, "muted");
            else Rwidget_set_color_role(heading, R_COLOR_TEXT, user ? R_COLOR_LINK : R_COLOR_ACCENT, 1.0f);
        }
    }
}

// Retry sits under the error it answers. Once a new run starts that error is history, so its
// button goes; it is collapsed, not destroyed, because the click that starts the run comes from it.
void App::hide_error_retry() {
    for (const auto row : trouble_rows_) if (Rwidget_is_valid(row)) Rwidget_set_visibility(row, R_COLLAPSED);
    trouble_rows_.clear();
    const auto transcript = id("transcript");
    for (int i = 0; i < Rwidget_get_child_count(transcript); ++i) {
        const auto card = Rwidget_get_child(transcript, i);
        if (Rwidget_get_type(card) != R_WIDGET_BORDER) continue;
        const auto box = Rwidget_get_child(card, 0);
        if (!Rwidget_is_valid(box)) continue;
        for (int child = 0; child < Rwidget_get_child_count(box); ++child) {
            const auto button = Rwidget_get_child(box, child);
            const char* bound = Rwidget_get_type(button) == R_WIDGET_BUTTON ? Rwidget_get_action(button) : nullptr;
            if (bound && std::strcmp(bound, "run.retry") == 0) Rwidget_set_visibility(button, R_COLLAPSED);
        }
    }
}

void App::add_tool_activity(const ClaudeEvent& event) {
    if (!Rwidget_is_valid(activity_expander_)) {
        // The expander's title is one string in one colour. The failure count is a label laid over
        // the right end of the header so it can take Danger; clicks pass through it to the header.
        const auto frame = Rwidget_add_child(id("transcript"), Rwidget_create(R_WIDGET_OVERLAY));
        Rwidget_set_user_handle(frame, reinterpret_cast<void*>(2));
        activity_expander_ = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_EXPANDER));
        Rslot_set_halign(activity_expander_, R_HALIGN_FILL);
        Rwidget_set_class(activity_expander_, "activity");
        // A plain line, not a band: no header fill, at rest or under the pointer.
        Rwidget_set_color(activity_expander_, R_COLOR_HEADER, 0.0f, 0.0f, 0.0f, 0.0f);
        Rwidget_set_color(activity_expander_, R_COLOR_HEADER_HOVERED, 0.0f, 0.0f, 0.0f, 0.0f);
        const auto header = Rwidget_add_child(frame, Rwidget_create(R_WIDGET_HBOX));
        Rwidget_set_size(header, -1.0f, Rwidget_get_metric(activity_expander_, R_METRIC_ROW_HEIGHT) + 4.0f);
        Rslot_set_halign(header, R_HALIGN_RIGHT);
        Rslot_set_valign(header, R_VALIGN_TOP);
        Rslot_set_padding(header, 0, 0, 12, 0);
        Rwidget_set_hit_testable(header, R_FALSE);
        activity_failed_label_ = Rwidget_add_child(header, Rlabel_create(""));
        Rlabel_set_text_size(activity_failed_label_, 12);
        Rslot_set_valign(activity_failed_label_, R_VALIGN_CENTER);
        Rwidget_set_hit_testable(activity_failed_label_, R_FALSE);
        Rwidget_set_visibility(activity_failed_label_, R_COLLAPSED);
        Rwidget_set_accessible_name(activity_expander_, "Work activity");
        Rwidget_set_accessible_description(activity_expander_, "What this run did, step by step. While it works its last steps show; press for all of them.");
        Rwidget_set_tooltip(activity_expander_, "Show every step of this run");
        // A thin rail under the chevron ties the steps into one timeline.
        const auto body = Rwidget_add_child(activity_expander_, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(body, 16);
        Rslot_set_padding(body, 29, 8, 12, 12);  // 29 puts the rail under the expander's chevron
        const auto rail = Rwidget_add_child(body, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(rail, 1.0f, -1.0f);
        Rslot_set_valign(rail, R_VALIGN_FILL);
        Rwidget_set_accessible_hidden(rail, R_TRUE);
        Rwidget_set_color_role(rail, R_COLOR_PANEL, R_COLOR_BORDER, 1.0f);
        activity_rows_ = Rwidget_add_child(body, Rwidget_create(R_WIDGET_VBOX));
        Rslot_set_fill(activity_rows_, 1);
        // Screenshots of the steps need the panel open (STELLAR_IDE_EXPAND_ACTIVITY, see PRODUCT.md).
        // While the run works its last steps stay open (trim_live_steps); they fold when it lands.
        activity_live_ = !std::getenv("STELLAR_IDE_EXPAND_ACTIVITY");
        Rexpander_set_expanded(activity_expander_, R_TRUE);
        Rexpander_set_changed_callback(activity_expander_, [](Rid sender, int expanded, void* user) {
            auto& app = *static_cast<App*>(user);
            if (!app.activity_live_ || sender != app.activity_expander_ || expanded) return;
            // Pressed while they follow the run: all of them, to read; pressed again, none.
            app.end_live_steps(false);
            app.encore_pending_.push_back([&app] { if (Rwidget_is_valid(app.activity_expander_)) Rexpander_set_expanded(app.activity_expander_, R_TRUE); });
        }, this);
        Rpanel_set_spacing(activity_rows_, 2);
        follow_transcript(false);
    }
    auto detail = event.detail;
    const auto root = workspace_.root().string();
    if (detail.rfind(root + "/", 0) == 0) detail.erase(0, root.size() + 1);
    std::replace(detail.begin(), detail.end(), '\n', ' ');
    // The command itself: what the harness shows for the call may only describe it ("Run the tests").
    auto command = tool_command(event.text);
    if (command.empty()) command = detail;
    std::replace(command.begin(), command.end(), '\n', ' ');
    if (const auto kind = verification_command_kind(command); !kind.empty()) {
        const auto check = std::find_if(active_checks_.begin(), active_checks_.end(), [&](const auto& item) {
            return item.id == event.tool_id;
        });
        if (check == active_checks_.end()) {
            active_checks_.push_back({event.tool_id, command, kind, VerificationStatus::Running, ""});
        } else {
            check->command = command;
            check->kind = kind;
        }
    }
    const auto existing = tool_activity_status_.find(event.tool_id);
    if (!event.tool_id.empty() && existing != tool_activity_status_.end()) {
        if (detail.empty() || !Rwidget_is_valid(existing->second)) return;
        const auto row = Rwidget_get_parent(existing->second);
        const auto action = Rlabel_get_text(Rwidget_get_child(row, 1));
        const auto target = Rwidget_get_child(row, 2);
        const auto display = shortened(detail, 180);
        const bool linked = editor_reference(workspace_.root(), display).has_value();
        Rlabel_set_markdown(target, linked ? R_TRUE : R_FALSE);
        Rlabel_set_text(target, activity_detail(workspace_.root(), display).c_str());
        if (linked) Rwidget_set_tooltip(target, "Open in Editor");
        const auto current = std::string(action) + " · " + shortened(detail, 56);
        update_activity_summary(current);
        set_current_action(current);
        return;
    }

    // One line per step: what was done, on what, and how long it took. Finished steps show only
    // their duration, so the eye lands on what is still running or failed.
    const auto action = tool_action(event);
    auto row = Rwidget_add_child(activity_rows_, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(row, 8);
    Rslot_set_padding(row, 0, 4, 0, 4);
    auto icon = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(icon, 15, 15);
    Rslot_set_valign(icon, R_VALIGN_CENTER);
    Rwidget_set_accessible_hidden(icon, R_TRUE);
    Rimage_set_texture(icon, Rtexture_create_from_file(tool_icon(event).c_str()));
    Rimage_set_tint_text(icon, R_TRUE);
    Rwidget_set_opacity(icon, 0.7f);
    auto label = Rwidget_add_child(row, Rlabel_create(action.c_str()));
    Rlabel_set_text_size(label, 12);
    Rwidget_set_class(label, "muted");
    Rwidget_set_min_size(label, action.size() > 12 ? -1.0f : 84.0f, 0);
    Rslot_set_valign(label, R_VALIGN_CENTER);
    const auto display = detail.empty() ? "Preparing tool input…" : shortened(detail, 180);
    const bool linked = !detail.empty() && editor_reference(workspace_.root(), display).has_value();
    auto target = Rwidget_add_child(row, Rlabel_create(activity_detail(workspace_.root(), display).c_str()));
    Rslot_set_fill(target, 1);
    Rlabel_set_text_size(target, 12);
    Rlabel_set_wrap(target, R_TRUE);
    Rlabel_set_markdown(target, linked ? R_TRUE : R_FALSE);
    Rlabel_set_link_callback(target, wiki_link, this);
    if (linked) Rwidget_set_tooltip(target, "Open in Editor");
    auto status = Rwidget_add_child(row, Rlabel_create("running"));
    Rlabel_set_text_size(status, 12);
    Rwidget_set_min_size(status, 52, 0);
    Rlabel_set_text_align(status, R_TEXT_ALIGN_RIGHT);
    Rslot_set_valign(status, R_VALIGN_CENTER);
    Rslot_set_valign(target, R_VALIGN_CENTER);
    set_activity_status(status, "running", R_COLOR_ACCENT);
    if (!event.tool_id.empty()) {
        tool_activity_status_[event.tool_id] = status;
        tool_started_[event.tool_id] = std::chrono::steady_clock::now();
    }
    ++activity_kinds_[activity_noun(event)];
    ++activity_count_;
    update_activity_summary(action + (detail.empty() ? "" : " · " + shortened(detail, 56)));
    trim_live_steps();
}

// The answer being written turned out to hold nothing: its card goes.
void App::drop_streaming_answer() {
    if (Rwidget_is_valid(current_message_)) {
        const auto box = Rwidget_get_parent(current_message_);
        const auto card = Rwidget_is_valid(box) ? Rwidget_get_parent(box) : R_INVALID_ID;
        if (Rwidget_is_valid(card) && Rwidget_get_parent(card) == id("transcript")) Rwidget_destroy(card);
    }
    current_message_ = streaming_copy_ = R_INVALID_ID;
    rail_dirty_ = true;
}

// An answer's Copy takes no line of its own: it stands after the answer's last word, and is seen only
// while the pointer is over that answer (or just after a copy, while it says so). Where the last line
// leaves it no room, or the answer ends in something that is not a line of words, it keeps its own line.
void App::tend_answer_copies() {
    std::erase_if(answer_copies_, [](const AnswerCopy& one) { return !Rwidget_is_valid(one.copy) || !Rwidget_is_valid(one.body); });
    float mx = 0.0f, my = 0.0f;
    Rwindow_get_mouse_position(window_, &mx, &my);
    for (auto& one : answer_copies_) {
        if (Rwidget_get_visibility(one.copy) != R_VISIBLE) continue;
        float lx = 0, ly = 0, lw = 0, lh = 0, bx = 0, by = 0, bw = 0, bh = 0, cx = 0, cy = 0, cw = 0, ch = 0;
        Rwidget_get_rect(one.body, &lx, &ly, &lw, &lh);
        Rwidget_get_rect(one.copy, &bx, &by, &bw, &bh);
        Rwidget_get_rect(one.card, &cx, &cy, &cw, &ch);
        if (lw <= 0.0f || bw <= 0.0f) continue;
        float ex = 0, ey = 0, eh = 0, left = -6.0f, top = 0.0f;
        if (Rlabel_get_text_end(one.body, &ex, &ey, &eh) && ex + 4.0f + bw <= lw && lh - (ey + eh) < 14.0f) {
            // (where it would stand with no padding is known from where it stands with the one it has)
            left = std::round(ex + 4.0f);
            top = std::round(ly + ey + (eh - bh) * 0.5f - (by - one.top));
        }
        if (left != one.left || top != one.top) {
            one.left = left;
            one.top = top;
            Rslot_set_padding(one.copy, left, top, 0, 0);
        }
        const bool over = (mx >= cx && mx <= cx + cw && my >= cy && my <= cy + ch) || (Rwidget_is_valid(copied_image_) && Rwidget_get_parent(copied_image_) == one.copy);
        if (over != one.seen) {
            one.seen = over;
            Rwidget_set_opacity(one.copy, over ? 1.0f : 0.0f);
            Rwindow_request_redraw(window_);
        }
    }
}

void App::reveal_streaming_copy() {
    if (Rwidget_is_valid(streaming_copy_)) Rwidget_set_visibility(streaming_copy_, R_VISIBLE);
    streaming_copy_ = R_INVALID_ID;
}

void App::update_activity_summary(const std::string& current) {
    if (!Rwidget_is_valid(activity_expander_)) return;
    const auto steps = std::to_string(activity_count_) + (activity_count_ == 1 ? " step" : " steps");
    // While the lead works, the composer's flight strip says what it does now: the group only counts.
    const auto title = current.empty() || lead_process_->running() ? steps : current;
    Rexpander_set_title(activity_expander_, title.c_str());
}

void App::set_activity_status(Rid label, const std::string& text, int color) {
    Rwidget_set_color_role(label, R_COLOR_TEXT, static_cast<RColorRole>(color), 1.0f);
    Rlabel_set_text(label, text.c_str());
}

// How long a finished step took. Empty when it is not known, as for a run replayed from its events.
std::string App::activity_duration(const std::string& tool_id) const {
    const auto started = tool_started_.find(tool_id);
    if (started == tool_started_.end()) return {};
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started->second).count();
    if (ms < 100) return {};
    char text[32];
    if (ms < 10'000) std::snprintf(text, sizeof text, "%.1fs", ms / 1000.0);
    else if (ms < 60'000) std::snprintf(text, sizeof text, "%llds", static_cast<long long>(ms / 1000));
    else std::snprintf(text, sizeof text, "%lldm %02llds", static_cast<long long>(ms / 60'000), static_cast<long long>(ms / 1000 % 60));
    return text;
}

void App::finish_activity(bool error) {
    reveal_streaming_copy();
    end_live_steps(true);
    if (!Rwidget_is_valid(activity_expander_)) return;
    for (auto& [tool, status] : tool_activity_status_) {
        if (Rwidget_is_valid(status) && std::string(Rlabel_get_text(status)) == "running") {
            if (error) set_activity_status(status, "failed", R_COLOR_DANGER);
            else set_activity_status(status, activity_duration(tool), R_COLOR_TEXT_PLACEHOLDER);
        }
    }
    // "Work activity · 5 steps · 4 commands · 1 read": the most frequent kinds first.
    std::vector<std::pair<std::string, int>> kinds(activity_kinds_.begin(), activity_kinds_.end());
    std::stable_sort(kinds.begin(), kinds.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string breakdown;
    for (size_t index = 0; index < kinds.size() && index < 3 && kinds.size() > 1; ++index) {
        const auto& noun = kinds[index].first;
        const bool sibilant = noun.size() > 1 && noun.compare(noun.size() - 2, 2, "ch") == 0;
        breakdown += " · " + std::to_string(kinds[index].second) + " " + noun + (kinds[index].second == 1 ? "" : sibilant ? "es" : "s");
    }
    const auto steps = std::to_string(activity_count_) + (activity_count_ == 1 ? " step" : " steps");
    const auto title = steps + breakdown;
    Rexpander_set_title(activity_expander_, title.c_str());
    if (Rwidget_is_valid(activity_failed_label_) && activity_failed_ > 0) {
        // (in Warning: a step went wrong, the run did not; when the run fails its title says so)
        Rlabel_set_text(activity_failed_label_, (std::to_string(activity_failed_) + (activity_failed_ == 1 ? " error" : " errors")).c_str());
        if (error) set_label_danger(activity_failed_label_, true);
        else Rwidget_set_color_role(activity_failed_label_, R_COLOR_TEXT, R_COLOR_WARNING, 1.0f);
        Rwidget_set_visibility(activity_failed_label_, R_VISIBLE);
        Rwidget_set_accessible_description(activity_expander_,
            (counted(static_cast<size_t>(activity_failed_), "step") + " got an error. Expand to inspect individual steps.").c_str());
    }
}

namespace {

// "9s", "2m 05s", "1h 04m": a run's length as it is said, not as a clock.
std::string run_duration_text(double elapsed) { return turns::duration_text(elapsed); }

} // namespace

namespace {

// "1.3M", "48k", "7.8k", "512": token counts as they are read at a glance.
std::string compact_count(std::uint64_t value) { return turns::compact_count(value); }

std::string command_output(const std::string& command) {
    std::string output;
    FILE* pipe = popen((command + " 2>/dev/null").c_str(), "r");
    if (!pipe) return output;
    char buffer[4096];
    while (const size_t read = std::fread(buffer, 1, sizeof buffer, pipe)) output.append(buffer, read);
    pclose(pipe);
    return output;
}

std::string trimmed(std::string text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

// Counts the added and removed lines of a unified diff, headers excluded.
void count_turn_diff(const std::string& diff, int& added, int& removed) {
    std::istringstream lines(diff);
    std::string line;
    bool body = false;   // the file's --- and +++ lines come before its first hunk
    while (std::getline(lines, line)) {
        if (line.rfind("@@", 0) == 0) { body = true; continue; }
        if (!body) continue;
        if (!line.empty() && line.front() == '+') ++added;
        else if (!line.empty() && line.front() == '-') ++removed;
    }
}

} // namespace

std::string App::take_team_note(std::string& text) {
    return split_team_note(text);
}

void App::reset_turn_record() {
    run_turn_files_.clear();
    run_turn_commits_.clear();
    run_team_note_.clear();
    run_cache_tokens_ = 0;
    latest_close_index_ = static_cast<size_t>(-1);
    run_git_head_ = trimmed(command_output("git -C " + shell_quote(workspace_.root().string()) + " rev-parse HEAD"));
}

// The commits this run added on top of the HEAD it started from, oldest first.
void App::collect_turn_commits() {
    run_turn_commits_.clear();
    if (run_git_head_.empty()) return;
    const auto log = command_output("git -C " + shell_quote(workspace_.root().string()) +
        " log --reverse --no-color --format=%x1e%h%x1f%s --numstat " + shell_quote(run_git_head_) + "..HEAD");
    std::istringstream records(log);
    std::string record;
    while (std::getline(records, record, '\x1e')) {
        std::istringstream lines(record);
        std::string header;
        if (!std::getline(lines, header)) continue;
        const auto separator = header.find('\x1f');
        if (separator == std::string::npos) continue;
        TurnCommit commit;
        commit.sha = header.substr(0, separator);
        commit.subject = header.substr(separator + 1);
        std::string line;
        while (std::getline(lines, line)) {
            int added = 0, removed = 0;
            if (std::sscanf(line.c_str(), "%d\t%d", &added, &removed) == 2) {
                commit.added += added;
                commit.removed += removed;
            }
        }
        run_turn_commits_.push_back(std::move(commit));
    }
}

ThreadRunClose App::live_run_close() const {
    ThreadRunClose close;
    close.stopped = run_close_stopped_;
    close.elapsed_seconds = run_elapsed_seconds_ > 0 ? run_elapsed_seconds_
        : std::chrono::duration<double>(std::chrono::steady_clock::now() - run_started_).count();
    close.steps = activity_count_;
    close.changed_files = static_cast<int>(run_turn_files_.size());
    close.failed_steps = activity_failed_;
    close.usage_reported = run_usage_reported_;
    close.cost_usd = run_cost_usd_;
    close.input_tokens = static_cast<int>(run_input_tokens_);
    close.output_tokens = static_cast<int>(run_output_tokens_);
    close.cache_tokens = static_cast<int>(run_cache_tokens_);
    close.checkpoint_id = last_finished_checkpoint_id_;
    close.files = run_turn_files_;
    close.commits = run_turn_commits_;
    close.team_note = run_team_note_;
    close.transcript_end = transcript_text_.size();
    // A harness that reports tokens but no cost (Kimi Code) gets an estimate at list prices.
    const bool cost_reported = run_usage_reported_ && run_cost_usd_ >= 0.0;
    if (!cost_reported && run_usage_reported_ && (run_input_tokens_ > 0 || run_output_tokens_ > 0)) {
        if (const auto price = price_table_.find(run_harness_, run_model_)) {
            close.estimated_cost_usd = estimate_cost(*price, run_input_tokens_, run_output_tokens_, run_cache_tokens_);
            std::ostringstream basis;
            basis << std::setprecision(3) << price->model << ": $" << price->input << " in · $" << price->output
                  << " out · $" << price->cache_read << " cached per million tokens";
            close.estimate_basis = basis.str();
        }
    }
    return close;
}

// Each run leaves a "RUN CLOSE" entry in the chat, so every turn keeps its figures, changes and note.
size_t App::upsert_run_close_message(const ThreadRunClose& close) {
    latest_close_index_ = turns::close(thread_messages_, close, latest_close_index_);
    return latest_close_index_;
}

// A finished run closes with its turn: what it changed, the agent's note for the team, and one
// quiet line of figures and actions. The latest turn keeps live labels for figures that arrive late.
void App::add_run_close(bool stopped) {
    reveal_streaming_copy();
    // A run may have changed the open task's worktree; its diff is read again next time it shows,
    // and at once if the Worktrees page is open (see frame).
    mission_diff_loaded_.clear();
    mission_refresh_pending_ = true;
    retire_run_close();
    run_close_stopped_ = stopped;
    ThreadRunClose close;
    size_t index = static_cast<size_t>(-1);
    if (run_close_from_storage_ && stored_run_close_) {
        close = *stored_run_close_;
        index = latest_close_index_;
    } else {
        collect_turn_commits();
        close = live_run_close();
        index = upsert_run_close_message(close);
    }
    render_run_close(close, index, true);
    update_run_close_figures();
    update_run_close_actions();
    follow_transcript(false);
    transcript_settle_until_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(900);
}

Rid App::add_turn_icon_button(Rid parent, const char* icon, const char* tooltip, size_t index,
                              void (*clicked)(Rid, void*)) {
    const auto button = Rwidget_add_child(parent, controls::button("", controls::Button::Chrome));
    Rwidget_set_size(button, 28.0f, 28.0f);
    Rwidget_set_metric(button, R_METRIC_PADDING_X, 0.0f);
    Rwidget_set_metric(button, R_METRIC_PADDING_Y, 0.0f);
    Rwidget_set_tooltip(button, tooltip);
    Rwidget_set_accessible_name(button, tooltip);
    Rslot_set_valign(button, R_VALIGN_CENTER);
    const auto glyph = Rwidget_add_child(button, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(glyph, 15.0f, 15.0f);
    Rwidget_set_hit_testable(glyph, R_FALSE);
    Rwidget_set_accessible_hidden(glyph, R_TRUE);
    Rimage_set_tint_text(glyph, R_TRUE);
    controls::quiet_glyph(button, glyph);
    Rslot_set_halign(glyph, R_HALIGN_CENTER);
    Rslot_set_valign(glyph, R_VALIGN_CENTER);
    if (const auto texture = icon_texture(icon); Rtexture_is_valid(texture)) Rimage_set_texture(glyph, texture);
    Rwidget_set_user_handle(button, reinterpret_cast<void*>(static_cast<std::uintptr_t>(index)));
    Rbutton_set_clicked_callback(button, clicked, this);
    return button;
}

void App::colour_turn_label(Rid label, int role) {
    Rwidget_set_color_role(label, R_COLOR_TEXT, static_cast<RColorRole>(role), 1.0f);
}

Rid App::add_turn_drawer(Rid row, Rid drawers, const std::string& title, const char* tooltip, Rid body, bool open, bool inert, const char* icon, const std::string& count) {
    (void)drawers;
    // A pill: its sign, its name, its count in the data face; lit while its lens is open.
    const auto button = Rwidget_add_child(row, controls::button("", controls::Button::Flat));
    Rwidget_set_size(button, -1.0f, 30.0f);
    Rwidget_set_metric(button, R_METRIC_PADDING_X, 12.0f);
    Rwidget_set_metric(button, R_METRIC_CORNER_RADIUS, 15.0f);
    Rwidget_set_tooltip(button, tooltip);
    Rwidget_set_accessible_name(button, (title + (count.empty() ? "" : ", " + count)).c_str());
    Rslot_set_valign(button, R_VALIGN_CENTER);
    const auto content = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(content, 7);
    Rwidget_set_hit_testable(content, R_FALSE);
    Rslot_set_valign(content, R_VALIGN_CENTER);
    const auto sign = Rwidget_add_child(content, Rwidget_create(R_WIDGET_IMAGE));
    Rwidget_set_size(sign, 14.0f, 14.0f);
    Rimage_set_tint_text(sign, R_TRUE);
    Rwidget_set_hit_testable(sign, R_FALSE);
    Rwidget_set_accessible_hidden(sign, R_TRUE);
    Rslot_set_valign(sign, R_VALIGN_CENTER);
    if (const auto texture = icon_texture(icon); Rtexture_is_valid(texture)) Rimage_set_texture(sign, texture);
    const auto label = Rwidget_add_child(content, Rlabel_create(title.c_str()));
    Rlabel_set_text_size(label, 13);
    Rwidget_set_hit_testable(label, R_FALSE);
    Rslot_set_valign(label, R_VALIGN_CENTER);
    if (!count.empty()) {
        const auto number = Rwidget_add_child(content, Rlabel_create(count.c_str()));
        Rlabel_set_text_size(number, 11);
        Rlabel_set_font(number, Rfont_get_monospace());
        Rwidget_set_class(number, "muted");
        Rwidget_set_hit_testable(number, R_FALSE);
        Rslot_set_valign(number, R_VALIGN_CENTER);
    }
    TurnDrawer drawer{row, button, sign, label, body};
    // Old turns' drawers go with their transcript; forget them before adding.
    turn_drawers_.erase(std::remove_if(turn_drawers_.begin(), turn_drawers_.end(), [](const TurnDrawer& item) {
        return !Rwidget_is_valid(item.button);
    }), turn_drawers_.end());
    turn_drawers_.push_back(drawer);
    Rwidget_set_visibility(body, open ? R_VISIBLE : R_COLLAPSED);
    controls::set_segment(button, open);
    if (inert) {
        Rwidget_set_hit_testable(button, R_FALSE);
    } else {
        Rbutton_set_clicked_callback(button, [](Rid clicked, void* user) {
            static_cast<App*>(user)->toggle_turn_drawer(clicked);
        }, this);
    }
    return button;
}

void App::toggle_turn_drawer(Rid button) {
    const auto found = std::find_if(turn_drawers_.begin(), turn_drawers_.end(), [&](const TurnDrawer& item) { return item.button == button; });
    if (found == turn_drawers_.end()) return;
    const bool opening = Rwidget_get_visibility(found->body) != R_VISIBLE;
    for (auto& drawer : turn_drawers_) {
        if (drawer.row != found->row || !Rwidget_is_valid(drawer.button)) continue;
        const bool open = opening && drawer.button == button;
        Rwidget_set_visibility(drawer.body, open ? R_VISIBLE : R_COLLAPSED);
        controls::set_segment(drawer.button, open);
    }
}

void App::render_run_close(const ThreadRunClose& close, size_t index, bool latest, Rid parent) {
    // Into another list (an Encore place) the turn is drawn the same but does nothing: its
    // buttons belong to the live chat, so they are inert there and nothing is registered.
    const bool inert = parent != R_INVALID_ID;
    if (inert) latest = false;
    const auto content = Rwindow_get_content(window_);
    const auto turn = Rwidget_add_child(inert ? parent : id("transcript"), Rwidget_create(R_WIDGET_VBOX));
    Rwidget_set_user_handle(turn, reinterpret_cast<void*>(2));
    Rpanel_set_spacing(turn, 8);
    Rwidget_set_accessible_name(turn, "Run summary");
    TurnWidgets widgets;
    const auto small_label = [&](Rid parent, const std::string& text, float size, const char* style) {
        const auto label = Rwidget_add_child(parent, Rlabel_create(text.c_str()));
        Rlabel_set_text_size(label, size);
        if (style) Rwidget_set_class(label, style);
        Rslot_set_valign(label, R_VALIGN_CENTER);
        return label;
    };
    const auto diff_counts = [&](Rid parent, int added, int removed, float size) {
        if (added > 0 || removed == 0) colour_turn_label(small_label(parent, "+" + std::to_string(added), size, nullptr), R_COLOR_SUCCESS);
        if (removed > 0) colour_turn_label(small_label(parent, "−" + std::to_string(removed), size, nullptr), R_COLOR_DANGER);
    };

    // The answer's copy action moves into this turn's footer, next to the other actions.
    if (!inert && index < thread_messages_.size()) {
        const auto transcript = id("transcript");
        for (int i = Rwidget_get_child_count(transcript) - 2; i >= 0; --i) {
            const auto card = Rwidget_get_child(transcript, i);
            if (Rwidget_get_user_handle(card) == reinterpret_cast<void*>(1)) break;
            if (Rwidget_get_type(card) != R_WIDGET_BORDER || Rwidget_get_user_handle(card) != nullptr) continue;
            const auto box = Rwidget_get_child(card, 0);
            for (int child = 0; Rwidget_is_valid(box) && child < Rwidget_get_child_count(box); ++child) {
                const auto button = Rwidget_get_child(box, child);
                const char* bound = Rwidget_get_type(button) == R_WIDGET_BUTTON ? Rwidget_get_action(button) : "-";
                if (!bound || !*bound) Rwidget_set_visibility(button, R_COLLAPSED);
            }
            break;
        }
    }

    // The debrief (DESIGN.md): the whole close is one card. Its first line says what happened with
    // every figure and the run's two actions; under it the checks, then the lenses (Changes, Activity,
    // Crew), one open at a time; then one footer.
    // No frame and no ground of its own: a box here would read as a second composer under the
    // answer. The lines and the rules hold it together.
    const auto deck = Rwidget_add_child(turn, Rwidget_create(R_WIDGET_VBOX));
    Rslot_set_halign(deck, R_HALIGN_FILL);
    const auto head = Rwidget_add_child(deck, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(head, 8);
    Rwidget_set_size(head, -1.0f, 40.0f);
    Rslot_set_padding(head, 2, 0, 0, 0);
    if (close.stopped) {
        const auto state = Rwidget_add_child(head, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(state, 16.0f, 16.0f);
        Rwidget_set_accessible_hidden(state, R_TRUE);
        Rslot_set_valign(state, R_VALIGN_CENTER);
        Rslot_set_padding(state, 0, 0, 2, 0);
        if (const auto texture = icon_texture("stop"); Rtexture_is_valid(texture)) Rimage_set_texture(state, texture);
        Rimage_set_tint_role(state, R_COLOR_WARNING, 1.0f);
    } else {
        // The same tick, drawn the same way and at the same size, as the checks' beside it ("Build passed").
        const auto state = Rwidget_add_child(head, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(state, 16.0f, 16.0f);
        Rwidget_set_hit_testable(state, R_FALSE);
        Rwidget_set_accessible_hidden(state, R_TRUE);
        Rslot_set_valign(state, R_VALIGN_CENTER);
        Rslot_set_padding(state, 0, 0, 2, 0);
        Rcustom_set_paint_callback(state, [](Rid widget, RPainter* painter, float width, float height, void*) {
            float c[4];
            Rwidget_get_color(widget, R_COLOR_SUCCESS, &c[0], &c[1], &c[2], &c[3]);
            paint_check(painter, width * 0.5f, height * 0.5f, 17.0f, 1.0f, c, 1.0f);
        }, nullptr);
    }
    // Every figure on the first line, in one run: time and steps, errors, cost, then the tokens.
    widgets.figures = small_label(head, "", 13, nullptr);
    widgets.failed = small_label(head, "", 13, nullptr);
    widgets.cost = small_label(head, "", 13, "muted");
    for (const auto& [icon, slot] : {std::pair{"tokens-in", &widgets.input}, {"tokens-out", &widgets.output}, {"cache", &widgets.cache}}) {
        const auto chip = Rwidget_add_child(head, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(chip, 4);
        Rslot_set_padding(chip, 8, 0, 0, 0);
        Rslot_set_valign(chip, R_VALIGN_CENTER);
        const auto glyph = Rwidget_add_child(chip, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(glyph, 12.0f, 12.0f);
        Rimage_set_tint_text(glyph, R_TRUE);
        Rwidget_set_opacity(glyph, 0.55f);
        Rwidget_set_accessible_hidden(glyph, R_TRUE);
        Rslot_set_valign(glyph, R_VALIGN_CENTER);
        if (const auto texture = icon_texture(icon); Rtexture_is_valid(texture)) Rimage_set_texture(glyph, texture);
        const auto number = small_label(chip, "", 11, "muted");
        Rlabel_set_font(number, Rfont_get_monospace());
        *slot = chip;
    }
    const auto head_spacer = Rwidget_add_child(head, Rwidget_create(R_WIDGET_SPACER));
    Rslot_set_fill(head_spacer, 1);
    // In a narrow place the token figures go first, then the cost, then the time and steps.
    fit_row(head, {{widgets.input, widgets.output, widgets.cache}, {widgets.cost}, {widgets.figures}});

    if (!inert) add_local_cards(deck, index, latest);
    add_proof(deck, close, index, latest, inert, head, head_spacer);
    // The second line: the lenses at its start, the footer's signs at its end.
    const auto lenses = Rwidget_add_child(deck, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(lenses, 4);
    Rwidget_set_size(lenses, -1.0f, 40.0f);
    Rslot_set_padding(lenses, 0, 0, 0, 0);
    Rwidget_set_accessible_name(lenses, "What this run did");
    const auto drawers = Rwidget_add_child(deck, Rwidget_create(R_WIDGET_VBOX));
    // (Work activity's state is read first: an open one keeps its lens open over Changes)
    const bool work_was_open = latest && !inert && Rwidget_is_valid(activity_expander_) && Rwidget_get_child_count(activity_expander_) > 0 &&
                               Rexpander_is_expanded(activity_expander_) == R_TRUE;

    // What the run changed: its commits and files, with their line counts, folded into one card.
    if (!close.files.empty() || !close.commits.empty()) {
        int added = 0, removed = 0;
        for (const auto& file : close.files) { added += file.added; removed += file.removed; }
        if (close.files.empty()) for (const auto& commit : close.commits) { added += commit.added; removed += commit.removed; }
        std::string title = close.files.empty()
            ? counted(close.commits.size(), "commit") + " this turn"
            : counted(close.files.size(), "file") + " changed this turn";
        if (!close.files.empty() && !close.commits.empty()) title += " · " + counted(close.commits.size(), "commit");
        // The run's two actions stand at the end of the first line, as every run's do.
        const auto header = head;
        const auto* checkpoint = checkpoint_store_.find(close.checkpoint_id);
        // (a turn that left only documents and pictures wrote no code to play back)
        const bool wrote_code = std::any_of(close.files.begin(), close.files.end(), [](const TurnFile& file) { return path_needs_proof(file.path); });
        if (checkpoint && !inert && wrote_code && !checkpoint_store_.steps(checkpoint->id).empty()) {
            const auto play = run_action(header, "play", "Play back", "See how the code was written, step by step", 30.0f);   // (in the card's first line)
            Rwidget_set_user_handle(play, reinterpret_cast<void*>(static_cast<std::uintptr_t>(index)));
            Rbutton_set_clicked_callback(play, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
                const auto checkpoint = at < app.thread_messages_.size() ? app.thread_messages_[at].close.checkpoint_id
                    : app.stored_run_close_ ? app.stored_run_close_->checkpoint_id : std::string{};
                if (checkpoint.empty()) return;
                if (app.encore_.on) return app.set_status("Leave the side-by-side view to play a run back beside its chat");
                app.open_watch(checkpoint, false);
                app.show_watch_step(0);
                app.watch_action("watch.play");
            }, this);
        }
        // A turn that only fetched pictures (or sounds, fonts, archives) has no lines to review: its file is
        // named in the card below, and that is all there is to say (a mission's worktree is still landed from Review).
        const bool only_pictures = !close.files.empty() && std::all_of(close.files.begin(), close.files.end(), [](const TurnFile& file) { return path_is_picture(file.path); });
        if (checkpoint && !checkpoint->changes.empty() && (!only_pictures || !active_mission_id_.empty())) {
            const auto review = run_action(header, "nav-review", "Review", latest && !active_mission_id_.empty()
                ? "Open this worktree's diff, to land or drop it" : "Open this run's checkpoint in Review", 30.0f);
            Rwidget_set_user_handle(review, reinterpret_cast<void*>(static_cast<std::uintptr_t>(index)));
            Rbutton_set_clicked_callback(review, [](Rid button, void* user) {
                auto& app = *static_cast<App*>(user);
                const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
                if (at == app.latest_close_index_ && !app.active_mission_id_.empty()) {
                    Raction_fire("mission.review.active", button);
                    return;
                }
                const auto checkpoint = at < app.thread_messages_.size() ? app.thread_messages_[at].close.checkpoint_id
                    : app.stored_run_close_ ? app.stored_run_close_->checkpoint_id : std::string{};
                if (checkpoint.empty()) return;
                app.run_close_checkpoint_id_ = checkpoint;
                Raction_fire("checkpoint.review", button);
            }, this);
        }
        const auto rows = Rwidget_add_child(drawers, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(rows, 8);
        Rslot_set_padding(rows, 20, 2, 16, 14);
        Rwidget_set_accessible_name(rows, title.c_str());
        for (const auto& commit : close.commits) {
            const auto row = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 12);
            const auto sha = small_label(row, commit.sha, 11, "muted");
            Rlabel_set_font(sha, Rfont_get_monospace());
            const auto subject = small_label(row, commit.subject, 13, nullptr);
            Rslot_set_fill(subject, 1);
            diff_counts(row, commit.added, commit.removed, 11);
        }
        for (const auto& file : close.files) {
            const auto row = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 12);
            const auto kind = small_label(row, std::string(1, file.kind), 11, "muted");
            Rlabel_set_font(kind, Rfont_get_monospace());
            Rwidget_set_size(kind, 10.0f, -1.0f);
            const std::filesystem::path path(file.path);
            // A picture the turn left is looked at beside the talk, among the turn's other pictures.
            if (file.kind != 'D' && shows_as_picture(path)) {
                std::vector<std::filesystem::path> pictures;
                size_t at = 0;
                for (const auto& other : close.files) {
                    if (other.kind == 'D' || !shows_as_picture(other.path)) continue;
                    if (other.path == file.path) at = pictures.size();
                    pictures.push_back(workspace_.root() / other.path);
                }
                turn_pictures_.push_back({std::move(pictures), at});
                if (turn_pictures_.size() > 400) turn_pictures_.erase(turn_pictures_.begin(), turn_pictures_.begin() + 200), turn_pictures_base_ += 200;
                Rwidget_set_user_handle(row, reinterpret_cast<void*>(static_cast<std::uintptr_t>(turn_pictures_base_ + turn_pictures_.size())));
                Rwidget_set_hit_testable(row, R_TRUE);
                Rwidget_set_tooltip(row, "See it here, beside the talk");
                Rwidget_set_cursor(row, R_CURSOR_HAND);
                Rwidget_set_event_callback(row, [](Rid clicked, const REvent* event, void* user) -> int {
                    if (event->type != R_EVENT_MOUSE_DOWN || event->button != R_MOUSE_LEFT) return R_FALSE;
                    auto& app = *static_cast<App*>(user);
                    const auto handle = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(clicked));
                    if (handle <= app.turn_pictures_base_ || handle - app.turn_pictures_base_ > app.turn_pictures_.size()) return R_FALSE;
                    const auto& one = app.turn_pictures_[handle - app.turn_pictures_base_ - 1];
                    app.encore_pending_.push_back([&app, pictures = one.first, at = one.second] { app.show_pictures(pictures, at); });
                    return R_TRUE;
                }, this);
            }
            small_label(row, path.filename().string(), 13, nullptr);
            const auto folder = small_label(row, path.parent_path().generic_string(), 11, "muted");
            Rslot_set_fill(folder, 1);
            diff_counts(row, file.added, file.removed, 11);
        }
        std::string count = close.files.empty() ? std::to_string(close.commits.size()) : std::to_string(close.files.size());
        if (added > 0 || removed == 0) count += " · +" + std::to_string(added);
        if (removed > 0) count += (added > 0 ? " −" : " · −") + std::to_string(removed);
        add_turn_drawer(lenses, drawers, close.files.empty() ? "Commits" : "Changes", title.c_str(), rows,
                        close.files.size() + close.commits.size() <= 6 && !work_was_open, inert, "nav-files", count);
    }

    // How the turn was done, folded under the answer on one quiet row: the Work activity (its steps
    // move here from above the answer once the run closes) and the crew log, the agent's own account
    // for teammates who were not watching. One drawer opens at a time, under the row.
    Rid work_body = R_INVALID_ID;
    std::string work_title;
    bool work_open = false;
    if (latest && !inert && Rwidget_is_valid(activity_expander_) && Rwidget_get_child_count(activity_expander_) > 0) {
        work_title = Rexpander_get_title(activity_expander_);
        if (activity_failed_ > 0) work_title += " · " + std::to_string(activity_failed_) + (activity_failed_ == 1 ? " error" : " errors");
        work_open = Rexpander_is_expanded(activity_expander_) == R_TRUE;
        work_body = Rwidget_get_child(activity_expander_, 0);
    }
    if (Rwidget_is_valid(work_body) || !close.team_note.empty()) {
        if (Rwidget_is_valid(work_body)) {
            const auto body = Rwidget_add_child(drawers, work_body);
            Rslot_set_padding(body, 16, 2, 16, 12);
            const auto frame = Rwidget_get_parent(activity_expander_);
            Rwidget_destroy(Rwidget_is_valid(frame) && frame != id("transcript") ? frame : activity_expander_);
            activity_expander_ = R_INVALID_ID;
            activity_failed_label_ = R_INVALID_ID;
            // In words: "5 steps · 1 failed", not "5 · 1!".
            std::string steps = close.steps > 0 ? counted(static_cast<size_t>(close.steps), "step") : std::string();
            if (activity_failed_ > 0) steps += (steps.empty() ? "" : " · ") + std::to_string(activity_failed_) + " failed";
            add_turn_drawer(lenses, drawers, "Activity", "The tools this run used, step by step", body, work_open, inert, "activity", steps);
        }
        if (!close.team_note.empty()) {
            const auto body = Rwidget_add_child(drawers, Rwidget_create(R_WIDGET_VBOX));
            const auto note = small_label(body, close.team_note, 13, nullptr);
            Rlabel_set_wrap(note, R_TRUE);
            Rlabel_set_markdown(note, R_TRUE);
            Rslot_set_padding(note, 20, 2, 16, 12);
            add_turn_drawer(lenses, drawers, "Crew", "The crew's log: what was asked, where, and what was done, for teammates who were not watching", body, false, inert, "team");
        }
    }

    // The footer's signs (rate it, then what can be done with the answer) end the lenses' line; with
    // no lens and no checks they end the first line, and the close is one slim line.
    const bool slim = Rwidget_get_child_count(lenses) == 0 && Rwidget_get_child_count(deck) == 3;
    if (slim) Rwidget_set_visibility(lenses, R_COLLAPSED);
    const auto row = slim ? head : lenses;
    if (!slim) Rslot_set_fill(Rwidget_add_child(row, Rwidget_create(R_WIDGET_SPACER)), 1);   // (the signs at the line's end)
    const bool stored_turn = inert || (index < thread_messages_.size() && thread_messages_[index].has_close);
    if (stored_turn) {
        widgets.up = add_turn_icon_button(row, "thumb-up", "Helpful", index, [](Rid button, void* user) {
            static_cast<App*>(user)->rate_turn(static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))), 1);
        });
        widgets.down = add_turn_icon_button(row, "thumb-down", "Not helpful · tell the agent why", index, [](Rid button, void* user) {
            static_cast<App*>(user)->rate_turn(static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))), -1);
        });
        Rslot_set_padding(widgets.down, 0, 0, 8, 0);
    }
    if (latest) {
        // Without a changes card (a legacy turn), the changes are still one click away.
        // Reviewing is optional: a quiet item of the footer (flat, 12px, the figures' opacity, its
        // sign first), not a button that calls for attention. 28 high, as the footer's icon buttons,
        // so the line keeps one height with or without it and a place does not jump on focus.
        const auto action = [&](const char* text, const char* name, const char* tooltip, const char* icon) {
            const auto button = Rwidget_add_child(row, controls::button("", controls::Button::Chrome));
            Rwidget_set_metric(button, R_METRIC_PADDING_X, 6.0f);
            Rwidget_set_opacity(button, 0.72f);
            Rwidget_set_action(button, name);
            Rwidget_set_tooltip(button, tooltip);
            Rwidget_set_accessible_name(button, text);
            Rslot_set_valign(button, R_VALIGN_CENTER);
            Rslot_set_padding(button, 8, 0, 0, 0);
            const auto content = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(content, 8);
            Rwidget_set_hit_testable(content, R_FALSE);
            Rslot_set_valign(content, R_VALIGN_CENTER);
            const auto glyph = Rwidget_add_child(content, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(glyph, 13.0f, 13.0f);
            Rimage_set_tint_text(glyph, R_TRUE);
            Rwidget_set_hit_testable(glyph, R_FALSE);
            Rwidget_set_accessible_hidden(glyph, R_TRUE);
            Rslot_set_valign(glyph, R_VALIGN_CENTER);
            if (const auto texture = icon_texture(icon); Rtexture_is_valid(texture)) Rimage_set_texture(glyph, texture);
            const auto label = Rwidget_add_child(content, Rlabel_create(text));
            Rlabel_set_text_size(label, 12);
            Rwidget_set_hit_testable(label, R_FALSE);
            Rslot_set_valign(label, R_VALIGN_CENTER);
            return button;
        };
        run_close_changes_ = close.files.empty() && close.commits.empty()
            ? (active_mission_id_.empty()
                ? action("Review changes", "checkpoint.review", "Open this run's checkpoint in Review", "nav-review")
                : action("Review changes", "mission.review.active", "Open this worktree's diff, to land or drop it", "nav-worktrees"))
            : R_INVALID_ID;
        run_close_knowledge_ = action("Review knowledge", "proposal.open", "Open the knowledge proposal in Review", "nav-knowledge");
    }
    if (stored_turn && (inert || !turn_answer(index).empty())) {
        const auto first_icon = Rwidget_get_child_count(row);
        // Its word beside each sign: four signs alone have to be learned. Returns the word.
        const auto word = [&](Rid button, const char* text) {
            Rwidget_set_size(button, -1.0f, 28.0f);
            Rwidget_set_min_size(button, 28.0f, 28.0f);
            Rwidget_set_metric(button, R_METRIC_PADDING_X, 6.5f);
            // (one content for the button: the sign moves into it, first)
            const auto content = Rwidget_create(R_WIDGET_HBOX);
            Rpanel_set_spacing(content, 6);
            Rwidget_set_hit_testable(content, R_FALSE);
            Rslot_set_valign(content, R_VALIGN_CENTER);
            Rwidget_insert_child(content, Rwidget_get_child(button, 0), 0);
            Rwidget_add_child(button, content);
            const auto label = Rwidget_add_child(content, Rlabel_create(text));
            Rlabel_set_text_size(label, 12);
            Rwidget_set_class(label, "muted");
            Rwidget_set_hit_testable(label, R_FALSE);
            Rslot_set_valign(label, R_VALIGN_CENTER);
            return label;
        };
        const auto copy_word = word(add_turn_icon_button(row, "copy", "Copy this answer", index, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto text = app.turn_answer(static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
            if (text.empty()) return;
            Rclipboard_set_text(text.c_str());
            app.set_status("Answer copied to the clipboard");
            if (Rwidget_is_valid(app.copied_image_) && Rtexture_is_valid(app.copy_icon_)) Rimage_set_texture(app.copied_image_, app.copy_icon_);
            app.copied_image_ = Rwidget_get_child(Rwidget_get_child(button, 0), 0);
            if (Rtexture_is_valid(app.copied_icon_)) Rimage_set_texture(app.copied_image_, app.copied_icon_);
            app.copied_until_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
        }), "Copy");
        const auto fork_word = word(add_turn_icon_button(row, "fork", "Fork a new chat from here", index, [](Rid button, void* user) {
            static_cast<App*>(user)->fork_thread_at(static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
        }), "Fork");
        const auto quote_word = word(add_turn_icon_button(row, "quote", "Quote in the composer", index, [](Rid button, void* user) {
            static_cast<App*>(user)->quote_turn(static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
        }), "Quote");
        const auto note_word = word(add_turn_icon_button(row, "note-add", "Save as a wiki note", index, [](Rid button, void* user) {
            static_cast<App*>(user)->save_turn_as_note(static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
        }), "Save note");
        // Short of room (an Endurance pane) the words go first, then the four signs, and one More
        // stands in for them; the figures and the thumbs stay.
        std::vector<Rid> signs;
        for (const auto label : {copy_word, fork_word, quote_word, note_word})
            signs.push_back(Rwidget_get_parent(Rwidget_get_parent(label)));
        const auto more = add_turn_icon_button(row, "more", "More: Copy, Fork, Quote, Save note", index, [](Rid button, void* user) {
            static_cast<App*>(user)->open_answer_menu(button, static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
        });
        Rwidget_set_accessible_name(more, "More for this answer");
        Rwidget_set_visibility(more, R_COLLAPSED);
        // (on one slim line the figures share the row: its levels go on as the figures' own row does,
        // with the token counts, then the cost, then the time and steps)
        if (row == head) fit_row(row, {{copy_word, fork_word, quote_word, note_word}, signs, {widgets.input, widgets.output, widgets.cache}, {widgets.cost}, {widgets.figures}},
                                 R_INVALID_ID, more, 2);
        else fit_row(row, {{copy_word, fork_word, quote_word, note_word}, signs}, R_INVALID_ID, more);
        // The answer's actions show while the pointer is over the answer or its footer (or a key reaches them).
        if (!inert) {
            HoverActions group;
            const auto transcript = id("transcript");
            for (int i = Rwidget_get_child_count(transcript) - 1; i >= 0; --i) {
                const auto child = Rwidget_get_child(transcript, i);
                if (child == turn) continue;
                if (Rwidget_get_type(child) == R_WIDGET_BORDER) { group.area = child; break; }
            }
            group.footer = turn;
            for (int i = first_icon; i < Rwidget_get_child_count(row); ++i) group.buttons.push_back(Rwidget_get_child(row, i));
            // The token counts are detail too: an older turn keeps its time, steps and cost, and shows
            // its tokens with its actions.
            for (const auto chip : {widgets.input, widgets.output, widgets.cache})
                if (Rwidget_is_valid(chip)) group.buttons.push_back(chip);
            hover_actions_.push_back(std::move(group));
        }
    }
    // Rating closes the line on every answer, the latest and the old ones alike: the thumbs move to
    // its right end, after what can be done with the answer (those fade in on hover; these stay).
    if (Rwidget_is_valid(widgets.up) && Rwidget_is_valid(widgets.down)) {
        Rwidget_insert_child(row, widgets.up, Rwidget_get_child_count(row));
        Rwidget_insert_child(row, widgets.down, Rwidget_get_child_count(row));
        Rslot_set_padding(widgets.up, 8, 0, 0, 0);
        Rslot_set_padding(widgets.down, 0, 0, 0, 0);
    }

    // Not helpful asks why, in a line under the footer; the reason goes to the knowledge proposal.
    if (stored_turn) {
        widgets.feedback = Rwidget_add_child(deck, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(widgets.feedback, 8);
        Rslot_set_padding(widgets.feedback, 16, 0, 12, 12);
        Rwidget_set_visibility(widgets.feedback, R_COLLAPSED);
        widgets.reason = Rwidget_add_child(widgets.feedback, Rwidget_create(R_WIDGET_TEXT_INPUT));
        Rtext_input_set_placeholder(widgets.reason, "What was missing or wrong? The agent will remember it");
        Rslot_set_fill(widgets.reason, 1);
        Rwidget_set_user_handle(widgets.reason, reinterpret_cast<void*>(static_cast<std::uintptr_t>(index)));
        Rtext_input_set_committed_callback(widgets.reason, [](Rid input, const char*, void* user) {
            static_cast<App*>(user)->send_turn_feedback(static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(input))));
        }, this);
        const auto send = Rwidget_add_child(widgets.feedback, controls::button("Remember", controls::Button::Secondary));
        Rwidget_set_tooltip(send, "Add this to the knowledge proposal, to review and keep");
        Rwidget_set_user_handle(send, reinterpret_cast<void*>(static_cast<std::uintptr_t>(index)));
        Rbutton_set_clicked_callback(send, [](Rid button, void* user) {
            static_cast<App*>(user)->send_turn_feedback(static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
        }, this);
    }
    (void)content;

    if (latest) {
        run_close_figures_ = widgets.figures;
        run_close_failed_ = widgets.failed;
        run_close_usage_ = widgets.cost;
        latest_turn_ = widgets;
    }
    apply_turn_figures(widgets, close);
    if (inert) {
        // Nothing in it takes a click: the place under it does (it becomes the live chat).
        std::vector<Rid> stack{turn};
        while (!stack.empty()) {
            const auto widget = stack.back();
            stack.pop_back();
            if (Rwidget_get_type(widget) == R_WIDGET_BUTTON || Rwidget_get_type(widget) == R_WIDGET_EXPANDER) Rwidget_set_hit_testable(widget, R_FALSE);
            for (int i = 0; i < Rwidget_get_child_count(widget); ++i) stack.push_back(Rwidget_get_child(widget, i));
        }
        return;
    }
    if (stored_turn) {
        turn_widgets_[index] = widgets;
        refresh_turn_rating(index);
    }
}

// Writes a turn's figures: time, steps, failures and cost, then its token counts.
void App::apply_turn_figures(const TurnWidgets& widgets, const ThreadRunClose& close) {
    if (!Rwidget_is_valid(widgets.figures)) return;
    const bool asks = !question_.text.empty() && widgets.figures == latest_turn_.figures;
    auto figures = (close.stopped ? "Stopped after " : asks ? "Needs your answer · " : "Finished in ") + run_duration_text(close.elapsed_seconds);
    if (close.steps > 0) figures += " · " + counted(static_cast<size_t>(close.steps), "step");
    // A step that got an error is not a run that failed: the run went on and finished (a failed run
    // closes with its error instead). So the count is muted, in words that do not say the run failed,
    // and Work activity names the steps.
    if (close.failed_steps > 0) figures += " ·";
    Rlabel_set_text(widgets.figures, figures.c_str());
    Rlabel_set_text(widgets.failed, (std::to_string(close.failed_steps) + (close.failed_steps == 1 ? " error" : " errors") + " on the way").c_str());
    set_label_danger(widgets.failed, false);
    Rwidget_set_class(widgets.failed, "muted");
    Rwidget_set_tooltip(widgets.failed, (counted(static_cast<size_t>(close.failed_steps), "step") + " got an error and the agent went on: the run itself finished. Activity shows which.").c_str());
    Rwidget_set_visibility(widgets.failed, close.failed_steps > 0 ? R_VISIBLE : R_COLLAPSED);
    // Cost and tokens only as the harness reported them; nothing is estimated (see PRODUCT.md).
    // Cents are enough at a glance; the exact cost is in the tooltip.
    std::string cost;
    if (close.usage_reported && close.cost_usd >= 0.0) {
        std::ostringstream text, exact;
        if (close.cost_usd > 0.0 && close.cost_usd < 0.005) text << "<$0.01";
        else text << "$" << std::fixed << std::setprecision(2) << close.cost_usd;
        exact << "Reported cost $" << std::fixed << std::setprecision(4) << close.cost_usd;
        cost = text.str();
        Rwidget_set_tooltip(widgets.cost, exact.str().c_str());
    }
    if (cost.empty() && close.estimated_cost_usd >= 0.0) {
        std::ostringstream text, exact;
        if (close.estimated_cost_usd > 0.0 && close.estimated_cost_usd < 0.005) text << "≈ <$0.01 est.";
        else text << "≈ $" << std::fixed << std::setprecision(2) << close.estimated_cost_usd << " est.";
        exact << "Estimated $" << std::fixed << std::setprecision(4) << close.estimated_cost_usd
              << " · the harness did not report a cost\nAt " << close.estimate_basis
              << "\nPrices can be changed in " << PriceTable::default_path().string();
        cost = text.str();
        Rwidget_set_tooltip(widgets.cost, exact.str().c_str());
    }
    Rlabel_set_text(widgets.cost, ("· " + cost).c_str());
    // (what the line set aside for lack of room stays aside: App::fit_row)
    Rwidget_set_visibility(widgets.cost, cost.empty() || set_aside(widgets.cost) ? R_COLLAPSED : R_VISIBLE);
    // In a narrow Encore place the token counts move into the figures' tooltip.
    if (turn_compact_ && close.usage_reported && (close.input_tokens > 0 || close.output_tokens > 0)) {
        std::string tokens = std::to_string(close.input_tokens) + " input tokens · " + std::to_string(close.output_tokens) + " output tokens";
        if (close.cache_tokens > 0) tokens += " · " + std::to_string(close.cache_tokens) + " cached";
        Rwidget_set_tooltip(widgets.figures, tokens.c_str());
    } else {
        Rwidget_set_tooltip(widgets.figures, "");
    }
    const auto chip = [&](Rid box, int value, const std::string& suffix, const std::string& tooltip) {
        if (!Rwidget_is_valid(box)) return;
        const bool shown = close.usage_reported && value > 0 && !turn_compact_;
        Rwidget_set_visibility(box, shown && !set_aside(box) ? R_VISIBLE : R_COLLAPSED);
        if (!shown) return;
        Rlabel_set_text(Rwidget_get_child(box, 1), (compact_count(static_cast<std::uint64_t>(value)) + suffix).c_str());
        Rwidget_set_tooltip(box, (std::to_string(value) + " " + tooltip).c_str());
    };
    chip(widgets.input, close.input_tokens, " in", "input tokens, cached ones included");
    chip(widgets.output, close.output_tokens, " out", "output tokens");
    chip(widgets.cache, close.cache_tokens, " cached", "input tokens read from the prompt cache");
}

void App::update_run_close_figures() {
    if (!Rwidget_is_valid(run_close_figures_)) return;
    const auto close = run_close_from_storage_ && stored_run_close_ ? *stored_run_close_ : live_run_close();
    apply_turn_figures(latest_turn_, close);
}

void App::update_run_close_actions() {
    bool show_changes = false;
    if (run_close_from_storage_ && stored_run_close_) {
        if (const auto* checkpoint = checkpoint_store_.find(stored_run_close_->checkpoint_id)) {
            show_changes = !checkpoint->changes.empty();
        }
    } else {
        show_changes = run_changed_files_ > 0;
    }
    if (Rwidget_is_valid(run_close_changes_)) {
        Rwidget_set_visibility(run_close_changes_, show_changes ? R_VISIBLE : R_COLLAPSED);
    }
    if (Rwidget_is_valid(run_close_knowledge_)) {
        // Under the chat whose run proposed it, not under whichever chat is on screen.
        Rwidget_set_visibility(run_close_knowledge_, proposal_ && proposal_thread_ == current_thread_id_ ? R_VISIBLE : R_COLLAPSED);
    }
}

void App::capture_thread_run_close() {
    if (!Rwidget_is_valid(run_close_figures_)) return;
    run_close_from_storage_ = false;
    auto close = live_run_close();
    const auto index = upsert_run_close_message(close);
    stored_run_close_ = thread_messages_[index].close;
    thread_run_error_.clear();
}

void App::restore_thread_run_close(const ThreadRunClose& close, size_t index) {
    stored_run_close_ = close;
    run_close_from_storage_ = true;
    run_close_stopped_ = close.stopped;
    latest_close_index_ = index;
    run_close_checkpoint_id_.clear();
    if (!close.checkpoint_id.empty()) {
        if (const auto* checkpoint = checkpoint_store_.find(close.checkpoint_id)) {
            if (!checkpoint->changes.empty()) {
                run_close_checkpoint_id_ = close.checkpoint_id;
                // (already the one open in Review, as it is right after its workspace opens: opening it
                // again read and compared every changed file a second time)
                if (selected_checkpoint_id_ != close.checkpoint_id || review_checkpoint_ != close.checkpoint_id) open_checkpoint(close.checkpoint_id);
            }
        }
    }
    add_run_close(close.stopped);
}

// Draws a chat's saved messages; each run's close entry becomes its turn, the last one live.
void App::render_thread_messages(const ConversationThread* thread) {
    rendering_thread_ = true;
    struct Done { bool& flag; ~Done() { flag = false; } } done{rendering_thread_};
    size_t last_close = static_cast<size_t>(-1);
    for (size_t i = 0; i < thread_messages_.size(); ++i) if (thread_messages_[i].has_close) last_close = i;
    for (size_t i = 0; i < thread_messages_.size(); ++i) {
        const auto& message = thread_messages_[i];
        if (!message.has_close) {
            // (an answer saved as only its reaction line, before that was left out, shows nothing)
            auto shown = message.text;
            if (!message.user && message.role == "ORCHESTRATOR") {
                split_reaction(shown);
                if (trimmed(shown).empty()) continue;
            }
            const auto body = add_message(message.role, shown, message.user, message.images, message.image_numbers, i);
            if (!message.insignia.empty()) mark_answer_insignia(body, message.insignia);
        } else if (i == last_close) {
            // A later failed run has no close: its error closes the chat instead.
            const bool closes_chat = thread && thread->has_last_run_close &&
                thread->last_run_close.checkpoint_id == message.close.checkpoint_id;
            if (closes_chat) restore_thread_run_close(message.close, i);
            else render_run_close(message.close, i, false);
        } else {
            render_run_close(message.close, i, false);
        }
    }
    // Chats saved before turns were kept show only their last run's close, as before.
    if (last_close == static_cast<size_t>(-1) && thread && thread->has_last_run_close) {
        restore_thread_run_close(thread->last_run_close, static_cast<size_t>(-1));
    }
}

// The figures of an earlier run stay true and stay in the transcript. Its buttons would open the
// newest checkpoint and proposal, not that run's, so they go when the next run starts.
// Keeps the newest entry in view while the reader is at the end of the chat (or always, for what
// they send). A reader who scrolled up to read stays where they are while the agent writes.
// The end is reached in update_reading_column, once the new content is measured.
void App::follow_transcript(bool always) {
    if (always) transcript_following_ = true;
    if (transcript_following_) transcript_follow_frames_ = std::max(transcript_follow_frames_, 2);
}

void App::retire_run_close() {
    for (const auto button : {run_close_changes_, run_close_knowledge_}) {
        if (Rwidget_is_valid(button)) Rwidget_set_visibility(button, R_COLLAPSED);
    }
    run_close_figures_ = run_close_failed_ = run_close_usage_ = R_INVALID_ID;
    run_close_changes_ = run_close_knowledge_ = R_INVALID_ID;
    latest_turn_ = {};
}

// The last answer of the turn that ends at `index`: what Copy, Quote and Save as note use.
std::string App::turn_answer(size_t index) const {
    if (index > thread_messages_.size()) return {};
    for (size_t i = index; i-- > 0;) {
        const auto& message = thread_messages_[i];
        if (message.user) break;
        if (message.has_close || error_role(message.role.c_str())) continue;
        return message.text;
    }
    return {};
}

std::string App::turn_prompt(size_t index) const {
    for (size_t i = std::min(index, thread_messages_.size()); i-- > 0;) {
        if (thread_messages_[i].user) return thread_messages_[i].text;
    }
    return {};
}

void App::refresh_turn_rating(size_t index) {
    const auto found = turn_widgets_.find(index);
    if (found == turn_widgets_.end() || index >= thread_messages_.size()) return;
    const auto rating = thread_messages_[index].close.rating;
    const auto mark = [](Rid button, bool on) {
        if (!Rwidget_is_valid(button)) return;
        Rwidget_set_opacity(Rwidget_get_child(button, 0), on ? 1.0f : 0.62f);
    };
    mark(found->second.up, rating > 0);
    mark(found->second.down, rating < 0);
    if (Rwidget_is_valid(found->second.up)) Rwidget_set_tooltip(found->second.up, rating > 0 ? "Marked helpful · click to clear" : "Helpful");
    if (Rwidget_is_valid(found->second.down)) {
        Rwidget_set_tooltip(found->second.down, rating < 0
            ? (thread_messages_[index].close.feedback.empty() ? "Marked not helpful · click to clear"
                : ("Not helpful · " + thread_messages_[index].close.feedback).c_str())
            : "Not helpful · tell the agent why");
    }
}

void App::rate_turn(size_t index, int rating) {
    if (index >= thread_messages_.size() || !thread_messages_[index].has_close) return;
    auto& close = thread_messages_[index].close;
    close.rating = close.rating == rating ? 0 : rating;
    if (index == latest_close_index_ && stored_run_close_) stored_run_close_->rating = close.rating;
    save_thread();
    refresh_turn_rating(index);
    const auto found = turn_widgets_.find(index);
    const bool ask = close.rating < 0 && close.feedback.empty();
    if (found != turn_widgets_.end() && Rwidget_is_valid(found->second.feedback)) {
        Rwidget_set_visibility(found->second.feedback, ask ? R_VISIBLE : R_COLLAPSED);
        if (ask) Rwidget_focus(found->second.reason);
    }
    set_status(close.rating > 0 ? "Marked helpful"
        : close.rating < 0 ? (ask ? "Say what was missing, and the agent will remember it" : "Marked not helpful")
        : "Rating cleared");
}

void App::send_turn_feedback(size_t index) {
    const auto found = turn_widgets_.find(index);
    if (found == turn_widgets_.end() || index >= thread_messages_.size()) return;
    const auto reason = trimmed(Rtext_input_get_text(found->second.reason));
    if (reason.empty()) {
        Rwidget_focus(found->second.reason);
        return;
    }
    auto& close = thread_messages_[index].close;
    close.feedback = reason;
    if (index == latest_close_index_ && stored_run_close_) stored_run_close_->feedback = reason;
    GraphOperation operation;
    operation.kind = GraphOpKind::UpsertEntity;
    operation.id = "feedback:" + (current_thread_id_.empty() ? std::string("chat") : current_thread_id_) + "-" + std::to_string(index);
    operation.entity_type = "feedback";
    operation.name = shortened(reason, 80);
    operation.source = "run:" + (session_id_.empty() ? current_thread_id_ : session_id_);
    operation.confidence = 1.0;
    operation.properties = {{"rating", "not helpful"}, {"reason", reason},
                            {"task", shortened(turn_prompt(index), 400)}, {"answer", shortened(turn_answer(index), 600)}};
    try {
        KnowledgeGraph::validate(operation);
        workspace_.knowledge().stage(operation);
        if (proposal_) {
            auto& graph = proposal_->graph;
            graph.erase(std::remove_if(graph.begin(), graph.end(), [&](const auto& item) { return item.id == operation.id; }), graph.end());
            graph.push_back(operation);
        } else {
            proposal_ = workspace_.validate_proposal("Feedback on an answer", {}, {operation});
        }
        refresh_proposal_bar();
        update_run_close_actions();
        refresh_knowledge_empty();
        set_status("Feedback added to the knowledge proposal · accept it in Review to keep it");
    } catch (const std::exception& error) {
        set_status(std::string("Feedback could not be staged · ") + error.what());
    }
    save_thread();
    Rtext_input_set_text(found->second.reason, "");
    Rwidget_set_visibility(found->second.feedback, R_COLLAPSED);
    refresh_turn_rating(index);
}

// A fork is a new chat holding the conversation up to this turn. It starts a fresh agent session,
// and its first run is given that conversation as context (see start_run).
void App::fork_thread_at(size_t index) {
    if (index >= thread_messages_.size() || !thread_messages_[index].has_close) return;
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish the current run before forking this chat");
        return;
    }
    std::vector<ThreadMessage> messages(thread_messages_.begin(), thread_messages_.begin() + static_cast<long>(index) + 1);
    const auto end = thread_messages_[index].close.transcript_end;
    auto transcript = end > 0 && end <= transcript_text_.size() ? transcript_text_.substr(0, end) : transcript_text_;
    const auto title = shortened((run_title_.empty() ? std::string("Conversation") : run_title_) + " · fork", 48);
    save_thread();
    ConversationThread fork;
    static int sequence = 0;
    fork.id = "thread-" + std::to_string(std::time(nullptr)) + "-fork" + std::to_string(++sequence);
    fork.title = title;
    fork.transcript = std::move(transcript);
    fork.harness = harness_;
    fork.agent = lead_agent_;
    fork.updated_at = std::time(nullptr);
    fork.messages = std::move(messages);
    fork.last_run_close = fork.messages.back().close;
    fork.has_last_run_close = true;
    thread_store_.upsert(std::move(fork));
    thread_store_.save();
    const auto id_copy = thread_store_.threads().front().id;
    open_thread(id_copy);
    set_status("Forked into a new chat · the next prompt starts a fresh session with this conversation as context");
}

void App::quote_turn(size_t index) {
    if (quote_selection()) return;
    quote_text(turn_answer(index), lead_agent_.empty() ? std::string("Lead") : lead_agent_, "Quoted in the composer");
}

// The floating bar over words selected in a message: Copy, Quote, New chat from here. It appears
// where the pointer let go of the selection, above it, and goes when the selection does (unless
// the pointer is on the bar: a click there clears the selection before the button is pressed).
void App::refresh_selection_bar() {
    const auto bar = id("selection.bar");
    const bool shown = Rwidget_get_visibility(bar) == R_VISIBLE;
    const char* selected = nullptr;
    bool user = false;
    if (active_view(id("center.tabs")) == 0) {
        for (const auto& entry : rail_entries_) {
            if (!Rwidget_is_valid(entry.body)) continue;
            const char* text = Rlabel_get_selected_text(entry.body);
            if (text && *text) { selected = text; user = entry.user; break; }
        }
    }
    float mx = 0.0f, my = 0.0f, bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f;
    Rwindow_get_mouse_position(window_, &mx, &my);
    Rwidget_get_rect(bar, &bx, &by, &bw, &bh);
    const bool on_bar = shown && mx >= bx && my >= by && mx < bx + bw && my < by + bh;
    const bool pressed = Rwindow_is_mouse_button_down(window_, R_MOUSE_LEFT);
    if (!selected) {
        if (shown && !on_bar && !pressed) Rwidget_set_visibility(bar, R_COLLAPSED);
        return;
    }
    if (pressed) return;   // still selecting
    if (shown && selection_bar_text_ == selected) return;
    selection_bar_text_ = selected;
    selection_bar_user_ = user;
    float ox = 0.0f, oy = 0.0f, ow = 0.0f, oh = 0.0f;
    Rwidget_get_rect(id("transcript.overlay"), &ox, &oy, &ow, &oh);
    const float width = bw > 0.0f ? bw : 330.0f;
    const float left = std::clamp(mx - ox - width / 2.0f, 8.0f, std::max(8.0f, ow - width - 8.0f));
    const float top = my - oy - 52.0f >= 4.0f ? my - oy - 52.0f : my - oy + 18.0f;
    Rslot_set_padding(bar, left, top, 0.0f, 0.0f);
    Rwidget_set_visibility(bar, R_VISIBLE);
}

void App::selection_action(int action) {
    Rwidget_set_visibility(id("selection.bar"), R_COLLAPSED);
    const auto text = selection_bar_text_;
    if (text.empty()) return;
    const auto who = selection_bar_user_ ? std::string("You") : lead_agent_.empty() ? std::string("Lead") : lead_agent_;
    if (action == 0) {
        Rclipboard_set_text(text.c_str());
        set_status("The selected words are copied");
    } else if (action == 1) {
        quote_text(text, who, "The selected words are quoted in the composer");
    } else {
        // A new chat beside this one (a new place in Endurance), its composer quoting the words.
        // (In Endurance the new place opens over a few frames: the quote waits for it.)
        if (encore_.on) encore_new_chat();
        else new_thread();
        pending_quote_ = {text, who};
    }
    selection_bar_text_.clear();
}

// Text selected in a message a moment ago: Quote takes just that part. The click on Quote clears
// the selection before Quote runs, so the last selection seen is kept for a second and a half.
void App::note_quote_selection() {
    for (const auto& entry : rail_entries_) {
        if (!Rwidget_is_valid(entry.body)) continue;
        const char* selected = Rlabel_get_selected_text(entry.body);
        if (!selected || !*selected) continue;
        quote_selection_ = selected;
        quote_selection_user_ = entry.user;
        quote_selection_at_ = std::chrono::steady_clock::now();
        return;
    }
}

bool App::quote_selection() {
    if (quote_selection_.empty() || std::chrono::steady_clock::now() - quote_selection_at_ > std::chrono::milliseconds(1500)) return false;
    const auto text = std::move(quote_selection_);
    quote_selection_.clear();
    quote_text(text, quote_selection_user_ ? std::string("You") : lead_agent_.empty() ? std::string("Lead") : lead_agent_,
               "The selected words are quoted in the composer");
    return true;
}

// Quote puts the message on the composer as a cargo chip (who, then its first words) instead of
// pasting it into the editor: the words stay yours, and the quote is set before them as a Markdown
// quote only when the prompt is sent. One quote at a time; a new one replaces it.
void App::quote_text(std::string text, const std::string& who, const char* what) {
    if (trimmed(text).empty()) return;
    quoted_text_ = std::move(text);
    quoted_who_ = who;
    std::string first = trimmed(quoted_text_);
    for (auto& c : first) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    first.erase(std::remove_if(first.begin(), first.end(), [](char c) { return c == '*' || c == '`' || c == '#'; }), first.end());
    if (first.size() > 120) first = first.substr(0, 120) + "…";
    Rlabel_set_text(id("composer.quote.who"), who.c_str());
    Rlabel_set_text(id("composer.quote.text"), first.c_str());
    quote_text_width_ = -1.0f;   // refresh_composers fits it to the room
    Rwidget_set_tooltip(id("composer.quote.chip"), shortened(quoted_text_, 600).c_str());
    Rwidget_set_visibility(id("composer.quote"), R_VISIBLE);
    set_active_view(id("center.tabs"), 0);
    Rwidget_focus(id("composer"));
    set_status(what);
}

void App::clear_quote() {
    quoted_text_.clear();
    quoted_who_.clear();
    Rwidget_set_visibility(id("composer.quote"), R_COLLAPSED);
}

// Under one of your messages, at its right edge like the bubble: Copy, Fork a new chat from the end
// of this turn, Quote, Use again (put the prompt back in the composer), then when it was sent.
void App::add_user_message_footer(size_t index) {
    const auto transcript = id("transcript");
    const auto bubble = Rwidget_get_child(transcript, Rwidget_get_child_count(transcript) - 1);
    const auto row = Rwidget_add_child(transcript, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(row, 0);
    Rslot_set_halign(row, R_HALIGN_RIGHT);
    Rslot_set_padding(row, 0, -12, 0, 0);
    add_turn_icon_button(row, "copy", "Copy this message", index, [](Rid button, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
        if (at >= app.thread_messages_.size()) return;
        Rclipboard_set_text(app.thread_messages_[at].text.c_str());
        app.set_status("Message copied to the clipboard");
        if (Rwidget_is_valid(app.copied_image_) && Rtexture_is_valid(app.copy_icon_)) Rimage_set_texture(app.copied_image_, app.copy_icon_);
        app.copied_image_ = Rwidget_get_child(button, 0);
        if (Rtexture_is_valid(app.copied_icon_)) Rimage_set_texture(app.copied_image_, app.copied_icon_);
        app.copied_until_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
    });
    add_turn_icon_button(row, "fork", "Fork a new chat from this turn", index, [](Rid button, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
        for (size_t i = at + 1; i < app.thread_messages_.size(); ++i) {
            if (app.thread_messages_[i].user) break;
            if (app.thread_messages_[i].has_close) {
                app.fork_thread_at(i);
                return;
            }
        }
        app.set_status("This turn can be forked once its run finishes");
    });
    add_turn_icon_button(row, "quote", "Quote in the composer", index, [](Rid button, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
        if (app.quote_selection()) return;
        if (at < app.thread_messages_.size()) app.quote_text(app.thread_messages_[at].text, "You", "Your message is quoted in the composer");
    });
    add_turn_icon_button(row, "recall", "Use this prompt again", index, [](Rid button, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
        if (at >= app.thread_messages_.size()) return;
        Rtext_editor_set_text(app.id("composer"), app.thread_messages_[at].text.c_str());
        app.composer_changed();
        app.set_active_view(app.id("center.tabs"), 0);
        Rwidget_focus(app.id("composer"));
        app.set_status("Prompt back in the composer · edit it, then send");
    });
    reaction_hosts_[index] = add_receipt(row, index < thread_messages_.size() ? thread_messages_[index].at : 0);
    HoverActions group;
    group.area = bubble;
    group.footer = row;
    for (int i = 0; i < Rwidget_get_child_count(row); ++i) {
        const auto child = Rwidget_get_child(row, i);
        if (Rwidget_get_type(child) == R_WIDGET_BUTTON) group.buttons.push_back(child);
    }
    hover_actions_.push_back(std::move(group));
}

// Message actions stay out of the reading until they are wanted: they show while the pointer is over
// a message or its footer, while the keyboard is on one of them, and always on the latest one.
void App::refresh_hover_actions() {
    float mx = -1.0f, my = -1.0f;
    Rwindow_get_mouse_position(window_, &mx, &my);
    const auto focused = Rwindow_get_focused_widget(window_);
    const auto inside = [&](Rid widget) {
        if (!Rwidget_is_valid(widget)) return false;
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        Rwidget_get_rect(widget, &x, &y, &w, &h);
        return mx >= x - 24.0f && mx < x + w + 24.0f && my >= y - 4.0f && my < y + h + 4.0f;
    };
    // The message rail rests at half strength and comes up while the pointer is on it or a tick has focus.
    if (const auto rail = id("chat.rail"); Rwidget_is_valid(rail) && Rwidget_get_visibility(rail) == R_VISIBLE) {
        bool near = inside(rail) || rail_hovered_ >= 0;
        for (const auto tick : rail_ticks_) near = near || tick == focused;
        const float opacity = near ? 1.0f : 0.5f;
        if (opacity != rail_opacity_) Rwidget_set_opacity(rail, rail_opacity_ = opacity);
    }
    hover_actions_.erase(std::remove_if(hover_actions_.begin(), hover_actions_.end(),
        [](const HoverActions& group) { return !Rwidget_is_valid(group.footer); }), hover_actions_.end());
    const auto count = hover_actions_.size();
    for (size_t i = 0; i < count; ++i) {
        auto& group = hover_actions_[i];
        bool shown = i + 1 >= count || inside(group.area) || inside(group.footer);
        for (const auto button : group.buttons) shown = shown || button == focused;
        if (shown == group.shown) continue;
        group.shown = shown;
        for (const auto button : group.buttons) Rwidget_set_opacity(button, shown ? 1.0f : 0.0f);
    }
}

// An answer's More (an Endurance pane too narrow for its line): the four things its signs do.
void App::open_answer_menu(Rid button, size_t index) {
    if (Rwidget_is_valid(answer_menu_)) Rwidget_destroy(answer_menu_);
    answer_menu_ = Rwidget_create(R_WIDGET_MENU);
    Rwidget_set_metric(answer_menu_, R_METRIC_ROW_HEIGHT, 28.0f);
    static constexpr const char* kItems[][2] = {{"Copy", "copy"}, {"Fork a new chat from here", "fork"}, {"Quote in the composer", "quote"}, {"Save as a wiki note", "note-add"}};
    for (int which = 0; which < 4; ++which) {
        const auto entry = Rmenu_add_item(answer_menu_, kItems[which][0]);
        Rmenu_item_set_icon(entry, icon_texture(kItems[which][1]), 0.0f, 0.0f, 1.0f, 1.0f, R_TRUE);
        Rwidget_set_user_handle(entry, reinterpret_cast<void*>(static_cast<std::uintptr_t>(index * 4 + static_cast<size_t>(which))));
        Rmenu_item_set_clicked_callback(entry, [](Rid chosen, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto packed = reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(chosen));
            const size_t at = packed / 4;
            const int what = static_cast<int>(packed % 4);
            app.encore_pending_.push_back([&app, at, what] {
                if (what == 0) {
                    const auto text = app.turn_answer(at);
                    if (text.empty()) return;
                    Rclipboard_set_text(text.c_str());
                    app.set_status("Answer copied to the clipboard");
                } else if (what == 1) app.fork_thread_at(at);
                else if (what == 2) app.quote_turn(at);
                else app.save_turn_as_note(at);
            });
        }, this);
    }
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    Rwidget_get_rect(button, &x, &y, &w, &h);
    Rmenu_open(answer_menu_, window_, x, y + h + 4.0f);
}

void App::save_turn_as_note(size_t index) {
    const auto answer = turn_answer(index);
    if (answer.empty() || !flush_autosave()) return;
    try {
        auto base = conversation_title(turn_prompt(index));
        for (auto& c : base) if (c == '/' || c == '\\' || c == ':') c = '-';
        base = trimmed(shortened(base, 60));
        if (base.empty()) base = "Answer";
        std::string title = base;
        int suffix = 2;
        while (std::filesystem::exists(workspace_.wiki_root() / (title + ".md"))) title = base + " " + std::to_string(suffix++);
        auto note = workspace_.create_note(title);
        std::string content = "# " + title + "\n\n" + answer + "\n";
        if (index < thread_messages_.size() && !thread_messages_[index].close.team_note.empty()) {
            content += "\n## Crew log\n\n" + thread_messages_[index].close.team_note + "\n";
        }
        workspace_.save_note(note, content);
        notes_ = workspace_.wiki_notes();
        refresh_lists();
        set_status("Saved as " + note.path.filename().string() + " · open it in Knowledge > Wiki");
    } catch (const std::exception& error) {
        set_status(std::string("The note could not be saved · ") + error.what());
    }
}

void App::update_queue() {
    const bool lead_running = lead_process_->running();
    const bool wiki_running = wiki_process_->running();
    const bool busy = lead_running || wiki_running;
    (void)busy;
    // The queued follow-up shows in the composer's flight strip (refresh_composers).
    refresh_composers();
    refresh_send_button(false);
    refresh_send_button(true);
    refresh_tesseract_chrome();
}

// What the round button of a composer does now: nothing while the editor is empty and no run is
// active, Stop while the lead runs and the editor is empty, otherwise Send (or queue a follow-up).
int App::send_button_state(bool tesseract) const {
    const char* text = Rtext_editor_get_text(id(tesseract ? "tesseract.composer" : "composer"));
    const bool written = text && std::string_view(text).find_first_not_of(" \t\r\n") != std::string_view::npos;
    const bool lead_running = lead_process_->running();
    const bool busy = lead_running || wiki_process_->running();
    if (written) return busy ? 2 : 1;
    return lead_running ? 3 : 0;
}

// The one writer of a composer's button, its icon and the editor's placeholder. Called every frame
// (see pump), because the text also changes from code: drafts, Recall, a queued prompt, a retry.
void App::refresh_send_button(bool tesseract) {
    const bool lead_running = lead_process_->running();
    const bool busy = lead_running || wiki_process_->running();
    const int state = send_button_state(tesseract);
    const int key = state | (lead_running ? 8 : 0) | (busy ? 16 : 0) | (queued_prompt_.empty() ? 0 : 32) |
        (static_cast<int>(harness_) << 6) | (theme_index_ << 8);
    auto& shown = send_button_key_[tesseract ? 1 : 0];
    if (key == shown) return;
    shown = key;
    // The round button is the one every composer has (ui/widgets.xml, SendButton), painted by the one
    // writer they share; Send's action follows it, for its shortcut.
    const char* name = tesseract ? "tesseract.send" : "run.send";
    paint_send(tesseract ? "tesseract" : "run", state,
               tesseract ? (busy ? "Queue a UI refinement (Enter)" : "Create with agent (Enter)") : (busy ? "Queue a follow-up (Enter)" : "Send to lead (Enter)"),
               "Stop the run");
    if (state != 3) set_action_enabled(name, state != 0);
    // One follow-up waits at a time; it starts after the run (and its knowledge review) succeeds.
    // The Tesseract composer is 380 px wide, so its sentences are shorter.
    const char* placeholder = nullptr;
    if (busy && !queued_prompt_.empty()) {
        placeholder = tesseract ? "Refinement queued · cancel it to queue another" : "A follow-up is queued · cancel it to queue another";
    } else if (lead_running) {
        placeholder = tesseract ? "Enter queues a refinement for after this run" : "Steer the run · Enter sends it now · Alt+Enter queues it";
    } else if (busy) {
        placeholder = tesseract ? "Enter queues a refinement after knowledge review" : "Write a task · Enter sends it now, the knowledge review steps aside";
    } else if (!tesseract) {
        placeholder = !harness_plain(harness_) ? "Describe a task · @ files · / skills · paste an image" : "Describe a task · @ files · paste an image";
    }
    if (!tesseract && live_on_ && live_connected_ && !live_line_.empty()) placeholder = live_line_.c_str();   // a talk: the line is the conversation
    // Idle, the Tesseract placeholder follows the selection: refresh_tesseract_chrome writes it.
    if (placeholder) Rtext_editor_set_placeholder(id(tesseract ? "tesseract.composer" : "composer"), placeholder);
    else refresh_tesseract_chrome();
}

// A click on a composer's button. Enter never stops a run; only the button showing Stop does.
void App::submit_composer() {
    const bool tesseract = active_view(id("center.tabs")) == 5;
    // A Stellar command is done here, even while a run works: it never reaches the agent.
    if (!tesseract) {
        const char* typed = Rtext_editor_get_text(id("composer"));
        const std::string message = typed ? typed : "";
        if (parse_command(message)) {
            Rtext_editor_set_text(id("composer"), "");
            composer_changed();
            run_stellar_command(message);
            Rwidget_focus(id("composer"));
            return;
        }
    }
    if (send_button_state(tesseract) != 3) {
        start_run();
        return;
    }
    // Send turns into Stop under the pointer as soon as the run starts; a double click on Send
    // must not cancel the run it has just started.
    if (std::chrono::steady_clock::now() - run_started_ < std::chrono::milliseconds(600)) return;
    stop_run();
    Rwidget_focus(id(tesseract ? "tesseract.composer" : "composer"));
}

void App::cancel_queued() {
    // The studio's line of jobs is cancelled from the same button, on the strip that shows it.
    if (queued_prompt_.empty() && studio_jobs_here() > 0) {
        const auto root = workspace_.root().string();
        std::erase_if(studio_jobs_, [&](const StudioJob& job) { return job.root == root; });
        set_status("The waiting work was cancelled · the work in hand goes on");
        return studio_jobs_changed();
    }
    if (queued_prompt_.empty()) return;
    queued_prompt_.clear();
    queued_images_.clear();
    queued_tesseract_context_.clear();
    update_queue();
    set_active_view(id("center.tabs"), queued_tesseract_ ? 5 : 0);
    Rwidget_focus(id(queued_tesseract_ ? "tesseract.composer" : "composer"));
    set_status("Queued follow-up cancelled");
}

void App::maybe_start_queued() {
    if (queued_prompt_.empty() || lead_process_->running() || wiki_process_->running() || last_run_failed_) return;
    const auto prompt = queued_prompt_;
    tesseract_context_override_ = queued_tesseract_context_;
    queued_prompt_.clear();
    queued_tesseract_context_.clear();
    update_queue();
    set_active_view(id("center.tabs"), queued_tesseract_ ? 5 : 0);
    Rtext_editor_set_text(id(queued_tesseract_ ? "tesseract.composer" : "composer"), prompt.c_str());
    images_for(queued_tesseract_) = queued_images_;
    queued_images_.clear();
    start_run();
}

void App::retry_run() {
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish the active run before retrying");
        return;
    }
    if (last_prompt_.empty()) {
        set_status("There is no previous prompt to retry");
        return;
    }
    tesseract_context_override_ = run_tesseract_context_;
    set_active_view(id("center.tabs"), run_tesseract_ ? 5 : 0);
    Rtext_editor_set_text(id(run_tesseract_ ? "tesseract.composer" : "composer"), last_prompt_.c_str());
    images_for(run_tesseract_) = last_images_;
    start_run();
}

void App::set_current_action(const std::string& action) {
    current_action_ = action;
    // (the studio places show the run's last steps)
    // (and the last file it wrote, for the Done of a studio place)
    for (const char* kind : {".sprite", ".wav", ".ogg", ".mp3", ".png", ".json"}) {
        const auto at = action.find(kind);
        if (at == std::string::npos || action.rfind("Write", 0) != 0 && action.rfind("Edit", 0) != 0) continue;
        auto from = action.find_last_of(" /", at);
        from = from == std::string::npos ? 0 : from + 1;
        place_written_ = action.substr(from, at + std::strlen(kind) - from);
        break;
    }
    // (the agent starting up is not a step of the work)
    const bool setup = action.rfind("Starting", 0) == 0 || action.rfind("Connected", 0) == 0 || action.rfind("Waiting", 0) == 0 ||
                       action.rfind("Writing the response", 0) == 0 || action.rfind("Run complete", 0) == 0 || action.rfind("Reviewing knowledge", 0) == 0;
    if (!action.empty() && !setup && (recent_actions_.empty() || recent_actions_.back() != action)) {
        recent_actions_.push_back(action);
        if (recent_actions_.size() > 6) recent_actions_.erase(recent_actions_.begin());
    }
    displayed_elapsed_seconds_ = -1;
    update_run_timer();
    refresh_activity_panel();
}

namespace {

std::string clock_text(int seconds) {
    const auto two = [](int value) { return (value < 10 ? "0" : "") + std::to_string(value); };
    const auto minutes = seconds / 60;
    return minutes >= 60 ? std::to_string(minutes / 60) + ":" + two((minutes % 60)) + ":" + two(seconds % 60)
                         : two(minutes) + ":" + two(seconds % 60);
}

} // namespace

void App::update_run_timer() {
    const bool running = lead_process_->running() || wiki_process_->running();
    if (running) {
        run_elapsed_seconds_ = std::chrono::duration<double>(std::chrono::steady_clock::now() - run_started_).count();
    }
    update_chatter();
    const auto seconds = static_cast<int>(run_elapsed_seconds_);
    if (seconds == displayed_elapsed_seconds_) return;
    displayed_elapsed_seconds_ = seconds;
    const auto duration = clock_text(seconds);
    Rlabel_set_text(id("run.timing"), duration.c_str());
    // (whether the clock shows is refresh_composers' to say, each frame: showing it here too made it
    // come and go under a run whose composer strip already carries it)
    if (running) {
        Rlabel_set_text(id("activity.action"), (current_action_ + (seconds > 0 ? " · " + duration : "")).c_str());
    }
    refresh_run_receipt();
    refresh_activity_panel();
    refresh_tesseract_chrome();
}

// Mission chatter: the crew's phrase for the run, said in the composer's flight strip (and the
// Activity panel's Now card). The transcript keeps no line of its own: the run is said once.
void App::update_chatter() {
    if (lead_process_->running()) Rwidget_invalidate(id("transcript.caret"));
    if (!lead_process_->running()) {
        remove_chatter();
        return;
    }
    chatter_.advance(run_elapsed_seconds_, chatter_world(theme_index_));
    chatter_phrase_ = (mission_chatter_ && !chatter_.verb().empty() ? chatter_.verb() : std::string("Working")) + "…";
    if (chatter_phrase_ != Rlabel_get_text(id("activity.now.verb"))) Rlabel_set_text(id("activity.now.verb"), chatter_phrase_.c_str());
    // Each kind of work has its own sign and its own rhythm, stepped on the run timer (a quarter
    // second): thinking blinks the pulsar's jets, reading scans slowly, searching sweeps fast, editing
    // taps, a command flutters like a thruster, delegating sends a double signal, writing transmits
    // in a ramp. Reduced motion, or chatter off, holds the sign still.
    struct Rhythm { const char* icon; std::vector<float> steps; };
    static const Rhythm rhythms[] = {
        {"activity", {}},                                   // Think: the pulsar, see below
        {"read", {1.0f, 1.0f, 0.55f, 0.55f}},
        {"search", {1.0f, 0.5f}},
        {"edit", {1.0f, 1.0f, 1.0f, 0.4f}},
        {"run", {1.0f, 0.7f, 0.45f, 0.7f}},
        {"delegate", {1.0f, 0.45f, 1.0f, 0.45f, 1.0f, 1.0f, 1.0f, 1.0f}},
        {"write", {0.5f, 0.75f, 1.0f, 0.75f}},
    };
    const auto kind = static_cast<size_t>(chatter_.kind());
    const auto& rhythm = rhythms[kind < std::size(rhythms) ? kind : 0];
    const bool moving = mission_chatter_ && !Raccessibility_get_reduce_motion();
    const int tick = static_cast<int>(run_elapsed_seconds_ / 0.25);
    std::string icon = rhythm.icon;
    float opacity = 1.0f;
    if (rhythm.steps.empty()) {
        if (moving && (tick / 3) % 2) icon = "activity-dim";
    } else if (moving) {
        opacity = rhythm.steps[static_cast<size_t>(tick) % rhythm.steps.size()];
    }
    const int pulse = static_cast<int>(kind) * 1000 + static_cast<int>(opacity * 100.0f) + (icon == "activity-dim" ? 500 : 0);
    if (pulse != chatter_pulse_) {
        chatter_pulse_ = pulse;
        if (const auto texture = icon_texture(icon); Rtexture_is_valid(texture)) {
            Rimage_set_texture(id("activity.now.glyph"), texture);
            Rimage_set_texture(id("composer.strip.glyph"), texture);
        }
        Rwidget_set_opacity(id("activity.now.glyph"), opacity);
        Rwidget_set_opacity(id("composer.strip.glyph"), opacity);
    }
}

void App::remove_chatter() {
    if (Rwidget_is_valid(chatter_row_)) Rwidget_destroy(chatter_row_);
    chatter_row_ = chatter_glyph_ = chatter_verb_ = chatter_detail_ = R_INVALID_ID;
    chatter_phrase_.clear();
}

App::NavPlace App::nav_place() const {
    NavPlace place;
    place.center = active_view(id("center.tabs"));
    place.more = active_view(id("more.tabs"));
    place.agents = active_view(id("agents.views"));
    place.endurance = active_view(id("endurance.views"));
    place.knowledge = active_view(id("knowledge.tabs"));
    place.review = active_view(id("review.tabs"));
    place.thread = current_thread_id_;
    place.file = current_code_path_.string();
    return place;
}

// A new place, once things have settled on it, becomes a step; steps ahead of the current one go,
// as in a browser. Checked each frame: an action's intermediate states never show up as steps.
void App::track_navigation() {
    if (splash_.active() || !Rwidget_is_valid(id("center.tabs"))) return;
    const auto place = nav_place();
    if (nav_history_.empty()) {
        nav_history_.push_back(place);
        nav_cursor_ = 0;
        return;
    }
    if (place == nav_history_[nav_cursor_]) return;
    nav_history_.resize(nav_cursor_ + 1);
    nav_history_.push_back(place);
    constexpr std::size_t keep = 100;
    if (nav_history_.size() > keep) nav_history_.erase(nav_history_.begin(), nav_history_.end() - keep);
    nav_cursor_ = nav_history_.size() - 1;
}

void App::navigate_history(int direction) {
    track_navigation();
    if (nav_history_.empty()) return;
    const auto target = static_cast<long long>(nav_cursor_) + direction;
    if (target < 0 || target >= static_cast<long long>(nav_history_.size())) return;
    nav_cursor_ = static_cast<std::size_t>(target);
    go_to_place(nav_history_[nav_cursor_]);
    // Where it really landed (a chat cannot change during a run): the step is that, so the next
    // check does not mistake it for a new place and drop the steps ahead.
    nav_history_[nav_cursor_] = nav_place();
}

void App::go_to_place(const NavPlace& place) {
    // The chat: in Endurance, the place that holds it is focused; otherwise the chat opens (not during a run).
    if (place.thread != current_thread_id_ && !place.thread.empty()) {
        auto* group = encore_.on ? encore_.active_group() : nullptr;
        const int slot = group ? encore_slot_of(*group, place.thread) : -1;
        if (slot >= 0) {
            const auto& threads = group->slots[static_cast<std::size_t>(slot)].threads;
            const auto at = std::find(threads.begin(), threads.end(), place.thread);
            encore_focus(slot, static_cast<int>(at - threads.begin()));
        } else if (thread_store_.find(place.thread)) {
            open_thread(place.thread);
        }
    }
    if (!place.file.empty() && place.file != current_code_path_.string() && std::filesystem::exists(place.file)) {
        open_code_file(place.file, 0);
    }
    // The destination opens as its sidebar button opens it (lists refreshed, panels folded), then its tab.
    const char* destination = nullptr;
    switch (place.center) {
    case 0: destination = "nav.chat"; break;
    case 1: destination = "nav.files"; break;
    case 2: destination = "nav.workflows"; break;
    case 4: destination = "nav.review"; break;
    case 5: destination = "nav.canvas"; break;
    case 3:
        destination = place.more == 0 ? "nav.agents" : place.more == 1 ? "nav.settings" : place.more == 3 ? "nav.worktrees" :
                      place.more == 4 ? "nav.knowledge" : place.more == kRemoteView ? "nav.remote" : nullptr;
        break;
    case 6: destination = "nav.compare"; break;  // kCompareView (app_compare.cpp)
    default: break;
    }
    if (destination) {
        action(R_INVALID_ID, destination, this);
    } else {
        if (place.more >= 0) set_active_view(id("more.tabs"), place.more);
        if (place.center >= 0) set_active_view(id("center.tabs"), place.center);
    }
    if (place.agents >= 0) set_active_view(id("agents.views"), place.agents);
    if (place.endurance >= 0) set_active_view(id("endurance.views"), place.endurance);
    if (place.knowledge >= 0) set_active_view(id("knowledge.tabs"), place.knowledge);
    if (place.review >= 0) set_active_view(id("review.tabs"), place.review);
}

bool App::has_run_timers() const {
    const bool background = std::any_of(detached_runs_.begin(), detached_runs_.end(), [](const auto& run) { return !run->finished; });
    return background || (captain_process_ && captain_process_->running()) ||
        std::any_of(captain_seats_.begin(), captain_seats_.end(), [](const auto& seat) { return seat.second.working(); }) || encore_busy() || active_view(id("center.tabs")) == 5 || lead_process_->running() || wiki_process_->running() || endurance_.busy() || compare_.busy() || endurance_yaml_pending_ || endurance_graph_sync_pending_ ||
        code_autosave_pending_ || agent_autosave_pending_ || agent_saved_flash_ || note_autosave_pending_ || palette_search_pending_ ||
        verification_rerun_running_ || watch_due_pending_ || recovery_save_pending_ || mission_refresh_pending_ ||
        composer_index_pending_.valid() ||
        std::any_of(endurance_workflows_.begin(), endurance_workflows_.end(), [](const auto& workflow) { return workflow.recurrence.enabled; });
}

void App::notify_event(const std::string& title, const std::string& body, bool error,
                       const std::string& kind, const std::string& action_name, const std::string& target) {
    try {
        notification_store_.add({"", title, body, kind, action_name, target, 0, error});
        refresh_notifications();
    } catch (const std::exception& exception) {
        set_status(std::string("Notification history could not be saved · ") + exception.what());
    }
}

void App::refresh_notifications() {
    const auto rows = id("alerts.rows");
    Rwidget_clear_children(rows);
    notification_rows_.clear();
    const auto& entries = notification_store_.entries();
    Rwidget_set_visibility(id("alerts.actions"), entries.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("alerts.scroll"), entries.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("alerts.quiet"), entries.empty() ? R_VISIBLE : R_COLLAPSED);
    if (entries.empty()) return;
    const auto failed = static_cast<size_t>(std::count_if(entries.begin(), entries.end(), [](const auto& one) { return one.error; }));
    Rlabel_set_text(id("alerts.count"), (counted(entries.size(), "alert") + (failed ? " · " + std::to_string(failed) + " failed" : "")).c_str());
    // The day an alert came on, counted back from today.
    const auto day_of = [](std::int64_t when) {
        const std::time_t at = static_cast<std::time_t>(when);
        std::tm local{};
        localtime_r(&at, &local);
        return local.tm_year * 366 + local.tm_yday;
    };
    const int today = day_of(std::time(nullptr));
    // Its sign says what kind of thing happened; what failed wears the danger colour.
    const auto sign_of = [](const NotificationEntry& one) -> const char* {
        if (one.kind == "knowledge") return "knowledge";
        if (one.kind == "verification") return "review";
        if (one.kind == "mission") return one.action == "endurance" ? "missions" : "worktrees";
        if (one.kind == "chat") return "chat";
        if (one.kind == "automata") return "automata";
        if (one.kind == "project") return "worlds";
        if (one.kind == "autosave") return "files";
        if (one.kind == "compare" || one.action == "compare") return "compare";
        if (one.title.find("Froze") != std::string::npos || one.title.find("Restarted") != std::string::npos || one.title.find("Memory") != std::string::npos) return "retry";
        return one.error ? "close" : "keep";
    };
    int last_day = -1;
    for (auto entry = entries.rbegin(); entry != entries.rend(); ++entry) {
        const int index = static_cast<int>(notification_rows_.size());
        notification_rows_.push_back(entry->id);
        if (const int back = today - day_of(entry->created_at); back != last_day && (last_day < 2 || back < 2)) {
            const auto heading = Rwidget_add_child(rows, Rlabel_create(back <= 0 ? "Today" : back == 1 ? "Yesterday" : "Earlier"));
            Rwidget_set_class(heading, "section");
            Rlabel_set_text_size(heading, 11);
            Rslot_set_padding(heading, 4, last_day < 0 ? 0 : 12, 0, 4);
            last_day = std::max(back, 0);
        }
        // "Stellar · " repeats on every one of them.
        auto title = entry->title;
        if (title.rfind("Stellar · ", 0) == 0) title.erase(0, std::string("Stellar · ").size());
        const bool chosen = entry->id == notification_pick_;
        // (the open one says its words whole below, so its row keeps to the title)
        const auto first_line = chosen ? std::string() : entry->body.substr(0, entry->body.find('\n'));
        const auto row = Rwidget_add_child(rows, controls::row_button(first_line.empty() ? 44.0f : 52.0f, 8.0f, chosen));
        Rwidget_set_metric(row, R_METRIC_CORNER_RADIUS, 10.0f);
        Rwidget_set_accessible_name(row, (title + (entry->error ? ", failed" : "") + ". " + first_line).c_str());
        const auto face = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(face, 10.0f);
        Rwidget_set_hit_testable(face, R_FALSE);
        Rslot_set_halign(face, R_HALIGN_FILL);
        Rslot_set_valign(face, R_VALIGN_CENTER);
        const auto tile = Rwidget_add_child(face, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_size(tile, 30.0f, 30.0f);
        Rborder_set_corner_radius(tile, 9, 9, 9, 9);
        Rwidget_set_color_role(tile, R_COLOR_PANEL, entry->error ? R_COLOR_DANGER : R_COLOR_TEXT, entry->error ? 0.16f : 0.06f);
        Rslot_set_valign(tile, R_VALIGN_CENTER);
        const auto sign = Rwidget_add_child(tile, Rwidget_create(R_WIDGET_CUSTOM));
        Rwidget_set_size(sign, 17.0f, 17.0f);
        Rslot_set_halign(sign, R_HALIGN_CENTER);
        Rslot_set_valign(sign, R_VALIGN_CENTER);
        bind_moving_icon(sign, row, "alerts.row." + std::to_string(index), sign_of(*entry));
        const auto words = Rwidget_add_child(face, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(words, 1.0f);
        Rslot_set_fill(words, 1);
        Rslot_set_valign(words, R_VALIGN_CENTER);
        const auto name = Rwidget_add_child(words, Rlabel_create(title.c_str()));
        Rlabel_set_text_size(name, 13.5f);
        Rlabel_set_ellipsis(name, R_TRUE);
        if (entry->error) colour_label(name, R_COLOR_DANGER);
        if (!first_line.empty()) {
            const auto said = Rwidget_add_child(words, Rlabel_create(first_line.c_str()));
            Rwidget_set_class(said, "muted");
            Rlabel_set_text_size(said, 12);
            Rlabel_set_ellipsis(said, R_TRUE);
        }
        const auto age = Rwidget_add_child(face, Rlabel_create(relative_age(entry->created_at).c_str()));
        Rwidget_set_class(age, "muted");
        Rlabel_set_text_size(age, 12);
        Rslot_set_valign(age, R_VALIGN_CENTER);
        Rwidget_set_user_handle(row, reinterpret_cast<void*>(static_cast<std::uintptr_t>(index)));
        Rbutton_set_clicked_callback(row, [](Rid sender, void* user) {
            auto& app = *static_cast<App*>(user);
            const int at = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(sender)));
            app.encore_pending_.push_back([&app, at] { app.select_notification(at); });
        }, this);
        if (!chosen) continue;
        // The one pressed, whole: its words, when it came, and where it leads.
        const auto open = Rwidget_add_child(rows, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_padding(open, 48, 4, 10, 10);
        Rborder_set_background(open, 0.0f, 0.0f, 0.0f, 0.0f);
        Rborder_set_outline(open, 0, 0.0f, 0.0f, 0.0f, 0.0f);
        Rslot_set_halign(open, R_HALIGN_FILL);
        const auto column = Rwidget_add_child(open, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(column, 8.0f);
        if (!entry->body.empty()) {
            const auto body = Rwidget_add_child(column, Rlabel_create(entry->body.c_str()));
            Rlabel_set_text_size(body, 13);
            Rlabel_set_wrap(body, R_TRUE);
        }
        const auto foot = Rwidget_add_child(column, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(foot, 8.0f);
        char stamp[32] = "";
        const std::time_t at = static_cast<std::time_t>(entry->created_at);
        std::tm local{};
        localtime_r(&at, &local);
        std::strftime(stamp, sizeof stamp, "%d %b · %H:%M", &local);
        const auto when = Rwidget_add_child(foot, Rlabel_create((std::string(stamp) + (entry->error ? " · failed" : "")).c_str()));
        Rwidget_set_class(when, "muted");
        Rlabel_set_text_size(when, 12);
        Rslot_set_fill(when, 1);
        Rslot_set_valign(when, R_VALIGN_CENTER);
        if (!entry->action.empty()) {
            const auto go = Rwidget_add_child(foot, controls::button("", controls::Button::Secondary));
            Rwidget_set_size(go, -1.0f, 28.0f);
            moving_face(go, "alerts.go", "open-out", "Open", 15.0f);
            Rwidget_set_tooltip(go, "Open: go to what this alert is about");
            Rwidget_set_accessible_name(go, ("Open " + title).c_str());
            Rbutton_set_clicked_callback(go, [](Rid, void* user) {
                auto& app = *static_cast<App*>(user);
                app.encore_pending_.push_back([&app] { app.open_notification(); });
            }, this);
        }
    }
}

// A press opens an alert under its row; a press on the open one folds it.
void App::select_notification(int index) {
    if (index < 0 || index >= static_cast<int>(notification_rows_.size())) return;
    notification_pick_ = notification_pick_ == notification_rows_[index] ? std::string() : notification_rows_[index];
    refresh_notifications();
}

void App::open_notification() {
    if (notification_pick_.empty()) return;
    const auto entry = notification_store_.find(notification_pick_);
    if (!entry || entry->action.empty()) return;
    if (entry->action == "verification" && !entry->target.empty()) {
        open_checkpoint(entry->target);
        open_verification(0);
    } else if (entry->action == "proposal") open_proposal();
    else if (entry->action == "endurance" && !entry->target.empty()) {
        set_active_view(id("center.tabs"), 2);
        set_active_view(id("endurance.views"), 2);
        refresh_endurance_runs();
        const auto found = std::find(endurance_run_rows_.begin(), endurance_run_rows_.end(), entry->target);
        if (found != endurance_run_rows_.end()) open_endurance_run(static_cast<int>(found - endurance_run_rows_.begin()));
    }
    else if (entry->action == "mission" && !entry->target.empty()) review_mission(entry->target);
    else if (entry->action == "editor") set_active_view(id("center.tabs"), 1);
    else if (entry->action == "watchdog" && !entry->target.empty()) open_code_file(entry->target);
    else if (entry->action == "compare") open_compare();
    else if (entry->action == "automata") {
        // One of them: its own place in the pane, on what waits.
        open_automata_view();
        automata_one_ = entry->target;
        automata_tab_ = "review";
        automata_pane_open_ = true;
        automata_shown_.clear();
    }
    else if (entry->action == "nav.remote") {
        // A remote chat or mission: the Remote view, on it when the server is connected.
        open_remote_view();
        if (remote_client_.connected() && entry->kind == "chat") remote_open_thread(entry->target);
        else if (!remote_connecting_.valid() && remote_client_.connected() && !entry->target.empty()) remote_open_mission(entry->target);
    }
    else set_active_view(id("center.tabs"), 0);
    set_status("Opened notification · " + entry->title);
}

void App::clear_notifications() {
    const auto entries = notification_store_.entries();
    notification_store_.clear();
    refresh_notifications();
    set_status("Alerts cleared");
    if (entries.empty()) return;
    offer_undo("Undo clear", [this, entries] {
        notification_store_.restore(entries);
        refresh_notifications();
        set_status("Alerts are back");
    });
}

void App::offer_undo(const std::string& words, std::function<void()> undo) {
    undo_ = std::move(undo);
    const auto button = id("status.undo");
    Rbutton_set_text(button, words.c_str());
    Rwidget_set_tooltip(button, "Bring back what was just removed");
    Rwidget_set_visibility(button, R_VISIBLE);
    Raccessibility_announce((words + " is in the status bar").c_str(), R_FALSE);
    if (Rtimer_is_valid(undo_timer_)) Rtimer_destroy(undo_timer_);
    undo_timer_ = Rtimer_create(8.0, R_FALSE, [](Rid, void* user) { static_cast<App*>(user)->take_undo(false); }, this);
}

void App::work_on(const char* button, const char* words, std::function<void()> work, bool primary) {
    if (work_) return;
    work_ = std::move(work);
    work_button_ = button;
    controls::busy(id(button), words, primary);
    Rtimer_create(0.06, R_FALSE, [](Rid, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto next = std::exchange(app.work_, nullptr);
        // At rest before the work, which refreshes what it touched; no frame is drawn in between.
        controls::rested(app.id(app.work_button_.c_str()));
        if (next) next();
    }, this);
}

void App::take_undo(bool run) {
    if (Rtimer_is_valid(undo_timer_)) Rtimer_destroy(undo_timer_);
    undo_timer_ = R_INVALID_ID;
    Rwidget_set_visibility(id("status.undo"), R_COLLAPSED);
    const auto undo = std::move(undo_);
    undo_ = nullptr;
    if (!run || !undo) return;
    try {
        undo();
    } catch (const std::exception& error) {
        set_status(std::string("Could not undo · ") + error.what());
    }
}

void App::notify_autosave_error(const std::string& error) {
    const auto now = std::chrono::steady_clock::now();
    if (now - last_autosave_notification_ < std::chrono::minutes(1)) return;
    last_autosave_notification_ = now;
    notify_event("Stellar · Autosave failed", error, true, "autosave", "editor");
}

std::string App::run_usage_summary() const {
    if (!run_usage_reported_) return "Run cost · not reported by " + std::string(harness_name());
    std::string summary;
    if (run_cost_usd_ >= 0.0) {
        std::ostringstream cost;
        cost << "$" << std::fixed << std::setprecision(run_cost_usd_ < 1.0 ? 4 : 2) << run_cost_usd_;
        summary = "Run cost · " + cost.str();
    } else {
        summary = "Run cost · unavailable";
    }
    if (run_input_tokens_ > 0 || run_output_tokens_ > 0) {
        summary += " · " + std::to_string(run_input_tokens_) + " in / " + std::to_string(run_output_tokens_) + " out";
    }
    return summary;
}

namespace {

std::string display_model_name(const std::string& model) {
    if (model.empty()) return "Default model";
    return model;
}

std::string display_effort_name(const std::string& effort) {
    if (effort.empty()) return "Default effort";
    std::string text = effort;
    text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    return text;
}

bool curator_placeholder_summary(const std::string& summary) {
    const auto lower = lowercase(summary);
    return lower == "nothing durable" || lower == "suggested wiki updates";
}

} // namespace

void App::refresh_run_receipt() {
    const bool show = run_receipt_active_ || run_receipt_unrecorded_;
    Rwidget_set_visibility(id("run.receipt"), show ? R_VISIBLE : R_COLLAPSED);
    if (!show) return;
    // A row shows once it has something to say: no column of dashes. The model carries its
    // harness's mark.
    struct Rows {
        App& app;
        ~Rows() {
            for (const char* key : {"model", "effort", "mode", "duration", "input", "output", "cost"}) {
                const auto value = app.id((std::string("run.receipt.") + key).c_str());
                const char* text = Rlabel_get_text(value);
                const bool known = text && *text && std::string_view(text) != "—";
                Rwidget_set_visibility(app.id((std::string("run.receipt.row.") + key).c_str()), known ? R_VISIBLE : R_COLLAPSED);
            }
            if (const auto mark = app.harness_mark(app.harness_); Rtexture_is_valid(mark)) Rimage_set_texture(app.id("run.receipt.brand"), mark);
        }
    } rows{*this};
    if (run_receipt_unrecorded_) {
        Rlabel_set_text(id("run.receipt.model"), "—");
        Rlabel_set_text(id("run.receipt.effort"), "—");
        Rlabel_set_text(id("run.receipt.mode"), "—");
        Rlabel_set_text(id("run.receipt.duration"), "—");
        Rlabel_set_text(id("run.receipt.input"), "—");
        Rlabel_set_text(id("run.receipt.output"), "—");
        Rlabel_set_text(id("run.receipt.cost"), "Not recorded for earlier runs");
        return;
    }
    const bool running = lead_process_->running() || wiki_process_->running();
    const bool pending = running && !run_usage_reported_;
    Rlabel_set_text(id("run.receipt.model"), display_model_name(current_model()).c_str());
    Rlabel_set_text(id("run.receipt.effort"), display_effort_name(current_effort()).c_str());
    const char* mode_label = run_mode_ == RunMode::Ask ? "Ask" : run_mode_ == RunMode::Review ? "Review" : "Build";
    Rlabel_set_text(id("run.receipt.mode"), mode_label);
    if (run_elapsed_seconds_ > 0 || running) {
        Rlabel_set_text(id("run.receipt.duration"), run_duration_text(run_elapsed_seconds_).c_str());
    } else {
        Rlabel_set_text(id("run.receipt.duration"), "—");
    }
    if (pending) {
        Rlabel_set_text(id("run.receipt.input"), "—");
        Rlabel_set_text(id("run.receipt.output"), "—");
        Rlabel_set_text(id("run.receipt.cost"), "—");
        return;
    }
    if (run_input_tokens_ > 0) Rlabel_set_text(id("run.receipt.input"), std::to_string(run_input_tokens_).c_str());
    else Rlabel_set_text(id("run.receipt.input"), run_usage_reported_ ? "0" : "—");
    if (run_output_tokens_ > 0) Rlabel_set_text(id("run.receipt.output"), std::to_string(run_output_tokens_).c_str());
    else Rlabel_set_text(id("run.receipt.output"), run_usage_reported_ ? "0" : "—");
    if (run_usage_reported_) {
        if (run_cost_usd_ >= 0.0) {
            std::ostringstream cost;
            cost << "$" << std::fixed << std::setprecision(run_cost_usd_ < 1.0 ? 4 : 2) << run_cost_usd_;
            Rlabel_set_text(id("run.receipt.cost"), cost.str().c_str());
        } else {
            Rlabel_set_text(id("run.receipt.cost"), "Unavailable");
        }
    } else {
        Rlabel_set_text(id("run.receipt.cost"), harness_ == Harness::KimiCode ? "Not reported" : "Not reported");
    }
}

void App::refresh_activity_panel() {
    const bool running = lead_process_->running() || wiki_process_->running();
    const bool code_ready = Rwidget_get_visibility(id("checkpoint.bar")) == R_VISIBLE;
    const bool knowledge_ready = Rwidget_get_visibility(id("proposal.bar")) == R_VISIBLE;
    // What needs you first, then the crew, then the run; idle, a quiet line and the last run.
    const bool idle = !running && !code_ready && !knowledge_ready && subagent_nodes_.empty();
    Rwidget_set_visibility(id("activity.ready.title"), code_ready || knowledge_ready ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("activity.crew"), idle ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("activity.idle"), idle ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("activity.now"), running ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("activity.action"), running ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("activity.empty"), running && subagent_nodes_.empty() ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("activity.divider"), Rwidget_get_visibility(id("run.receipt")) == R_VISIBLE ? R_VISIBLE : R_COLLAPSED);
    Rlabel_set_text(id("run.receipt.title"), running ? "This run" : "Last run");
    const auto lead_name = lead_agent_.empty() ? std::string("orchestrator") : lead_agent_;
    if (lead_name != Rlabel_get_text(id("activity.lead.name"))) Rlabel_set_text(id("activity.lead.name"), lead_name.c_str());
    // The signs of what waits for you, and of the live line, take the accent.
    for (const char* name : {"activity.ready.code.icon", "activity.ready.knowledge.icon", "activity.now.glyph"}) {
        Rimage_set_tint_text(id(name), R_FALSE);
        Rimage_set_tint_role(id(name), R_COLOR_ACCENT, 1.0f);
    }
    Rwidget_set_color_role(id("activity.now.verb"), R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
}

std::string App::proposal_inspector_summary() const {
    if (!proposal_) return {};
    if (proposal_->edits.empty() && proposal_->graph.empty()) return {};
    std::string sentence;
    if (!proposal_->edits.empty() && !proposal_->graph.empty()) {
        sentence = counted(proposal_->edits.size(), "note") + " and " + counted(proposal_->graph.size(), "thing") + " to remember are ready to save.";
    } else if (!proposal_->edits.empty()) {
        sentence = counted(proposal_->edits.size(), "note") + (proposal_->edits.size() == 1 ? " is ready to save" : " are ready to save");
    } else {
        sentence = counted(proposal_->graph.size(), "memory") + (proposal_->graph.size() == 1 ? " is ready to save" : " are ready to save");
    }
    if (!curator_placeholder_summary(proposal_->summary) && !proposal_->summary.empty()) {
        sentence = proposal_->summary + (sentence.empty() ? "" : " · " + sentence);
    }
    return sentence;
}

void App::refresh_proposal_bar() {
    const bool show = proposal_.has_value() && (!proposal_->edits.empty() || !proposal_->graph.empty());
    Rwidget_set_visibility(id("proposal.bar"), show ? R_VISIBLE : R_COLLAPSED);
    if (show) {
        // The counts on one line; the curator's account, cut to a few lines, with the rest one click away.
        std::string counts;
        if (!proposal_->edits.empty()) counts = counted(proposal_->edits.size(), "note");
        if (!proposal_->graph.empty()) counts += (counts.empty() ? "" : " · ") + std::to_string(proposal_->graph.size()) + (proposal_->graph.size() == 1 ? " thing to remember" : " things to remember");
        Rlabel_set_text(id("proposal.counts"), counts.c_str());
        const bool has_summary = !curator_placeholder_summary(proposal_->summary) && !proposal_->summary.empty();
        const auto summary = has_summary ? shortened(proposal_->summary, 180) : std::string();
        Rlabel_set_text(id("proposal.summary"), summary.c_str());
        Rwidget_set_visibility(id("proposal.summary"), has_summary ? R_VISIBLE : R_COLLAPSED);
        Rwidget_set_visibility(id("proposal.more"), has_summary && summary.size() < proposal_->summary.size() ? R_VISIBLE : R_COLLAPSED);
    }
    refresh_activity_panel();
}

void App::update_run_usage(const ClaudeEvent* event, bool accumulate) {
    if (!event) {
        run_cost_usd_ = -1.0;
        run_input_tokens_ = 0;
        run_output_tokens_ = 0;
        run_cache_tokens_ = 0;
        run_usage_reported_ = false;
        run_receipt_active_ = false;
        run_receipt_unrecorded_ = false;
        active_run_notification_id_.clear();
        refresh_run_receipt();
        return;
    }
    if (event->has_usage) {
        if (accumulate) {
            if (event->cost_usd >= 0.0) run_cost_usd_ = run_cost_usd_ >= 0.0 ? run_cost_usd_ + event->cost_usd : event->cost_usd;
            run_input_tokens_ += event->input_tokens;
            run_output_tokens_ += event->output_tokens;
            run_cache_tokens_ += event->cache_tokens;
        } else {
            run_cost_usd_ = event->cost_usd;
            run_input_tokens_ = event->input_tokens;
            run_output_tokens_ = event->output_tokens;
            run_cache_tokens_ = event->cache_tokens;
        }
        run_usage_reported_ = true;
    }
    refresh_run_receipt();
}

void App::notify_run_finished(bool error) {
    const auto question = error ? std::string() : chat_question(thread_messages_).text;
    const auto title = error ? "Stellar · Run failed" : question.empty() ? "Stellar · Run complete" : "Stellar · Needs your answer";
    auto body = run_title_.empty() ? (error ? "The agent run failed" : "The agent run completed") : run_title_;
    if (!question.empty()) body += "\n" + question;
    body += "\n" + run_usage_summary();
    notify_event(title, body, error, "run", "agent");
    if (!notification_store_.entries().empty()) active_run_notification_id_ = notification_store_.entries().back().id;
}

void App::start_with_prompt(const std::string& prompt) {
    dismiss_splash();
    set_active_view(id("center.tabs"), 0);
    Rtext_editor_set_text(id("composer"), prompt.c_str());
    start_run();
}

void App::draft_prompt(const std::string& prompt) {
    dismiss_splash();
    set_active_view(id("center.tabs"), 0);
    const auto composer = id("composer");
    Rtext_editor_set_text(composer, prompt.c_str());
    Rtext_editor_set_cursor(composer, std::max(0, Rtext_editor_get_line_count(composer) - 1), 1 << 20);
    composer_changed();
    Rwidget_focus(composer);
}

// A message for the run while it works. Claude Code reads it when the step in flight finishes and
// answers it in the same turn, and so does Codex; Kimi and Copilot stop the step in flight and take it next, with all
// of the run in their context. It shows in the chat where it was sent.
bool App::steer_run(const std::string& prompt) {
    if (!lead_process_->steer(prompt)) return false;
    // The run's record keeps it too: a run brought back from the background is drawn again from its record, and a
    // message that was only on screen was lost there.
    ClaudeEvent said;
    said.kind = EventKind::Steered;
    said.text = prompt;
    said.detail = std::to_string(static_cast<std::int64_t>(std::time(nullptr)));
    run_events_.push_back(said);
    show_steer(said);
    set_status(harness_like_claude(harness_) ? std::string("Steered · ") + (harness_ == Harness::Codex ? "Codex" : "Claude") + " reads it as soon as the step in flight finishes"
                                               : std::string(harness_name()) + " · steered: the step in flight stops and your message goes next");
    return true;
}

// Puts a steering message in the chat: when it is sent, and again when its run is replayed.
void App::show_steer(const ClaudeEvent& said) {
    if (!harness_like_claude(harness_) && saw_delta_ && current_message_ != R_INVALID_ID) {
        // What the agent wrote before it was stopped stays as its answer; what it writes next goes under the message.
        if (reaction_open_) {
            take_reaction(current_text_);
            Rlabel_set_text(current_message_, current_text_.c_str());
        }
        turns::answer(thread_messages_, transcript_text_, current_text_);
        reveal_streaming_copy();
        current_message_ = R_INVALID_ID;
        current_text_.clear();
        saw_delta_ = false;
    }
    std::int64_t at = 0;
    try { at = std::stoll(said.detail); } catch (...) {}
    turns::prompt(thread_messages_, transcript_text_, said.text, {}, at);
    add_message("YOU", said.text, true, {}, {}, thread_messages_.size() - 1);
    save_thread();
    follow_transcript(false);
}

void App::start_run(bool queue) {
    watchdog::note("start run");
    if (harness_open(current_thread_id_) && active_view(id("center.tabs")) == 0) {
        set_status("This chat's harness is open in its terminal · leave it there with /exit before writing here, so two do not write the same session (Alt+T)");
        return;
    }
    if (live_on_) {
        // A new message in a talk: the voice gives way, and the answer to this one is read.
        live_hush();
        live_quiet_ = false;
    }
    struct ContextOverrideGuard {
        std::optional<std::string>& value;
        ~ContextOverrideGuard() { value.reset(); }
    } context_override_guard{tesseract_context_override_};
    const bool tesseract = active_view(id("center.tabs")) == 5;
    if (tesseract) finish_tesseract_text_edit(true);
    const Rid active_composer = id(tesseract ? "tesseract.composer" : "composer");
    // A Stellar command is done here, even while a run works: it never reaches the agent.
    if (!tesseract) {
        const char* typed = Rtext_editor_get_text(active_composer);
        const std::string message = typed ? typed : "";
        if (parse_command(message)) {
            Rtext_editor_set_text(active_composer, "");
            composer_changed();
            run_stellar_command(message);
            Rwidget_focus(active_composer);
            return;
        }
    }
    auto& pasted = images_for(tesseract);
    // Mention chips show a file's short name; the agent reads every mention in full.
    std::string prompt = composer_index_.expand_mentions(Rtext_editor_get_text(active_composer));
    // In solo "@raven …" as the first words of a chat names the folder it works in.
    if (!tesseract) solo_name_folder(prompt);
    // A long text that was pasted folded goes whole, under the words.
    prompt = expand_pastes(tesseract, prompt);
    if (prompt.find_first_not_of(" \t\r\n") == std::string::npos) {
        set_status(tesseract ? "Describe the interface you want the agent to create" : "Write a task or attach an image first");
        Rwidget_focus(active_composer);
        return;
    }
    // A quoted message goes first, as a Markdown quote (at most 1200 characters of it).
    if (!tesseract && !quoted_text_.empty()) {
        auto quote = trimmed(quoted_text_);
        if (quote.size() > 1200) quote = quote.substr(0, 1200) + "…";
        std::string block;
        std::istringstream lines(quote);
        for (std::string line; std::getline(lines, line);) block += "> " + line + "\n";
        prompt = block + "\n" + prompt;
        clear_quote();
    }
    // Pieces taken from answers go first, each with where it came from.
    if (!tesseract && !taken_pieces_.empty()) prompt = taken_pieces_block() + prompt;
    const auto attached = sent_images(tesseract, prompt);
    if (!attached.empty()) {
        // A prompt that is nothing but images still needs a request.
        auto words = prompt;
        for (const auto& image : attached) words = strip_image_token(words, image.number);
        if (words.find_first_not_of(" \t\r\n") == std::string::npos) {
            prompt = std::string(tesseract ? "Create an interface using the attached reference: " : "Inspect the attached image and describe what you see: ") + prompt;
        }
    }
    Rwidget_set_visibility(id("run.setup"), R_COLLAPSED);
    if (tesseract && run_mode_ != RunMode::Build) {
        set_status("Tesseract requires Build mode to create and edit its document");
        return;
    }
    if (tesseract && prompt.front() == '/') {
        set_status("Slash commands belong to Agent · describe the UI in plain language for Tesseract");
        return;
    }
    if (prompt.front() == '/' && run_mode_ != RunMode::Build) {
        set_status("Slash commands require Build mode");
        return;
    }
    // While the agent works, Enter steers it (the message goes in now) and Alt+Enter queues it for
    // after the run. A knowledge review is not the person's work: a new prompt lets it go.
    if (!queue && !tesseract && !lead_process_->running() && wiki_process_->running()) {
        wiki_process_->stop();
        set_status("Knowledge review let go · sending your message");
    }
    if (!queue && !tesseract && attached.empty() && lead_process_->running() && steer_run(prompt)) {
        Rtext_editor_set_text(active_composer, "");
        pasted.clear();
        update_context_summary();
        Rwindow_close_popups(window_);
        update_queue();
        return;
    }
    if (lead_process_->running() || wiki_process_->running()) {
        if (!queued_prompt_.empty()) {
            // In a game a second follow-up joins the studio's line instead of being refused.
            if (project_store_.game && !tesseract && attached.empty()) {
                studio_jobs_.push_back({job_label(prompt), prompt, {}, workspace_.root().string()});
                Rtext_editor_set_text(active_composer, "");
                pasted.clear();
                update_context_summary();
                Rwindow_close_popups(window_);
                set_status("Queued · " + std::to_string(studio_jobs_here()) + " waiting after the follow-up");
                return studio_jobs_changed();
            }
            set_status("A follow-up is already queued · cancel it before queueing another");
            return;
        }
        queued_prompt_ = prompt;
        queued_images_ = attached;
        queued_tesseract_ = tesseract;
        queued_tesseract_context_ = tesseract ? tesseract_.selection_context() : "";
        Rtext_editor_set_text(active_composer, "");
        pasted.clear();
        update_context_summary();
        Rwindow_close_popups(window_);
        update_queue();
        set_status(wiki_process_->running()
            ? "Follow-up saved · knowledge review is still in progress"
            : "Follow-up queued · waiting for the current run");
        return;
    }
    // A pending knowledge proposal stays available under Review, Knowledge; the next run's
    // curator folds its own findings into it instead of the proposal blocking new work.
    if (!flush_autosave()) {
        set_status("Resolve the autosave error before starting the agent");
        return;
    }

    run_tesseract_ = tesseract;
    if (tesseract_context_override_) {
        run_tesseract_context_ = std::move(*tesseract_context_override_);
        tesseract_context_override_.reset();
    } else {
        run_tesseract_context_ = tesseract ? tesseract_.selection_context() : "";
    }
    last_prompt_ = prompt;
    last_images_ = attached;
    last_run_failed_ = false;
    question_settled_ = false;
    stored_run_close_.reset();
    thread_run_error_.clear();
    Rwidget_set_visibility(id("run.retry"), R_COLLAPSED);
    hide_error_retry();
    run_started_ = std::chrono::steady_clock::now();
    remove_chatter();
    chatter_.start(static_cast<std::uint32_t>(std::chrono::system_clock::now().time_since_epoch().count()));
    chatter_chars_ = 0;
    run_elapsed_seconds_ = 0.0;
    displayed_elapsed_seconds_ = -1;
    if ((session_id_.empty() || tesseract) && !std::exchange(keep_run_title_, false)) {
        run_title_ = shortened(conversation_title(prompt), 48);
        Rlabel_set_text(id("run.title"), shortened(run_title_, 36).c_str());
        Rwidget_set_tooltip(id("run.title"), run_title_.c_str());
    }
    std::string checkpoint_error;
    if (prompt.front() != '/' && run_mode_ == RunMode::Build) {
        try {
            active_checkpoint_id_ = checkpoint_store_.begin(run_title_);
        } catch (const std::exception& error) {
            checkpoint_error = error.what();
        }
    }
    const auto& displayed_prompt = prompt;
    std::vector<std::string> image_paths;
    std::vector<int> image_numbers;
    for (const auto& image : attached) {
        image_paths.push_back(image.path.string());
        image_numbers.push_back(image.number);
    }
    // The READY introduction belongs to an empty chat; it is not part of the conversation, and a
    // restored chat never shows it, so it goes when the first prompt is sent.
    if (thread_messages_.empty()) clear_transcript();
    const auto sent_at = static_cast<std::int64_t>(std::time(nullptr));
    std::vector<turns::Image> turn_images;
    for (const auto& image : attached) turn_images.push_back({image.path.string(), image.number});
    turns::prompt(thread_messages_, transcript_text_, displayed_prompt, turn_images, sent_at);
    fly_prompt(add_message("YOU", displayed_prompt, true, image_paths, image_numbers, thread_messages_.size() - 1));
    Rwindow_close_popups(window_);
    // A forked or compacted chat has a conversation but no agent session to resume: its first run is
    // given the conversation so far, so the fresh session starts where the chat left off.
    const auto prior_conversation = session_id_.empty() ? transcript_text_ : std::string{};
    save_thread();
    run_events_.clear();
    run_message_base_ = thread_messages_.size();
    reaction_open_ = true;   // the run's first answer may react to the message
    run_transcript_base_ = transcript_text_.size();
    recovery_store_.clear_draft();
    Rtext_editor_set_text(active_composer, "");
    pasted.clear();
    update_context_summary();
    current_message_ = R_INVALID_ID;
    pending_message_ = R_INVALID_ID;
    activity_expander_ = R_INVALID_ID;
    activity_failed_label_ = R_INVALID_ID;
    retire_run_close();
    stored_run_close_.reset();
    run_close_from_storage_ = false;
    run_close_checkpoint_id_.clear();
    thread_run_error_.clear();
    activity_rows_ = R_INVALID_ID;
    current_text_.clear();
    tool_activity_status_.clear();
    tool_started_.clear();
    activity_kinds_.clear();
    active_checks_.clear();
    activity_count_ = 0;
    activity_failed_ = 0;
    saw_delta_ = false;
    recent_actions_.clear();
    place_run_.clear();          // (a studio place says it is its run, after this)
    place_written_.clear();
    reset_graph();
    Rnode_graph_set_node_active(id("graph"), lead_node_, R_TRUE);
    set_node_role(id("graph"), lead_node_, Rwindow_get_content(window_), R_COLOR_ACCENT);
    Rnode_graph_set_node_badge(id("graph"), lead_node_, "run");
    Rlabel_set_text(Rwidget_get_child(Rnode_graph_get_node_content(id("graph"), lead_node_), 0), "LEAD · RUNNING");
    Rnode_graph_set_flow_visible(id("graph"), R_TRUE);
    Rwidget_set_visibility(id("run.stop"), R_VISIBLE);
    update_queue();
    set_run_state("RUNNING");
    Rwidget_set_enabled(id("harness"), R_FALSE);
    Rwidget_set_enabled(id("run.mode"), R_FALSE);
    Rwidget_set_enabled(id("model.select"), R_FALSE);
    Rwidget_set_enabled(id("effort.select"), R_FALSE);
    run_cost_usd_ = -1.0;
    run_input_tokens_ = 0;
    run_output_tokens_ = 0;
    reset_turn_record();
    run_usage_reported_ = false;
    run_receipt_unrecorded_ = false;
    run_receipt_active_ = true;
    refresh_run_receipt();
    set_current_action("Starting the agent");
    set_status(checkpoint_error.empty() ? std::string(harness_name()) + " is starting…"
        : "Checkpoint unavailable · " + checkpoint_error);
    show_pending("STARTING", std::string(harness_name()) + " · preparing the workspace and launching the agent…");

    // /juice, /playtest… in a game's space (Nebula): the studio's own commands.
    const StudioCommand* studio_call = nullptr;
    std::string studio_argument;
    if (project_store_.game && !run_tesseract_ && prompt.size() > 1 && prompt.front() == '/') {
        const auto space = prompt.find_first_of(" \n");
        studio_call = find_studio_command(prompt.substr(1, space == std::string::npos ? std::string::npos : space - 1));
        if (studio_call && space != std::string::npos) studio_argument = trimmed(prompt.substr(space + 1));
    }
    RunOptions options;
    // In a Solo session each chat works in the folder it was given; the Scratch when it has none.
    options.working_directory = solo_.solo ? solo_.folder(current_thread_id_) : workspace_.root();
    options.steerable = true;   // the person can steer this run (steer_run)
    const std::string knowledge_binary = App::knowledge_binary().string();
    const auto tool = shell_quote(knowledge_binary) + " --workspace " + shell_quote(workspace_.root().string());
    options.read_only = run_mode_ != RunMode::Build;
    options.web = project_store_.known() && project_store_.web;
    if (run_tesseract_) {
        options.prompt = tesseract_.agent_guide(run_tesseract_context_);
        if (const auto tokens = tesseract_project_tokens(workspace_.root()); !tokens.empty()) options.prompt += "\n\n" + tokens;
        request_tesseract_shot();   // (what is there now, for it to look at before it begins)
        if (const auto knowledge = workspace_.knowledge_for_run(prompt, current_thread_id_, vector_recall_); !knowledge.empty()) {
            options.prompt += "\n\nRELEVANT GRAPH CONTEXT (with provenance and inference):\n" + knowledge;
        }
        options.prompt += "\n\nUSER TASK:\n" + prompt;
    } else if (!prompt.empty() && prompt.front() == '/' && !skill_task(prompt) && !studio_call) {
        // (a command of the harness's own; a skill for Claude Code is a task like any other)
        options.prompt = prompt;
    } else {
        RunPromptInput input;
        input.mode = run_mode_;
        // A studio command of Nebula is its craft's instructions; the person's words come with them.
        // (/sprite carries what the workshop has open, and where the workspace keeps the skill)
        const bool sprite_call = studio_call && std::string(studio_call->name) == "sprite";
        const bool score_call = studio_call && std::string(studio_call->name) == "score";
        // (/level and /story write Stellar's own text, with what their room has open)
        const bool level_call = studio_call && std::string(studio_call->name) == "level";
        const bool story_call = studio_call && std::string(studio_call->name) == "story";
        input.task = studio_call ? (sprite_call ? sprite_command_prompt(studio_argument, sprite_context()) : score_call ? score_command_prompt(studio_argument, score_context())
                                    : level_call ? level_command_prompt(studio_argument, level_context()) : story_call ? story_command_prompt(studio_argument, story_context()) : studio_command_prompt(*studio_call, studio_argument)) + "\n\n(The person typed: " + prompt + ")" : prompt;
        input.knowledge_tool = tool;
        input.knowledge_context = workspace_.knowledge_for_run(prompt, current_thread_id_, vector_recall_);
        input.prior_conversation = prior_conversation;
        input.before_team_note = reaction_prompt();
        options.prompt = compose_run_prompt(input);
    }
    finish_composer_index(true);   // @ mentions in this prompt must resolve against the finished index
    options.resource_links = composer_index_.mentions(prompt);
    // Claude Code has no /name for a skill in a run like this: it is told which the user asked for,
    // and where each one is written.
    // An insignia is told the same way with every harness: none of them knows it by itself.
    run_insignia_.clear();
    run_answer_body_ = R_INVALID_ID;
    for (const auto& [name, file] : composer_index_.asked_skills(prompt)) {
        const bool insignia = composer_index_.is_insignia(name);
        if (!harness_like_claude(run_harness_) && !insignia) continue;
        options.prompt += "\nThe user asked for the skill /" + name + ": use it for this task (its instructions are in " + file.string() + ").";
        if (insignia && run_insignia_.empty()) {
            if (const auto found = insignia_by_skill_.find(lowercase(name)); found != insignia_by_skill_.end()) run_insignia_ = found->second;
        }
    }
    if (!run_tesseract_) options.prompt += insignia_guide(insignia_active_);
    if (solo_.solo && !run_tesseract_) options.prompt += solo_.guide(encore_title(current_thread_id_), current_thread_id_);
    if (live_on_ && !run_tesseract_) options.prompt += live_guide();   // the answer is heard: it is written for the ear
    if (project_store_.game && !run_tesseract_) options.prompt += studio_guide();   // Nebula: the lead directs the studio
    for (const auto& image : last_images_) {
        options.image_links.push_back(image.path);
        options.prompt += "\n" + image_token(image.number) + " in the user task is the image file " + image.path.string() +
            "\nInspect it as visual context for the request. Use the image content already supplied by the client, or Read this file if needed.";
    }
    if (harness_like_claude(harness_)) {
        for (const auto& path : options.resource_links) {
            options.prompt += "\nReferenced workspace file: @" +
                std::filesystem::relative(path, workspace_.root()).generic_string();
        }
    }
    options.session_id = session_id_;
    options.knowledge_binary = knowledge_binary;
    options.model = current_model();
    options.effort = current_effort();
    run_model_ = options.model;
    // Read at each run, so a corrected prices.json applies without a restart.
    price_table_ = PriceTable();
    try {
        price_table_.load(PriceTable::default_path());
    } catch (const std::exception&) {
    }
    run_harness_ = harness_;
    options.harness = run_harness_;
    if (const auto* lead = lead_agent()) {
        options.agent = lead->name;
        options.agent_file = lead->path;
    }
    std::string error;
    lead_process_->set_thread(current_thread_id_);  // a paired device follows this chat live
    if (folder_gone(error) || !lead_process_->start(options, error)) {
        Rwidget_set_visibility(id("run.stop"), R_COLLAPSED);
        update_queue();
        Rwidget_set_enabled(id("harness"), R_TRUE);
        Rwidget_set_enabled(id("run.mode"), R_TRUE); Rwidget_set_enabled(id("model.select"), R_TRUE); Rwidget_set_enabled(id("effort.select"), R_TRUE);
        set_run_state("ERROR");
        Rnode_graph_set_node_active(id("graph"), lead_node_, R_FALSE);
        set_node_role(id("graph"), lead_node_, Rwindow_get_content(window_), R_COLOR_DANGER);
        last_run_failed_ = true;
        threads_dirty_ = true;   // (its row in the list says failed)
        set_status("");          // (nor is it starting any more: its card says why)
        set_current_action("Start failed");
        notify_run_finished(true);
        finish_checkpoint("start-error");
        show_pending("START ERROR", "Could not start " + std::string(harness_name()) + " · " + error);
    } else {
        try {
            recall_store_.remember(prompt);
        } catch (const std::exception& error) {
            set_status(std::string("Run started · Recall could not be saved · ") + error.what());
        }
        show_pending("STARTING", std::string(harness_name()) + " process launched · waiting for the session…");
    }
}

void App::stop_run() {
    if (!lead_process_->running()) return;
    live_hush();   // a stopped run says no more
    lead_process_->stop();
    finish_checkpoint("stopped");
    dismiss_pending();
    Rnode_graph_set_node_active(id("graph"), lead_node_, R_FALSE);
    set_node_role(id("graph"), lead_node_, Rwindow_get_content(window_), R_COLOR_CONTROL_HOVERED);
    Rlabel_set_text(Rwidget_get_child(Rnode_graph_get_node_content(id("graph"), lead_node_), 0), "LEAD · STOPPED");
    Rnode_graph_set_flow_visible(id("graph"), R_FALSE);
    Rwidget_set_visibility(id("run.stop"), R_COLLAPSED);
    queued_prompt_.clear();
    queued_images_.clear();
    last_run_failed_ = false;
    update_queue();
    Rwidget_set_enabled(id("harness"), R_TRUE);
    Rwidget_set_enabled(id("run.mode"), R_TRUE); Rwidget_set_enabled(id("model.select"), R_TRUE); Rwidget_set_enabled(id("effort.select"), R_TRUE);
    set_current_action("Stopped");
    set_run_state("STOPPED");
    for (const auto& [tool, label] : subagent_status_) {
        if (Rwidget_is_valid(label) && std::string(Rlabel_get_text(label)) == "running") Rlabel_set_text(label, "stopped");
    }
    for (const auto& [tool, label] : tool_activity_status_) {
        if (Rwidget_is_valid(label) && std::string(Rlabel_get_text(label)) == "running") set_activity_status(label, "stopped", R_COLOR_WARNING);
    }
    if (Rwidget_is_valid(activity_expander_)) {
        Rexpander_set_title(activity_expander_, ("Work stopped · " + counted(static_cast<size_t>(activity_count_), "step")).c_str());
    }
    update_graph_summary();
    refresh_activity_panel();
    end_live_steps(true);
    if (Rwidget_is_valid(live_files_)) Rwidget_destroy(live_files_);
    add_run_close(true);
    capture_thread_run_close();
    save_thread();
    set_status("Run stopped · follow-ups can resume the session");
}

void App::add_subagent(const ClaudeEvent& event) {
    if (event.tool_id.empty() || subagent_nodes_.count(event.tool_id)) return;
    const auto index = subagent_nodes_.size();
    const auto graph = id("graph");
    const auto title = shortened(event.detail.empty() ? event.name : event.detail, 34);
    const auto node = Rnode_graph_add_node(graph, title.c_str(), 40, 200 + index * 160);
    set_node_role(graph, node, Rwindow_get_content(window_), R_COLOR_ACCENT);
    Rnode_graph_set_node_deletable(graph, node, R_FALSE);
    Rnode_graph_set_node_active(graph, node, R_TRUE);
    Rnode_graph_set_node_badge(graph, node, "run");
    auto content = Rwidget_create(R_WIDGET_VBOX);
    Rpanel_set_spacing(content, 4);
    Rwidget_set_min_size(content, 180, 0);
    auto node_status = Rwidget_add_child(content, Rlabel_create((event.name + " · running").c_str()));
    Rlabel_set_text_size(node_status, 12);
    auto node_detail = Rwidget_add_child(content, Rlabel_create("Delegated task"));
    Rlabel_set_text_size(node_detail, 12);
    Rwidget_set_color_role(node_detail, R_COLOR_TEXT, R_COLOR_TEXT_DISABLED, 1.0f);
    Rnode_graph_set_node_content(graph, node, content);
    const auto input = Rnode_graph_add_input(graph, node, "task", "agent");
    Rnode_graph_connect(graph, lead_output_, input);
    subagent_nodes_[event.tool_id] = node;
    {
        const auto agent = std::find_if(agents_.begin(), agents_.end(), [&](const auto& item) { return item.name == event.name; });
        crew_launch(event.tool_id, event.name, agent == agents_.end() ? icon_texture("delegate") : agent_sign(*agent));
    }

    auto row = Rwidget_add_child(id("activity.rows"), Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(row, 8);
    // The agent's sign, as in the definitions list, when it is one of the workspace's agents.
    {
        const auto glyph = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(glyph, 16.0f, 16.0f);
        Rimage_set_tint_text(glyph, R_TRUE);
        Rwidget_set_opacity(glyph, 0.85f);
        Rwidget_set_accessible_hidden(glyph, R_TRUE);
        Rslot_set_valign(glyph, R_VALIGN_CENTER);
        const auto agent = std::find_if(agents_.begin(), agents_.end(), [&](const auto& item) { return item.name == event.name; });
        const auto sign = agent == agents_.end() ? icon_texture("delegate") : agent_sign(*agent);
        if (Rtexture_is_valid(sign)) Rimage_set_texture(glyph, sign);
    }
    auto marker = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
    Rwidget_set_size(marker, 7, 7);
    Rslot_set_valign(marker, R_VALIGN_CENTER);
    Rborder_set_corner_radius(marker, 4, 4, 4, 4);
    Rwidget_set_color_role(marker, R_COLOR_PANEL, R_COLOR_ACCENT, 1.0f);
    auto labels = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
    Rslot_set_fill(labels, 1);
    Rpanel_set_spacing(labels, 4);
    auto title_label = Rwidget_add_child(labels, Rlabel_create(title.c_str()));
    Rlabel_set_wrap(title_label, R_TRUE);
    auto meta = Rwidget_add_child(labels, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(meta, 8);
    auto kind = Rwidget_add_child(meta, Rlabel_create(event.name.c_str()));
    Rslot_set_fill(kind, 1);
    Rlabel_set_text_size(kind, 12);
    Rwidget_set_color_role(kind, R_COLOR_TEXT, R_COLOR_TEXT_DISABLED, 1.0f);
    auto status = Rwidget_add_child(meta, Rlabel_create("running"));
    Rlabel_set_text_size(status, 12);
    Rwidget_set_color_role(status, R_COLOR_TEXT, R_COLOR_ACCENT, 1.0f);
    Rslot_set_valign(status, R_VALIGN_CENTER);
    subagent_status_[event.tool_id] = status;

    Rnode_graph_frame_all(graph);
    update_graph_summary();
    refresh_activity_panel();
}

void App::finish_tool(const ClaudeEvent& event) {
    const auto tool = tool_activity_status_.find(event.tool_id);
    if (tool != tool_activity_status_.end() && Rwidget_is_valid(tool->second)) {
        if (std::string(Rlabel_get_text(tool->second)) == "running") {
            if (event.is_error) set_activity_status(tool->second, "failed", R_COLOR_DANGER);
            else set_activity_status(tool->second, activity_duration(event.tool_id), R_COLOR_TEXT_PLACEHOLDER);
            if (event.is_error) ++activity_failed_;
        }
        update_activity_summary();
    }
    const auto check = std::find_if(active_checks_.begin(), active_checks_.end(), [&](const auto& item) {
        return item.id == event.tool_id;
    });
    if (check != active_checks_.end()) {
        check->status = event.is_error ? VerificationStatus::Failed : VerificationStatus::Passed;
        check->output = event.text;
        // A pipe hides a failed test run's exit status; its totals do not.
        if (check->kind == "test" && parse_test_counts(event.text).failed > 0) check->status = VerificationStatus::Failed;
        if (check->output.size() > 8'000) {
            check->output = check->output.substr(0, 4'000) + "\n…\n" + check->output.substr(check->output.size() - 4'000);
        }
    }
    const auto found = subagent_nodes_.find(event.tool_id);
    if (found == subagent_nodes_.end()) return;
    crew_end(event.tool_id, event.is_error);
    const auto graph = id("graph");
    Rnode_graph_set_node_active(graph, found->second, R_FALSE);
    Rnode_graph_set_node_badge(graph, found->second, event.is_error ? "!" : "done");
    auto content = Rnode_graph_get_node_content(graph, found->second);
    if (Rwidget_is_valid(content)) {
        auto status_label = Rwidget_get_child(content, 0);
        std::string status = Rlabel_get_text(status_label);
        if (const auto position = status.find("running"); position != std::string::npos) {
            status.replace(position, 7, event.is_error ? "failed" : "complete");
            Rlabel_set_text(status_label, status.c_str());
        }
        if (Rnode_graph_is_node_selected(graph, found->second)) Rlabel_set_text(id("graph.selection"), status.c_str());
    }
    float semantic[4];
    Rwidget_get_color(Rwindow_get_content(window_), event.is_error ? R_COLOR_DANGER : R_COLOR_SUCCESS,
                      &semantic[0], &semantic[1], &semantic[2], &semantic[3]);
    Rnode_graph_set_node_color(graph, found->second, semantic[0], semantic[1], semantic[2]);
    const auto activity = subagent_status_.find(event.tool_id);
    if (activity != subagent_status_.end() && Rwidget_is_valid(activity->second)) {
        Rlabel_set_text(activity->second, event.is_error ? "failed" : "complete");
    }
    update_graph_summary();
}

void App::update_graph_summary() {
    const auto count = subagent_nodes_.size();
    size_t running = 0;
    for (const auto& [tool, label] : subagent_status_) {
        if (Rwidget_is_valid(label) && std::string(Rlabel_get_text(label)) == "running") ++running;
    }
    std::string text = "Lineage · ";
    if (running > 0) text += std::to_string(running) + " running";
    else if (count > 0) text += std::to_string(count) + " subagent" + (count == 1 ? "" : "s");
    else text += "no subagents";
    Rlabel_set_text(id("graph.summary"), text.c_str());
    Rwidget_set_visibility(id("graph.summary"), count > 0 ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("graph.toggle"), count > 0 ? R_VISIBLE : R_COLLAPSED);
    const bool active = lead_process_->running() || running > 0;
    Rlabel_set_text(id("graph.state"), active ? "Live" : count > 0 ? "Complete" : "Standby");
    {
        // Only a mission that is running wears the accent; Standby and Complete are quiet facts.
        Rwidget_set_color_role(id("graph.state"), R_COLOR_TEXT, active ? R_COLOR_ACCENT : R_COLOR_TEXT_PLACEHOLDER, 1.0f);
    }
    Rlabel_set_text(id("graph.caption"), !active && count == 0 ? "No delegated work yet · send a task in Chat or launch a mission"
        : running > 0 ? (std::to_string(running) + " active · execution flow is live").c_str()
        : count > 0 ? (std::to_string(count) + " delegated task" + (count == 1 ? "" : "s") + " recorded").c_str()
        : "Lead active · awaiting delegation");
}

void App::handle_lead_event(const ClaudeEvent& event) {
    switch (event.kind) {
    case EventKind::Steered:   // (only in a replay: the person's message, back where they said it)
        show_steer(event);
        break;
    case EventKind::SessionStarted:
        session_id_ = event.session_id;
        save_thread();
        Rlabel_set_text(id("run.subtitle"), (lead_agent_ + " · " + event.name + " · resumable session").c_str());
        show_pending("CONNECTED", event.name + " session connected · waiting for the agent…");
        set_current_action("Connected · waiting for the agent");
        // The composer's strip says what the run does; the status bar does not repeat it.
        set_status("");
        break;
    case EventKind::ThoughtDelta:
        chatter_.set_kind(ChatterKind::Think);
        chatter_chars_ += event.text.size();
        show_pending("THINKING", std::string(harness_name()) + " is thinking · preparing the next action…");
        set_current_action("Thinking");
        set_status(std::string(harness_name()) + " is thinking…");
        break;
    case EventKind::AssistantDelta:
        dismiss_pending();
        if (!event.parent_tool_id.empty()) {
            const auto found = subagent_nodes_.find(event.parent_tool_id);
            if (found != subagent_nodes_.end()) Rnode_graph_set_node_badge(id("graph"), found->second, "write");
            break;
        }
        if (current_message_ == R_INVALID_ID) {
            current_text_.clear();
            current_message_ = add_message("ORCHESTRATOR", "");
        }
        current_text_ += event.text;
        chatter_.set_kind(ChatterKind::Write);
        chatter_chars_ += event.text.size();
        saw_delta_ = true;
        // The reaction line is never shown: held back while it may still be one, then taken off.
        if (reaction_open_ && !reaction_line_pending(current_text_)) take_reaction(current_text_);
        // (a list of moves is shown beside the chat, not in it)
        Rlabel_set_text(current_message_, reaction_open_ ? "" : project_store_.ends == "moves" ? current_text_.substr(0, current_text_.find("```moves")).c_str() : current_text_.c_str());
        if (live_on_ && !reaction_open_) live_answer(current_text_, false);
        Rwidget_invalidate(id("transcript.caret"));
        set_current_action("Writing the response");
        follow_transcript(false);
        break;
    case EventKind::AssistantMessage:
        dismiss_pending();
        if (!event.parent_tool_id.empty()) break;
    {
        auto answer = event.text;
        take_moves(answer);
        const auto kept = answer;
        take_reaction(answer);
        if (auto note = take_team_note(answer); !note.empty()) run_team_note_ = note;
        if (trimmed(answer).empty()) {
            // An answer that was only its reaction line (the agent wrote it apart, before its
            // first step): the reaction is on your message, and nothing is left to show.
            drop_streaming_answer();
            transcript_text_ += "\n\nASSISTANT:\n" + kept;
        } else {
            if (saw_delta_ && current_message_ != R_INVALID_ID) {
                Rlabel_set_text(current_message_, answer.c_str());
            } else {
                add_message("ORCHESTRATOR", answer);
            }
            turns::answer(thread_messages_, transcript_text_, kept);
            if (live_on_) live_answer(answer, true);
        }
    }
        save_thread();
        reveal_streaming_copy();
        current_message_ = R_INVALID_ID;
        current_text_.clear();
        saw_delta_ = false;
        break;
    case EventKind::ToolStarted:
        dismiss_pending();
        note_insignia_use(event.detail + " " + event.text);
        add_tool_activity(event);
        chatter_.set_kind(chatter_kind(activity_noun(event)));
        set_current_action(tool_action(event) + (event.detail.empty() ? "" : " · " + shortened(event.detail, 56)));

        break;
    case EventKind::SubagentStarted:
        dismiss_pending();
        chatter_.set_kind(ChatterKind::Delegate);
        add_subagent(event);
        add_tool_activity(event);
        set_current_action("Delegated work · " + event.name);

        break;
    case EventKind::ToolFinished:
        finish_tool(event);
        if (event.is_error) {
            if (Rwidget_is_valid(activity_rows_) && !event.text.empty()) {
                // The failure's output sits under its step, in the detail column.
                auto detail = Rwidget_add_child(activity_rows_, Rlabel_create(shortened(event.text, 600).c_str()));
                Rlabel_set_text_size(detail, 12);
                Rlabel_set_wrap(detail, R_TRUE);
                Rwidget_set_class(detail, "muted");
                Rslot_set_padding(detail, 115, 0, 60, 4);  // the detail column: icon 15 + 8 + label 84 + 8; status 52 + 8
            }
        }
        break;
    case EventKind::RunFinished: {
        // The live line goes before the turn is closed: the answer and its figures take its place.
        remove_chatter();
        update_run_usage(&event);
        dismiss_pending();
        if (saw_delta_ && current_message_ != R_INVALID_ID) {
            // (an answer that was only its reaction line ends here)
            if (reaction_open_) {
                take_reaction(current_text_);
                Rlabel_set_text(current_message_, current_text_.c_str());
            }
            take_moves(current_text_);
            if (project_store_.ends == "moves") Rlabel_set_text(current_message_, current_text_.c_str());
            if (trimmed(current_text_).empty()) drop_streaming_answer();
            else if (auto note = turns::answer(thread_messages_, transcript_text_, current_text_); !note.empty()) {
                run_team_note_ = note;
                current_text_ = thread_messages_.back().text;
                Rlabel_set_text(current_message_, current_text_.c_str());
            }
            reveal_streaming_copy();
            current_message_ = R_INVALID_ID;
            current_text_.clear();
            saw_delta_ = false;
        }
        reaction_open_ = false;
        wear_answer_insignia();
        save_thread();
        run_changed_files_ = 0;
        finish_checkpoint(event.is_error ? "error" : "complete");
        finish_activity(event.is_error);
        // A failure is closed by its error and Retry instead.
        if (!event.is_error) {
            if (Rwidget_is_valid(live_files_)) Rwidget_destroy(live_files_);   // (its card lists them; a failure keeps them in sight)
            add_run_close();
            capture_thread_run_close();
            save_thread();
        } else {
            stored_run_close_.reset();
        }
        Rnode_graph_set_node_active(id("graph"), lead_node_, R_FALSE);
        set_node_role(id("graph"), lead_node_, Rwindow_get_content(window_), event.is_error ? R_COLOR_DANGER : R_COLOR_SUCCESS);
        Rnode_graph_set_node_badge(id("graph"), lead_node_, event.is_error ? "!" : "done");
        Rlabel_set_text(Rwidget_get_child(Rnode_graph_get_node_content(id("graph"), lead_node_), 0),
                        event.is_error ? "LEAD · ERROR" : "LEAD · COMPLETE");
        Rnode_graph_set_flow_visible(id("graph"), R_FALSE);
        for (const auto& [tool, node] : subagent_nodes_) Rnode_graph_set_node_active(id("graph"), node, R_FALSE);
        Rwidget_set_visibility(id("run.stop"), R_COLLAPSED);
        Rwidget_set_visibility(id("run.retry"), R_COLLAPSED);   // (a failure offers it in its card)
        update_queue();
        set_run_state(event.is_error ? "ERROR" : "COMPLETE");
        for (const auto& [tool, label] : subagent_status_) {
            if (Rwidget_is_valid(label) && std::string(Rlabel_get_text(label)) == "running") {
                Rlabel_set_text(label, event.is_error ? "failed" : "complete");
            }
        }
        update_graph_summary();
        last_run_failed_ = event.is_error;
        set_current_action(event.is_error ? "Run failed" : "Run complete");
        notify_run_finished(event.is_error);
        if (event.is_error) {
            Rwidget_set_enabled(id("harness"), R_TRUE);
            Rwidget_set_enabled(id("run.mode"), R_TRUE); Rwidget_set_enabled(id("model.select"), R_TRUE); Rwidget_set_enabled(id("effort.select"), R_TRUE);
            thread_run_error_ = event.text;
            turns::failure(thread_messages_, event.text);
            add_message("RUN ERROR", event.text);
            save_thread(); // keeps the failure with the chat
            // On Chat the card says it; elsewhere the status bar names the problem.
            set_status(active_view(id("center.tabs")) == 0 ? std::string() : run_trouble(event.text, harness_).title + " · open Chat to see what to do");
        } else if (run_mode_ == RunMode::Build) {
            set_status("");  // the composer strip says Reviewing knowledge; the bar waits for news with an action
            start_wiki_curator();
        } else {
            Rwidget_set_enabled(id("harness"), R_TRUE);
            Rwidget_set_enabled(id("run.mode"), R_TRUE); Rwidget_set_enabled(id("model.select"), R_TRUE); Rwidget_set_enabled(id("effort.select"), R_TRUE);
            set_status(run_mode_ == RunMode::Ask ? "Ask complete · no workspace changes" : "Review complete · no workspace changes");
        }
        break;
    }
    case EventKind::Error:
        if (!event.text.empty()) add_message("ERROR", std::string(harness_name()) + ": " + event.text);
        break;
    case EventKind::SubagentFinished:
        break;
    }
}

void App::start_wiki_curator() {
    if (transcript_text_.empty()) {
        Rwidget_set_enabled(id("harness"), R_TRUE);
        Rwidget_set_enabled(id("run.mode"), R_TRUE); Rwidget_set_enabled(id("model.select"), R_TRUE); Rwidget_set_enabled(id("effort.select"), R_TRUE);
        set_status("");   // (nothing to do about it: the status line speaks only with an action)
        return;
    }
    set_current_action("Reviewing knowledge");
    update_queue();
    try {
        workspace_.stage_run_episode(session_id_, run_title_, harness_name(), transcript_text_, "completed");
    } catch (const std::exception& error) {
        set_status(std::string("Run complete · memory staging failed: ") + error.what());
    }
    set_run_state("KNOWLEDGE REVIEW");
    wiki_output_.clear();
    auto prompt = std::string(
        "Review this completed lead-agent run and propose durable updates to the workspace wiki. "
        "Use the supplied existing notes. Return no edits when the run contains no settled knowledge worth keeping. "
        "Each edit must be a complete replacement Markdown file with a wiki-relative path (do not prefix it with wiki/). "
        "Also return a graph array of typed upsert_entity or relate operations with provenance and confidence; use an empty array when no graph change is needed. " + std::string(kKnowledgeRules) + " "
        "Also return title: a plain 2 to 5 word title for this conversation, in the user's language, with no quotes or final period. "
        "Do not write files yourself. Return only JSON with title, summary, edits, and graph.\n\nEXISTING WIKI FILES:\n");
    size_t wiki_budget = 40'000;
    for (const auto& note : notes_) {
        const auto path = std::filesystem::relative(note.path, workspace_.wiki_root()).generic_string();
        // A note with an unreviewed edit is shown as that edit, so this run builds on it.
        const std::string* content = &note.content;
        if (proposal_) {
            for (const auto& edit : proposal_->edits) {
                if (edit.path == path) content = &edit.after;
            }
        }
        const auto available = std::min(wiki_budget, content->size());
        prompt += "\n--- " + path + " ---\n" + content->substr(0, available) + "\n";
        wiki_budget -= available;
        if (wiki_budget == 0) break;
    }
    if (const auto accepted = knowledge_digest(workspace_.knowledge().entities()); !accepted.empty()) {
        prompt += "\nACCEPTED RECORDS (id | type | name; do not repeat them, link to them or correct them):\n" + accepted;
    }
    if (const auto staged = workspace_.knowledge().staged(); !staged.empty()) {
        prompt += "\nSTAGED GRAPH WRITES TO REVIEW AND DEDUPLICATE:\n";
        for (const auto& operation : staged) prompt += KnowledgeGraph::to_json(operation) + "\n";
    }
    auto transcript = transcript_text_;
    if (transcript.size() > 60'000) transcript = transcript.substr(transcript.size() - 60'000);
    prompt += "\nRUN TRANSCRIPT:\n" + transcript;
    const auto curator = std::find_if(agents_.begin(), agents_.end(), [](const auto& agent) {
        return agent.name == "wiki-curator";
    });
    if (curator != agents_.end()) prompt = agent_body(curator->content) + "\n\n" + prompt;

    RunOptions options;
    options.working_directory = workspace_.root();
    options.prompt = std::move(prompt);
    options.read_only = true;
    options.wiki_schema = true;
    options.harness = run_harness_;
    options.model = current_model();
    options.effort = current_effort();
    options.agent_file = workspace_.agents_root() / "wiki-curator.md";
    std::string error;
    if (!wiki_process_->start(options, error)) {
        Rwidget_set_enabled(id("harness"), R_TRUE);
        Rwidget_set_enabled(id("run.mode"), R_TRUE); Rwidget_set_enabled(id("model.select"), R_TRUE); Rwidget_set_enabled(id("effort.select"), R_TRUE);
        set_run_state("COMPLETE");
        set_current_action("Knowledge review unavailable");
        update_queue();
        set_status("Run complete · wiki curator could not start: " + error);
    }
}

void App::handle_wiki_event(const ClaudeEvent& event) {
    if (event.kind == EventKind::Error) {
        Rlabel_set_text(id("run.subtitle"), ("Wiki curator error · " + event.text).c_str());
        set_status("Wiki curator: " + event.text);
        return;
    }
    if (event.kind == EventKind::AssistantMessage) {
        wiki_output_ += event.text;
        return;
    }
    if (event.kind != EventKind::RunFinished) return;
    update_run_usage(&event, true);
    if (event.has_usage && !active_run_notification_id_.empty()) {
        try {
            notification_store_.update_body(active_run_notification_id_, run_title_ + "\n" + run_usage_summary());
            refresh_notifications();
        } catch (const std::exception& error) {
            set_status(std::string("Run receipt could not be updated · ") + error.what());
        }
    }
    Rwidget_set_enabled(id("harness"), R_TRUE);
    Rwidget_set_enabled(id("run.mode"), R_TRUE); Rwidget_set_enabled(id("model.select"), R_TRUE); Rwidget_set_enabled(id("effort.select"), R_TRUE);
    set_current_action(event.is_error ? "Knowledge review failed" : "Knowledge review complete");
    // The closing line now covers the knowledge review too: its time and its reported usage.
    update_run_close_figures();
    capture_thread_run_close();
    save_thread();
    update_queue();
    set_run_state(event.is_error ? "KNOWLEDGE ERROR" : "COMPLETE");
    if (event.is_error) {
        set_status("Run complete · knowledge review failed: " + event.text);
        return;
    }
    try {
        const auto payload = event.text.empty() ? wiki_output_ : event.text;
        const auto begin = payload.find('{');
        const auto end = payload.rfind('}');
        if (begin == std::string::npos || end == std::string::npos || end <= begin) {
            throw std::runtime_error("curator did not return a JSON object");
        }
        const auto data = nlohmann::json::parse(payload.substr(begin, end - begin + 1));
        apply_agent_title(data.value("title", ""));
        std::vector<std::pair<std::string, std::string>> edits;
        for (const auto& edit : data.at("edits")) edits.emplace_back(edit.at("path"), edit.at("content"));
        // Unreviewed edits from an earlier run stay in the proposal unless this run replaced the note.
        if (proposal_) {
            for (const auto& earlier : proposal_->edits) {
                const bool replaced = std::any_of(edits.begin(), edits.end(), [&](const auto& edit) { return edit.first == earlier.path; });
                if (!replaced) edits.emplace_back(earlier.path, earlier.after);
            }
        }
        std::map<std::string, GraphOperation> unique_operations;
        int skipped_operations = 0;
        if (data.contains("graph")) {
            for (const auto& item : data["graph"]) {
                // One malformed operation (for example an id with a path in it) drops only itself;
                // the rest of the review still reaches the user.
                try {
                    auto operation = KnowledgeGraph::from_json(item.dump());
                    KnowledgeGraph::validate(operation);
                    // Where it was learned is a fact, not the reviewer's to word: this run. Its chat opens from the record.
                    if (!session_id_.empty() && operation.source != "run:" + session_id_) {
                        if (!operation.source.empty()) operation.properties["evidence"] = operation.source;
                        operation.source = "run:" + session_id_;
                    }
                    unique_operations[operation.id] = std::move(operation);
                } catch (const std::exception&) {
                    ++skipped_operations;
                }
            }
        }
        for (const auto& operation : workspace_.knowledge().staged()) unique_operations[operation.id] = operation;
        std::vector<GraphOperation> graph;
        const auto accepted = workspace_.knowledge().entities();
        for (const auto& [id, operation] : unique_operations) {
            // A link to a record that does not exist would make the whole review impossible to accept.
            const auto known = [&](const std::string& end) {
                return unique_operations.count(end) > 0 || std::any_of(accepted.begin(), accepted.end(), [&](const auto& record) { return record.id == end; });
            };
            if (operation.kind == GraphOpKind::Relate && (!known(operation.source_id) || !known(operation.target_id))) {
                ++skipped_operations;
                continue;
            }
            graph.push_back(operation);
        }
        if (edits.empty() && graph.empty()) {
            refresh_proposal_bar();
            set_status("");   // (nothing to propose, so nothing to say)
            return;
        }
        proposal_ = workspace_.validate_proposal(data.value("summary", "Suggested wiki updates"), edits, graph);
        refresh_proposal_bar();
        update_run_close_actions();
        capture_thread_run_close();
        save_thread();
        refresh_knowledge_empty();
        update_queue();
        set_status(skipped_operations > 0
            ? "Knowledge review ready · " + counted(static_cast<size_t>(skipped_operations), "invalid graph operation") + " left out · open it"
            : "Knowledge review ready · open it", "proposal.open");
        notify_event("Stellar · Knowledge review ready", proposal_->summary, false, "knowledge", "proposal");
    } catch (const std::exception& error) {
        set_status(std::string("Run complete · invalid knowledge proposal: ") + error.what());
    }
}

// The time of an empty page's scene, from when the page came on screen.
SceneView App::scene_view(Rid widget) {
    SceneView view;
    view.still = Raccessibility_get_reduce_motion() != 0;
    auto& scene = scenes_[widget];
    // Not drawn for a while: the page was away, and its scene starts over; unless it was only resting.
    const auto now = std::chrono::steady_clock::now();
    if (now - scene.seen > std::chrono::milliseconds(400) && !scene.rested) scene.since = scene_clock_;
    scene.seen = now;
    scene.rested = scene_speed_ < 0.3;
    scene_painted_ = true;
    view.time = static_cast<float>(scene_clock_ - scene.since);
    view.lean_x = scene_lean_x_;
    view.lean_y = scene_lean_y_;
    float alpha = 1.0f;
    Rtheme_get_color(R_COLOR_WINDOW, &view.ground[0], &view.ground[1], &view.ground[2], &alpha);
    return view;
}

// Once a frame. Scenes run while someone is there: they slow to a rest 45 seconds after the pointer
// last moved, or when the window is left, and take up again where they were.
void App::advance_scenes() {
    const auto now = std::chrono::steady_clock::now();
    const double elapsed = std::min(0.05, std::chrono::duration<double>(now - std::exchange(scene_tick_, now)).count());
    float x = 0.0f, y = 0.0f, wx, wy, w, h;
    Rwindow_get_mouse_position(window_, &x, &y);
    const bool moved = std::abs(x - scene_mouse_x_) + std::abs(y - scene_mouse_y_) > 0.5f;
    if (moved) scene_awake_ = now;
    scene_mouse_x_ = x;
    scene_mouse_y_ = y;
    const bool painted = std::exchange(scene_painted_, false);
    // A scene takes the room its page can spare: the words under it always show.
    tick_tab_icons();
    tick_card_veil();
    // An empty chat is laid out for its room: another room (a pane opened, the window resized), another layout.
    if (Rwidget_is_valid(chat_empty_) && !chat_empty_automata_) {
        float cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
        Rwidget_get_rect(id("transcript.scroll"), &cx, &cy, &cw, &ch);
        if (cw > 8.0f && (std::abs(cw - chat_empty_room_[0]) > 2.0f || std::abs(ch - chat_empty_room_[1]) > 2.0f)) {
            chat_empty_room_[0] = cw;
            chat_empty_room_[1] = ch;
            refresh_chat_empty();
        }
    }
    if (painted) for (const char* kind : {"files", "runs", "worktrees", "mission", "knowledge", "notes", "remote", "review", "proposal", "compare", "versus", "nochange"}) {
        const auto sign = id((std::string("sign.") + kind).c_str());
        float px, py, pw = 0.0f, ph = 0.0f, sx, sy, sw = 0.0f, sh = 0.0f;
        Rwidget_get_rect(sign, &sx, &sy, &sw, &sh);
        Rwidget_get_rect(Rwidget_get_parent(sign), &px, &py, &pw, &ph);
        if (sh < 1.0f || ph < 1.0f) continue;
        const float tall = std::round(std::clamp(std::min(ph * 0.44f, pw * 0.5f), 96.0f, 264.0f));
        if (std::abs(tall - sh) > 1.5f) Rwidget_set_size(sign, std::round(tall * 500.0f / 264.0f), tall);
    }
    if (Raccessibility_get_reduce_motion()) return;
    // A project being drafted or made is watched without touching anything.
    const bool watched = (project_store_.state == "making" && project_store_.known() && !project_store_.entered) || (new_project_.working && captain_open() && captain_view_ == CaptainView::Drawing);
    const bool awake = Rwindow_is_active(window_) && (watched || now - scene_awake_ < std::chrono::seconds(45));
    scene_speed_ += ((awake ? 1.0 : 0.0) - scene_speed_) * (1.0 - std::exp(-elapsed * 2.5));
    Rwidget_get_rect(Rwindow_get_content(window_), &wx, &wy, &w, &h);
    if (w > 1.0f && h > 1.0f) {
        const float follow = static_cast<float>(1.0 - std::exp(-elapsed * 3.5));
        scene_lean_x_ += (std::clamp(x / w * 2.0f - 1.0f, -1.0f, 1.0f) - scene_lean_x_) * follow;
        scene_lean_y_ += (std::clamp(y / h * 2.0f - 1.0f, -1.0f, 1.0f) - scene_lean_y_) * follow;
    }
    scene_clock_ += elapsed * scene_speed_;
    if ((painted && scene_speed_ > 0.01) || (awake && scene_speed_ < 0.5)) Rwindow_request_redraw(window_);
}

void App::pump() {
    sync_endurance_label_scale();
    advance_flight_plan();
    refresh_files_tools();
    platform::run_deferred_accessibility_actions();
    pump_remote();
    pump_automata();
    pump_terminal();
    pump_update();
    // Resizing the window can fold or unfold the tab strip.
    // Rebuilding the strip waits for a tab being dragged, unless the tabs themselves changed.
    if (workspace_drag_.moving && workspace_drag_.tabs != session_.tabs().size()) workspace_drag_ = {};
    if (!workspace_drag_.moving && (workspace_tabs_dirty_ || workspace_tab_layout() != workspace_tab_layout_)) refresh_workspace_tabs();
    if (pending_image_removal_ >= 0) {
        const int packed = std::exchange(pending_image_removal_, -1);
        remove_image(packed % 2 == 1, packed / 2);
    }
    refresh_image_attachment(false);
    refresh_image_attachment(true);
    refresh_paste_strip(false);
    refresh_paste_strip(true);
    refresh_send_button(false);
    refresh_send_button(true);
    refresh_composers();
    refresh_chat_rail();
    refresh_hover_actions();
    refresh_narrow_window();
    refresh_fit_rows();
    refresh_columns();
    note_typing_focus();
    refresh_code_tools();
    settle_place();
    // Endurance lays two places out along the long side of the room: beside each other in a wide
    // window, one above the other in a tall one (with a margin, so a square-ish room does not flip back and forth).
    {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        Rwidget_get_rect(id("encore.grid"), &x, &y, &w, &h);
        if (w > 0.0f && h > 0.0f) {
            const bool portrait = encore_portrait_ ? h > w * 0.9f : h > w * 1.1f;
            if (portrait != encore_portrait_) {
                encore_portrait_ = portrait;
                if (encore_.on || encore_dragging_) encore_layout();
            }
        }
    }
    note_quote_selection();
    refresh_selection_bar();
    refresh_code_selection_bar();
    refresh_review_head();
    refresh_review_bar();
    refresh_watch();
    refresh_code_origins();
    pump_captain();
    pump_agent_maker();
    pump_solo();
    pump_live();
    pump_project();
    pump_voice();
    pump_browse();
    pump_notes();
    pump_universe();
    fit_markdown_preview();
    advance_scenes();
    if (!pending_quote_.first.empty() && encore_switch_.stage == 0) {
        quote_text(pending_quote_.first, pending_quote_.second, "New chat · it quotes the selected words");
        pending_quote_ = {};
    }
    if (catalog_dirty_) refresh_catalog_lists();
    finish_composer_index(false);
    pump_threads();
    update_agent_save_state();
    refresh_agents_header();
    auto lead_events = lead_process_->drain();
    for (const auto& event : lead_events) {
        run_events_.push_back(event);
        record_run_step(event, active_checkpoint_id_, run_tools_);
        follow_hands(event);
        handle_lead_event(event);
    }
    pump_detached_runs();
    pump_encore();
    advance_pane(browse_grow_);
    advance_pane(watch_grow_);
    advance_pane(ghosts_grow_);
    refresh_stage();
    refresh_sprites();
    refresh_music();
    refresh_room();
    pump_studio();
    pump_studio_jobs();
    fit_studio();
    pump_direction();
    refresh_question();
    tick_live_steps();
    offer_first_space();
    know_folder();
    fold_places();
    update_note_actions();
    pump_insignia();
    update_take();
    pump_light();
    auto wiki_events = wiki_process_->drain();
    for (const auto& event : wiki_events) handle_wiki_event(event);
    pump_endurance();
    pump_compare();
    maybe_start_queued();
    pump_update_restart();
    // A harness process reports its last event before it exits, so the chat row can still read
    // "running" when the final state is set. Refresh once more when the processes have stopped.
    const bool busy = lead_process_->running() || wiki_process_->running();
    if (busy != threads_busy_) {
        threads_busy_ = busy;
        refresh_threads();
    }
    // Entering and leaving a task happen in several places, and its actions wait for the run to
    // stop; the header follows both from here.
    if (mission_chrome_state_ != active_mission_id_ + (busy ? "+" : "-") + run_title_) refresh_mission_chrome();
    update_reading_column();
    apply_pinch();
    fit_tesseract_composer();
    // Opening the step inspector, folding a sidebar, or resizing changes the workflow canvas's
    // width. The graph does not move: its left edge is held (the view is kept by its centre, so the
    // centre follows half the change), the drawer only covers the right. Once the width settles, a
    // clicked step left under the drawer glides out just enough to be seen. Fit stays a button.
    if (active_view(id("center.tabs")) == 2) {
        const auto graph = id("endurance.graph");
        float gx = 0.0f, gy = 0.0f, gw = 0.0f, gh = 0.0f;
        Rwidget_get_rect(graph, &gx, &gy, &gw, &gh);
        const auto now = std::chrono::steady_clock::now();
        if (gw > 0.0f && std::abs(gw - endurance_graph_width_) > 1.0f) {
            const bool first = endurance_graph_width_ == 0.0f;
            // (built while hidden, the graph is framed again once it has its real size)
            if (first) fit_endurance_graph();
            if (!first) {
                float cx = 0.0f, cy = 0.0f, zoom = 1.0f;
                Rnode_graph_get_view(graph, &cx, &cy, &zoom);
                if (zoom > 0.0f) Rnode_graph_set_view(graph, cx + (gw - endurance_graph_width_) / (2.0f * zoom), cy, zoom);
                endurance_graph_refit_at_ = now + std::chrono::milliseconds(120);
            }
            endurance_graph_width_ = gw;
        }
        if (endurance_graph_refit_at_ != std::chrono::steady_clock::time_point{} && now >= endurance_graph_refit_at_) {
            endurance_graph_refit_at_ = {};
            float cx = 0.0f, cy = 0.0f, zoom = 1.0f, x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
            Rnode_graph_get_view(graph, &cx, &cy, &zoom);
            if (endurance_focus_node_ >= 0 && zoom > 0.0f) {
                Rnode_graph_get_node_position(graph, endurance_focus_node_, &x, &y);
                Rnode_graph_get_node_size(graph, endurance_focus_node_, &w, &h);
                const float right_edge = cx + (gw / 2.0f - 24.0f) / zoom;
                const float left_edge = cx - (gw / 2.0f - 24.0f) / zoom;
                float shift = 0.0f;
                if (x + w > right_edge) shift = x + w - right_edge;
                else if (x < left_edge) shift = x - left_edge;
                if (std::abs(shift) > 0.5f) {
                    endurance_glide_from_ = cx;
                    endurance_glide_to_ = cx + shift;
                    endurance_glide_start_ = Raccessibility_get_reduce_motion() ? now - std::chrono::seconds(1) : now;
                }
            }
        }
        if (endurance_glide_start_ != std::chrono::steady_clock::time_point{}) {
            const float t = std::min(1.0f, std::chrono::duration<float>(now - endurance_glide_start_).count() / 0.22f);
            const float eased = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
            float cx = 0.0f, cy = 0.0f, zoom = 1.0f;
            Rnode_graph_get_view(graph, &cx, &cy, &zoom);
            Rnode_graph_set_view(graph, endurance_glide_from_ + (endurance_glide_to_ - endurance_glide_from_) * eased, cy, zoom);
            if (t >= 1.0f) endurance_glide_start_ = {};
            else Rwindow_request_redraw(window_);
        }
    }
    sync_accessibility();
    pump_file_tree();
    pump_file_actions();
    sync_composer_draft();
    pump_code_image();
    clamp_side_panes();
    tend_answer_copies();
    if (Rwidget_is_valid(copied_image_) && std::chrono::steady_clock::now() >= copied_until_) {
        if (Rtexture_is_valid(copy_icon_)) Rimage_set_texture(copied_image_, copy_icon_);
        Rwidget_set_tooltip(Rwidget_get_parent(copied_image_), "Copy this answer");
        copied_image_ = R_INVALID_ID;
    }
    // The Review → Knowledge tab follows the pending proposal. A cheap key detects changes.
    const auto proposal_key = proposal_ ? proposal_->summary + "#" + std::to_string(proposal_->edits.size()) + "#" +
        std::to_string(proposal_->graph.size()) : std::string();
    if (proposal_key != rendered_proposal_key_) {
        rendered_proposal_key_ = proposal_key;
        render_proposal();
        save_pending_wiki_edits();
    }
    // Accept and Discard only exist while there is a proposal to act on.
    const auto proposal_actions = proposal_ ? R_VISIBLE : R_COLLAPSED;
    if (Rwidget_get_visibility(id("proposal.actions")) != proposal_actions) Rwidget_set_visibility(id("proposal.actions"), proposal_actions);
}

// The Design canvas's prompt is the dock at the foot of its canvas (DESIGN.md, Canvas pages), the
// same place as the brief on a mission's flight plan. Fit frames the design above it.
void App::fit_tesseract_composer() {
    if (active_view(id("center.tabs")) != 5) return;
    const auto shell = id("tesseract.composer.shell");
    const float height = place_canvas_dock(shell, tesseract_dock_place_);
    tesseract_.set_reserved_bottom(Rwidget_get_visibility(shell) == R_VISIBLE && height > 0.0f ? height + 16.0f : 0.0f);
}

namespace {
// A folder as a person writes it: "~/Sources/raven".
std::string tilde_path(const std::filesystem::path& path) {
    auto text = path.string();
    if (const char* home = std::getenv("HOME"); home && *home && text.rfind(home, 0) == 0) text = "~" + text.substr(std::string(home).size());
    return text;
}
std::string change_size(const WorktreeStats& stats) {
    return std::to_string(stats.files) + (stats.files == 1 ? " file" : " files") + " · +" + std::to_string(stats.added) + " −" + std::to_string(stats.removed);
}
} // namespace

// A confirmation whose buttons name the action. Raven's message box only offers Yes/No with Yes as
// the accent button, even for deletions. Destructive actions use the theme's danger colour and
// start with focus on Cancel, so Enter alone never destroys anything; Escape always cancels.
bool App::confirm(const std::string& title, const std::string& text, const std::string& action, bool destructive,
                  const std::string& subject, const std::string& facts) {
    const auto box = Rwidget_create(R_WIDGET_VBOX);
    Rpanel_set_spacing(box, 12);
    Rwidget_set_size(box, 440.0f, -1.0f);
    const auto heading = Rwidget_add_child(box, Rlabel_create(title.c_str()));
    Rlabel_set_text_size(heading, 18);
    if (!subject.empty() || !facts.empty()) {
        // What it is done to, apart from what happens: a long title is cut here and never fills the box.
        const auto card = Rwidget_add_child(box, Rwidget_create(R_WIDGET_BORDER));
        Rwidget_set_color_role(card, R_COLOR_PANEL, R_COLOR_INPUT, 1.0f);
        Rborder_set_outline_role(card, 1, R_COLOR_CONTROL_BORDER, 0.6f);
        Rborder_set_corner_radius(card, 10, 10, 10, 10);
        Rslot_set_halign(card, R_HALIGN_FILL);
        const auto lines = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(lines, 6);
        Rslot_set_padding(lines, 12, 10, 12, 10);
        if (!subject.empty()) {
            std::string cut = subject;
            for (auto at = cut.find('`'); at != std::string::npos; at = cut.find('`', at)) cut.erase(at, 1);
            if (cut.size() > 132) {
                auto end = cut.find_last_of(" ;,", 132);
                if (end == std::string::npos || end < 80) end = 132;
                while (end > 0 && (static_cast<unsigned char>(cut[end]) & 0xC0) == 0x80) --end;
                cut = cut.substr(0, end) + "…";
            }
            const auto name = Rwidget_add_child(lines, Rlabel_create(cut.c_str()));
            Rlabel_set_wrap(name, R_TRUE);
            if (cut.size() != subject.size()) Rwidget_set_tooltip(name, subject.c_str());
        }
        if (!facts.empty()) {
            const auto size = Rwidget_add_child(lines, Rlabel_create(facts.c_str()));
            Rlabel_set_text_size(size, 12);
            Rlabel_set_ellipsis(size, R_TRUE);
            Rwidget_set_color_role(size, R_COLOR_TEXT, R_COLOR_TEXT_PLACEHOLDER, 1.0f);
        }
    }
    const auto body = Rwidget_add_child(box, Rlabel_create(text.c_str()));
    Rlabel_set_wrap(body, R_TRUE);
    Rwidget_set_opacity(body, 0.82f);
    const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(row, 8);
    Rslot_set_halign(row, R_HALIGN_RIGHT);
    Rslot_set_padding(row, 0, 4, 0, 0);
    const auto cancel = Rwidget_add_child(row, controls::button("Cancel", controls::Button::Flat));
    const auto proceed = Rwidget_add_child(row, controls::button(action.c_str(), destructive ? controls::Button::Destroy : controls::Button::Primary));
    Rwidget_set_min_size(cancel, 84.0f, -1.0f);
    Rwidget_set_min_size(proceed, 84.0f, -1.0f);
    Rbutton_set_clicked_callback(cancel, [](Rid button, void*) { Rdialog_close(button, 0); }, nullptr);
    Rbutton_set_clicked_callback(proceed, [](Rid button, void*) { Rdialog_close(button, 1); }, nullptr);
    // Keys reach the dialog's root: Enter confirms a safe action and cancels a destructive one.
    Rwidget_set_event_callback(box, [](Rid widget, const REvent* event, void* user_data) -> int {
        if (event->type != R_EVENT_KEY_DOWN || (event->key != R_KEY_ENTER && event->key != R_KEY_KP_ENTER)) return R_FALSE;
        Rdialog_close(widget, user_data ? 0 : 1);
        return R_TRUE;
    }, destructive ? reinterpret_cast<void*>(1) : nullptr);
    // It stands on the veil, as every card over the page does (DESIGN.md).
    confirming_ = true;
    controls::scrim_without_tint(true);
    Rwidget_set_visibility(id("card.scrim"), R_VISIBLE);
    const bool said_yes = Rdialog_run(window_, box) == 1;
    confirming_ = false;
    controls::scrim_without_tint(false);
    tick_card_veil();
    return said_yes;
}

// Routes a trackpad pinch to the canvas on screen: Tesseract and Memory Universe zoom around the
// fingers, the workflow graph around its centre.
void App::apply_pinch() {
    const auto pinch = platform::take_pinch();
    if (std::abs(pinch.factor - 1.0f) < 0.001f) return;
    const float scale = std::max(Rwindow_get_scale(window_), 0.01f);
    const float px = pinch.x / scale, py = pinch.y / scale;
    const auto local = [&](Rid widget, float& x, float& y) {
        float wx = 0.0f, wy = 0.0f, ww = 0.0f, wh = 0.0f;
        Rwidget_get_rect(widget, &wx, &wy, &ww, &wh);
        x = px - wx;
        y = py - wy;
    };
    const int center = active_view(id("center.tabs"));
    float x = 0.0f, y = 0.0f;
    if (center == 5) {
        local(id("tesseract.canvas"), x, y);
        tesseract_.pinch(x, y, pinch.factor);
        Rwidget_invalidate(id("tesseract.canvas"));
    } else if (center == 3 && active_view(id("more.tabs")) == 2) {
        local(id("memory.canvas"), x, y);
        memory_.pinch(x, y, pinch.factor);
        Rwidget_invalidate(id("memory.canvas"));
    } else if (center == 2) {
        float cx = 0.0f, cy = 0.0f, zoom = 1.0f;
        Rnode_graph_get_view(id("endurance.graph"), &cx, &cy, &zoom);
        Rnode_graph_set_view(id("endurance.graph"), cx, cy, std::clamp(zoom * pinch.factor, 0.3f, 2.5f));
    }
}

// Raven exposes every child of a Switcher and everything under an overlay to screen readers. Only
// the page on screen is exposed: inactive pages are hidden, and the workspace is hidden while the
// opening or the world gallery covers it.
void App::sync_accessibility() {
    // Runs every frame; only update the tree when a page or cover actually changed, so screen
    // readers are not sent a stream of identical changes.
    std::string key;
    for (const char* name : {"left.tabs", "center.tabs", "more.tabs", "right.tabs"}) key += std::to_string(Rswitcher_get_index(id(name))) + ",";
    key += splash_.active() ? "s" : "-";
    key += Rwidget_get_visibility(id("theme.gallery")) == R_VISIBLE ? "g" : "-";
    if (key == accessibility_key_) return;
    accessibility_key_ = key;
    for (const char* name : {"left.tabs", "center.tabs", "more.tabs", "right.tabs"}) {
        const auto switcher = id(name);
        if (!Rwidget_is_valid(switcher)) continue;
        const int active = Rswitcher_get_index(switcher);
        const int count = Rwidget_get_child_count(switcher);
        for (int index = 0; index < count; ++index) Rwidget_set_accessible_hidden(Rwidget_get_child(switcher, index), index != active);
    }
    const bool covered = splash_.active() || Rwidget_get_visibility(id("theme.gallery")) == R_VISIBLE;
    Rwidget_set_accessible_hidden(id("app.shell"), covered);
}

// Window chrome and shortcut notation follow the host: macOS puts the close, minimize and zoom
// buttons on the left as round colored buttons and writes shortcuts with symbols (⇧⌘P); Windows
// keeps minimize, maximize and close on the right and writes Ctrl+Shift+P. Linux is Wayland first:
// the compositor tiles, maximizes and minimizes, so the header keeps only Close.
void App::apply_platform_conventions() {
#ifdef __APPLE__
    Rheader_bar_set_button_side(id("app.header"), R_HALIGN_LEFT);
    Rwidget_set_visibility(id("shortcut.platform.note"), R_COLLAPSED);
    Rlabel_set_text(id("shortcut.rebind.hint"), "Select an action, then Rebind. ⌘ or ⌥ is required.");
#else
    Rheader_bar_set_button_side(id("app.header"), R_HALIGN_RIGHT);
#endif
#if defined(__linux__) || defined(__FreeBSD__)
    Rheader_bar_set_buttons(id("app.header"), R_HEADER_CLOSE);
#endif
    // Tooltips and shortcut labels in the layout are written the portable way.
    std::vector<Rid> pending{Rwindow_get_content(window_)};
    while (!pending.empty()) {
        const auto widget = pending.back();
        pending.pop_back();
        if (!Rwidget_is_valid(widget)) continue;
        if (const char* tooltip = Rwidget_get_tooltip(widget); tooltip && *tooltip) {
            const auto native = native_shortcut_text(tooltip);
            if (native != tooltip) Rwidget_set_tooltip(widget, native.c_str());
        }
        if (Rwidget_get_type(widget) == R_WIDGET_LABEL) {
            if (const char* text = Rlabel_get_text(widget); text && *text) {
                const auto native = native_shortcut_text(text);
                if (native != text) Rlabel_set_text(widget, native.c_str());
            }
        }
        for (int i = 0; i < Rwidget_get_child_count(widget); ++i) pending.push_back(Rwidget_get_child(widget, i));
    }
}

// The dividers beside the navigation and the right panel. Raven's splitter would resize past the
// panels' limits and clamp_side_panes() would pull them back a frame later, so the drag visibly
// shook at the limit. The app takes the drag over and applies the limits on the same event.
bool App::drag_panes(const REvent* event) {
    const auto left = id("left.sidebar");
    const auto center = id("center.workspace");
    const auto right = id("right.sidebar");
    const auto rect = [](Rid pane, float& x, float& w) {
        float y = 0.0f, h = 0.0f;
        x = w = 0.0f;
        if (Rwidget_is_valid(pane) && Rwidget_get_visibility(pane) == R_VISIBLE) Rwidget_get_rect(pane, &x, &y, &w, &h);
    };
    float lx, lw, cx, cw, rx, rw;
    rect(left, lx, lw);
    rect(center, cx, cw);
    rect(right, rx, rw);
    if (event->type == R_EVENT_MOUSE_DOWN && event->button == R_MOUSE_LEFT && cw > 0.0f) {
        int which = 0;
        if (lw > 0.0f && std::abs(event->x - (lx + lw + 1.5f)) <= 4.0f) which = 1;
        else if (rw > 0.0f && std::abs(event->x - (rx - 1.5f)) <= 4.0f) which = 2;
        if (which == 0) return false;
        // Only on the divider itself: above it a workspace tab may cross its line, below it lies the
        // status bar, and a panel or a menu may float over it. Those presses are theirs.
        const auto splitter = id("workspace.splitter");
        float sx = 0.0f, sy = 0.0f, sw = 0.0f, sh = 0.0f;
        Rwidget_get_rect(splitter, &sx, &sy, &sw, &sh);
        if (event->y < sy || event->y >= sy + sh || Rwindow_has_popup(window_)) return false;
        const auto under = Rwindow_get_hovered_widget(window_);
        auto at = under;
        while (Rwidget_is_valid(at) && at != splitter) at = Rwidget_get_parent(at);
        if (Rwidget_is_valid(under) && at != splitter) return false;
        pane_drag_ = which;
        pane_drag_x_ = event->x;
        pane_drag_left_ = lw;
        pane_drag_center_ = cw;
        pane_drag_right_ = rw;
        return true;
    }
    if (pane_drag_ == 0) return false;
    if (event->type == R_EVENT_MOUSE_MOVE) {
        const float total = pane_drag_left_ + pane_drag_center_ + pane_drag_right_;
        const float dx = event->x - pane_drag_x_;
        float l = pane_drag_left_, r = pane_drag_right_;
        if (pane_drag_ == 1) l = std::clamp(pane_drag_left_ + dx, 240.0f, std::min(310.0f, total - r - 420.0f));
        else r = std::clamp(pane_drag_right_ - dx, 300.0f, std::min(picture_pane_wide_ ? 700.0f : 380.0f, total - l - 420.0f));   // (wider while it shows a picture)
        if (l > 0.0f) Rslot_set_fill(left, l);
        if (r > 0.0f) Rslot_set_fill(right, r);
        Rslot_set_fill(center, total - l - r);
        Rwidget_set_cursor(Rwindow_get_content(window_), R_CURSOR_RESIZE_H);
        return true;
    }
    if (event->type == R_EVENT_MOUSE_UP) {
        pane_drag_ = 0;
        Rwidget_set_cursor(Rwindow_get_content(window_), R_CURSOR_ARROW);
        return true;
    }
    return false;
}

// Raven's splitter ignores MaxWidth while dragging and grows every pane with the window, so the
// sidebars could be dragged across most of the window. Each frame they are held to their range
// (navigation 240–310px, the right panel 300–380px) and the center takes the rest.
void App::clamp_side_panes() {
    const auto left = id("left.sidebar");
    const auto center = id("center.workspace");
    const auto right = id("right.sidebar");
    const auto width = [](Rid pane) {
        if (!Rwidget_is_valid(pane) || Rwidget_get_visibility(pane) != R_VISIBLE) return -1.0f;   // (0 is shown, and lost)
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        Rwidget_get_rect(pane, &x, &y, &w, &h);
        return w;
    };
    const float lw = width(left), cw = width(center), rw = width(right);
    if (cw <= 0.0f) return;
    const float l = lw >= 0.0f ? std::clamp(lw, 240.0f, 310.0f) : 0.0f;
    const float r = rw >= 0.0f ? std::clamp(rw, 300.0f, picture_pane_wide_ ? 700.0f : 380.0f) : 0.0f;
    if (std::abs(l - std::max(0.0f, lw)) < 1.0f && std::abs(r - std::max(0.0f, rw)) < 1.0f) return;
    const float c = std::max(420.0f, std::max(0.0f, lw) + cw + std::max(0.0f, rw) - l - r);
    if (l > 0.0f) Rslot_set_fill(left, l);
    if (r > 0.0f) Rslot_set_fill(right, r);
    Rslot_set_fill(center, c);
}

// The Files explorer: a tree of the workspace like a code editor's, folders first, loaded lazily.
// A folder gets a placeholder child so it shows its arrow; its entries are read the first time it
// opens. Expanded folders are remembered by path, so rebuilding after files change keeps the shape.
void App::rebuild_file_tree() {
    const auto tree = id("workspace.files");
    if (!Rwidget_is_valid(tree)) return;
    for (const auto& node : file_tree_nodes_) {
        if (!node.directory || !Rtree_item_is_valid(node.item)) continue;
        if (Rtree_item_is_expanded(node.item)) file_tree_expanded_.insert(node.path);
        else file_tree_expanded_.erase(node.path);
    }
    file_tree_building_ = true;
    Rtree_view_clear_items(tree);
    file_tree_nodes_.clear();
    fill_file_tree(R_INVALID_ID, workspace_.root());
    for (const auto& node : file_tree_nodes_) {
        if (!node.directory && node.path == current_code_path_) {
            Rtree_view_set_selected_item(tree, node.item);
            break;
        }
    }
    file_tree_building_ = false;
}

void App::fill_file_tree(Rid parent, const std::filesystem::path& folder) {
    const auto tree = id("workspace.files");
    for (const auto& entry : list_file_tree(folder)) {
        const auto item = Rtree_view_add_item(tree, parent, entry.path.filename().string().c_str());
        const auto index = file_tree_nodes_.size();
        file_tree_nodes_.push_back({item, entry.path, entry.directory, false});
        tree_dots_dirty_ = true;
        Rtree_item_set_user_handle(item, reinterpret_cast<void*>(static_cast<intptr_t>(index + 1)));
        const auto icon = file_type_icon(entry.path, entry.directory);
        if (Rtexture_is_valid(icon)) Rtree_item_set_icon(item, icon, 0.0f, 0.0f, 1.0f, 1.0f);
        if (!entry.directory) continue;
        if (file_tree_expanded_.count(entry.path)) {
            load_file_tree_folder(index);
            Rtree_item_set_expanded(item, R_TRUE);
        } else {
            Rtree_view_add_item(tree, item, "");
        }
    }
}

void App::load_file_tree_folder(size_t node) {
    if (node >= file_tree_nodes_.size() || file_tree_nodes_[node].loaded) return;
    file_tree_nodes_[node].loaded = true;
    const auto item = file_tree_nodes_[node].item;
    const auto folder = file_tree_nodes_[node].path;
    while (Rtree_item_get_child_count(item) > 0) Rtree_item_destroy(Rtree_item_get_child(item, 0));
    const bool building = file_tree_building_;
    file_tree_building_ = true;
    fill_file_tree(item, folder);
    file_tree_building_ = building;
}

// The arrow opens a folder without telling the app, so folders that opened since the last frame
// are read here. Only runs while Files is on screen.
void App::pump_file_tree() {
    if (active_view(id("center.tabs")) != 1) return;
    for (size_t i = 0; i < file_tree_nodes_.size(); ++i) {
        const auto& node = file_tree_nodes_[i];
        if (node.directory && !node.loaded && Rtree_item_is_valid(node.item) && Rtree_item_is_expanded(node.item)) {
            load_file_tree_folder(i);
        }
    }
}

// One click on a file opens it; one click on a folder opens or closes it.
void App::file_tree_selected(Rid tree, Rid item, void* user) {
    (void)tree;
    auto& app = *static_cast<App*>(user);
    if (app.file_tree_building_ || !Rtree_item_is_valid(item)) return;
    // A right click selects the entry for its menu; it does not open it (file_tree_key).
    if (app.file_tree_right_press_ || Rwindow_is_mouse_button_down(app.window_, R_MOUSE_RIGHT)) return;
    // Ctrl or Shift and a click add to what is chosen; they open nothing.
    if (app.file_tree_marking_) return;
    const auto index = static_cast<size_t>(reinterpret_cast<intptr_t>(Rtree_item_get_user_handle(item)));
    if (index == 0 || index > app.file_tree_nodes_.size()) return;
    // The press that chose it may begin a drag: it opens on the release (file_tree_key).
    if (Rwindow_is_mouse_button_down(app.window_, R_MOUSE_LEFT)) { app.file_tree_pressed_ = index; return; }
    app.open_file_tree_node(index);
}

// `index` counts from 1, as the items' handles do.
void App::open_file_tree_node(size_t index) {
    if (index == 0 || index > file_tree_nodes_.size()) return;
    const auto node = file_tree_nodes_[index - 1];
    if (node.directory) {
        load_file_tree_folder(index - 1);
        Rtree_item_set_expanded(node.item, !Rtree_item_is_expanded(node.item));
        return;
    }
    open_code_file(node.path);
}

void App::update_workflow_canvas_colors() {
    for (const char* name : {"endurance.graph", "graph"}) {
        const auto graph = id(name);
        if (!Rwidget_is_valid(graph)) continue;
        const auto palette = canvas_palette(graph, canvas_uses_glass(graph));
        Rwidget_set_color(graph, R_COLOR_INPUT, palette.ground[0], palette.ground[1], palette.ground[2], palette.ground[3]);
        Rwidget_set_color(graph, R_COLOR_POPUP, palette.card[0], palette.card[1], palette.card[2], palette.card[3]);
        Rwidget_set_color(graph, R_COLOR_POPUP_BORDER, palette.card_border[0], palette.card_border[1], palette.card_border[2],
                          palette.card_border[3]);
    }
}

// Folder and file glyphs are drawn in the theme's text colour, the folder a little stronger: the
// tree is something to read, so it keeps the accent for what acts. Called again on a theme change.
void App::update_file_tree_icons() {
    const auto content = Rwindow_get_content(window_);
    float text[4] = {0.9f, 0.9f, 0.9f, 1.0f};
    if (Rwidget_is_valid(content)) {
        Rwidget_get_color(content, R_COLOR_TEXT, &text[0], &text[1], &text[2], &text[3]);
    }
    constexpr int size = 40;
    const auto folder = file_tree_icon(FileTreeIcon::Folder, size, text[0], text[1], text[2], 0.72f);
    const auto file = file_tree_icon(FileTreeIcon::File, size, text[0], text[1], text[2], 0.62f);
    if (Rtexture_is_valid(folder_icon_)) Rtexture_update(folder_icon_, folder.data(), size, size);
    else folder_icon_ = Rtexture_create_from_pixels(folder.data(), size, size);
    if (Rtexture_is_valid(file_icon_)) Rtexture_update(file_icon_, file.data(), size, size);
    else file_icon_ = Rtexture_create_from_pixels(file.data(), size, size);
}

// Centers the transcript, queue bar and composer in the 860px reading column. A filling slot in a
// box panel ignores MaxWidth and cannot center what a maximum leaves over, so wide windows stretched
// prose and the composer across the whole center pane. The side padding is recomputed whenever the
// pane's width changes. Its minimum height lets the empty state use the viewport instead of scrolling to the top.
void App::update_reading_column() {
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
    Rwidget_get_rect(id("transcript.scroll"), &x, &y, &width, &height);
    if (height > 0.0f && height != reading_pane_height_) {
        reading_pane_height_ = height;
        // Exactly the room: the row's 24 above and 24 below come on top of this (more left the chat
        // scrolled by 12 even when short, so it sat higher than an Endurance place showing it).
        Rwidget_set_min_size(id("transcript.row"), -1.0f, std::max(0.0f, height - 48.0f));
    }
    if (width > 0.0f && width != reading_pane_width_) {
        reading_pane_width_ = width;
        const float column = 860.0f;
        // The same 16 margin as every centre view; the transcript, the queue bar and the composer share one column.
        // In an Endurance place the text and the composer keep 24 from the outline.
        const bool docked = encore_.on && encore_.active_group() != nullptr;
        const float side = std::max(docked ? 24.0f : 16.0f, (width - column) / 2.0f);
        Rslot_set_padding(id("transcript.row"), side, 24.0f, side, 24.0f);
        Rslot_set_padding(id("queue.row"), side, 0.0f, side, 8.0f);
        Rslot_set_padding(id("composer.row"), side, 0.0f, side, 16.0f);
        Rslot_set_padding(id("project.next.row"), side, 0.0f, side, 8.0f);
        Rslot_set_padding(id("studio.call.row"), side, 0.0f, side, 8.0f);
        Rslot_set_padding(id("chat.ask.row"), side, 0.0f, side, 8.0f);
        Rborder_set_padding(id("composer.shell"), 12.0f, 12.0f, 12.0f, 12.0f);
        // Re-wrapping changes every message height. Keep following the newest entry while a reply
        // streams or a restore is still settling; otherwise leave the reader's position alone.
        if (transcript_follow_frames_ > 0) transcript_follow_frames_ = 3;
        else if (lead_process_->running()) follow_transcript(false);
    }
    // A reader who scrolled up since Stellar last put the chat at its end stops following it until
    // they come back down; content growing under them does not move them.
    {
        const auto scroll = id("transcript.scroll");
        float ox = 0.0f, oy = 0.0f;
        Rscroll_box_get_offset(scroll, &ox, &oy);
        // At the end, the toolkit may clamp the offset when the view is resized: that is still the end.
        if (transcript_following_ && encore_scroll_state(scroll) < 0.0f) transcript_followed_offset_ = oy;
        // (a turn that just ended took its live line away: the shorter content moved the offset, not the reader)
        const bool settling = std::chrono::steady_clock::now() < transcript_settle_until_;
        if (transcript_following_ && !settling && transcript_followed_offset_ >= 0.0f && oy < transcript_followed_offset_ - 1.0f &&
            encore_scroll_state(scroll) >= 0.0f) {
            transcript_following_ = false;
            transcript_follow_frames_ = 0;
        } else if (!transcript_following_ && encore_scroll_state(scroll) < 0.0f) {
            transcript_following_ = true;
        }
    }
    // A turn's card unfolds over some frames after the run ends: the end moves until it is open.
    if (transcript_following_ && std::chrono::steady_clock::now() < transcript_settle_until_) transcript_follow_frames_ = std::max(transcript_follow_frames_, 1);
    // The opening screen covers the workspace; settle the scroll position once it is visible.
    if (transcript_follow_frames_ > 0 && width > 0.0f && !splash_.active()) {
        --transcript_follow_frames_;
        Rscroll_box_scroll_to_end(id("transcript.scroll"));
        if (transcript_jump_) Rscroll_box_skip_motion(id("transcript.scroll"));
        float x = 0.0f;
        Rscroll_box_get_offset(id("transcript.scroll"), &x, &transcript_followed_offset_);
        Rwindow_request_redraw(window_);
    }
    if (transcript_follow_frames_ == 0) transcript_jump_ = false;
}

void App::finish_checkpoint(const std::string& status) {
    if (active_checkpoint_id_.empty()) return;
    const auto id = active_checkpoint_id_;
    active_checkpoint_id_.clear();
    for (auto& check : active_checks_) {
        if (check.status == VerificationStatus::Running) {
            check.status = VerificationStatus::Failed;
            if (!check.output.empty()) check.output += "\n";
            check.output += "The run ended before this command completed.";
        }
    }
    try {
        const auto checkpoint = checkpoint_store_.finish(id, status, active_checks_);
        active_checks_.clear();
        last_finished_checkpoint_id_ = checkpoint.id;
        run_changed_files_ = checkpoint.changes.size();
        if (status == "complete" && !checkpoint.changes.empty()) light_waits();
        run_turn_files_.clear();
        for (const auto& change : checkpoint.changes) {
            TurnFile file;
            file.path = change.path;
            file.kind = change.kind == CheckpointChangeKind::Added ? 'A' : change.kind == CheckpointChangeKind::Deleted ? 'D' : 'M';
            try {
                count_turn_diff(checkpoint_store_.diff(checkpoint.id, change.path), file.added, file.removed);
            } catch (const std::exception&) {
            }
            run_turn_files_.push_back(std::move(file));
        }
        refresh_checkpoint_history(checkpoint.changes.empty() && checkpoint.checks.empty() ? selected_checkpoint_id_ : checkpoint.id);
        const auto failed = std::count_if(checkpoint.checks.begin(), checkpoint.checks.end(), [](const auto& check) {
            return check.status == VerificationStatus::Failed;
        });
        if (status == "complete" && failed > 0) {
            notify_event("Stellar · Verification failed", counted(static_cast<size_t>(failed), "check") + " failed · " + checkpoint.title, true, "verification", "verification", checkpoint.id);
        }
        if (!checkpoint.changes.empty()) {
            set_status("Checkpoint ready · " + counted(checkpoint.changes.size(), "changed file"));
        } else if (!checkpoint.checks.empty()) {
            set_status("Verification ready · " + counted(checkpoint.checks.size(), "check"));
        }
    } catch (const std::exception& error) {
        set_status(std::string("Checkpoint could not be finalized: ") + error.what());
    }
}

void App::refresh_checkpoint_history(const std::string& selected) {
    code_origins_dirty_ = tree_dots_dirty_ = true;
    checkpoint_rows_.clear();
    Rcombo_box_clear_items(id("checkpoint.history"));
    std::string chosen = selected;
    if (chosen.empty() && checkpoint_store_.find(selected_checkpoint_id_)) chosen = selected_checkpoint_id_;
    if (chosen.empty() && !checkpoint_store_.checkpoints().empty()) chosen = checkpoint_store_.checkpoints().front().id;
    int selected_index = -1;
    for (const auto& checkpoint : checkpoint_store_.checkpoints()) {
        if (checkpoint.id == chosen) selected_index = static_cast<int>(checkpoint_rows_.size());
        checkpoint_rows_.push_back(checkpoint.id);
        const auto label = checkpoint.title + (checkpoint.status == "restored" ? " · undone" : "");
        Rcombo_box_add_item(id("checkpoint.history"), label.c_str());
    }
    Rcombo_box_set_selected(id("checkpoint.history"), selected_index);
    Rwidget_set_enabled(id("checkpoint.history"), selected_index >= 0);

    if (checkpoint_store_.checkpoints().empty()) {
        Rwidget_set_visibility(id("checkpoint.bar"), R_COLLAPSED);
    } else {
        const auto& latest = checkpoint_store_.checkpoints().front();
        const auto failed = std::count_if(latest.checks.begin(), latest.checks.end(), [](const auto& check) {
            return check.status == VerificationStatus::Failed;
        });
        Rlabel_set_text(id("checkpoint.notice.title"), failed > 0 ? "Verification failed"
            : latest.changes.empty() ? "Checks to look at" : "Changes to review");
        auto notice = latest.changes.empty() ? std::string("No file changed") : counted(latest.changes.size(), "file");
        if (!latest.checks.empty()) notice += " · " + counted(latest.checks.size(), "check");
        notice += " · " + latest.title;
        Rlabel_set_text(id("checkpoint.notice"), notice.c_str());
        Rwidget_set_visibility(id("checkpoint.bar"), R_VISIBLE);
    }
    open_checkpoint(chosen);
}

void App::open_checkpoint(const std::string& checkpoint_id) {
    const auto* checkpoint = checkpoint_store_.find(checkpoint_id);
    selected_checkpoint_id_ = checkpoint ? checkpoint_id : "";
    // Opened from a chat, a check or the Captain, the list above names the same task.
    if (const auto row = std::find(checkpoint_rows_.begin(), checkpoint_rows_.end(), checkpoint_id); row != checkpoint_rows_.end()) {
        const int index = static_cast<int>(row - checkpoint_rows_.begin());
        if (Rcombo_box_get_selected(id("checkpoint.history")) != index) Rcombo_box_set_selected(id("checkpoint.history"), index);
    }
    // With a single task its name stands alone; with several, the list of them does.
    const bool several = checkpoint_store_.checkpoints().size() > 1;
    Rwidget_set_visibility(id("checkpoint.history"), several && checkpoint ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("checkpoint.current.title"), several ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("checkpoint.body"), checkpoint ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("checkpoint.header"), checkpoint ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("checkpoint.empty"), checkpoint ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("checkpoint.empty.start"), checkpoint ? R_COLLAPSED : R_VISIBLE);
    Rwidget_clear_children(id("verification.results"));
    check_rows_.clear();
    if (!checkpoint) {
        Rlabel_set_text(id("checkpoint.title"), "No changes to review yet");
        Rlabel_set_text(id("checkpoint.summary"), "When a task changes files, its changes and checks land here, to keep, undo or comment on one by one.");
        open_verification(-1);
        show_review_part(0);
        open_review({});
        return;
    }

    Rlabel_set_text(id("checkpoint.current.title"), checkpoint->title.c_str());
    for (size_t i = 0; i < checkpoint->checks.size(); ++i) {
        const auto& check = checkpoint->checks[i];
        const bool failed = check.status == VerificationStatus::Failed, running = check.status == VerificationStatus::Running;
        auto kind = check.kind.empty() ? std::string("check") : check.kind;
        kind[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(kind[0])));
        // Two lines a row: what it is and how it ended, then its command, small, as far as the column goes.
        const auto row = Rwidget_add_child(id("verification.results"), controls::row_button(50.0f, 10.0f, false));
        const auto lines = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
        Rpanel_set_spacing(lines, 2);
        Rwidget_set_hit_testable(lines, R_FALSE);
        Rslot_set_halign(lines, R_HALIGN_FILL);
        Rslot_set_valign(lines, R_VALIGN_CENTER);
        const auto line = Rwidget_add_child(lines, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(line, 8);
        const auto role = running ? R_COLOR_ACCENT : failed ? R_COLOR_DANGER : R_COLOR_SUCCESS;
        const auto sign = Rwidget_add_child(line, Rlabel_create(running ? "…" : failed ? "✕" : "✓"));
        Rlabel_set_text_size(sign, 14);
        Rwidget_set_size(sign, 16.0f, -1.0f);
        Rslot_set_valign(sign, R_VALIGN_CENTER);
        colour_label(sign, role);
        const auto name = Rwidget_add_child(line, Rlabel_create(kind.c_str()));
        Rlabel_set_text_size(name, 14);
        Rslot_set_fill(name, 1);
        Rslot_set_valign(name, R_VALIGN_CENTER);
        const auto ended = Rwidget_add_child(line, Rlabel_create(running ? "Running" : failed ? "Failed" : "Passed"));
        Rlabel_set_text_size(ended, 12);
        Rslot_set_valign(ended, R_VALIGN_CENTER);
        colour_label(ended, role);
        const auto command = Rwidget_add_child(lines, Rlabel_create(check.command.c_str()));
        Rlabel_set_font(command, Rfont_get_monospace());
        Rlabel_set_text_size(command, 11);
        Rwidget_set_class(command, "muted");
        Rlabel_set_ellipsis(command, R_TRUE);
        Rslot_set_padding(command, 24, 0, 0, 0);
        Rwidget_set_tooltip(row, check.command.c_str());
        Rwidget_set_accessible_name(row, (kind + (running ? ", running, " : failed ? ", failed, " : ", passed, ") + check.command).c_str());
        Rwidget_set_user_handle(row, reinterpret_cast<void*>(static_cast<std::uintptr_t>(i)));
        Rbutton_set_clicked_callback(row, [](Rid button, void* user) {
            static_cast<App*>(user)->open_verification(static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
        }, this);
        check_rows_.push_back(row);
    }
    Rwidget_set_visibility(id("checkpoint.restore"), !checkpoint->changes.empty() ? R_VISIBLE : R_COLLAPSED);
    // The check to read is the one that fails.
    open_verification(std::max(0, prove(checkpoint->checks).failing));
    show_review_part(0);
    open_review(checkpoint_id);
}

void App::open_verification(int index) {
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    current_verification_ = checkpoint && index >= 0 && index < static_cast<int>(checkpoint->checks.size()) ? index : -1;
    for (size_t i = 0; i < check_rows_.size(); ++i) controls::choose_row(check_rows_[i], static_cast<int>(i) == current_verification_);
    Rwidget_set_visibility(id("verification.actions.row"), current_verification_ >= 0 ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("verification.diagnostics.row"), R_COLLAPSED);
    Rcombo_box_clear_items(id("verification.diagnostics"));
    verification_diagnostics_.clear();
    Rwidget_set_enabled(id("verification.rerun"), current_verification_ >= 0 && !verification_rerun_running_);
    Rbutton_set_text(id("verification.watch"), watch_checks_ ? "Watching" : "Watch checks");
    show_review_part(1);
    if (current_verification_ < 0) {
        Rlabel_set_text(id("verification.run_state"), "");
        Rtext_editor_set_text(id("verification.detail"), "This task ran no build and no tests.");
        Rwidget_set_enabled(id("verification.diagnostics"), R_FALSE);
        Rwidget_set_enabled(id("verification.open_diagnostic"), R_FALSE);
        return;
    }

    const auto& check = checkpoint->checks[current_verification_];
    const bool failed = check.status == VerificationStatus::Failed, running = check.status == VerificationStatus::Running;
    Rlabel_set_text(id("verification.command"), check.command.c_str());
    Rwidget_set_tooltip(id("verification.command"), check.command.c_str());
    {
        auto kind = check.kind.empty() ? std::string("check") : check.kind;
        kind[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(kind[0])));
        Rlabel_set_text(id("verification.kind"), kind.c_str());
    }
    // Its sign: a ring in the colour of how it ended, with a tick, a cross, or a turning arc while it runs.
    const auto mark = id("verification.sign");
    Rwidget_set_user_handle(mark, reinterpret_cast<void*>(static_cast<intptr_t>(running ? 2 : failed ? 1 : 0)));
    Rcustom_set_paint_callback(mark, [](Rid widget, RPainter* painter, float width, float height, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto state = static_cast<int>(reinterpret_cast<intptr_t>(Rwidget_get_user_handle(widget)));
        float r, g, b, a;
        Rwidget_get_color(widget, state == 2 ? R_COLOR_ACCENT : state == 1 ? R_COLOR_DANGER : R_COLOR_SUCCESS, &r, &g, &b, &a);
        const float cx = width * 0.5f, cy = height * 0.5f, radius = std::min(width, height) * 0.5f - 1.5f;
        Rdraw_circle(painter, cx, cy, radius + 1.5f, r, g, b, 0.16f);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        const float turn = state == 2 ? static_cast<float>(std::fmod(seconds, 1.2) / 1.2) * 6.2831853f : 0.0f;
        const float sweep = state == 2 ? 4.4f : 6.2831853f;
        for (int i = 0; i < 40; ++i) {
            const float from = turn + sweep * i / 40.0f, to = turn + sweep * (i + 1) / 40.0f;
            Rdraw_line(painter, cx + radius * std::cos(from), cy + radius * std::sin(from), cx + radius * std::cos(to), cy + radius * std::sin(to), 1.6f, r, g, b, 1.0f);
        }
        if (state == 0) {
            Rdraw_line(painter, cx - 4.6f, cy + 0.4f, cx - 1.2f, cy + 3.8f, 1.9f, r, g, b, 1.0f);
            Rdraw_line(painter, cx - 1.2f, cy + 3.8f, cx + 5.0f, cy - 3.6f, 1.9f, r, g, b, 1.0f);
        } else if (state == 1) {
            Rdraw_line(painter, cx - 3.8f, cy - 3.8f, cx + 3.8f, cy + 3.8f, 1.9f, r, g, b, 1.0f);
            Rdraw_line(painter, cx + 3.8f, cy - 3.8f, cx - 3.8f, cy + 3.8f, 1.9f, r, g, b, 1.0f);
        } else {
            Rwidget_invalidate(widget);
        }
        static_cast<void>(app);
    }, this);
    Rwidget_invalidate(mark);
    Rlabel_set_text(id("verification.run_state"), running ? "Running…" : failed ? "Failed" : "Passed");
    colour_label(id("verification.run_state"), running ? R_COLOR_ACCENT : failed ? R_COLOR_DANGER : R_COLOR_SUCCESS);
    Rtext_editor_set_text(id("verification.detail"), check.output.empty() ? "It printed nothing." : check.output.c_str());
    verification_diagnostics_ = parse_diagnostics(check.output);
    for (const auto& diagnostic : verification_diagnostics_) {
        const auto location = diagnostic.path + ":" + std::to_string(diagnostic.line);
        const auto label = diagnostic.severity + " · " + location + " · " + shortened(diagnostic.message, 90);
        Rcombo_box_add_item(id("verification.diagnostics"), label.c_str());
    }
    Rcombo_box_set_selected(id("verification.diagnostics"), verification_diagnostics_.empty() ? -1 : 0);
    Rwidget_set_visibility(id("verification.diagnostics.row"), verification_diagnostics_.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_enabled(id("verification.diagnostics"), !verification_diagnostics_.empty());
    Rwidget_set_enabled(id("verification.open_diagnostic"), !verification_diagnostics_.empty());
}

void App::open_diagnostic() {
    const int index = Rcombo_box_get_selected(id("verification.diagnostics"));
    if (index < 0 || index >= static_cast<int>(verification_diagnostics_.size())) return;
    const auto& diagnostic = verification_diagnostics_[index];
    open_code_file(workspace_.root() / diagnostic.path, diagnostic.line);
}

void App::rerun_verification() {
    if (verification_rerun_running_) {
        set_status("A verification check is already running");
        return;
    }
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    if (!checkpoint || checkpoint->checks.empty()) {
        set_status("Select a recorded build or test check first");
        return;
    }
    int index = current_verification_;
    if (index < 0 || index >= static_cast<int>(checkpoint->checks.size())) {
        index = 0;
        for (int i = 0; i < static_cast<int>(checkpoint->checks.size()); ++i) {
            if (checkpoint->checks[i].status == VerificationStatus::Failed) {
                index = i;
                break;
            }
        }
    }
    rerun_checkpoint_id_ = selected_checkpoint_id_;
    rerun_check_id_ = checkpoint->checks[index].id;
    auto running = checkpoint->checks[index];
    running.status = VerificationStatus::Running;
    checkpoint_store_.update_check(rerun_checkpoint_id_, running);
    refresh_checkpoint_history(rerun_checkpoint_id_);
    open_verification(index);
    verification_rerun_running_ = true;
    Rlabel_set_text(id("verification.run_state"), "Running…");
    controls::busy(id("verification.rerun"), "Running…");
    const auto command = running.command;
    const auto root = workspace_.root();
    rerun_future_ = std::async(std::launch::async, [id = running.id, command, root] {
        return run_verification_command(id, command, root);
    });
}

void App::toggle_watch_checks() {
    watch_checks_ = !watch_checks_;
    Rbutton_set_text(id("verification.watch"), watch_checks_ ? "Watching" : "Watch checks");
    save_profile();
    set_status(watch_checks_ ? "Watch mode enabled · selected check reruns after autosave" : "Watch mode disabled");
}

void App::schedule_watch() {
    if (!watch_checks_ || selected_checkpoint_id_.empty()) return;
    watch_due_pending_ = true;
    watch_due_ = std::chrono::steady_clock::now() + std::chrono::seconds(1);
}

void App::pump_verification() {
    if (git_init_running_ && git_init_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        git_init_running_ = false;
        finish_initialize_git(git_init_future_.get());
    }
    pump_worktree_setup();
    if (verification_rerun_running_ && rerun_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const auto result = rerun_future_.get();
        verification_rerun_running_ = false;
        controls::rested(id("verification.rerun"));
        try {
            checkpoint_store_.update_check(rerun_checkpoint_id_, result);
            refresh_checkpoint_history(rerun_checkpoint_id_);
            const auto* checkpoint = checkpoint_store_.find(rerun_checkpoint_id_);
            int index = 0;
            for (int i = 0; checkpoint && i < static_cast<int>(checkpoint->checks.size()); ++i) {
                if (checkpoint->checks[i].id == result.id) {
                    index = i;
                    break;
                }
            }
            open_verification(index);
            if (result.status == VerificationStatus::Failed) {
                notify_event("Stellar · Verification failed", result.command, true, "verification", "verification", rerun_checkpoint_id_);
            }
            set_status(result.status == VerificationStatus::Passed ? "The check passed" : "The check failed");
        } catch (const std::exception& error) {
            set_status(error.what());
            Rlabel_set_text(id("verification.run_state"), "Rerun failed");
        }
        Rwidget_set_enabled(id("verification.rerun"), R_TRUE);
    }
    if (watch_due_pending_ && std::chrono::steady_clock::now() >= watch_due_ && !verification_rerun_running_) {
        watch_due_pending_ = false;
        rerun_verification();
    }
}

void App::restore_checkpoint() {
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish the active run before restoring a checkpoint");
        return;
    }
    const auto* checkpoint = checkpoint_store_.find(selected_checkpoint_id_);
    if (!checkpoint || !can_discard_code() || !flush_autosave()) return;
    const auto checkpoint_id = checkpoint->id;
    const auto message = std::string(checkpoint->changes.size() == 1 ? "The file goes" : "The " + counted(checkpoint->changes.size(), "file") + " go") +
        " back to how " + (checkpoint->changes.size() == 1 ? "it was" : "they were") + " before this task. If any was edited since, nothing is undone and Stellar says which one.";
    if (!confirm("Undo everything?", message, "Undo everything", true)) return;
    work_on("checkpoint.restore", "Undoing…", [this, checkpoint_id] {
        const auto* checkpoint = checkpoint_store_.find(checkpoint_id);
        if (!checkpoint) return;
        try {
            const auto affected_editor = !current_code_path_.empty() && std::any_of(checkpoint->changes.begin(), checkpoint->changes.end(), [&](const auto& change) {
                return workspace_.root() / change.path == current_code_path_;
            });
            const auto agent_path = current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size())
                ? agents_[current_agent_].path : std::filesystem::path{};
            const auto note_path = current_note_ >= 0 && current_note_ < static_cast<int>(notes_.size())
                ? notes_[current_note_].path : std::filesystem::path{};
            checkpoint_store_.restore(checkpoint_id);
            if (affected_editor) {
                if (std::filesystem::is_regular_file(current_code_path_)) open_code_file(current_code_path_);
                else {
                    current_code_path_.clear();
                    current_code_modified_ = false;
                    code_autosave_pending_ = false;
                    Rtext_editor_set_text(id("code.editor"), "");
                    show_code_editor(false);
                }
            }
            agents_ = workspace_.agents();
            notes_ = workspace_.wiki_notes();
            current_agent_ = current_note_ = -1;
            refresh_lists();
            const auto agent = std::find_if(agents_.begin(), agents_.end(), [&](const auto& item) { return item.path == agent_path; });
            if (agent != agents_.end()) open_agent(static_cast<int>(agent - agents_.begin()));
            const auto note = std::find_if(notes_.begin(), notes_.end(), [&](const auto& item) { return item.path == note_path; });
            if (note != notes_.end()) open_note(static_cast<int>(note - notes_.begin()));
            refresh_composer_index();
            refresh_checkpoint_history(checkpoint_id);
            set_status("Everything undone · the files are as they were before the task");
        } catch (const std::exception& error) {
            set_status(error.what());
            Rmessage_box(window_, "Checkpoint not restored", error.what(), R_MESSAGE_OK);
        }
    });
}

void App::open_workspace() {
    RFileDialogDesc desc{};
    desc.parent = window_;
    desc.title = "Open a workspace root";
    // Start beside the current workspace, where other projects usually live, and hide dot-folders
    // (.git, .stellar, .agents) that are never a workspace root.
    // Before a folder was ever chosen, or with this one gone, they are looked for from where projects are.
    const bool first = workspace_.root() == SessionStore::normalize(SessionStore::start_place());
    auto beside = first ? project_home(session_.tabs()) : workspace_.root().has_parent_path() ? workspace_.root().parent_path() : workspace_.root();
    if (std::error_code error; !std::filesystem::is_directory(beside, error)) beside = project_home({});
    const auto start = beside.string();
    desc.directory = start.c_str();
    desc.flags = 0;
    const char* selected = Rfile_dialog_select_folder(&desc);
    if (!selected) return;
    const auto left = workspace_.root();
    const auto node = known_folder_node_;
    std::string gone;
    const bool moved = folder_gone(gone);
    const auto words = moved && last_run_failed_ ? last_prompt_ : std::string();
    open_workspace_tab(selected);
    if (moved && workspace_.root() != left) settle_moved_folder(left, node, words);
}

namespace {

std::string workspace_tab_label(const std::filesystem::path& root, size_t limit) {
    if (const auto solo = solo_label(root); !solo.empty()) return solo;
    return shortened(root.filename().empty() ? root.string() : root.filename().string(), limit);
}

} // namespace

// What fits in the header at the current window width: bit 0 folds the tabs into one button, bit 1
// hides the chat title. The header does not shrink its children, so the strip is measured here.
int App::workspace_tab_layout() const {
    const int count = static_cast<int>(session_.tabs().size());
    if (compact_interface_) return 3;
    int framebuffer_width = 0, framebuffer_height = 0;
    Rwindow_get_framebuffer_size(window_, &framebuffer_width, &framebuffer_height);
    const float scale = Rwindow_get_scale(window_);
    if (scale <= 0.0f || framebuffer_width <= 0) return 0;
    // Everything else in the header: navigation, brand and + on the left; run state, New chat,
    // Activity, appearance and the window buttons on the right; the timer, Stop and Retry while shown.
    float available = framebuffer_width / scale - 545.0f;
    if (Rwidget_get_visibility(id("run.timing")) == R_VISIBLE) available -= 50.0f;
    if (Rwidget_get_visibility(id("run.orbit.stage")) == R_VISIBLE) available -= 30.0f;   // the capsule's ends
    if (Rwidget_get_visibility(id("run.stop")) == R_VISIBLE) available -= 80.0f;
    if (Rwidget_get_visibility(id("run.retry")) == R_VISIBLE) available -= 80.0f;
    float tabs = 0.0f;
    available -= 84.0f;   // the solo tab, first among them
    for (const auto& root : session_.tabs()) {
        if (solo_pinned(root)) continue;
        tabs += 6.8f * static_cast<float>(workspace_tab_label(root, count > 4 ? 12 : 18).size()) + 26.0f + (count > 1 ? 30.0f : 0.0f);
        // Status dot and elapsed time of a run working in the background.
        if (std::any_of(detached_runs_.begin(), detached_runs_.end(), [&](const auto& run) { return run->root == root; })) tabs += 62.0f;
        if (&root == &session_.tabs().front()) tabs = std::max(tabs, workspace_first_.width);
    }
    if (count > 1 && tabs > available) return 3;
    return available - tabs < 260.0f ? 2 : 0;
}

bool App::workspace_tabs_collapsed() const {
    return (workspace_tab_layout() & 1) != 0;
}

// The strip is rebuilt from the frame callback (see pump), never from inside a tab's own click.
void App::refresh_workspace_tabs() {
    solo_tab_shown_.clear();
    const auto strip = id("workspace.tabs");
    if (!Rwidget_is_valid(strip)) return;
    Rwidget_clear_children(strip);
    for (auto& run : detached_runs_) run->timer_label = R_INVALID_ID;
    for (auto& [root, seat] : captain_seats_) seat.mark = R_INVALID_ID;
    workspace_glue_.cell = R_INVALID_ID;
    workspace_glue_.others.clear();
    // The solo tab stands before the strip and is one of its tabs: the open one in solo, else one that rises under the pointer.
    if (const auto solo_cell = id("solo.tab.cell"); Rwidget_is_valid(solo_cell)) {
        if (solo_.solo && solo_pinned(workspace_.root())) workspace_glue_.cell = solo_cell;
        else workspace_glue_.others.emplace_back(solo_cell, id("solo.tab"));
    }
    // (after the open tab's shape is decided, so the solo tab's own check agrees with it)
    refresh_solo_tab();
    workspace_tabs_dirty_ = false;
    const float first_width = workspace_first_.width;
    workspace_first_ = {};
    workspace_drag_ = {};
    workspace_pills_.clear();
    workspace_slides_.clear();
    workspace_lifted_ = R_INVALID_ID;
    const auto& tabs = session_.tabs();
    const int count = static_cast<int>(tabs.size());
    workspace_tab_layout_ = workspace_tab_layout();
    const bool collapsed = (workspace_tab_layout_ & 1) != 0;
    const auto label = workspace_tab_label;
    for (int index = 0; index < count; ++index) {
        const bool active = index == session_.active();
        if (collapsed && !active) continue;
        const auto& root = tabs[static_cast<size_t>(index)];
        if (solo_pinned(root)) continue;   // today's solo is the tab before these (main.xml), not one of them
        const auto handle = reinterpret_cast<void*>(static_cast<std::uintptr_t>(index));
        // The active tab is a filled button and the others are flat, so every theme styles them.
        auto text = label(root, count > 4 ? 12 : 18);
        if (collapsed && count > 1) {
            text += " · " + std::to_string(count) + " open";
            const auto working = std::count_if(detached_runs_.begin(), detached_runs_.end(), [](const auto& run) { return !run->finished; });
            const auto asking = std::count_if(detached_runs_.begin(), detached_runs_.end(), [this](const auto& run) { return run_asks(*run); });
            const auto waiting = static_cast<long>(detached_runs_.size()) - working - asking;
            if (asking > 0) text += " · " + std::to_string(asking) + (asking == 1 ? " needs you" : " need you");
            if (working > 0) text += " · " + std::to_string(working) + " working";
            if (waiting > 0) text += " · " + std::to_string(waiting) + " to review";
            if (std::any_of(captain_seats_.begin(), captain_seats_.end(), [](const auto& seat) { return seat.second.unread; })) text += " · Captain answered";
        }
        auto* background = active || collapsed ? nullptr : detached_run(root);
        const bool asks = background && run_asks(*background);
        auto* captain = active || collapsed ? nullptr : captain_seat(root);
        auto tooltip = collapsed && count > 1 ? std::string("Switch workspace") : root.string();
        auto accessible = "Workspace " + label(root, 64);
        // One cell per workspace, the tab and its close icon side by side. The active one stands on
        // a folder tab that opens into the window below; a hovered one rises as a faint one
        // (paint_workspace_glue).
        const auto pill = Rwidget_add_child(strip, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_padding(pill, 6.0f, 0.0f, 6.0f, 0.0f);
        Rborder_set_background(pill, 0.0f, 0.0f, 0.0f, 0.0f);
        Rborder_set_outline(pill, 0, 0.0f, 0.0f, 0.0f, 0.0f);
        Rwidget_set_size(pill, -1.0f, 36.0f);
        Rslot_set_valign(pill, R_VALIGN_BOTTOM);
        const auto pill_row = Rwidget_add_child(pill, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(pill_row, 0);
        Rid tab = R_INVALID_ID;
        const bool first = !Rwidget_is_valid(workspace_first_.pill);
        if (!background && !captain && !first) {
            tab = Rwidget_add_child(pill_row, controls::button(text.c_str(), controls::Button::Flat));
        } else {
            // Status reads by shape as well as colour: a dot with a running clock while working,
            // a dot alone when the result waits for review, an exclamation mark after a failure.
            tab = Rwidget_add_child(pill_row, controls::button("", controls::Button::Flat));
            const auto row = Rwidget_add_child(tab, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(row, 8);
            Rwidget_set_hit_testable(row, R_FALSE);
            Rslot_set_valign(row, R_VALIGN_CENTER);
            const auto tone = !background ? R_COLOR_TEXT : (background->failed ? R_COLOR_DANGER : background->finished ? R_COLOR_WARNING : R_COLOR_ACCENT);
            if (background && background->failed) {
                const auto mark = Rwidget_add_child(row, Rlabel_create("!"));
                Rwidget_set_color_role(mark, R_COLOR_TEXT, tone, 1.0f);
                Rwidget_set_hit_testable(mark, R_FALSE);
                Rslot_set_valign(mark, R_VALIGN_CENTER);
            } else if (asks) {
                // (a shape of its own: it waits for an answer, not for a review)
                const auto mark = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
                Rwidget_set_size(mark, 13.0f, 13.0f);
                Rimage_set_texture(mark, icon_texture("mention"));
                Rimage_set_tint_role(mark, tone, 1.0f);
                Rwidget_set_hit_testable(mark, R_FALSE);
                Rslot_set_valign(mark, R_VALIGN_CENTER);
            } else if (background) {
                const auto dot = Rwidget_add_child(row, Rwidget_create(R_WIDGET_BORDER));
                Rwidget_set_size(dot, 8.0f, 8.0f);
                Rwidget_set_color_role(dot, R_COLOR_PANEL, tone, 1.0f);
                Rborder_set_corner_radius(dot, 4.0f, 4.0f, 4.0f, 4.0f);
                Rwidget_set_hit_testable(dot, R_FALSE);
                Rslot_set_valign(dot, R_VALIGN_CENTER);
            }
            const auto name = Rwidget_add_child(row, Rlabel_create(text.c_str()));
            Rwidget_set_hit_testable(name, R_FALSE);
            Rslot_set_valign(name, R_VALIGN_CENTER);
            if (first) {
                Rslot_set_halign(row, R_HALIGN_FILL);
                workspace_first_ = {pill, tab, name, collapsed ? text : label(root, 64), text};
                workspace_first_.folded = collapsed;
                workspace_first_.around = 28.0f + (count > 1 && !collapsed ? 26.0f : 0.0f) + (captain ? 24.0f : 0.0f) +
                    (!background ? 0.0f : background->finished ? 16.0f : 62.0f);
                // It is born as wide as the one it takes the place of, so the strip does not jump.
                if (first_width > 0.0f) Rwidget_set_size(pill, first_width, 36.0f);
            }
            if (background && !background->finished) {
                background->shown_seconds = static_cast<int>(std::chrono::duration<double>(std::chrono::steady_clock::now() - background->started).count());
                background->timer_label = Rwidget_add_child(row, Rlabel_create(clock_text(background->shown_seconds).c_str()));
                Rwidget_set_class(background->timer_label, "muted");
                Rlabel_set_text_size(background->timer_label, 12);
                Rwidget_set_hit_testable(background->timer_label, R_FALSE);
                Rslot_set_valign(background->timer_label, R_VALIGN_CENTER);
            }
            if (background) {
                const char* state = background->failed ? "run failed" : asks ? "needs your answer" : background->finished
                    ? (background->curating ? "knowledge review finished" : "run finished · open to review") : (background->curating ? "reviewing knowledge" : "working");
                tooltip += std::string(" · ") + state;
                accessible += std::string(", ") + state;
            }
            // Its Captain's compass, while it works on a question or has an answer nobody read.
            if (captain) {
                captain->mark = Rwidget_add_child(row, Rwidget_create(R_WIDGET_CUSTOM));
                Rwidget_set_size(captain->mark, 16.0f, 16.0f);
                Rwidget_set_hit_testable(captain->mark, R_FALSE);
                Rslot_set_valign(captain->mark, R_VALIGN_CENTER);
                Rcustom_set_paint_callback(captain->mark, [](Rid widget, RPainter* painter, float width, float height, void* user) {
                    static_cast<App*>(user)->paint_captain_seat(widget, painter, width, height);
                }, this);
                const bool failed = !captain->turns.empty() && !captain->turns.back().error.empty();
                const std::string state = captain->working() ? "its Captain is thinking" : failed ? "its Captain could not answer" : "its Captain has answered";
                tooltip += " · " + state;
                accessible += ", " + state;
            }
        }
        Rbutton_set_style(tab, R_BUTTON_FLAT);
        Rwidget_set_class(tab, active ? "workspace-tab" : "header-action");
        Rwidget_set_color(tab, R_COLOR_CONTROL_HOVERED, 0.0f, 0.0f, 0.0f, 0.0f);
        Rwidget_set_color(tab, R_COLOR_CONTROL_PRESSED, 0.0f, 0.0f, 0.0f, 0.0f);
        Rwidget_set_metric(tab, R_METRIC_PADDING_X, 8.0f);
        if (!active) Rwidget_set_opacity(tab, 0.72f);
        if (active) workspace_glue_.cell = pill;
        else workspace_glue_.others.emplace_back(pill, tab);
        Rwidget_set_size(tab, -1.0f, 28.0f);
        Rslot_set_valign(tab, R_VALIGN_CENTER);
        Rwidget_set_tooltip(tab, tooltip.c_str());
        Rwidget_set_accessible_name(tab, accessible.c_str());
        Rwidget_set_user_handle(tab, handle);
        Rbutton_set_clicked_callback(tab, [](Rid button, void* user) {
            auto& app = *static_cast<App*>(user);
            if (std::exchange(app.workspace_drag_click_, false)) return;
            if (app.workspace_tabs_collapsed()) app.open_workspace_menu();
            else app.activate_workspace_tab(static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
        }, this);
        if (collapsed) continue;
        // A right click on a tab: what this space is (a game in Nebula or a plain project) is the person's to say.
        Rwidget_set_event_callback(tab, [](Rid button, const REvent* event, void* user) -> int {
            auto& app = *static_cast<App*>(user);
            if (event->type == R_EVENT_MOUSE_DOWN && event->button == R_MOUSE_RIGHT) {
                app.pending_tab_menu_ = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button)));
                app.pending_tab_menu_x_ = event->x;
                app.pending_tab_menu_y_ = event->y;
                return R_TRUE;
            }
            if (app.session_.tabs().size() < 2) return R_FALSE;
            return app.workspace_tab_drag(Rwidget_get_parent(Rwidget_get_parent(button)), event);
        }, this);
        if (count < 2) continue;
        workspace_pills_.push_back(pill);
        const auto close_holder = Rwidget_add_child(pill_row, controls::icon_button(icon_texture("close"), "Close", controls::Button::Glyph));
        Rwidget_set_opacity(close_holder, active ? 1.0f : 0.62f);
        Rslot_set_valign(close_holder, R_VALIGN_CENTER);
        Rslot_set_padding(close_holder, -6, 0, 4, 0);  // inside its tab's pill, after the name
        const auto close = Rwidget_get_child(close_holder, 0);
        Rwidget_set_class(close, "header-action");
        set_keyed_tooltip(close, active ? "Close this workspace tab (Ctrl+Shift+W)" : "Close this workspace tab");
        Rwidget_set_accessible_name(close, ("Close " + label(root, 64)).c_str());
        Rwidget_set_user_handle(close, handle);
        Rbutton_set_clicked_callback(close, [](Rid button, void* user) {
            static_cast<App*>(user)->close_workspace_tab(static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(button))));
        }, this);
    }
    set_keyed_tooltip(id("workspace.add"), std::string(collapsed && count > 1 ? "Spaces: switch, new or open" : "Spaces: new, open or switch") + " (" + shortcut_label("workspace.menu") + ")");
    Rwindow_request_redraw(window_);
}

// Draws a tab `offset` units from its place without moving its neighbours.
void App::slide_workspace_tab(Rid pill, float offset) {
    if (!Rwidget_is_valid(pill)) return;
    Rslot_set_padding(pill, offset, 0.0f, -offset, 0.0f);
    if (offset == 0.0f) workspace_slides_.erase(pill);
    else workspace_slides_[pill] = offset;
}

int App::workspace_tab_drag(Rid pill, const REvent* event) {
    auto& drag = workspace_drag_;
    const auto rect_of = [](Rid widget) {
        std::array<float, 4> r{};
        Rwidget_get_rect(widget, &r[0], &r[1], &r[2], &r[3]);
        return r;
    };
    if (event->type == R_EVENT_MOUSE_DOWN && event->button == R_MOUSE_LEFT) {
        workspace_drag_click_ = false;
        const auto slide = workspace_slides_.find(pill);
        const float left = rect_of(pill)[0];
        drag = {};
        drag.pill = pill;
        drag.armed = true;
        drag.press_x = event->x;
        drag.grab = event->x - left;
        drag.rest = left - (slide == workspace_slides_.end() ? 0.0f : slide->second);
        drag.tabs = session_.tabs().size();
        return R_FALSE;
    }
    if (!drag.armed || drag.pill != pill) return R_FALSE;
    if (event->type == R_EVENT_MOUSE_UP && event->button == R_MOUSE_LEFT) {
        const bool moving = drag.moving, moved = drag.moved;
        drag = {};
        if (moving) {
            workspace_drag_click_ = true;  // cleared by the click this release makes, or the next frame
            if (moved) save_session();
            Rwindow_request_redraw(window_);
        }
        return R_FALSE;  // the button lets go of the mouse
    }
    if (event->type != R_EVENT_MOUSE_MOVE) return R_FALSE;
    if (!drag.moving && std::abs(event->x - drag.press_x) < 6.0f) return R_FALSE;
    auto at = std::find(workspace_pills_.begin(), workspace_pills_.end(), pill);
    // The strip's tabs in the session's order: today's solo is among the session's tabs but is the
    // tab before the strip, so the strip's k-th tab is the session's k-th that is not solo.
    const auto places = [this] {
        std::vector<int> found;
        const auto& tabs = session_.tabs();
        for (int i = 0; i < static_cast<int>(tabs.size()); ++i) if (!solo_pinned(tabs[static_cast<size_t>(i)])) found.push_back(i);
        return found;
    };
    if (at == workspace_pills_.end() || workspace_pills_.size() != places().size()) return R_FALSE;
    drag.moving = true;
    workspace_lifted_ = pill;

    constexpr float kSpacing = 10.0f;  // workspace.tabs in main.xml
    const auto strip = id("workspace.tabs");
    const auto row = rect_of(strip);
    const float width = rect_of(pill)[2];
    const float left = std::clamp(event->x - drag.grab, row[0], std::max(row[0], row[0] + row[2] - width));
    // Trades places with `other`, its neighbour on the right (+1) or the left (-1). The neighbour
    // is the one taken out and put back: the dragged tab stays in the tree and keeps the mouse.
    const auto trade = [&](int step) {
        const int from = static_cast<int>(at - workspace_pills_.begin()), to = from + step;
        const auto other = workspace_pills_[static_cast<size_t>(to)];
        const float other_width = rect_of(other)[2];
        Rwidget_insert_child(strip, other, from);
        std::swap(workspace_pills_[static_cast<size_t>(from)], workspace_pills_[static_cast<size_t>(to)]);
        at = workspace_pills_.begin() + to;
        const auto place = places();
        session_.move(place[static_cast<size_t>(from)], place[static_cast<size_t>(to)]);
        const auto slide = workspace_slides_.find(other);
        const float before = slide == workspace_slides_.end() ? 0.0f : slide->second;
        const float sign = static_cast<float>(step);
        slide_workspace_tab(other, Raccessibility_get_reduce_motion() ? 0.0f : before + sign * (width + kSpacing));
        drag.rest += sign * (other_width + kSpacing);
        drag.moved = true;
    };
    while (at + 1 != workspace_pills_.end() &&
           left + width > drag.rest + width + kSpacing + rect_of(*(at + 1))[2] * 0.5f) trade(1);
    while (at != workspace_pills_.begin() && left < drag.rest - kSpacing - rect_of(*(at - 1))[2] * 0.5f) trade(-1);
    if (drag.moved) {
        // The buttons know their tab by its index.
        const auto renumber = [](auto&& self, Rid widget, void* handle) -> void {
            if (Rwidget_get_type(widget) == R_WIDGET_BUTTON) Rwidget_set_user_handle(widget, handle);
            for (int i = 0; i < Rwidget_get_child_count(widget); ++i) self(self, Rwidget_get_child(widget, i), handle);
        };
        const auto place = places();
        for (size_t i = 0; i < workspace_pills_.size() && i < place.size(); ++i)
            renumber(renumber, workspace_pills_[i], reinterpret_cast<void*>(static_cast<std::uintptr_t>(place[i])));
    }
    slide_workspace_tab(pill, left - drag.rest);
    Rwindow_request_redraw(window_);
    return R_TRUE;
}

// Once a frame: tabs that are out of their place ease into it, all but the one being held.
void App::settle_workspace_tabs() {
    const auto now = std::chrono::steady_clock::now();
    const float elapsed = std::min(0.05f, std::chrono::duration<float>(now - std::exchange(workspace_slide_at_, now)).count());
    workspace_drag_click_ = false;
    // The held tab covers what it passes over: a neighbour under it fades, name and all, and
    // comes back as it slides clear.
    if (Rwidget_is_valid(workspace_lifted_)) {
        const bool settled = !workspace_drag_.moving && workspace_slides_.empty();
        float x, y, w, h;
        Rwidget_get_rect(workspace_lifted_, &x, &y, &w, &h);
        for (const auto pill : workspace_pills_) {
            float px, py, pw, ph;
            Rwidget_get_rect(pill, &px, &py, &pw, &ph);
            const float overlap = std::min(x + w, px + pw) - std::max(x, px);
            const bool clear = settled || pill == workspace_lifted_;
            Rwidget_set_opacity(pill, clear ? 1.0f : 1.0f - std::clamp(overlap / 12.0f, 0.0f, 1.0f));
        }
        if (settled) workspace_lifted_ = R_INVALID_ID;
    }
    // Another tab was dragged to the front: the strip is made again around it.
    if (!workspace_drag_.moving && workspace_slides_.empty() && !workspace_pills_.empty() && workspace_pills_.front() != workspace_first_.pill) workspace_tabs_dirty_ = true;
    fit_first_tab();
    if (workspace_slides_.empty()) return;
    const float keep = Raccessibility_get_reduce_motion() ? 0.0f : std::exp(-elapsed * 18.0f);
    const auto slides = workspace_slides_;
    for (const auto& [pill, offset] : slides) {
        if (workspace_drag_.moving && pill == workspace_drag_.pill) continue;
        const float next = offset * keep;
        slide_workspace_tab(pill, std::abs(next) < 0.4f ? 0.0f : next);
    }
    Rwindow_request_redraw(window_);
}

void App::save_session() {
    try {
        session_.save();
    } catch (const std::exception& error) {
        set_status(std::string("Open workspaces could not be saved · ") + error.what());
    }
}

// Makes a root the live workspace. Only one workspace runs at a time, so leaving one that is
// working stops its run; the user confirms that first.
bool App::show_workspace(const std::filesystem::path& root) {
    if (workspace_.root() == root) return true;
    // (a folder that is not there is not opened: what Stellar keeps would make an empty one in its place)
    if (std::error_code missing; !std::filesystem::is_directory(root, missing)) {
        Rmessage_box(window_, "That folder is not there", (root.string() + "\nIt was moved, renamed or is on a disk that is not connected.").c_str(), R_MESSAGE_OK);
        return false;
    }
    // Everything that can refuse the switch is settled before a run is moved to the background.
    if (compare_.busy()) {
        set_status("A comparison is running · stop it or wait before switching workspace");
        return false;
    }
    if (endurance_.busy() && endurance_store_.root() != root) {
        set_status("A mission is in flight · stop it or wait before switching workspace");
        return false;
    }
    if (!can_discard_code() || !flush_autosave()) return false;
    std::string left;
    if (lead_process_->running() || wiki_process_->running()) {
        if (active_mission_id_.empty()) {
            left = workspace_.name();
            detach_run();
        } else {
            // A run inside a mission worktree is tied to that worktree's view and cannot follow a tab.
            const auto message = workspace_.name() + " is working in an isolated worktree. Switching workspace stops this run; the conversation and its checkpoint are kept.";
            if (!confirm("Stop the current run?", message, "Stop and switch", true)) return false;
        }
    }
    remember_place();
    active_mission_id_.clear();
    selected_mission_id_.clear();
    switching_workspace_tab_ = true;
    open_workspace_path(root);
    switching_workspace_tab_ = false;
    if (workspace_.root() != root) return false;
    const auto waiting = std::find_if(detached_runs_.begin(), detached_runs_.end(), [&](const auto& run) { return run->root == root; });
    if (waiting != detached_runs_.end()) {
        const auto run = std::move(*waiting);
        detached_runs_.erase(waiting);
        attach_run(*run);
    }
    restore_place();
    set_status("Opened " + workspace_.root().string());
    if (!left.empty()) set_status(left + " keeps working in the background · its tab shows the progress");
    workspace_tabs_dirty_ = true;
    return true;
}

App::DetachedRun* App::detached_run(const std::filesystem::path& root) {
    const auto found = std::find_if(detached_runs_.begin(), detached_runs_.end(), [&](const auto& run) { return run->root == root; });
    return found == detached_runs_.end() ? nullptr : found->get();
}

// Moves the run of the workspace on screen to the background. The caller switches workspace next.
void App::detach_run(bool encore) {
    auto run = std::make_unique<DetachedRun>();
    run->root = workspace_.root();
    run->curating = !lead_process_->running();
    run->started = run_started_;
    run->thread_id = current_thread_id_;
    run->session_id = session_id_;
    run->title = run_title_;
    run->harness = harness_;
    run->agent = lead_agent_;
    run->run_harness = run_harness_;
    run->run_mode = run_mode_;
    run->last_prompt = last_prompt_;
    run->last_images = last_images_;
    run->queued_prompt = queued_prompt_;
    run->queued_images = queued_images_;
    run->queued_tesseract = queued_tesseract_;
    run->queued_tesseract_context = queued_tesseract_context_;
    run->run_tesseract = run_tesseract_;
    run->run_tesseract_context = run_tesseract_context_;
    run->cost_usd = run_cost_usd_;
    run->input_tokens = run_input_tokens_;
    run->output_tokens = run_output_tokens_;
    run->usage_reported = run_usage_reported_;
    run->notification_id = active_run_notification_id_;
    if (run->curating) {
        run->wiki = std::move(wiki_process_);
        wiki_process_ = std::make_unique<HostedRun>(*core_);
        run->wiki_output = wiki_output_;
    } else {
        // The conversation as it was when the prompt was sent: the replay adds the rest again.
        run->events = std::move(run_events_);
        run->tools = std::exchange(run_tools_, {});
        run->messages.assign(thread_messages_.begin(), thread_messages_.begin() + static_cast<std::ptrdiff_t>(std::min(run_message_base_, thread_messages_.size())));
        run->transcript = transcript_text_.substr(0, std::min(run_transcript_base_, transcript_text_.size()));
        run->lead = std::move(lead_process_);
        lead_process_ = std::make_unique<HostedRun>(*core_);
        // The checkpoint stays open; it is finished when the run is opened again or its tab closes.
        run->checkpoint_id = active_checkpoint_id_;
        active_checkpoint_id_.clear();
        active_checks_.clear();
    }
    run_events_.clear();
    // Encore keeps a chat working while another is on screen, in the same workspace.
    if (encore) encore_runs_.push_back(std::move(run));
    else detached_runs_.push_back(std::move(run));
}

// Brings a background run back on screen in the workspace that was just opened.
void App::attach_run(DetachedRun& run) {
    harness_ = run.harness;
    lead_agent_ = run.agent;
    run_harness_ = run.run_harness;
    run_mode_ = run.run_mode;
    Rcombo_box_set_selected(id("harness"), static_cast<int>(harness_));
    Rcombo_box_set_selected(id("settings.harness"), static_cast<int>(harness_));
    Rcombo_box_set_selected(id("run.mode"), static_cast<int>(run_mode_));
    run_tools_ = run.tools;
    last_prompt_ = run.last_prompt;
    last_images_ = run.last_images;
    queued_prompt_ = run.queued_prompt;
    queued_images_ = run.queued_images;
    queued_tesseract_ = run.queued_tesseract;
    queued_tesseract_context_ = run.queued_tesseract_context;
    run_tesseract_ = run.run_tesseract;
    run_tesseract_context_ = run.run_tesseract_context;
    // Time spent finished and unopened is not run time.
    run_started_ = run.started;
    if (run.finished) run_started_ += std::chrono::steady_clock::now() - run.finished_at;
    const auto lock_setup = [this] {
        for (const char* control : {"harness", "run.mode", "model.select", "effort.select"}) Rwidget_set_enabled(id(control), R_FALSE);
    };
    if (run.curating) {
        if (current_thread_id_ != run.thread_id) open_thread(run.thread_id);
        run_cost_usd_ = run.cost_usd;
        run_input_tokens_ = run.input_tokens;
        run_output_tokens_ = run.output_tokens;
        run_usage_reported_ = run.usage_reported;
        run_receipt_unrecorded_ = false;
        run_receipt_active_ = true;
        active_run_notification_id_ = run.notification_id;
        refresh_run_receipt();
        wiki_output_ = run.wiki_output;
        wiki_process_ = std::move(run.wiki);
        lock_setup();
        set_run_state("KNOWLEDGE REVIEW");
        set_current_action("Reviewing knowledge");
        update_queue();
        if (run.finished && std::none_of(run.wiki_events.begin(), run.wiki_events.end(), [](const auto& event) { return event.kind == EventKind::RunFinished; })) {
            ClaudeEvent ended;
            ended.kind = EventKind::RunFinished;
            ended.is_error = true;
            ended.text = "the curator ended without reporting a result";
            run.wiki_events.push_back(ended);
        }
        for (const auto& event : run.wiki_events) handle_wiki_event(event);
        return;
    }

    current_thread_id_ = run.thread_id;
    session_id_ = run.session_id;
    transcript_text_ = run.transcript;
    run_title_ = run.title;
    thread_messages_ = run.messages;
    clear_transcript();
    latest_close_index_ = static_cast<size_t>(-1);
    render_thread_messages(nullptr);
    transcript_follow_frames_ = 3;
    transcript_jump_ = true;
    Rlabel_set_text(id("run.title"), shortened(run_title_, 36).c_str());
    Rwidget_set_tooltip(id("run.title"), run_title_.c_str());
    update_context_summary();
    active_checkpoint_id_ = run.checkpoint_id;
    current_message_ = R_INVALID_ID;
    pending_message_ = R_INVALID_ID;
    activity_expander_ = R_INVALID_ID;
    activity_failed_label_ = R_INVALID_ID;
    retire_run_close();
    activity_rows_ = R_INVALID_ID;
    current_text_.clear();
    tool_activity_status_.clear();
    tool_started_.clear();
    activity_kinds_.clear();
    active_checks_.clear();
    activity_count_ = 0;
    activity_failed_ = 0;
    saw_delta_ = false;
    last_run_failed_ = false;
    reset_graph();
    Rnode_graph_set_node_active(id("graph"), lead_node_, R_TRUE);
    set_node_role(id("graph"), lead_node_, Rwindow_get_content(window_), R_COLOR_ACCENT);
    Rnode_graph_set_node_badge(id("graph"), lead_node_, "run");
    Rlabel_set_text(Rwidget_get_child(Rnode_graph_get_node_content(id("graph"), lead_node_), 0), "LEAD · RUNNING");
    Rnode_graph_set_flow_visible(id("graph"), R_TRUE);
    Rwidget_set_visibility(id("run.retry"), R_COLLAPSED);
    hide_error_retry();
    Rwidget_set_visibility(id("run.stop"), R_VISIBLE);
    lock_setup();
    set_run_state("RUNNING");
    run_cost_usd_ = -1.0;
    run_input_tokens_ = 0;
    run_output_tokens_ = 0;
    reset_turn_record();
    run_usage_reported_ = false;
    run_receipt_unrecorded_ = false;
    run_receipt_active_ = true;
    refresh_run_receipt();
    set_current_action("Starting the agent");
    show_pending("STARTING", std::string(harness_name()) + " process launched · waiting for the session…");
    lead_process_ = std::move(run.lead);
    update_queue();
    run_message_base_ = thread_messages_.size();
    reaction_open_ = true;   // the run's first answer may react to the message
    run_transcript_base_ = transcript_text_.size();
    auto events = std::move(run.events);
    if (run.finished && std::none_of(events.begin(), events.end(), [](const auto& event) { return event.kind == EventKind::RunFinished; })) {
        ClaudeEvent ended;
        ended.kind = EventKind::RunFinished;
        ended.is_error = true;
        ended.text = "The agent process ended without reporting a result.";
        ended.detail = "no result reported";
        events.push_back(ended);
    }
    run_events_.clear();
    for (const auto& event : events) {
        run_events_.push_back(event);
        handle_lead_event(event);
    }
    displayed_elapsed_seconds_ = -1;
    refresh_threads();
}

void App::pump_detached_runs() {
    const auto now = std::chrono::steady_clock::now();
    for (auto* runs : {&detached_runs_, &encore_runs_})
    for (auto& run : *runs) {
        if (run->finished) continue;
        auto& process = run->curating ? run->wiki : run->lead;
        auto& events = run->curating ? run->wiki_events : run->events;
        // Read the state before draining: a process reports its last event before it exits.
        const bool exited = !process->running();
        for (auto& event : process->drain()) {
            if (event.kind == EventKind::RunFinished) {
                run->finished = true;
                run->failed = event.is_error;
            }
            const bool here = run->root == workspace_.root();
            if (!run->curating) {
                // Its steps are told apart wherever the person is.
                if (!here && !run->recorder) run->recorder = std::make_unique<CheckpointStore>(run->root);
                record_run_step(event, run->checkpoint_id, run->tools, here ? nullptr : run->recorder.get());
                if (here) follow_hands(event);
            }
            events.push_back(std::move(event));
        }
        if (!run->finished && exited) run->finished = run->failed = true;
        if (run->finished) {
            run->finished_at = now;
            workspace_tabs_dirty_ = true;
            const auto name = run->root.filename().string();
            if (runs == &encore_runs_) {
                const auto title = shortened(run->title.empty() ? std::string("A chat") : run->title, 40);
                set_status(run->failed ? title + " failed · focus it for details" : title + " finished · focus it to review");
                threads_dirty_ = true;
                continue;
            }
            set_status(run->failed ? name + " failed in the background · open its tab for details"
                : run_asks(*run) ? name + " needs your answer · open its tab"
                : run->curating ? name + " finished its knowledge review in the background"
                : name + " finished in the background · open its tab to review");
            continue;
        }
        const int seconds = static_cast<int>(std::chrono::duration<double>(now - run->started).count());
        if (seconds != run->shown_seconds && Rwidget_is_valid(run->timer_label)) {
            run->shown_seconds = seconds;
            Rlabel_set_text(run->timer_label, clock_text(seconds).c_str());
        }
    }
}

void App::finalize_detached_run(DetachedRun& run) {
    if (run.wiki) run.wiki->stop();
    if (!run.lead) return;  // a knowledge review leaves nothing behind when it is dropped
    for (auto& event : run.lead->drain()) run.events.push_back(std::move(event));
    run.lead->stop();
    const auto digest = digest_run(run.events);
    try {
        ThreadStore threads(run.root);
        threads.load();
        ConversationThread thread;
        if (const auto* saved = threads.find(run.thread_id)) thread = *saved;
        thread.id = run.thread_id;
        thread.title = run.title.empty() ? "New conversation" : run.title;
        thread.session_id = digest.session_id.empty() ? run.session_id : digest.session_id;
        thread.harness = run.harness;
        thread.agent = run.agent;
        thread.messages = run.messages;
        if (!digest.reaction.empty()) {
            for (auto it = thread.messages.rbegin(); it != thread.messages.rend(); ++it) {
                if (it->user) { it->reaction = digest.reaction; break; }
            }
        }
        thread.messages.insert(thread.messages.end(), digest.messages.begin(), digest.messages.end());
        thread.transcript = run.transcript + digest.transcript;
        thread.updated_at = std::time(nullptr);
        if (!thread.id.empty() && !thread.messages.empty()) {
            threads.upsert(std::move(thread));
            threads.save();
        }
        if (!run.checkpoint_id.empty()) {
            CheckpointStore(run.root).finish(run.checkpoint_id, !digest.finished ? "stopped" : digest.failed ? "error" : "complete", {});
        }
    } catch (const std::exception&) {
        // The workspace may be gone; there is nowhere left to record the run.
    }
}

// The wiki and the missions of a project that keeps them in git move only when asked: the team sees
// it as files that changed place.
void App::tell_moved_folders() {
    // The runtime prepares the same workspace, and may have come first.
    const auto& moved = workspace_.moved_folders().empty() ? core_->workspace().moved_folders() : workspace_.moved_folders();
    if (moved.empty()) return;
    std::string names;
    for (const auto& folder : moved) names += (names.empty() ? "" : " and ") + folder + "/";
    notify_event("Stellar · Files moved into .stellar", names + " of " + workspace_.name() + " are now in its .stellar folder, out of the way of the project's own files.", false, "run", "agent");
}

void App::gather_stellar_files() {
    const auto tracked = tracked_stellar_folders(workspace_.root());
    if (tracked.empty()) return set_status("Everything Stellar made here is already in .stellar");
    if (lead_process_->running() || wiki_process_->running() || !encore_runs_.empty() || endurance_.busy()) return set_status("Wait for the runs of this workspace to finish first");
    if (!flush_autosave()) return;
    std::string names;
    for (const auto& folder : tracked) names += (names.empty() ? "" : " and ") + folder + "/";
    if (!confirm("Move into .stellar?", "Git tracks " + names + " in this project. What Stellar made there moves into .stellar, and git shows it as a change for you to commit. If the project ignores .stellar, it stops being shared with your team until you allow it there.", "Move into .stellar", false)) return;
    try {
        workspace_.gather_folders();
        refresh_workspace();
        reload_endurance_workflows();
        refresh_knowledge();
        set_status("Moved into .stellar · git shows the change");
    } catch (const std::exception& error) {
        set_status(std::string("They could not be moved · ") + error.what());
    }
}

void App::open_from_shell(const std::filesystem::path& folder) {
    if (splash_.active()) dismiss_splash();
    std::error_code error;
    // `stellar solo`: a chat on solo's wall that works in the folder.
    if (const auto asked = folder.string(); asked.rfind("solo:", 0) == 0) {
        solo_from_shell(asked.substr(5));
        Rwindow_focus(window_);
        return;
    }
    if (!folder.empty() && std::filesystem::is_directory(folder, error)) {
        if (const int open = session_.find(SessionStore::normalize(folder)); open >= 0) activate_workspace_tab(open);
        else open_workspace_tab(folder);
    }
    Rwindow_focus(window_);
}

void App::open_workspace_tab(const std::filesystem::path& path) {
    const auto root = SessionStore::normalize(path);
    if (session_.find(root) < 0 && session_.tabs().size() >= SessionStore::max_tabs) {
        set_status("Close a workspace tab before opening another");
        return;
    }
    if (!show_workspace(root)) return;
    session_.open(root);
    // (the start place is done with once there is somewhere to work)
    if (const auto start = SessionStore::normalize(SessionStore::start_place()); root != start)
        if (const int at = session_.find(start); at >= 0 && session_.tabs().size() > 1) session_.close(at), session_.open(root);
    save_session();
    workspace_tabs_dirty_ = true;
}

void App::activate_workspace_tab(int index) {
    if (index < 0 || index >= static_cast<int>(session_.tabs().size()) || index == session_.active()) return;
    const auto root = session_.tabs()[static_cast<size_t>(index)];
    std::error_code error;
    if (!std::filesystem::is_directory(root, error)) {
        set_status(root.string() + " no longer exists · close its tab");
        return;
    }
    const int from = session_.active();
    if (!show_workspace(root)) return;
    // The new workspace glides in from the side of its tab, as the tab's glue moves there,
    // instead of replacing the old one in a single frame.
    // Only the page moves: the panes beside it may have just been shown or folded by the
    // workspace's profile, and they change at once.
    if (!Raccessibility_get_reduce_motion()) Rwidget_play_transition(id("center.tabs"), index > from ? R_TRANSITION_SLIDE_LEFT : R_TRANSITION_SLIDE_RIGHT, 0.0f);
    session_.activate(index);
    save_session();
    workspace_tabs_dirty_ = true;
}

void App::close_workspace_tab(int index) {
    const int count = static_cast<int>(session_.tabs().size());
    if (index < 0 || index >= count) return;
    if (count < 2) {
        set_status("Open another workspace before closing this one");
        return;
    }
    const auto closed = session_.tabs()[static_cast<size_t>(index)];
    finalize_encore_runs(closed);
    if (auto* background = detached_run(closed)) {
        if (!background->finished) {
            const auto message = closed.filename().string() + " is still working in the background. Closing its tab stops the run; the answers so far and its checkpoint are kept.";
            if (!confirm("Stop the background run?", message, "Stop and close", true)) return;
        }
        finalize_detached_run(*background);
        detached_runs_.erase(std::find_if(detached_runs_.begin(), detached_runs_.end(), [&](const auto& run) { return run.get() == background; }));
    }
    if (index == session_.active()) {
        if ((lead_process_->running() || wiki_process_->running()) && active_mission_id_.empty()) {
            const auto message = closed.filename().string() + " is still working. Closing its tab stops the run; the answers so far and its checkpoint are kept.";
            if (!confirm("Stop the current run?", message, "Stop and close", true)) return;
        }
        // The neighbour on the left takes over, as SessionStore::close selects it.
        if (!show_workspace(session_.tabs()[static_cast<size_t>(index > 0 ? index - 1 : 1)])) return;
        // Switching moved the run to the background; with its tab gone it ends here.
        if (auto* left = detached_run(closed)) {
            finalize_detached_run(*left);
            detached_runs_.erase(std::find_if(detached_runs_.begin(), detached_runs_.end(), [&](const auto& run) { return run.get() == left; }));
        }
    }
    session_.close(index);
    save_session();
    workspace_tabs_dirty_ = true;
    set_status("Closed " + closed.filename().string() + " · reopen it from the + menu");
}

void App::cycle_workspace_tab(int delta) {
    const int count = static_cast<int>(session_.tabs().size());
    if (count < 2) return;
    activate_workspace_tab((session_.active() + delta + count) % count);
}

// The + menu: the doors, the recent workspace roots, and the open tabs while they are folded into
// one button. It is the palette in its fourth shape (refresh_spaces_menu); pressed again, it closes.
void App::open_workspace_menu() {
    if (Rwidget_get_visibility(id("command.palette")) == R_VISIBLE && palette_mode_ == PaletteMode::Spaces) return close_palette();
    open_palette(PaletteMode::Spaces);
}

void App::open_workspace_path(const std::filesystem::path& path) {
    if (compare_.busy()) {
        set_status("A comparison is running · stop it or wait before switching workspace");
        return;
    }
    // Workflows and comparisons belong to the workspace, not to a mission worktree inside it, so
    // they follow a tab change and stay put when a mission moves into or out of its worktree.
    const bool rebind = switching_workspace_tab_ && endurance_store_.root() != std::filesystem::absolute(path).lexically_normal();
    if (rebind && endurance_.busy()) {
        set_status("A mission is in flight · stop it or wait before switching workspace");
        return;
    }
    if (!can_discard_code() || !flush_autosave()) return;
    try {
        set_annotating(false);
        restore_notes();   // in this workspace's files, while it is the one open
        pump_recovery();
        save_thread();
        lead_process_->stop();
        finish_checkpoint("stopped");
        wiki_process_->stop();
        save_profile();
        // A proposal targets the old workspace's wiki; the new one reloads its own staged writes.
        proposal_.reset();
        SwitchClock clock;
        switch_clock = &clock;
        struct ClockEnd { SwitchClock& clock; const std::filesystem::path root; ~ClockEnd() { switch_clock = nullptr; clock.finish(root); } } clock_end{clock, path};
        workspace_ = Workspace(path);
        workspace_.initialize();
        switch_step("initialize");
        tell_moved_folders();
        selected_checkpoint_id_.clear();
        current_agent_ = current_note_ = -1;
        current_code_path_.clear();
        set_primary_live(id("code.save"), false);
        current_code_modified_ = current_agent_modified_ = current_note_modified_ = false;
        set_primary_live(id("note.save"), current_note_modified_);
        loading_code_ = loading_agent_ = loading_note_ = false;
        code_autosave_pending_ = agent_autosave_pending_ = note_autosave_pending_ = false;
        Rtext_editor_set_text(id("code.editor"), "");
        show_code_editor(false);
        recall_store_ = RecallStore(workspace_.root(), workspace_store());
        captain_workspace_changed();
        project_workspace_changed();
        browse_workspace_changed();
        notes_workspace_changed();
        refresh_workspace();
        seed_recall();
        switch_step("recall");
        tesseract_.open(workspace_.root() / ".stellar" / "tesseract.json");
        load_canvas_pages();
        Rwidget_invalidate(id("tesseract.canvas"));
        refresh_tesseract_chrome();
        switch_step("tesseract");
        load_profile();
        // A workspace's own navigation and context panes are there or not as it opens, without
        // their slide: sliding in over a page laid out a moment ago reads as a glitch.
        Rwidget_set_transition(id("left.sidebar"), R_TRANSITION_NONE, 0.0f);
        Rwidget_set_transition(id("right.sidebar"), R_TRANSITION_NONE, 0.0f);
        apply_profile();
        Rwidget_set_transition(id("left.sidebar"), R_TRANSITION_SLIDE_RIGHT, 0.0f);
        Rwidget_set_transition(id("right.sidebar"), R_TRANSITION_SLIDE_LEFT, 0.0f);
        // (setting a transition on a pane already shown plays it at once: the navigation slid in
        // again on every change of tab, which flickered. Only showing a pane plays it.)
        Rwidget_play_transition(id("left.sidebar"), R_TRANSITION_NONE, 0.0f);
        Rwidget_play_transition(id("right.sidebar"), R_TRANSITION_NONE, 0.0f);
        switch_step("profile");
        if (rebind) {
            endurance_store_ = EnduranceStore(workspace_.root());
            endurance_.refresh_preferences({profile_store_.data.kimi_model, profile_store_.data.kimi_effort,
                                            profile_store_.data.claude_model, profile_store_.data.claude_effort, vector_recall_, profile_store_.data.codex_model, profile_store_.data.codex_effort,
                                            profile_store_.data.antigravity_model, profile_store_.data.antigravity_effort});
            endurance_.rebind();
            core_->rebind(workspace_.root());
            if (share_) {
                // A share serves one workspace; it stops rather than switch under paired devices.
                if (share_->timer != R_INVALID_ID) Rtimer_destroy(share_->timer);
                share_.reset();
                set_status("Stopped sharing · the share served the previous workspace");
            }
            if (scheduler_lock_) scheduler_lock_->rebind(workspace_.root());
            next_scheduler_check_ = {};
            endurance_workflow_index_ = endurance_step_index_ = endurance_run_index_ = -1;
            reload_endurance_workflows();
            compare_.load();
            if (!compare_configs_.empty()) {
                refresh_compare_history();
                refresh_compare();
            }
        }
        switch_step("workflows");
        reset_session();
        switch_step("reset");
        if (const auto* latest = thread_store_.latest()) open_thread(latest->id);
        switch_step("open-chat");
        load_encore();
        switch_step("encore");
        open_agent(0);
        open_note(0);
        switch_step("open-agent+note");
        Rwindow_set_title(window_, ("Stellar — " + workspace_.name()).c_str());
        set_status("Opened " + workspace_.root().string());
    } catch (const std::exception& error) {
        Rmessage_box(window_, "Cannot open workspace", error.what(), R_MESSAGE_OK);
    }
}

void App::refresh_missions() {
    if (active_mission_id_.empty() && mission_store_.workspace() != workspace_.root()) {
        mission_store_ = GitMissionStore(workspace_.root());
    }
    mission_store_.load();
    loading_missions_ = true;
    Rcombo_box_clear_items(id("mission.repo"));
    mission_repository_rows_.clear();
    for (const auto& repository : repositories_) {
        mission_repository_rows_.push_back(repository.string());
        const auto label = repository == workspace_.root() ? workspace_.name() + " (root)" : repository.filename().string();
        Rcombo_box_add_item(id("mission.repo"), label.c_str());
    }
    Rcombo_box_set_selected(id("mission.repo"), repositories_.empty() ? -1 : 0);
    if (!active_mission_id_.empty()) {
        if (const auto* active = mission_store_.find(active_mission_id_)) {
            Rlabel_set_text(id("mission.summary"), ("Working in the worktree " + worktree_label(*active) + " · " + active->title).c_str());
        }
    } else {
        Rlabel_set_text(id("mission.summary"), "Each one is a checkout of its own in .stellar/wt, cut from a branch and landed back on it when you say.");
    }

    // The worktrees as cards, grouped by what they wait for: those to read first, those that have landed last.
    const auto cards = id("mission.cards");
    Rwidget_clear_children(cards);
    mission_rows_.clear();
    const auto capsule = [&](Rid parent, const std::string& words, RColorRole role) {
        const auto pill = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_BORDER));
        Rborder_set_padding(pill, 8, 2, 8, 2);
        Rborder_set_corner_radius(pill, 9, 9, 9, 9);
        Rborder_set_outline(pill, 0, 0, 0, 0, 0);
        Rwidget_set_color_role(pill, R_COLOR_PANEL, role, 0.16f);
        Rwidget_set_hit_testable(pill, R_FALSE);
        Rslot_set_valign(pill, R_VALIGN_CENTER);
        const auto text = Rwidget_add_child(pill, Rlabel_create(words.c_str()));
        Rlabel_set_text_size(text, 12);
        colour_label(text, role);
        return pill;
    };
    const auto state_role = [](const std::string& words) {
        return words == "in review" ? R_COLOR_ACCENT : words == "ready" ? R_COLOR_SUCCESS : words == "running" ? R_COLOR_ACCENT
             : words == "partly applied" ? R_COLOR_WARNING : R_COLOR_TEXT_PLACEHOLDER;
    };
    static const std::pair<const char*, const char*> groups[] = {{"running", "Working"}, {"in review", "In review"}, {"partly applied", "Partly applied"}, {"ready", "Ready to land"}, {"landed", "Landed"}};
    // With none chosen the first to read is open: the page never stands with an empty half.
    if (!mission_store_.find(selected_mission_id_) && !lead_process_->running() && !wiki_process_->running()) {
        selected_mission_id_.clear();
        for (const auto& [state, heading] : groups) {
            for (const auto& mission : mission_store_.missions())
                if (selected_mission_id_.empty() && worktree_words(mission) == state) selected_mission_id_ = mission.id;
        }
    }
    for (const auto& [state, heading] : groups) {
        int count = 0;
        for (const auto& mission : mission_store_.missions()) if (worktree_words(mission) == state) ++count;
        if (count == 0) continue;
        const auto title = Rwidget_add_child(cards, Rlabel_create((std::string(heading) + " · " + std::to_string(count)).c_str()));
        Rwidget_set_class(title, "section");
        Rslot_set_padding(title, 4, mission_rows_.empty() ? 0 : 12, 0, 4);
        for (const auto& mission : mission_store_.missions()) {
            if (worktree_words(mission) != state) continue;
            const bool chosen = mission.id == selected_mission_id_;
            const int behind = worktree_landed(mission) ? 0 : mission_store_.behind(mission.id);
            const auto card = Rwidget_add_child(cards, controls::row_button(72.0f, 12.0f, chosen));
            Rwidget_set_metric(card, R_METRIC_CORNER_RADIUS, 12.0f);
            Rwidget_set_tooltip(card, mission.title.c_str());
            Rwidget_set_accessible_name(card, (mission.title + ", " + state + ", " + worktree_label(mission) + (behind > 0 ? ", behind " + std::to_string(behind) : std::string())).c_str());
            const auto lines = Rwidget_add_child(card, Rwidget_create(R_WIDGET_VBOX));
            Rpanel_set_spacing(lines, 3);
            Rwidget_set_hit_testable(lines, R_FALSE);
            Rslot_set_halign(lines, R_HALIGN_FILL);
            Rslot_set_valign(lines, R_VALIGN_CENTER);
            const auto top = Rwidget_add_child(lines, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(top, 6);
            capsule(top, state, state_role(state));
            if (behind > 0) capsule(top, "behind " + std::to_string(behind), R_COLOR_WARNING);
            const auto gap = Rwidget_add_child(top, Rwidget_create(R_WIDGET_SPACER));
            Rslot_set_fill(gap, 1.0f);
            const auto age = Rwidget_add_child(top, Rlabel_create(time_ago(mission.applied_at > 0 ? mission.applied_at : mission.created_at).c_str()));
            Rlabel_set_text_size(age, 12);
            Rwidget_set_class(age, "muted");
            Rslot_set_valign(age, R_VALIGN_CENTER);
            const auto name = Rwidget_add_child(lines, Rlabel_create(mission.title.empty() ? mission.id.c_str() : mission.title.c_str()));
            Rlabel_set_text_size(name, 14);
            Rlabel_set_ellipsis(name, R_TRUE);
            const auto where = Rwidget_add_child(lines, Rlabel_create(worktree_label(mission).c_str()));
            Rlabel_set_font(where, Rfont_get_monospace());
            Rlabel_set_text_size(where, 11);
            Rwidget_set_class(where, "muted");
            Rlabel_set_ellipsis(where, R_TRUE);
            Rwidget_set_user_handle(card, reinterpret_cast<void*>(static_cast<std::uintptr_t>(mission_rows_.size())));
            mission_rows_.push_back(mission.id);
            Rbutton_set_clicked_callback(card, [](Rid clicked, void* user) {
                auto& app = *static_cast<App*>(user);
                const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(clicked)));
                if (app.loading_missions_ || at >= app.mission_rows_.size()) return;
                // (reading it builds these cards again: after this press has ended)
                app.encore_pending_.push_back([&app, chosen = app.mission_rows_[at]] { app.review_mission(chosen); });
            }, this);
        }
    }
    const bool running = lead_process_->running() || wiki_process_->running();
    const auto* mission = mission_store_.find(selected_mission_id_);
    // Without a repository nothing here can work: one empty state replaces the form and the list.
    const bool has_repository = !repositories_.empty();
    Rwidget_set_visibility(id("mission.nogit"), has_repository ? R_COLLAPSED : R_VISIBLE);
    // Inside a task nothing can be created, so the form goes instead of sitting there disabled.
    Rwidget_set_visibility(id("mission.form"), has_repository && active_mission_id_.empty() ? R_VISIBLE : R_COLLAPSED);
    if (has_repository) Rwidget_set_visibility(id("mission.nogit.error"), R_COLLAPSED);
    if (!has_repository) mission = nullptr;
    Rwidget_set_visibility(id("mission.empty"), mission || !has_repository || !mission_rows_.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("mission.selection"), mission || !has_repository || mission_rows_.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("mission.columns"), mission_rows_.empty() || !has_repository ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("mission.detail"), mission ? R_VISIBLE : R_COLLAPSED);
    // The one chosen: its state and its name in the head, and one quiet line about it.
    Rwidget_clear_children(id("mission.head.state"));
    if (mission) {
        const auto words = worktree_words(*mission);
        capsule(id("mission.head.state"), words, state_role(words));
        Rlabel_set_text(id("mission.head.title"), (mission->title.empty() ? mission->id : mission->title).c_str());
        Rwidget_set_tooltip(id("mission.head.title"), mission->title.c_str());
        const int behind_now = worktree_landed(*mission) ? 0 : mission_store_.behind(mission->id);
        int added = 0, removed = 0;
        for (const auto& file : mission_files_) for (const auto& hunk : file.hunks) {
            std::istringstream body(hunk.body);
            for (std::string line; std::getline(body, line);) { if (!line.empty() && line[0] == '+') ++added; else if (!line.empty() && line[0] == '-') ++removed; }
        }
        const auto from = mission->origin == "chat" ? "from a chat" : mission->origin == "compare" ? "from Compare" : mission->origin == "mission" ? "from a mission" : mission->origin == "page" ? "made here" : "";
        std::string meta = worktree_label(*mission);
        if (*from) meta += std::string(" · ") + from;
        meta += " · " + time_ago(mission->created_at);
        if (!mission->base_branch.empty() && !worktree_landed(*mission))
            meta += behind_now > 0 ? " · " + std::to_string(behind_now) + (behind_now == 1 ? " commit" : " commits") + " behind " + mission->base_branch : " · up to date with " + mission->base_branch;
        if (!mission_files_.empty()) meta += " · " + std::to_string(mission_files_.size()) + (mission_files_.size() == 1 ? " file" : " files") + " +" + std::to_string(added) + " \xE2\x88\x92" + std::to_string(removed);
        Rlabel_set_text(id("mission.head.meta"), meta.c_str());
        Rwidget_set_tooltip(id("mission.head.meta"), meta.c_str());
    }
    // A task can be selected without Review (creating one, returning from one), so its diff is read
    // here once nothing is running, and again after every run since the run may have changed it.
    if (running || !mission) mission_diff_loaded_.clear();
    else if (mission->id != mission_diff_loaded_) {
        try {
            load_mission_diff(mission->id);
        } catch (const std::exception& error) {
            set_status(error.what());
        }
    }
    // With nothing left to apply there are no hunks to pick and Apply is not the call to action.
    const bool changes = mission && !worktree_landed(*mission) && !mission_hunk_ids_.empty();
    // Apply writes to the files checked out here, so it is the landing only for a worktree cut from
    // that branch; any worktree with a named base can land on it as one commit.
    const bool apply_here = mission && mission_store_.base_checked_out(mission->id);
    const bool named_base = mission && !mission->base_branch.empty();
    const int behind = mission && !worktree_landed(*mission) ? mission_store_.behind(mission->id) : 0;
    Rwidget_set_visibility(id("mission.land"), changes && named_base ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("mission.sync"), behind > 0 ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_enabled(id("mission.land"), changes && !running);
    Rwidget_set_enabled(id("mission.sync"), !running);
    if (named_base) {
        Rwidget_set_tooltip(id("mission.land"), ("Commit to " + mission->base_branch + ": land every change as one commit on it" +
            (apply_here ? " · the files here follow it" : " · the files checked out here stay as they are")).c_str());
        Rwidget_set_tooltip(id("mission.sync"), ("Sync with " + mission->base_branch + ": it has " + std::to_string(behind) +
            (behind == 1 ? " commit" : " commits") + " this worktree does not · replay it on them").c_str());
    }
    Rwidget_set_tooltip(id("mission.apply"), apply_here || !mission ? "Apply to workspace: bring every change of this worktree to the files here, uncommitted"
        : ("Apply to workspace: this worktree lands on " + mission->base_branch + ", which is not checked out here · commit to it instead").c_str());
    Rwidget_set_visibility(id("mission.apply_hunk"), changes && !mission_pick_hunk_.empty() ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("mission.files.scroll"), mission_files_.empty() ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_enabled(id("mission.repo"), active_mission_id_.empty() && !repositories_.empty());
    Rwidget_set_enabled(id("mission.title"), active_mission_id_.empty() && !repositories_.empty());
    // An empty drop-down offers nothing to choose.
    Rwidget_set_visibility(id("mission.repo.chip"), repositories_.empty() ? R_COLLAPSED : R_VISIBLE);
    mission_create_ready_ = active_mission_id_.empty() && !repositories_.empty() && !running && run_mode_ == RunMode::Build;
    Rwidget_set_enabled(id("mission.review"), mission && !running);
    set_primary_live(id("mission.apply"), changes && !running && apply_here);
    wear_icon("mission.apply", "keep", changes && !running && apply_here);   // (on the primary's fill its tick is in the fill's ink)
    Rwidget_set_enabled(id("mission.apply_hunk"), changes && !running && apply_here);
    Rwidget_set_enabled(id("mission.discard"), mission && !running);
    // A task left with Return can be entered again while it still has work to apply.
    Rwidget_set_visibility(id("mission.enter"), mission && mission->id != active_mission_id_ ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_enabled(id("mission.enter"), mission && !worktree_landed(*mission) && !running && active_mission_id_.empty());
    if (!mission) {
        Rtext_editor_set_text(id("mission.diff"), "");
        mission_files_.clear();
        mission_hunk_ids_.clear();
    }
    loading_missions_ = false;
}

// "Initialize Git here" in the empty state of Compare and Worktrees. Both need a repository with a
// first commit, since a worktree starts from one; on success the view it was pressed in goes to work.
void App::initialize_git(bool from_compare) {
    if (git_init_running_) return;
    git_init_running_ = true;
    git_init_from_compare_ = from_compare;
    for (const char* name : {"compare.nogit.init", "mission.nogit.init"}) set_action_enabled(name, false);
    Rwidget_set_visibility(id(from_compare ? "compare.nogit.error" : "mission.nogit.error"), R_COLLAPSED);
    controls::busy(id(from_compare ? "compare.nogit.init" : "mission.nogit.init"), "Initializing…");
    set_status("Creating the Git repository…");
    git_init_future_ = std::async(std::launch::async, [root = workspace_.root()]() -> std::string {
        try {
            initialize_repository(root);
        } catch (const std::exception& error) {
            return error.what();
        }
        return {};
    });
}

void App::finish_initialize_git(const std::string& error) {
    const bool from_compare = git_init_from_compare_;
    for (const char* name : {"compare.nogit.init", "mission.nogit.init"}) {
        controls::rested(id(name));
        set_action_enabled(name, true);
    }
    if (!error.empty()) {
        const auto error_label = id(from_compare ? "compare.nogit.error" : "mission.nogit.error");
        Rlabel_set_text(error_label, error.c_str());
        set_label_danger(error_label, true);
        Rwidget_set_visibility(error_label, R_VISIBLE);
        set_status("Git repository not created");
        return;
    }
    repositories_ = workspace_.repositories();
    refresh_missions();
    if (from_compare) open_compare();
    else Rwidget_focus(id("mission.title"));
    set_status("Git repository created · the first commit holds this folder's files");
}

void App::create_mission(const std::string& command_line) {
    if (!active_mission_id_.empty()) {
        set_status("Finish or return from the current worktree first");
        return;
    }
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish the current run before opening a worktree");
        return;
    }
    if (run_mode_ != RunMode::Build) {
        set_status("Worktrees require Build mode");
        return;
    }
    const auto repository = Rcombo_box_get_selected(id("mission.repo"));
    if (repository < 0 || repository >= static_cast<int>(mission_repository_rows_.size())) {
        set_status("Select a Git repository for the worktree");
        return;
    }
    try {
        const std::filesystem::path repo = mission_repository_rows_[repository];
        const auto defaults = worktree_defaults(mission_store_.workspace());
        // The base is named: "… on develop" when the repository has that branch, else wt.yaml's
        // base, else the branch checked out.
        const std::string written = Rtext_editor_get_text(id("mission.title"));
        const auto call = parse_worktree_call(written);
        WorktreeRequest request;
        request.origin = command_line.empty() ? "page" : "chat";
        std::string task = written;
        if (call.verb == WorktreeCall::Verb::Open && !call.base.empty() && mission_store_.has_branch(repo, call.base)) {
            request.base = call.base;
            task = call.plain;
        } else if (!defaults.base.empty() && mission_store_.has_branch(repo, defaults.base)) {
            request.base = defaults.base;
        }
        const auto mission = mission_store_.create(repo, task, request);
        active_mission_id_ = mission.id;
        selected_mission_id_ = mission.id;
        Rtext_editor_set_text(id("mission.title"), "");
        open_workspace_path(mission.worktree);
        if (workspace_.root() != mission.worktree) {
            active_mission_id_.clear();
            return;
        }
        // The card follows the task into the chat: a run's first message opens the conversation.
        const auto from = (mission.base_branch.empty() ? std::string("a detached HEAD") : mission.base_branch) + " @ " + mission.base_head.substr(0, 7);
        const auto opened = "Opened **" + mission.id + "** · this chat works there, and the workspace is untouched until it lands\n\nfrom " +
            from + " · branch `" + mission.branch + "` · `.stellar/wt/" + mission.id + "/`";
        if (defaults.setup.empty()) {
            start_with_prompt(mission.title);
            if (!command_line.empty()) command_card(command_line, opened, true, {});
        } else {
            start_worktree_setup(mission.worktree, defaults.setup, mission.title, command_line, opened);
        }
    } catch (const std::exception& error) {
        active_mission_id_.clear();
        set_status(error.what());
        if (command_line.empty()) Rmessage_box(window_, "Worktree not opened", error.what(), R_MESSAGE_OK);
        else command_card(command_line, error.what(), false, {});
    }
}

// Fills the diff and the hunk picker for one task. Throws what the store throws.
void App::load_mission_diff(const std::string& mission_id) {
    mission_diff_loaded_ = mission_id;
    mission_files_ = mission_store_.hunks(mission_id);
    mission_hunk_ids_.clear();
    for (const auto& file : mission_files_) for (const auto& hunk : file.hunks) mission_hunk_ids_.push_back(hunk.id);
    // The file that was open stays open when the same worktree is read again; else the first.
    bool kept = false;
    for (const auto& file : mission_files_) kept |= file.path == mission_pick_file_;
    if (!kept) mission_pick_file_ = mission_files_.empty() ? std::string() : mission_files_.front().path;
    if (std::find(mission_hunk_ids_.begin(), mission_hunk_ids_.end(), mission_pick_hunk_) == mission_hunk_ids_.end()) mission_pick_hunk_.clear();
    show_mission_pick();
}

// The files of the worktree chosen and, under the one open, its hunks; beside them the diff of what is chosen
// there only: a file, or one hunk of it, which can then be brought alone.
void App::show_mission_pick() {
    const auto list = id("mission.files");
    Rwidget_clear_children(list);
    const auto count = [](const DiffFile& file, const std::string& only) {
        std::pair<int, int> lines{0, 0};
        for (const auto& hunk : file.hunks) {
            if (!only.empty() && hunk.id != only) continue;
            std::istringstream body(hunk.body);
            for (std::string line; std::getline(body, line);) { if (!line.empty() && line[0] == '+') ++lines.first; else if (!line.empty() && line[0] == '-') ++lines.second; }
        }
        return lines;
    };
    const auto numbers = [&](Rid row, std::pair<int, int> lines) {
        const auto add = [&](const std::string& words, RColorRole role) {
            const auto label = Rwidget_add_child(row, Rlabel_create(words.c_str()));
            Rlabel_set_font(label, Rfont_get_monospace());
            Rlabel_set_text_size(label, 11);
            colour_label(label, role);
            Rslot_set_valign(label, R_VALIGN_CENTER);
        };
        if (lines.first > 0) add("+" + std::to_string(lines.first), R_COLOR_SUCCESS);
        if (lines.second > 0) add("\xE2\x88\x92" + std::to_string(lines.second), R_COLOR_DANGER);
    };
    const auto title = Rwidget_add_child(list, Rlabel_create(("Files · " + std::to_string(mission_files_.size())).c_str()));
    Rwidget_set_class(title, "section");
    Rslot_set_padding(title, 4, 0, 0, 4);
    std::string shown, text;
    mission_pick_rows_.clear();
    for (const auto& file : mission_files_) {
        const bool open = file.path == mission_pick_file_;
        const auto pick = [&](const std::string& path, const std::string& hunk, float height, bool chosen) {
            const auto row = Rwidget_add_child(list, controls::row_button(height, 8.0f, chosen));
            Rwidget_set_user_handle(row, reinterpret_cast<void*>(static_cast<std::uintptr_t>(mission_pick_rows_.size())));
            mission_pick_rows_.push_back({path, hunk});
            Rbutton_set_clicked_callback(row, [](Rid clicked, void* user) {
                auto& app = *static_cast<App*>(user);
                const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(clicked)));
                if (at >= app.mission_pick_rows_.size()) return;
                app.encore_pending_.push_back([&app, chosen = app.mission_pick_rows_[at]] {
                    app.mission_pick_file_ = chosen.first;
                    app.mission_pick_hunk_ = chosen.second;
                    app.show_mission_pick();
                    app.refresh_missions();
                });
            }, this);
            const auto line = Rwidget_add_child(row, Rwidget_create(R_WIDGET_HBOX));
            Rpanel_set_spacing(line, 6);
            Rwidget_set_hit_testable(line, R_FALSE);
            Rslot_set_halign(line, R_HALIGN_FILL);
            Rslot_set_valign(line, R_VALIGN_CENTER);
            return line;
        };
        const std::filesystem::path path(file.path);
        const auto row = pick(file.path, "", 34.0f, open && mission_pick_hunk_.empty());
        const auto icon = Rwidget_add_child(row, Rwidget_create(R_WIDGET_IMAGE));
        Rwidget_set_size(icon, 15.0f, 15.0f);
        Rimage_set_texture(icon, file_type_icon(file.path, false));
        Rslot_set_valign(icon, R_VALIGN_CENTER);
        const auto name = Rwidget_add_child(row, Rlabel_create(path.filename().string().c_str()));
        Rlabel_set_text_size(name, 13);
        Rlabel_set_ellipsis(name, R_TRUE);
        Rslot_set_fill(name, 1);
        Rslot_set_valign(name, R_VALIGN_CENTER);
        Rwidget_set_tooltip(Rwidget_get_parent(row), file.path.c_str());
        numbers(row, count(file, ""));
        if (!open) continue;
        shown = file.path;
        for (const auto& hunk : file.hunks) {
            const bool this_one = hunk.id == mission_pick_hunk_;
            if (mission_pick_hunk_.empty() || this_one) text += hunk.header + "\n" + hunk.body + (hunk.body.empty() || hunk.body.back() == '\n' ? "" : "\n");
            if (this_one) shown = file.path + " · " + hunk.header;
            if (file.hunks.size() < 2) continue;   // (one hunk is the file)
            const auto line = pick(file.path, hunk.id, 28.0f, this_one);
            Rslot_set_padding(Rwidget_get_parent(line), 20, 0, 0, 0);
            // "@@ -243,12 +243,12 @@ what it is in": the place, then the words after it.
            std::string where = hunk.header;
            const auto close = where.find("@@", 2);
            const std::string in = close == std::string::npos ? std::string() : where.substr(std::min(where.size(), where.find_first_not_of(' ', close + 2)));
            if (const auto plus = where.find('+'); plus != std::string::npos) where = "line " + where.substr(plus + 1, where.find_first_of(", @", plus + 1) - plus - 1);
            const auto label = Rwidget_add_child(line, Rlabel_create((in.empty() ? where : where + " · " + in).c_str()));
            Rlabel_set_text_size(label, 12);
            Rwidget_set_class(label, "muted");
            Rlabel_set_ellipsis(label, R_TRUE);
            Rslot_set_fill(label, 1);
            Rslot_set_valign(label, R_VALIGN_CENTER);
            numbers(line, count(file, hunk.id));
        }
        // (a file of one hunk: choosing the file is choosing the hunk, so it can be brought alone)
        if (file.hunks.size() == 1) mission_pick_hunk_ = file.hunks.front().id;
    }
    Rlabel_set_text(id("mission.shown"), mission_files_.empty() ? "No changes left in this worktree" : shown.c_str());
    Rwidget_set_tooltip(id("mission.shown"), shown.c_str());
    Rtext_editor_set_text(id("mission.diff"), text.c_str());
}

void App::review_mission(const std::string& mission_id) {
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish active work before reviewing a worktree's diff");
        return;
    }
    const auto* mission = mission_store_.find(mission_id);
    if (!mission) return;
    try {
        selected_mission_id_ = mission_id;
        Rlabel_set_text(id("mission.summary"), (mission->title + " · " + mission->status).c_str());
        load_mission_diff(mission_id);
        set_active_view(id("more.tabs"), 3);
        set_active_view(id("center.tabs"), 3);
        refresh_missions();
    } catch (const std::exception& error) {
        set_status(error.what());
        Rmessage_box(window_, "Cannot review worktree", error.what(), R_MESSAGE_OK);
    }
}

void App::apply_mission() {
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish active work before applying a worktree");
        return;
    }
    const auto* selected = mission_store_.find(selected_mission_id_);
    if (!selected) {
        set_status("Select a worktree to apply");
        return;
    }
    const auto mission = *selected;
    if (worktree_landed(mission)) {
        set_status("This worktree has already landed");
        return;
    }
    if (!confirm("Apply to workspace?", "Every change of this worktree goes to the files here, uncommitted. If a change here conflicts, nothing is written.",
            "Apply to workspace", false, mission.title, change_size(mission_store_.stats(mission.id)) + "  →  " + tilde_path(mission.repository))) return;
    work_on("mission.apply", "Applying…", [this, mission] {
        try {
            mission_store_.apply(mission.id);
            active_mission_id_.clear();
            // The workspace the task came from, which is not the repository when that is a child folder.
            open_workspace_path(mission_store_.workspace());
            selected_mission_id_ = mission.id;
            refresh_missions();
            set_status("Applied to the workspace · no commit or merge was created");
            notify_event("Stellar · Worktree applied", mission.title, false, "mission", "mission", mission.id);
        } catch (const std::exception& error) {
            set_status(error.what());
            Rmessage_box(window_, "Worktree not applied", error.what(), R_MESSAGE_OK);
        }
    }, true);
}

void App::apply_mission_hunk() {
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish active work before applying a hunk");
        return;
    }
    if (selected_mission_id_.empty() || std::find(mission_hunk_ids_.begin(), mission_hunk_ids_.end(), mission_pick_hunk_) == mission_hunk_ids_.end()) {
        set_status("Choose a hunk at the left to apply");
        return;
    }
    const auto hunk_id = mission_pick_hunk_;
    if (!confirm("Apply this hunk?", "Apply only this hunk to the workspace? Conflicts will stop the apply.", "Apply hunk", false)) return;
    work_on("mission.apply_hunk", "Applying…", [this, hunk_id] {
        try {
            mission_store_.apply_hunks(selected_mission_id_, {hunk_id});
            review_mission(selected_mission_id_);
            set_status("Hunk applied · the rest stays in the worktree");
        } catch (const std::exception& error) {
            set_status(error.what());
            Rmessage_box(window_, "Hunk not applied", error.what(), R_MESSAGE_OK);
        }
    });
}

void App::discard_mission() {
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish active work before dropping a worktree");
        return;
    }
    const auto* selected = mission_store_.find(selected_mission_id_);
    if (!selected) {
        set_status("Select a worktree to drop");
        return;
    }
    const auto mission = *selected;
    if (!confirm("Drop this worktree?", "Its checkout, its branch, its conversation and every change that has not landed are removed. This cannot be undone.",
            "Drop worktree", true, mission.title, change_size(mission_store_.stats(mission.id)) + "  ·  " + mission.branch)) return;
    work_on("mission.discard", "Discarding…", [this, mission] {
        try {
            if (active_mission_id_ == mission.id) {
                active_mission_id_.clear();
                open_workspace_path(mission_store_.workspace());
            }
            mission_store_.discard(mission.id);
            selected_mission_id_.clear();
            Rtext_editor_set_text(id("mission.diff"), "");
            refresh_missions();
            set_status("Worktree dropped");
        } catch (const std::exception& error) {
            set_status(error.what());
            Rmessage_box(window_, "Worktree not dropped", error.what(), R_MESSAGE_OK);
        }
    });
}

void App::return_from_mission() {
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish active work before returning to the original workspace");
        return;
    }
    const auto* active = mission_store_.find(active_mission_id_);
    if (!active) return;
    const auto mission = *active;
    active_mission_id_.clear();
    selected_mission_id_ = mission.id;
    open_workspace_path(mission_store_.workspace());
    set_status("Back in the workspace · the changes stay in the worktree");
}

// Opens the selected task's worktree again, with the conversation and checkpoints it kept.
void App::enter_mission() {
    if (lead_process_->running() || wiki_process_->running()) {
        set_status("Finish active work before opening a worktree");
        return;
    }
    if (!active_mission_id_.empty()) return;
    const auto* found = mission_store_.find(selected_mission_id_);
    if (!found) {
        set_status("Select a worktree to open");
        return;
    }
    const auto mission = *found;
    std::error_code error;
    if (!std::filesystem::is_directory(mission.worktree, error)) {
        set_status("This worktree's checkout no longer exists");
        return;
    }
    active_mission_id_ = mission.id;
    open_workspace_path(mission.worktree);
    if (workspace_.root() != mission.worktree) {
        active_mission_id_.clear();
        return;
    }
    set_status("Working in the worktree " + worktree_label(mission));
}

// The task's diff with Apply and Discard, from anywhere inside its worktree.
void App::open_active_mission_review() {
    if (active_mission_id_.empty()) return;
    set_sidebar_visibility(false, false);
    selected_mission_id_ = active_mission_id_;
    if (lead_process_->running() || wiki_process_->running()) {
        // The diff waits for the run; the page still shows which task this is.
        refresh_missions();
        set_active_view(id("more.tabs"), 3);
        set_active_view(id("center.tabs"), 3);
    }
    review_mission(active_mission_id_);
}

// While the workspace on screen is a task's worktree the header says so, names the task and
// offers the two ways out: its review and the workspace it came from. The tab keeps the
// workspace's name, because the task belongs to it.
void App::refresh_mission_chrome() {
    const bool busy = lead_process_->running() || wiki_process_->running();
    mission_chrome_state_ = active_mission_id_ + (busy ? "+" : "-") + run_title_;
    const auto* mission = active_mission_id_.empty() ? nullptr : mission_store_.find(active_mission_id_);
    // A task's first conversation is titled after the task; the header says the name once.
    const bool repeated = mission && run_title_ == shortened(conversation_title(mission->title), 48);
    Rwidget_set_visibility(id("run.title"), compact_interface_ || repeated ? R_COLLAPSED : R_VISIBLE);
    const auto visibility = mission ? R_VISIBLE : R_COLLAPSED;
    Rwidget_set_visibility(id("mission.state"), visibility);
    Rwidget_set_visibility(id("mission.name"), mission && !compact_interface_ ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("mission.header.review"), visibility);
    Rwidget_set_visibility(id("mission.header.return"), visibility);
    if (!mission) return;
    Rlabel_set_text(id("mission.name"), shortened(worktree_label(*mission), 44).c_str());
    const auto described = "Working in a worktree of " + mission_store_.workspace().filename().string() + " · " + mission->title +
        (mission->base_branch.empty() ? std::string() : " · lands on " + mission->base_branch);
    Rwidget_set_tooltip(id("mission.state"), described.c_str());
    Rwidget_set_tooltip(id("mission.name"), described.c_str());
    Rwidget_set_enabled(id("mission.header.review"), busy ? R_FALSE : R_TRUE);
    Rwidget_set_enabled(id("mission.header.return"), busy ? R_FALSE : R_TRUE);
    Rwidget_set_tooltip(id("mission.header.review"), busy ? "Available when the run has finished"
        : "Open this worktree's diff, to land or drop it");
    Rwidget_set_tooltip(id("mission.header.return"), busy ? "Available when the run has finished"
        : "Go back to the workspace · the changes stay in the worktree");
}

// The editor, the path and Save exist only while a file is open; otherwise one message stands in
// the editor's place. The hint is rewritten each time because the shortcut can be reassigned.
void App::show_code_editor(bool open) {
    Rwidget_set_visibility(id("code.editor"), open ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("code.save"), open ? R_VISIBLE : R_COLLAPSED);
    // With no file open the header is the page's own, as on every page: Files at 26 in the display face and a
    // muted line saying what it is for. An open file takes it over: its name at 18, its path in mono.
    {
        const auto title = id("code.title"), line = id("code.path");
        Rlabel_set_text_size(title, open ? 18 : 26);
        Rlabel_set_font(title, open ? R_INVALID_ID : display_font());
        Rlabel_set_font(line, open ? Rfont_get_monospace() : R_INVALID_ID);
        Rwidget_set_class(line, open ? "data" : "muted");
        if (!open) Rlabel_set_text(line, "The workspace's files, to read and edit beside the chat");
        Rwidget_set_visibility(line, R_VISIBLE);
    }
    Rwidget_set_visibility(id("code.empty"), open ? R_COLLAPSED : R_VISIBLE);
    // Which of editor, preview and picture shows, and the Edit | Preview switch (app_files.cpp).
    if (!open) code_kind_ = CodeKind::Text;
    apply_code_view();
    if (open) return;
    Rlabel_set_text(id("code.title"), "Files");
    Rlabel_set_text(id("code.empty.hint"),
        ("Pick a file from the tree, or press " + shortcut_label("palette.files") + " to find one by name, " + shortcut_label("palette.search") + " by what it says.").c_str());
}

// The combination an action answers to now, written the way this platform writes shortcuts.
std::string App::shortcut_label(const std::string& action) const {
    const auto custom = profile_store_.data.shortcuts.find(action);
    if (custom != profile_store_.data.shortcuts.end()) return native_shortcut_text(custom->second);
    for (const auto& definition : shortcut_definitions()) {
        if (action == definition.action) return native_shortcut_text(definition.combination);
    }
    return {};
}

void App::open_code_file(const std::filesystem::path& path, int line) {
    if (!can_discard_code()) return;
    try {
        const auto root = std::filesystem::weakly_canonical(workspace_.root());
        const auto candidate = std::filesystem::weakly_canonical(path.is_absolute() ? path : root / path);
        if (candidate != root && std::mismatch(root.begin(), root.end(), candidate.begin()).first != root.end()) {
            throw std::runtime_error("File is outside the workspace");
        }
        if (!std::filesystem::is_regular_file(candidate)) throw std::runtime_error("Not a regular file");
        // Pictures open in the image view (app_files.cpp), not as text.
        if (open_code_image(candidate)) return;
        // Films play in the video view, whatever they weigh.
        if (open_code_video(candidate)) return;
        if (std::filesystem::file_size(candidate) > 2 * 1024 * 1024) throw std::runtime_error("File exceeds the 2 MiB editor limit");
        const auto content = read_file(candidate);
        if (content.find('\0') != std::string::npos) throw std::runtime_error("Binary files are not supported by the editor");

        current_code_path_ = candidate;
        // Changes autosave; Save is only offered while there is something unsaved.
        set_primary_live(id("code.save"), false);
        loading_code_ = true;
        Rtext_editor_set_text(id("code.editor"), content.c_str());
        Rtext_editor_set_language(id("code.editor"), Rlanguage_for_file(candidate.c_str()));
        loading_code_ = false;
        current_code_modified_ = false;
        code_autosave_pending_ = false;
        Rlabel_set_text(id("code.title"), candidate.filename().c_str());
        Rlabel_set_text(id("code.path"), std::filesystem::relative(candidate, root).c_str());
        // Markdown and SVG open on their preview, unless a line was asked for.
        code_kind_ = code_kind_of(candidate);
        // HTML runs: it opens as code until Preview is asked for, and then that choice stays.
        code_preview_ = line <= 0 && (code_kind_ == CodeKind::Html ? html_preview_ : code_kind_ != CodeKind::Text);
        show_code_editor(true);
        set_active_view(id("center.tabs"), 1);
        Rwidget_focus(code_preview_ && code_kind_ == CodeKind::Html ? web_view_ : id(code_preview_ ? "code.preview.scroll" : "code.editor"));
        if (line > 0) {
            Rtext_editor_set_cursor(id("code.editor"), line - 1, 0);
            Rtext_editor_scroll_to_line(id("code.editor"), line - 1);
        }
        set_status("Opened " + std::filesystem::relative(candidate, root).generic_string() + (line > 0 ? ":" + std::to_string(line) : ""));
    } catch (const std::exception& error) {
        loading_code_ = false;
        set_status(error.what());
        Rmessage_box(window_, "Cannot open file", error.what(), R_MESSAGE_OK);
    }
}

bool App::save_code_file(bool automatic) {
    if (current_code_path_.empty()) {
        if (!automatic) set_status("Open a source file before saving");
        return false;
    }
    if (automatic && !current_code_modified_) {
        code_autosave_pending_ = false;
        return true;
    }
    try {
        write_file(current_code_path_, Rtext_editor_get_text(id("code.editor")));
        recovery_store_.clear_editor("code", current_code_path_);
        current_code_modified_ = false;
        set_primary_live(id("code.save"), false);
        code_autosave_pending_ = false;
        Rlabel_set_text(id("code.path"), std::filesystem::relative(current_code_path_, workspace_.root()).c_str());
        set_status((automatic ? "Autosaved " : "Saved ") +
            std::filesystem::relative(current_code_path_, workspace_.root()).generic_string());
        if (automatic) schedule_watch();
        return true;
    } catch (const std::exception& error) {
        if (automatic) {
            code_autosave_pending_ = true;
            code_autosave_due_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        }
        set_status(std::string(automatic ? "Autosave failed · " : "") + error.what());
        if (automatic) notify_autosave_error(error.what());
        return false;
    }
}

void App::code_modified() {
    code_origins_dirty_ = true;
    code_origins_due_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(loading_code_ ? 0 : 350);
    if (loading_code_ || current_code_path_.empty()) return;
    current_code_modified_ = true;
    set_primary_live(id("code.save"), true);
    code_autosave_pending_ = true;
    code_autosave_due_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(900);
    recovery_store_.set_editor("code", current_code_path_, Rtext_editor_get_text(id("code.editor")), read_file(current_code_path_));
    schedule_recovery_save();
    Rlabel_set_text(id("code.path"), (std::filesystem::relative(current_code_path_, workspace_.root()).string() + " •").c_str());
}

void App::pump_autosave() {
    const auto now = std::chrono::steady_clock::now();
    if (code_autosave_pending_ && now >= code_autosave_due_) save_code_file(true);
    if (agent_autosave_pending_ && now >= agent_autosave_due_) save_agent(true);
    if (note_autosave_pending_ && now >= note_autosave_due_) save_note(true);
}

bool App::flush_autosave() {
    const bool code = !current_code_modified_ || save_code_file(true);
    const bool agent = !current_agent_modified_ || save_agent(true);
    const bool note = !current_note_modified_ || save_note(true);
    return code && agent && note;
}

bool App::can_discard_code() {
    if (!current_code_modified_ || save_code_file(true)) return true;
    return confirm("Unsaved file changes", "The current file could not be saved. Discard its unsaved changes?", "Discard changes", true);
}

void App::open_agent(int index) {
    if (loading_agent_ || index < 0 || index >= static_cast<int>(agents_.size())) return;
    if (current_agent_modified_ && !save_agent(true)) return;
    loading_agent_ = true;
    agent_icons_open_ = false;
    current_agent_ = index;
    Rwidget_set_visibility(id("agent.empty"), R_COLLAPSED);
    const auto& agent = agents_[index];
    Rlabel_set_text(id("agent.title"), agent.name.c_str());
    Rlabel_set_text(id("agent.path"), std::filesystem::relative(agent.path, workspace_.root()).c_str());
    Rwidget_set_class(id("agent.path"), "muted");   // where the agent lives, not what it is: mono, but quiet
    Rtext_editor_set_text(id("agent.editor"), agent.content.c_str());
    const auto row = std::find(agent_rows_.begin(), agent_rows_.end(), index);
    Rlist_view_set_selected(id("agents"), row == agent_rows_.end() ? -1 : static_cast<int>(row - agent_rows_.begin()));
    const auto filename = agent.path.filename();
    Rwidget_set_enabled(id("agent.delete"), !builtin_agent(filename));
    // A built-in agent cannot be deleted: the action is not there, rather than a grey dead word.
    Rwidget_set_visibility(id("agent.delete"), builtin_agent(filename) ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_tooltip(id("agent.delete"), builtin_agent(filename)
        ? "Built-in agents can be edited but not deleted" : "Permanently delete this custom agent");
    current_agent_modified_ = false;
    agent_autosave_pending_ = false;
    loading_agent_ = false;
    agent_maker_opened();
    refresh_catalog_lists();
    refresh_agent_card();
}

bool App::save_agent(bool automatic) {
    if (current_agent_ < 0 || current_agent_ >= static_cast<int>(agents_.size())) {
        if (!automatic) set_status("Select an agent to save");
        return false;
    }
    if (automatic && !current_agent_modified_) {
        agent_autosave_pending_ = false;
        return true;
    }
    try {
        const auto path = agents_[current_agent_].path;
        const std::string content = Rtext_editor_get_text(id("agent.editor"));
        workspace_.save_agent(agents_[current_agent_], content);
        recovery_store_.clear_editor("agent", path);
        current_agent_modified_ = false;
        agent_autosave_pending_ = false;
        loading_agent_ = true;
        agents_ = workspace_.agents();
        refresh_lists();
        const auto found = std::find_if(agents_.begin(), agents_.end(), [&](const auto& agent) { return agent.path == path; });
        current_agent_ = found == agents_.end() ? -1 : static_cast<int>(found - agents_.begin());
        if (current_agent_ >= 0) {
            const auto& agent = agents_[current_agent_];
            Rlabel_set_text(id("agent.title"), agent.name.c_str());
            Rlabel_set_text(id("agent.path"), std::filesystem::relative(agent.path, workspace_.root()).c_str());
            const auto row = std::find(agent_rows_.begin(), agent_rows_.end(), current_agent_);
            Rlist_view_set_selected(id("agents"), row == agent_rows_.end() ? -1 : static_cast<int>(row - agent_rows_.begin()));
        }
        loading_agent_ = false;
        set_status(automatic ? "Agent autosaved" : "Agent saved · the next run reads it");
        agent_saved_flash_ = true;
        agent_saved_automatic_ = automatic;
        agent_saved_until_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(2200);
        if (automatic) schedule_watch();
        return true;
    } catch (const std::exception& error) {
        loading_agent_ = false;
        if (automatic) {
            agent_autosave_pending_ = true;
            agent_autosave_due_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        }
        set_status(std::string(automatic ? "Autosave failed · " : "") + error.what());
        if (automatic) notify_autosave_error(error.what());
        return false;
    }
}

// The header says whether the definition on screen is saved, and Save is only live when it is not.
void App::update_agent_save_state() {
    const bool open = current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size());
    if (agent_saved_flash_ && std::chrono::steady_clock::now() >= agent_saved_until_) agent_saved_flash_ = false;
    const int state = !open ? 0 : current_agent_modified_ ? 2 : agent_saved_flash_ ? (agent_saved_automatic_ ? 4 : 3) : 1;
    if (state == agent_save_state_) return;
    agent_save_state_ = state;
    const auto button = id("agent.save");
    const auto label = id("agent.state");
    set_primary_live(button, state == 2);
    Rbutton_set_text(button, state == 2 || state == 0 ? "Save agent" : state == 1 ? "Saved" : "Saved ✓");
    set_keyed_tooltip(button, state == 2 ? "Save this definition (Ctrl+S)" : state == 0 ? "Select an agent first" : "Nothing to save · every change is on disk");
    Rlabel_set_text(label, state == 2 ? "Unsaved changes" : state == 3 ? "Saved · used from the next run" : state == 4 ? "Autosaved" : "");
    Rwidget_set_color_role(label, R_COLOR_TEXT, state == 2 ? R_COLOR_WARNING : state >= 3 ? R_COLOR_ACCENT : R_COLOR_TEXT_PLACEHOLDER, 1.0f);
}

// The open agent's name, path, Delete and save state belong to the Definition tab. The marketplace
// and Skills tabs browse something else, so there the header names that and carries no actions.
void App::refresh_agents_header() {
    const int tab = active_view(id("agents.views"));
    if (tab == agents_header_tab_) return;
    agents_header_tab_ = tab;
    const bool definition = tab == 0;
    Rwidget_set_visibility(id("agent.heading"), definition ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("agent.actions"), definition ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("agents.browse"), definition ? R_COLLAPSED : R_VISIBLE);
    if (definition) return;
    Rlabel_set_text(id("agents.browse.title"), tab == 1 ? "Agent marketplace" : "Skills");
    Rlabel_set_text(id("agents.browse.detail"), tab == 1
        ? "Curated agents for common jobs. Add one to this workspace, then edit it like any other."
        : "Short methods an agent follows. Add one to this workspace, or attach it to the open agent.");
}

void App::agent_modified() {
    if (loading_agent_ || current_agent_ < 0 || current_agent_ >= static_cast<int>(agents_.size())) return;
    current_agent_modified_ = true;
    agent_autosave_pending_ = true;
    // Longer than the other editors: a definition is read by the next run, so it is not written mid-thought.
    agent_autosave_due_ = std::chrono::steady_clock::now() + std::chrono::seconds(4);
    recovery_store_.set_editor("agent", agents_[current_agent_].path, Rtext_editor_get_text(id("agent.editor")), agents_[current_agent_].content);
    schedule_recovery_save();
    Rlabel_set_text(id("agent.path"), (std::filesystem::relative(agents_[current_agent_].path, workspace_.root()).string() + " •").c_str());
}

void App::delete_agent() {
    if (current_agent_ < 0 || current_agent_ >= static_cast<int>(agents_.size())) {
        set_status("Select an agent to delete");
        return;
    }
    const auto agent = agents_[current_agent_];
    const auto filename = agent.path.filename();
    if (builtin_agent(filename)) {
        set_status("Built-in agents cannot be deleted");
        return;
    }
    const auto message = "Permanently delete " + std::filesystem::relative(workspace_.agents_root(), workspace_.root()).string() + "/" + filename.string() + "? This cannot be undone.";
    if (!confirm("Delete this agent?", message, "Delete agent", true)) return;
    try {
        const auto deleted_index = current_agent_;
        workspace_.delete_agent(agent.path);
        agents_ = workspace_.agents();
        current_agent_ = -1;
        current_agent_modified_ = false;
        agent_autosave_pending_ = false;
        refresh_lists();
        if (agents_.empty()) {
            Rlabel_set_text(id("agent.title"), "Select an agent");
            Rlabel_set_text(id("agent.path"), (std::filesystem::relative(workspace_.agents_root(), workspace_.root()).string() + "/*.md").c_str());
            Rtext_editor_set_text(id("agent.editor"), "");
            Rwidget_set_enabled(id("agent.delete"), R_FALSE);
            Rwidget_set_visibility(id("agent.delete"), R_COLLAPSED);
        } else {
            open_agent(std::min(deleted_index, static_cast<int>(agents_.size()) - 1));
        }
        set_status("Deleted " + filename.string());
    } catch (const std::exception& error) {
        set_status(error.what());
    }
}

// The agent whose Markdown is in the editor, with unsaved text included.
void App::update_agent_skills() {
    const bool open = current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size());
    std::string text = "No skills attached · skills give an agent a method to follow";
    if (!open) text = "Select an agent to attach skills";
    else if (const auto names = attached_skills(Rtext_editor_get_text(id("agent.editor"))); !names.empty()) {
        text = counted(names.size(), "skill") + " attached · ";
        for (size_t index = 0; index < names.size(); ++index) text += (index ? ", " : "") + names[index];
    }
    Rlabel_set_text(id("agent.skills"), text.c_str());
    refresh_agent_card();
}

void App::open_agent_marketplace() {
    refresh_catalog_lists();
    set_active_view(id("more.tabs"), 0);
    set_active_view(id("center.tabs"), 3);
    set_active_view(id("agents.views"), 1);
    if (catalog_agent_selected_.empty() && !catalog_agent_rows_.empty()) {
        catalog_agent_selected_ = catalog_.agents()[catalog_agent_rows_[0]].name;
        refresh_catalog_lists();
    }
    set_status(catalog_.agents().empty() ? "The agent catalog was not found · use Blank agent"
                                         : "Choose a template · it becomes editable Markdown in this workspace");
}

// Text cut to a width with an ellipsis, a whole UTF-8 character at a time.
static std::string elided(const std::string& text, float width, float size = 0.0f) {
    const auto font = Rfont_is_valid(Rtheme_get_font()) ? Rtheme_get_font() : Rfont_get_default();
    const auto measure = [&](const std::string& value) {
        float w = 0.0f, h = 0.0f;
        Rfont_measure_text(font, size, value.c_str(), &w, &h);
        return w;
    };
    if (measure(text) <= width) return text;
    std::string head = text;
    while (!head.empty()) {
        while (!head.empty() && (static_cast<unsigned char>(head.back()) & 0xC0) == 0x80) head.pop_back();
        if (!head.empty()) head.pop_back();
        while (!head.empty() && (head.back() == ' ' || head.back() == '-' || head.back() == '.' || head.back() == ',')) head.pop_back();
        if (measure(head + "…") <= width) break;
    }
    return head + "…";
}

static std::string spaced_caps(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

// One row of a marketplace list: a name, one line of description, and a short state on the right.
Rid App::add_catalog_row(Rid parent, const std::string& title, const std::string& subtitle, const std::string& marker,
                         int marker_color, bool selected, int index, bool skill) {
    const auto button = Rwidget_add_child(parent, controls::row_button(-1.0f, 12.0f, selected));
    Rwidget_set_metric(button, R_METRIC_PADDING_Y, 8.0f);
    const auto row = Rwidget_add_child(button, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(row, 8);
    Rwidget_set_hit_testable(row, R_FALSE);
    Rslot_set_halign(row, R_HALIGN_FILL);
    const auto text = Rwidget_add_child(row, Rwidget_create(R_WIDGET_VBOX));
    Rpanel_set_spacing(text, 4);
    Rslot_set_fill(text, 1);
    Rwidget_set_hit_testable(text, R_FALSE);
    float marker_width = 0.0f, unused = 0.0f;
    if (!marker.empty()) {
        Rfont_measure_text(Rfont_is_valid(Rtheme_get_font()) ? Rtheme_get_font() : Rfont_get_default(), 11.0f, marker.c_str(), &marker_width, &unused);
        marker_width += 10.0f;
    }
    const float room = 292.0f - marker_width;
    const auto name = Rwidget_add_child(text, Rlabel_create(elided(title, room).c_str()));
    Rwidget_set_hit_testable(name, R_FALSE);
    Rslot_set_halign(name, R_HALIGN_LEFT);
    if (!subtitle.empty()) {
        const auto detail = Rwidget_add_child(text, Rlabel_create(elided(subtitle, room, 11.0f).c_str()));
        Rlabel_set_text_size(detail, 12);
        Rwidget_set_class(detail, "muted");
        Rwidget_set_hit_testable(detail, R_FALSE);
        Rslot_set_halign(detail, R_HALIGN_LEFT);
    }
    if (!marker.empty()) {
        const auto state = Rwidget_add_child(row, Rlabel_create(marker.c_str()));
        Rlabel_set_text_size(state, 12);
        Rwidget_set_color_role(state, R_COLOR_TEXT, static_cast<RColorRole>(marker_color), 1.0f);
        Rwidget_set_hit_testable(state, R_FALSE);
        Rslot_set_valign(state, R_VALIGN_CENTER);
    }
    Rwidget_set_tooltip(button, (title + (subtitle.empty() ? "" : " · " + subtitle)).c_str());
    Rwidget_set_accessible_name(button, (title + (marker.empty() ? "" : ", " + marker) + (subtitle.empty() ? "" : ". " + subtitle)).c_str());
    Rwidget_set_user_handle(button, reinterpret_cast<void*>(static_cast<std::uintptr_t>(index * 2 + (skill ? 1 : 0))));
    Rbutton_set_clicked_callback(button, [](Rid clicked, void* user) {
        auto& app = *static_cast<App*>(user);
        const auto packed = static_cast<int>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(clicked)));
        const int at = packed / 2;
        if (packed % 2 == 1) {
            if (at < static_cast<int>(app.skill_rows_.size())) app.skill_selected_ = app.skill_rows_[at].name;
        } else if (at < static_cast<int>(app.catalog_agent_rows_.size())) {
            app.catalog_agent_selected_ = app.catalog_.agents()[app.catalog_agent_rows_[at]].name;
        }
        app.catalog_dirty_ = true;
    }, this);
    // Up and Down move along the rows, so the list is crossed without a Tab per row.
    Rwidget_set_event_callback(button, [](Rid row, const REvent* event, void*) -> int {
        if (event->type != R_EVENT_KEY_DOWN || (event->key != R_KEY_DOWN && event->key != R_KEY_UP)) return R_FALSE;
        if (event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER | R_MOD_SHIFT)) return R_FALSE;
        const auto list = Rwidget_get_parent(row);
        const int count = Rwidget_get_child_count(list);
        const int step = event->key == R_KEY_DOWN ? 1 : -1;
        int at = 0;
        while (at < count && Rwidget_get_child(list, at) != row) ++at;
        // Category headings sit between the rows.
        for (at += step; at >= 0 && at < count; at += step) {
            if (Rwidget_get_type(Rwidget_get_child(list, at)) != R_WIDGET_BUTTON) continue;
            Rwidget_focus(Rwidget_get_child(list, at));
            break;
        }
        return R_TRUE;
    }, this);
    // Choosing a row rebuilds the list: the keyboard stays on the chosen row.
    if (selected && catalog_refocus_ == parent) Rwidget_focus(button);
    return button;
}

const App::SkillRow* App::selected_skill() const {
    const auto found = std::find_if(all_skills_.begin(), all_skills_.end(), [&](const auto& row) { return row.name == skill_selected_; });
    return found == all_skills_.end() ? nullptr : &*found;
}

// Both marketplace lists, grouped under category headings and filtered by their search fields.
void App::refresh_catalog_lists() {
    catalog_dirty_ = false;
    const auto focused = Rwindow_get_focused_widget(window_);
    catalog_refocus_ = Rwidget_is_valid(focused) ? Rwidget_get_parent(focused) : R_INVALID_ID;
    update_agent_skills();
    // A heading names a category; an agent category also shows its sign, once for the group.
    const auto heading = [&](Rid parent, const std::string& text, bool first, Rid sign = R_INVALID_ID) {
        const auto line = Rwidget_add_child(parent, Rwidget_create(R_WIDGET_HBOX));
        Rpanel_set_spacing(line, 8);
        Rslot_set_padding(line, 12, first ? 4 : 12, 0, 4);
        if (Rtexture_is_valid(sign)) {
            const auto glyph = Rwidget_add_child(line, Rwidget_create(R_WIDGET_IMAGE));
            Rwidget_set_size(glyph, 12.0f, 12.0f);
            Rimage_set_texture(glyph, sign);
            Rimage_set_tint_text(glyph, R_TRUE);
            Rwidget_set_opacity(glyph, 0.7f);
            Rwidget_set_accessible_hidden(glyph, R_TRUE);
            Rslot_set_valign(glyph, R_VALIGN_CENTER);
        }
        const auto label = Rwidget_add_child(line, Rlabel_create(spaced_caps(text).c_str()));
        Rlabel_set_text_size(label, 12);
        Rwidget_set_class(label, "muted");
        Rslot_set_valign(label, R_VALIGN_CENTER);
    };
    const auto empty = [&](Rid parent, const std::string& text) {
        const auto label = Rwidget_add_child(parent, Rlabel_create(text.c_str()));
        Rlabel_set_wrap(label, R_TRUE);
        Rwidget_set_class(label, "muted");
        Rslot_set_padding(label, 12, 12, 12, 0);
    };

    // Agent templates.
    const auto agent_query = lowercase(Rtext_input_get_text(id("catalog.agents.search")));
    const auto agent_list = id("catalog.agents.rows");
    Rwidget_clear_children(agent_list);
    catalog_agent_rows_.clear();
    std::string section;
    for (int index = 0; index < static_cast<int>(catalog_.agents().size()); ++index) {
        const auto& agent = catalog_.agents()[index];
        if (!agent_query.empty() && lowercase(agent.name + " " + agent.description + " " + agent.category).find(agent_query) == std::string::npos) continue;
        if (agent.category != section) {
            heading(agent_list, agent.category, catalog_agent_rows_.empty(), agent_kind_icon(false, agent.category));
            section = agent.category;
        }
        const bool present = std::filesystem::exists(workspace_.agents_root() / (agent.name + ".md"));
        add_catalog_row(agent_list, agent.name, agent.description, present ? "Added" : "", R_COLOR_TEXT_PLACEHOLDER,
                        agent.name == catalog_agent_selected_, static_cast<int>(catalog_agent_rows_.size()), false);
        catalog_agent_rows_.push_back(index);
    }
    if (catalog_agent_rows_.empty()) {
        empty(agent_list, catalog_.agents().empty() ? "The agent catalog was not found. Blank agent still works." : "No template matches that search.");
    }
    show_catalog_agent();

    // Skills: the shipped catalog plus whatever the workspace already has.
    const bool agent_open = current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size());
    const auto attached = agent_open ? attached_skills(Rtext_editor_get_text(id("agent.editor"))) : std::vector<std::string>();
    const auto installed = workspace_skills(workspace_.root());
    all_skills_.clear();
    for (const auto& skill : catalog_.skills()) all_skills_.push_back({skill.name, skill.description, skill.category, false, false, &skill});
    // The workspace's own skills are grouped by the family in their name (aws-…, paseo-…).
    std::map<std::string, int> families;
    for (const auto& skill : installed) {
        if (!catalog_.skill(skill.name)) ++families[skill.name.substr(0, skill.name.find('-'))];
    }
    for (const auto& skill : installed) {
        const auto found = std::find_if(all_skills_.begin(), all_skills_.end(), [&](const auto& row) { return row.name == skill.name; });
        if (found != all_skills_.end()) {
            found->installed = true;
            continue;
        }
        const auto family = skill.name.substr(0, skill.name.find('-'));
        all_skills_.push_back({skill.name, skill.description, families[family] >= 3 ? family : "Other", true, false, nullptr});
    }
    int installed_count = 0, attached_count = 0;
    for (auto& row : all_skills_) {
        row.attached = std::find(attached.begin(), attached.end(), row.name) != attached.end();
        installed_count += row.installed ? 1 : 0;
        attached_count += row.attached ? 1 : 0;
    }
    const std::string filter_labels[3] = {"Catalog " + std::to_string(catalog_.skills().size()),
        "In workspace " + std::to_string(installed_count), "Attached " + std::to_string(attached_count)};
    const char* filter_names[3] = {"skills.filter.catalog", "skills.filter.workspace", "skills.filter.attached"};
    for (int index = 0; index < 3; ++index) {
        Rbutton_set_text(id(filter_names[index]), filter_labels[index].c_str());
        controls::set_segment(id(filter_names[index]), index == skill_filter_);
    }

    const auto skill_query = lowercase(Rtext_input_get_text(id("catalog.skills.search")));
    const auto skill_list = id("catalog.skills.rows");
    Rwidget_clear_children(skill_list);
    skill_rows_.clear();
    std::vector<SkillRow> shown;
    for (const auto& row : all_skills_) {
        // A search looks everywhere; without one the filter decides.
        const bool in_filter = skill_filter_ == 0 ? row.catalog != nullptr : skill_filter_ == 1 ? row.installed : row.attached;
        if (skill_query.empty() ? !in_filter : lowercase(row.name + " " + row.description + " " + row.category).find(skill_query) == std::string::npos) continue;
        shown.push_back(row);
    }
    // Catalog categories first, then the workspace's own families, each in name order.
    std::stable_sort(shown.begin(), shown.end(), [](const auto& a, const auto& b) {
        if ((a.catalog != nullptr) != (b.catalog != nullptr)) return a.catalog != nullptr;
        if (a.category != b.category) return (a.category == "Other") != (b.category == "Other") ? b.category == "Other" : a.category < b.category;
        return a.name < b.name;
    });
    section.clear();
    bool first = true;
    for (const auto& row : shown) {
        const auto title = row.catalog ? row.category : (row.category == "Other" ? std::string("Other workspace skills") : row.category + " · workspace");
        if (title != section) {
            const auto count = std::count_if(shown.begin(), shown.end(), [&](const auto& other) {
                return (other.catalog != nullptr) == (row.catalog != nullptr) && other.category == row.category;
            });
            heading(skill_list, title + "  " + std::to_string(count), first);
            section = title;
            first = false;
        }
        add_catalog_row(skill_list, row.name, row.description,
                        row.attached ? "Attached" : row.installed && row.catalog ? "Added" : "",
                        row.attached ? R_COLOR_ACCENT : R_COLOR_TEXT_PLACEHOLDER,
                        row.name == skill_selected_, static_cast<int>(skill_rows_.size()), true);
        skill_rows_.push_back(row);
    }
    if (shown.empty()) {
        empty(skill_list, !skill_query.empty() ? "No skill matches that search."
            : skill_filter_ == 2 ? (agent_open ? "Nothing is attached to " + agents_[current_agent_].name + " yet. Pick a skill from Catalog and attach it."
                                               : "Open an agent in Definition to see its skills.")
            : skill_filter_ == 1 ? "This workspace has no skills yet. Add one from Catalog." : "The skill catalog was not found.");
    }
    catalog_refocus_ = R_INVALID_ID;
    show_skill();
}

void App::show_catalog_agent() {
    const auto found = std::find_if(catalog_.agents().begin(), catalog_.agents().end(), [&](const auto& agent) { return agent.name == catalog_agent_selected_; });
    if (found == catalog_.agents().end()) {
        // The page header already names the marketplace; the empty pane only says what to do next.
        Rlabel_set_text(id("catalog.agent.title"), "Choose an agent");
        Rlabel_set_text(id("catalog.agent.meta"), "Pick one from the list to read what it does and which skills it comes with.");
        Rwidget_set_visibility(id("catalog.agent.kind"), R_COLLAPSED);
        Rlabel_set_markdown(id("catalog.agent.preview"), R_FALSE);
        Rlabel_set_text(id("catalog.agent.preview"), "");
        Rwidget_set_visibility(id("catalog.agent.add"), R_COLLAPSED);
        return;
    }
    const auto& agent = *found;
    std::string body = agent.content;
    if (const auto end = body.find("\n---\n", 4); body.rfind("---\n", 0) == 0 && end != std::string::npos) body.erase(0, end + 5);
    const bool present = std::filesystem::exists(workspace_.agents_root() / (agent.name + ".md"));
    Rlabel_set_text(id("catalog.agent.title"), agent.name.c_str());
    Rlabel_set_text(id("catalog.agent.meta"), (agent.category + " · " + agent.description).c_str());
    const auto sign = agent_kind_icon(false, agent.category);
    if (Rtexture_is_valid(sign)) Rimage_set_texture(id("catalog.agent.kind"), sign);
    Rwidget_set_visibility(id("catalog.agent.kind"), Rtexture_is_valid(sign) ? R_VISIBLE : R_COLLAPSED);
    std::string text;
    if (!agent.skills.empty()) {
        text += "### Comes with " + counted(agent.skills.size(), "skill") + "\n\n";
        for (const auto& name : agent.skills) {
            const auto* skill = catalog_.skill(name);
            text += "- **" + name + "**" + (skill ? ": " + skill->description : "") + "\n";
        }
        text += "\n";
    }
    text += "### Instructions\n\n" + body;
    Rlabel_set_markdown(id("catalog.agent.preview"), R_TRUE);
    Rlabel_set_text(id("catalog.agent.preview"), text.c_str());
    Rwidget_set_visibility(id("catalog.agent.add"), R_VISIBLE);
    Rbutton_set_text(id("catalog.agent.add"), present ? "Add another copy" : "Add to workspace");
}

void App::show_skill() {
    const bool agent_open = current_agent_ >= 0 && current_agent_ < static_cast<int>(agents_.size());
    const std::string agent_name = agent_open ? agents_[current_agent_].name : std::string();
    const auto* skill = selected_skill();
    if (!skill) {
        Rlabel_set_text(id("catalog.skill.title"), "Choose a skill");
        Rlabel_set_text(id("catalog.skill.meta"), "Pick one from the list to read it. Skills are kept as Markdown in .stellar/skills.");
        Rlabel_set_text(id("catalog.skill.state"), "");
        Rlabel_set_markdown(id("catalog.skill.preview"), R_FALSE);
        Rlabel_set_text(id("catalog.skill.preview"), "");
        Rwidget_set_visibility(id("catalog.skill.install"), R_COLLAPSED);
        Rwidget_set_visibility(id("catalog.skill.attach"), R_COLLAPSED);
        return;
    }
    std::string text;
    try {
        text = skill->installed ? [&] {
                for (const auto& one : workspace_skills(workspace_.root())) if (one.name == skill->name) return read_file(one.path);
                return std::string();
            }()
                                : (skill->catalog ? skill->catalog->content : std::string());
    } catch (const std::exception&) {
    }
    if (const auto end = text.find("\n---\n", 4); text.rfind("---\n", 0) == 0 && end != std::string::npos) text.erase(0, end + 5);
    // The title above already names the skill; its own first heading would repeat it.
    if (const auto start = text.find_first_not_of(" \t\r\n"); start != std::string::npos && text.compare(start, 2, "# ") == 0) {
        const auto line_end = text.find('\n', start);
        text.erase(0, line_end == std::string::npos ? text.size() : line_end + 1);
    }
    Rlabel_set_text(id("catalog.skill.title"), skill->name.c_str());
    Rlabel_set_text(id("catalog.skill.meta"),
        ((skill->catalog ? skill->category : std::string("Workspace skill")) + (skill->description.empty() ? "" : " · " + skill->description)).c_str());
    Rlabel_set_markdown(id("catalog.skill.preview"), R_TRUE);
    Rlabel_set_text(id("catalog.skill.preview"), text.c_str());
    Rwidget_set_color_role(id("catalog.skill.state"), R_COLOR_TEXT, skill->attached ? R_COLOR_ACCENT : R_COLOR_TEXT_PLACEHOLDER, 1.0f);
    Rlabel_set_text(id("catalog.skill.state"),
        (skill->attached ? "Attached to " + agent_name + " · it reads this before it starts"
         : skill->installed ? "In this workspace · not attached to " + (agent_open ? agent_name : std::string("an agent"))
         : "Not in this workspace yet · attaching adds it").c_str());
    Rwidget_set_visibility(id("catalog.skill.install"), R_VISIBLE);
    Rwidget_set_visibility(id("catalog.skill.attach"), R_VISIBLE);
    Rbutton_set_text(id("catalog.skill.install"), skill->installed ? "Remove from workspace" : "Add to workspace");
    Rwidget_set_enabled(id("catalog.skill.install"), skill->installed || skill->catalog ? R_TRUE : R_FALSE);
    Rbutton_set_text(id("catalog.skill.attach"),
        (!agent_open ? std::string("Attach to agent") : (skill->attached ? "Detach from " : "Attach to ") + agent_name).c_str());
    set_primary_live(id("catalog.skill.attach"), agent_open);
    Rwidget_set_tooltip(id("catalog.skill.attach"), agent_open ? "The agent reads this skill before it starts" : "Open an agent in Definition first");
}

// Rewrites the open agent's skills block and saves it. Names without a workspace skill are dropped.
bool App::set_agent_skills(const std::vector<std::string>& names) {
    if (current_agent_ < 0 || current_agent_ >= static_cast<int>(agents_.size())) return false;
    const auto installed = workspace_skills(workspace_.root());
    std::vector<WorkspaceSkill> chosen;
    for (const auto& name : names) {
        const auto found = std::find_if(installed.begin(), installed.end(), [&](const auto& skill) { return skill.name == name; });
        if (found != installed.end()) chosen.push_back(*found);
    }
    const auto updated = with_attached_skills(Rtext_editor_get_text(id("agent.editor")), chosen);
    Rtext_editor_set_text(id("agent.editor"), updated.c_str());
    current_agent_modified_ = true;
    return save_agent(true);
}

void App::add_catalog_agent() {
    const auto chosen_item = std::find_if(catalog_.agents().begin(), catalog_.agents().end(), [&](const auto& agent) { return agent.name == catalog_agent_selected_; });
    if (chosen_item == catalog_.agents().end()) {
        set_status("Choose an agent template first");
        return;
    }
    if (!flush_autosave()) return;
    try {
        const auto& item = *chosen_item;
        std::string name = item.name;
        int suffix = 2;
        while (std::filesystem::exists(workspace_.agents_root() / (name + ".md"))) name = item.name + "-" + std::to_string(suffix++);
        // Its skills come along, so the agent works as described from the first run.
        int added_skills = 0;
        for (const auto& skill_name : item.skills) {
            if (const auto* skill = catalog_.skill(skill_name); skill && install_skill(workspace_.root(), *skill)) ++added_skills;
        }
        const auto installed = workspace_skills(workspace_.root());
        std::vector<WorkspaceSkill> chosen;
        for (const auto& skill_name : item.skills) {
            const auto found = std::find_if(installed.begin(), installed.end(), [&](const auto& skill) { return skill.name == skill_name; });
            if (found != installed.end()) chosen.push_back(*found);
        }
        auto agent = workspace_.create_agent(name);
        workspace_.save_agent(agent, with_attached_skills(name == item.name ? item.content : renamed_agent(item.content, name), chosen));
        composer_index_.refresh();
        agents_ = workspace_.agents();
        refresh_lists();
        const auto found = std::find_if(agents_.begin(), agents_.end(), [&](const auto& candidate) { return candidate.path == agent.path; });
        open_agent(static_cast<int>(found - agents_.begin()));
        set_active_view(id("agents.views"), 0);
        set_status("Added " + name + (chosen.empty() ? "" : " with " + counted(chosen.size(), "skill")) +
                   (added_skills > 0 ? " · " + counted(static_cast<size_t>(added_skills), "skill") + " added to the workspace" : "") +
                   " · edit it like any other agent");
    } catch (const std::exception& error) {
        set_status(error.what());
    }
}

void App::toggle_skill_install() {
    const auto* selected = selected_skill();
    if (!selected) return;
    const auto skill = *selected;
    try {
        if (!skill.installed) {
            if (!skill.catalog) return;
            install_skill(workspace_.root(), *skill.catalog);
            set_status("Added the " + skill.name + " skill to this workspace · attach it to an agent to use it");
        } else {
            // A skill an agent still points at stays, or that agent would be told to read a missing file.
            std::string users;
            for (const auto& agent : workspace_.agents()) {
                const auto names = attached_skills(agent.content);
                if (std::find(names.begin(), names.end(), skill.name) != names.end()) users += (users.empty() ? "" : ", ") + agent.name;
            }
            if (!users.empty()) {
                set_status("The " + skill.name + " skill is attached to " + users + " · detach it there first");
                return;
            }
            if (!confirm("Remove the " + skill.name + " skill?",
                    "Its folder in .stellar/skills is deleted, including any edits you made to it.", "Remove skill", true)) return;
            remove_skill(workspace_.root(), skill.name);
            set_status("Removed the " + skill.name + " skill from this workspace");
        }
        composer_index_.refresh();
        refresh_catalog_lists();
    } catch (const std::exception& error) {
        set_status(error.what());
    }
}

void App::toggle_skill_attach() {
    const auto* selected = selected_skill();
    if (!selected) return;
    if (current_agent_ < 0 || current_agent_ >= static_cast<int>(agents_.size())) {
        set_status("Open an agent in Definition first, then attach skills to it");
        return;
    }
    const auto skill = *selected;
    const auto agent_name = agents_[current_agent_].name;
    try {
        auto names = attached_skills(Rtext_editor_get_text(id("agent.editor")));
        if (skill.attached) {
            names.erase(std::remove(names.begin(), names.end(), skill.name), names.end());
        } else {
            if (!skill.installed && skill.catalog) {
                install_skill(workspace_.root(), *skill.catalog);
                composer_index_.refresh();
            }
            names.push_back(skill.name);
        }
        if (!set_agent_skills(names)) return;
        refresh_catalog_lists();
        set_status((skill.attached ? "Detached " + skill.name + " from " : "Attached " + skill.name + " to ") + agent_name +
                   " · it applies from the next run");
    } catch (const std::exception& error) {
        set_status(error.what());
    }
}

void App::new_agent() {
    if (!flush_autosave()) return;
    try {
        std::string name = "agent";
        int suffix = 2;
        while (std::filesystem::exists(workspace_.agents_root() / (name + ".md"))) name = "agent-" + std::to_string(suffix++);
        auto agent = workspace_.create_agent(name);
        agents_ = workspace_.agents();
        refresh_lists();
        const auto found = std::find_if(agents_.begin(), agents_.end(), [&](const auto& item) { return item.path == agent.path; });
        open_agent(static_cast<int>(found - agents_.begin()));
        set_active_view(id("more.tabs"), 0);
        set_active_view(id("center.tabs"), 3);
        set_active_view(id("agents.views"), 0);
        // A new agent asks what it is for: the caret waits in that box, or in the Markdown when the card is off.
        const bool asking = Rwidget_get_visibility(id("agent.build")) == R_VISIBLE;
        Rwidget_focus(id(asking ? "agent.build.prompt" : "agent.editor"));
        set_status("Created " + agent.path.filename().string() + (asking ? " · say what it is for, or write it yourself" : " · describe the agent · changes autosave"));
    } catch (const std::exception& error) {
        set_status(error.what());
    }
}

void App::open_note(int index) {
    if (loading_note_ || index < 0 || index >= static_cast<int>(notes_.size())) return;
    if (current_note_modified_ && !save_note(true)) return;
    loading_note_ = true;
    current_note_ = index;
    const auto& note = notes_[index];
    Rlabel_set_text(id("note.title"), note.title.c_str());
    Rlabel_set_text(id("note.path"), std::filesystem::relative(note.path, workspace_.root()).c_str());
    Rtext_editor_set_text(id("note.editor"), note.content.c_str());
    const auto row = std::find(note_rows_.begin(), note_rows_.end(), index);
    Rlist_view_set_selected(id("wiki"), row == note_rows_.end() ? -1 : static_cast<int>(row - note_rows_.begin()));
    current_note_modified_ = false;
    set_primary_live(id("note.save"), current_note_modified_);
    note_autosave_pending_ = false;
    loading_note_ = false;
    update_preview();
}

void App::refresh_knowledge() {
    knowledge_records_ = workspace_.knowledge().entities();
    const auto relations = workspace_.knowledge().relations();
    refresh_universe();
    Rwidget_invalidate(id("memory.canvas"));
    knowledge_records_.insert(knowledge_records_.end(), relations.begin(), relations.end());
    const auto query = lowercase(Rtext_input_get_text(id("knowledge.search")));
    if (!query.empty()) {
        knowledge_records_.erase(std::remove_if(knowledge_records_.begin(), knowledge_records_.end(), [&](const auto& record) {
            return lowercase(KnowledgeGraph::to_json(record)).find(query) == std::string::npos;
        }), knowledge_records_.end());
    }
    // Each kind counted (after the search), then the legend's filter, if one was chosen.
    std::array<int, 5> kinds{};
    for (const auto& record : knowledge_records_) ++kinds[static_cast<size_t>(knowledge_kind(record))];
    if (knowledge_kind_filter_ >= 0 && kinds[static_cast<size_t>(knowledge_kind_filter_)] == 0) knowledge_kind_filter_ = -1;
    if (knowledge_kind_filter_ >= 0)
        knowledge_records_.erase(std::remove_if(knowledge_records_.begin(), knowledge_records_.end(), [&](const auto& record) {
            return knowledge_kind(record) != knowledge_kind_filter_;
        }), knowledge_records_.end());
    refresh_knowledge_legend(kinds);
    current_knowledge_ = -1;
    Rwidget_set_enabled(id("knowledge.forget"), R_FALSE);
    Rwidget_set_visibility(id("knowledge.forget"), R_COLLAPSED);
    Rlist_view_clear_items(id("knowledge.results"));
    knowledge_row_kinds_.clear();
    int reopen = -1;
    for (const auto& record : knowledge_records_) {
        // List rows clip without an ellipsis: the sign of its kind leads (the legend names it), so the
        // name has the 360px column to itself. Full details appear when the record is selected.
        knowledge_row_kinds_.push_back(knowledge_kind(record));
        const auto text = record.kind == GraphOpKind::UpsertEntity
            ? shortened(record.name, 46)
            : shortened(record.source_id + " → " + record.target_id, 46);
        Rlist_view_add_item(id("knowledge.results"), text.c_str());
        if (!open_knowledge_id_.empty() && record.id == open_knowledge_id_) reopen = static_cast<int>(&record - knowledge_records_.data());
    }
    const auto stats = workspace_.knowledge().stats();
    // Run memories are stored as entities; both views count them once, as run memories.
    const auto entities = stats.entities - std::min(stats.entities, stats.episodes);
    const auto entity_count = std::to_string(entities) + (entities == 1 ? " entity" : " entities");
    const auto run_memories = std::to_string(stats.episodes) + (stats.episodes == 1 ? " run memory" : " run memories");
    const auto counts = run_memories + " · " + entity_count + " · " + counted(stats.relations, "relation");
    Rlabel_set_text(id("knowledge.stats"), (counts + (stats.staged > 0 ? " · " + std::to_string(stats.staged) + " waiting for review" : "")).c_str());
    // An empty universe says so on its canvas; counts of zero and a Fit with nothing to frame go.
    const bool any_memory = stats.entities + stats.relations > 0;
    // Knowledge's own counts and its Universe wait for a first record: zeros say nothing the empty
    // state does not.
    Rwidget_set_visibility(id("knowledge.stats"), any_memory || stats.staged > 0 ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("knowledge.universe"), any_memory ? R_VISIBLE : R_COLLAPSED);
    Rlabel_set_text(id("knowledge.detail"), "Choose a record to read it: what it says, why, where it comes from, and what it is tied to.");
    refresh_knowledge_empty();
    // The list is rebuilt on every visit, search, and accepted proposal; the record that was open
    // stays open while it is still listed. A search that hides it does not forget it.
    if (reopen >= 0) open_knowledge(reopen);
    else if (Rtext_input_get_text(id("knowledge.search"))[0] == '\0') open_knowledge_id_.clear();
}

// With nothing to list, the list and the detail pane give way to one message. "Nothing accepted
// yet" says where knowledge comes from and opens a waiting review; "nothing matches" offers to
// clear the search. Also called when a proposal arrives or leaves while the view is open.
void App::refresh_knowledge_empty() {
    const bool empty = knowledge_records_.empty();
    Rwidget_set_visibility(id("knowledge.empty"), empty ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("knowledge.body"), empty ? R_COLLAPSED : R_VISIBLE);
    const auto stats = workspace_.knowledge().stats();
    const auto accepted = stats.entities + stats.relations;
    knowledge_sky_records_ = static_cast<int>(accepted);
    Rwidget_set_visibility(id("knowledge.sky"), accepted > 0 ? R_VISIBLE : R_COLLAPSED);
    Rwidget_invalidate(id("knowledge.sky"));
    const std::string query = Rtext_input_get_text(id("knowledge.search"));
    Rwidget_set_visibility(id("knowledge.search.row"), accepted > 0 ? R_VISIBLE : R_COLLAPSED);
    const bool filtered = empty && accepted > 0 && !query.empty();
    const bool waiting = empty && !filtered && proposal_.has_value();
    // One "Review proposal" at a time: the empty state offers it when nothing is accepted yet,
    // the header whenever records (or a search) fill the view.
    Rwidget_set_visibility(id("knowledge.review"), proposal_.has_value() && !waiting ? R_VISIBLE : R_COLLAPSED);
    if (!empty) return;
    if (filtered) {
        Rlabel_set_text(id("knowledge.empty.title"), ("Nothing matches “" + shortened(query, 40) + "”").c_str());
        Rlabel_set_text(id("knowledge.empty.body"),
            ("Search looks through the names, types, and facts of the " + counted(accepted, "accepted record") + ".").c_str());
    } else {
        Rlabel_set_text(id("knowledge.empty.title"), "No knowledge yet");
        Rlabel_set_text(id("knowledge.empty.body"), waiting
            ? "A run proposed knowledge for this workspace. Review it, and what you accept appears here."
            : "After a run that changes code, review what it learned; what you accept appears here.");
    }
    Rwidget_set_visibility(id("knowledge.empty.review"), waiting ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("knowledge.empty.clear"), filtered ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("knowledge.empty.how"), !filtered ? R_VISIBLE : R_COLLAPSED);
    if (filtered) Rwidget_set_visibility(id("knowledge.empty.steps"), R_COLLAPSED);
}

// Knowledge is a centre destination like Agents: it takes the inspector's room for the list and
// the record. It has two tabs, Records (0) and Notes (1); a caller that means one of them names
// it, and the navigation passes nothing so the tab last used comes back. Both searches, the open
// record and the open note are kept between visits.
void App::open_knowledge_view(int tab) {
    dismiss_splash();
    refresh_knowledge();
    set_sidebar_visibility(false, false);
    if (tab >= 0) set_active_view(id("knowledge.tabs"), tab);
    set_active_view(id("more.tabs"), 4);
    set_active_view(id("center.tabs"), 3);
    // The list takes the keyboard so the arrow keys walk the records or the notes; a search field
    // keeps its placeholder, which is its only label, until it is clicked.
    if (active_view(id("knowledge.tabs")) == 1) {
        if (!note_rows_.empty()) Rwidget_focus(id("wiki"));
        else Rwidget_focus(id("notes.empty.new"));
    }
    else if (!knowledge_records_.empty()) Rwidget_focus(id("knowledge.results"));
    else if (Rwidget_get_visibility(id("knowledge.empty.review")) == R_VISIBLE) Rwidget_focus(id("knowledge.empty.review"));
    else if (Rwidget_get_visibility(id("knowledge.empty.clear")) == R_VISIBLE) Rwidget_focus(id("knowledge.empty.clear"));
    else if (Rwidget_get_visibility(id("knowledge.search.row")) == R_VISIBLE) Rwidget_focus(id("knowledge.search"));
    // Coming back from Memory Universe keeps the same navigation item, so the line is set here too.
    if (!lead_process_->running() && !wiki_process_->running()) set_status("");
}

void App::open_memory() {
    dismiss_splash();
    refresh_knowledge();
    set_sidebar_visibility(false, false);
    set_active_view(id("more.tabs"), 2);
    set_active_view(id("center.tabs"), 3);
    Rwidget_focus(id("memory.canvas"));
    set_status("");
}

void App::open_tesseract() {
    dismiss_splash();
    set_sidebar_visibility(false, false);
    set_active_view(id("center.tabs"), 5);
    if (tesseract_.reload_if_changed()) Rwidget_invalidate(id("tesseract.canvas"));
    tesseract_.fit();
    Rwidget_invalidate(id("tesseract.canvas"));
    refresh_tesseract_chrome();
    Rwidget_focus(id("tesseract.composer"));
    set_status("");
}

void App::export_tesseract_react() {
    if (active_view(id("center.tabs")) != 5) open_tesseract();
    if (!tesseract_.error().empty()) {
        set_status("Fix the Tesseract document before exporting · " + tesseract_.error());
        return;
    }
    if (tesseract_.empty()) {
        set_status("Nothing to export yet · describe an interface first");
        return;
    }
    std::vector<const TesseractNode*> roots;
    if (const auto* selected = tesseract_.selected_root()) {
        roots.push_back(selected);
    } else {
        for (const auto& root : tesseract_.roots()) roots.push_back(&root);
    }
    const auto exported = tesseract_to_react(roots, tesseract_.variables());
    const auto file_name = (exported.components.size() == 1 ? exported.components.front() : std::string("Tesseract")) + ".tsx";
    const auto path = workspace_.root() / ".stellar" / "exports" / file_name;
    try {
        write_file(path, exported.code);
    } catch (const std::exception& error) {
        set_status(std::string("Could not write the export · ") + error.what());
        return;
    }
    Rclipboard_set_text(exported.code.c_str());
    open_code_file(path);
    const auto count = exported.components.size();
    set_status("Exported " + (count == 1 ? exported.components.front() : std::to_string(count) + " frames") +
               " to .stellar/exports/" + file_name + " · copied to the clipboard");
}

void App::start_tesseract_with_prompt(const std::string& prompt) {
    open_tesseract();
    Rtext_editor_set_text(id("tesseract.composer"), prompt.c_str());
    start_run();
}

void App::begin_tesseract_text_edit() {
    const auto* selected = tesseract_.find(tesseract_.selected_id());
    if (!selected || selected->kind != TesseractNodeKind::Text) return;
    const auto editor = id("tesseract.inline.editor");
    place_tesseract_text_editor(*selected, true);
    tesseract_.set_editing(selected->id);
    Rtext_input_set_text(editor, selected->content.c_str());
    Rwidget_set_visibility(editor, R_VISIBLE);
    Rwidget_focus(editor);
    Rtext_input_select_all(editor);
}

// The inline editor sits on the text it edits and looks like it: the text's size at the current
// zoom, dark ink on a light field, instead of a small dark UI field over a light design.
void App::place_tesseract_text_editor(const TesseractNode& node, bool style) {
    const auto editor = id("tesseract.inline.editor");
    const auto bounds = tesseract_.screen_bounds(node.id);
    const float font_size = std::clamp(node.font_size * tesseract_.zoom_percent() / 100.0f, 11.0f, 72.0f);
    const float height = std::max(bounds.height + 6.0f, font_size * 1.35f + 6.0f);
    Rslot_set_position(editor, bounds.x - 5.0f, bounds.y - 3.0f);
    Rslot_set_size(editor, std::clamp(bounds.width + 10.0f, 140.0f, 720.0f), std::min(height, 160.0f));
    // Styling is applied once when editing starts: re-applying it on every refresh (each frame)
    // reset the caret while typing and scrambled the text.
    if (!style) return;
    Rwidget_set_metric(editor, R_METRIC_FONT_SIZE, font_size);
    Rwidget_set_metric(editor, R_METRIC_PADDING_X, 4.0f);
    Rwidget_set_metric(editor, R_METRIC_PADDING_Y, 0.0f);
    // Transparent field in the text's own colour: editing looks like the text with a caret, framed
    // by the accent outline, not a separate dark control over the design.
    const auto ink = tesseract_.text_color(node);
    for (const auto role : {R_COLOR_INPUT, R_COLOR_CONTROL, R_COLOR_CONTROL_HOVERED}) Rwidget_set_color(editor, role, 0.0f, 0.0f, 0.0f, 0.0f);
    Rwidget_set_color(editor, R_COLOR_TEXT, ink.r, ink.g, ink.b, ink.a);
    Rwidget_set_color_role(editor, R_COLOR_SELECTION, R_COLOR_ACCENT, 0.35f);
    for (const auto role : {R_COLOR_BORDER, R_COLOR_CONTROL_BORDER, R_COLOR_FOCUS}) Rwidget_set_color_role(editor, role, R_COLOR_ACCENT, 1.0f);
}

void App::finish_tesseract_text_edit(bool commit) {
    const auto editor = id("tesseract.inline.editor");
    if (Rwidget_get_visibility(editor) != R_VISIBLE) return;
    const std::string text = Rtext_input_get_text(editor);
    Rwidget_set_visibility(editor, R_COLLAPSED);
    tesseract_.set_editing("");
    if (commit) {
        set_status(tesseract_.update_selected_text(text) ? "Text updated · .stellar/tesseract.json saved" : "Text could not be saved");
    } else {
        set_status("Text edit cancelled");
    }
    Rwidget_invalidate(id("tesseract.canvas"));
    Rwidget_focus(id("tesseract.canvas"));
    refresh_tesseract_chrome();
}

#ifndef _WIN32
}  // namespace stellar
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
namespace stellar {
#endif

// Puts words in the Design canvas's composer, and sends them when they are a whole request.
void App::ask_tesseract(const std::string& words, bool send) {
    const auto editor = id("tesseract.composer");
    Rwidget_set_visibility(id("tesseract.composer.shell"), R_VISIBLE);
    Rtext_editor_set_text(editor, words.c_str());
    composer_changed();
    Rwidget_focus(editor);
    if (send) submit_composer();
}

void App::request_tesseract_shot() {
#ifndef _WIN32
    int idle = 0;
    if (!tesseract_shot_state_->compare_exchange_strong(idle, 1)) {
        tesseract_shot_state_->store(2);   // (one is being drawn: another after it)
        return;
    }
    const auto self = current_executable().string();
    const auto document = (workspace_.root() / ".stellar" / "tesseract.json").string();
    const auto picture = (workspace_.root() / ".stellar" / "tesseract.png").string();
    std::thread([state = tesseract_shot_state_, self, document, picture] {
        for (;;) {
            const char* arguments[] = {self.c_str(), "shot", document.c_str(), picture.c_str(), nullptr};
            pid_t child = 0;
            if (posix_spawn(&child, self.c_str(), nullptr, nullptr, const_cast<char* const*>(arguments), environ) == 0) {
                int status = 0;
                waitpid(child, &status, 0);
            }
            int drawing = 1;
            if (state->compare_exchange_strong(drawing, 0)) return;
            state->store(1);
        }
    }).detach();
#endif
}

void App::refresh_tesseract_chrome() {
    // The header's zoom value and frame count; this runs on every tick, so they are only set when they change.
    const auto zoom = std::to_string(static_cast<int>(tesseract_.zoom_percent() + 0.5f)) + "%";
    if (zoom != tesseract_zoom_text_) {
        tesseract_zoom_text_ = zoom;
        Rbutton_set_text(id("tesseract.zoom"), zoom.c_str());
        Rwidget_set_accessible_name(id("tesseract.zoom"), ("Zoom to 100%, currently " + zoom).c_str());
    }
    // While a run makes the document the canvas shows every write as it lands; after it, the making can be played again.
    tesseract_.set_live(run_tesseract_ && lead_process_->running(), lead_agent_);
    tesseract_.set_live_status(current_action_);
    {
        const auto replay = id("tesseract.replay");
        const bool can = tesseract_.can_replay() || tesseract_.replaying();
        if ((Rwidget_get_visibility(replay) == R_VISIBLE) != can) Rwidget_set_visibility(replay, can ? R_VISIBLE : R_COLLAPSED);
        const char* hint = tesseract_.replaying() ? "Playing how it was made · click the canvas to stop"
                         : tesseract_.live() ? "Being made as you watch · F follows the work · click a maker to follow one"
                         : "Edit directly, or select a frame and ask the agent to refine it.";
        if (std::string_view(hint) != Rlabel_get_text(id("tesseract.hint"))) Rlabel_set_text(id("tesseract.hint"), hint);
    }
    const auto frames_shown = tesseract_.roots().size();
    // (with more than one page, the line says which is open)
    const auto summary = (canvas_pages_.size() > 1 ? canvas_page_ + " · " : std::string()) + (frames_shown == 0 ? std::string("No frames yet") : counted(frames_shown, "frame"));
    if (summary != Rlabel_get_text(id("tesseract.summary"))) Rlabel_set_text(id("tesseract.summary"), summary.c_str());
    // Zoom, Fit and Export act on frames: with none they wait, disabled, instead of doing nothing.
    {
        const bool any = frames_shown > 0;
        for (const char* name : {"tesseract.zoom.out", "tesseract.zoom", "tesseract.zoom.in", "tesseract.fit", "tesseract.export"}) {
            const auto control = id(name);
            if ((Rwidget_is_enabled(control) != 0) != any) Rwidget_set_enabled(control, any ? R_TRUE : R_FALSE);
        }
    }
    const auto* selected = tesseract_.find(tesseract_.selected_id());
    const bool queued = queued_tesseract_ && !queued_prompt_.empty();
    const bool busy = lead_process_->running() || wiki_process_->running();
    const bool activity = run_tesseract_ && !last_prompt_.empty();
    Rwidget_set_accessible_name(id("tesseract.send"), busy ? "Queue a UI refinement" : selected ? "Refine selected element with agent" : "Create with agent");
    Rwidget_set_tooltip(id("tesseract.send"), busy ? "Queue a UI refinement (Enter)" : selected ? "Refine selected element with agent (Enter)" : "Create with agent (Enter)");
    const auto inline_editor = id("tesseract.inline.editor");
    if (Rwidget_get_visibility(inline_editor) == R_VISIBLE) {
        if (!selected || selected->kind != TesseractNodeKind::Text) {
            Rwidget_set_visibility(inline_editor, R_COLLAPSED);
        } else {
            place_tesseract_text_editor(*selected, false);
        }
    }
    // The run's state, action and clock are in the composer's flight strip (refresh_composers).
    (void)activity;
    const auto composer = id("tesseract.composer");
    Rwidget_set_size(composer, -1.0f, composer_editor_height(composer, 220.0f));
    (void)queued;
    // The shell's height follows its measured content in fit_tesseract_composer().
    Rwindow_request_redraw(window_);
    // The selected frame goes along with the words as a cargo chip.
    Rwidget_set_visibility(id("tesseract.cargo"), selected ? R_VISIBLE : R_COLLAPSED);
    if (selected) {
        Rlabel_set_text(id("tesseract.selection"), selected->name.c_str());
        Rwidget_set_tooltip(id("tesseract.selection"), (selected->id + " · Drag to move · Bottom-right handle to resize").c_str());
    }
    // While a run or its knowledge review is active, refresh_send_button owns the placeholder.
    if (!lead_process_->running() && !wiki_process_->running()) {
        Rtext_editor_set_placeholder(id("tesseract.composer"), selected ? "Refine the selection · @ files · paste an image" : "Describe an interface · @ files · paste an image");
    }
}

void App::open_knowledge(int index) {
    if (index < 0 || index >= static_cast<int>(knowledge_records_.size())) return;
    current_knowledge_ = index;
    const auto& record = knowledge_records_[index];
    open_knowledge_id_ = record.id;
    const auto markdown = knowledge_page(record);
    Rlabel_set_text(id("knowledge.detail"), markdown.c_str());
    Rlist_view_set_selected(id("knowledge.results"), index);
    Rwidget_set_enabled(id("knowledge.forget"), R_TRUE);
    Rwidget_set_visibility(id("knowledge.forget"), R_VISIBLE);
}

void App::forget_memory() {
    const bool universe = active_view(id("center.tabs")) == 3 && active_view(id("more.tabs")) == 2;
    const auto memory_id = universe ? memory_.selected_id()
        : current_knowledge_ >= 0 && current_knowledge_ < static_cast<int>(knowledge_records_.size())
            ? knowledge_records_[current_knowledge_].id : std::string{};
    if (memory_id.empty()) {
        set_status("Select an accepted memory or graph record first");
        return;
    }
    // Said by its name; a relation has none, and goes by its id.
    auto named = memory_id;
    for (const auto& record : workspace_.knowledge().entities()) if (record.id == memory_id && !record.name.empty()) named = shortened(record.name, 120);
    const auto message = "Forget “" + named + "” and everything that ties it to other records? It leaves the knowledge of this workspace, and this cannot be undone.";
    if (!confirm("Forget this memory?", message, "Forget memory", true)) return;
    try {
        bool found = false;
        if (!change_knowledge({memory_id}, [&](KnowledgeGraph& graph) { found = graph.forget(memory_id); })) return;
        if (!found) {
            set_status("Memory record was not found");
            return;
        }
        set_status("Forgotten · agents no longer read it");
    } catch (const std::exception& error) {
        set_status(error.what());
        Rmessage_box(window_, "Memory not forgotten", error.what(), R_MESSAGE_OK);
    }
}

bool App::save_note(bool automatic) {
    if (current_note_ < 0 || current_note_ >= static_cast<int>(notes_.size())) {
        if (!automatic) set_status("Select a wiki note to save");
        return false;
    }
    if (automatic && !current_note_modified_) {
        note_autosave_pending_ = false;
        return true;
    }
    try {
        const auto path = notes_[current_note_].path;
        const std::string content = Rtext_editor_get_text(id("note.editor"));
        workspace_.save_note(notes_[current_note_], content);
        recovery_store_.clear_editor("note", path);
        current_note_modified_ = false;
        set_primary_live(id("note.save"), current_note_modified_);
        note_autosave_pending_ = false;
        loading_note_ = true;
        notes_ = workspace_.wiki_notes();
        refresh_lists();
        const auto found = std::find_if(notes_.begin(), notes_.end(), [&](const auto& note) { return note.path == path; });
        current_note_ = found == notes_.end() ? -1 : static_cast<int>(found - notes_.begin());
        if (current_note_ >= 0) {
            const auto& note = notes_[current_note_];
            Rlabel_set_text(id("note.title"), note.title.c_str());
            Rlabel_set_text(id("note.path"), std::filesystem::relative(note.path, workspace_.root()).c_str());
            const auto row = std::find(note_rows_.begin(), note_rows_.end(), current_note_);
            Rlist_view_set_selected(id("wiki"), row == note_rows_.end() ? -1 : static_cast<int>(row - note_rows_.begin()));
        }
        loading_note_ = false;
        update_preview();
        set_status(automatic ? "Wiki note autosaved" : "Wiki note saved");
        if (automatic) schedule_watch();
        return true;
    } catch (const std::exception& error) {
        loading_note_ = false;
        if (automatic) {
            note_autosave_pending_ = true;
            note_autosave_due_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        }
        set_status(std::string(automatic ? "Autosave failed · " : "") + error.what());
        if (automatic) notify_autosave_error(error.what());
        return false;
    }
}

void App::note_modified() {
    if (loading_note_ || current_note_ < 0 || current_note_ >= static_cast<int>(notes_.size())) return;
    current_note_modified_ = true;
    set_primary_live(id("note.save"), current_note_modified_);
    note_autosave_pending_ = true;
    note_autosave_due_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(900);
    recovery_store_.set_editor("note", notes_[current_note_].path, Rtext_editor_get_text(id("note.editor")), notes_[current_note_].content);
    schedule_recovery_save();
    Rlabel_set_text(id("note.path"), (std::filesystem::relative(notes_[current_note_].path, workspace_.root()).string() + " •").c_str());
}

void App::new_note() {
    if (!flush_autosave()) return;
    try {
        std::string title = "Untitled";
        int suffix = 2;
        while (std::filesystem::exists(workspace_.wiki_root() / (title + ".md"))) title = "Untitled-" + std::to_string(suffix++);
        auto note = workspace_.create_note(title);
        notes_ = workspace_.wiki_notes();
        refresh_lists();
        const auto found = std::find_if(notes_.begin(), notes_.end(), [&](const auto& item) { return item.path == note.path; });
        open_note(static_cast<int>(found - notes_.begin()));
        open_knowledge_view(1);
        set_active_view(id("wiki.tabs"), 0);
        Rwidget_focus(id("note.editor"));
        set_status("Created " + note.path.filename().string());
    } catch (const std::exception& error) {
        set_status(error.what());
    }
}

void App::update_preview() {
    if (current_note_ < 0 || current_note_ >= static_cast<int>(notes_.size())) return;
    const auto& note = notes_[current_note_];
    const auto markdown = Workspace::expand_wiki_links(Rtext_editor_get_text(id("note.editor")));
    Rlabel_set_text(id("note.preview"), markdown.c_str());
    std::string links = note.links.empty() ? "none" : join(note.links, ", ");
    std::string backlinks = note.backlinks.empty() ? "none" : join(note.backlinks, ", ");
    Rlabel_set_text(id("note.links"), ("Outgoing: " + links + "\nBacklinks: " + backlinks).c_str());
}

void App::open_proposal() {
    if (!proposal_) {
        set_status("There is no knowledge proposal to review");
        return;
    }
    set_sidebar_visibility(false, false);
    render_proposal();
    set_active_view(id("review.tabs"), 1);
    set_active_view(id("center.tabs"), 4);
    // Opened with Ctrl+Shift+R from anywhere: the keyboard goes on from the page.
    focus_review();
}

// Graph writes are staged on disk, but a proposal's Markdown edits only lived in memory and were
// lost when Stellar closed. They are saved alongside the staged writes and restored on startup.
void App::save_pending_wiki_edits() {
    const auto path = workspace_.root() / ".stellar" / "pending-wiki-edits.json";
    try {
        if (!proposal_ || proposal_->edits.empty()) {
            std::error_code error;
            std::filesystem::remove(path, error);
            return;
        }
        nlohmann::json edits = nlohmann::json::array();
        for (const auto& edit : proposal_->edits) edits.push_back({{"path", edit.path}, {"content", edit.after}});
        write_file(path, nlohmann::json({{"summary", proposal_->summary}, {"edits", edits}}).dump(2) + "\n");
    } catch (const std::exception& error) {
        set_status(std::string("Pending wiki edits could not be saved: ") + error.what());
    }
}

// Fills Review → Knowledge from the pending proposal. Called whenever the proposal changes, so the
// tab is current however it is reached, not only through the Review button in Activity.
void App::render_proposal() {
    Rwidget_set_visibility(id("proposal.header"), proposal_ ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("proposal.empty"), proposal_ ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("proposal.empty.start"), proposal_ ? R_COLLAPSED : R_VISIBLE);
    Rwidget_set_visibility(id("proposal.views"), proposal_ ? R_VISIBLE : R_COLLAPSED);
    if (!proposal_) {
        Rlabel_set_text(id("proposal.title"), "No knowledge waiting for review");
        Rlabel_set_text(id("proposal.files"), "When a task changes files, what it learned lands here as notes and memories, to accept or discard.");
        Rtext_editor_set_text(id("proposal.diff"), "");
        Rwidget_clear_children(id("proposal.cards"));
        return;
    }
    // Two views of the same proposal: cards, what will be remembered and why, each of which can be left
    // out; and as written, the file diffs and graph operations exactly as they will be stored.
    std::string differences;
    for (const auto& edit : proposal_->edits) differences += "FILE: " + edit.path + "\n" + Workspace::diff(edit.before, edit.after) + "\n";
    for (const auto& operation : proposal_->graph) differences += "GRAPH OPERATION:\n" + KnowledgeGraph::to_json(operation, 2) + "\n";
    Rtext_editor_set_text(id("proposal.diff"), differences.c_str());
    build_proposal_cards();
}

void App::accept_proposal() {
    if (!proposal_ || !flush_autosave()) return;
    try {
        workspace_.apply_proposal(*proposal_);
        const auto first_path = proposal_->edits.empty() ? std::filesystem::path{} : workspace_.wiki_root() / proposal_->edits.front().path;
        proposal_.reset();
        refresh_proposal_bar();
        update_run_close_actions();
        notes_ = workspace_.wiki_notes();
        refresh_lists();
        refresh_knowledge();
        const auto found = std::find_if(notes_.begin(), notes_.end(), [&](const auto& note) { return note.path == first_path; });
        // The first note the proposal wrote opens where notes are read; a proposal of graph
        // records only returns to the chat.
        if (found != notes_.end()) {
            open_note(static_cast<int>(found - notes_.begin()));
            open_knowledge_view(1);
        } else {
            set_active_view(id("center.tabs"), 0);
        }
        set_status("Knowledge proposal accepted and written");
    } catch (const std::exception& error) {
        set_status(error.what());
        Rmessage_box(window_, "Wiki update not applied", error.what(), R_MESSAGE_OK);
    }
}

void App::discard_proposal() {
    if (!proposal_) return;
    const auto dropped = *proposal_;
    const auto staged = workspace_.knowledge().staged();
    proposal_.reset();
    workspace_.knowledge().clear_staged();
    refresh_knowledge();
    refresh_proposal_bar();
    update_run_close_actions();
    render_proposal();
    set_active_view(id("center.tabs"), 0);
    set_status("Knowledge proposal discarded · files were not changed");
    offer_undo("Undo discard", [this, dropped, staged] {
        if (proposal_) return set_status("A newer proposal is waiting; review that one first");
        for (const auto& operation : staged) workspace_.knowledge().stage(operation);
        proposal_ = dropped;
        refresh_knowledge();
        refresh_proposal_bar();
        update_run_close_actions();
        open_proposal();
        set_status("The proposal is back");
    });
}

void App::refresh_zoom_controls() {
    const auto interface_percent = std::to_string(static_cast<int>(interface_zoom_ * 100 + 0.5f));
    Rbutton_set_text(id("settings.interface.reset"), (interface_percent + "%").c_str());
    Rwidget_set_accessible_name(id("settings.interface.reset"), ("Reset interface zoom, currently " + interface_percent + "%").c_str());
    const auto editor_percent = std::to_string(static_cast<int>(editor_zoom_ * 100 + 0.5f));
    Rbutton_set_text(id("settings.editor.reset"), (editor_percent + "%").c_str());
    Rwidget_set_accessible_name(id("settings.editor.reset"), ("Reset editor zoom, currently " + editor_percent + "%").c_str());
    // The status bar shows each zoom while it is not the default, as IDEs do; a click resets it.
    const bool interface_changed = std::abs(interface_zoom_ - 1.15f) > 0.004f;
    const bool editor_changed = std::abs(editor_zoom_ - 1.0f) > 0.004f;
    Rlabel_set_text(id("zoom.interface.chip.label"), ("Interface " + interface_percent + "%").c_str());
    Rwidget_set_accessible_name(id("zoom.interface.chip"), ("Interface zoom " + interface_percent + "%, reset to 115%").c_str());
    Rwidget_set_visibility(id("zoom.interface.chip"), interface_changed ? R_VISIBLE : R_COLLAPSED);
    Rlabel_set_text(id("zoom.editor.chip.label"), ("Editor " + editor_percent + "%").c_str());
    Rwidget_set_accessible_name(id("zoom.editor.chip"), ("Editor zoom " + editor_percent + "%, reset to 100%").c_str());
    Rwidget_set_visibility(id("zoom.editor.chip"), editor_changed ? R_VISIBLE : R_COLLAPSED);
}

void App::zoom_editors(float amount) {
    // In an HTML preview the same keys are the page's.
    if (Rwidget_is_valid(web_view_) && Rwidget_is_focused(web_view_)) return zoom_web(amount);
    editor_zoom_ = amount == 0.0f ? 1.0f : std::clamp(editor_zoom_ + amount, 0.5f, 2.5f);
    // (every composer's words are one size: the ones a task is written in follow the editor's zoom, as Chat's do)
    static const char* editors[] = {"composer", "tesseract.composer", "compare.prompt", "mission.title", "endurance.input", "endurance.step.prompt", "remote.prompt",
                                    "stage.prompt", "sprite.prompt", "score.prompt", "place.prompt",
                                    "code.editor", "agent.editor", "note.editor", "proposal.diff", "verification.detail"};
    for (const auto* editor : editors) Rtext_editor_set_zoom(id(editor), editor_zoom_);
    const auto percent = std::to_string(static_cast<int>(editor_zoom_ * 100 + 0.5f));
    refresh_zoom_controls();
    save_profile();
    set_status("Editor zoom · " + percent + "%");
}

void App::zoom_interface(float amount) {
    interface_zoom_ = amount == 0.0f ? 1.15f : std::clamp(interface_zoom_ + amount, 0.5f, 2.0f);
    Rset_ui_scale(interface_zoom_);
    update_interface_density();
    const auto percent = std::to_string(static_cast<int>(interface_zoom_ * 100 + 0.5f));
    refresh_zoom_controls();
    save_profile();
    set_status("Interface zoom · " + percent + "%");
}

int App::window_event(Rid window, const REvent* event, void* user) {
    (void)window;
    if ((event->type == R_EVENT_KEY_DOWN || event->type == R_EVENT_KEY_UP) && static_cast<App*>(user)->voice_key(event)) return R_TRUE;
    if (static_cast<App*>(user)->terminal_key(event)) return R_TRUE;   // (a focused terminal takes the keys before any widget)
    if (static_cast<App*>(user)->drag_panes(event) || static_cast<App*>(user)->drag_column(event)) return R_TRUE;
    // The mouse's side buttons (and a three-finger swipe, which Raven reports as them) go back and forward.
    if (event->type == R_EVENT_MOUSE_DOWN && (event->button == R_MOUSE_X1 || event->button == R_MOUSE_X2)) {
        static_cast<App*>(user)->navigate_history(event->button == R_MOUSE_X1 ? -1 : 1);
        return R_TRUE;
    }
    // On a wall of chats Alt and a key move between them (app_solo.cpp); elsewhere Alt and an arrow go back and forward.
    if (event->type == R_EVENT_KEY_DOWN && static_cast<App*>(user)->live_key(event)) return R_TRUE;
    if (event->type == R_EVENT_KEY_DOWN && static_cast<App*>(user)->solo_key(event)) return R_TRUE;
    if (event->type == R_EVENT_KEY_DOWN && (event->key == R_KEY_LEFT || event->key == R_KEY_RIGHT) &&
        (event->modifiers & (R_MOD_ALT | R_MOD_CTRL | R_MOD_SHIFT | R_MOD_SUPER)) == R_MOD_ALT) {
        static_cast<App*>(user)->navigate_history(event->key == R_KEY_LEFT ? -1 : 1);
        return R_TRUE;
    }
    if (event->type == R_EVENT_MOUSE_DOWN) static_cast<App*>(user)->live_click(event);
    if (event->type == R_EVENT_MOUSE_DOWN) static_cast<App*>(user)->dismiss_overlay_outside(event->x, event->y);
    if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
    auto& app = *static_cast<App*>(user);
    // Space plays the open cue in Sound, as it plays a sprite in Sprites (not while words are being written).
    if (event->key == R_KEY_SPACE && event->modifiers == 0 && !app.splash_.active() && app.project_store_.game && app.music_shown() && app.composer_of(Rwindow_get_focused_widget(app.window_)) < 0) {
        app.play_cue();
        return R_TRUE;
    }
    if (app.splash_.active()) {
        const bool activate = event->key == R_KEY_ENTER || event->key == R_KEY_KP_ENTER || event->key == R_KEY_SPACE;
        if (activate && Rwidget_is_focused(app.id("splash.sound"))) return R_FALSE;
        app.dismiss_splash();   // (any key leaves the fall for the work)
        return R_TRUE;
    }
    // Up in a composer with nothing written reaches for what was said before: its Recall opens, as a
    // shell's Up brings back the last line. With words in it, Up moves through them as ever.
    if (event->key == R_KEY_UP && event->modifiers == 0 && !event->repeat) {
        const auto focused = Rwindow_get_focused_widget(app.window_);
        const int composer = app.composer_of(focused);
        if (composer >= 0 && focused == app.id(app.composer_editor(composer)) && *app.composer_recall(composer) &&
            Rwidget_get_visibility(app.id("recall.palette")) != R_VISIBLE) {
            const char* written = Rtext_editor_get_text(focused);
            if (!written || !*written) {
                app.open_recall(focused);
                return R_TRUE;
            }
        }
    }
    if (event->key == R_KEY_V && (event->modifiers & R_MOD_CTRL) && !(event->modifiers & (R_MOD_ALT | R_MOD_SUPER))) {
        const bool tesseract = Rwidget_is_focused(app.id("tesseract.composer"));
        if ((tesseract || Rwidget_is_focused(app.id("composer"))) && app.paste_image(tesseract)) return R_TRUE;
        const char* clipboard = Rclipboard_get_text();
        if (clipboard && !is_valid_utf8(clipboard)) {
            app.set_status("Clipboard does not contain plain text or a supported image");
            return R_TRUE;
        }
        // A long text folds into a capsule instead of filling the box; with Shift it is pasted as it is.
        if (clipboard && !(event->modifiers & R_MOD_SHIFT) && (tesseract || Rwidget_is_focused(app.id("composer"))) &&
            app.paste_text(tesseract, clipboard)) return R_TRUE;
    }
    if (event->key == R_KEY_Z && (event->modifiers & R_MOD_CTRL) && !(event->modifiers & (R_MOD_ALT | R_MOD_SUPER | R_MOD_SHIFT))) {
        if (app.undo_paste_fold(Rwindow_get_focused_widget(app.window_))) return R_TRUE;
    }
    if (app.capture_shortcut(event)) return R_TRUE;
    if (event->key == R_KEY_TAB && !(event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER))) {
        app.overlay_tab_ = (event->modifiers & R_MOD_SHIFT) ? -1 : 1;
    }
    if (event->key == R_KEY_ESCAPE && app.close_image_viewer()) return R_TRUE;
    if (event->key == R_KEY_ESCAPE && app.close_text_reader()) return R_TRUE;
    if (event->key == R_KEY_ESCAPE && app.close_turn_sheet()) return R_TRUE;
    if (event->key == R_KEY_ESCAPE && app.dismiss_code_selection_bar()) return R_TRUE;
    if (event->key == R_KEY_ESCAPE && Rwidget_get_visibility(app.id("update.card")) == R_VISIBLE) return app.update_action("update.later") ? R_TRUE : R_FALSE;
    if (event->key == R_KEY_ESCAPE && Rwidget_get_visibility(app.id("run.setup")) == R_VISIBLE) {
        Rwidget_set_visibility(app.id("run.setup"), R_COLLAPSED);
        app.set_active_view(app.id("center.tabs"), app.run_setup_return_tab_);
        if (!app.restore_overlay_focus()) Rwidget_focus(app.id(app.run_setup_return_tab_ == 5 ? "tesseract.composer" : "composer"));
        return R_TRUE;
    }
    if (event->key == R_KEY_ESCAPE && app.captain_open()) {
        app.close_captain();
        return R_TRUE;
    }
    if (event->key == R_KEY_ESCAPE && Rwidget_get_visibility(app.id("recall.palette")) == R_VISIBLE) {
        app.close_recall();
        return R_TRUE;
    }
    if (event->key == R_KEY_ESCAPE && Rwidget_get_visibility(app.id("command.palette")) == R_VISIBLE) {
        app.close_palette();
        return R_TRUE;
    }
    if (Rwidget_get_visibility(app.id("theme.gallery")) == R_VISIBLE) {
        if (event->key == R_KEY_ESCAPE) {
            app.close_theme_gallery();
            return R_TRUE;
        }
        if (!(event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER))) {
            if (event->repeat && (event->key == R_KEY_LEFT || event->key == R_KEY_RIGHT ||
                                  event->key == R_KEY_UP || event->key == R_KEY_DOWN)) return R_TRUE;
            if (event->key == R_KEY_LEFT || event->key == R_KEY_RIGHT) {
                app.move_theme_gallery(event->key == R_KEY_LEFT ? -1 : 1);
                return R_TRUE;
            }
            // Enter or Space keeps the world in front, as a click on it does.
            if ((event->key == R_KEY_ENTER || event->key == R_KEY_KP_ENTER || event->key == R_KEY_SPACE) &&
                Rwindow_get_focused_widget(app.window_) == app.id("theme.carousel")) {
                app.choose_theme_gallery();
                return R_TRUE;
            }
            if (event->key == R_KEY_UP || event->key == R_KEY_DOWN) {
                const int finish = (theme_finish(app.theme_index_) + (event->key == R_KEY_UP ? 2 : 1)) % 3;
                app.select_theme(theme_index(app.theme_gallery_.family(), finish));
                return R_TRUE;
            }
        }
    }
    if (event->key == R_KEY_ESCAPE && app.active_view(app.id("center.tabs")) == 3 && app.active_view(app.id("more.tabs")) == 1) {
        app.close_settings();
        return R_TRUE;
    }
    if (app.suppress_replaced_shortcut(event)) return R_TRUE;
    if (!(event->modifiers & R_MOD_CTRL)) return R_FALSE;
    if (event->key == R_KEY_COMMA && !(event->modifiers & (R_MOD_SHIFT | R_MOD_ALT | R_MOD_SUPER))) {
        app.toggle_settings();
        return R_TRUE;
    }
    if ((event->modifiers & R_MOD_SHIFT) && event->key == R_KEY_R) {
        app.open_proposal();
        return R_TRUE;
    }
    if ((event->modifiers & R_MOD_SHIFT) && (event->key == R_KEY_ENTER || event->key == R_KEY_KP_ENTER)) {
        app.accept_proposal();
        return R_TRUE;
    }
    if (event->key >= R_KEY_1 && event->key <= R_KEY_9 && !(event->modifiers & (R_MOD_SHIFT | R_MOD_ALT | R_MOD_SUPER))) {
        if (event->key - R_KEY_1 >= static_cast<int>(app.session_.tabs().size())) return R_FALSE;
        app.activate_workspace_tab(event->key - R_KEY_1);
        return R_TRUE;
    }
    const bool increase = event->key == R_KEY_EQUAL || event->key == R_KEY_KP_ADD ||
        ((event->modifiers & R_MOD_SHIFT) && event->key == R_KEY_0);
    const bool decrease = event->key == R_KEY_MINUS || event->key == R_KEY_KP_SUBTRACT;
    if (!increase && !decrease) return R_FALSE;
    const float amount = increase ? 0.1f : -0.1f;
    if (event->modifiers & R_MOD_SHIFT) app.zoom_interface(amount);
    else app.zoom_editors(amount);
    return R_TRUE;
}

void App::action(Rid sender, const char* action_name, void* user) {
    auto& app = *static_cast<App*>(user);
    const std::string name = action_name;
    if (app.work_) return;   // a button is about to do its work (App::work_on)
    watchdog::note("action " + name);
    if (app.voice_action(sender, name)) return;
    if (app.captain_action(sender, name)) return;
    if (app.agent_maker_action(sender, name)) return;
    if (app.solo_action(sender, name)) return;
    if (app.live_action(sender, name)) return;
    if (app.project_action(name)) return;
    if (app.notes_action(name)) return;
    if (app.browse_action(name)) return;
    if (app.terminal_action(name)) return;
    if (name == "run.send" && app.active_view(app.id("center.tabs")) == 4) app.send_review_comments();   // Review's own Ctrl+Enter
    else if (name == "run.send") app.start_run();
    else if (name == "encore.toggle") app.toggle_encore();
    else if (name == "encore.group.new") app.encore_new_group();
    else if (name == "encore.selection.open") app.encore_open_selection(false);
    else if (name == "encore.selection.stack") app.encore_open_selection(true);
    else if (name == "encore.selection.clear") {
        app.encore_thread_selection_.clear();
        app.refresh_thread_selection();
        app.threads_dirty_ = true;
    }
    else if (name == "encore.rename") {
        if (app.encore_.on) {
            app.encore_renaming_ = app.ensure_current_thread();
            app.encore_header_dirty_ = true;
        } else if (!app.current_thread_id_.empty()) {
            app.renaming_thread_ = app.current_thread_id_;
            app.threads_dirty_ = true;
        }
    }
    else if (name.rfind("encore.focus.", 0) == 0) {
        const int slot = name.back() - '1';
        if (!app.encore_.on) app.set_status("Side by side is off · Ctrl+Alt+E turns it on");
        else app.encore_focus(slot, -1);
    }
    else if (name == "composer.submit") app.submit_composer();
    else if (name == "run.setup.toggle") {
        const bool open = Rwidget_get_visibility(app.id("run.setup")) != R_VISIBLE;
        if (open) app.remember_overlay_focus();
        Rwidget_set_visibility(app.id("recall.palette"), R_COLLAPSED);
        Rwidget_set_visibility(app.id("agent.picker"), R_COLLAPSED);
        Rwidget_set_visibility(app.id("command.palette"), R_COLLAPSED);
        Rwidget_set_visibility(app.id("theme.gallery"), R_COLLAPSED);
        if (open) {
            app.run_setup_return_tab_ = app.active_view(app.id("center.tabs"));
            if (app.run_setup_return_tab_ == 5) app.place_composer_panel("run.setup", "tesseract.setup", "tesseract.composer.shell", false);
            else if (app.run_setup_return_tab_ == 8) app.place_composer_panel("run.setup", "sprite.setup", "sprite.shell", false);
            else if (app.run_setup_return_tab_ == 9) app.place_composer_panel("run.setup", "score.setup", "score.shell", false);
            else if (app.run_setup_return_tab_ == 7) app.place_composer_panel("run.setup", "stage.setup", "stage.shell", false);
            else app.place_composer_panel("run.setup", "run.setup.toggle", "composer.shell", false);
        }
        Rwidget_set_visibility(app.id("run.setup"), open ? R_VISIBLE : R_COLLAPSED);
        if (open) {
            app.fill_run_mind();
            Rwidget_focus(app.id(("run.harness:" + std::to_string(static_cast<int>(app.harness_))).c_str()));
        } else {
            app.set_active_view(app.id("center.tabs"), app.run_setup_return_tab_);
            if (!app.restore_overlay_focus()) Rwidget_focus(app.id(app.run_setup_return_tab_ == 5 ? "tesseract.composer" : "composer"));
        }
    }
    else if (name == "run.setup.close") {
        Rwidget_set_visibility(app.id("run.setup"), R_COLLAPSED);
        app.set_active_view(app.id("center.tabs"), app.run_setup_return_tab_);
        if (!app.restore_overlay_focus()) Rwidget_focus(app.id(app.run_setup_return_tab_ == 5 ? "tesseract.composer" : "composer"));
    }
    else if (name == "composer.focus") {
        // From code selected in Files, the selection comes along as a mention.
        if (app.code_selection_live()) return app.code_selection_action(App::CodeAction::Mention);
        app.set_active_view(app.id("center.tabs"), 0);
        Rwidget_focus(app.id("composer"));
    }
    else if (name == "composer.image.paste") {
        const bool tesseract = app.active_view(app.id("center.tabs")) == 5;
        if (!app.paste_image(tesseract)) app.set_status("The clipboard does not hold an image");
    }
    else if (name == "run.stop") app.stop_run();
    else if (name == "run.retry") app.retry_run();
    else if (name == "queue.cancel") app.cancel_queued();
    else if (name == "workspace.open") app.open_workspace();
    else if (name == "workspace.menu") app.open_workspace_menu();
    else if (name == "workspace.gather") app.gather_stellar_files();
    else if (name == "workspace.close") app.close_workspace_tab(app.session_.active());
    else if (name == "workspace.next") app.cycle_workspace_tab(1);
    else if (name == "workspace.previous") app.cycle_workspace_tab(-1);
    else if (name == "thread.new.outside") app.new_outside_chat();
    else if (name == "code.origin.chat") app.code_origin_action(true);
    else if (name == "code.origin.change") app.code_origin_action(false);
    else if (name == "code.attach") app.attach_open_file();
    else if (name == "code.browser") {
        if (app.current_code_modified_ && !app.save_code_file(true)) return;
        if (!Ropen_url(App::file_url(app.current_code_path_).c_str())) app.set_status("No browser answered");
    }
    else if (name == "code.full") app.set_web_full(!app.web_full_);
    else if (name == "code.fold.menu") {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        int line = 0;
        Rwidget_get_rect(app.id("code.fold.box"), &x, &y, &w, &h);
        Rtext_editor_get_cursor(app.id("code.editor"), &line, nullptr);
        app.open_fold_menu(x + w - 240.0f, y + h + 4.0f, line);
    }
    else if (name == "code.selection.mention") app.code_selection_action(App::CodeAction::Mention);
    else if (name == "code.selection.explain") app.code_selection_action(App::CodeAction::Explain);
    else if (name == "code.selection.fix") app.code_selection_action(App::CodeAction::Fix);
    else if (name == "code.selection.find") app.code_selection_action(App::CodeAction::Find);
    else if (name == "code.selection.copy") app.code_selection_action(App::CodeAction::Copy);
    else if (name == "selection.copy") app.selection_action(0);
    else if (name == "selection.quote") app.selection_action(1);
    else if (name == "selection.new") app.selection_action(2);
    else if (name == "thread.new") app.encore_new_chat();  // outside Encore: new_thread
    else if (name == "thread.rename") {
        // From the command palette or a scripted run: rename the chat on screen.
        app.renaming_thread_ = app.current_thread_id_;
        app.threads_dirty_ = true;
    }
    else if (name == "thread.view") app.toggle_archived_threads();
    else if (name == "thread.archive") app.archive_selected_thread();
    else if (name == "agent.new") app.open_agent_marketplace();
    else if (name == "agent.blank") app.new_agent();
    else if (name == "agent.skills.open") {
        app.refresh_catalog_lists();
        app.set_active_view(app.id("more.tabs"), 0);
        app.set_active_view(app.id("center.tabs"), 3);
        app.set_active_view(app.id("agents.views"), 2);
        // Start on what the agent already has; with nothing attached, start in the catalog.
        const auto attached = std::find_if(app.all_skills_.begin(), app.all_skills_.end(), [](const auto& row) { return row.attached; });
        app.skill_filter_ = attached == app.all_skills_.end() ? 0 : 2;
        if (attached != app.all_skills_.end()) app.skill_selected_ = attached->name;
        else if (!app.selected_skill() && !app.catalog_.skills().empty()) app.skill_selected_ = app.catalog_.skills().front().name;
        app.refresh_catalog_lists();
    }
    else if (name == "skills.filter.catalog" || name == "skills.filter.workspace" || name == "skills.filter.attached") {
        app.skill_filter_ = name == "skills.filter.catalog" ? 0 : name == "skills.filter.workspace" ? 1 : 2;
        app.refresh_catalog_lists();
    }
    else if (name == "catalog.search") app.refresh_catalog_lists();
    else if (name == "catalog.agent.add") app.add_catalog_agent();
    else if (name == "catalog.skill.install") app.toggle_skill_install();
    else if (name == "catalog.skill.attach") app.toggle_skill_attach();
    else if (name == "agent.save") app.save_agent();
    else if (name == "agent.delete") app.delete_agent();
    else if (name == "agent.open") {
        const auto row = Rlist_view_get_selected(sender);
        if (row >= 0 && row < static_cast<int>(app.agent_rows_.size())) app.open_agent(app.agent_rows_[row]);
    }
    else if (name == "wiki.new") app.new_note();
    else if (name == "wiki.save") app.save_note();
    else if (name == "wiki.open") {
        const auto row = Rlist_view_get_selected(sender);
        if (row >= 0 && row < static_cast<int>(app.note_rows_.size())) {
            app.open_note(app.note_rows_[row]);
            app.open_knowledge_view(1);
        }
    }
    else if (name == "proposal.open") app.open_proposal();
    else if (name == "proposal.accept") app.accept_proposal();
    else if (name == "proposal.discard") app.discard_proposal();
    else if (name == "checkpoint.review") {
        app.set_sidebar_visibility(false, false);
        if (!app.run_close_checkpoint_id_.empty() && app.checkpoint_store_.find(app.run_close_checkpoint_id_)) {
            app.open_checkpoint(app.run_close_checkpoint_id_);
        } else if (app.selected_checkpoint_id_.empty() && !app.checkpoint_store_.checkpoints().empty()) {
            app.open_checkpoint(app.checkpoint_store_.checkpoints().front().id);
        }
        app.set_active_view(app.id("review.tabs"), 0);
        app.set_active_view(app.id("center.tabs"), 4);
        if (const auto* checkpoint = app.checkpoint_store_.find(app.selected_checkpoint_id_)) {
            app.show_review_part(checkpoint->changes.empty() && !checkpoint->checks.empty() ? 1 : 0);
        }
        app.focus_review();
    }
    else if (name == "checkpoint.history_changed") {
        const auto index = Rcombo_box_get_selected(sender);
        if (index >= 0 && index < static_cast<int>(app.checkpoint_rows_.size())) app.open_checkpoint(app.checkpoint_rows_[index]);
    }
    else if (name.rfind("review.", 0) == 0 && app.review_action(name)) return;
    else if (name.rfind("watch.", 0) == 0 && app.watch_action(name)) return;
    else if (app.studio_action(name)) return;
    else if (app.handback_action(name)) return;
    else if (app.direction_action(name)) return;
    else if (app.stage_action(name)) return;
    else if (app.sprites_action(name)) return;
    else if (app.music_action(name)) return;
    else if (app.milestone_action(name)) return;
    else if (app.room_action(name)) return;
    else if (app.builds_action(name)) return;
    else if (name == "checkpoint.open") app.open_checkpoint_file();
    else if (name == "checkpoint.restore") app.restore_checkpoint();
    else if (name == "verification.open_diagnostic") app.open_diagnostic();
    else if (name == "verification.rerun") app.rerun_verification();
    else if (name == "verification.fix") app.fix_failed_check(app.selected_checkpoint_id_);
    else if (name == "verification.watch") app.toggle_watch_checks();
    else if (name == "wiki.preview") {
        app.open_knowledge_view(1);
        app.set_active_view(app.id("wiki.tabs"), 1);
        app.update_preview();
    }
    else if (name == "harness.changed") { app.change_harness(Rcombo_box_get_selected(sender)); app.refresh_run_setup_summary(); }
    else if (name == "run.mode.changed") { app.change_run_mode(Rcombo_box_get_selected(sender)); app.refresh_run_setup_summary(); }
    else if (name == "model.changed") { app.change_model(Rcombo_box_get_selected(sender)); app.refresh_run_setup_summary(); }
    else if (name == "lead.agent.open") app.open_lead_agent_menu(sender);
    else if (name == "agent.docs.toggle") app.toggle_agent_docs();
    else if (name == "effort.changed") { app.change_effort(Rcombo_box_get_selected(sender)); app.refresh_run_setup_summary(); }
    else if (name == "mode.build") app.change_run_mode(0);
    else if (name == "mode.ask") app.change_run_mode(1);
    else if (name == "mode.review") app.change_run_mode(2);
    else if (name == "context.clear") app.clear_context();
    else if (name == "context.compact") app.compact_context();
    else if (name == "palette.commands") app.open_palette(App::PaletteMode::Commands);
    else if (name == "palette.files") app.open_palette(App::PaletteMode::Files);
    else if (name == "files.fold") app.fold_files();
    else if (name == "palette.search") app.open_palette(App::PaletteMode::Content);
    else if (name == "palette.changed") app.palette_changed();
    else if (name == "palette.open") app.open_palette_result();
    else if (name == "palette.close") app.close_palette();
    else if (name == "recall.open") {
        // The button that opens Recall also closes it, like the composer's other pickers.
        if (Rwidget_get_visibility(app.id("recall.palette")) == R_VISIBLE) app.close_recall();
        else app.open_recall(sender);
    }
    else if (name == "recall.close") app.close_recall();
    else if (name == "endurance.brief.edit") {
        // (at the end of what is written, where the next word goes)
        Rwidget_focus(app.id("endurance.input"));
        Rtext_editor_set_cursor(app.id("endurance.input"), 1 << 20, 1 << 20);
    }
    else if (name == "recall.changed") app.refresh_recall();
    else if (name == "recall.use") app.use_recall();
    else if (name == "recall.pin") app.toggle_recall_pin();
    else if (name == "recall.erase") app.erase_recall();
    else if (name == "nav.chat") {
        app.leave_forge();
        app.set_active_view(app.id("center.tabs"), 0);
        Rwidget_focus(app.id("composer"));
    }
    else if (name == "nav.canvas") { app.leave_forge(); app.open_tesseract(); }
    else if (name == "nav.workflows") app.open_endurance();
    else if (name == "nav.compare") app.open_compare();
    else if (name == "compare.start") app.start_compare();
    else if (name == "compare.stop") {
        app.compare_.stop();
        app.refresh_compare();
        app.set_status("Comparison stopped · both worktrees are kept until you discard them");
    }
    else if (name == "compare.discard") app.discard_compare();
    else if (name == "compare.new") {
        app.compare_new_ = true;
        app.refresh_compare();
        Rwidget_focus(app.id("compare.prompt"));
    }
    else if (name == "compare.a.keep" || name == "compare.b.keep") app.keep_compare(name == "compare.a.keep" ? 0 : 1);
    else if (name.rfind("compare.", 0) == 0 && name.find(".show.") != std::string::npos) {
        // A lane's Answer | Diff switch.
        const std::string side = name.substr(8, 1);
        const bool diff = name.substr(name.size() - 4) == "diff";
        app.set_active_view(app.id(("compare." + side + ".view").c_str()), diff ? 1 : 0);
        controls::set_segment(app.id(("compare." + side + ".show.answer").c_str()), !diff);
        controls::set_segment(app.id(("compare." + side + ".show.diff").c_str()), diff);
    }
    else if (name == "compare.a.review" || name == "compare.b.review") app.review_compare(name == "compare.a.review" ? 0 : 1);
    else if (name == "compare.history") {
        const auto index = Rcombo_box_get_selected(app.id("compare.history"));
        if (!app.loading_compare_ && index >= 0 && index < static_cast<int>(app.compare_history_rows_.size()) &&
            app.compare_.open(app.compare_history_rows_[index])) {
            app.compare_new_ = false;
            app.refresh_compare();
        }
    }
    else if (name == "nav.files") {
        app.set_active_view(app.id("center.tabs"), 1);
        app.show_code_editor(!app.current_code_path_.empty());
        app.rebuild_file_tree();
        Rwidget_focus(app.id("workspace.files"));
    }
    else if (name == "nav.agents") {
        app.set_sidebar_visibility(false, false);
        app.set_active_view(app.id("more.tabs"), 0);
        app.set_active_view(app.id("center.tabs"), 3);
        Rwidget_focus(app.id(app.current_agent_ >= 0 ? "agent.editor" : "agents.list.new"));
    }
    else if (name == "nav.review") {
        app.set_sidebar_visibility(false, false);
        app.set_active_view(app.id("center.tabs"), 4);
        app.focus_review();
    }
    else if (name == "review.start_build") {
        app.change_run_mode(0);
        app.set_active_view(app.id("center.tabs"), 0);
        Rwidget_focus(app.id("composer"));
    }
    else if (name == "nav.knowledge") app.open_knowledge_view();
    else if (name == "nav.worktrees") {
        app.leave_forge();
        app.set_sidebar_visibility(false, false);
        app.refresh_missions();
        app.set_active_view(app.id("more.tabs"), 3);
        app.set_active_view(app.id("center.tabs"), 3);
        // Without a repository the view has one thing to do; start on it.
        if (app.repositories_.empty()) Rwidget_focus(app.id("mission.nogit.init"));
        // Otherwise the caret is in the composer, as on every page that has one.
        else if (app.active_mission_id_.empty()) Rwidget_focus(app.id("mission.title"));
    }
    else if (name == "compare.git.init") app.initialize_git(true);
    else if (name == "mission.git.init") app.initialize_git(false);
    else if (name == "nav.settings") app.open_settings();
    else if (app.remote_action(name)) {}
    else if (app.automata_action(name)) {}
    else if (app.update_action(name)) {}
    else if (name == "activity.open") {
        if (app.right_sidebar_visible_ && app.active_view(app.id("right.tabs")) == 0) app.set_sidebar_visibility(false, false);
        else app.show_context(0);
    }
    else if (name == "alerts.view") app.show_context(3);
    else if (name == "context.close") app.set_sidebar_visibility(false, false);
    else if (name == "picture.previous") app.show_picture(app.side_picture_ > 0 ? app.side_picture_ - 1 : app.side_pictures_.size() - 1);
    else if (name == "picture.next") app.show_picture(app.side_picture_ + 1 < app.side_pictures_.size() ? app.side_picture_ + 1 : 0);
    else if (name == "picture.files") { if (app.side_picture_ < app.side_pictures_.size()) app.open_code_file(app.side_pictures_[app.side_picture_]); }
    else if (name == "navigation.search") app.refresh_lists();
    else if (name == "settings.search") app.filter_settings();
    else if (name == "knowledge.search") app.refresh_knowledge();
    else if (name == "knowledge.search.clear") {
        Rtext_input_set_text(app.id("knowledge.search"), "");
        app.refresh_knowledge();
        Rwidget_focus(app.id("knowledge.search"));
    }
    else if (name == "knowledge.open_tab") app.open_knowledge_view();  // Ctrl+K, the palette, Universe
    else if (name == "knowledge.open") app.open_knowledge(Rlist_view_get_selected(sender));
    else if (name == "memory.open") app.open_memory();
    else if (app.universe_action(name)) return;
    else if (name == "memory.forget") app.forget_memory();
    else if (name == "tesseract.open") app.open_tesseract();
    else if (name == "tesseract.export") app.export_tesseract_react();
    else if (name == "tesseract.pages") app.open_canvas_pages();
    else if (name == "tesseract.page.new") app.new_canvas_page();
    else if (name == "tesseract.variations") {
        const auto* chosen = app.tesseract_.root(app.tesseract_.selected_id());
        if (!chosen && app.tesseract_.roots().size() == 1) chosen = &app.tesseract_.roots().front();
        if (!chosen) app.set_status("Select the frame to make takes of");
        else app.ask_tesseract("Make three variations of the frame “" + chosen->name + "” (id " + chosen->id + "), each a real alternative.", true);
    }
    else if (name == "tesseract.import") {
        app.ask_tesseract("Bring this file onto the canvas as an editable frame: @", false);
    }
    else if (name == "tesseract.replay") {
        app.tesseract_.replay();
        Rwidget_invalidate(app.id("tesseract.canvas"));
        app.refresh_tesseract_chrome();
    }
    else if (name == "tesseract.fit") {
        app.tesseract_.fit();
        Rwidget_invalidate(app.id("tesseract.canvas"));
        app.refresh_tesseract_chrome();
    }
    else if (name == "tesseract.zoom.in" || name == "tesseract.zoom.out") {
        app.tesseract_.zoom_by(name == "tesseract.zoom.in" ? 1.25f : 0.8f);
        Rwidget_invalidate(app.id("tesseract.canvas"));
        app.refresh_tesseract_chrome();
    }
    else if (name == "tesseract.zoom.reset") {
        app.tesseract_.zoom_by(100.0f / std::max(1.0f, app.tesseract_.zoom_percent()));
        Rwidget_invalidate(app.id("tesseract.canvas"));
        app.refresh_tesseract_chrome();
    }
    else if (name == "composer.quote.clear") { app.clear_quote(); Rwidget_focus(app.id("composer")); }
    else if (name == "tesseract.selection.clear") {
        app.finish_tesseract_text_edit(false);
        app.tesseract_.clear_selection();
        Rwidget_invalidate(app.id("tesseract.canvas"));
        app.refresh_tesseract_chrome();
    }
    else if (name == "mission.open") {
        app.refresh_missions();
        app.set_active_view(app.id("more.tabs"), 3);
        app.set_active_view(app.id("center.tabs"), 3);
    }
    else if (name == "mission.create") app.create_mission();
    else if (name == "mission.review") {
        if (!app.selected_mission_id_.empty()) app.review_mission(app.selected_mission_id_);
    }
    else if (name == "mission.apply") app.apply_mission();
    else if (name == "mission.apply_hunk") app.apply_mission_hunk();
    else if (name == "mission.discard") app.discard_mission();
    else if (name == "mission.land") app.land_mission(app.selected_mission_id_, "commit", {});
    else if (name == "mission.sync") app.sync_mission(app.selected_mission_id_, {});
    else if (name == "mission.return") app.return_from_mission();
    else if (name == "mission.enter") app.enter_mission();
    else if (name == "mission.review.active") app.open_active_mission_review();
    else if (name == "splash.skip") app.dismiss_splash();
    else if (name == "splash.sound") app.toggle_splash_sound();
    else if (name == "endurance.open") app.open_endurance();
    else if (name == "endurance.step.first") {
        // Scripted runs: the first step's inspector, without clicking the canvas.
        app.open_endurance();
        app.select_endurance_step(0);
        app.show_context(4);
        app.set_sidebar_visibility(false, true);
    }
    else if (name == "endurance.yaml.show") {
        // Scripted runs and shortcuts: straight to the workflow's YAML.
        app.open_endurance();
        app.set_active_view(app.id("endurance.views"), 1);
    }
    else if (name == "endurance.workflow") app.select_endurance_workflow(Rcombo_box_get_selected(sender));
    else if (name == "endurance.new") {
        app.endurance_store_.create_workflow(harness_key(app.harness_));
        app.refresh_endurance_workflows(static_cast<int>(app.endurance_workflows_.size()));
    }
    else if (name == "endurance.duplicate") {
        if (const auto* workflow = app.current_endurance_workflow()) {
            const auto copy = app.endurance_store_.duplicate_workflow(*workflow);
            app.refresh_endurance_workflows();
            for (int i = 0; i < static_cast<int>(app.endurance_workflows_.size()); ++i) {
                if (app.endurance_workflows_[i].path == copy.path) app.select_endurance_workflow(i);
            }
        }
    }
    else if (name == "endurance.validate") {
        if (app.validate_endurance_yaml(true)) app.set_status(Rlabel_get_text(app.id("endurance.yaml.status")));
    }
    else if (name == "endurance.more") app.open_mission_menu();
    else if (name == "endurance.run") app.submit_place(3);
    else if (name == "endurance.view") {
        if (app.active_view(sender) == 2) app.refresh_endurance_runs();
        // The flight plan's tools belong to its tab.
        Rwidget_set_visibility(app.id("endurance.graph.tools"), app.active_view(sender) == 0 ? R_VISIBLE : R_COLLAPSED);
        app.rebuild_endurance_graph();
    }
    else if (name == "endurance.recurrence.toggle") app.toggle_endurance_recurrence();
    else if (app.endurance_schedule_action(name, sender)) {}
    else if (name == "endurance.graph.fit") app.fit_endurance_graph();
    else if (name == "endurance.graph.zoom.in" || name == "endurance.graph.zoom.out" || name == "endurance.graph.zoom.reset") {
        // The same three as the Design canvas's: a quarter closer, a fifth further, back to 100%.
        const auto graph = app.id("endurance.graph");
        float x = 0.0f, y = 0.0f, zoom = 1.0f;
        Rnode_graph_get_view(graph, &x, &y, &zoom);
        const float next = name == "endurance.graph.zoom.reset" ? 1.0f : std::clamp(zoom * (name == "endurance.graph.zoom.in" ? 1.25f : 0.8f), 0.25f, 2.0f);
        Rnode_graph_set_view(graph, x, y, next);
        Rwindow_request_redraw(app.window_);
    }
    else if (name == "endurance.graph.layout") app.layout_endurance_graph();
    else if (name == "endurance.step.add") app.add_endurance_step();
    else if (name == "endurance.step.duplicate") app.duplicate_endurance_step();
    else if (name == "endurance.step.delete") app.delete_endurance_step();
    else if (name == "endurance.step.changed") {
        app.update_endurance_step();
        app.rebuild_endurance_graph();
    }
    else if (name == "endurance.run.open") app.open_endurance_run(Rlist_view_get_selected(sender));
    else if (name == "endurance.run.select") app.open_endurance_run(Rcombo_box_get_selected(sender));
    else if (name == "endurance.run.stop") app.stop_endurance_run();
    else if (name == "endurance.run.resume") app.resume_endurance_run();
    else if (name == "endurance.clock.toggle") {
        app.endurance_clock_hidden_ = !app.endurance_clock_hidden_;
        app.refresh_endurance_clock();
    }
    else if (name == "endurance.log.toggle") {
        app.endurance_log_hidden_ = !app.endurance_log_hidden_;
        app.endurance_log_shown_ = {};
        app.refresh_endurance_log();
    }
    else if (name == "endurance.approval.accept") app.approve_endurance_run(true);
    else if (name == "endurance.approval.reject") app.approve_endurance_run(false);
    else if (name == "theme.browser") {
        if (Rwidget_get_visibility(app.id("theme.gallery")) == R_VISIBLE) app.close_theme_gallery();
        else app.open_theme_gallery();
    }
    else if (name == "theme.gallery.close") app.close_theme_gallery();
    else if (name == "theme.gallery.previous") app.move_theme_gallery(-1);
    else if (name == "theme.gallery.next") app.move_theme_gallery(1);
    else if (name == "theme.gallery.dark") app.select_theme(theme_index(app.theme_gallery_.family(), 0));
    else if (name == "theme.gallery.light") app.select_theme(theme_index(app.theme_gallery_.family(), 1));
    else if (name == "theme.gallery.glass") app.select_theme(theme_index(app.theme_gallery_.family(), 2));
    else if (name == "tesseract.prompt.hide" || name == "tesseract.prompt.show") {
        // The prompt panel folds into a round button in the same place, freeing the canvas.
        const bool show = name == "tesseract.prompt.show";
        Rwidget_set_visibility(app.id("tesseract.composer.shell"), show ? R_VISIBLE : R_COLLAPSED);
        Rwidget_set_visibility(app.id("tesseract.prompt.pill"), show ? R_COLLAPSED : R_VISIBLE);
        if (show) Rwidget_focus(app.id("tesseract.composer"));
        else Rwidget_focus(app.id("tesseract.canvas"));
        Rwindow_request_redraw(app.window_);
    }
    else if (name == "files.column.toggle" || name == "agents.column.toggle") {
        // The list beside an editor folds away for more room, like the navigation sidebar.
        const auto column = app.id(name == "files.column.toggle" ? "files.column" : "agents.column");
        const bool shown = Rwidget_get_visibility(column) == R_VISIBLE;
        Rwidget_set_visibility(column, shown ? R_COLLAPSED : R_VISIBLE);
        app.set_status(shown ? "List folded · the toggle beside the title brings it back" : "List shown");
    }
    else if (name == "theme.earth") app.select_theme(12);
    else if (name == "theme.earth.light") app.select_theme(13);
    else if (name == "theme.earth.glass") app.select_theme(14);
    else if (name == "theme.miller") app.select_theme(3);
    else if (name == "theme.miller.light") app.select_theme(8);
    else if (name == "theme.miller.glass") app.select_theme(15);
    else if (name == "theme.mann") app.select_theme(4);
    else if (name == "theme.mann.dark") app.select_theme(9);
    else if (name == "theme.mann.glass") app.select_theme(16);
    else if (name == "theme.edmunds") app.select_theme(5);
    else if (name == "theme.edmunds.dark") app.select_theme(10);
    else if (name == "theme.edmunds.glass") app.select_theme(17);
    else if (name == "theme.gargantua") app.select_theme(6);
    else if (name == "theme.gargantua.light") app.select_theme(11);
    else if (name == "theme.gargantua.glass") app.select_theme(18);
    else if (name == "appearance.toggle") app.toggle_appearance();
    else if (name == "appearance.flip") app.flip_appearance();
    else if (name == "knowledge.how") {
        const bool open = Rwidget_get_visibility(app.id("knowledge.empty.steps")) != R_VISIBLE;
        Rwidget_set_visibility(app.id("knowledge.empty.steps"), open ? R_VISIBLE : R_COLLAPSED);
        Rbutton_set_text(app.id("knowledge.empty.how"), open ? "Hide how it works" : "How knowledge works");
    }
    else if (name == "status.go" && !app.status_action_.empty()) {
        const auto action_name = app.status_action_;
        app.set_status("");
        App::action(sender, action_name.c_str(), &app);
    }
    else if (name == "settings.toggle") app.toggle_settings();
    else if (name == "settings.close") app.close_settings();
    else if (name == "settings.harness.changed") app.change_harness(Rcombo_box_get_selected(sender));
    else if (name == "settings.vector") app.toggle_vector_recall();
    else if (name == "settings.chatter") app.toggle_mission_chatter();
    else if (name == "settings.cues") {
        app.landing_sound_ = Rcheckbox_is_checked(app.id("settings.cues"));
        app.save_profile();
        if (app.landing_sound_) app.landing_cue_.load(ui_dir() / "audio" / "landing.wav"), app.landing_cue_.play();
        app.set_status(app.landing_sound_ ? "Sound on landing on · you hear runs end while Stellar is in the background" : "Sound on landing off");
    }
    else if (name == "settings.motion") {
        app.reduce_motion_ = Rcheckbox_is_checked(app.id("settings.motion"));
        app.apply_motion();
        app.save_profile();
        app.set_status(app.reduce_motion_ ? "Reduce motion on · nothing moves by itself" : "Reduce motion off · your system's setting still applies");
    }
    else if (name == "settings.font") app.change_fonts();
    else if (name == "activity.live") app.show_context(0);
    else if (name == "settings.interface.decrease") app.zoom_interface(-0.1f);
    else if (name == "settings.interface.reset") app.zoom_interface(0.0f);
    else if (name == "settings.interface.increase") app.zoom_interface(0.1f);
    else if (name == "settings.editor.decrease") app.zoom_editors(-0.1f);
    else if (name == "settings.editor.reset") app.zoom_editors(0.0f);
    else if (name == "settings.editor.increase") app.zoom_editors(0.1f);
    else if (name == "shortcut.changed") app.refresh_shortcut_editor();
    else if (name == "shortcut.rebind") app.begin_shortcut_rebind();
    else if (name == "shortcut.reset") app.reset_shortcut();
    else if (name == "alerts.open") app.open_notification();
    else if (name == "alerts.clear") app.clear_notifications();
    else if (app.storage_action(name)) {}
    else if (name == "status.undo") app.take_undo(true);
    else if (name == "sidebar.left") app.toggle_sidebar(true);
    else if (name == "sidebar.right") app.toggle_sidebar(false);
    else if (name == "graph.fit") Rnode_graph_frame_all(app.id("graph"));
    else if (name == "graph.toggle") {
        // The crew map is a page of its own (it was the Live tab of Missions, where it did not belong).
        app.set_active_view(app.id("center.tabs"), 3);
        app.set_active_view(app.id("more.tabs"), 5);
        Rnode_graph_frame_all(app.id("graph"));
        Rwidget_focus(app.id("graph"));
    }
    else if (name == "code.save") app.save_code_file();
    else if (name == "agent.mode.card") app.set_agent_card(true);
    else if (name == "agent.mode.source") app.set_agent_card(false);
    else if (name == "code.mode.edit") app.set_code_preview(false);
    else if (name == "code.mode.preview") app.set_code_preview(true);
    else if (name == "code.width.centered" || name == "code.width.wide") {
        app.preview_wide_ = name == "code.width.wide";
        app.apply_code_view();
        app.save_profile();
    }
    else if (name == "file.save") {
        if (app.active_view(app.id("center.tabs")) == 1) app.save_code_file();
        else if (app.active_view(app.id("center.tabs")) == 2 && app.active_view(app.id("endurance.views")) == 1) app.validate_endurance_yaml(true);
        else if (app.active_view(app.id("center.tabs")) == 3 && app.active_view(app.id("more.tabs")) == 0) app.save_agent();
        else if (app.active_view(app.id("center.tabs")) == 3 && app.active_view(app.id("more.tabs")) == 4 && app.active_view(app.id("knowledge.tabs")) == 1) app.save_note();
    }
}

void App::list_selection(Rid list, int index, void* user) {
    auto& app = *static_cast<App*>(user);
    if (list == app.id("agents")) {
        if (index >= 0 && index < static_cast<int>(app.agent_rows_.size())) app.open_agent(app.agent_rows_[index]);
    } else if (list == app.id("knowledge.results")) app.open_knowledge(index);
    else if (list == app.id("recall.results")) {
        const bool valid = index >= 0 && index < static_cast<int>(app.recall_rows_.size());
        Rwidget_set_enabled(app.id("recall.pin"), valid);
        Rwidget_set_enabled(app.id("recall.erase"), valid);
        const auto* prompt = valid ? app.recall_store_.find(app.recall_rows_[index]) : nullptr;
        Rbutton_set_text(app.id("recall.pin"), prompt && prompt->pinned ? "Unpin" : "Pin");
    }
    else if (list == app.id("wiki")) {
        if (index < 0 || index >= static_cast<int>(app.note_rows_.size())) return;
        app.open_note(app.note_rows_[index]);
    }
}

void App::tab_changed(Rid tabs, int index, void* user) {
    auto& app = *static_cast<App*>(user);
    if (tabs == app.id("wiki.tabs") && index == 1) app.update_preview();
}

void App::wiki_link(Rid label, const char* url, void* user) {
    auto& app = *static_cast<App*>(user);
    (void)label;
    const std::string target = url;
    if (target.rfind("file:", 0) == 0) {
        const auto decoded = url_decode(target.substr(5));
        const auto reference = editor_reference(app.workspace_.root(), decoded);
        if (!reference) {
            app.set_status("File is not available inside this workspace: " + decoded);
            return;
        }
        app.open_code_file(reference->path, reference->line);
        return;
    }
    if (target.rfind("wiki:", 0) != 0) {
        // From the chat, and an address of this computer from anywhere, it opens beside the chat.
        const bool web = target.rfind("http://", 0) == 0 || target.rfind("https://", 0) == 0;
        if (web && (app.active_view(app.id("center.tabs")) == 0 || local_port(target))) app.encore_pending_.push_back([&app, target] { app.browse(target); });
        else Ropen_url(url);
        return;
    }
    const auto decoded = url_decode(target.substr(5));
    const auto title = lowercase(decoded);
    const auto found = std::find_if(app.notes_.begin(), app.notes_.end(), [&](const auto& note) {
        return lowercase(note.title) == title;
    });
    if (found == app.notes_.end()) {
        app.set_status("Wiki note not found: " + target.substr(5));
        return;
    }
    app.open_note(static_cast<int>(found - app.notes_.begin()));
    // A link in a chat answer or a knowledge record leads to the note itself.
    app.open_knowledge_view(1);
}

bool App::has_animation_frames() const {
    if (splash_.active()) return splash_.animating();
    if (Raccessibility_get_reduce_motion()) return false;
    return Rwidget_get_visibility(id("theme.gallery")) == R_VISIBLE ||
        (endurance_.busy() && active_view(id("center.tabs")) == 2 && active_view(id("endurance.views")) == 0) ||
        (universe_open() && (scene_speed_ > 0.02 || memory_.moving() || universe_playing_)) ||
        (active_view(id("center.tabs")) == 5 && tesseract_.empty());
}

// Tab in a prompt editor moves on instead of indenting, so the keyboard is never held there. While
// the completion list is open the key still belongs to it.
bool App::composer_tab_key(Rid editor, const REvent* event) {
    if (event->type != R_EVENT_KEY_DOWN || event->key != R_KEY_TAB) return false;
    if (event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER)) return false;
    if (Rwindow_has_popup(window_)) return false;
    composer_tab_ = (event->modifiers & R_MOD_SHIFT) ? -1 : 1;
    composer_tab_editor_ = editor;
    return true;
}

Rid App::open_overlay() const {
    for (const char* name : {"command.palette", "recall.palette", "run.setup", "agent.picker", "chip.picker", "theme.gallery", "captain.panel"}) {
        if (Rwidget_get_visibility(id(name)) == R_VISIBLE) return id(name);
    }
    return R_INVALID_ID;
}

// Overlays hand the keyboard back to the control that had it when they opened.
void App::remember_overlay_focus() {
    if (Rwidget_is_valid(open_overlay())) return;  // one overlay replacing another keeps the first return point
    overlay_return_focus_ = Rwindow_get_focused_widget(window_);
    overlay_return_tab_ = active_view(id("center.tabs"));
    // A button that was clicked had the keyboard only for that click: giving it back would draw the
    // focus ring around it, since Escape is a key. It goes back to where the person was writing.
    overlay_return_clicked_ = Rwidget_is_valid(overlay_return_focus_) && Rwidget_get_type(overlay_return_focus_) == R_WIDGET_BUTTON &&
        !Rwidget_is_focus_visible(overlay_return_focus_);
    if (overlay_return_clicked_) overlay_return_focus_ = typing_focus_;
}

// Once a frame: the last field that was written in, for an overlay opened by a click.
void App::note_typing_focus() {
    const auto focused = Rwindow_get_focused_widget(window_);
    if (!Rwidget_is_valid(focused) || focused == typing_focus_ || Rwidget_is_valid(open_overlay())) return;
    const auto type = Rwidget_get_type(focused);
    if (type == R_WIDGET_TEXT_EDITOR || type == R_WIDGET_TEXT_INPUT) typing_focus_ = focused;
}

bool App::restore_overlay_focus() {
    const auto widget = std::exchange(overlay_return_focus_, R_INVALID_ID);
    const bool clicked = std::exchange(overlay_return_clicked_, false);
    if (active_view(id("center.tabs")) != overlay_return_tab_) return false;
    bool there = Rwidget_is_valid(widget);
    for (auto at = widget; there && Rwidget_is_valid(at); at = Rwidget_get_parent(at)) {
        there = Rwidget_get_visibility(at) == R_VISIBLE && Rwidget_is_enabled(at);
    }
    if (there) Rwidget_focus(widget);
    // Nothing was being written on this page: Chat has its composer, elsewhere nothing has the keyboard.
    else if (clicked && overlay_return_tab_ == 0) Rwidget_focus(id("composer"));
    else if (clicked) Rwindow_clear_focus(window_);
    return there || clicked;
}

// Run setup and Recall have no Close button: a press anywhere else puts them away, and the press
// still does what it was aimed at. Their own lists (a picker's menu) are popups and count as inside.
void App::dismiss_overlay_outside(float x, float y) {
    if (Rwindow_has_popup(window_)) return;
    const auto inside = [&](const char* name) {
        float left = 0.0f, top = 0.0f, width = 0.0f, height = 0.0f;
        Rwidget_get_rect(id(name), &left, &top, &width, &height);
        return x >= left && x < left + width && y >= top && y < top + height;
    };
    // The focus does not stay behind in a control that is no longer shown.
    const auto put_away = [&](const char* name, const char* back) {
        const auto overlay = id(name);
        auto at = Rwindow_get_focused_widget(window_);
        while (Rwidget_is_valid(at) && at != overlay) at = Rwidget_get_parent(at);
        Rwidget_set_visibility(overlay, R_COLLAPSED);
        if (at == overlay) Rwidget_focus(id(back));
    };
    if (Rwidget_get_visibility(id("run.setup")) == R_VISIBLE && !inside("run.setup") && !inside("run.setup.toggle") && !inside("tesseract.setup")) {
        put_away("run.setup", run_setup_return_tab_ == 5 ? "tesseract.composer" : "composer");
    }
    if (Rwidget_get_visibility(id("recall.palette")) == R_VISIBLE && !inside("recall.palette") && !inside(composer_recall(recall_composer_))) {
        put_away("recall.palette", composer_editor(recall_composer_));
    }
    if (Rwidget_get_visibility(id("agent.picker")) == R_VISIBLE && !inside("agent.picker") && !inside(composer_agent(agent_picker_composer_))) {
        put_away("agent.picker", composer_editor(agent_picker_composer_));
    }
    if (chip_picker_for_ >= 0 && !inside("chip.picker")) {
        const auto chip = composer_chips_[static_cast<size_t>(chip_picker_for_)].button;
        float left = 0.0f, top = 0.0f, width = 0.0f, height = 0.0f;
        Rwidget_get_rect(chip, &left, &top, &width, &height);
        // A press on the chip itself closes it through the chip's own click.
        if (!(x >= left && x < left + width && y >= top && y < top + height)) {
            chip_picker_for_ = -1;
            put_away("chip.picker", composer_editor(std::max(0, composer_of(chip))));
        }
    }
}

void App::pump_keyboard() {
    // The editor keeps Tab from the toolkit (it would indent), so the focus is moved here, the way
    // the toolkit moves it for Tab and Shift+Tab: to the neighbour in the Tab order, ring shown.
    if (const int direction = std::exchange(composer_tab_, 0); direction != 0 && Rwidget_is_focused(composer_tab_editor_)) {
        Rwindow_focus_next(window_, direction);
    }
    // An overlay is not modal for the toolkit: Tab past its last control would reach the screen
    // behind it. The focus wraps inside the overlay instead.
    if (const int direction = std::exchange(overlay_tab_, 0); direction != 0 && !Rwindow_has_popup(window_)) {
        const auto overlay = open_overlay();
        if (!Rwidget_is_valid(overlay)) return;
        auto at = Rwindow_get_focused_widget(window_);
        while (Rwidget_is_valid(at) && at != overlay) at = Rwidget_get_parent(at);
        if (at == overlay) return;
        const char* first = overlay == id("captain.panel") ? "captain.ask" : "palette.search";
        const char* last = first;
        if (overlay == id("recall.palette")) {
            first = "recall.search";
            last = Rwidget_is_enabled(id("recall.erase")) ? "recall.erase" : "recall.search";
        } else if (overlay == id("run.setup")) {
            first = "harness";
            last = "run.mode";
        } else if (overlay == id("agent.picker") && !agent_picker_rows_.empty()) {
            Rwidget_focus(direction > 0 ? agent_picker_rows_.front() : agent_picker_rows_.back());
            return;
        } else if (overlay == id("theme.gallery")) {
            first = "theme.gallery.close";
            last = "theme.gallery.next";
        }
        Rwidget_focus(id(direction > 0 ? first : last));
    }
}

void App::live_graph_selected(Rid graph, int node, void* user) {
    auto& app = *static_cast<App*>(user);
    if (node == 0) {
        Rlabel_set_text(app.id("graph.selection"), "Select an agent to see its role and status");
        return;
    }
    const auto content = Rnode_graph_get_node_content(graph, node);
    const std::string title = Rnode_graph_get_node_title(graph, node);
    const std::string status = Rwidget_is_valid(content) ? Rlabel_get_text(Rwidget_get_child(content, 0)) : "Mission";
    Rlabel_set_text(app.id("graph.selection"), (title + "\n" + status).c_str());
}

namespace {
const char* const editor_release_hint = "Tab now leaves the editor · type or click to keep editing";
}

void App::setup_keyboard() {
    // Tab indents in these four; Escape, then Tab or Shift+Tab, leaves them.
    static const char* leave = "Tab indents. Press Escape, then Tab or Shift+Tab, to leave the editor.";
    for (const auto& [name, label] : {std::pair{"code.editor", "File editor"}, std::pair{"agent.editor", "Agent definition editor"},
                                      std::pair{"endurance.yaml", "Mission YAML editor"}, std::pair{"note.editor", "Note editor"}}) {
        Rwidget_set_event_callback(id(name), editor_tab_key, this);
        Rwidget_set_accessible_name(id(name), label);
        Rwidget_set_accessible_description(id(name), leave);
    }
    // Short prompts: Tab always moves on, as it does in the chat composer.
    for (const char* name : {"compare.prompt", "endurance.step.prompt"}) Rwidget_set_event_callback(id(name), editor_tab_key, this);
    // The toolkit makes a tab strip one Tab stop, changes the tab with the arrows, Home and End,
    // and draws the ring on the active tab; a screen reader still needs to be told which strip.
    for (const auto& [name, label] : {std::pair{"endurance.views", "Mission views"}, std::pair{"agents.views", "Agent views"},
                                      std::pair{"knowledge.tabs", "Knowledge views"}, std::pair{"wiki.tabs", "Note views"},
                                      std::pair{"proposal.views", "Proposal views"}, std::pair{"compare.a.tabs", "Side A views"},
                                      std::pair{"compare.b.tabs", "Side B views"}}) {
        Rwidget_set_accessible_name(id(name), label);
        Rwidget_set_accessible_description(id(name), "Left and right arrows change the tab.");
    }
    // The themes clear the file tree's Focus colour; list_focus_key gives it back while focused.
    // file_tree_key also answers F2, Delete and the clipboard keys (app_files.cpp).
    Rwidget_set_event_callback(id("workspace.files"), file_tree_key, this);
    for (const char* name : {"endurance.graph", "graph"}) Rwidget_set_event_callback(id(name), step_graph_key, this);
    Rwidget_set_accessible_description(id("endurance.graph"), "Agent and approval steps. Page Down and Page Up select the next and previous step and open it in the inspector; arrows move the selected step; Delete removes it; Home frames the mission. With the mouse, drag an output to an input to add a dependency.");
    Rwidget_set_accessible_description(id("graph"), "The lead and the agents it handed work to. Page Down and Page Up select the next and previous agent; Home frames the complete lineage.");
    // Fields named only by a placeholder, which a screen reader does not read once there is text.
    for (const auto& [name, label] : {std::pair{"agent.search", "Search agents"}, std::pair{"catalog.agents.search", "Search agent templates"},
                                      std::pair{"catalog.skills.search", "Search skills"}, std::pair{"notes.search", "Search notes"},
                                      std::pair{"mission.title", "Task for a new worktree"}, std::pair{"agents", "Agent definitions"},
                                      std::pair{"mission.diff", "Worktree diff"}, 
                                      std::pair{"verification.detail", "Check output"}, std::pair{"proposal.diff", "Proposed knowledge, as text"}}) {
        Rwidget_set_accessible_name(id(name), label);
    }
}

// Tab in a code, agent, YAML or note editor indents, so Escape releases the editor first: the next
// Tab or Shift+Tab moves on, and typing or clicking takes the editor back. The toolkit moves the
// focus itself (and draws the ring) when an editor does not want the Tab, which a read-only editor
// does not: the editor is read-only for that one key.
int App::editor_tab_key(Rid editor, const REvent* event, void* user) {
    // (the one callback of Compare's and a step's editor: the outline of their composer follows it too)
    if (event->type == R_EVENT_FOCUS_GAINED || event->type == R_EVENT_FOCUS_LOST) static_cast<App*>(user)->update_composer_focus();
    auto& app = *static_cast<App*>(user);
    if (editor == app.id("code.editor") && app.code_right_click(event)) return R_TRUE;
    const auto keep = [&] {
        if (app.editor_released_ != editor) return;
        app.editor_released_ = R_INVALID_ID;
        if (std::string(Rlabel_get_text(app.id("status"))) == editor_release_hint) app.set_status("");
    };
    const auto writable = [&] {
        if (app.editor_tab_restore_ != editor) return;
        app.editor_tab_restore_ = R_INVALID_ID;
        Rtext_editor_set_read_only(editor, R_FALSE);
    };
    if (event->type == R_EVENT_FOCUS_LOST) writable();
    if (event->type == R_EVENT_KEY_UP && event->key == R_KEY_TAB) writable();
    if (event->type == R_EVENT_FOCUS_LOST || event->type == R_EVENT_MOUSE_DOWN || event->type == R_EVENT_TEXT) keep();
    if (event->type != R_EVENT_KEY_DOWN || Rwindow_has_popup(app.window_)) return R_FALSE;
    const bool plain = !(event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER));
    const bool prompt = editor == app.id("compare.prompt") || editor == app.id("endurance.step.prompt");
    if (event->key == R_KEY_TAB && plain) {
        if (!prompt && app.editor_released_ != editor) return R_FALSE;
        Rtext_editor_set_read_only(editor, R_TRUE);
        app.editor_tab_restore_ = editor;
        return R_FALSE;
    }
    if (event->key == R_KEY_ESCAPE && plain && !(event->modifiers & R_MOD_SHIFT) && !prompt) {
        // A second Escape drops the focus, as Escape does everywhere else.
        if (app.editor_released_ == editor) return R_FALSE;
        app.editor_released_ = editor;
        app.set_status(editor_release_hint);
        return R_TRUE;
    }
    switch (event->key) {
        case R_KEY_LEFT_SHIFT: case R_KEY_RIGHT_SHIFT: case R_KEY_LEFT_CTRL: case R_KEY_RIGHT_CTRL:
        case R_KEY_LEFT_ALT: case R_KEY_RIGHT_ALT: case R_KEY_LEFT_SUPER: case R_KEY_RIGHT_SUPER:
            break;
        default:
            keep();
    }
    return R_FALSE;
}

// A canvas the app paints gets the ring when the toolkit would draw one on its own widgets: the
// keyboard moved the focus, not a click.
void App::paint_canvas_focus(Rid canvas, RPainter* painter, float width, float height) {
    if (!Rwidget_is_focus_visible(canvas)) return;
    float focus[4];
    Rwidget_get_color(canvas, R_COLOR_FOCUS, &focus[0], &focus[1], &focus[2], &focus[3]);
    Rdraw_rect_outline(painter, 0.0f, 0.0f, width, height, 10.0f, 2.0f, focus[0], focus[1], focus[2], focus[3]);
}

// A list shows the focus on its outline, which the toolkit draws when the keyboard moved the focus
// (not after a click or on arrival by one), even on the borderless lists here. The themes clear the
// file tree's Focus colour, so it is given back while focused.
int App::list_focus_key(Rid list, const REvent* event, void*) {
    if (event->type != R_EVENT_FOCUS_GAINED && event->type != R_EVENT_FOCUS_LOST) return R_FALSE;
    const bool focused = event->type == R_EVENT_FOCUS_GAINED;
    if (Rwidget_get_type(list) != R_WIDGET_TREE_VIEW) return R_FALSE;
    if (focused) {
        Rwidget_set_color_role(list, R_COLOR_FOCUS, R_COLOR_FOCUS, 1.0f);
    } else {
        Rwidget_clear_color(list, R_COLOR_FOCUS);
    }
    return R_FALSE;
}

// The toolkit's graph selects a node only with the mouse. Page Down and Page Up select the next and
// previous one, which on the workflow canvas also opens the step in the inspector.
int App::step_graph_key(Rid graph, const REvent* event, void* user) {
    if (event->type != R_EVENT_KEY_DOWN || event->target != graph) return R_FALSE;
    if (event->key != R_KEY_PAGE_DOWN && event->key != R_KEY_PAGE_UP) return R_FALSE;
    if (event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER | R_MOD_SHIFT)) return R_FALSE;
    auto& app = *static_cast<App*>(user);
    const int direction = event->key == R_KEY_PAGE_DOWN ? 1 : -1;
    const bool selected = Rnode_graph_get_selection_count(graph) > 0;
    if (graph == app.id("endurance.graph")) {
        const auto* workflow = app.current_endurance_workflow();
        if (!workflow || workflow->steps.empty()) return R_TRUE;
        const int count = static_cast<int>(workflow->steps.size());
        const int to = !selected ? (direction > 0 ? 0 : count - 1) : std::clamp(app.endurance_step_index_ + direction, 0, count - 1);
        const auto node = app.endurance_nodes_.find(workflow->steps[to].id);
        if (node == app.endurance_nodes_.end()) return R_TRUE;
        Rnode_graph_select_node(graph, node->second, R_FALSE);
        app.select_endurance_step(to);
        app.show_context(4);
        return R_TRUE;
    }
    const int count = Rnode_graph_get_node_count(graph);
    if (count == 0) return R_TRUE;
    int at = -1;
    if (selected) {
        const int current = Rnode_graph_get_selected_node(graph, 0);
        for (int index = 0; index < count; ++index) if (Rnode_graph_get_node(graph, index) == current) at = index;
    }
    const int to = at < 0 ? (direction > 0 ? 0 : count - 1) : std::clamp(at + direction, 0, count - 1);
    const int node = Rnode_graph_get_node(graph, to);
    Rnode_graph_select_node(graph, node, R_FALSE);
    live_graph_selected(graph, node, user);
    return R_TRUE;
}

void App::frame(double delta, void* user) {
    auto& app = *static_cast<App*>(user);
    app.pump();
    app.update_run_timer();
    app.track_navigation();
    app.pump_autosave();
    app.pump_recovery();
    app.pump_palette();
    app.pump_keyboard();
    // A process can still report running when its last event is handled; settle the panel once it has exited.
    app.refresh_activity_panel();
    app.pump_verification();
    if (app.antigravity_listed_->exchange(false)) app.take_antigravity_models();
    if (app.mission_refresh_pending_ && !app.lead_process_->running() && !app.wiki_process_->running()) {
        app.mission_refresh_pending_ = false;
        if (app.active_view(app.id("center.tabs")) == 3) app.refresh_missions();
    }
    if (app.active_view(app.id("center.tabs")) == 5) {
        if (app.tesseract_.reload_if_changed()) {
            Rwidget_invalidate(app.id("tesseract.canvas"));
            if (app.run_tesseract_ && app.lead_process_->running()) app.request_tesseract_shot();
        }
        if (app.tesseract_.consume_ask_request()) {
            Rwidget_set_visibility(app.id("tesseract.composer.shell"), R_VISIBLE);
            Rwidget_focus(app.id("tesseract.composer"));
        }
        if (app.tesseract_.consume_kept_variant()) app.set_status("Kept that take · Ctrl+Z brings the others back");
        app.refresh_tesseract_chrome();
    }
    if (app.composer_completion_pending_) {
        app.composer_completion_pending_ = false;
        Rtext_editor_show_completions(app.id("composer"));
    }
    const bool reduce_motion = Raccessibility_get_reduce_motion();
    const bool memory_active = !reduce_motion && app.active_view(app.id("center.tabs")) == 3 && app.active_view(app.id("more.tabs")) == 2;
    const bool gallery_active = !reduce_motion && Rwidget_get_visibility(app.id("theme.gallery")) == R_VISIBLE;
    bool redraw = false;
    if (app.splash_.active()) {
        const bool splash_redraw = app.splash_.advance(delta, reduce_motion);
        if (app.splash_.landed()) {
            // The interface is arriving: the opening's own controls leave, and the landing note sounds.
            for (const char* name : {"splash.sound.row", "splash.skip"}) Rwidget_set_visibility(app.id(name), R_COLLAPSED);
            if (app.opening_sound_ && app.landing_cue_.load(ui_dir() / "audio" / "landing.wav")) app.landing_cue_.play();
        }
        if (app.splash_.active() && splash_redraw) {
            Rwidget_set_opacity(app.id("splash.container"), app.splash_.opacity());
            Rwidget_invalidate(app.id("splash.screen"));
        } else if (!app.splash_.active()) {
            app.dismiss_splash();
        }
        redraw = splash_redraw || redraw;
    }
    if (memory_active) {
        // The sky rests with the scenes of the empty pages, unless it is on its way somewhere.
        if (app.scene_speed_ > 0.02 || app.memory_.moving() || app.universe_playing_) redraw = app.memory_.advance(app.memory_animation_active_ ? delta : 0.0, false) || redraw;
    }
    if (gallery_active) {
        redraw = app.theme_gallery_.advance(app.gallery_animation_active_ ? delta : 0.0, false) || redraw;
    }
    if (app.active_view(app.id("center.tabs")) == 5) {
        // The empty canvas has its figure; one being made has what lands on it.
        if (app.tesseract_.advance(delta, reduce_motion)) {
            redraw = true;
            if (!app.tesseract_.empty()) Rwidget_invalidate(app.id("tesseract.canvas"));
        }
    }
    app.memory_animation_active_ = memory_active;
    app.gallery_animation_active_ = gallery_active;
    if (redraw) Rwindow_request_redraw(app.window_);
}

} // namespace stellar

namespace stellar {

// Settings is one long page: the search keeps the rows whose words (label, line, control) hold every word
// typed, case aside, and the cards that keep a row or whose title matches; the rest step aside.
void App::filter_settings() {
    const char* typed = Rtext_input_get_text(id("settings.search"));
    std::vector<std::string> words;
    {
        std::string word;
        for (const char* c = typed ? typed : ""; ; ++c) {
            if (*c == 0 || *c == ' ') {
                if (!word.empty()) words.push_back(word);
                word.clear();
                if (*c == 0) break;
            } else word += static_cast<char>(std::tolower(static_cast<unsigned char>(*c)));
        }
    }
    const auto words_of = [](Rid root) {
        std::string text;
        std::vector<Rid> stack{root};
        while (!stack.empty()) {
            const auto widget = stack.back();
            stack.pop_back();
            if (Rwidget_get_type(widget) == R_WIDGET_LABEL)
                if (const char* label = Rlabel_get_text(widget)) text += std::string(label) + " ";
            if (const char* name = Rwidget_get_accessible_name(widget)) text += std::string(name) + " ";
            for (int i = 0; i < Rwidget_get_child_count(widget); ++i) stack.push_back(Rwidget_get_child(widget, i));
        }
        for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    };
    const auto holds = [&](const std::string& text) {
        for (const auto& word : words) if (text.find(word) == std::string::npos) return false;
        return true;
    };
    const auto body = id("settings.body");
    bool any = false;
    for (int i = 0; i < Rwidget_get_child_count(body); ++i) {
        const auto card = Rwidget_get_child(body, i);
        if (i == 0) continue;   // the page's header (a Border too) stays
        if (Rwidget_get_type(card) == R_WIDGET_EXPANDER) {   // Keyboard & shortcuts: its title and every key it lists
            const bool shown = words.empty() || holds(words_of(card));
            Rwidget_set_visibility(card, shown ? R_VISIBLE : R_COLLAPSED);
            any = any || shown;
            continue;
        }
        if (Rwidget_get_type(card) != R_WIDGET_BORDER || Rwidget_get_child_count(card) == 0) continue;   // the header, the search
        const auto column = Rwidget_get_child(card, 0);
        const int rows = Rwidget_get_child_count(column);
        if (rows == 0) continue;
        const bool titled = holds(words_of(Rwidget_get_child(column, 0)));
        bool kept = false;
        for (int r = 1; r < rows; ++r) {
            const auto row = Rwidget_get_child(column, r);
            const bool keep = words.empty() || titled || holds(words_of(row));
            // (a row the page itself hides, such as a panel that waits for a choice, stays as the page left it)
            if (!keep) settings_hidden_rows_.insert(row), Rwidget_set_visibility(row, R_COLLAPSED);
            else if (settings_hidden_rows_.erase(row)) Rwidget_set_visibility(row, R_VISIBLE);
            kept = kept || (keep && Rwidget_get_visibility(row) == R_VISIBLE);
        }
        const bool shown = words.empty() || titled || kept;
        Rwidget_set_visibility(card, shown ? R_VISIBLE : R_COLLAPSED);
        any = any || shown;
    }
    Rwidget_set_visibility(id("settings.search.none"), any ? R_COLLAPSED : R_VISIBLE);
    // What is left starts at the top, under the header and the field.
    Rscroll_box_set_offset(Rwidget_get_parent(body), 0.0f, 0.0f);
}

}  // namespace stellar
