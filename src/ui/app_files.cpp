// The Files explorer's actions, as a code editor has them: a right click on a file, a folder or the
// empty space below the tree opens a menu (open, mention in chat, reveal, find in folder, new file
// and folder, cut / copy / paste / duplicate, copy path, rename, delete), and the same actions
// answer their keys while the tree has the focus. Deleting moves to the desktop's Trash.
#include "app.hpp"
#include "markdown_lines.hpp"

#include <raven_web.h>
#include "file_tree.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace stellar {
namespace {

enum FileAction {
    kOpen, kMention, kReveal, kFindIn, kNewFile, kNewFolder, kCut, kCopy, kPaste, kDuplicate,
    kCopyPath, kCopyRelative, kRename, kDelete, kRefresh, kCollapse,
    kMentionAll, kCopyPaths, kCopyRelativePaths, kDeleteAll   // on several entries chosen together (App::marked_files)
};

bool inside(const std::filesystem::path& path, const std::filesystem::path& folder) {
    const auto p = path.lexically_normal(), f = folder.lexically_normal();
    return std::mismatch(f.begin(), f.end(), p.begin(), p.end()).first == f.end();
}

// "name", then "name copy", "name copy 2"…, keeping the extension: a name the folder has free.
std::filesystem::path free_name(const std::filesystem::path& folder, const std::filesystem::path& wanted, bool copy) {
    std::error_code error;
    auto candidate = folder / wanted.filename();
    if (!copy && !std::filesystem::exists(candidate, error)) return candidate;
    const bool directory = std::filesystem::is_directory(wanted, error);
    const auto stem = directory ? wanted.filename().string() : wanted.stem().string();
    const auto extension = directory ? std::string() : wanted.extension().string();
    for (int n = 1;; ++n) {
        candidate = folder / (stem + (n == 1 ? " copy" : " copy " + std::to_string(n)) + extension);
        if (!std::filesystem::exists(candidate, error)) return candidate;
    }
}

std::string url_path(const std::string& path) {
    std::ostringstream out;
    for (const unsigned char c : path) {
        if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~') out << c;
        else out << '%' << std::uppercase << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(c);
    }
    return out.str();
}

// The freedesktop.org Trash: the entry moves to Trash/files and its origin is written in
// Trash/info, so the file manager can put it back. Throws when the Trash is on another disk.
void move_to_trash(const std::filesystem::path& path) {
    const char* data = std::getenv("XDG_DATA_HOME");
    const char* home = std::getenv("HOME");
    if ((!data || !*data) && (!home || !*home)) throw std::runtime_error("No Trash folder");
    const auto trash = (data && *data) ? std::filesystem::path(data) / "Trash" : std::filesystem::path(home) / ".local/share/Trash";
    std::filesystem::create_directories(trash / "files");
    std::filesystem::create_directories(trash / "info");
    auto name = path.filename().string();
    std::error_code error;
    for (int n = 2; std::filesystem::exists(trash / "files" / name, error) || std::filesystem::exists(trash / "info" / (name + ".trashinfo"), error); ++n) {
        name = path.stem().string() + "." + std::to_string(n) + path.extension().string();
    }
    const auto now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    std::ostringstream info;
    info << "[Trash Info]\nPath=" << url_path(std::filesystem::absolute(path).string())
         << "\nDeletionDate=" << std::put_time(&local, "%Y-%m-%dT%H:%M:%S") << "\n";
    write_file(trash / "info" / (name + ".trashinfo"), info.str());
    std::filesystem::rename(path, trash / "files" / name, error);
    if (error) {
        std::filesystem::remove(trash / "info" / (name + ".trashinfo"));
        throw std::runtime_error(error.message());
    }
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// The icon a file's name or extension asks for (ui/icons/ft-*.svg), or "" for the plain sheet.
std::string file_type(const std::string& file) {
    const auto name = lower(file);
    if (name == "cmakelists.txt") return "cmake";
    if (name == "makefile" || name == "gnumakefile") return "make";
    if (name == "dockerfile" || name.rfind("dockerfile.", 0) == 0 || name == "compose.yaml" || name == "docker-compose.yml") return "docker";
    if (name == ".gitignore" || name == ".gitattributes" || name == ".gitmodules" || name == ".gitkeep") return "git";
    if (name == "license" || name == "license.md" || name == "license.txt" || name == "copying") return "license";
    if (name == ".env" || name.rfind(".env.", 0) == 0) return "env";
    const auto dot = name.rfind('.');
    if (dot == std::string::npos || dot == 0) return {};
    static const std::pair<const char*, const char*> types[] = {
        {"c", "c"}, {"cpp", "cpp"}, {"cc", "cpp"}, {"cxx", "cpp"}, {"c++", "cpp"}, {"ino", "cpp"},
        {"h", "h"}, {"hpp", "h"}, {"hh", "h"}, {"hxx", "h"}, {"inl", "h"},
        {"js", "js"}, {"mjs", "js"}, {"cjs", "js"}, {"jsx", "js"}, {"ts", "ts"}, {"tsx", "ts"}, {"mts", "ts"}, {"cts", "ts"},
        {"py", "py"}, {"pyi", "py"}, {"rs", "rs"}, {"go", "go"}, {"java", "java"}, {"kt", "kt"}, {"kts", "kt"},
        {"swift", "swift"}, {"rb", "rb"}, {"php", "php"}, {"lua", "lua"}, {"zig", "zig"}, {"cs", "cs"}, {"dart", "dart"},
        {"sh", "sh"}, {"bash", "sh"}, {"zsh", "sh"}, {"fish", "sh"}, {"ps1", "sh"},
        {"json", "json"}, {"jsonc", "json"}, {"json5", "json"}, {"yaml", "yaml"}, {"yml", "yaml"}, {"toml", "toml"},
        {"ini", "conf"}, {"cfg", "conf"}, {"conf", "conf"}, {"properties", "conf"},
        {"md", "md"}, {"mdx", "md"}, {"markdown", "md"}, {"html", "html"}, {"htm", "html"}, {"xml", "xml"}, {"xaml", "xml"},
        {"css", "css"}, {"scss", "scss"}, {"sass", "scss"}, {"less", "scss"}, {"vue", "vue"}, {"svelte", "svelte"},
        {"png", "image"}, {"jpg", "image"}, {"jpeg", "image"}, {"gif", "image"}, {"webp", "image"}, {"bmp", "image"},
        {"ico", "image"}, {"avif", "image"}, {"tga", "image"}, {"svg", "svg"}, {"pdf", "pdf"},
        {"zip", "zip"}, {"tar", "zip"}, {"gz", "zip"}, {"xz", "zip"}, {"7z", "zip"}, {"bz2", "zip"}, {"zst", "zip"},
        {"lock", "lock"}, {"cmake", "cmake"}, {"mk", "make"}, {"glsl", "shader"}, {"frag", "shader"}, {"vert", "shader"},
        {"wgsl", "shader"}, {"hlsl", "shader"}, {"metal", "shader"}, {"sql", "sql"}, {"csv", "csv"}, {"tsv", "csv"},
        {"wav", "audio"}, {"mp3", "audio"}, {"ogg", "audio"}, {"flac", "audio"}, {"m4a", "audio"},
        {"mp4", "video"}, {"mov", "video"}, {"webm", "video"}, {"mkv", "video"},
    };
    const auto extension = name.substr(dot + 1);
    for (const auto& [key, type] : types) if (extension == key) return type;
    return {};
}

// Folders everyone knows by name take a colour: the source, the tests, the assets, the tools' own.
bool folder_colour(const std::string& folder, float colour[3]) {
    static const std::pair<const char*, unsigned> folders[] = {
        {"src", 0x4F86E0}, {"source", 0x4F86E0}, {"lib", 0x4F86E0}, {"include", 0xA07CD6},
        {"test", 0x6CC06C}, {"tests", 0x6CC06C}, {"spec", 0x6CC06C}, {"__tests__", 0x6CC06C},
        {"assets", 0xE8A23C}, {"images", 0xE8A23C}, {"img", 0xE8A23C}, {"icons", 0xE8A23C}, {"public", 0xE8A23C}, {"static", 0xE8A23C},
        {"docs", 0x4FC1D9}, {"doc", 0x4FC1D9}, {"wiki", 0x4FC1D9}, {".git", 0xE8603C}, {".github", 0xA274E0},
        {".claude", 0xDE7A4C}, {".agents", 0xA274E0}, {".stellar", 0x4FBF9A}, {".vscode", 0x3B8ED8},
        {"scripts", 0x7DC07A}, {"tools", 0x7DC07A}, {"bin", 0x7DC07A}, {"third_party", 0x8C8FD9}, {"vendor", 0x8C8FD9},
        {"node_modules", 0x6CC06C}, {"ui", 0xD96FA6}, {"packaging", 0xB08A5A},
    };
    const auto name = lower(folder);
    for (const auto& [key, rgb] : folders) {
        if (name != key) continue;
        colour[0] = static_cast<float>((rgb >> 16) & 0xFF) / 255.0f;
        colour[1] = static_cast<float>((rgb >> 8) & 0xFF) / 255.0f;
        colour[2] = static_cast<float>(rgb & 0xFF) / 255.0f;
        return true;
    }
    return false;
}

} // namespace

// The Trash, for the rest of the app: what is deleted there can be put back.
void trash_file(const std::filesystem::path& path) { move_to_trash(path); }

// A file's type icon, or a known folder's colour; the theme's plain sheet and folder otherwise.
Rid App::file_type_icon(const std::filesystem::path& path, bool directory) {
    const auto name = path.filename().string();
    if (directory) {
        float colour[3];
        if (!folder_colour(name, colour)) return folder_icon_;
        const auto key = lower(name);
        if (const auto found = folder_icons_.find(key); found != folder_icons_.end()) return found->second;
        constexpr int size = 40;
        const auto pixels = file_tree_icon(FileTreeIcon::Folder, size, colour[0], colour[1], colour[2], 0.9f);
        return folder_icons_[key] = Rtexture_create_from_pixels(pixels.data(), size, size);
    }
    const auto type = file_type(name);
    if (type.empty()) return file_icon_;
    const auto texture = icon_texture("ft-" + type);
    return Rtexture_is_valid(texture) ? texture : file_icon_;
}

// A skill's icon: the brand its name speaks of (aws-cdk, amazon-bedrock, github-pr), else a spark.
// Words are matched whole, after the namespace (anthropic-skills:docx reads docx).
Rid App::skill_icon(const std::string& name) {
    static const std::pair<const char*, const char*> brands[] = {
        {"aws", "aws"}, {"amazon", "aws"}, {"bedrock", "aws"}, {"sagemaker", "aws"}, {"cloudwatch", "aws"},
        {"lambda", "aws"}, {"cloudformation", "aws"}, {"cdk", "aws"}, {"cognito", "aws"}, {"amplify", "aws"},
        {"google", "google"}, {"gcp", "google"}, {"gemini", "google"},
        {"gmail", "gmail"},
        {"azure", "azure"}, {"microsoft", "microsoft"}, {"github", "github"}, {"gh", "github"},
        {"gitlab", "gitlab"}, {"docker", "docker"}, {"kubernetes", "kubernetes"}, {"k8s", "kubernetes"},
        {"helm", "kubernetes"}, {"terraform", "terraform"}, {"figma", "figma"}, {"slack", "slack"},
        {"notion", "notion"}, {"stripe", "stripe"}, {"vercel", "vercel"}, {"supabase", "supabase"},
        {"firebase", "firebase"}, {"cloudflare", "cloudflare"}, {"postgres", "postgres"},
        {"postgresql", "postgres"}, {"mongodb", "mongodb"}, {"mongo", "mongodb"}, {"redis", "redis"},
        {"react", "react"}, {"nextjs", "nextjs"}, {"python", "python"},
        {"node", "node"}, {"nodejs", "node"}, {"claude", "claude"}, {"anthropic", "claude"},
        {"atlassian", "atlassian"}, {"jira", "jira"}, {"confluence", "confluence"}, {"linear", "linear"},
        {"sentry", "sentry"}, {"datadog", "datadog"}, {"shopify", "shopify"}, {"chrome", "chrome"},
        {"android", "android"}, {"ios", "apple"}, {"iphone", "apple"}, {"swift", "apple"},
        {"unity", "unity"}, {"godot", "godot"}, {"blender", "blender"}, {"xlsx", "excel"},
        {"excel", "excel"}, {"docx", "word"}, {"pptx", "powerpoint"},
        {"powerpoint", "powerpoint"}, {"pdf", "pdf"}, {"paseo", "paseo"}, {"playwright", "playwright"},
        {"openapi", "openapi"},
    };
    auto words = lower(name);
    if (const auto colon = words.rfind(':'); colon != std::string::npos) words = words.substr(colon + 1);
    // An insignia wears its patch.
    if (const auto worn = insignia_by_skill_.find(words); worn != insignia_by_skill_.end()) return insignia_patch(worn->second);
    std::vector<std::string> parts;
    std::string word;
    for (const char c : words + "-") {
        if (std::isalnum(static_cast<unsigned char>(c))) { word += c; continue; }
        if (!word.empty()) parts.push_back(std::move(word));
        word.clear();
    }
    for (const auto& part : parts) {
        for (const auto& [key, brand] : brands) {
            if (part != key) continue;
            const auto texture = icon_texture(std::string("br-") + brand);
            if (Rtexture_is_valid(texture)) return texture;
        }
    }
    return icon_texture("skill");
}

// A fenced code block's language, as its file-type tile: the fence's word read as an extension
// (cpp, ts, py…) or a language's own name (python, typescript, bash…). Nothing for plain text.
Rid App::code_language_icon(const std::string& language) {
    static const std::pair<const char*, const char*> names[] = {
        {"python", "x.py"}, {"javascript", "x.js"}, {"typescript", "x.ts"}, {"shell", "x.sh"}, {"console", "x.sh"},
        {"rust", "x.rs"}, {"golang", "x.go"}, {"kotlin", "x.kt"}, {"ruby", "x.rb"}, {"csharp", "x.cs"},
        {"c#", "x.cs"}, {"dockerfile", "Dockerfile"}, {"docker", "Dockerfile"}, {"makefile", "Makefile"},
        {"make", "Makefile"}, {"diff", ""}, {"text", ""}, {"plaintext", ""}, {"glsl", "x.glsl"}, {"objective-c", "x.h"},
    };
    const auto name = lower(language);
    std::string file = "x." + name;
    for (const auto& [key, as] : names) if (name == key) file = as;
    if (file.empty()) return R_INVALID_ID;
    const auto type = file_type(file);
    if (type.empty()) return R_INVALID_ID;
    const auto texture = icon_texture("ft-" + type);
    return Rtexture_is_valid(texture) ? texture : R_INVALID_ID;
}

// Answers' code blocks open with their header band: the language's tile and name, the file, Copy.
void App::give_code_header(Rid label) {
    Rlabel_set_code_header(label, R_TRUE, [](Rid, const char* language, void* user) -> Rid {
        return static_cast<App*>(user)->code_language_icon(language ? language : "");
    }, this);
}

void App::file_tree_context(Rid tree, Rid item, float x, float y, void* user) {
    auto& app = *static_cast<App*>(user);
    // Raven selects the entry on the right button's release, just before this: that selection
    // did not open it (file_tree_selected), and the next one may.
    app.file_tree_right_press_ = false;
    std::filesystem::path target = app.workspace_.root();
    bool directory = true, root = true;
    if (Rtree_item_is_valid(item)) {
        const auto index = static_cast<size_t>(reinterpret_cast<intptr_t>(Rtree_item_get_user_handle(item)));
        if (index > 0 && index <= app.file_tree_nodes_.size()) {
            target = app.file_tree_nodes_[index - 1].path;
            directory = app.file_tree_nodes_[index - 1].directory;
            root = false;
        }
    }
    // Several chosen, and the menu asked on one of them: it is about them all, and they stay chosen.
    app.file_marked_.clear();
    if (auto marked = app.marked_files(); marked.size() > 1 && !root && Rtree_item_is_selected(item)) app.file_marked_ = std::move(marked);
    // The selection goes back to the open file, so a click on the entry later opens it (Raven only
    // reports a selection that changes).
    if (app.file_marked_.empty()) app.select_open_file();
    app.open_file_menu(target, directory, root, x, y);
}

std::vector<App::MarkedFile> App::marked_files() {
    const auto tree = id("workspace.files");
    std::vector<MarkedFile> all;
    const int count = Rtree_view_get_selection_count(tree);
    for (int i = 0; i < count; ++i) {
        const auto item = Rtree_view_get_selection(tree, i);
        if (!Rtree_item_is_valid(item)) continue;
        const auto index = static_cast<size_t>(reinterpret_cast<intptr_t>(Rtree_item_get_user_handle(item)));
        if (index > 0 && index <= file_tree_nodes_.size()) all.push_back({file_tree_nodes_[index - 1].path, file_tree_nodes_[index - 1].directory});
    }
    // What stands inside a chosen folder goes with the folder.
    std::vector<MarkedFile> kept;
    for (const auto& one : all) {
        const bool within = std::any_of(all.begin(), all.end(), [&](const MarkedFile& other) { return other.directory && other.path != one.path && inside(one.path, other.path); });
        if (!within) kept.push_back(one);
    }
    return kept;
}

void App::select_open_file() {
    const auto tree = id("workspace.files");
    file_tree_building_ = true;
    Rtree_view_clear_selection(tree);
    for (const auto& node : file_tree_nodes_) {
        if (!node.directory && !current_code_path_.empty() && node.path == current_code_path_) {
            Rtree_view_set_selected_item(tree, node.item);
            break;
        }
    }
    file_tree_building_ = false;
}

// ---- Dragging files onto a folder ----------------------------------------------------------------

// Over a folder it goes there, over a file beside it, over the empty space to the workspace itself.
int App::file_tree_drop(Rid tree, const RDropEvent* event, void* user) {
    auto& app = *static_cast<App*>(user);
    const bool ours = event->drag_type && std::strcmp(event->drag_type, "stellar/file") == 0;
    if (event->phase == R_DROP_LEAVE) {
        Rtree_view_set_drop_highlight(tree, R_INVALID_ID, R_FALSE);
        app.file_drop_folder_.clear();
        return R_FALSE;
    }
    if (event->drag_type && !ours) return R_FALSE;
    const auto node_of = [&](Rid item) -> const FileTreeNode* {
        if (!Rtree_item_is_valid(item)) return nullptr;
        const auto index = static_cast<size_t>(reinterpret_cast<intptr_t>(Rtree_item_get_user_handle(item)));
        return index > 0 && index <= app.file_tree_nodes_.size() ? &app.file_tree_nodes_[index - 1] : nullptr;
    };
    const auto* over = node_of(Rtree_view_get_item_at(tree, event->local_x, event->local_y));
    const auto root = app.workspace_.root();
    const auto into = !over ? root : over->directory ? over->path : over->path.parent_path();
    std::vector<std::filesystem::path> sources;
    if (ours) {
        // What is dragged is the pressed entry, known in every phase; the drop says it by its handle.
        if (const auto marked = app.marked_files(); marked.size() > 1) for (const auto& one : marked) sources.push_back(one.path);
        else if (const auto* held = node_of(Rtree_view_get_selected_item(tree))) sources.push_back(held->path);
    } else if (event->phase == R_DROP_DROPPED) {
        for (int i = 0; i < event->path_count; ++i) sources.emplace_back(event->paths[i]);
    }
    const bool possible = !ours || std::any_of(sources.begin(), sources.end(), [&](const auto& source) { return source.parent_path() != into && !inside(into, source); });
    Rid shown = R_INVALID_ID;
    if (possible && into != root) for (const auto& node : app.file_tree_nodes_) if (node.directory && node.path == into) shown = node.item;
    const bool dropped = event->phase == R_DROP_DROPPED;
    Rtree_view_set_drop_highlight(tree, dropped ? R_INVALID_ID : shown, !dropped && possible && into == root);
    if (!dropped) Rdrop_set_highlight_rect(0.0f, 0.0f, 0.0f, 0.0f);   // the folder's own row says it, not the whole tree
    const auto resting = !dropped && over && over->directory && !Rtree_item_is_expanded(over->item) ? over->path : std::filesystem::path();
    if (resting != app.file_drop_folder_) {
        app.file_drop_folder_ = resting;
        app.file_drop_since_ = std::chrono::steady_clock::now();
    }
    if (dropped && possible && !sources.empty()) app.file_pending_ = [&app, sources, into, ours] { app.drop_files(sources, into, ours); };
    return possible ? R_TRUE : R_FALSE;
}

void App::drop_files(const std::vector<std::filesystem::path>& sources, const std::filesystem::path& into, bool move) {
    namespace fs = std::filesystem;
    const auto root = workspace_.root();
    std::vector<std::pair<fs::path, fs::path>> done;   // where each was, where it is
    std::string refused;
    for (const auto& source : sources) {
        const auto name = source.filename().string();
        try {
            if (name.empty() || !fs::exists(source)) throw std::runtime_error(name + " is no longer there");
            if (fs::is_directory(source) && inside(into, source)) throw std::runtime_error("A folder cannot go inside itself");
            if (source.parent_path() == into) continue;
            const auto destination = into / source.filename();
            if (fs::exists(destination)) throw std::runtime_error(name + " already exists in " + (into == root ? std::string("the workspace") : fs::relative(into, root).generic_string()));
            if (move) {
                fs::rename(source, destination);
                follow_moved_file(source, destination);
                if (!file_clip_.empty() && inside(file_clip_, source)) file_clip_.clear();
            } else {
                fs::copy(source, destination, fs::copy_options::recursive);
            }
            done.emplace_back(source, destination);
        } catch (const std::exception& error) {
            refused = error.what();
        }
    }
    if (done.empty()) {
        select_open_file();
        if (!refused.empty()) set_status(refused);
        return;
    }
    files_changed(done.back().second);
    select_open_file();
    const auto where = into == root ? std::string("the workspace") : fs::relative(into, root).generic_string() + "/";
    const auto what = done.size() == 1 ? done.front().second.filename().string() : std::to_string(done.size()) + " files";
    set_status((move ? "Moved " : "Copied ") + what + " to " + where + (refused.empty() ? "" : " · " + refused));
    if (move) offer_undo("Undo move", [this, done] {
        for (auto one = done.rbegin(); one != done.rend(); ++one) {
            std::error_code error;
            if (fs::exists(one->first, error) || !fs::exists(one->second, error)) { set_status(one->first.filename().string() + " could not go back: its place is taken"); continue; }
            fs::rename(one->second, one->first, error);
            if (error) { set_status("It could not go back: " + error.message()); continue; }
            follow_moved_file(one->second, one->first);
        }
        files_changed(done.front().first);
        select_open_file();
        set_status("Moved back");
    });
}

void App::open_file_menu(const std::filesystem::path& target, bool directory, bool root, float x, float y) {
    if (Rwidget_is_valid(file_menu_)) Rwidget_destroy(file_menu_);
    file_menu_ = Rwidget_create(R_WIDGET_MENU);
    file_menu_target_ = target;
    file_menu_directory_ = directory;
    file_menu_items_.clear();
    Rwidget_set_metric(file_menu_, R_METRIC_ROW_HEIGHT, 28.0f);
    const auto add = [&](const char* text, const char* icon, int action, const char* keys = nullptr) {
        const auto item = Rmenu_add_item(file_menu_, text);
        if (icon) {
            if (const auto texture = icon_texture(icon); Rtexture_is_valid(texture)) Rmenu_item_set_icon(item, texture, 0, 0, 1, 1, R_TRUE);
        }
        if (keys) Rmenu_item_set_shortcut_text(item, keys);
        file_menu_items_.push_back({item, action});
        Rmenu_item_set_clicked_callback(item, [](Rid item, void* user) {
            auto& app = *static_cast<App*>(user);
            for (const auto& entry : app.file_menu_items_) {
                if (entry.first != item) continue;
                const int action = entry.second;
                const auto target = app.file_menu_target_;
                const bool directory = app.file_menu_directory_;
                app.file_pending_ = [&app, action, target, directory] { app.file_action(action, target, directory); };
                return;
            }
        }, this);
    };
    const auto separator = [&] { Rmenu_add_separator(file_menu_); };
    if (file_marked_.size() > 1) {
        const auto count = std::to_string(file_marked_.size());
        add(("Mention " + count + " in chat").c_str(), "nav-chat", kMentionAll);
        separator();
        add("Copy paths", "copy", kCopyPaths);
        add("Copy relative paths", nullptr, kCopyRelativePaths);
        separator();
        add(("Delete " + count + " items").c_str(), "archive", kDeleteAll, "Delete");
    } else if (root) {
        add("New file…", "note-add", kNewFile);
        add("New folder…", "nav-files", kNewFolder);
        if (!file_clip_.empty()) add("Paste", "copy", kPaste, "Ctrl+V");
        separator();
        add("Find in workspace…", "search", kFindIn);
        add("Reveal in file manager", "nav-files", kReveal);
        separator();
        add("Refresh", "recall", kRefresh);
        add("Collapse folders", "chevron-right", kCollapse);
    } else {
        if (directory) {
            add("New file…", "note-add", kNewFile);
            add("New folder…", "nav-files", kNewFolder);
            add("Find in folder…", "search", kFindIn);
        } else {
            add("Open", "read", kOpen);
        }
        add("Mention in chat", "nav-chat", kMention);
        add("Reveal in file manager", "nav-files", kReveal);
        separator();
        add("Cut", nullptr, kCut, "Ctrl+X");
        add("Copy", "copy", kCopy, "Ctrl+C");
        if (!file_clip_.empty()) add("Paste", nullptr, kPaste, "Ctrl+V");
        add("Duplicate", "fork", kDuplicate);
        separator();
        add("Copy path", nullptr, kCopyPath, "Shift+Alt+C");
        add("Copy relative path", nullptr, kCopyRelative);
        separator();
        add("Rename…", "edit", kRename, "F2");
        add("Delete", "archive", kDelete, "Delete");
    }
    Rmenu_open(file_menu_, window_, x, y);
}

// F2, Delete, Ctrl+X / C / V and Shift+Alt+C on the selected entry while the tree has the focus.
int App::file_tree_key(Rid tree, const REvent* event, void* user) {
    list_focus_key(tree, event, user);
    auto& app = *static_cast<App*>(user);
    if (event->type == R_EVENT_MOUSE_DOWN) {
        app.file_tree_right_press_ = event->button == R_MOUSE_RIGHT;
        app.file_tree_pressed_ = 0;
        app.file_tree_marking_ = event->button == R_MOUSE_LEFT && (event->modifiers & (R_MOD_CTRL | R_MOD_SHIFT)) != 0;
    }
    // Released where it was pressed, with no drag between: the click opens the entry.
    if (event->type == R_EVENT_MOUSE_UP && event->button == R_MOUSE_LEFT && app.file_tree_pressed_) app.file_pending_ = [&app, index = std::exchange(app.file_tree_pressed_, 0)] { app.open_file_tree_node(index); };
    if (event->type != R_EVENT_KEY_DOWN) return R_FALSE;
    const auto mods = event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SHIFT | R_MOD_SUPER);
    int action = -1;
    if (event->key == R_KEY_F2 && mods == 0) action = kRename;
    else if (event->key == R_KEY_DELETE && mods == 0) action = kDelete;
    else if (event->key == R_KEY_X && mods == R_MOD_CTRL) action = kCut;
    else if (event->key == R_KEY_C && mods == R_MOD_CTRL) action = kCopy;
    else if (event->key == R_KEY_V && mods == R_MOD_CTRL) action = kPaste;
    else if (event->key == R_KEY_C && mods == (R_MOD_SHIFT | R_MOD_ALT)) action = kCopyPath;
    if (action < 0) return R_FALSE;
    std::filesystem::path target = app.workspace_.root();
    bool directory = true;
    // With several chosen, Delete is about them all; the other keys are about one entry and wait for one.
    if (auto marked = app.marked_files(); marked.size() > 1) {
        if (action != kDelete) return R_FALSE;
        app.file_marked_ = std::move(marked);
        app.file_pending_ = [&app, target] { app.file_action(kDeleteAll, target, true); };
        return R_TRUE;
    }
    const auto item = Rtree_view_get_selected_item(tree);
    if (Rtree_item_is_valid(item)) {
        const auto index = static_cast<size_t>(reinterpret_cast<intptr_t>(Rtree_item_get_user_handle(item)));
        if (index > 0 && index <= app.file_tree_nodes_.size()) {
            target = app.file_tree_nodes_[index - 1].path;
            directory = app.file_tree_nodes_[index - 1].directory;
        }
    }
    if (target == app.workspace_.root() && action != kPaste) return R_FALSE;
    app.file_pending_ = [&app, action, target, directory] { app.file_action(action, target, directory); };
    return R_TRUE;
}

