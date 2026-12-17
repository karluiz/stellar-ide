#include "page_notes.hpp"
#include "workspace.hpp"

#include <iostream>
#include <stdexcept>
#include <unistd.h>

using namespace stellar;
namespace fs = std::filesystem;
namespace {

void expect(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
const std::string page = "<h1 class=\"big\">Workshop 1</h1>\n<p id=\"day\">Friday &amp; more</p>\n<p>Same</p><p>Same</p>\n<style>h1{font-size:82px}#day{color:#999}</style>\n";

ClaudeEvent event(EventKind kind, const std::string& id, const std::string& name, const std::string& detail, const std::string& text = {}) {
    ClaudeEvent out;
    out.kind = kind;
    out.tool_id = id;
    out.name = name;
    out.detail = detail;
    out.text = text;
    return out;
}

void run_tests(const fs::path& root) {
    write_file(root / "page.html", page);
    CheckpointStore checkpoints(root);
    const auto id = checkpoints.begin("Notes");
    std::vector<ClaudeEvent> events;
    const auto edit = [&](const std::string& tool, const std::string& from, const std::string& to) {
        auto text = read_file(root / "page.html");
        const auto at = text.find(from);
        expect(at != std::string::npos, "the test's own edit failed");
        usleep(15000);
        write_file(root / "page.html", text.replace(at, from.size(), to));
        events.push_back(event(EventKind::ToolStarted, tool, "Edit", "page.html"));
        checkpoints.record_step(id, "Edit", "page.html", "page.html");
        events.push_back(event(EventKind::ToolFinished, tool, "", ""));
    };
    events.push_back(event(EventKind::AssistantMessage, "", "", "", "I read the page.\n\n**Note 1:** a smaller heading"));
    events.push_back(event(EventKind::ToolStarted, "r", "Read", "page.html"));
    events.push_back(event(EventKind::ToolFinished, "r", "", ""));
    edit("a", "font-size:82px", "font-size:58px");
    events.push_back(event(EventKind::AssistantDelta, "", "", "", "Note 2: a dark"));
    events.push_back(event(EventKind::AssistantDelta, "", "", "", "er day"));
    edit("b", "color:#999", "color:#111");
    edit("c", "id=\"day\"", "id=\"day\" class=\"strong\"");
    checkpoints.finish(id, "complete");

    int current = -1;
    const auto owner = page_note_steps(events, checkpoints.steps(id), 3, current);
    expect(owner == std::vector<int>({0, 1, 1}) && current == 1, "the steps went to the wrong notes");
    PageNote one, two, three;
    one.id = 1; two.id = 2; three.id = 3;
    for (auto* note : {&one, &two, &three}) note->checkpoint = id;
    settle_page_notes({&one, &two, &three}, owner);
    expect(one.state == "done" && two.steps.size() == 2 && three.state == "nothing" && one.together.empty(), "the notes were not settled");

    const auto after = read_file(root / "page.html");
    swap_page_note(checkpoints, root, one, true);
    auto now = read_file(root / "page.html");
    expect(now.find("82px") != std::string::npos && now.find("#111") != std::string::npos, "one note did not go back alone");
    swap_page_note(checkpoints, root, two, true);
    expect(read_file(root / "page.html") == page, "both taken back is not the page before");
    swap_page_note(checkpoints, root, one, false);
    swap_page_note(checkpoints, root, two, false);
    expect(read_file(root / "page.html") == after, "made again is not the page after");
    write_file(root / "page.html", std::string(after).replace(after.find("58px"), 4, "60px"));
    bool refused = false;
    const auto touched = read_file(root / "page.html");
    try { swap_page_note(checkpoints, root, one, true); } catch (const std::exception&) { refused = true; }
    expect(refused && read_file(root / "page.html") == touched, "a change on the same words was written over");

    settle_page_notes({&one, &two}, {0, 0, 0});
    expect(one.steps.size() == 3 && two.steps.size() == 3 && one.together == std::vector<int>({2}), "notes nobody told apart must go together");
}

void text_tests() {
    expect(carry_change("xx one two three yy", "one two three", "one 2 three") == "xx one 2 three yy", "a change was not carried");
    expect(!carry_change("one two three one two three!", "one two three", "one 2 three"), "a change went to one of two places");
    expect(!carry_change("something else entirely", "one two three", "one 2 three"), "a change was made where its words are not");
    expect(carry_change("a ñandú corre", "a ñandú corre", "a ñu corre") == "a ñu corre", "accents were broken");
    int places = 0;
    expect(retype_text(page, "Workshop 1", "Intent <1>", places)->find("Intent &lt;1&gt;</h1>") != std::string::npos && places == 1, "the text was not written over");
    expect(retype_text(page, "Friday & more", "Monday", places)->find(">Monday<") != std::string::npos, "an escaped text was not found");
    expect(!retype_text(page, "Same", "Other", places) && places == 2, "a text in two places was written over");
    expect(!retype_text(page, "Absent", "x", places) && places == 0, "a text that is not there was written");
    PageNote note;
    note.words = "Friday & more";
    expect(page_note_line(page, note) == 2, "the line of a text is wrong");
    note.words.clear();
    note.html = "<h1 class=\"big\">";
    expect(page_note_line(page, note) == 1, "the line of an element is wrong");
    note.html = "<p>";
    expect(page_note_line(page, note) == 0, "a line was made up");
}

void store_tests(const fs::path& root) {
    PageNoteStore store(root);
    PageNote note;
    note.id = store.next_id();
    note.page = "a page.html";
    note.text = "Darker\nplease";
    note.name = "Text · Friday";
    note.area = {0.1f, 0.2f, 0.3f, 0.4f};
    note.window = {800, 600};
    note.steps = {2};
    note.before = true;
    store.notes.push_back(note);
    store.save();
    PageNoteStore again(root);
    again.load();
    expect(again.notes.size() == 1 && again.notes[0].area[2] > 0.29f && again.notes[0].before && again.next_id() == 2 && again.find(1), "a note did not come back");
    const auto prompt = page_notes_prompt("a page.html", {note, note}, page);
    for (const char* part : {"@\"a page.html\"", "1. Darker please", "only a part", "800 × 600", "Note 2:"}) expect(prompt.find(part) != std::string::npos, "the agent is not told everything");
    write_file(root / ".stellar" / "page-notes.json", "[broken");
    again.load();
    expect(again.notes.empty(), "a damaged file was not left out");
}

} // namespace

int main() {
    const auto root = fs::temp_directory_path() / ("stellar-page-notes-" + std::to_string(getpid()));
    fs::create_directories(root);
    int result = 0;
    try {
        run_tests(root);
        text_tests();
        store_tests(root);
        std::cout << "All page note tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    fs::remove_all(root);
    return result;
}
