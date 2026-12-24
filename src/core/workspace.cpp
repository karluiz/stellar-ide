#include "workspace.hpp"
#include "solo.hpp"

#include <ctime>
#include "folders.hpp"

#include <algorithm>
#include <ctime>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <unistd.h>
#include <thread>
#include <atomic>
#include <set>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace stellar {
namespace {

constexpr const char* orchestrator_agent = R"AGENT(---
name: orchestrator
description: Lead agent for workspace tasks and coordinated implementation
orchestrator: true
---
You are the lead agent for this multi-repository workspace. Understand the requested outcome before acting. Delegate focused investigation or independent work to subagents when it improves the result, and integrate their findings yourself. Keep changes inside the workspace. Do not edit the wiki as part of the implementation; a separate wiki curator will propose knowledge updates for human review. Use stellar-ide-knowledge for typed graph context and staged writes; never edit graph.jsonl directly.
)AGENT";

constexpr const char* reviewer_agent = R"AGENT(---
name: code-reviewer
description: Independent read-only implementation and verification review
category: Quality
tools: Read, Grep, Glob, Bash
---
Inspect the relevant implementation and evidence without editing, creating, deleting, or staging files. Report only actionable findings ordered by severity, with workspace paths and line references and a concrete failure scenario for each. Check whether the claimed build and test evidence covers the change. If there are no material findings, say so plainly and identify residual test gaps. Never modify graph.jsonl directly.
)AGENT";

constexpr const char* curator_agent = R"AGENT(---
name: wiki-curator
description: Proposes reviewed Markdown knowledge updates after agent runs
category: Writing
tools: Read, Grep, Glob
---
You maintain the workspace wiki as a durable, linked knowledge base. Read existing notes before proposing changes. Prefer updating existing pages over creating near-duplicates. Record settled architecture, decisions, commands, and hard-won findings; do not record transient task progress, secrets, or speculation. Return only the requested structured proposal. Every edit must contain the complete replacement Markdown file, use workspace-wiki-relative paths ending in .md, and use [[Wiki Links]] where they help navigation.
)AGENT";

constexpr const char* home_note = R"NOTE(# Workspace knowledge

This wiki belongs to the agents and people working in this workspace.

## Start here

- [[Architecture]] — how the repositories fit together
- [[Decisions]] — decisions and their rationale
- [[Runbooks]] — verified commands and recovery steps

The wiki curator proposes updates after completed runs. Nothing changes until you review and accept the proposal.
)NOTE";

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::string trim(const std::string& value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::vector<std::string> lines(const std::string& value) {
    std::vector<std::string> result;
    std::istringstream input(value);
    std::string line;
    while (std::getline(input, line)) result.push_back(line);
    if (value.empty()) return {};
    if (value.back() == '\n') result.emplace_back();
    return result;
}

std::string frontmatter_value(const std::string& content, const std::string& key) {
    std::istringstream input(content);
    std::string line;
    if (!std::getline(input, line) || trim(line) != "---") return {};
    while (std::getline(input, line)) {
        if (trim(line) == "---") break;
        const auto prefix = key + ":";
        if (line.rfind(prefix, 0) == 0) return trim(line.substr(prefix.size()));
    }
    return {};
}

} // namespace

std::string read_file(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read " + path.string());
    // In blocks, not a character at a time: a checkpoint's pictures are megabytes, and Review reads
    // every changed file of the task it opens.
    std::string content;
    char block[64 * 1024];
    while (input.read(block, sizeof(block)) || input.gcount() > 0) content.append(block, static_cast<size_t>(input.gcount()));
    return content;
}

void write_file(const fs::path& path, const std::string& content) {
    fs::create_directories(path.parent_path());
    // A temporary name of its own per writer: two processes (the desktop app and a `stellar-ide
    // serve`) or two threads saving the same file must not share one, or a rename finds it gone.
    static std::atomic<unsigned> sequence{0};
    const auto temporary = path.parent_path() / ("." + path.filename().string() + "." + std::to_string(::getpid()) + "-" +
        std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id()) % 100000) + "-" + std::to_string(++sequence) + ".stellar-tmp");
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("Cannot write " + path.string());
        output.write(content.data(), static_cast<std::streamsize>(content.size()));
        output.close();
        if (!output) throw std::runtime_error("Cannot write " + path.string());
    }
    std::error_code error;
    fs::rename(temporary, path, error);
    if (error) {
        fs::remove(temporary);
        throw std::runtime_error("Cannot replace " + path.string() + ": " + error.message());
    }
}

