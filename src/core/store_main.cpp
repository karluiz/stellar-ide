// stellar-ide-store: the six verbs of a workspace's store, for an agent in a terminal. Everything it says is
// JSON, one record per line, so any harness reads it the same way. Who is asking is $STELLAR_STORE_AUTHOR,
// which Stellar sets when it starts an agent (an automaton's name, "captain"); without it, the person.
#include "store.hpp"

#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace {

void usage() {
    std::cout << "stellar-ide-store [--workspace PATH] VERB [ARGUMENTS]\n\n"
                 "  remember --kind KIND --title TITLE [--body TEXT | --body -] [--fields JSON] [--scope workspace|own] [--id ID]\n"
                 "                        Write a record (the body from standard input with --body -); prints it\n"
                 "  recall ID_OR_TITLE    Print one record, whole\n"
                 "  search WORDS [--kind KIND] [--limit N]\n"
                 "                        Records that have all the words, best first\n"
                 "  list [--kind KIND] [--author WHO] [--limit N]\n"
                 "                        Records, newest first\n"
                 "  link FROM TO [--why TEXT]\n"
                 "                        Join two records\n"
                 "  links ID              What a record is joined to\n"
                 "  forget ID             Take a record of yours away\n\n"
                 "Kinds are free words: note, decision, journal, goal, alert, proposal, research, seed.\n"
                 "A journal, a goal, self, tried and talk are your own unless --scope workspace is given.\n";
}

} // namespace

int main(int argc, char** argv) {
    try {
        std::vector<std::string> words;
        std::map<std::string, std::string> options;
        for (int i = 1; i < argc; ++i) {
            const std::string one = argv[i];
            if (one == "--help" || one == "-h") return usage(), 0;
            if (one.rfind("--", 0) == 0 && one.size() > 2) {
                if (i + 1 >= argc) throw std::runtime_error(one + " needs a value");
                options[one.substr(2)] = argv[++i];
            } else words.push_back(one);
        }
        if (words.empty()) return usage(), 2;
        const auto option = [&](const char* name) { const auto found = options.find(name); return found == options.end() ? std::string() : found->second; };
        const char* asked = std::getenv("STELLAR_STORE_AUTHOR");
        const std::string who = asked && *asked ? asked : stellar::kStorePerson;
        auto store = stellar::Store::open(option("workspace").empty() ? std::filesystem::current_path() : std::filesystem::path(option("workspace")));
        const auto& verb = words[0];
        const auto limit = [&](int usual) { return option("limit").empty() ? usual : std::stoi(option("limit")); };
        const auto print = [](const stellar::StoreRecord& record) { std::cout << stellar::to_json(record).dump() << '\n'; };
        if (verb == "remember") {
            stellar::StoreRecord record;
            record.id = option("id");
            record.kind = option("kind");
            record.title = option("title");
            record.scope = option("scope");
            record.body = option("body") == "-" ? std::string(std::istreambuf_iterator<char>(std::cin), {}) : option("body");
            if (!option("fields").empty()) record.fields = nlohmann::json::parse(option("fields"));
            // (changing a record keeps what was not given again)
            if (!record.id.empty()) if (const auto was = store.recall(record.id, who)) {
                if (record.kind.empty()) record.kind = was->kind;
                if (record.title.empty()) record.title = was->title;
                if (record.scope.empty()) record.scope = was->scope;
                if (options.find("body") == options.end()) record.body = was->body;
                if (option("fields").empty()) record.fields = was->fields;
                record.seen_by = was->seen_by;
            }
            const auto id = store.remember(record, who);
            if (const auto written = store.recall(id, who)) print(*written);
        } else if (verb == "recall" && words.size() == 2) {
            const auto found = store.recall(words[1], who);
            if (!found) return std::cerr << "Nothing by that id or title\n", 1;
            print(*found);
        } else if (verb == "search" && words.size() >= 2) {
            std::string query;
            for (size_t i = 1; i < words.size(); ++i) query += (i > 1 ? " " : "") + words[i];
            for (const auto& record : store.search(query, who, limit(20), option("kind"))) print(record);
        } else if (verb == "list" && words.size() == 1) {
            stellar::StoreQuery query;
            query.kind = option("kind");
            query.author = option("author");
            query.limit = limit(50);
            for (const auto& record : store.list(query, who)) print(record);
        } else if (verb == "link" && words.size() == 3) {
            store.link(words[1], words[2], option("why"), who);
        } else if (verb == "links" && words.size() == 2) {
            for (const auto& one : store.links(words[1], who)) std::cout << nlohmann::json({{"from", one.from}, {"to", one.to}, {"why", one.why}}).dump() << '\n';
        } else if (verb == "forget" && words.size() == 2) {
            if (!store.forget(words[1], who)) return std::cerr << "That record is not there, or is not yours to forget\n", 1;
        } else return usage(), 2;
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
