#include "store.hpp"

#include "solo.hpp"

#define SQLITE_HAS_CODEC 1
#include <sqlcipher/sqlite3.h>

#ifdef STELLAR_HAVE_LIBSECRET
#include <libsecret/secret.h>
#endif

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <functional>
#include <random>
#include <stdexcept>

namespace stellar {
namespace {

namespace fs = std::filesystem;

constexpr const char* kSeenBy[] = {"only me", "my machines", "team", "public"};

bool hex_key(const std::string& key) {
    return key.size() == 64 && std::all_of(key.begin(), key.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
}

std::string random_hex(size_t bytes) {
    std::string raw(bytes, '\0');
    std::ifstream source("/dev/urandom", std::ios::binary);
    if (!source.read(raw.data(), static_cast<std::streamsize>(bytes))) {
        // (no /dev/urandom: the system's generator)
        std::random_device device;
        for (auto& byte : raw) byte = static_cast<char>(device());
    }
    static const char digits[] = "0123456789abcdef";
    std::string out;
    for (unsigned char byte : raw) out += digits[byte >> 4], out += digits[byte & 15];
    return out;
}

// A statement that is finalized when it goes out of scope.
struct Statement {
    sqlite3_stmt* handle = nullptr;
    Statement(sqlite3* db, const std::string& sql) {
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &handle, nullptr) != SQLITE_OK) throw std::runtime_error(std::string("The store could not read a request: ") + sqlite3_errmsg(db));
    }
    ~Statement() { sqlite3_finalize(handle); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    void text(int at, const std::string& value) { sqlite3_bind_text(handle, at, value.c_str(), static_cast<int>(value.size()), SQLITE_TRANSIENT); }
    void number(int at, std::int64_t value) { sqlite3_bind_int64(handle, at, value); }
    bool step() {
        const int result = sqlite3_step(handle);
        if (result == SQLITE_ROW) return true;
        if (result == SQLITE_DONE) return false;
        throw std::runtime_error(std::string("The store could not be written: ") + sqlite3_errmsg(sqlite3_db_handle(handle)));
    }
    std::string column(int at) const {
        const auto* value = sqlite3_column_text(handle, at);
        return value ? std::string(reinterpret_cast<const char*>(value), static_cast<size_t>(sqlite3_column_bytes(handle, at))) : std::string();
    }
    std::int64_t integer(int at) const { return sqlite3_column_int64(handle, at); }
};

constexpr const char* kColumns = "r.id, r.kind, r.title, r.author, r.scope, r.seen_by, r.body, r.fields, r.created_at, r.changed_at";

StoreRecord read(const Statement& row) {
    StoreRecord record;
    record.id = row.column(0);
    record.kind = row.column(1);
    record.title = row.column(2);
    record.author = row.column(3);
    record.scope = row.column(4);
    record.seen_by = row.column(5);
    record.body = row.column(6);
    record.fields = nlohmann::json::parse(row.column(7), nullptr, false);
    if (!record.fields.is_object()) record.fields = nlohmann::json::object();
    record.created_at = row.integer(8);
    record.changed_at = row.integer(9);
    return record;
}

// What a viewer may see, as a condition on r: the person everything, anyone else its own and the workspace's.
std::string seen(const std::string& viewer) {
    return viewer == kStorePerson ? "1" : "(r.author = ?1 OR r.scope = 'workspace')";
}

} // namespace

struct Store::Impl {
    sqlite3* db = nullptr;
    bool fts = false;

    void run(const char* sql) const {
        char* message = nullptr;
        if (sqlite3_exec(db, sql, nullptr, nullptr, &message) != SQLITE_OK) {
            const std::string said = message ? message : "unknown";
            sqlite3_free(message);
            throw std::runtime_error("The store could not be prepared: " + said);
        }
    }
    bool allowed(const std::string& id, const std::string& by) const {
        Statement find(db, "SELECT author FROM records WHERE id = ?1 AND forgotten_at = 0");
        find.text(1, id);
        return find.step() && (by == kStorePerson || find.column(0) == by);
    }
    bool visible(const std::string& id, const std::string& viewer) const {
        Statement find(db, "SELECT 1 FROM records r WHERE r.id = ?2 AND r.forgotten_at = 0 AND " + seen(viewer));
        if (viewer != kStorePerson) find.text(1, viewer);
        find.text(2, id);
        return find.step();
    }
};

fs::path Store::home() {
    if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data) return fs::path(data) / "stellar" / "stores";
    const char* user = std::getenv("HOME");
    return fs::path(user && *user ? user : ".") / ".local" / "share" / "stellar" / "stores";
}

