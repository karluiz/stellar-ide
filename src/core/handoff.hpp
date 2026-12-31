#pragma once

#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace stellar {

// `stellar .` in a terminal reaches the Stellar already open through a socket of this user:
// $XDG_RUNTIME_DIR/stellar-ide.sock, or one in the temporary folder named after the user.
std::filesystem::path handoff_socket();

// Sends a folder to the open window ("" only brings it to the front). False when none answers.
bool hand_off(const std::filesystem::path& folder, const std::filesystem::path& socket = handoff_socket());
// Whether a window is listening.
bool handoff_ready(const std::filesystem::path& socket = handoff_socket());

// The open window's end. The first window listens; a second one leaves the socket to it.
class HandoffListener {
public:
    ~HandoffListener();
    // `arrived` is called from the listening thread when something was received.
    bool start(std::function<void()> arrived, std::filesystem::path socket = handoff_socket());
    // The folders received since the last call, in order.
    std::vector<std::string> take();

private:
    void listen();
    std::filesystem::path path_;
    std::function<void()> arrived_;
    std::thread thread_;
    std::mutex mutex_;
    std::vector<std::string> received_;
    int socket_ = -1;
    int stop_[2] = {-1, -1};
};

// What was typed after `stellar`: a folder (the current one for "."), or none. Nothing for flags and
// subcommands, which belong to stellar-ide itself. `error` says what is wrong with the folder.
// `stellar solo [FOLDER]` asks for a chat on solo's wall that works in the folder (the current one
// when none is given) instead of the folder as a workspace.
struct ShellRequest {
    std::filesystem::path folder;
    std::string error;
    bool solo = false;
    // What is handed to the open window: the folder, with "solo:" before it for a chat in solo.
    std::filesystem::path wire() const { return solo ? std::filesystem::path("solo:" + folder.string()) : folder; }
};
std::optional<ShellRequest> shell_request(const std::vector<std::string>& arguments, const std::filesystem::path& here);

} // namespace stellar