// Runs outside the menu's and the tree's callbacks: the tree is rebuilt and dialogs wait here.
void App::pump_file_actions() {
    // A drag that rests on a closed folder opens it.
    if (!file_drop_folder_.empty() && std::chrono::steady_clock::now() - file_drop_since_ > std::chrono::milliseconds(650)) {
        for (size_t i = 0; i < file_tree_nodes_.size(); ++i) {
            if (file_tree_nodes_[i].path != file_drop_folder_ || !Rtree_item_is_valid(file_tree_nodes_[i].item)) continue;
            const auto item = file_tree_nodes_[i].item;
            load_file_tree_folder(i);
            Rtree_item_set_expanded(item, R_TRUE);
            break;
        }
        file_drop_folder_.clear();
    }
    // A press that became a drag: once it ends, wherever that is, the open file is the chosen one again.
    if (file_tree_pressed_ && !file_pending_ && !Rwindow_is_mouse_button_down(window_, R_MOUSE_LEFT) && !Rdrag_is_active(window_)) {
        file_tree_pressed_ = 0;
        select_open_file();
    }
    if (!file_pending_) return;
    auto run = std::exchange(file_pending_, {});
    run();
}

void App::fold_files() { file_action(kCollapse, workspace_.root(), true); }

// The button that folds is there to press only while something is open.
void App::refresh_files_tools() {
    if (active_view(id("center.tabs")) != 1) return;
    const bool open = std::any_of(file_tree_nodes_.begin(), file_tree_nodes_.end(), [](const auto& node) {
        return node.directory && node.loaded && Rtree_item_is_valid(node.item) && Rtree_item_is_expanded(node.item);
    });
    if ((Rwidget_is_enabled(id("files.fold")) != R_FALSE) == open) return;
    Rwidget_set_enabled(id("files.fold"), open);
    Rwidget_set_opacity(id("files.fold.icon"), open ? 1.0f : 0.35f);
}