fs::path Store::folder_for(const fs::path& workspace_root) {
    std::error_code error;
    auto root = fs::weakly_canonical(workspace_root, error);
    if (error) root = fs::absolute(workspace_root);
    // Solo is one place to the person: the desk, and the folders of the time it opened one a day, keep to one store.
    if (auto solo = fs::weakly_canonical(solo_home(), error); !error && root.parent_path() == solo && (root.filename() == "desk" || root.filename().string().rfind("solo-", 0) == 0)) return home() / "solo";
    return dated_folder(root);
}

fs::path Store::dated_folder(const fs::path& root) {
    std::string name;
    for (unsigned char c : root.filename().string()) name += std::isalnum(c) ? static_cast<char>(std::tolower(c)) : '-';
    if (name.empty()) name = "workspace";
    // (two folders of the same name are two workspaces: FNV-1a of the whole path tells them apart)
    std::uint64_t hash = 1469598103934665603ull;
    for (unsigned char c : root.string()) hash = (hash ^ c) * 1099511628211ull;
    char tail[17];
    std::snprintf(tail, sizeof tail, "%016llx", static_cast<unsigned long long>(hash));
    return home() / (name + "-" + std::string(tail, 10));
}

Store Store::open(const fs::path& workspace_root) {
    return Store(folder_for(workspace_root) / "store.db", store_key());
}

Store::Store(const fs::path& database, const std::string& key_hex) : impl_(std::make_unique<Impl>()) {
    if (!hex_key(key_hex)) throw std::runtime_error("The store's key must be 64 hex digits");
    std::error_code error;
    fs::create_directories(database.parent_path(), error);
    // (the folder is this person's alone: the names of workspaces are not for other accounts either)
    fs::permissions(database.parent_path(), fs::perms::owner_all, fs::perm_options::replace, error);
    if (sqlite3_open(database.string().c_str(), &impl_->db) != SQLITE_OK) {
        const std::string said = impl_->db ? sqlite3_errmsg(impl_->db) : "out of memory";
        sqlite3_close(impl_->db);
        throw std::runtime_error("The store could not be opened: " + said);
    }
    try {
        // A raw key: the 32 bytes themselves, with no passphrase to stretch.
        // (a wrong key is an answer of ours, not lines of the library's on the terminal)
        sqlite3_exec(impl_->db, "PRAGMA cipher_log_level = NONE;", nullptr, nullptr, nullptr);
        impl_->run(("PRAGMA key = \"x'" + key_hex + "'\";").c_str());
        // The first read is where a wrong key shows: the file is not a database to it.
        if (sqlite3_exec(impl_->db, "SELECT count(*) FROM sqlite_master;", nullptr, nullptr, nullptr) != SQLITE_OK)
            throw std::runtime_error("The store could not be opened with this key");
        impl_->run("PRAGMA journal_mode = WAL; PRAGMA busy_timeout = 5000; PRAGMA foreign_keys = ON;");
        impl_->run(
            "CREATE TABLE IF NOT EXISTS records ("
            " id TEXT PRIMARY KEY, kind TEXT NOT NULL, title TEXT NOT NULL DEFAULT '', author TEXT NOT NULL,"
            " scope TEXT NOT NULL, seen_by TEXT NOT NULL DEFAULT 'only me', body TEXT NOT NULL DEFAULT '',"
            " fields TEXT NOT NULL DEFAULT '{}', created_at INTEGER NOT NULL, changed_at INTEGER NOT NULL,"
            " forgotten_at INTEGER NOT NULL DEFAULT 0);"
            "CREATE INDEX IF NOT EXISTS records_kind ON records(kind, changed_at);"
            "CREATE INDEX IF NOT EXISTS records_author ON records(author, changed_at);"
            "CREATE TABLE IF NOT EXISTS links ("
            " source TEXT NOT NULL REFERENCES records(id) ON DELETE CASCADE,"
            " target TEXT NOT NULL REFERENCES records(id) ON DELETE CASCADE,"
            " why TEXT NOT NULL DEFAULT '', created_at INTEGER NOT NULL, PRIMARY KEY (source, target, why));");
        // The search index, kept in step by the database itself. Without FTS5 search reads the records.
        char* message = nullptr;
        impl_->fts = sqlite3_exec(impl_->db,
            "CREATE VIRTUAL TABLE IF NOT EXISTS records_words USING fts5(title, body, content='records', content_rowid='rowid', tokenize='unicode61 remove_diacritics 2');"
            "CREATE TRIGGER IF NOT EXISTS records_words_in AFTER INSERT ON records BEGIN"
            " INSERT INTO records_words(rowid, title, body) VALUES (new.rowid, new.title, new.body); END;"
            "CREATE TRIGGER IF NOT EXISTS records_words_out AFTER DELETE ON records BEGIN"
            " INSERT INTO records_words(records_words, rowid, title, body) VALUES ('delete', old.rowid, old.title, old.body); END;"
            "CREATE TRIGGER IF NOT EXISTS records_words_change AFTER UPDATE OF title, body ON records BEGIN"
            " INSERT INTO records_words(records_words, rowid, title, body) VALUES ('delete', old.rowid, old.title, old.body);"
            " INSERT INTO records_words(rowid, title, body) VALUES (new.rowid, new.title, new.body); END;",
            nullptr, nullptr, &message) == SQLITE_OK;
        sqlite3_free(message);
        fs::permissions(database, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, error);
    } catch (...) {
        sqlite3_close(impl_->db);
        impl_->db = nullptr;
        throw;
    }
}

