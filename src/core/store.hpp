// The store: what a workspace knows, kept out of the project and out of git. One encrypted database per
// workspace under $XDG_DATA_HOME/stellar/stores (SQLCipher: the whole file is ciphertext), read and written
// through six verbs that are the same for a person, an automaton, the Captain and any harness: remember,
// recall, search, list, link, forget. Nothing in it is a file an agent opens.
//
// Who sees what. The person ("you") sees everything. Anyone else sees its own records and those whose scope
// is the workspace; a record whose scope is its author's own (a journal, goals) is not shown to another
// agent. "seen_by" is how far the person lets a record go beyond this machine: it starts at "only me" and
// only the person raises it.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

namespace stellar {

struct StoreRecord {
    std::string id;                    // given by the store: "<kind>-<12 hex>"
    std::string kind;                  // note, decision, journal, goal, alert, proposal, research, thread, seed…
    std::string title;
    std::string author = "you";        // "you", an automaton's name, "captain"
    std::string scope;                 // "workspace" or "own"; empty takes the kind's default
    std::string seen_by = "only me";   // only me, my machines, team, public
    std::string body;                  // Markdown, whole
    nlohmann::json fields = nlohmann::json::object();   // what is particular to its kind
    std::int64_t created_at = 0, changed_at = 0;
};

struct StoreLink {
    std::string from, to, why;
};

struct StoreQuery {
    std::string kind, author;          // empty: any
    std::int64_t since = 0;            // changed at or after
    int limit = 50;
};

// The person, as an author and as a viewer.
inline constexpr const char* kStorePerson = "you";

class Store {
public:
    // Where stores are kept, and the folder of one workspace's (its name and a hash of its path).
    static std::filesystem::path home();
    static std::filesystem::path folder_for(const std::filesystem::path& workspace_root);
    static std::filesystem::path dated_folder(const std::filesystem::path& canonical_root);   // <name>-<hash of the path>
    // The store of a workspace, made on first use, opened with the key of store_key().
    static Store open(const std::filesystem::path& workspace_root);

    // A database at a path with a key of 64 hex digits. Throws when the key is not the file's.
    Store(const std::filesystem::path& database, const std::string& key_hex);
    ~Store();
    Store(Store&&) noexcept;
    Store& operator=(Store&&) noexcept;

    // Writes a record and returns its id. With an id it changes that record (its author or the person only).
    std::string remember(StoreRecord record, const std::string& by = kStorePerson);
    // One record by its id, or by its exact title (the latest of that title).
    std::optional<StoreRecord> recall(const std::string& id_or_title, const std::string& viewer = kStorePerson) const;
    // Words across titles and bodies, best first.
    std::vector<StoreRecord> search(const std::string& words, const std::string& viewer = kStorePerson, int limit = 20, const std::string& kind = {}) const;
    // By kind, author or time, newest first.
    std::vector<StoreRecord> list(const StoreQuery& query = {}, const std::string& viewer = kStorePerson) const;
    // Joins two records the viewer can see; the same pair and reason twice is once.
    void link(const std::string& from, const std::string& to, const std::string& why = {}, const std::string& by = kStorePerson);
    std::vector<StoreLink> links(const std::string& id, const std::string& viewer = kStorePerson) const;
    // Takes a record away (its author or the person only). It can be brought back until it is purged.
    bool forget(const std::string& id, const std::string& by = kStorePerson);
    bool restore(const std::string& id);
    // Removes for good what was forgotten before a time (0: everything forgotten). Returns how many.
    int purge(std::int64_t forgotten_before = 0);

    size_t count() const;
    // How many records of each kind, the most first.
    std::vector<std::pair<std::string, size_t>> kinds() const;
    bool full_text() const;   // whether the search index is there (else search reads titles and bodies)

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// A workspace's store, opened when it is first needed: a folder that never keeps anything has no store. When
// it cannot be opened (no keyring and no key given) it stays closed and says why, and what would have used it
// keeps to its files in .stellar/, so nothing is lost and nothing is written in the clear where a store was.
class WorkspaceStore {
public:
    explicit WorkspaceStore(std::filesystem::path workspace_root);
    // The store. With create false, only when it is already there.
    Store* get(bool create);
    bool there() const;                 // whether its database exists on disk
    const std::string& trouble() const; // why it is closed, or nothing
    const std::filesystem::path& root() const;
    std::filesystem::path database() const;

private:
    std::filesystem::path root_;
    std::unique_ptr<Store> store_;
    std::string trouble_;
};

// One item of a list that is kept as records of one kind: its key (kept in fields.key) and the record.
struct StoreItem {
    std::string key;
    StoreRecord record;
};
// Makes the person's records of a kind equal to a list: what is new or changed is written, what is gone is
// forgotten. This is how a list that used to be one JSON file is kept (alerts, saved prompts).
void store_keep(Store& store, const std::string& kind, const std::vector<StoreItem>& items);
// The person's records of a kind, with the key of each, oldest first.
std::vector<StoreItem> store_kept(const Store& store, const std::string& kind);
// After a file has been read into the store it is kept beside itself as "<name>.imported": the backup.
void store_set_aside(const std::filesystem::path& file);

// The key of this person's stores, 64 hex digits: $STELLAR_STORE_KEY when set (tests, a container), else
// the one kept in the system keyring, made there on first use. Throws when there is neither: a store is
// never opened without a key, and the key is never written into a project or beside the database.
std::string store_key();
// A new random key.
std::string new_store_key();
// The scope a kind takes when none is given: an agent's own for what is its inner life, the workspace's otherwise.
std::string default_store_scope(const std::string& kind);
nlohmann::json to_json(const StoreRecord& record);

} // namespace stellar
