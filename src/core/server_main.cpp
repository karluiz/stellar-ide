// stellar-ide-server: Stellar's core for one workspace with no window and no toolkit, for a
// headless machine (a dev box, a VM). Same options as `stellar-ide serve`.
#include "remote.hpp"

#include <filesystem>

int main(int argc, char** argv) {
    const std::filesystem::path installed = STELLAR_IDE_INSTALLED_KNOWLEDGE_BIN;
    const std::filesystem::path built = STELLAR_IDE_KNOWLEDGE_BIN;
    std::error_code error;
    return stellar::serve_main(argc - 1, argv + 1, std::filesystem::exists(installed, error) ? installed : built);
}
