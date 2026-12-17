// stellar-ide-server: Stellar's core for one workspace with no window and no toolkit, for a
// headless machine (a dev box, a VM). Same options as `stellar-ide serve`.
#include "remote.hpp"
#include "update.hpp"

#include <filesystem>
#include <iostream>

int main(int argc, char** argv) {
    const std::string first = argc > 1 ? argv[1] : "";
    if (first == "--version") {
        std::cout << "Stellar " << stellar::version_text() << "\n";
        return 0;
    }
    if (first == "update") return stellar::update_main(argc - 2, argv + 2);
    const std::filesystem::path installed = STELLAR_IDE_INSTALLED_KNOWLEDGE_BIN;
    const std::filesystem::path built = STELLAR_IDE_KNOWLEDGE_BIN;
    std::error_code error;
    stellar::hold_running_version(stellar::default_update_options());
    return stellar::serve_main(argc - 1, argv + 1,
        stellar::beside_executable("stellar-ide-knowledge", std::filesystem::exists(installed, error) ? installed : built));
}