void App::file_action(int action, const std::filesystem::path& target, bool directory) {
    const auto root = workspace_.root();
    const auto relative = target == root ? std::string(".") : std::filesystem::relative(target, root).generic_string();
    // New entries and pastes go into a folder, or beside a file.
    const auto folder = directory ? target : target.parent_path();
    try {
        switch (action) {
        case kOpen:
            open_code_file(target);
            return;
        case kMention: {
            mention_path(relative, directory);
            return;
        }
        case kReveal:
            if (!Ropen_url(("file://" + url_path((directory ? target : target.parent_path()).string())).c_str())) {
                set_status("No file manager answered");
            }
            return;
        case kFindIn:
            open_palette(PaletteMode::Content);
            if (target != root) {
                palette_scope_ = relative;
                const auto placeholder = "Search in " + relative + "/…";
                Rtext_input_set_placeholder(id("palette.search"), placeholder.c_str());
                Rlabel_set_text(id("palette.placeholder"), placeholder.c_str());
            }
            return;
        case kNewFile:
        case kNewFolder: {
            const bool file = action == kNewFile;
            const auto where = folder == root ? std::string("the workspace") : std::filesystem::relative(folder, root).generic_string();
            const auto name = ask_name(file ? "New file" : "New folder", "In " + where + ". A / makes the folders on the way.", "",
                                       file ? "Create file" : "Create folder");
            if (!name) return;
            const auto path = (folder / *name).lexically_normal();
            if (!inside(path, root) || path == root) throw std::runtime_error("That name leaves the workspace");
            if (std::filesystem::exists(path)) throw std::runtime_error(*name + " already exists there");
            if (file) {
                std::filesystem::create_directories(path.parent_path());
                write_file(path, "");
            } else {
                std::filesystem::create_directories(path);
            }
            files_changed(path);
            if (file) open_code_file(path);
            set_status((file ? "Created " : "Created folder ") + std::filesystem::relative(path, root).generic_string());
            return;
        }
        case kCut:
        case kCopy:
            file_clip_ = target;
            file_clip_cut_ = action == kCut;
            set_status((action == kCut ? "Cut " : "Copied ") + relative + " · paste it on a folder with Ctrl+V");
            return;
        case kPaste:
        case kDuplicate: {
            const auto source = action == kPaste ? file_clip_ : target;
            if (source.empty()) return;
            if (!std::filesystem::exists(source)) {
                file_clip_.clear();
                throw std::runtime_error("What was copied is no longer there");
            }
            const bool move = action == kPaste && file_clip_cut_;
            const auto into = action == kDuplicate ? target.parent_path() : folder;
            if (std::filesystem::is_directory(source) && inside(into, source)) throw std::runtime_error("A folder cannot go inside itself");
            if (move && source.parent_path() == into) return;
            const auto destination = free_name(into, source, !move && source.parent_path() == into);
            if (move) {
                std::error_code error;
                std::filesystem::rename(source, destination, error);
                if (error) {
                    std::filesystem::copy(source, destination, std::filesystem::copy_options::recursive);
                    std::filesystem::remove_all(source);
                }
                follow_moved_file(source, destination);
                file_clip_.clear();
            } else {
                std::filesystem::copy(source, destination, std::filesystem::copy_options::recursive);
            }
            files_changed(destination);
            set_status((move ? "Moved to " : "Copied to ") + std::filesystem::relative(destination, root).generic_string());
            return;
        }
        case kMentionAll:
            for (const auto& one : file_marked_) mention_path(std::filesystem::relative(one.path, root).generic_string(), one.directory);
            select_open_file();
            return;
        case kCopyPaths:
        case kCopyRelativePaths: {
            std::string text;
            for (const auto& one : file_marked_) text += (text.empty() ? "" : "\n") + (action == kCopyPaths ? one.path.string() : std::filesystem::relative(one.path, root).generic_string());
            Rclipboard_set_text(text.c_str());
            set_status("Copied " + std::to_string(file_marked_.size()) + " paths");
            return;
        }
        case kDeleteAll: {
            const auto marked = file_marked_;
            if (marked.size() < 2) return;
            // The names are said, so it is clear what goes: the first few, then how many more.
            std::string names;
            for (size_t i = 0; i < marked.size() && i < 6; ++i) names += (i ? ", " : "") + marked[i].path.filename().string() + (marked[i].directory ? "/" : "");
            if (marked.size() > 6) names += " and " + std::to_string(marked.size() - 6) + " more";
            if (!confirm("Delete " + std::to_string(marked.size()) + " items?", names + ". They go to the Trash, where your file manager can restore them; a folder goes with everything in it.",
                         "Move to Trash", true)) return;
            size_t gone = 0;
            std::string refused;
            for (const auto& one : marked) {
                try {
                    move_to_trash(one.path);
                } catch (const std::exception& error) {
                    refused = one.path.filename().string() + " stayed: " + error.what();
                    continue;
                }
                ++gone;
                if (!current_code_path_.empty() && inside(std::filesystem::weakly_canonical(current_code_path_), std::filesystem::weakly_canonical(one.path))) {
                    current_code_path_.clear();
                    current_code_modified_ = false;
                    code_autosave_pending_ = false;
                    show_code_editor(false);
                }
                if (!file_clip_.empty() && inside(file_clip_, one.path)) file_clip_.clear();
            }
            file_marked_.clear();
            files_changed({});
            select_open_file();
            set_status("Moved " + std::to_string(gone) + (gone == 1 ? " item" : " items") + " to the Trash" + (refused.empty() ? "" : " · " + refused));
            return;
        }
        case kCopyPath:
        case kCopyRelative: {
            const auto text = action == kCopyPath ? target.string() : relative;
            Rclipboard_set_text(text.c_str());
            set_status("Copied " + text);
            return;
        }
        case kRename: {
            const auto name = ask_name("Rename", relative, target.filename().string(), "Rename");
            if (!name || *name == target.filename().string()) return;
            if (name->find('/') != std::string::npos || *name == "." || *name == "..") throw std::runtime_error("A name cannot hold a /");
            const auto destination = target.parent_path() / *name;
            // A change of case only is a rename too, on disks that ignore case.
            std::error_code error;
            if (std::filesystem::exists(destination, error) && !std::filesystem::equivalent(destination, target, error)) {
                throw std::runtime_error(*name + " already exists there");
            }
            std::filesystem::rename(target, destination);
            follow_moved_file(target, destination);
            files_changed(destination);
            set_status("Renamed to " + *name);
            return;
        }
        case kDelete: {
            const auto name = target.filename().string();
            if (!confirm("Delete " + name + "?", (directory ? "The folder and everything in it go" : "It goes") +
                         std::string(" to the Trash, where your file manager can restore it."), "Move to Trash", true)) return;
            try {
                move_to_trash(target);
            } catch (const std::exception& error) {
                if (!confirm("Delete " + name + " for good?", std::string("It cannot go to the Trash (") + error.what() +
                             "). Deleting it cannot be undone.", "Delete for good", true)) return;
                std::filesystem::remove_all(target);
            }
            if (!current_code_path_.empty() && inside(std::filesystem::weakly_canonical(current_code_path_), std::filesystem::weakly_canonical(target))) {
                current_code_path_.clear();
                current_code_modified_ = false;
                code_autosave_pending_ = false;
                show_code_editor(false);
            }
            if (!file_clip_.empty() && inside(file_clip_, target)) file_clip_.clear();
            files_changed({});
            set_status("Moved " + relative + " to the Trash");
            return;
        }
        case kRefresh:
            files_changed({});
            return;
        case kCollapse:
            file_tree_expanded_.clear();
            for (const auto& node : file_tree_nodes_) {
                if (node.directory && Rtree_item_is_valid(node.item)) Rtree_item_set_expanded(node.item, R_FALSE);
            }
            return;
        default:
            return;
        }
    } catch (const std::exception& error) {
        set_status(error.what());
    }
}