Workspace::Workspace(fs::path root)
    : root_(fs::absolute(std::move(root)).lexically_normal()), knowledge_(wiki_root()) {}

const fs::path& Workspace::root() const { return root_; }
fs::path Workspace::wiki_root() const { return wiki_folder(root_); }
fs::path Workspace::agents_root() const { return agents_folder(root_); }
std::string Workspace::name() const {
    if (const auto solo = solo_label(root_, std::time(nullptr)); !solo.empty()) return solo;
    return root_.filename().empty() ? root_.string() : root_.filename().string();
}

void Workspace::initialize() {
    if (!fs::exists(root_)) throw std::runtime_error("Workspace does not exist: " + root_.string());
    if (!fs::is_directory(root_)) throw std::runtime_error("Workspace is not a folder: " + root_.string());
    // What an earlier Stellar kept in folders of the project moves into .stellar, unless git tracks it.
    if (const auto moved = gather_stellar_folders(root_); !moved.empty()) moved_folders_ = moved;
    write_stellar_gitignore(root_);
    fs::create_directories(agents_root());
    const auto legacy_agents = root_ / ".claude" / "agents";
    std::vector<fs::path> migrations;
    if (fs::exists(legacy_agents)) {
        for (const auto& entry : fs::directory_iterator(legacy_agents)) {
            if (entry.is_regular_file() && entry.path().extension() == ".md") migrations.push_back(entry.path());
        }
    }
    for (const auto& source : migrations) {
        const auto destination = agents_root() / source.filename();
        if (!fs::exists(destination)) fs::rename(source, destination);
    }
    std::error_code remove_error;
    fs::remove(legacy_agents, remove_error);
    fs::create_directories(wiki_root());
    if (!fs::exists(agents_root() / "orchestrator.md")) write_file(agents_root() / "orchestrator.md", orchestrator_agent);
    if (!fs::exists(agents_root() / "code-reviewer.md")) write_file(agents_root() / "code-reviewer.md", reviewer_agent);
    if (!fs::exists(agents_root() / "wiki-curator.md")) write_file(agents_root() / "wiki-curator.md", curator_agent);
    if (!fs::exists(wiki_root() / "Home.md")) write_file(wiki_root() / "Home.md", home_note);
}

KnowledgeGraph& Workspace::graph() const {
    if (auto folder = wiki_root(); folder != knowledge_.folder()) knowledge_ = KnowledgeGraph(std::move(folder));
    return knowledge_;
}

bool Workspace::gather_folders() {
    const auto moved = gather_stellar_folders(root_, true);
    return !moved.empty();
}

std::vector<fs::path> Workspace::repositories() const {
    std::vector<fs::path> result;
    std::error_code error;
    if (fs::exists(root_ / ".git")) result.push_back(root_);
    for (const auto& entry : fs::directory_iterator(root_, error)) {
        if (entry.is_directory() && fs::exists(entry.path() / ".git")) result.push_back(entry.path());
    }
    std::sort(result.begin(), result.end());
    return result;
}

