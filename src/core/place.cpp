#include "place.hpp"

#include "workspace.hpp"

#include <nlohmann/json.hpp>

namespace stellar {
namespace {

std::filesystem::path file_of(const std::filesystem::path& root) { return root / ".stellar" / "place.json"; }

} // namespace

std::optional<WorkspacePlace> load_place(const std::filesystem::path& root) {
    std::error_code missing;
    if (!std::filesystem::is_regular_file(file_of(root), missing)) return std::nullopt;
    try {
        const auto data = nlohmann::json::parse(read_file(file_of(root)));
        WorkspacePlace place;
        const auto views = data.value("views", nlohmann::json::object());
        place.center = views.value("center", -1);
        place.more = views.value("more", -1);
        place.agents = views.value("agents", -1);
        place.endurance = views.value("missions", -1);
        place.knowledge = views.value("knowledge", -1);
        place.review = views.value("review", -1);
        const auto chat = data.value("chat", nlohmann::json::object());
        place.thread = chat.value("id", std::string());
        place.thread_offset = chat.value("offset", -1.0f);
        const auto file = data.value("file", nlohmann::json::object());
        place.file = file.value("path", std::string());
        place.preview = file.value("preview", false);
        place.page_offset = file.value("offset", 0.0f);
        place.line = file.value("line", 0);
        place.column = file.value("column", 0);
        place.top_line = file.value("top", 0);
        place.folders = data.value("folders", std::vector<std::string>{});
        place.agent = data.value("agent", std::string());
        place.note = data.value("note", std::string());
        const auto task = data.value("task", nlohmann::json::object());
        place.checkpoint = task.value("id", std::string());
        place.review_file = task.value("file", std::string());
        place.review_change = task.value("change", 0);
        place.review_part = task.value("part", 0);
        return place;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

void save_place(const std::filesystem::path& root, const WorkspacePlace& place) {
    const nlohmann::json data = {
        {"version", 1},
        {"views", {{"center", place.center}, {"more", place.more}, {"agents", place.agents}, {"missions", place.endurance}, {"knowledge", place.knowledge}, {"review", place.review}}},
        {"chat", {{"id", place.thread}, {"offset", place.thread_offset}}},
        {"file", {{"path", place.file}, {"preview", place.preview}, {"offset", place.page_offset}, {"line", place.line}, {"column", place.column}, {"top", place.top_line}}},
        {"folders", place.folders}, {"agent", place.agent}, {"note", place.note},
        {"task", {{"id", place.checkpoint}, {"file", place.review_file}, {"change", place.review_change}, {"part", place.review_part}}},
    };
    write_file(file_of(root), data.dump(2) + "\n");
}

} // namespace stellar