// The open file follows a rename or a move, its own or its folder's.
void App::follow_moved_file(const std::filesystem::path& from, const std::filesystem::path& to) {
    if (current_code_path_.empty()) return;
    const auto open = std::filesystem::weakly_canonical(current_code_path_);
    const auto old = std::filesystem::weakly_canonical(from);
    if (!inside(open, old)) return;
    current_code_path_ = std::filesystem::weakly_canonical(to / std::filesystem::relative(open, old));
    if (std::filesystem::relative(open, old) == ".") current_code_path_ = std::filesystem::weakly_canonical(to);
    Rlabel_set_text(id("code.title"), current_code_path_.filename().c_str());
    Rlabel_set_text(id("code.path"), std::filesystem::relative(current_code_path_, workspace_.root()).c_str());
}

// The tree is read again with the folders on the way to `show` open, and it is selected.
void App::files_changed(const std::filesystem::path& show) {
    composer_index_.refresh();
    const auto root = workspace_.root();
    // rebuild_file_tree keeps each folder as its row is now, so the rows on the way are opened first.
    for (auto folder = show.parent_path(); !folder.empty() && folder != root && inside(folder, root); folder = folder.parent_path()) {
        file_tree_expanded_.insert(folder);
        for (const auto& node : file_tree_nodes_) {
            if (node.directory && node.path == folder && Rtree_item_is_valid(node.item)) Rtree_item_set_expanded(node.item, R_TRUE);
        }
    }
    rebuild_file_tree();
    if (show.empty()) return;
    const auto tree = id("workspace.files");
    for (const auto& node : file_tree_nodes_) {
        if (node.path != show) continue;
        file_tree_building_ = true;
        Rtree_view_set_selected_item(tree, node.item);
        Rtree_view_scroll_to_item(tree, node.item);
        file_tree_building_ = false;
        break;
    }
}

