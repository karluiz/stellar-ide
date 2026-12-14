#include "remote_internal.hpp"

namespace stellar {

using namespace remote_detail;
using json = nlohmann::json;

void DeviceRegistry::load() {
    devices_.clear();
    port_ = default_server_port;
    std::error_code error;
    if (!std::filesystem::is_regular_file(file_, error)) return;
    try {
        const auto data = json::parse(read_file(file_));
        port_ = data.value("port", default_server_port);
        for (const auto& item : data.value("devices", json::array())) {
            PairedDevice device{item.value("name", ""), item.value("token", ""), item.value("created_at", std::int64_t{0}),
                                item.value("last_seen", std::int64_t{0})};
            if (!device.name.empty() && device.token.size() >= 16) devices_.push_back(device);
        }
        // server.json from before devices: one shared token.
        if (const auto legacy = data.value("token", ""); legacy.size() >= 16 && devices_.empty()) {
            devices_.push_back({"First device", legacy, 0, 0});
        }
    } catch (const std::exception&) {
    }
}

void DeviceRegistry::save() const {
    json devices = json::array();
    for (const auto& device : devices_) {
        devices.push_back({{"name", device.name}, {"token", device.token}, {"created_at", device.created_at}, {"last_seen", device.last_seen}});
    }
    write_file(file_, json{{"port", port_}, {"devices", devices}}.dump(2) + "\n");
    ::chmod(file_.c_str(), 0600);
}

template <typename Change>
void DeviceRegistry::change(Change change) {
    std::filesystem::create_directories(file_.parent_path());
    const auto lock_path = file_.string() + ".lock";
    const int lock = ::open(lock_path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock >= 0) ::flock(lock, LOCK_EX);
    try {
        load();
        change();
        save();
    } catch (...) {
        if (lock >= 0) ::close(lock);
        throw;
    }
    if (lock >= 0) ::close(lock);  // closing releases the flock
}

PairedDevice DeviceRegistry::pair(const std::string& requested) {
    PairedDevice device;
    change([&] {
    auto name = requested.empty() ? std::string("Device") : requested;
    const auto taken = [&](const std::string& candidate) {
        return std::any_of(devices_.begin(), devices_.end(), [&](const auto& device) { return device.name == candidate; });
    };
    for (int n = 2; taken(name); ++n) name = (requested.empty() ? std::string("Device") : requested) + " " + std::to_string(n);
    device = {name, random_token(), static_cast<std::int64_t>(std::time(nullptr)), 0};
    devices_.push_back(device);
    });
    return device;
}

bool DeviceRegistry::unpair(const std::string& name) {
    bool removed = false;
    change([&] {
        const auto before = devices_.size();
        std::erase_if(devices_, [&](const auto& device) { return device.name == name; });
        removed = devices_.size() != before;
    });
    return removed;
}

const PairedDevice* DeviceRegistry::match(const std::string& token) const {
    const PairedDevice* found = nullptr;
    for (const auto& device : devices_) if (same_secret(token, device.token)) found = &device;  // no early exit
    return found;
}

void DeviceRegistry::touch(const std::string& name) {
    change([&] {
        for (auto& device : devices_) if (device.name == name) device.last_seen = static_cast<std::int64_t>(std::time(nullptr));
    });
}

} // namespace stellar