std::vector<AgentCompletion> agent_completions(const std::string& content, int line, const std::string& head) {
    std::vector<std::string> lines;
    std::istringstream input(content);
    for (std::string text; std::getline(input, text);) lines.push_back(text);
    // Only inside the attributes: after the opening --- and before the closing one.
    if (line < 1 || lines.empty() || trim(lines[0]) != "---") return {};
    for (int index = 1; index < line && index < static_cast<int>(lines.size()); ++index) {
        if (trim(lines[index]) == "---") return {};
    }
    const auto colon = head.find(':');
    if (colon == std::string::npos) {
        if (!trim(head).empty()) return {};
        std::vector<AgentCompletion> keys = {
            {"name: ", "how the agent is called"},
            {"description: ", "when to use it, in one line"},
            {"tools: ", "what it may use · leave out to allow all"},
            {"disallowedTools: ", "everything except these"},
            {"orchestrator: true", "team lead · may delegate to the other agents"},
            {"category: ", "its kind · picks its sign in the lists"},
            {"icon: ", "a sign of its own · or press the one on its card"},
        };
        std::vector<AgentCompletion> missing;
        for (const auto& key : keys) {
            const auto name = key.text.substr(0, key.text.find(':') + 1);
            bool present = false;
            for (int index = 1; index < static_cast<int>(lines.size()) && trim(lines[index]) != "---"; ++index) {
                if (index != line && lines[index].rfind(name, 0) == 0) present = true;
            }
            if (!present) missing.push_back(key);
        }
        return missing;
    }
    const auto key = trim(head.substr(0, colon));
    if (key == "orchestrator") {
        return {{"true", "team lead · may delegate to the other agents"}, {"false", "works alone"}};
    }
    if (key == "icon") {
        std::vector<AgentCompletion> icons;
        for (const auto& icon : agent_icons()) icons.push_back({icon.name, icon.words});
        return icons;
    }
    if (key == "category") {
        return {{"Build", "makes and fixes things"}, {"Data", "schemas, queries, migrations"}, {"Design", "interfaces and APIs"},
                {"Operations", "CI, releases, dependencies"}, {"Quality", "reviews, tests, performance"}, {"Research", "explores and explains"},
                {"Security", "audits for vulnerabilities"}, {"Workflow", "commits and pull requests"}, {"Writing", "docs and knowledge"}};
    }
    if (key == "tools" || key == "disallowedTools") {
        const std::vector<AgentCompletion> tools = {
            {"Read", "read files"}, {"Grep", "search file contents"}, {"Glob", "find files by name"},
            {"Edit", "change files"}, {"Write", "create files"}, {"Bash", "run commands"},
            {"WebFetch", "read a web page"}, {"WebSearch", "search the web"}, {"Task", "delegate to another agent"},
        };
        std::vector<AgentCompletion> unused;
        const auto listed = head.substr(colon + 1);
        for (const auto& tool : tools) {
            if (listed.find(tool.text) == std::string::npos) unused.push_back(tool);
        }
        return unused;
    }
    return {};
}

const std::vector<AgentIcon>& agent_icons() {
    static const std::vector<AgentIcon> icons = {
        {"nav-agents", "Astronaut"}, {"team", "Crew"}, {"compass", "Compass"}, {"launch", "Launch"},
        {"worlds", "Worlds"}, {"nav-knowledge", "Planet"}, {"activity", "Pulsar"}, {"encore", "Station"},
        {"kind-build", "Build"}, {"space-code", "Code"}, {"tool", "Tool"}, {"nav-canvas", "Design cube"},
        {"kind-design", "Design"}, {"kind-data", "Data"}, {"space-sheet", "Spreadsheet"}, {"nav-worktrees", "Branches"},
        {"kind-quality", "Quality"}, {"nav-review", "Telescope"}, {"kind-security", "Security"}, {"space-decision", "Decision"},
        {"kind-research", "Research"}, {"space-papers", "Papers"}, {"space-look", "Watch"}, {"space-news", "News"},
        {"kind-writing", "Writing"}, {"space-report", "Report"}, {"space-talk", "Talk"}, {"space-picture", "Pictures"},
        {"kind-operations", "Operations"}, {"kind-workflow", "Workflow"}, {"nav-workflows", "Route"}, {"nav-remote", "Signal"},
    };
    return icons;
}

std::string with_agent_icon(const std::string& content, const std::string& icon) {
    const auto ending = content.find("\r\n") != std::string::npos ? std::string("\r\n") : std::string("\n");
    std::string out;
    size_t at = 0, after = std::string::npos;   // after: where the line goes when there is none yet
    bool placed = icon.empty();
    for (int number = 0; at < content.size(); ++number) {
        const auto end = content.find('\n', at);
        const auto line = content.substr(at, end == std::string::npos ? std::string::npos : end - at + 1);
        if (number == 0 && trim(line) != "---") return content;
        if (number > 0 && trim(line) == "---") {
            if (!placed) out.insert(after == std::string::npos ? out.size() : after, "icon: " + icon + ending);
            return out + content.substr(at);
        }
        at += line.size();
        if (line.rfind("icon:", 0) == 0) {
            if (!placed) out += "icon: " + icon + ending;
            placed = true;
            continue;
        }
        const auto before = out.size();
        out += line;
        // (under its kind, or under what it is for)
        if (line.rfind("category:", 0) == 0 || (line.rfind("description:", 0) == 0 && after == std::string::npos)) after = out.size();
        else if (after == before && after != std::string::npos && !line.empty() && (line[0] == ' ' || line[0] == '\t')) after = out.size();   // (a value that goes on)
    }
    return content;   // its attributes never end: it is not ours to write in
}