Store::~Store() {
    if (impl_ && impl_->db) sqlite3_close(impl_->db);
}
Store::Store(Store&&) noexcept = default;
Store& Store::operator=(Store&& other) noexcept {
    if (this != &other) {
        if (impl_ && impl_->db) sqlite3_close(impl_->db);
        impl_ = std::move(other.impl_);
    }
    return *this;
}

std::string Store::remember(StoreRecord record, const std::string& by) {
    if (record.kind.empty()) throw std::runtime_error("A record needs a kind");
    if (record.title.empty() && record.body.empty()) throw std::runtime_error("A record needs a title or a body");
    if (std::find(std::begin(kSeenBy), std::end(kSeenBy), record.seen_by) == std::end(kSeenBy)) throw std::runtime_error("Seen by is one of: only me, my machines, team, public");
    if (record.scope.empty()) record.scope = default_store_scope(record.kind);
    if (record.scope != "workspace" && record.scope != "own") throw std::runtime_error("Scope is workspace or own");
    if (!record.fields.is_object()) record.fields = nlohmann::json::object();
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    if (!record.id.empty()) {
        if (!impl_->allowed(record.id, by)) throw std::runtime_error("That record is not there, or is not yours to change");
        // (how far a record goes beyond this machine is the person's to raise, never an agent's)
        if (by != kStorePerson) {
            Statement was(impl_->db, "SELECT seen_by FROM records WHERE id = ?1");
            was.text(1, record.id);
            if (was.step() && was.column(0) != record.seen_by) throw std::runtime_error("Only the person changes who a record is seen by");
        }
        Statement change(impl_->db, "UPDATE records SET kind = ?2, title = ?3, scope = ?4, seen_by = ?5, body = ?6, fields = ?7, changed_at = ?8 WHERE id = ?1");
        change.text(1, record.id), change.text(2, record.kind), change.text(3, record.title), change.text(4, record.scope);
        change.text(5, record.seen_by), change.text(6, record.body), change.text(7, record.fields.dump()), change.number(8, now);
        change.step();
        return record.id;
    }
    if (by != kStorePerson && record.seen_by != "only me") throw std::runtime_error("Only the person lets a record be seen beyond this machine");
    // (who wrote it is who asked: an agent cannot sign as another)
    record.author = by;
    std::string kind;
    for (unsigned char c : record.kind) if (std::isalnum(c)) kind += static_cast<char>(std::tolower(c));
    record.id = (kind.empty() ? "record" : kind) + "-" + random_hex(6);
    Statement add(impl_->db, "INSERT INTO records (id, kind, title, author, scope, seen_by, body, fields, created_at, changed_at) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?9)");
    add.text(1, record.id), add.text(2, record.kind), add.text(3, record.title), add.text(4, record.author), add.text(5, record.scope);
    add.text(6, record.seen_by), add.text(7, record.body), add.text(8, record.fields.dump());
    add.number(9, record.created_at > 0 ? record.created_at : now);
    add.step();
    return record.id;
}

