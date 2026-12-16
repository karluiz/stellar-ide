#pragma once

#include <string>

namespace stellar {

struct SourceLines {
    int from = 0, to = 0;   // from 0, both included
    bool found = false;
};

// The lines of a Markdown file that words selected in its rendered page come from. `before` is the
// page's text up to the selection: it tells which of several equal sentences was selected.
SourceLines markdown_source_lines(const std::string& source, const std::string& before, const std::string& selected);

} // namespace stellar