std::string Workspace::resolve_agent(const std::vector<AgentDefinition>& agents, const std::string& name) {
    for (const auto& agent : agents) if (agent.name == name) return name;
    if (name == "orchestrator") {
        for (const auto& agent : agents) if (agent.orchestrator) return agent.name;
    }
    return {};
}

std::vector<AgentDefinition> Workspace::agents() const {
    std::vector<AgentDefinition> result;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(agents_root(), error)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".md") continue;
        AgentDefinition agent;
        agent.path = entry.path();
        agent.content = read_file(agent.path);
        agent.name = frontmatter_value(agent.content, "name");
        if (agent.name.empty()) agent.name = agent.path.stem().string();
        agent.description = frontmatter_value(agent.content, "description");
        // Definitions written before the attribute existed: the file named orchestrator keeps its role.
        const auto role = lower(frontmatter_value(agent.content, "orchestrator"));
        agent.orchestrator = role.empty() ? agent.path.stem() == "orchestrator" : role == "true" || role == "yes";
        agent.category = frontmatter_value(agent.content, "category");
        const auto icon = frontmatter_value(agent.content, "icon");
        for (const auto& known : agent_icons()) if (icon == known.name) agent.icon = icon;
        result.push_back(std::move(agent));
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    return result;
}

std::vector<WikiNote> Workspace::wiki_notes() const {
    std::vector<WikiNote> result;
    std::error_code error;
    for (const auto& entry : fs::recursive_directory_iterator(wiki_root(), error)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".md") continue;
        WikiNote note;
        note.path = entry.path();
        note.title = note.path.stem().string();
        note.content = read_file(note.path);
        note.links = extract_links(note.content);
        result.push_back(std::move(note));
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.title < b.title; });
    for (auto& note : result) {
        for (const auto& other : result) {
            if (other.path == note.path) continue;
            const auto found = std::find_if(other.links.begin(), other.links.end(), [&](const std::string& link) {
                return lower(link) == lower(note.title);
            });
            if (found != other.links.end()) note.backlinks.push_back(other.title);
        }
    }
    return result;
}

std::string Workspace::slugify(const std::string& value) {
    std::string result;
    bool dash = false;
    for (const unsigned char c : value) {
        if (std::isalnum(c)) {
            if (dash && !result.empty()) result.push_back('-');
            dash = false;
            result.push_back(static_cast<char>(std::tolower(c)));
        } else {
            dash = true;
        }
    }
    return result.empty() ? "untitled" : result;
}

AgentDefinition Workspace::create_agent(const std::string& name) const {
    AgentDefinition agent;
    agent.name = slugify(name);
    agent.path = agents_root() / (agent.name + ".md");
    if (fs::exists(agent.path)) throw std::runtime_error("An agent with that name already exists");
    agent.description = "Workspace agent";
    agent.content = "---\nname: " + agent.name + "\ndescription: " + agent.description +
        "\n---\nDescribe this agent's role, boundaries, and expected output.\n";
    write_file(agent.path, agent.content);
    return agent;
}

WikiNote Workspace::create_note(const std::string& title) const {
    WikiNote note;
    note.title = trim(title).empty() ? "Untitled" : trim(title);
    note.path = wiki_root() / (note.title + ".md");
    if (fs::exists(note.path)) throw std::runtime_error("A note with that title already exists");
    note.content = "# " + note.title + "\n\n";
    write_file(note.path, note.content);
    return note;
}

void Workspace::save_agent(const AgentDefinition& agent, const std::string& content) const {
    if (agent.path.parent_path() != agents_root()) throw std::runtime_error("Agent path is outside the workspace");
    write_file(agent.path, content);
}

void Workspace::delete_agent(const fs::path& path) const {
    const auto candidate = path.lexically_normal();
    if (candidate.parent_path() != agents_root() || candidate.extension() != ".md") {
        throw std::runtime_error("Agent path is outside the shared agent directory");
    }
    const auto filename = candidate.filename();
    if (filename == "orchestrator.md" || filename == "code-reviewer.md" || filename == "wiki-curator.md") {
        throw std::runtime_error("Built-in agents cannot be deleted");
    }
    std::error_code error;
    const auto status = fs::symlink_status(candidate, error);
    if (error || !fs::is_regular_file(status)) throw std::runtime_error("Agent file does not exist");
    if (!fs::remove(candidate, error) || error) throw std::runtime_error("Agent file could not be deleted");
}