std::optional<StoreRecord> Store::recall(const std::string& id_or_title, const std::string& viewer) const {
    Statement find(impl_->db, std::string("SELECT ") + kColumns + " FROM records r WHERE r.forgotten_at = 0 AND " + seen(viewer) +
        " AND (r.id = ?2 OR r.title = ?2) ORDER BY (r.id = ?2) DESC, r.changed_at DESC LIMIT 1");
    if (viewer != kStorePerson) find.text(1, viewer);
    find.text(2, id_or_title);
    if (!find.step()) return std::nullopt;
    return read(find);
}

std::vector<StoreRecord> Store::search(const std::string& words, const std::string& viewer, int limit, const std::string& kind) const {
    std::vector<std::string> terms;
    std::string term;
    for (unsigned char c : words + " ") {
        if (std::isspace(c)) {
            if (!term.empty()) terms.push_back(term), term.clear();
        } else if (c != '"') term += static_cast<char>(c);
    }
    std::vector<StoreRecord> found;
    if (terms.empty()) return found;
    limit = std::clamp(limit, 1, 200);
    const std::string of_kind = kind.empty() ? "" : " AND r.kind = ?4";
    if (impl_->fts) {
        // Each word as a prefix, all of them wanted: what a person types is words, not a query language.
        std::string match;
        for (const auto& one : terms) match += (match.empty() ? "" : " ") + ("\"" + one + "\"*");
        Statement find(impl_->db, std::string("SELECT ") + kColumns + " FROM records_words w JOIN records r ON r.rowid = w.rowid WHERE records_words MATCH ?2 AND r.forgotten_at = 0 AND " +
            seen(viewer) + of_kind + " ORDER BY bm25(records_words, 4.0, 1.0), r.changed_at DESC LIMIT ?3");
        if (viewer != kStorePerson) find.text(1, viewer);
        find.text(2, match), find.number(3, limit);
        if (!kind.empty()) find.text(4, kind);
        while (find.step()) found.push_back(read(find));
        return found;
    }
    Statement all(impl_->db, std::string("SELECT ") + kColumns + " FROM records r WHERE r.forgotten_at = 0 AND " + seen(viewer) + " AND ?2 = ?2 AND ?3 = ?3" + of_kind + " ORDER BY r.changed_at DESC");
    if (viewer != kStorePerson) all.text(1, viewer);
    all.number(2, 0), all.number(3, 0);
    if (!kind.empty()) all.text(4, kind);
    const auto lower = [](std::string text) { std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); }); return text; };
    while (static_cast<int>(found.size()) < limit && all.step()) {
        auto record = read(all);
        const auto text = lower(record.title + "\n" + record.body);
        if (std::all_of(terms.begin(), terms.end(), [&](const std::string& one) { return text.find(lower(one)) != std::string::npos; })) found.push_back(std::move(record));
    }
    return found;
}

std::vector<StoreRecord> Store::list(const StoreQuery& query, const std::string& viewer) const {
    Statement find(impl_->db, std::string("SELECT ") + kColumns + " FROM records r WHERE r.forgotten_at = 0 AND " + seen(viewer) +
        " AND (?2 = '' OR r.kind = ?2) AND (?3 = '' OR r.author = ?3) AND r.changed_at >= ?4 ORDER BY r.changed_at DESC, r.rowid DESC LIMIT ?5");
    if (viewer != kStorePerson) find.text(1, viewer);
    find.text(2, query.kind), find.text(3, query.author), find.number(4, query.since), find.number(5, std::clamp(query.limit, 1, 1000));
    std::vector<StoreRecord> found;
    while (find.step()) found.push_back(read(find));
    return found;
}

