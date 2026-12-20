#include "commands.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <regex>
#include <sstream>

namespace stellar {
namespace {

std::string lower(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string trim(const std::string& text) {
    const auto start = text.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    return text.substr(start, text.find_last_not_of(" \t\r\n") - start + 1);
}

std::vector<std::string> words_of(const std::string& text) {
    std::vector<std::string> words;
    std::string word;
    for (const char c : lower(text) + " ") {
        if (std::isalnum(static_cast<unsigned char>(c)) || static_cast<unsigned char>(c) >= 0x80) word += c;
        else if (!word.empty()) { words.push_back(word); word.clear(); }
    }
    return words;
}

} // namespace

const std::vector<StellarCommand>& stellar_commands() {
    static const std::vector<StellarCommand> commands = {
        {"remember", "a fact", "Memory", "Put a fact in memory: every agent here knows it", CommandKind::Instant},
        {"forget", "words", "Memory", "Take a record out of memory", CommandKind::Instant},
        {"know", "a question", "Memory", "What memory holds about it, and where it came from", CommandKind::Instant},
        {"note", "a title", "Memory", "Save the last answer as a workspace note", CommandKind::Instant},
        {"mission", "a name", "Work", "Launch a saved mission", CommandKind::Agent},
        {"task", "what to do", "Work", "Do it in a worktree of its own · add “on develop” to start from that branch", CommandKind::Agent},
        {"worktree", "a task · or go, back, sync, land, drop", "Work", "A task in a worktree of its own, or list, go, back, sync, land, drop · /wt and /task for short", CommandKind::Agent},
        {"compare", "a task", "Work", "Two harnesses take it side by side", CommandKind::Agent},
        {"schedule", "when", "Work", "Keep the last message as a mission that launches by itself", CommandKind::Instant},
        {"title", "a name", "Chat", "Rename this chat", CommandKind::Instant},
        {"fork", "", "Chat", "A new chat from here, with everything said so far", CommandKind::Instant},
        {"beside", "", "Chat", "Put this chat side by side with the others", CommandKind::Instant},
        {"handoff", "an agent", "Chat", "Another agent takes this chat over", CommandKind::Agent},
        {"open", "a port or address", "Look", "Open it in the browser beside the chat", CommandKind::Instant},
        {"serve", "", "Look", "Start the project and show it", CommandKind::Instant},
        {"review", "", "Look", "This chat's changes, in Review", CommandKind::Instant},
        {"captain", "a question", "Look", "Ask the Captain about this workspace", CommandKind::Captain},
    };
    return commands;
}

const StellarCommand* find_command(const std::string& name) {
    auto wanted = lower(name);
    if (wanted == "wt") wanted = "worktree"; // the short name keeps working
    for (const auto& command : stellar_commands()) if (wanted == command.name) return &command;
    return nullptr;
}

const char* command_icon(const std::string& name) {
    static const std::pair<const char*, const char*> icons[] = {
        {"remember", "nav-knowledge"}, {"forget", "trash"}, {"know", "explain"}, {"note", "note-add"},
        {"mission", "nav-workflows"}, {"task", "nav-worktrees"}, {"worktree", "nav-worktrees"}, {"compare", "nav-compare"},
        {"schedule", "recall"}, {"title", "edit"}, {"fork", "fork"}, {"beside", "encore"}, {"handoff", "delegate"},
        {"open", "page-screen"}, {"serve", "run"}, {"review", "nav-review"}, {"captain", "compass"},
    };
    static const std::pair<const char*, const char*> studio[] = {
        {"pitch", "write"}, {"prototype", "game"}, {"juice", "feel"}, {"playtest", "ghost"}, {"level", "game-jump"},
        {"balance", "scales"}, {"look", "spark"}, {"asset", "palette"}, {"sprite", "sprite"}, {"score", "music"}, {"lock", "lock"}, {"trailer", "play"},
    };
    for (const auto& [key, icon] : studio) if (name == key) return icon;
    const auto* command = find_command(name);
    if (command) for (const auto& [key, icon] : icons) if (command->name == std::string(key)) return icon;
    return "stellar-command";
}

const char* command_kind_words(CommandKind kind) {
    switch (kind) {
    case CommandKind::Agent: return "Runs an agent";
    case CommandKind::Captain: return "Asks the Captain";
    case CommandKind::Instant: break;
    }
    return "Instant";
}

std::optional<CommandCall> parse_command(const std::string& message) {
    const auto text = trim(message);
    if (text.size() < 2 || text[0] != '/') return std::nullopt;
    size_t end = 1;
    while (end < text.size() && !std::isspace(static_cast<unsigned char>(text[end]))) ++end;
    const auto* command = find_command(text.substr(1, end - 1));
    if (!command) return std::nullopt;
    return CommandCall{command, trim(text.substr(end))};
}

WorktreeCall parse_worktree_call(const std::string& argument) {
    WorktreeCall call;
    const auto text = trim(argument);
    if (text.empty()) return call;
    std::vector<std::string> words;
    std::istringstream input(text);
    for (std::string word; input >> word;) words.push_back(word);
    const auto verb = lower(words[0]);
    const auto rest = words.size() - 1;
    using Verb = WorktreeCall::Verb;
    if (verb == "list" && rest == 0) return call;
    if (verb == "back" && rest == 0) { call.verb = Verb::Back; return call; }
    if (verb == "go" && rest == 1) { call.verb = Verb::Go; call.name = words[1]; return call; }
    if ((verb == "sync" || verb == "drop") && rest <= 1) {
        call.verb = verb == "sync" ? Verb::Sync : Verb::Drop;
        if (rest == 1) call.name = words[1];
        return call;
    }
    if (verb == "land" && rest <= 2) {
        call.verb = Verb::Land;
        for (size_t i = 1; i < words.size(); ++i) {
            const auto word = lower(words[i]);
            if (call.mode.empty() && (word == "apply" || word == "commit" || word == "pr")) call.mode = word;
            else if (call.name.empty()) call.name = words[i];
            else { call = WorktreeCall{}; goto task; }   // two names: a sentence, not the verb
        }
        return call;
    }
task:
    call.verb = Verb::Open;
    call.task = text;
    call.plain = text;
    // "… on develop": the last two words, the second a branch's name.
    std::smatch on;
    if (std::regex_match(text, on, std::regex(R"re(^(.*\S)\s+on\s+([A-Za-z0-9][A-Za-z0-9._/\-]*)$)re"))) {
        call.plain = on[1].str();
        call.base = on[2].str();
    }
    return call;
}

GraphOperation remembered_record(const std::string& fact, const std::string& chat_title) {
    GraphOperation record;
    record.kind = GraphOpKind::UpsertEntity;
    auto name = trim(fact);
    if (name.size() > 240) name = name.substr(0, 237) + "…";
    record.name = name;
    // An id that says what it is, and stays the same if the same fact is said again.
    std::string slug;
    for (const auto& word : words_of(name)) {
        if (slug.size() > 60) break;
        std::string ascii;
        for (const char c : word) if (std::isalnum(static_cast<unsigned char>(c))) ascii += c;
        if (ascii.empty()) continue;
        slug += (slug.empty() ? "" : "-") + ascii;
    }
    if (slug.empty()) slug = std::to_string(std::time(nullptr));
    record.id = "fact:" + slug;
    record.entity_type = "fact";
    record.source = "you";
    record.confidence = 1.0;
    record.properties["said_by"] = "you, with /remember";
    if (!trim(chat_title).empty()) record.properties["said_in"] = trim(chat_title);
    return record;
}

std::vector<GraphOperation> records_matching(const std::vector<GraphOperation>& records, const std::string& words, size_t limit) {
    const auto wanted = words_of(words);
    std::vector<std::pair<int, const GraphOperation*>> found;
    for (const auto& record : records) {
        if (record.kind != GraphOpKind::UpsertEntity || record.entity_type == "episode" || knowledge_superseded(record)) continue;
        std::string text = record.name + " " + record.id + " " + record.entity_type;
        for (const auto& [key, value] : record.properties) if (!knowledge_bookkeeping(key)) text += " " + value;
        const auto have = words_of(text);
        int score = 0;
        bool all = true;
        for (const auto& word : wanted) {
            const bool in_name = lower(record.name).find(word) != std::string::npos;
            const bool anywhere = std::any_of(have.begin(), have.end(), [&](const auto& one) { return one.rfind(word, 0) == 0; });
            if (!in_name && !anywhere) { all = false; break; }
            score += in_name ? 3 : 1;
        }
        if (all && (!wanted.empty())) found.push_back({score, &record});
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<GraphOperation> result;
    for (const auto& [score, record] : found) {
        if (result.size() >= limit) break;
        result.push_back(*record);
    }
    return result;
}

std::optional<EnduranceTimes> schedule_from_words(const std::string& words) {
    auto text = lower(trim(words));
    if (text.empty()) return std::nullopt;
    // A cron expression is taken as it is.
    if (std::regex_match(text, std::regex(R"re(^[\d*/,\-]+(\s+[\d*/,\-a-z]+){4}$)re"))) {
        EnduranceTimes times;
        times.kind = EnduranceTimes::Kind::Rule;
        times.rule = text;
        return times;
    }
    EnduranceTimes times;
    times.kind = EnduranceTimes::Kind::At;
    if (text.find("hour") != std::string::npos) times.kind = EnduranceTimes::Kind::Hourly;
    // The days: weekdays, weekends, every day, or the ones named.
    static const char* names[] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};
    std::set<int> named;
    for (int day = 0; day < 7; ++day) if (std::regex_search(text, std::regex(std::string("\\b") + names[day]))) named.insert(day);
    if (text.find("weekend") != std::string::npos) times.days = {0, 6};
    else if (text.find("weekday") != std::string::npos || text.find("work day") != std::string::npos) times.days = {1, 2, 3, 4, 5};
    else if (!named.empty()) times.days = named;
    else if (text.find("day") != std::string::npos || text.find("daily") != std::string::npos || times.kind == EnduranceTimes::Kind::Hourly) times.days = {0, 1, 2, 3, 4, 5, 6};
    // The time: 9, 9am, 9:30, 18:30, 6pm, noon, midnight.
    std::smatch at;
    if (text.find("noon") != std::string::npos) { times.hour = 12; times.minute = 0; }
    else if (text.find("midnight") != std::string::npos) { times.hour = 0; times.minute = 0; }
    else if (std::regex_search(text, at, std::regex(R"re(\b(\d{1,2})(?::(\d{2}))?\s*(am|pm)?\b)re"))) {
        int hour = std::stoi(at[1].str());
        const int minute = at[2].matched ? std::stoi(at[2].str()) : 0;
        if (at[3].matched && at[3].str() == "pm" && hour < 12) hour += 12;
        if (at[3].matched && at[3].str() == "am" && hour == 12) hour = 0;
        if (hour > 23 || minute > 59) return std::nullopt;
        times.hour = hour;
        times.minute = minute;
    } else if (times.kind == EnduranceTimes::Kind::At) {
        return std::nullopt;   // a day with no time is not enough to launch at
    }
    return times;
}

} // namespace stellar
