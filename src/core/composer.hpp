#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

namespace stellar {

struct CompletionItem {
    std::string text;
    std::string detail;
};

struct ContentMatch {
    std::string path;
    int line = 0;
    std::string text;
};

struct ContextAttachment {
    std::filesystem::path path;
    std::uintmax_t bytes = 0;
    std::uintmax_t tokens = 0;
};

class ComposerIndex {
public:
    void set_workspace(std::filesystem::path root);
    void refresh();

    // `plain`: as Claude Code takes them, /name; otherwise Kimi Code's /skill:name.
    std::vector<CompletionItem> skills(const std::string& prefix, bool namespaced, bool plain = false) const;
    // The skills a message asks for, /name or /skill:name at the start of a word, with their files.
    std::vector<std::pair<std::string, std::filesystem::path>> asked_skills(const std::string& text) const;
    // The insignia switched on (Stellar's own skills): offered first, their way in only, and known
    // whenever a message names one of theirs. Kept across refresh().
    struct InsigniaEntry { std::string name, detail; std::filesystem::path file; bool offered = true; };
    void set_insignia(std::vector<InsigniaEntry> entries);
    bool is_insignia(const std::string& name) const;
    std::vector<CompletionItem> files(const std::string& directory, const std::string& prefix) const;
    std::vector<CompletionItem> search_files(const std::string& query, size_t limit = 80) const;
    std::vector<ContentMatch> search_content(const std::string& query, size_t limit = 80) const;
    std::vector<std::filesystem::path> mentions(const std::string& text) const;
    std::vector<ContextAttachment> mention_details(const std::string& text) const;
    std::string strip_mentions(const std::string& text) const;
    std::string strip_mention(const std::string& text, const std::string& relative) const;
    bool has_skill(const std::string& name) const;
    // What a skill takes after its name: the commands its SKILL.md lists in a table whose rows start
    // with one in backticks ("| `critique [target]` | Evaluate | UX design review… |"), each with what
    // follows it and its description; and its argument-hint, as the first item with an empty text.
    struct SkillArgument { std::string name, takes, detail; };
    std::vector<SkillArgument> skill_arguments(const std::string& skill) const;
    bool has_file(const std::string& relative) const;
    // A mention's file: the path itself, or the one file whose path ends in it ("code-reviewer.md",
    // "agents/code-reviewer.md"); "" when there is none or more than one.
    std::string resolve_mention(const std::string& token) const;
    // The shortest end of a path that still resolves to it alone: what a mention chip shows.
    std::string short_mention(const std::string& relative) const;
    // Every mention written in full, as agents read them.
    std::string expand_mentions(const std::string& text) const;
    struct MentionSpan {
        size_t from = 0;      // the @
        size_t to = 0;        // past the token (and its closing quote)
        std::string token;    // as written
        std::string relative; // the file it resolves to
    };
    std::vector<MentionSpan> mention_spans(const std::string& text) const;

private:
    std::filesystem::path root_;
    std::vector<CompletionItem> skills_;
    std::map<std::string, std::filesystem::path> skill_files_;   // lower-case name → its file
    std::vector<InsigniaEntry> insignia_;
    std::vector<std::string> files_;
    std::unordered_set<std::string> file_set_;
};

// A pasted image is written in the prompt as "[Image #3]": the text says where the image belongs
// and the same token travels to the agent beside the image's path.
std::string image_token(int number);
// Numbers of the well-formed tokens in the text, in order of first appearance, each once.
std::vector<int> image_tokens(const std::string& text);
// The text without that image's tokens, and without the single space that followed each.
std::string strip_image_token(const std::string& text, int number);

} // namespace stellar