void Store::link(const std::string& from, const std::string& to, const std::string& why, const std::string& by) {
    if (from == to) throw std::runtime_error("A record is not linked to itself");
    if (!impl_->visible(from, by) || !impl_->visible(to, by)) throw std::runtime_error("Both records must be there to be linked");
    Statement add(impl_->db, "INSERT OR IGNORE INTO links (source, target, why, created_at) VALUES (?1, ?2, ?3, ?4)");
    add.text(1, from), add.text(2, to), add.text(3, why), add.number(4, static_cast<std::int64_t>(std::time(nullptr)));
    add.step();
}

std::vector<StoreLink> Store::links(const std::string& id, const std::string& viewer) const {
    std::vector<StoreLink> found;
    if (!impl_->visible(id, viewer)) return found;
    Statement find(impl_->db, "SELECT source, target, why FROM links WHERE source = ?1 OR target = ?1 ORDER BY created_at, rowid");
    find.text(1, id);
    while (find.step()) {
        StoreLink one{find.column(0), find.column(1), find.column(2)};
        // (a link to what the viewer may not see, or to what was forgotten, is not shown)
        if (impl_->visible(one.from == id ? one.to : one.from, viewer)) found.push_back(std::move(one));
    }
    return found;
}

bool Store::forget(const std::string& id, const std::string& by) {
    if (!impl_->allowed(id, by)) return false;
    Statement mark(impl_->db, "UPDATE records SET forgotten_at = ?2 WHERE id = ?1");
    mark.text(1, id), mark.number(2, std::max<std::int64_t>(1, static_cast<std::int64_t>(std::time(nullptr))));
    mark.step();
    return true;
}

bool Store::restore(const std::string& id) {
    Statement mark(impl_->db, "UPDATE records SET forgotten_at = 0 WHERE id = ?1 AND forgotten_at > 0");
    mark.text(1, id);
    mark.step();
    return sqlite3_changes(impl_->db) > 0;
}

int Store::purge(std::int64_t forgotten_before) {
    Statement remove(impl_->db, "DELETE FROM records WHERE forgotten_at > 0 AND (?1 = 0 OR forgotten_at < ?1)");
    remove.number(1, forgotten_before);
    remove.step();
    return sqlite3_changes(impl_->db);
}

size_t Store::count() const {
    Statement find(impl_->db, "SELECT count(*) FROM records WHERE forgotten_at = 0");
    return find.step() ? static_cast<size_t>(find.integer(0)) : 0;
}

bool Store::full_text() const { return impl_->fts; }

std::vector<std::pair<std::string, size_t>> Store::kinds() const {
    std::vector<std::pair<std::string, size_t>> found;
    Statement find(impl_->db, "SELECT kind, count(*) FROM records WHERE forgotten_at = 0 GROUP BY kind ORDER BY count(*) DESC, kind");
    while (find.step()) found.emplace_back(find.column(0), static_cast<size_t>(find.integer(1)));
    return found;
}

std::string new_store_key() { return random_hex(32); }

std::string default_store_scope(const std::string& kind) {
    for (const char* own : {"journal", "goal", "self", "tried", "talk"}) if (kind == own) return "own";
    return "workspace";
}

nlohmann::json to_json(const StoreRecord& record) {
    return {{"id", record.id}, {"kind", record.kind}, {"title", record.title}, {"author", record.author}, {"scope", record.scope},
            {"seen_by", record.seen_by}, {"body", record.body}, {"fields", record.fields}, {"created_at", record.created_at}, {"changed_at", record.changed_at}};
}