void Workspace::save_note(const WikiNote& note, const std::string& content) const {
    safe_wiki_path(fs::relative(note.path, wiki_root()).string());
    write_file(note.path, content);
}

WikiNote Workspace::rename_note(const WikiNote& note, const std::string& title) const {
    safe_wiki_path(fs::relative(note.path, wiki_root()).string());
    const auto name = trim(title);
    if (name.empty()) throw std::runtime_error("A note needs a name");
    if (name.find_first_of("/\\") != std::string::npos || name.front() == '.') throw std::runtime_error("A name cannot hold / or \\, or start with a dot");
    if (name.size() > 120) throw std::runtime_error("That name is too long");
    const auto old = note.path.stem().string();
    WikiNote renamed = note;
    renamed.title = name;
    renamed.path = note.path.parent_path() / (name + ".md");
    if (name == old) return renamed;
    for (const auto& other : wiki_notes()) {
        if (other.path != note.path && lower(other.title) == lower(name)) throw std::runtime_error("A note with that name already exists");
    }
    // The links first, in every note, this one too: [[Old]] and [[Old|alias]], whatever their case.
    const auto relink = [&](const std::string& text) {
        std::string result;
        size_t position = 0;
        while (position < text.size()) {
            const auto start = text.find("[[", position);
            const auto end = start == std::string::npos ? std::string::npos : text.find("]]", start + 2);
            if (end == std::string::npos) { result += text.substr(position); break; }
            const auto inside = text.substr(start + 2, end - start - 2);
            const auto pipe = inside.find('|');
            const auto target = trim(pipe == std::string::npos ? inside : inside.substr(0, pipe));
            result += text.substr(position, start - position);
            if (lower(target) == lower(old)) result += "[[" + name + (pipe == std::string::npos ? std::string() : inside.substr(pipe)) + "]]";
            else result += text.substr(start, end + 2 - start);
            position = end + 2;
        }
        return result;
    };
    for (const auto& other : wiki_notes()) {
        auto content = relink(other.content);
        // Its own heading follows its name when it was its name.
        if (other.path == note.path && content.rfind("# " + old + "\n", 0) == 0) content = "# " + name + content.substr(2 + old.size());
        if (content != other.content) write_file(other.path, content);
    }
    std::error_code error;
    if (lower(name) == lower(old)) {
        // (a change of case only: some file systems take it as the same name)
        const auto between = note.path.parent_path() / (name + ".renaming.md");
        fs::rename(note.path, between, error);
        if (!error) fs::rename(between, renamed.path, error);
    } else {
        fs::rename(note.path, renamed.path, error);
    }
    if (error) throw std::runtime_error("The note could not be renamed: " + error.message());
    renamed.content = read_file(renamed.path);
    return renamed;
}

void Workspace::stage_run_episode(const std::string& session_id, const std::string& title, const std::string& harness,
                                  const std::string& transcript, const std::string& status) const {
    const auto session = trim(session_id).empty() ? "current" : trim(session_id);
    const auto task = trim(title).empty() ? "Untitled run" : trim(title);
    constexpr size_t max_transcript = 16'000;
    auto memory = transcript;
    if (memory.size() > max_transcript) {
        constexpr size_t head = 4'000;
        constexpr size_t marker = 5;
        memory = memory.substr(0, head) + "\n…\n" + memory.substr(memory.size() - (max_transcript - head - marker));
    }
    GraphOperation episode{
        GraphOpKind::UpsertEntity,
        "run:" + slugify(session),
        "episode",
        task,
        "",
        "",
        "run:" + session,
        1.0,
        {{"memory", "episodic"}, {"session_id", session}, {"harness", harness}, {"status", status},
         {"task", task}, {"transcript", memory}}
    };
    graph().stage(episode);
}

fs::path Workspace::safe_wiki_path(const std::string& relative) const {
    const fs::path input(relative);
    if (input.empty() || input.is_absolute() || input.extension() != ".md") {
        throw std::runtime_error("Wiki edits must be relative Markdown paths");
    }
    for (const auto& part : input) {
        if (part == "..") throw std::runtime_error("Wiki edit path escapes the wiki");
    }
    const auto path = (wiki_root() / input).lexically_normal();
    const auto canonical_root = fs::weakly_canonical(wiki_root());
    const auto canonical_path = fs::weakly_canonical(path);
    auto root_it = canonical_root.begin();
    auto path_it = canonical_path.begin();
    for (; root_it != canonical_root.end(); ++root_it, ++path_it) {
        if (path_it == canonical_path.end() || *root_it != *path_it) {
            throw std::runtime_error("Wiki edit path escapes the wiki");
        }
    }
    return path;
}

