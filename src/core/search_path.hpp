#pragma once

namespace stellar {

// Call once at startup on every platform. A desktop launch (Finder, a .desktop entry) inherits a
// minimal PATH without the directories where agent CLIs, compilers and git are usually installed.
// Appends the common per-user and package-manager locations that exist and are not already listed.
void extend_search_path();

} // namespace stellar