std::string store_key() {
    if (const char* given = std::getenv("STELLAR_STORE_KEY"); given && *given) {
        if (!hex_key(given)) throw std::runtime_error("STELLAR_STORE_KEY must be 64 hex digits");
        return given;
    }
#ifdef STELLAR_HAVE_LIBSECRET
    static const SecretSchema schema = {"dev.stellar.Store", SECRET_SCHEMA_NONE, {{"purpose", SECRET_SCHEMA_ATTRIBUTE_STRING}, {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING}}};
    GError* error = nullptr;
    if (gchar* kept = secret_password_lookup_sync(&schema, nullptr, &error, "purpose", "stores", nullptr)) {
        std::string key = kept;
        secret_password_free(kept);
        if (hex_key(key)) return key;
        throw std::runtime_error("The key in the keyring is not a store's key");
    }
    if (error) {
        const std::string said = error->message ? error->message : "unknown";
        g_error_free(error);
        throw std::runtime_error("The keyring could not be read, so the store stays closed: " + said);
    }
    const auto key = new_store_key();
    if (!secret_password_store_sync(&schema, SECRET_COLLECTION_DEFAULT, "Stellar: the key of your workspaces' stores", key.c_str(), nullptr, &error, "purpose", "stores", nullptr)) {
        const std::string said = error && error->message ? error->message : "unknown";
        if (error) g_error_free(error);
        throw std::runtime_error("The store's key could not be kept in the keyring: " + said);
    }
    return key;
#else
    throw std::runtime_error("No keyring on this system: set STELLAR_STORE_KEY to open the store");
#endif
}

WorkspaceStore::WorkspaceStore(std::filesystem::path workspace_root) : root_(std::move(workspace_root)) {}

std::filesystem::path WorkspaceStore::database() const { return Store::folder_for(root_) / "store.db"; }
bool WorkspaceStore::there() const {
    std::error_code error;
    return std::filesystem::is_regular_file(database(), error);
}
const std::string& WorkspaceStore::trouble() const { return trouble_; }
const std::filesystem::path& WorkspaceStore::root() const { return root_; }

Store* WorkspaceStore::get(bool create) {
    if (store_) return store_.get();
    if (!trouble_.empty() || (!create && !there())) return nullptr;
    try {
        // (a Solo day that got a store of its own before they shared one gives it to all of them, when it is the first)
        std::error_code error;
        const auto shared = database().parent_path();
        if (auto root = std::filesystem::weakly_canonical(root_, error); !error && shared.filename() == "solo" && !there()) {
            if (const auto own = Store::dated_folder(root); std::filesystem::is_regular_file(own / "store.db", error)) std::filesystem::rename(own, shared, error);
        }
        store_ = std::make_unique<Store>(database(), store_key());
        // (what was forgotten a month ago is not coming back)
        store_->purge(static_cast<std::int64_t>(std::time(nullptr)) - 30 * 24 * 3600);
    } catch (const std::exception& error) {
        trouble_ = error.what();
    }
    return store_.get();
}

std::vector<StoreItem> store_kept(const Store& store, const std::string& kind) {
    StoreQuery query;
    query.kind = kind;
    query.author = kStorePerson;
    query.limit = 1000;
    std::vector<StoreItem> items;
    for (auto& record : store.list(query)) {
        auto key = record.fields.value("key", std::string());
        if (!key.empty()) items.push_back({std::move(key), std::move(record)});
    }
    std::stable_sort(items.begin(), items.end(), [](const StoreItem& a, const StoreItem& b) { return a.record.created_at < b.record.created_at; });
    return items;
}

void store_keep(Store& store, const std::string& kind, const std::vector<StoreItem>& items) {
    auto kept = store_kept(store, kind);
    for (const auto& item : items) {
        auto record = item.record;
        record.kind = kind;
        record.fields["key"] = item.key;
        const auto was = std::find_if(kept.begin(), kept.end(), [&](const StoreItem& one) { return one.key == item.key; });
        if (was == kept.end()) store.remember(record);
        else {
            if (was->record.title != record.title || was->record.body != record.body || was->record.fields != record.fields) {
                record.id = was->record.id;
                record.seen_by = was->record.seen_by;
                record.scope = was->record.scope;
                store.remember(record);
            }
            was->key.clear();   // (seen: not to be forgotten below)
        }
    }
    for (const auto& gone : kept) if (!gone.key.empty()) store.forget(gone.record.id);
}

void store_set_aside(const std::filesystem::path& file) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error)) return;
    auto aside = file;
    aside += ".imported";
    std::filesystem::rename(file, aside, error);
}

} // namespace stellar