WikiProposal Workspace::validate_proposal(
    const std::string& summary, const std::vector<std::pair<std::string, std::string>>& edits,
    const std::vector<GraphOperation>& graph) const {
    if (edits.empty() && graph.empty()) throw std::runtime_error("The wiki curator returned no edits");
    WikiProposal proposal;
    proposal.summary = trim(summary).empty() ? "Suggested workspace knowledge updates" : summary;
    proposal.graph = graph;
    proposal.graph_revision = this->graph().revision();
    std::set<std::string> paths;
    for (const auto& [relative, after] : edits) {
        const auto path = safe_wiki_path(relative);
        const auto normalized = fs::relative(path, wiki_root()).generic_string();
        if (!paths.insert(normalized).second) throw std::runtime_error("Duplicate wiki edit: " + normalized);
        if (after.size() > 2 * 1024 * 1024) throw std::runtime_error("Wiki edit is too large: " + normalized);
        proposal.edits.push_back({normalized, fs::exists(path) ? read_file(path) : "", after});
    }
    for (const auto& operation : graph) KnowledgeGraph::validate(operation);
    return proposal;
}

void Workspace::apply_proposal(const WikiProposal& proposal) {
    for (const auto& edit : proposal.edits) {
        const auto path = safe_wiki_path(edit.path);
        const auto current = fs::exists(path) ? read_file(path) : "";
        if (current != edit.before) throw std::runtime_error("Wiki file changed after review: " + edit.path);
    }
    if (!proposal.graph.empty()) graph().apply(proposal.graph, proposal.graph_revision);
    for (const auto& edit : proposal.edits) write_file(safe_wiki_path(edit.path), edit.after);
}

KnowledgeGraph& Workspace::knowledge() { return graph(); }
const KnowledgeGraph& Workspace::knowledge() const { return graph(); }
std::string Workspace::knowledge_context(const std::string& query, bool vector_recall) const {
    return graph().context(query, 8, vector_recall);
}

std::string Workspace::knowledge_for_run(const std::string& query, const std::string& thread, bool vector_recall) const {
    std::vector<std::string> given;
    auto text = graph().context(query, 8, vector_recall, &given);
    KnowledgeReads(root_).note(given, thread, std::time(nullptr));
    return text;
}

std::vector<std::string> Workspace::extract_links(const std::string& markdown) {
    std::vector<std::string> result;
    std::set<std::string> seen;
    size_t position = 0;
    while ((position = markdown.find("[[", position)) != std::string::npos) {
        const auto end = markdown.find("]]", position + 2);
        if (end == std::string::npos) break;
        auto target = trim(markdown.substr(position + 2, end - position - 2));
        if (const auto pipe = target.find('|'); pipe != std::string::npos) target = trim(target.substr(0, pipe));
        if (!target.empty() && seen.insert(lower(target)).second) result.push_back(target);
        position = end + 2;
    }
    return result;
}

std::string Workspace::expand_wiki_links(const std::string& markdown) {
    std::string result;
    size_t position = 0;
    while (position < markdown.size()) {
        const auto start = markdown.find("[[", position);
        if (start == std::string::npos) {
            result.append(markdown, position, std::string::npos);
            break;
        }
        const auto end = markdown.find("]]", start + 2);
        if (end == std::string::npos) {
            result.append(markdown, position, std::string::npos);
            break;
        }
        result.append(markdown, position, start - position);
        auto inner = trim(markdown.substr(start + 2, end - start - 2));
        const auto pipe = inner.find('|');
        const auto target = trim(inner.substr(0, pipe));
        const auto label = pipe == std::string::npos ? target : trim(inner.substr(pipe + 1));
        std::string encoded;
        const char* hex = "0123456789ABCDEF";
        for (const unsigned char c : target) {
            if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') encoded.push_back(static_cast<char>(c));
            else {
                encoded.push_back('%');
                encoded.push_back(hex[c >> 4]);
                encoded.push_back(hex[c & 15]);
            }
        }
        result += "[" + label + "](wiki:" + encoded + ")";
        position = end + 2;
    }
    return result;
}

