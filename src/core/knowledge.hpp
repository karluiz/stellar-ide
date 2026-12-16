#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace stellar {

enum class GraphOpKind {
    UpsertEntity,
    Relate,
};

struct GraphOperation {
    GraphOpKind kind = GraphOpKind::UpsertEntity;
    std::string id;
    std::string entity_type;
    std::string name;
    std::string source_id;
    std::string target_id;
    std::string source;
    double confidence = 1.0;
    std::map<std::string, std::string> properties;
};

// When a record was accepted, in Unix seconds; 0 for the ones kept before dates were written down.
std::int64_t knowledge_date(const GraphOperation& record);
// A record another one took the place of: it is kept, but no agent is told it any more.
bool knowledge_superseded(const GraphOperation& record);
// A disagreement nobody has settled: two accepted records that cannot both hold.
bool knowledge_conflict(const GraphOperation& relation);
// Bookkeeping Stellar writes into a record's properties, which says nothing to an agent.
bool knowledge_bookkeeping(const std::string& property);

// The accepted records as whoever writes new ones reads them: an id, a kind and a name to a line,
// with the reason; what is superseded and the remembered runs left out. At most `limit` bytes.
std::string knowledge_digest(const std::vector<GraphOperation>& entities, size_t limit = 14000);
// What to say about a new record so it finds its place, and how to report two that disagree.
extern const char* const kKnowledgeRules;

struct KnowledgeStats {
    size_t entities = 0;
    size_t relations = 0;
    size_t staged = 0;
    size_t episodes = 0;
};

class KnowledgeGraph {
public:
    explicit KnowledgeGraph(std::filesystem::path wiki_root);

    std::string revision() const;
    std::filesystem::path folder() const { return graph_path_.parent_path(); }
    KnowledgeStats stats() const;
    std::vector<GraphOperation> entities() const;
    std::vector<GraphOperation> relations() const;
    std::vector<GraphOperation> staged() const;
    std::string context(const std::string& query, size_t limit = 8, bool vector_recall = true, std::vector<std::string>* given = nullptr) const;

    void stage(const GraphOperation& operation) const;
    void clear_staged();
    void apply(const std::vector<GraphOperation>& operations, const std::string& expected_revision);
    bool forget(const std::string& id);
    // Settles a disagreement: `keep` holds and the other is superseded, or with no `keep` both hold
    // and `why` says how. The staged writes are left alone.
    void settle(const std::string& relation, const std::string& keep, const std::string& why = {});
    // Takes a superseded record back.
    void restore(const std::string& id);

    static GraphOperation from_json(const std::string& text);
    static std::string to_json(const GraphOperation& operation, int indentation = -1);
    static void validate(const GraphOperation& operation);

private:
    std::filesystem::path graph_path_;
    std::filesystem::path staging_path_;
    std::vector<GraphOperation> entities_;
    std::vector<GraphOperation> relations_;

    void load();
    void save() const;
};

// Which runs were given each record: .stellar/knowledge-reads.json, on this computer only.
class KnowledgeReads {
public:
    struct Entry {
        int runs = 0;
        std::int64_t last_at = 0;
        std::vector<std::string> threads;   // the chats, the newest first, at most 6
    };
    KnowledgeReads() = default;
    explicit KnowledgeReads(std::filesystem::path workspace);
    void load();
    // A run was given these records. Never throws: a run does not wait for its bookkeeping.
    void note(const std::vector<std::string>& records, const std::string& thread, std::int64_t now);
    const Entry* find(const std::string& record) const;

private:
    std::filesystem::path path_;
    std::map<std::string, Entry> entries_;
};

} // namespace stellar
