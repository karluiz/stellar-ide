#pragma once

#include <atomic>
#include <functional>
#include <thread>

namespace stellar {

// Tells the app that the computer is about to sleep, and that it woke up. It asks logind (the
// system bus) for a moment before each sleep, so the GPU can be left idle: a frame on its way when
// the computer sleeps may never finish, and some drivers then never return from a call.
//
// Linux with libdbus and logind; elsewhere start() returns false and nothing is ever told.
class SleepWatch {
public:
    SleepWatch() = default;
    SleepWatch(const SleepWatch&) = delete;
    SleepWatch& operator=(const SleepWatch&) = delete;
    ~SleepWatch();

    // `changed(true)` before a sleep, `changed(false)` after it, on the thread of the watch. Also
    // `changed(false)` when a sleep that was announced has not come after `patience` seconds awake.
    bool start(std::function<void(bool sleeping)> changed, double patience = 30.0);
    // The app is ready: the computer need not wait for it any more. Any thread.
    void ready();

private:
    void watch(void* connection, double patience);
    bool ask_for_a_moment(void* connection);

    std::function<void(bool)> changed_;
    std::atomic<int> moment_{-1};   // while this descriptor is open, the sleep waits (logind: 5 s at most)
    int stop_[2] = {-1, -1};
    std::thread thread_;
};

} // namespace stellar
