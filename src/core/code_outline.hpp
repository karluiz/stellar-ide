#pragma once

#include <string>
#include <vector>

namespace stellar {

// The lines (from 0) where the body of a function or a method opens, as an editor folds it: the line
// with its brace, or the def of a language that goes by indentation. Read from the shape of the
// lines, for the languages that write functions with braces, def, fn, func, fun or function.
std::vector<int> method_lines(const std::vector<std::string>& lines);

} // namespace stellar
