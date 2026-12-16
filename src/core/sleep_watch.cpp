#include "sleep_watch.hpp"

#include <cstdint>
#include <utility>

#ifdef __linux__
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#endif

namespace stellar {

#ifdef __linux__
namespace {

// The part of libdbus that is used, loaded when it is there (its ABI is stable since 1.0).
struct Bus {
    struct Error {
        const char* name = nullptr;
        const char* message = nullptr;
        unsigned int flags = 0;
        void* padding = nullptr;
    };
    void (*error_init)(Error*) = nullptr;
    void (*error_free)(Error*) = nullptr;
    void* (*get_private)(int, Error*) = nullptr;
    void (*add_match)(void*, const char*, Error*) = nullptr;
    void (*exit_on_disconnect)(void*, std::uint32_t) = nullptr;
    void (*close)(void*) = nullptr;
    void (*unref)(void*) = nullptr;
    std::uint32_t (*read_write)(void*, int) = nullptr;
    void* (*pop)(void*) = nullptr;
    std::uint32_t (*descriptor)(void*, int*) = nullptr;
    void* (*call)(const char*, const char*, const char*, const char*) = nullptr;
    void* (*send_and_wait)(void*, void*, int, Error*) = nullptr;
    std::uint32_t (*append)(void*, int, ...) = nullptr;
    std::uint32_t (*arguments)(void*, Error*, int, ...) = nullptr;
    std::uint32_t (*is_signal)(void*, const char*, const char*) = nullptr;
    void (*message_unref)(void*) = nullptr;
    bool loaded = false;

    Bus() {
        void* library = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
        if (!library) return;
        loaded = true;
        const auto load = [&](auto& function, const char* name) {
            function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(dlsym(library, name));
            if (!function) loaded = false;
        };
        load(error_init, "dbus_error_init");
        load(error_free, "dbus_error_free");
        load(get_private, "dbus_bus_get_private");
        load(add_match, "dbus_bus_add_match");
        load(exit_on_disconnect, "dbus_connection_set_exit_on_disconnect");
        load(close, "dbus_connection_close");
        load(unref, "dbus_connection_unref");
        load(read_write, "dbus_connection_read_write");
        load(pop, "dbus_connection_pop_message");
        load(descriptor, "dbus_connection_get_unix_fd");
        load(call, "dbus_message_new_method_call");
        load(send_and_wait, "dbus_connection_send_with_reply_and_block");
        load(append, "dbus_message_append_args");
        load(arguments, "dbus_message_get_args");
        load(is_signal, "dbus_message_is_signal");
        load(message_unref, "dbus_message_unref");
    }
};

const Bus& bus() {
    static const Bus loaded;
    return loaded;
}

constexpr int kSystemBus = 1;
constexpr char kManager[] = "org.freedesktop.login1.Manager";

} // namespace

SleepWatch::~SleepWatch() {
    if (thread_.joinable()) {
        ::close(stop_[1]);
        thread_.join();
        ::close(stop_[0]);
    }
    ready();
}

void SleepWatch::ready() {
    if (const int moment = moment_.exchange(-1); moment >= 0) ::close(moment);
}

bool SleepWatch::start(std::function<void(bool)> changed, double patience) {
    if (thread_.joinable() || !bus().loaded || pipe2(stop_, O_CLOEXEC) != 0) return false;
    changed_ = std::move(changed);
    // The bus is asked from the thread: one that is slow to answer does not hold the window back.
    thread_ = std::thread([this, patience] {
        Bus::Error error;
        bus().error_init(&error);
        void* connection = bus().get_private(kSystemBus, &error);
        bus().error_free(&error);
        if (!connection) return;
        bus().exit_on_disconnect(connection, 0);
        bus().add_match(connection, "type='signal',interface='org.freedesktop.login1.Manager',member='PrepareForSleep',path='/org/freedesktop/login1'", &error);
        bus().error_free(&error);
        if (ask_for_a_moment(connection)) watch(connection, patience);
        bus().close(connection);
        bus().unref(connection);
    });
    return true;
}

bool SleepWatch::ask_for_a_moment(void* connection) {
    void* message = bus().call("org.freedesktop.login1", "/org/freedesktop/login1", kManager, "Inhibit");
    if (!message) return false;
    const char* what = "sleep";
    const char* who = "Stellar";
    const char* why = "Finishing the frame on screen";
    const char* mode = "delay";
    bus().append(message, 's', &what, 's', &who, 's', &why, 's', &mode, 0);
    Bus::Error error;
    bus().error_init(&error);
    void* reply = bus().send_and_wait(connection, message, 3000, &error);
    bus().message_unref(message);
    int moment = -1;
    if (reply) {
        if (!bus().arguments(reply, &error, 'h', &moment, 0)) moment = -1;
        bus().message_unref(reply);
    }
    bus().error_free(&error);
    if (moment < 0) return false;
    fcntl(moment, F_SETFD, FD_CLOEXEC);   // an agent holding it would delay every sleep
    if (const int before = moment_.exchange(moment); before >= 0) ::close(before);
    return true;
}

void SleepWatch::watch(void* connection, double patience) {
    int descriptor = -1;
    bus().descriptor(connection, &descriptor);
    bool sleeping = false;
    for (;;) {
        pollfd waiting[2] = {{descriptor, POLLIN, 0}, {stop_[0], POLLIN, 0}};
        // (this clock stands still while the computer sleeps)
        const int count = poll(waiting, 2, sleeping ? static_cast<int>(patience * 1000.0) : -1);
        if (waiting[1].revents) break;
        const bool was_sleeping = sleeping;
        if (count == 0) sleeping = false;
        const bool connected = bus().read_write(connection, 0) != 0;
        while (void* message = bus().pop(connection)) {
            std::uint32_t about_to = 0;
            if (bus().is_signal(message, kManager, "PrepareForSleep") && bus().arguments(message, nullptr, 'b', &about_to, 0)) {
                // Two at once (a sleep and its end): both are told, in order.
                if (sleeping != (about_to != 0)) {
                    sleeping = about_to != 0;
                    changed_(sleeping);
                    if (!sleeping) ask_for_a_moment(connection);
                }
            }
            bus().message_unref(message);
        }
        if (count == 0 && was_sleeping && !sleeping) {
            changed_(false);
            ask_for_a_moment(connection);
        }
        if (!connected) {
            if (sleeping) changed_(false);
            break;
        }
    }
}

#else

SleepWatch::~SleepWatch() = default;
void SleepWatch::ready() {}
bool SleepWatch::start(std::function<void(bool)>, double) { return false; }

#endif

} // namespace stellar
