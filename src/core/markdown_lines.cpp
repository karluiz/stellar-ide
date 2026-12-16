#include "markdown_lines.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <vector>

namespace stellar {
namespace {

struct Word {
    std::string_view text;
    int line = 0;
};

bool part_of_word(char c) { return std::isalnum(static_cast<unsigned char>(c)) || static_cast<unsigned char>(c) >= 0x80; }

std::vector<Word> words_of(const std::string& text) {
    std::vector<Word> words;
    int line = 0;
    for (size_t i = 0; i < text.size();) {
        if (!part_of_word(text[i])) {
            line += text[i++] == '\n';
            continue;
        }
        const auto start = i;
        while (i < text.size() && part_of_word(text[i])) ++i;
        words.push_back({std::string_view(text).substr(start, i - start), line});
    }
    return words;
}

// What the page does not show, blanked so nothing is matched in it and every line stays where it was:
// where links go, HTML comments, and the language after a fence.
std::string shown_source(std::string text) {
    const auto blank = [&](size_t from, size_t to) {
        for (size_t i = from; i < std::min(to, text.size()); ++i) if (text[i] != '\n') text[i] = ' ';
    };
    for (size_t at = text.find("]("); at != std::string::npos; at = text.find("](", at + 2)) {
        int depth = 0;
        size_t end = at + 1;
        for (; end < text.size() && text[end] != '\n'; ++end) {
            if (text[end] == '(') ++depth;
            else if (text[end] == ')' && --depth == 0) break;
        }
        if (end < text.size() && text[end] == ')') blank(at + 2, end);
    }
    for (size_t at = text.find("<!--"); at != std::string::npos; at = text.find("<!--", at)) {
        const auto end = text.find("-->", at + 4);
        blank(at, end == std::string::npos ? text.size() : end + 3);
        at += 4;
    }
    bool inside = false;
    for (size_t start = 0; start < text.size();) {
        const auto end = std::min(text.find('\n', start), text.size());
        const auto first = text.find_first_not_of(" \t>", start);
        if (first != std::string::npos && first < end && (text.compare(first, 3, "```") == 0 || text.compare(first, 3, "~~~") == 0)) {
            if (!inside) blank(first, end);
            inside = !inside;
        }
        start = end + 1;
    }
    return text;
}

} // namespace

SourceLines markdown_source_lines(const std::string& source, const std::string& before, const std::string& selected) {
    const auto shown = shown_source(source);
    const auto written = words_of(shown), past = words_of(before), wanted = words_of(selected);
    // Both texts say the same words in the same order, so one walk follows the other. A word that is
    // not close ahead is one the page wrote differently: it is passed over, and the walk stays put.
    constexpr size_t kReach = 60;
    size_t at = 0;
    const auto step = [&](const Word& word) -> const Word* {
        for (size_t i = at; i < std::min(written.size(), at + kReach); ++i) {
            if (written[i].text != word.text) continue;
            at = i + 1;
            return &written[i];
        }
        return nullptr;
    };
    for (const auto& word : past) step(word);
    SourceLines lines;
    for (const auto& word : wanted) {
        const auto* match = step(word);
        if (!match) continue;
        if (!lines.found) lines.from = match->line;
        lines.to = match->line;
        lines.found = true;
    }
    // A piece of one word: the word the walk stands on.
    if (!lines.found && !wanted.empty() && !written.empty()) {
        lines.from = lines.to = written[std::min(at, written.size() - 1)].line;
        lines.found = true;
    }
    return lines;
}

} // namespace stellar
