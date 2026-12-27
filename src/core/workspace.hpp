#pragma once

#include "knowledge.hpp"

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace stellar {

// The definitions Stellar writes and keeps itself (Automata): "automata" is the forge, the talk in which an
// automaton is born, and "automaton" is who an automaton's own turns run as. They are parts of Automata, not
// agents to pick for a chat: no chat falls to them, and no menu of agents offers them.
inline bool built_in_agent(const std::string& name) { return name == "automata" || name == "automaton"; }

struct AgentDefinition {
    std::string name;
    std::string description;
    std::filesystem::path path;
    std::string content;
    // `orchestrator: true` in the frontmatter: this agent leads a team and may delegate to the others.
    bool orchestrator = false;
    // `category:` in the frontmatter (Build, Quality, Writing…): picks the agent's sign, ui/icons/kind-*.
    std::string category;
    // `icon:` in the frontmatter: one of agent_icons(), in place of the sign of its kind. "" when it names none.
    std::string icon;
};

// The signs an agent can wear: the name written in its definition (a file of ui/icons), and what it shows.
struct AgentIcon { const char *name, *words; };
const std::vector<AgentIcon>& agent_icons();
// The definition with that icon, its other lines as they were; "" takes the line out. A definition
// without attributes is returned as it is.
std::string with_agent_icon(const std::string& content, const std::string& icon);

struct AgentCompletion {
    std::string text;
    std::string detail;
};

// What to propose in an agent definition at `line` (0-based), where `head` is that line's text up
// to the word being typed. Empty outside the attributes between the two --- lines.
std::vector<AgentCompletion> agent_completions(const std::string& content, int line, const std::string& head);

struct WikiNote {
    std::string title;
    std::filesystem::path path;
    std::string content;
    std::vector<std::string> links;
    std::vector<std::string> backlinks;
};

struct WikiEdit {
    std::string path;
    std::string before;
    std::string after;
};

struct WikiProposal {
    std::string summary;
    std::vector<WikiEdit> edits;
    std::vector<GraphOperation> graph;
    std::string graph_revision;
};

class Workspace {
public:
    explicit Workspace(std::filesystem::path root);

    const std::filesystem::path& root() const;
    std::filesystem::path wiki_root() const;
    std::filesystem::path agents_root() const;
    std::string name() const;

    void initialize();
    // Moves the folders of an earlier Stellar into .stellar even when git tracks them (folders.hpp).
    bool gather_folders();
    // Those initialize() moved by itself.
    const std::vector<std::string>& moved_folders() const { return moved_folders_; }
    std::vector<std::filesystem::path> repositories() const;
    std::vector<AgentDefinition> agents() const;
    // The agent a workflow step names: itself if the workspace has it; "orchestrator" also names the
    // workspace's lead (the agent marked orchestrator), whatever it is called. Empty when neither.
    static std::string resolve_agent(const std::vector<AgentDefinition>& agents, const std::string& name);
    std::vector<WikiNote> wiki_notes() const;

    AgentDefinition create_agent(const std::string& name) const;
    WikiNote create_note(const std::string& title) const;
    void save_agent(const AgentDefinition& agent, const std::string& content) const;
    void delete_agent(const std::filesystem::path& path) const;
    void save_note(const WikiNote& note, const std::string& content) const;
    // Gives a note another name: its file, its own heading when that is its old name, and every
    // [[link]] to it in the wiki (an alias after | is kept). Returns the note under its new name.
    WikiNote rename_note(const WikiNote& note, const std::string& title) const;
    void stage_run_episode(const std::string& session_id, const std::string& title, const std::string& harness,
                           const std::string& transcript, const std::string& status) const;

    WikiProposal validate_proposal(const std::string& summary,
                                   const std::vector<std::pair<std::string, std::string>>& edits,
                                   const std::vector<GraphOperation>& graph = {}) const;
    void apply_proposal(const WikiProposal& proposal);
    KnowledgeGraph& knowledge();
    const KnowledgeGraph& knowledge() const;
    std::string knowledge_context(const std::string& query, bool vector_recall = true) const;
    // The same for a run about to start, which is noted as having been given what comes back.
    std::string knowledge_for_run(const std::string& query, const std::string& thread, bool vector_recall = true) const;

    static std::vector<std::string> extract_links(const std::string& markdown);
    static std::string expand_wiki_links(const std::string& markdown);
    static std::string diff(const std::string& before, const std::string& after);
    // Unified diff hunks ("@@ -a,b +c,d @@" and their lines), with `context` lines around each change.
    static std::string unified_diff(const std::string& before, const std::string& after, size_t context = 3);
    static std::string slugify(const std::string& value);

private:
    std::filesystem::path root_;
    // Read again when the wiki changes place: another window, or a run of the server, may have moved it.
    KnowledgeGraph& graph() const;
    mutable KnowledgeGraph knowledge_;
    std::vector<std::string> moved_folders_;
    std::filesystem::path safe_wiki_path(const std::string& relative) const;
};

std::string read_file(const std::filesystem::path& path);
void write_file(const std::filesystem::path& path, const std::string& content);
bool is_valid_utf8(std::string_view text);

} // namespace stellar
