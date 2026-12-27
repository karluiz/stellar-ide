#include "scheduler_lock.hpp"

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <fstream>
#include <sstream>

namespace stellar {

SchedulerLock::SchedulerLock(std::filesystem::path workspace_root, std::string who, std::string file)
    : path_(workspace_root / ".stellar" / file), file_(std::move(file)), who_(std::move(who)) {}

SchedulerLock::~SchedulerLock() { release(); }

bool SchedulerLock::try_acquire() {
    if (fd_ >= 0) return true;
    std::error_code error;
    std::filesystem::create_directories(path_.parent_path(), error);
    const int fd = ::open(path_.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return false;
    }
    const auto text = who_ + " (pid " + std::to_string(::getpid()) + ")\n";
    if (::ftruncate(fd, 0) == 0) {
        [[maybe_unused]] const auto written = ::pwrite(fd, text.data(), text.size(), 0);
    }
    fd_ = fd;
    return true;
}

void SchedulerLock::release() {
    if (fd_ < 0) return;
    [[maybe_unused]] const auto cleared = ::ftruncate(fd_, 0);
    ::flock(fd_, LOCK_UN);
    ::close(fd_);
    fd_ = -1;
}

std::string SchedulerLock::holder() const {
    std::ifstream file(path_);
    std::string line;
    std::getline(file, line);
    return line;
}

void SchedulerLock::rebind(std::filesystem::path workspace_root) {
    release();
    path_ = workspace_root / ".stellar" / file_;
}

} // namespace stellar