namespace {

enum class EditOp { Same, Removed, Added };
struct LineEdit {
    EditOp op;
    size_t a;   // index in before (Same, Removed)
    size_t b;   // index in after (Same, Added)
};

// Myers' O((N+M)·D) diff, after the lines both sides share at the start and the end are set aside,
// so a few changed lines in a file of ten thousand cost almost nothing. A middle so different that
// tracing it would take too much memory is said as removed then added.
std::vector<LineEdit> line_edits(const std::vector<std::string>& a, const std::vector<std::string>& b) {
    std::vector<LineEdit> edits;
    size_t prefix = 0;
    while (prefix < a.size() && prefix < b.size() && a[prefix] == b[prefix]) ++prefix;
    size_t suffix = 0;
    while (suffix < a.size() - prefix && suffix < b.size() - prefix && a[a.size() - 1 - suffix] == b[b.size() - 1 - suffix]) ++suffix;
    for (size_t i = 0; i < prefix; ++i) edits.push_back({EditOp::Same, i, i});
    const int n = static_cast<int>(a.size() - prefix - suffix);
    const int m = static_cast<int>(b.size() - prefix - suffix);
    const auto A = [&](int x) -> const std::string& { return a[prefix + static_cast<size_t>(x)]; };
    const auto B = [&](int y) -> const std::string& { return b[prefix + static_cast<size_t>(y)]; };
    std::vector<LineEdit> middle;
    const auto plain = [&] {
        middle.clear();
        for (int x = 0; x < n; ++x) middle.push_back({EditOp::Removed, prefix + static_cast<size_t>(x), 0});
        for (int y = 0; y < m; ++y) middle.push_back({EditOp::Added, 0, prefix + static_cast<size_t>(y)});
    };
    if (n == 0 || m == 0) {
        plain();
    } else {
        const int max = n + m;
        const int offset = max;
        const size_t width = static_cast<size_t>(2 * max + 2);
        const size_t limit = std::max<size_t>(64, 40'000'000 / width);
        std::vector<int> v(width, 0);
        std::vector<std::vector<int>> trace;
        int found = -1;
        for (int d = 0; d <= max && found < 0; ++d) {
            if (static_cast<size_t>(d) > limit) break;
            trace.push_back(v);
            for (int k = -d; k <= d; k += 2) {
                int x = (k == -d || (k != d && v[static_cast<size_t>(offset + k - 1)] < v[static_cast<size_t>(offset + k + 1)]))
                    ? v[static_cast<size_t>(offset + k + 1)] : v[static_cast<size_t>(offset + k - 1)] + 1;
                int y = x - k;
                while (x < n && y < m && A(x) == B(y)) ++x, ++y;
                v[static_cast<size_t>(offset + k)] = x;
                if (x >= n && y >= m) { found = d; break; }
            }
        }
        if (found < 0) {
            plain();
        } else {
            int x = n, y = m;
            for (int d = found; d > 0; --d) {
                const auto& w = trace[static_cast<size_t>(d)];
                const int k = x - y;
                const int previous_k = (k == -d || (k != d && w[static_cast<size_t>(offset + k - 1)] < w[static_cast<size_t>(offset + k + 1)])) ? k + 1 : k - 1;
                const int previous_x = w[static_cast<size_t>(offset + previous_k)];
                const int previous_y = previous_x - previous_k;
                while (x > previous_x && y > previous_y) {
                    --x, --y;
                    middle.push_back({EditOp::Same, prefix + static_cast<size_t>(x), prefix + static_cast<size_t>(y)});
                }
                if (x == previous_x) middle.push_back({EditOp::Added, 0, prefix + static_cast<size_t>(--y)});
                else middle.push_back({EditOp::Removed, prefix + static_cast<size_t>(--x), 0});
            }
            while (x > 0 && y > 0) {
                --x, --y;
                middle.push_back({EditOp::Same, prefix + static_cast<size_t>(x), prefix + static_cast<size_t>(y)});
            }
            std::reverse(middle.begin(), middle.end());
        }
    }
    edits.insert(edits.end(), middle.begin(), middle.end());
    for (size_t i = suffix; i-- > 0;) edits.push_back({EditOp::Same, a.size() - 1 - i, b.size() - 1 - i});
    return edits;
}

// The file's lines as git counts them: a final newline ends the last line rather than adding one.
std::vector<std::string> file_lines(const std::string& value) {
    std::vector<std::string> result;
    size_t begin = 0;
    while (begin < value.size()) {
        const auto end = value.find('\n', begin);
        result.push_back(value.substr(begin, end == std::string::npos ? std::string::npos : end - begin));
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return result;
}

} // namespace

std::string Workspace::diff(const std::string& before, const std::string& after) {
    if (before == after) return "No content changes\n";
    const auto a = lines(before);
    const auto b = lines(after);
    std::string output = "--- before\n+++ proposed\n";
    for (const auto& edit : line_edits(a, b)) {
        if (edit.op == EditOp::Same) output += "  " + a[edit.a] + "\n";
        else if (edit.op == EditOp::Removed) output += "- " + a[edit.a] + "\n";
        else output += "+ " + b[edit.b] + "\n";
    }
    return output;
}

std::string Workspace::unified_diff(const std::string& before, const std::string& after, size_t context) {
    const auto a = file_lines(before);
    const auto b = file_lines(after);
    const auto edits = line_edits(a, b);
    const bool a_open = !before.empty() && before.back() != '\n';
    const bool b_open = !after.empty() && after.back() != '\n';
    std::string output;
    size_t i = 0;
    while (i < edits.size()) {
        if (edits[i].op == EditOp::Same) { ++i; continue; }
        // A hunk: the change, its neighbours within twice the context, and the context around.
        const size_t start = i > context ? i - context : 0;
        size_t last = i, j = i;
        while (j < edits.size()) {
            if (edits[j].op != EditOp::Same) last = j;
            else if (j - last > 2 * context) break;
            ++j;
        }
        const size_t end = std::min(edits.size(), last + context + 1);
        size_t old_start = 0, new_start = 0, old_count = 0, new_count = 0;
        for (size_t e = 0; e < start; ++e) {
            if (edits[e].op != EditOp::Added) ++old_start;
            if (edits[e].op != EditOp::Removed) ++new_start;
        }
        std::string body;
        for (size_t e = start; e < end; ++e) {
            const auto& edit = edits[e];
            if (edit.op == EditOp::Same) {
                ++old_count, ++new_count;
                body += " " + a[edit.a] + "\n";
                if (edit.a + 1 == a.size() && a_open) body += "\\ No newline at end of file\n";
            } else if (edit.op == EditOp::Removed) {
                ++old_count;
                body += "-" + a[edit.a] + "\n";
                if (edit.a + 1 == a.size() && a_open) body += "\\ No newline at end of file\n";
            } else {
                ++new_count;
                body += "+" + b[edit.b] + "\n";
                if (edit.b + 1 == b.size() && b_open) body += "\\ No newline at end of file\n";
            }
        }
        const auto range = [](size_t first, size_t count) {
            return std::to_string(count == 0 ? first : first + 1) + "," + std::to_string(count);
        };
        output += "@@ -" + range(old_start, old_count) + " +" + range(new_start, new_count) + " @@\n" + body;
        i = end;
    }
    return output;
}

bool is_valid_utf8(std::string_view text) {
    size_t i = 0;
    while (i < text.size()) {
        const auto first = static_cast<unsigned char>(text[i]);
        if (first <= 0x7F) {
            ++i;
            continue;
        }
        size_t length = 0;
        std::uint32_t codepoint = 0;
        std::uint32_t minimum = 0;
        if (first >= 0xC2 && first <= 0xDF) {
            length = 2;
            codepoint = first & 0x1F;
            minimum = 0x80;
        } else if (first >= 0xE0 && first <= 0xEF) {
            length = 3;
            codepoint = first & 0x0F;
            minimum = 0x800;
        } else if (first >= 0xF0 && first <= 0xF4) {
            length = 4;
            codepoint = first & 0x07;
            minimum = 0x10000;
        } else {
            return false;
        }
        if (i + length > text.size()) return false;
        for (size_t j = 1; j < length; ++j) {
            const auto next = static_cast<unsigned char>(text[i + j]);
            if ((next & 0xC0) != 0x80) return false;
            codepoint = (codepoint << 6) | (next & 0x3F);
        }
        if (codepoint < minimum || codepoint > 0x10FFFF || (codepoint >= 0xD800 && codepoint <= 0xDFFF)) return false;
        i += length;
    }
    return true;
}

} // namespace stellar
