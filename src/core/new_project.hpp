#pragma once

#include "captain.hpp"
#include "studio.hpp"
#include "workspace.hpp"

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace stellar {

// A new space with the Captain: something to build, to get ready, to find out, to put in order or to keep
// an eye on. One sentence becomes a draft the person settles by answering
// what could not be guessed, then a folder, its crew and its first run. The draft carries what each
// answer changes, so answering needs no second model call.

// How another project of the person is built: what the Captain may take from it.
struct ProjectNeighbour {
    std::filesystem::path root;
    std::string name;                    // "my-site"
    std::string stack;                   // "Astro, TypeScript and MongoDB"; "" when nothing says it
    std::vector<AgentDefinition> agents; // its own, without the ones every workspace has
    std::string decisions;               // what was accepted there, a line each
};
// "Astro and MongoDB", from the files that name what a folder is built with; looks one level down
// when the root itself holds none, as a workspace of repositories does.
std::string project_stack(const std::filesystem::path& root);
ProjectNeighbour project_neighbour(const std::filesystem::path& root);

// What the person begins with besides the sentence.
struct ProjectMaterial {
    std::string title;                         // "The chat “Invoice totals”"
    std::string text;                          // its words, or what a file holds
    std::vector<std::filesystem::path> files;  // copied into the project's notes/
    std::filesystem::path design;              // a Tesseract document that moves along
};

struct ProjectAgent {
    std::string name;
    std::string description;
    std::string from;          // the neighbour it is copied from; "" when it is made here
};
struct ProjectDecision {
    std::string text;
    std::string reason;
};
struct ProjectTask {
    std::string title;
    std::string note;          // one line: what is true once it is done
    std::string task;          // the instructions the agent gets
};
struct ProjectOption {
    std::string label;
    // What choosing it changes; what is empty stays as the draft has it.
    std::string stack, stack_why, run, when;
    std::vector<ProjectAgent> agents;                  // added to the crew
    std::vector<ProjectDecision> decisions;
    std::vector<std::pair<size_t, std::string>> parts; // the part at that place takes this name
    std::vector<std::pair<size_t, ProjectTask>> tasks; // the task at that place becomes this one
    StudioBible bible;                                 // a game's answers it settles (Nebula)
};
struct ProjectQuestion {
    std::string ask;
    std::vector<ProjectOption> options;
    size_t chosen = 0;         // the first is what the Captain would pick
};
struct ProjectPlan {
    std::string kind = "build";  // "build", "ready", "find", "order" or "watch"
    bool game = false;           // a build that is a game, made in Nebula (studio.hpp)
    StudioBible bible;
    std::optional<StudioChoices> chosen;   // what the person chose in Nebula's steps: seeds tuning.json and the style lock
    // What it leaves: "page" (its command shows one), "part" (a program with none), "file" (`show`),
    // "moves" (in `folder`, which the person already has) or "looks" (a mission, at `when`).
    std::string ends = "page";
    std::string show;            // the file to look at, an .html of the folder itself
    std::string folder;          // where the files to put in order are; "" when the sentence does not say
    std::string when = "0 8 * * 1-5";   // a cron expression: how often it looks
    std::string look;            // what it does each time
    bool web = false;            // its runs may read the web
    std::string reads, reads_note, leaves, leaves_note;   // in words, for whoever approves it
    std::string headline;
    std::string name;          // the folder's
    std::string stack, stack_why;
    std::string run;           // starts something to look at in a browser; "" when there is nothing to
    std::vector<ProjectAgent> agents;
    std::vector<ProjectDecision> decisions;
    std::vector<std::string> parts;        // at most three: what the project is made of
    std::vector<ProjectTask> tasks;        // two to five; the first two are one run
    std::vector<ProjectQuestion> questions;
};
// The draft with the chosen answers applied. Its questions are gone.
ProjectPlan project_settled(const ProjectPlan& draft);

struct ProjectAsk {
    std::string idea;
    std::string change;                          // what to change in `draft`; "" for a first one
    const ProjectPlan* draft = nullptr;
    std::string like;                            // the neighbour to follow first
    std::string kind;                            // of the idea it began with; "" when the sentence is the person's own
    std::vector<ProjectNeighbour> neighbours;
    std::vector<ProjectMaterial> materials;      // their files are in the folder the run works in
    std::vector<std::string> taken;              // names of folders that exist there
    const StudioChoices* studio = nullptr;       // a game's steps, when the person went through them
};
// Where the plan is kept in the folder: out of the way when the folder was the person's already.
std::string project_plan_file(const ProjectPlan& plan);
std::string project_prompt(const ProjectAsk& ask);
// Reads the draft out of an answer. False with `error` when it holds none that can be used.
bool project_read(const std::string& answer, const std::vector<ProjectNeighbour>& neighbours, ProjectPlan& plan, std::string& error);

// A folder name: lower case letters, digits, dots and dashes; "" when nothing of it can be used.
std::string project_folder_name(const std::string& name);
// `name`, or `name-2`, `name-3`… when the folder is taken.
std::string project_free_name(const std::filesystem::path& parent, const std::string& name);
// The folder the person's projects live in: the one most of `roots` share.
std::filesystem::path project_home(const std::vector<std::filesystem::path>& roots);

// Makes the folder with its Git repository, its plan, its crew, what was decided and the material. Refuses a
// folder that already holds something. Publishes and commits nothing. Throws when it cannot.
void project_make(const std::filesystem::path& root, const std::string& idea, const ProjectPlan& settled, const std::vector<ProjectNeighbour>& neighbours,
                  const std::vector<ProjectMaterial>& materials);
// The whole plan as the project keeps it, in notes/plan.md: every run is pointed at it.
std::string project_plan_text(const std::string& idea, const ProjectPlan& settled, const std::vector<ProjectNeighbour>& neighbours, bool material);
// What the first run is told (the first two tasks), and a later one (its own).
std::string project_first_prompt(const std::string& idea, const ProjectPlan& settled);
// What the chat shows for one of Stellar's own asks (the two above): the person's idea and the tasks,
// without the instructions to the crew. Any other prompt comes back as it is.
std::string project_prompt_shown(const std::string& prompt);
std::string project_next_prompt(const ProjectTask& task, const std::string& kind = "build", const std::string& show = {});

// A project on its way, in its own .stellar/project.json.
class ProjectStore {
public:
    ProjectStore() = default;
    explicit ProjectStore(std::filesystem::path workspace);
    void load();
    void save() const;
    bool known() const { return !name.empty(); }

    std::string idea, name, stack, run, crew;
    std::string kind = "build", ends = "page", show, when, look, mission;
    bool web = false;
    bool game = false;                  // made in Nebula: the lead is its creative director
    bool builds() const { return kind == "build"; }
    std::vector<std::string> parts;
    std::vector<ProjectTask> first;     // the two of the first run
    std::vector<ProjectTask> next;      // those still ahead; the first is offered
    std::string thread;                 // the chat of the first run
    std::string state;                  // "making", "ready" (its first page can be seen) or "failed"
    bool entered = false;               // the person went in: the sky is not shown again

private:
    std::filesystem::path path_;
};

// A shell command that works while Stellar goes on: `git clone`, or the server of a project. Its
// process group ends with it.
class BackgroundCommand {
public:
    BackgroundCommand() = default;
    ~BackgroundCommand();
    BackgroundCommand(const BackgroundCommand&) = delete;
    BackgroundCommand& operator=(const BackgroundCommand&) = delete;
    bool start(const std::filesystem::path& directory, const std::string& command, std::string& error);
    void stop();
    bool running() const { return running_; }
    int status() const { return status_; }      // of one that ended by itself
    std::string output() const;                 // the last of what it wrote
private:
    std::thread reader_;
    std::atomic<bool> running_{false};
    std::atomic<int> status_{-1};
    std::atomic<int> pid_{0};
    mutable std::mutex mutex_;
    std::string output_;
};
// The address on this computer a server says it answers at; "" while it says none.
std::string local_address(const std::string& output);
// Where a clone is, read from what `git clone --progress` has written so far (it rewrites one line).
struct CloneProgress {
    int stage = 0;          // 0 asking for it, 1 receiving, 2 putting it together, 3 writing the files
    int percent = -1;       // of that stage; -1 when git has not said
    float whole = 0.0f;     // 0..1 across the four stages
    std::string detail;     // "1,240 of 1,995 · 18.40 MiB · 2.10 MiB/s"
};
CloneProgress clone_progress(const std::string& output);

// An existing game becomes a Nebula space: its .stellar/project.json says game, the studio's first
// crew and skills are written where they are missing, and notes/studio-bible.md waits to be filled
// from the game itself. The game's own files are not touched, and in a repository what this wrote
// is kept out of its commits (.git/info/exclude, which is never shared). Returns what it wrote,
// as lines for the person. Throws when the folder is already a space.
std::vector<std::string> import_game(const std::filesystem::path& root, const GameFound& found);
// What the crew is asked first in an imported game: read it, and fill its Bible; change nothing.
std::string import_first_prompt(const GameFound& found);

// What git can clone from what was typed ("owner/name", an address), and the folder it makes.
// Empty when it is neither.
std::pair<std::string, std::string> clone_source(const std::string& typed);
std::string shell_quoted(const std::string& text);

} // namespace stellar