// A name asked in a dialog: Enter or the action button gives it, Escape or Cancel gives nothing.
std::optional<std::string> App::ask_name(const std::string& title, const std::string& text, const std::string& initial,
                                         const std::string& action) {
    std::string value = initial;
    const auto box = Rwidget_create(R_WIDGET_VBOX);
    Rpanel_set_spacing(box, 12);
    Rwidget_set_size(box, 420.0f, -1.0f);
    const auto heading = Rwidget_add_child(box, Rlabel_create(title.c_str()));
    Rlabel_set_text_size(heading, 18);
    const auto body = Rwidget_add_child(box, Rlabel_create(text.c_str()));
    Rlabel_set_wrap(body, R_TRUE);
    Rwidget_set_opacity(body, 0.82f);
    const auto input = Rwidget_add_child(box, Rwidget_create(R_WIDGET_TEXT_INPUT));
    Rslot_set_halign(input, R_HALIGN_FILL);
    Rtext_input_set_text(input, initial.c_str());
    Rwidget_set_accessible_name(input, "Name");
    Rtext_input_set_changed_callback(input, [](Rid, const char* text, void* user) {
        *static_cast<std::string*>(user) = text ? text : "";
    }, &value);
    Rwidget_set_event_callback(input, [](Rid widget, const REvent* event, void*) -> int {
        if (event->type != R_EVENT_KEY_DOWN || (event->key != R_KEY_ENTER && event->key != R_KEY_KP_ENTER)) return R_FALSE;
        Rdialog_close(widget, 1);
        return R_TRUE;
    }, nullptr);
    const auto row = Rwidget_add_child(box, Rwidget_create(R_WIDGET_HBOX));
    Rpanel_set_spacing(row, 8);
    Rslot_set_halign(row, R_HALIGN_RIGHT);
    Rslot_set_padding(row, 0, 4, 0, 0);
    const auto cancel = Rwidget_add_child(row, controls::button("Cancel", controls::Button::Flat));
    const auto proceed = Rwidget_add_child(row, controls::button(action.c_str(), controls::Button::Primary));
    Rwidget_set_min_size(cancel, 84.0f, -1.0f);
    Rwidget_set_min_size(proceed, 84.0f, -1.0f);
    Rbutton_set_clicked_callback(cancel, [](Rid button, void*) { Rdialog_close(button, 0); }, nullptr);
    Rbutton_set_clicked_callback(proceed, [](Rid button, void*) { Rdialog_close(button, 1); }, nullptr);
    // The dialog takes the focus as it opens; the name field gets it right after, its text selected.
    static Rid field = R_INVALID_ID;
    field = input;
    const auto focus = Rtimer_create(0.05, R_FALSE, [](Rid, void*) {
        if (Rwidget_is_valid(field)) {
            Rwidget_focus(field);
            Rtext_input_select_all(field);
        }
    }, nullptr);
    const int result = Rdialog_run(window_, box);
    field = R_INVALID_ID;
    if (Rtimer_is_valid(focus)) Rtimer_destroy(focus);
    if (result != 1) return std::nullopt;
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::nullopt;
    auto name = value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
    if (name.empty()) return std::nullopt;
    return name;
}

} // namespace stellar

