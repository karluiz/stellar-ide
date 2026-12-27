// The Design canvas's pages. A workspace has one page on the table, `.stellar/tesseract.json`: the agent,
// the picture it looks at and Export all work on that file and know nothing of pages. The other pages wait
// in `.stellar/canvas/<slug>.json`, and `.stellar/canvas/pages.json` keeps their names and which is open.
// Going to a page puts the open one away under its name and brings the chosen one to the table.

#include "app.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>

namespace stellar {

namespace fs = std::filesystem;

namespace {
fs::path shelf(const Workspace& workspace) { return workspace.root() / ".stellar" / "canvas"; }
fs::path table(const Workspace& workspace) { return workspace.root() / ".stellar" / "tesseract.json"; }
fs::path shelved(const Workspace& workspace, const std::string& name) { return shelf(workspace) / (Workspace::slugify(name) + ".json"); }
}

void App::load_canvas_pages() {
    canvas_pages_.clear();
    canvas_page_.clear();
    try {
        const auto data = nlohmann::json::parse(read_file(shelf(workspace_) / "pages.json"));
        for (const auto& name : data.value("pages", nlohmann::json::array())) if (name.is_string() && !name.get<std::string>().empty()) canvas_pages_.push_back(name.get<std::string>());
        canvas_page_ = data.value("current", std::string());
    } catch (const std::exception&) {}
    if (canvas_pages_.empty()) canvas_pages_.push_back("Page 1");
    if (std::find(canvas_pages_.begin(), canvas_pages_.end(), canvas_page_) == canvas_pages_.end()) canvas_page_ = canvas_pages_.front();
}

void App::save_canvas_pages() {
    std::error_code ignored;
    fs::create_directories(shelf(workspace_), ignored);
    write_file(shelf(workspace_) / "pages.json", nlohmann::json{{"current", canvas_page_}, {"pages", canvas_pages_}}.dump(2) + "\n");
}

// While an agent is making the page on the table it cannot be taken away.
bool App::canvas_pages_free() {
    if (!lead_process_->running()) return true;
    set_status("Wait for the run to finish, or stop it, before changing the page");
    return false;
}

// Puts the open page away and brings `name` to the table; a name with no file yet is a blank page.
void App::show_canvas_page(const std::string& name) {
    std::error_code ignored;
    fs::create_directories(shelf(workspace_), ignored);
    if (fs::exists(table(workspace_), ignored)) fs::rename(table(workspace_), shelved(workspace_, canvas_page_));
    if (fs::exists(shelved(workspace_, name), ignored)) fs::rename(shelved(workspace_, name), table(workspace_));
    // (the picture was of the page that left)
    fs::remove(workspace_.root() / ".stellar" / "tesseract.png", ignored);
    canvas_page_ = name;
    save_canvas_pages();
    tesseract_.open(table(workspace_));
    Rwidget_invalidate(id("tesseract.canvas"));
    refresh_tesseract_chrome();
}

void App::new_canvas_page() {
    if (!canvas_pages_free()) return;
    std::string suggested;
    for (int n = static_cast<int>(canvas_pages_.size()) + 1; suggested.empty(); ++n) {
        const auto name = "Page " + std::to_string(n);
        if (std::find(canvas_pages_.begin(), canvas_pages_.end(), name) == canvas_pages_.end()) suggested = name;
    }
    const auto name = ask_name("New page", "A blank canvas. The page you are on stays as it is, one press away.", suggested, "Create page");
    if (!name || !canvas_name_free(*name, "")) return;
    try {
        canvas_pages_.push_back(*name);
        show_canvas_page(*name);
        set_status("New page · " + *name);
    } catch (const std::exception& error) {
        set_status(error.what());
    }
}

// A page's name is also its file's: two pages cannot come to the same one.
bool App::canvas_name_free(const std::string& name, const std::string& except) {
    const auto slug = Workspace::slugify(name);
    if (slug.empty() || slug == "pages") { set_status("Give the page a name with letters or numbers"); return false; }
    for (const auto& other : canvas_pages_) {
        if (other != except && Workspace::slugify(other) == slug) { set_status("There is already a page called " + other); return false; }
    }
    return true;
}

void App::open_canvas_pages() {
    if (Rwidget_is_valid(canvas_menu_)) Rwidget_destroy(canvas_menu_);
    canvas_menu_ = Rwidget_create(R_WIDGET_MENU);
    Rwidget_set_metric(canvas_menu_, R_METRIC_ROW_HEIGHT, 28.0f);
    for (size_t i = 0; i < canvas_pages_.size(); ++i) {
        const auto entry = Rmenu_add_item(canvas_menu_, canvas_pages_[i].c_str());
        Rmenu_item_set_checkable(entry, R_TRUE);
        Rmenu_item_set_checked(entry, canvas_pages_[i] == canvas_page_ ? R_TRUE : R_FALSE);
        Rwidget_set_user_handle(entry, reinterpret_cast<void*>(i));
        Rmenu_item_set_clicked_callback(entry, [](Rid chosen, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto at = static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(chosen)));
            app.encore_pending_.push_back([&app, at] {
                if (at >= app.canvas_pages_.size() || app.canvas_pages_[at] == app.canvas_page_ || !app.canvas_pages_free()) return;
                try {
                    app.show_canvas_page(app.canvas_pages_[at]);
                    app.set_status("Page · " + app.canvas_page_);
                } catch (const std::exception& error) {
                    app.set_status(error.what());
                }
            });
        }, this);
    }
    Rmenu_add_separator(canvas_menu_);
    static std::vector<void (App::*)()> acts;
    acts.clear();
    const auto add = [&](const char* words, void (App::*what)()) {
        acts.push_back(what);
        const auto entry = Rmenu_add_item(canvas_menu_, words);
        Rwidget_set_user_handle(entry, reinterpret_cast<void*>(acts.size() - 1));
        Rmenu_item_set_clicked_callback(entry, [](Rid chosen, void* user) {
            auto& app = *static_cast<App*>(user);
            const auto what = acts[static_cast<size_t>(reinterpret_cast<std::uintptr_t>(Rwidget_get_user_handle(chosen)))];
            app.encore_pending_.push_back([&app, what] { (app.*what)(); });
        }, this);
    };
    add("New page…", &App::new_canvas_page);
    add("Rename this page…", &App::rename_canvas_page);
    if (canvas_pages_.size() > 1) add("Delete this page…", &App::delete_canvas_page);
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    Rwidget_get_rect(id("tesseract.pages"), &x, &y, &w, &h);
    Rmenu_open(canvas_menu_, window_, x, y + h + 4.0f);
}

void App::rename_canvas_page() {
    const auto name = ask_name("Rename this page", "Its frames stay as they are.", canvas_page_, "Rename");
    if (!name || *name == canvas_page_ || !canvas_name_free(*name, canvas_page_)) return;
    // (the open page is on the table, not under its name: only the list changes)
    std::replace(canvas_pages_.begin(), canvas_pages_.end(), canvas_page_, *name);
    canvas_page_ = *name;
    save_canvas_pages();
    refresh_tesseract_chrome();
}

void App::delete_canvas_page() {
    if (canvas_pages_.size() < 2 || !canvas_pages_free()) return;
    if (!confirm("Delete this page?", "“" + canvas_page_ + "” and every frame on it are removed. This cannot be undone.", "Delete page", true)) return;
    try {
        const auto gone = canvas_page_;
        std::error_code ignored;
        fs::remove(table(workspace_), ignored);
        canvas_pages_.erase(std::remove(canvas_pages_.begin(), canvas_pages_.end(), gone), canvas_pages_.end());
        canvas_page_ = canvas_pages_.front();
        show_canvas_page(canvas_page_);
        set_status("Deleted the page " + gone);
    } catch (const std::exception& error) {
        set_status(error.what());
    }
}

} // namespace stellar
