#include "code_outline.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

namespace stellar {
namespace {

std::string_view trimmed(std::string_view line) {
    while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front()))) line.remove_prefix(1);
    while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.remove_suffix(1);
    return line;
}

bool letter(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$'; }

std::string_view first_word(std::string_view line) {
    size_t end = 0;
    while (end < line.size() && letter(line[end])) ++end;
    return line.substr(0, end);
}

bool has_word(std::string_view line, std::string_view word) {
    for (size_t at = line.find(word); at != std::string_view::npos; at = line.find(word, at + 1)) {
        if ((at == 0 || !letter(line[at - 1])) && (at + word.size() >= line.size() || !letter(line[at + word.size()]))) return true;
    }
    return false;
}

// Opened and not closed on the line (negative: closed and opened before it). Text in quotes does not count.
int open_parentheses(std::string_view line) {
    int open = 0;
    char quote = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (quote) {
            if (c == '\\') ++i;
            else if (c == quote) quote = 0;
        } else if (c == '"' || c == '\'' || c == '`') quote = c;
        else if (c == '/' && i + 1 < line.size() && line[i + 1] == '/') break;
        else if (c == '(') ++open;
        else if (c == ')') --open;
    }
    return open;
}

bool comment(std::string_view line) {
    return line.rfind("//", 0) == 0 || line.rfind("/*", 0) == 0 || line.rfind("*", 0) == 0 || line.rfind("<!--", 0) == 0;
}

// The line that names what opens: a function, and not a loop, a class or a call.
bool names_function(std::string_view line) {
    if (line.empty() || comment(line) || line.find('(') == std::string_view::npos) return false;
    for (const std::string_view word : {"fn", "func", "fun", "function"}) if (has_word(line, word)) return true;
    static constexpr std::array<std::string_view, 25> kOther = {"if", "else", "for", "foreach", "while", "switch", "catch", "try", "do", "return", "case", "with", "using",
        "lock", "synchronized", "namespace", "class", "struct", "enum", "union", "interface", "new", "when", "match", "unless"};
    if (std::find(kOther.begin(), kOther.end(), first_word(line)) != kOther.end()) return false;
    if (std::string_view(".#@:&}])").find(line.front()) != std::string_view::npos) return false;   // a style sheet, the end of something
    const auto open = line.find('(');
    auto before = trimmed(line.substr(0, open));
    if (before.empty()) return false;
    // A value: only an arrow function is one ("const save = async (draft) => {").
    const auto equals = before.find('=');
    if (equals != std::string_view::npos && before.find("operator") == std::string_view::npos) return line.find("=>", open) != std::string_view::npos;
    // A call on something ("items.forEach(...) {").
    size_t start = before.size();
    while (start > 0 && letter(before[start - 1])) --start;
    if (start > 0 && before[start - 1] == '.') return false;
    return start < before.size() || before.find("operator") != std::string_view::npos;
}

} // namespace

std::vector<int> method_lines(const std::vector<std::string>& lines) {
    std::vector<int> found;
    for (size_t i = 0; i < lines.size(); ++i) {
        const auto line = trimmed(lines[i]);
        if (line.empty() || comment(line)) continue;
        if (line.rfind("def ", 0) == 0 || line.rfind("async def ", 0) == 0) {
            found.push_back(static_cast<int>(i));
            continue;
        }
        if (line.back() != '{') continue;
        size_t head = i;
        if (line == "{") {
            // The brace on a line of its own: what is above it opens.
            if (i == 0) continue;
            head = i - 1;
        }
        // The words may take several lines: back to the one that opened the parentheses.
        int open = open_parentheses(trimmed(lines[head]));
        if (open > 0) continue;   // a block given to a call: "run([&] {"
        for (int back = 0; open < 0 && head > 0 && back < 40; ++back) open += open_parentheses(trimmed(lines[--head]));
        if (open == 0 && names_function(trimmed(lines[head]))) found.push_back(static_cast<int>(i));
    }
    return found;
}

} // namespace stellar