namespace stellar {
namespace {

bool image_extension(const std::string& extension) {
    static const char* pictures[] = {".png", ".jpg", ".jpeg", ".gif", ".bmp", ".tga", ".apng"};
    for (const char* picture : pictures) if (extension == picture) return true;
    return false;
}

std::string percent_decoded(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size() && std::isxdigit(static_cast<unsigned char>(text[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(text[i + 2]))) {
            out += static_cast<char>(std::stoi(text.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

std::string byte_size(std::uintmax_t bytes) {
    std::ostringstream out;
    if (bytes < 1024) out << bytes << " B";
    else if (bytes < 1024 * 1024) out << std::fixed << std::setprecision(bytes < 10 * 1024 ? 1 : 0) << static_cast<double>(bytes) / 1024.0 << " KB";
    else out << std::fixed << std::setprecision(1) << static_cast<double>(bytes) / (1024.0 * 1024.0) << " MB";
    return out.str();
}

} // namespace

App::CodeKind App::code_kind_of(const std::filesystem::path& path) {
    const auto extension = lower(path.extension().string());
    if (extension == ".md" || extension == ".markdown" || extension == ".mdx") return CodeKind::Markdown;
    if (extension == ".svg") return CodeKind::Svg;
    if (extension == ".html" || extension == ".htm" || extension == ".xhtml") return CodeKind::Html;
    if (image_extension(extension)) return CodeKind::Image;
    for (const char* film : {".mp4", ".m4v", ".mov", ".webm", ".mkv", ".avi", ".mp3", ".wav", ".ogg", ".m4a", ".flac"}) if (extension == film) return CodeKind::Video;
    return CodeKind::Text;
}

// A picture opens in the image view: its size and weight under its name, nothing to edit or save.
bool App::open_code_image(const std::filesystem::path& path) {
    if (code_kind_of(path) != CodeKind::Image) return false;
    const auto texture = Rtexture_create_from_file(path.string().c_str());
    if (!Rtexture_is_valid(texture)) throw std::runtime_error("This picture could not be read");
    if (Rtexture_is_valid(code_image_texture_)) Rtexture_destroy(code_image_texture_);
    code_image_texture_ = texture;
    code_image_stretch_ = -1;
    int width = 0, height = 0;
    Rtexture_get_size(texture, &width, &height);
    current_code_path_ = path;
    loading_code_ = true;
    Rtext_editor_set_text(id("code.editor"), "");
    loading_code_ = false;
    current_code_modified_ = false;
    code_autosave_pending_ = false;
    code_kind_ = CodeKind::Image;
    code_preview_ = true;
    const auto relative = std::filesystem::relative(path, workspace_.root()).generic_string();
    std::error_code error;
    const auto bytes = std::filesystem::file_size(path, error);
    Rlabel_set_text(id("code.title"), path.filename().c_str());
    Rlabel_set_text(id("code.path"), (relative + "  ·  " + std::to_string(width) + " × " + std::to_string(height) +
                                      (error ? std::string() : "  ·  " + byte_size(bytes))).c_str());
    show_code_editor(true);
    set_active_view(id("center.tabs"), 1);
    set_status("Opened " + relative);
    return true;
}

// A film (or a sound) plays in the video view, under its own controls: it is far past what the editor
// reads, and nothing in it is text. It waits for Play; its size and length come once it is read.
bool App::open_code_video(const std::filesystem::path& path) {
    if (code_kind_of(path) != CodeKind::Video) return false;
    if (!Rmedia_is_supported()) throw std::runtime_error("Films need GStreamer, which is not on this computer");
    const auto view = id("code.video");
    if (!Rvideo_view_load_file(view, path.string().c_str())) {
        const char* why = Rmedia_player_get_error(Rvideo_view_get_player(view));
        throw std::runtime_error(why && *why ? std::string("This film could not be read: ") + why : std::string("This film could not be read"));
    }
    current_code_path_ = path;
    loading_code_ = true;
    Rtext_editor_set_text(id("code.editor"), "");
    loading_code_ = false;
    current_code_modified_ = false;
    code_autosave_pending_ = false;
    code_kind_ = CodeKind::Video;
    code_preview_ = true;
    const auto relative = std::filesystem::relative(path, workspace_.root()).generic_string();
    std::error_code error;
    const auto bytes = std::filesystem::file_size(path, error);
    Rlabel_set_text(id("code.title"), path.filename().c_str());
    Rlabel_set_text(id("code.path"), (relative + (error ? std::string() : "  ·  " + byte_size(bytes))).c_str());
    // Its picture's size and its length join the line when the film has been read.
    Rmedia_player_set_event_callback(Rvideo_view_get_player(view), [](Rid player, RMediaEvent event, void* user) {
        auto& app = *static_cast<App*>(user);
        if (event == R_MEDIA_EVENT_ERROR) {
            const char* why = Rmedia_player_get_error(player);
            app.set_status(why && *why ? std::string("This film could not be played: ") + why : std::string("This film could not be played"));
            return;
        }
        if (event != R_MEDIA_EVENT_LOADED || app.code_kind_ != CodeKind::Video || app.current_code_path_.empty()) return;
        int width = 0, height = 0;
        std::string line = std::filesystem::relative(app.current_code_path_, app.workspace_.root()).generic_string();
        if (Rmedia_player_get_video_size(player, &width, &height) && width > 0) line += "  ·  " + std::to_string(width) + " × " + std::to_string(height);
        if (const int seconds = static_cast<int>(Rmedia_player_get_duration(player) + 0.5); seconds > 0) {
            char length[16];
            std::snprintf(length, sizeof length, "%d:%02d", seconds / 60, seconds % 60);
            line += std::string("  ·  ") + length;
        }
        std::error_code error;
        if (const auto bytes = std::filesystem::file_size(app.current_code_path_, error); !error) line += "  ·  " + byte_size(bytes);
        Rlabel_set_text(app.id("code.path"), line.c_str());
    }, this);
    show_code_editor(true);
    set_active_view(id("center.tabs"), 1);
    set_status("Opened " + relative);
    return true;
}

// Shows the editor, the Markdown preview or the picture, as the open file and its mode ask.
void App::apply_code_view() {
    const bool open = !current_code_path_.empty() && Rwidget_get_visibility(id("code.empty")) != R_VISIBLE;
    const bool previewable = open && (code_kind_ == CodeKind::Markdown || code_kind_ == CodeKind::Svg || code_kind_ == CodeKind::Html);
    const bool preview = open && (code_is_shown_only() || (previewable && code_preview_));
    const bool film = open && code_kind_ == CodeKind::Video;
    const bool picture = preview && (code_kind_ == CodeKind::Image || code_kind_ == CodeKind::Svg);
    if (preview && code_kind_ == CodeKind::Markdown) {
        Rlabel_set_text(id("code.preview"), Rtext_editor_get_text(id("code.editor")));
    }
    if (preview && code_kind_ == CodeKind::Svg) {
        // Read once at its own size, then drawn again sharp enough for the size it is shown at.
        const std::string svg = Rtext_editor_get_text(id("code.editor"));
        auto texture = Rtexture_create_from_svg(svg.c_str(), svg.size(), 1.0f);
        int width = 0, height = 0;
        if (Rtexture_is_valid(texture)) Rtexture_get_size(texture, &width, &height);
        code_svg_size_[0] = static_cast<float>(width);
        code_svg_size_[1] = static_cast<float>(height);
        const float sharp = std::max(2.0f, 1024.0f / static_cast<float>(std::max(1, std::max(width, height))));
        if (Rtexture_is_valid(texture)) {
            Rtexture_destroy(texture);
            texture = Rtexture_create_from_svg(svg.c_str(), svg.size(), std::min(sharp, 64.0f));
        }
        if (Rtexture_is_valid(code_image_texture_)) Rtexture_destroy(code_image_texture_);
        code_image_texture_ = texture;
        code_image_stretch_ = -1;
    }
    const bool web = preview && code_kind_ == CodeKind::Html;
    Rwidget_set_visibility(id("code.web"), web ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("code.web.stage"), web ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("code.annotate"), web ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("code.full"), web ? R_VISIBLE : R_COLLAPSED);
    if (web) show_web_preview();
    else close_web_preview();
    Rwidget_set_visibility(id("code.browser"), open && code_kind_ == CodeKind::Html ? R_VISIBLE : R_COLLAPSED);
    if (picture) Rimage_set_texture(id("code.image"), code_image_texture_);
    Rwidget_set_visibility(id("code.editor"), open && !preview ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("code.preview.scroll"), preview && !picture && !web && !film ? R_VISIBLE : R_COLLAPSED);
    // A film that is no longer the open file stops, and lets its file go.
    if (!film && Rwidget_get_visibility(id("code.video")) == R_VISIBLE) Rmedia_player_close(Rvideo_view_get_player(id("code.video")));
    Rwidget_set_visibility(id("code.video"), film ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("code.image"), picture ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("code.attach"), open ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("code.save"), open && !code_is_shown_only() && !web ? R_VISIBLE : R_COLLAPSED);
    Rwidget_set_visibility(id("code.mode"), previewable ? R_VISIBLE : R_COLLAPSED);
    const bool page = preview && code_kind_ == CodeKind::Markdown;
    Rwidget_set_visibility(id("code.width"), page ? R_VISIBLE : R_COLLAPSED);
    controls::set_segment(id("code.width.centered"), !preview_wide_);
    controls::set_segment(id("code.width.wide"), preview_wide_);
    // The mode in use is the filled one, as the tabs of a segmented switch.
    controls::set_segment(id("code.mode.edit"), previewable && !code_preview_);
    controls::set_segment(id("code.mode.preview"), previewable && code_preview_);
}

// Centered is a column of at most 860, in the middle of whatever room there is; wide leaves only a
// margin. The label always fills what its sides leave, so a short text does not shrink the column.
void App::fit_markdown_preview() {
    const auto scroll = id("code.preview.scroll");
    if (Rwidget_get_visibility(scroll) != R_VISIBLE) return;
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
    Rwidget_get_rect(scroll, &x, &y, &width, &height);
    if (width <= 0.0f) return;
    const float side = preview_wide_ ? std::min(40.0f, width * 0.04f + 8.0f) : std::max(24.0f, std::floor((width - 860.0f) * 0.5f));
    if (std::abs(side - preview_side_) < 0.5f) return;
    // It opens and closes like a page; a window being resized is followed at once.
    const bool turning = !Raccessibility_get_reduce_motion() && std::abs(side - preview_side_) > 40.0f;
    preview_side_ = turning ? preview_side_ + (side - preview_side_) * 0.35f : side;
    Rslot_set_padding(id("code.preview"), preview_side_, 8.0f, preview_side_, 32.0f);
    Rwindow_request_redraw(window_);
}

void App::set_code_preview(bool preview) {
    if (code_kind_ != CodeKind::Markdown && code_kind_ != CodeKind::Svg && code_kind_ != CodeKind::Html) return;
    if (code_kind_ == CodeKind::Html && preview) {
        if (!Rweb_is_available()) return set_status("The HTML preview needs a Chromium browser installed: Chromium, Chrome, Edge or Brave");
        // The browser reads the file, with what stands beside it: what is in the editor goes there first.
        if (current_code_modified_ && !save_code_file(true)) return;
    }
    if (code_kind_ == CodeKind::Html) html_preview_ = preview;
    code_preview_ = preview;
    apply_code_view();
    const auto page = code_kind_ == CodeKind::Svg ? id("code.image") : code_kind_ == CodeKind::Html ? web_view_ : id("code.preview.scroll");
    Rwidget_focus(preview ? page : id("code.editor"));
}

// A picture smaller than the room keeps its own size (never blown up blurry); a larger one fits.
void App::pump_code_image() {
    const auto image = id("code.image");
    if (Rwidget_get_visibility(image) != R_VISIBLE || !Rtexture_is_valid(code_image_texture_)) return;
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
    Rwidget_get_rect(image, &x, &y, &width, &height);
    if (width <= 0.0f) return;
    // A drawing (SVG) is shown at least 256 across, within the room, in a box of its proportions.
    if (code_kind_ == CodeKind::Svg) {
        const float room_w = width + code_image_inset_[0] + code_image_inset_[2] - 48.0f;
        const float room_h = height + code_image_inset_[1] + code_image_inset_[3] - 32.0f;
        float w = std::max(1.0f, code_svg_size_[0]), h = std::max(1.0f, code_svg_size_[1]);
        const float grow = std::max(1.0f, 256.0f / std::max(w, h));
        w *= grow;
        h *= grow;
        const float fit = std::min({1.0f, room_w / w, room_h / h});
        w *= fit;
        h *= fit;
        const float left = 24.0f + std::max(0.0f, (room_w - w) / 2.0f), top = 8.0f + std::max(0.0f, (room_h - h) / 2.0f);
        if (std::abs(left - code_image_inset_[0]) > 0.5f || std::abs(top - code_image_inset_[1]) > 0.5f) {
            code_image_inset_[0] = code_image_inset_[2] = left;
            code_image_inset_[1] = top;
            code_image_inset_[3] = top + 16.0f;
            Rslot_set_padding(image, left, top, left, top + 16.0f);
        }
        if (code_image_stretch_ != R_STRETCH_FIT) {
            code_image_stretch_ = R_STRETCH_FIT;
            Rimage_set_stretch(image, R_STRETCH_FIT);
        }
        return;
    }
    if (code_image_inset_[0] != 24.0f || code_image_inset_[1] != 8.0f) {
        code_image_inset_[0] = code_image_inset_[2] = 24.0f;
        code_image_inset_[1] = 8.0f;
        code_image_inset_[3] = 24.0f;
        Rslot_set_padding(image, 24.0f, 8.0f, 24.0f, 24.0f);
        return;
    }
    int pixels_w = 0, pixels_h = 0;
    Rtexture_get_size(code_image_texture_, &pixels_w, &pixels_h);
    const int stretch = static_cast<float>(pixels_w) <= width && static_cast<float>(pixels_h) <= height ? R_STRETCH_NONE : R_STRETCH_FIT;
    if (stretch == code_image_stretch_) return;
    code_image_stretch_ = stretch;
    Rimage_set_stretch(image, static_cast<RStretch>(stretch));
}

// Links in a Markdown preview: the web opens in the browser, a workspace file opens here.
void App::code_preview_link(Rid, const char* url, void* user) {
    auto& app = *static_cast<App*>(user);
    std::string target = url ? url : "";
    if (target.empty()) return;
    if (target.find("://") != std::string::npos || target.rfind("mailto:", 0) == 0) {
        Ropen_url(target.c_str());
        return;
    }
    if (target.rfind("file:", 0) == 0) target = target.substr(5);
    if (const auto hash = target.find('#'); hash != std::string::npos) target.erase(hash);
    if (target.empty()) return;
    target = percent_decoded(target);
    const auto root = app.workspace_.root();
    const auto base = app.current_code_path_.empty() ? root : app.current_code_path_.parent_path();
    const auto path = (target.front() == '/' ? root / target.substr(1) : base / target).lexically_normal();
    std::error_code error;
    if (!inside(path, root) || !std::filesystem::exists(path, error)) {
        app.set_status("Not in this workspace: " + target);
        return;
    }
    if (std::filesystem::is_directory(path, error)) {
        app.files_changed(path / ".");
        return;
    }
    app.open_code_file(path);
}

} // namespace stellar

namespace stellar {

// Each @ mention of a workspace file is drawn as a chip with the file's icon. A mention written
// with its folders becomes its short form ("@code-reviewer.md") once it is complete: chosen from
// the list, or left behind by the caret. start_run writes every mention in full again.
void App::refresh_mention_chips(Rid editor) {
    if (mention_chips_busy_ || !Rwidget_is_valid(editor)) return;
    mention_chips_busy_ = true;
    const std::string text = Rtext_editor_get_text(editor);
    const size_t before = mention_text_length_.count(editor) ? mention_text_length_[editor] : text.size();
    const bool chosen = text.size() >= before + 2;  // a completion or a paste, not a typed letter
    int caret_line = 0, caret_column = 0;
    Rtext_editor_get_cursor(editor, &caret_line, &caret_column);
    const int lines = Rtext_editor_get_line_count(editor);
    for (int line = 0; line < lines; ++line) {
        const char* content = Rtext_editor_get_line(editor, line);
        if (!content || !std::strchr(content, '@')) continue;
        auto spans = composer_index_.mention_spans(content);
        for (auto span = spans.rbegin(); span != spans.rend(); ++span) {
            if (span->token.find('/') == std::string::npos) continue;
            const bool at_caret = line == caret_line && static_cast<int>(span->to) == caret_column;
            if (at_caret && !chosen) continue;  // still being typed
            const auto shorter = composer_index_.short_mention(span->relative);
            if (shorter.size() >= span->token.size()) continue;
            const bool spaced = shorter.find_first_of(" \t") != std::string::npos;
            const auto replacement = spaced ? "@\"" + shorter + "\"" : "@" + shorter;
            Rtext_editor_select(editor, line, static_cast<int>(span->from), line, static_cast<int>(span->to));
            Rtext_editor_insert_text(editor, replacement.c_str());
            if (line == caret_line && caret_column >= static_cast<int>(span->to)) {
                caret_column -= static_cast<int>(span->to - span->from) - static_cast<int>(replacement.size());
            }
            Rtext_editor_set_cursor(editor, caret_line, caret_column);
        }
    }
    Rtext_editor_clear_chips(editor);
    for (int line = 0; line < lines; ++line) {
        const char* content = Rtext_editor_get_line(editor, line);
        if (!content || !std::strchr(content, '@')) continue;
        for (const auto& span : composer_index_.mention_spans(content)) {
            Rtext_editor_add_chip(editor, line, static_cast<int>(span.from), static_cast<int>(span.to),
                                  file_type_icon(std::filesystem::path(span.relative), false));
        }
    }
    // A skill or command the message starts with is a chip too, with its argument when the skill
    // lists it ("/impeccable critique"): the icon in place of the slash, on the accent.
    if (editor == id("composer") || editor == id("stage.prompt") || editor == id("sprite.prompt") || editor == id("score.prompt") || editor == id("place.prompt")) {
        if (const char* first = Rtext_editor_get_line(editor, 0)) {
            const auto call = skill_call_span(first);
            if (call.to > 0) Rtext_editor_add_chip(editor, 0, 0, static_cast<int>(call.to), call.icon);
        }
        // A command or skill named further on ("…, then /playtest") is a chip as well: its name alone.
        for (int line = 0; line < lines; ++line) {
            const char* content = Rtext_editor_get_line(editor, line);
            if (!content) continue;
            const std::string text = content;
            for (size_t at = text.find('/', 1); at != std::string::npos; at = text.find('/', at + 1)) {
                if (text[at - 1] != ' ' && text[at - 1] != '\t') continue;
                const auto end = std::min(text.find_first_of(" \t.,;:!?)", at), text.size());
                const auto call = skill_call_span(text.substr(at, end - at));
                if (call.to > 0) Rtext_editor_add_chip(editor, line, static_cast<int>(at), static_cast<int>(at + call.to), call.icon);
            }
        }
    }
    // The folder a new chat in solo is told to work in ("@raven fix the tests") is a chip, with a folder's mark.
    if (solo_offers_folders(editor)) {
        if (const char* first = Rtext_editor_get_line(editor, 0); first && first[0] == '@') {
            const std::string line = first;
            const auto word = std::min(line.find_first_of(" \t"), line.size());
            auto said = line.substr(0, word) + " x";   // (the name alone is asked: the chip is there before the task is written)
            if (const auto folder = solo_named_folder(said, solo_folders()); word > 1 && !folder.empty()) {
                Rtext_editor_add_chip(editor, 0, 0, static_cast<int>(word), file_type_icon(folder, true));
            }
        }
    }
    mention_text_length_[editor] = std::strlen(Rtext_editor_get_text(editor));
    mention_chips_busy_ = false;
}

// The skill's mark on a chip: its sparkle alone, drawn in currentColor so it takes the chip's ink, crisp at 2×.
Rid App::skill_mark() {
    if (const auto found = icon_textures_.find("#skill-mark"); found != icon_textures_.end()) return found->second;
    static const char svg[] = R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32"><path d="M16 3.5 Q17.4 14.6 28.5 16 Q17.4 17.4 16 28.5 Q14.6 17.4 3.5 16 Q14.6 14.6 16 3.5 Z" fill="currentColor"/></svg>)";
    return icon_textures_["#skill-mark"] = Rtexture_create_from_svg(svg, sizeof(svg) - 1, 2.0f);
}

// "/name" (or Kimi Code's "/skill:name") at the very start, a skill or a Stellar command, and the
// argument after it when the skill lists that one. `to` is 0 when the line starts with neither.
App::SkillCall App::skill_call_span(const std::string& line) {
    SkillCall out;
    if (line.size() < 2 || line[0] != '/') return out;
    const auto end = std::min(line.find_first_of(" \t"), line.size());
    auto name = line.substr(1, end - 1);
    if (name.rfind("skill:", 0) == 0) name = name.substr(6);
    if (name.empty()) return out;
    const bool skill = !harness_plain(harness_) && composer_index_.has_skill(name);
    const bool command = find_command(name) || (project_store_.game && find_studio_command(name));
    if (!skill && !command) return out;
    out.name = name;
    out.to = end;
    // (a line icon tinted with the chip: a skill's patch or brand tile is too much at the size of a letter)
    out.icon = skill ? skill_mark() : icon_texture(command_icon(name));
    if (skill && end + 1 < line.size() && line[end] == ' ') {
        const auto after = std::min(line.find_first_of(" \t", end + 1), line.size());
        const auto word = line.substr(end + 1, after - end - 1);
        for (const auto& argument : composer_index_.skill_arguments(name))
            if (!argument.name.empty() && argument.name == word) { out.argument = word; out.to = after; break; }
    }
    return out;
}

// A chip goes as one: Backspace just after it or Delete just before it takes the whole mention.
bool App::mention_chip_key(Rid editor, const REvent* event) {
    if (event->type != R_EVENT_KEY_DOWN || (event->key != R_KEY_BACKSPACE && event->key != R_KEY_DELETE)) return false;
    if (event->modifiers & (R_MOD_CTRL | R_MOD_ALT | R_MOD_SUPER | R_MOD_SHIFT)) return false;
    int from_line = 0, from_column = 0, to_line = 0, to_column = 0;
    if (Rtext_editor_get_selection(editor, &from_line, &from_column, &to_line, &to_column)) return false;
    int line = 0, column = 0;
    Rtext_editor_get_cursor(editor, &line, &column);
    const char* content = Rtext_editor_get_line(editor, line);
    if (!content) return false;
    for (const auto& span : composer_index_.mention_spans(content)) {
        const bool hit = event->key == R_KEY_BACKSPACE ? static_cast<int>(span.to) == column : static_cast<int>(span.from) == column;
        if (!hit) continue;
        Rtext_editor_select(editor, line, static_cast<int>(span.from), line, static_cast<int>(span.to));
        Rtext_editor_insert_text(editor, "");
        return true;
    }
    return false;
}

} // namespace stellar

namespace stellar {

std::string App::composer_draft_for(const std::string& thread) const {
    const auto found = composer_drafts_.find(workspace_.root().string() + "\n" + thread);
    return found == composer_drafts_.end() ? std::string() : found->second;
}

// Chat's composer is one editor for every chat and workspace tab. What is written in it stays with
// the chat it was written in: when the chat on screen changes (another chat, a new one, another
// workspace, another Endurance place) the text is put aside under the old chat and the new chat's
// own comes back, empty if it had none.
void App::sync_composer_draft() {
    // (The knowledge proposal belongs to the chat on screen when it came.)
    if (!proposal_) proposal_thread_.clear();
    else if (proposal_thread_.empty()) proposal_thread_ = current_thread_id_;
    const auto key = workspace_.root().string() + "\n" + current_thread_id_;
    if (key == composer_draft_key_) return;
    const auto old = std::exchange(composer_draft_key_, key);
    if (old.empty()) return;  // the first frame: the composer holds the recovered draft
    const auto old_root = old.substr(0, old.find('\n'));
    const auto old_thread = old.substr(old.find('\n') + 1);
    // A new chat that has just been given its id keeps what is being written in it.
    if (old_thread.empty() && old_root == workspace_.root().string()) return;
    const auto composer = id("composer");
    const std::string text = Rtext_editor_get_text(composer);
    if (text.find_first_not_of(" \t\r\n") == std::string::npos) composer_drafts_.erase(old);
    else composer_drafts_[old] = text;
    // The place the chat left (Endurance) shows it at once.
    for (const auto& preview : encore_previews_) {
        if (old_root == workspace_.root().string() && preview.thread == old_thread && Rwidget_is_valid(preview.editor)) {
            Rtext_editor_set_text(preview.editor, composer_draft_for(old_thread).c_str());
        }
    }
    std::string restored;
    if (const auto found = composer_drafts_.find(key); found != composer_drafts_.end()) {
        restored = found->second;
        composer_drafts_.erase(found);
    }
    if (restored == text) return;
    Rtext_editor_set_text(composer, restored.c_str());
    const int last = std::max(0, Rtext_editor_get_line_count(composer) - 1);
    const char* line = Rtext_editor_get_line(composer, last);
    Rtext_editor_set_cursor(composer, last, line ? static_cast<int>(std::strlen(line)) : 0);
    mention_text_length_[composer] = restored.size();
    composer_changed();
}

// ---- The bar over selected code: Mention, Explain and Fix take it to the chat by file and lines;
// Find looks for it in the workspace.

std::string App::file_url(const std::filesystem::path& path) { return "file://" + url_path(path.string()); }

// Words for the chat go after what is already written there, as words of their own.
void App::add_to_composer(std::string words) {
    const auto composer = id("composer");
    const std::string draft = Rtext_editor_get_text(composer);
    if (!draft.empty() && !std::isspace(static_cast<unsigned char>(draft.back()))) words = " " + words;
    set_active_view(id("center.tabs"), 0);
    Rwidget_focus(composer);
    const int end_line = std::max(0, Rtext_editor_get_line_count(composer) - 1);
    const char* end_text = Rtext_editor_get_line(composer, end_line);
    Rtext_editor_set_cursor(composer, end_line, end_text ? static_cast<int>(std::strlen(end_text)) : 0);
    Rtext_editor_insert_text(composer, words.c_str());
}

void App::mention_path(const std::string& relative, bool directory) {
    const auto name = relative + (directory ? "/" : "");
    add_to_composer(name.find_first_of(" \t") == std::string::npos ? "@" + name + " " : "@\"" + name + "\" ");
    set_status("Mentioned " + relative + " in the composer");
}

void App::attach_open_file() {
    if (current_code_path_.empty() || (current_code_modified_ && !save_code_file(true))) return;
    mention_path(std::filesystem::relative(current_code_path_, workspace_.root()).generic_string(), false);
}

bool App::preview_shown() const {
    return active_view(id("center.tabs")) == 1 && !current_code_path_.empty() && Rwidget_get_visibility(id("code.preview.scroll")) == R_VISIBLE;
}

bool App::code_selection_live() const {
    const auto has_words = [](const char* text) { return text && std::string_view(text).find_first_not_of(" \t\r\n") != std::string_view::npos; };
    // (a label keeps its selection until a click elsewhere, whoever has the keyboard)
    if (preview_shown()) return has_words(Rlabel_get_selected_text(id("code.preview")));
    const auto editor = id("code.editor");
    if (active_view(id("center.tabs")) != 1 || current_code_path_.empty() || Rwidget_get_visibility(editor) != R_VISIBLE) return false;
    if (!Rwidget_is_focused(editor) || !Rtext_editor_get_selection(editor, nullptr, nullptr, nullptr, nullptr)) return false;
    return has_words(Rtext_editor_get_selected_text(editor));
}

// The selection in the file's own lines: the editor's, or the ones the preview's words come from.
bool App::selected_source(CodeSelection& at, std::string& text) const {
    if (preview_shown()) {
        const auto page = id("code.preview");
        text = Rlabel_get_selected_text(page);
        // (the press on the bar is a click elsewhere, and takes the selection away: what it was stays here)
        if (text.empty()) {
            at = page_selection_;
            text = page_selection_text_;
            return !text.empty();
        }
        const std::string before = Rlabel_get_text_before_selection(page);
        const auto lines = markdown_source_lines(Rtext_editor_get_text(id("code.editor")), before, text);
        at = {lines.from, 0, lines.to, 1};
        return lines.found;
    }
    const auto editor = id("code.editor");
    if (!Rtext_editor_get_selection(editor, &at.from_line, &at.from_column, &at.to_line, &at.to_column)) return false;
    text = Rtext_editor_get_selected_text(editor);
    return true;
}

bool App::dismiss_code_selection_bar() {
    const auto bar = id("code.selection.bar");
    if (Rwidget_get_visibility(bar) != R_VISIBLE) return false;
    Rwidget_set_visibility(bar, R_COLLAPSED);
    code_selection_dismissed_ = true;   // until something else is selected
    Rwidget_focus(id(preview_shown() ? "code.preview" : "code.editor"));
    return true;
}

// Once a frame. The bar stands above the first selected row, or under the last one when there is no
// room above, or at the top of the editor when the selection fills it; it scrolls with the code.
void App::refresh_code_selection_bar() {
    const auto bar = id("code.selection.bar"), editor = id("code.editor");
    const bool shown = Rwidget_get_visibility(bar) == R_VISIBLE;
    const auto hide = [&] { if (shown) Rwidget_set_visibility(bar, R_COLLAPSED); };
    float bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f, mx = 0.0f, my = 0.0f;
    Rwidget_get_rect(bar, &bx, &by, &bw, &bh);
    Rwindow_get_mouse_position(window_, &mx, &my);
    const bool on_bar = shown && mx >= bx && my >= by && mx < bx + bw && my < by + bh;
    const bool pressed = Rwindow_is_mouse_button_down(window_, R_MOUSE_LEFT);
    if (pressed && on_bar) return;   // a click on it: the button does its work on release
    // The find bar selects each match it goes to: that is not a selection to act on.
    const bool page = preview_shown();
    if (!code_selection_live() || (!page && Rtext_editor_is_find_shown(editor))) {
        // (A button of the bar can hold the keyboard for the frame between its click and its work.)
        hide();
        if (page || !Rtext_editor_get_selection(editor, nullptr, nullptr, nullptr, nullptr)) code_selection_ = {};
        return;
    }
    CodeSelection now;
    float px = 0.0f, py = 0.0f, pw = 0.0f, ph = 0.0f;
    if (page) {
        // (its box stands for it: the lines are looked up when one of the actions needs them)
        Rlabel_get_selection_rect(id("code.preview"), &px, &py, &pw, &ph);
        now = {static_cast<int>(py), static_cast<int>(px), static_cast<int>(py + ph), static_cast<int>(px + pw)};
    } else {
        Rtext_editor_get_selection(editor, &now.from_line, &now.from_column, &now.to_line, &now.to_column);
    }
    const auto time = std::chrono::steady_clock::now();
    if (now != code_selection_) {
        code_selection_ = now;
        code_selection_at_ = time;
        code_selection_dismissed_ = false;
    }
    if (pressed) return hide();   // still selecting
    if (code_selection_dismissed_) return;
    if (!shown && time - code_selection_at_ < std::chrono::milliseconds(160)) {
        Rwindow_request_redraw(window_);   // selecting with the keyboard: wait for it to settle
        return;
    }
    // A last line selected up to its start has nothing of it selected.
    const int last = now.to_line > now.from_line && now.to_column == 0 ? now.to_line - 1 : now.to_line;
    const bool one_line = page ? !std::strchr(Rlabel_get_selected_text(id("code.preview")), '\n') : last == now.from_line;
    const auto find = id("code.selection.find");
    if ((Rwidget_get_visibility(find) == R_VISIBLE) != one_line) Rwidget_set_visibility(find, one_line ? R_VISIBLE : R_COLLAPSED);

    float ex, ey, ew, eh, x, first, row, end;
    bool first_in = true, last_in = true;
    if (page) {
        float lx = 0.0f, ly = 0.0f;
        Rwidget_get_rect(id("code.preview.scroll"), &ex, &ey, &ew, &eh);
        Rwidget_get_rect(id("code.preview"), &lx, &ly, nullptr, nullptr);
        x = lx + px;
        first = ly + py;
        row = 0.0f;
        end = first + ph;
    } else {
        Rwidget_get_rect(editor, &ex, &ey, &ew, &eh);
        first_in = Rtext_editor_get_position_rect(editor, now.from_line, now.from_column, &x, &first, nullptr, &row) != 0;
        last_in = Rtext_editor_get_position_rect(editor, last, last == now.to_line ? now.to_column : 0, nullptr, &end, nullptr, nullptr) != 0;
    }
    if (end + row <= ey || first >= ey + eh) return hide();   // scrolled away; it comes back with the code
    constexpr float kGap = 6.0f;
    const float height = bh > 1.0f ? bh : 40.0f, width = bw > 1.0f ? bw : 330.0f;
    float top = ey + kGap;
    if (first_in && first - height - kGap >= ey) top = first - height - kGap;
    else if (last_in && end + row + kGap + height <= ey + eh) top = end + row + kGap;
    const float left = std::clamp(x - 8.0f, ex + 8.0f, std::max(ex + 8.0f, ex + ew - width - 16.0f));
    if (!shown || std::abs(left - bx) > 0.5f || std::abs(top - by) > 0.5f) Rslot_set_padding(bar, std::round(left), std::round(top), 0.0f, 0.0f);
    if (!shown) {
        page_selection_text_.clear();
        if (page && !selected_source(page_selection_, page_selection_text_)) page_selection_text_.clear();
        Rwidget_set_visibility(bar, R_VISIBLE);
    }
}

void App::code_selection_action(CodeAction action) {
    const auto editor = id("code.editor");
    CodeSelection at;
    std::string text;
    if (current_code_path_.empty() || !selected_source(at, text)) return;
    const bool page = preview_shown();
    Rwidget_set_visibility(id("code.selection.bar"), R_COLLAPSED);
    if (!page) code_selection_ = at;
    code_selection_dismissed_ = true;
    if (action == CodeAction::Copy) {
        Rclipboard_set_text(text.c_str());
        Rwidget_focus(page ? id("code.preview") : editor);
        set_status(page ? "The selected text is copied" : "The selected code is copied");
        return;
    }
    const auto trimmed = [](const std::string& value) {
        const auto from = value.find_first_not_of(" \t\r\n");
        return from == std::string::npos ? std::string() : value.substr(from, value.find_last_not_of(" \t\r\n") - from + 1);
    };
    const auto words = trimmed(text);
    if (action == CodeAction::Find) {
        open_palette(PaletteMode::Content);
        Rtext_input_set_text(id("palette.search"), words.c_str());
        refresh_palette();
        update_palette_placeholder();
        return;
    }
    // The agent reads the file from disk: what is in the editor goes there first, so the lines match.
    if (current_code_modified_ && !save_code_file(true)) return;
    const int last = at.to_line > at.from_line && at.to_column == 0 ? at.to_line - 1 : at.to_line;
    const auto relative = std::filesystem::relative(current_code_path_, workspace_.root()).generic_string();
    const auto file = relative.find_first_of(" \t") == std::string::npos ? "@" + relative : "@\"" + relative + "\"";
    const auto lines = last == at.from_line ? "line " + std::to_string(last + 1)
                                            : "lines " + std::to_string(at.from_line + 1) + "–" + std::to_string(last + 1);
    // Part of one line is named as well: "Explain `getline` on line 12 of @src/parse.cpp".
    const char* whole = Rtext_editor_get_line(editor, at.from_line);
    // (of a line rendered, the marks of Markdown are not a part left out)
    const auto letters = [](const std::string& value) { std::string kept; for (const char c : value) if (std::isalnum(static_cast<unsigned char>(c)) || static_cast<unsigned char>(c) >= 0x80) kept += c; return kept; };
    const bool part = last == at.from_line && whole && (page ? letters(whole) != letters(words) : trimmed(whole) != words) && words.size() <= 80 && words.find('`') == std::string::npos;
    std::string ask = part ? "`" + words + "` on " + lines + " of " + file + " " : lines + " of " + file + " ";
    if (action == CodeAction::Explain) ask = "Explain " + ask;
    else if (action == CodeAction::Fix) ask = "Find and fix what is wrong with " + ask;
    else ask = part ? ask : file + " " + lines + " ";
    add_to_composer(ask);
    set_status(action == CodeAction::Mention ? "Mentioned " + lines + " of " + relative + " in the composer"
                                             : std::string("Ready in the composer · Enter sends it"));
}

} // namespace stellar
