#include "wake.hpp"

#include <atomic>

namespace stellar {
namespace {
std::atomic<WakeHandler> handler{nullptr};
} // namespace

void set_wake_handler(WakeHandler next) { handler.store(next); }

void wake() {
    if (const auto current = handler.load()) current();
}

} // namespace stellar
