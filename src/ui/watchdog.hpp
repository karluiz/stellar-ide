#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace stellar::watchdog {

// Watches the UI thread from a thread of its own. Every half second it posts a ping to the UI
// thread; when no ping is answered for `stall_seconds`, it writes a report with the UI thread's
// backtrace and the last UI actions (one report per stall). It also watches the resident memory:
// a report at 2 GB and 4 GB, and at `memory_limit_mb` a last report followed by abort(), so the
// OS keeps a core dump instead of the whole desktop swapping to a halt.
//
// Reports go to $XDG_STATE_HOME/stellar/crash (~/.local/state/stellar/crash). The limit defaults
// to 60% of physical memory (at most 8 GB) and STELLAR_MEMORY_LIMIT_MB overrides it; 0 disables
// the abort. STELLAR_WATCHDOG=0 turns the watchdog off. Linux only; elsewhere it does nothing.
struct Options {
    double stall_seconds = 3.0;
    std::size_t memory_limit_mb = 0;  // 0: choose from physical memory
};

// Call on the UI thread after Rinit; call stop() before Rshutdown.
void start(const Options& options = {});
void stop();

// Records a UI action (a command name, a canvas event) in a ring of the last 200, for reports.
// UI thread only; cheap enough for every event.
void note(const char* what);
void note(const std::string& what);

// The folder reports are written to, and the newest report written since `since` (or empty).
std::filesystem::path report_folder();
std::filesystem::path newest_report_since(std::filesystem::file_time_type since);

} // namespace stellar::watchdog
