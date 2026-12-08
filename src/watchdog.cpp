#include "watchdog.hpp"

#include <Raven.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

#ifdef __linux__
#include <execinfo.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>
#endif

namespace stellar::watchdog {
namespace {

constexpr std::size_t kRingSize = 200;
constexpr std::size_t kEntrySize = 96;

struct Entry {
    double time = 0.0;
    char text[kEntrySize] = {};
};

// Written by the UI thread, read by the watchdog when it writes a report. A torn entry only garbles
// one line of a diagnostic, so the ring takes no lock.
Entry ring[kRingSize];
std::atomic<std::uint64_t> ring_next{0};

std::atomic<std::uint64_t> answered{0};
std::atomic<bool> running{false};
std::thread worker;
std::mutex wake_mutex;
std::condition_variable wake;

#ifdef __linux__
pthread_t ui_thread;
std::atomic<int> trace_fd{-1};
std::atomic<bool> trace_done{false};

// Runs on the UI thread, interrupted wherever it is stuck. backtrace() was primed in start() so it
// does not load libgcc here, and backtrace_symbols_fd() does not allocate.
void on_trace_signal(int) {
    const int fd = trace_fd.load();
    if (fd >= 0) {
        void* frames[96];
        const int count = backtrace(frames, 96);
        backtrace_symbols_fd(frames, count, fd);
    }
    trace_done.store(true);
}

std::size_t resident_mb() {
    std::ifstream statm("/proc/self/statm");
    std::size_t pages = 0, resident = 0;
    if (!(statm >> pages >> resident)) return 0;
    return resident * static_cast<std::size_t>(sysconf(_SC_PAGESIZE)) / (1024 * 1024);
}

std::size_t physical_mb() {
    std::ifstream meminfo("/proc/meminfo");
    std::string key;
    std::size_t kilobytes = 0;
    while (meminfo >> key >> kilobytes) {
        if (key == "MemTotal:") return kilobytes / 1024;
        meminfo.ignore(64, '\n');
    }
    return 0;
}

void write_all(int fd, const std::string& text) {
    const char* data = text.data();
    std::size_t left = text.size();
    while (left > 0) {
        const auto written = ::write(fd, data, left);
        if (written <= 0) return;
        data += written;
        left -= static_cast<std::size_t>(written);
    }
}

std::string timestamp(const char* format) {
    const auto now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    char buffer[64];
    std::strftime(buffer, sizeof buffer, format, &local);
    return buffer;
}

std::filesystem::path write_report(const std::string& kind, const std::string& detail) {
    std::error_code error;
    const auto folder = report_folder();
    std::filesystem::create_directories(folder, error);
    const auto path = folder / ("stellar-" + timestamp("%Y%m%d-%H%M%S") + "-" + kind + ".txt");
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return {};

    char exe[4096] = {};
    const auto length = ::readlink("/proc/self/exe", exe, sizeof exe - 1);
    std::ostringstream header;
    header << "Stellar " << kind << " report\n"
           << "time: " << timestamp("%Y-%m-%d %H:%M:%S %z") << "\n"
           << "pid: " << ::getpid() << "\n"
           << "executable: " << (length > 0 ? std::string(exe, static_cast<std::size_t>(length)) : "?") << "\n"
           << "resident memory: " << resident_mb() << " MB\n"
           << "uptime: " << Rget_time() << " s\n"
           << "detail: " << detail << "\n\n"
           << "UI thread backtrace (symbolize an offset with: addr2line -Cfipe <executable> <+offset>):\n";
    write_all(fd, header.str());

    trace_done.store(false);
    trace_fd.store(fd);
    if (pthread_kill(ui_thread, SIGUSR2) == 0) {
        for (int i = 0; i < 100 && !trace_done.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    trace_fd.store(-1);
    if (!trace_done.load()) write_all(fd, "(the UI thread did not answer the signal)\n");

    std::ostringstream recent;
    recent << "\nLast UI actions (oldest first, seconds since start):\n";
    const auto next = ring_next.load();
    const auto count = std::min<std::uint64_t>(next, kRingSize);
    for (std::uint64_t i = next - count; i < next; ++i) {
        const auto& entry = ring[i % kRingSize];
        char line[kEntrySize];
        std::memcpy(line, entry.text, kEntrySize);
        line[kEntrySize - 1] = '\0';
        recent << "  " << entry.time << "  " << line << "\n";
    }
    if (count == 0) recent << "  (none)\n";
    write_all(fd, recent.str());
    ::close(fd);
    return path;
}

void answer(void* sequence) { answered.store(reinterpret_cast<std::uintptr_t>(sequence)); }

void watch(Options options) {
    using clock = std::chrono::steady_clock;
    std::uint64_t posted = 0;
    auto posted_at = clock::now();
    bool stall_reported = false;
    std::size_t next_memory_report = 2048;
    const auto stall = std::chrono::duration<double>(options.stall_seconds);
    while (running.load()) {
        {
            std::unique_lock lock(wake_mutex);
            wake.wait_for(lock, std::chrono::milliseconds(500), [] { return !running.load(); });
        }
        if (!running.load()) break;

        // Only one ping is in flight, so a stuck UI thread never piles up queued tasks.
        if (answered.load() == posted) {
            if (stall_reported) {
                stall_reported = false;
                note("watchdog: UI thread responsive again");
            }
            ++posted;
            posted_at = clock::now();
            Rtask_post(answer, reinterpret_cast<void*>(static_cast<std::uintptr_t>(posted)));
        } else if (!stall_reported && clock::now() - posted_at > stall) {
            stall_reported = true;
            const auto seconds = std::chrono::duration<double>(clock::now() - posted_at).count();
            write_report("unresponsive", "the UI thread has not run a frame for " + std::to_string(seconds) + " s");
        }

        const auto memory = resident_mb();
        if (options.memory_limit_mb > 0 && memory >= options.memory_limit_mb) {
            write_report("memory", "resident memory reached the " + std::to_string(options.memory_limit_mb) +
                         " MB limit; aborting so the OS keeps a core dump (coredumpctl list stellar-ide)");
            std::abort();
        }
        if (memory >= next_memory_report && (options.memory_limit_mb == 0 || next_memory_report < options.memory_limit_mb)) {
            write_report("memory", "resident memory passed " + std::to_string(next_memory_report) + " MB");
            next_memory_report *= 2;
        }
    }
}
#endif

} // namespace

std::filesystem::path report_folder() {
    if (const char* state = std::getenv("XDG_STATE_HOME"); state && *state) return std::filesystem::path(state) / "stellar" / "crash";
    if (const char* home = std::getenv("HOME"); home && *home) return std::filesystem::path(home) / ".local" / "state" / "stellar" / "crash";
    return std::filesystem::temp_directory_path() / "stellar-crash";
}

std::filesystem::path newest_report_since(std::filesystem::file_time_type since) {
    std::error_code error;
    std::filesystem::path newest;
    auto newest_time = since;
    for (const auto& entry : std::filesystem::directory_iterator(report_folder(), error)) {
        const auto time = entry.last_write_time(error);
        if (entry.path().filename().string().rfind("stellar-", 0) != 0) continue;
        if (!error && entry.is_regular_file(error) && time > newest_time) {
            newest_time = time;
            newest = entry.path();
        }
    }
    return newest;
}

void note(const char* what) {
    if (!what) return;
    const auto index = ring_next.fetch_add(1) % kRingSize;
    auto& entry = ring[index];
    entry.time = Rget_time();
    std::strncpy(entry.text, what, kEntrySize - 1);
    entry.text[kEntrySize - 1] = '\0';
}

void note(const std::string& what) { note(what.c_str()); }

void start(const Options& options) {
#ifdef __linux__
    if (running.load()) return;
    if (const char* enabled = std::getenv("STELLAR_WATCHDOG"); enabled && std::string(enabled) == "0") return;
    ui_thread = pthread_self();
    void* prime[1];
    backtrace(prime, 1);
    struct sigaction action {};
    action.sa_handler = on_trace_signal;
    action.sa_flags = SA_RESTART;
    sigemptyset(&action.sa_mask);
    sigaction(SIGUSR2, &action, nullptr);

    Options resolved = options;
    if (const char* limit = std::getenv("STELLAR_MEMORY_LIMIT_MB"); limit && *limit) {
        resolved.memory_limit_mb = static_cast<std::size_t>(std::strtoull(limit, nullptr, 10));
    } else if (resolved.memory_limit_mb == 0) {
        resolved.memory_limit_mb = std::min<std::size_t>(8192, physical_mb() * 6 / 10);
    }
    running.store(true);
    worker = std::thread(watch, resolved);
#else
    (void)options;
#endif
}

void stop() {
#ifdef __linux__
    if (!running.exchange(false)) return;
    wake.notify_all();
    if (worker.joinable()) worker.join();
#endif
}

} // namespace stellar::watchdog
