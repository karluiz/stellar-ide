#pragma once

#include <filesystem>
#include <string>

namespace stellar {

// Scheduled missions fire from one process per workspace: the desktop app or a `stellar-ide serve`,
// whichever holds this lock (.stellar/scheduler.lock). Without it, both would launch the same
// scheduled run. The lock is an flock on an open file, so it is released when its holder exits,
// even after a crash; a second holder in the same process is refused too.
class SchedulerLock {
public:
    // `who` is written into the lock for the other processes to read ("Stellar on laptop").
    // `file` names the lock in .stellar/: the schedules' by default, "automata.lock" for the one that works on the goals.
    SchedulerLock(std::filesystem::path workspace_root, std::string who, std::string file = "scheduler.lock");
    ~SchedulerLock();
    SchedulerLock(const SchedulerLock&) = delete;
    SchedulerLock& operator=(const SchedulerLock&) = delete;

    // Takes the lock when it is free; true while this object holds it. Never waits.
    bool try_acquire();
    void release();
    bool held() const { return fd_ >= 0; }
    // Who holds the lock, as its holder described itself; empty when nobody does.
    std::string holder() const;
    // Follows the workspace to a new root, releasing the old lock.
    void rebind(std::filesystem::path workspace_root);

private:
    std::filesystem::path path_;
    std::string file_;
    std::string who_;
    int fd_ = -1;
};

} // namespace stellar
