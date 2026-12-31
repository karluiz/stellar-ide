#include "session.hpp"
#include "solo.hpp"
#include "handoff.hpp"
#include "app.hpp"
#include "platform.hpp"
#include "remote.hpp"
#include "search_path.hpp"
#include "sleep_watch.hpp"
#include "update.hpp"
#include "wake.hpp"
#include "watchdog.hpp"

#include <vector>
#include <utility>
#include <sstream>
#include <limits>
#include <algorithm>
#include <Raven.h>
#include <raven/raven_vulkan.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <thread>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

// `stellar .`: hands the folder to the window already open, or starts one that outlives the terminal.
int open_from_shell(const stellar::ShellRequest& request, const char* name) {
    if (!request.error.empty()) {
        std::cerr << "stellar: " << request.error << "\n";
        return 1;
    }
    if (stellar::hand_off(request.wire())) return 0;
#ifndef __APPLE__
    const auto set = [](const char* variable) { const char* value = std::getenv(variable); return value && *value; };
    if (!set("WAYLAND_DISPLAY") && !set("DISPLAY")) {
        std::cerr << "stellar: there is no display to open a window on\n";
        return 1;
    }
#endif
    std::error_code error;
    auto binary = std::filesystem::read_symlink("/proc/self/exe", error);
    if (error && std::strchr(name, '/')) binary = std::filesystem::canonical(name, error);
    const std::string program = binary.empty() ? "stellar-ide" : binary.string(), folder = request.folder.string();
    const pid_t child = fork();
    if (child < 0) {
        std::cerr << "stellar: cannot start Stellar: " << std::strerror(errno) << "\n";
        return 1;
    }
    if (child == 0) {
        setsid();
        if (const int nowhere = open("/dev/null", O_RDWR); nowhere >= 0) for (const int stream : {0, 1, 2}) dup2(nowhere, stream);
        // (for a chat in solo the window starts where it was left, and is handed the folder once it listens)
        execlp(program.c_str(), "stellar-ide", folder.empty() || request.solo ? nullptr : folder.c_str(), nullptr);
        _exit(127);
    }
    // Back to the prompt once the window listens, so a second `stellar` finds it.
    for (int i = 0; i < 100; ++i) {
        int status = 0;
        if (waitpid(child, &status, WNOHANG) == child) {
            std::cerr << "stellar: Stellar could not start; run stellar-ide to see why\n";
            return 1;
        }
        if (stellar::handoff_ready()) {
            if (request.solo) stellar::hand_off(request.wire());
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return 0;
}

void on_error(RError code, RSeverity severity, const char* detail) {
    std::fprintf(stderr, "[Stellar] %s (%s): %s\n", Rerror_to_string(code), Rseverity_to_string(severity), detail);
}

void capture(Rid window, const char* path) {
    int width = 0, height = 0;
    uint8_t* pixels = Rwindow_capture(window, &width, &height);
    FILE* file = pixels ? std::fopen(path, "wb") : nullptr;
    if (!file) {
        Rpixels_free(pixels);
        return;
    }
    std::fprintf(file, "P6\n%d %d\n255\n", width, height);
    for (int i = 0; i < width * height; ++i) std::fwrite(pixels + i * 4, 1, 3, file);
    std::fclose(file);
    Rpixels_free(pixels);
}

// stellar-ide shot <document> <picture>: draws a Design canvas document to a PNG, on no screen, and
// leaves. Stellar runs it after each write of a run, so the agent can look at what it made.
int shot_main(const char* document, const char* picture) {
    int width = 0, height = 0;
    {
        // Measured once without fonts, for the size of the picture; drawn with them below.
        stellar::TesseractCanvas sizing;
        try { sizing.open(document); } catch (const std::exception&) { return 1; }
        sizing.plain_size(width, height);
    }
    setenv("RAVEN_HEADLESS", "1", 1);
    setenv("RAVEN_SCALE", "1", 1);
    setenv("RAVEN_SIZE", (std::to_string(width) + "x" + std::to_string(height)).c_str(), 1);
    unsetenv("RAVEN_SCRIPT");
    unsetenv("RAVEN_SNAP");
    Rerror_set_callback(on_error);
    RInitDesc desc{};
    desc.backend = R_BACKEND_VULKAN;
    desc.app_name = "Stellar";
    if (!Rinit_ex(&desc)) return 1;
    int result = 1;
    {
        const auto theme = stellar::ui_dir() / "themes" / "earth-planet.xml";
        if (Rtheme_load(theme.c_str())) Rtheme_use("EarthPlanet");
        stellar::TesseractCanvas canvas;
        canvas.open(document);
        const std::string markup = "<Window Title=\"Stellar\" Width=\"" + std::to_string(width) + "\" Height=\"" + std::to_string(height) +
            "\"><Custom Name=\"shot\"/></Window>";
        const Rid window = Rwindow_create_from_xml(markup.c_str(), markup.size());
        if (window != R_INVALID_ID) {
            Rcustom_set_paint_callback(Rwidget_find(window, "shot"), [](Rid, RPainter* painter, float wide, float high, void* user) {
                static_cast<stellar::TesseractCanvas*>(user)->paint_plain(painter, wide, high);
            }, &canvas);
            Rwindow_show(window);
            for (int frame = 0; frame < 4; ++frame) {
                Rwidget_invalidate(Rwidget_find(window, "shot"));
                Rwait_frame(0.02);
            }
            int wide = 0, high = 0;
            if (uint8_t* pixels = Rwindow_capture(window, &wide, &high)) {
                // Written beside and moved into place, so a reader never meets half a picture.
                const std::string beside = std::string(picture) + ".part.png";
                if (Rimage_save_png(beside.c_str(), pixels, wide, high)) {
                    std::error_code error;
                    std::filesystem::rename(beside, picture, error);
                    if (!error) result = 0;
                }
                Rpixels_free(pixels);
            }
        }
    }
    Rshutdown();
    return result;
}

std::atomic<bool> quit_requested{false};
std::atomic<bool> main_loop_finished{false};

// SIGINT and SIGTERM are blocked process-wide and received by one thread, which asks the main loop
// to quit. A default-action kill would skip the App destructor, leaving agent process groups
// running in the workspace and pending saves unwritten. Child processes restore the default mask.
void handle_termination_signals() {
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);
    std::thread([signals] {
        int received = 0;
        while (sigwait(&signals, &received) == 0) {
            if (quit_requested.exchange(true)) std::_Exit(128 + received); // second signal: stop now
            // Rquit is thread-safe and also ends nested loops such as an open file dialog, which
            // never return to the main loop's check below.
            Rquit(0);
            Rwake_up();
            // A UI thread stuck inside one frame never returns to the loop, so a single kill used to
            // do nothing. If the loop has not ended five seconds later, stop the process anyway.
            std::thread([received] {
                std::this_thread::sleep_for(std::chrono::seconds(5));
                if (!main_loop_finished.load()) {
                    std::fprintf(stderr, "Stellar did not quit within 5 s of signal %d; exiting now\n", received);
                    std::_Exit(128 + received);
                }
            }).detach();
        }
    }).detach();
}

// The computer is about to sleep (UI thread): nothing is drawn from here on and what was sent to the
// GPU is finished, then the sleep may come. A frame on its way when the computer sleeps can lose the
// signal it waits for (NVIDIA on Linux), and then never ends.
stellar::SleepWatch* sleep_watch = nullptr;

void before_sleep(void*) {
    stellar::watchdog::note("the computer is about to sleep");
    Rinject_app_event(R_APP_DID_PAUSE);
    // The GPU is done; the last picture is still on its way to the compositor.
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    if (sleep_watch) sleep_watch->ready();
}

void after_sleep(void*) {
    stellar::watchdog::note("the computer woke up");
    Rinject_app_event(R_APP_WILL_RESUME);
}

// The GPU driver does not return from a call: nothing can be drawn any more in this process. The
// app closes as usual, which saves drafts and stops the agents, and then starts again in its place.
bool graphics_stuck = false;

// `updated`: the restart is into the release installed meanwhile, not out of a stuck driver.
[[noreturn]] void start_again(bool updated = false) {
    std::string binary;
#ifdef __linux__
    std::error_code error;
    binary = std::filesystem::read_symlink("/proc/self/exe", error).string();
    // An update replaced the file meanwhile: the new one takes over.
    if (const std::string gone = " (deleted)"; binary.ends_with(gone)) binary.resize(binary.size() - gone.size());
    // What the driver and the window system left open closes with the old program.
    for (const auto& entry : std::filesystem::directory_iterator("/proc/self/fd", error)) {
        if (const int descriptor = std::atoi(entry.path().filename().c_str()); descriptor > 2) fcntl(descriptor, F_SETFD, FD_CLOEXEC);
    }
#endif
    if (updated) binary = stellar::launch_path(stellar::default_update_options(), stellar::current_executable()).string();
    if (!binary.empty()) {
        setenv("STELLAR_IDE_RESTARTED", updated ? "update" : "1", 1);
        // No arguments: the session brings the tabs back, and a prompt given at the start is not sent twice.
        execl(binary.c_str(), "stellar-ide", nullptr);
    }
    std::_Exit(1);
}

void on_device_stuck(void*) {
    stellar::watchdog::note("the GPU driver is stuck: closing to start again");
    graphics_stuck = true;
    Rquit(1);
    // Closing must not hang on what is already broken.
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::seconds(10));
        start_again();
    }).detach();
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--version") {
        std::cout << "Stellar " << stellar::version_text() << "\n";
        return 0;
    }
    if (argc > 0 && std::filesystem::path(argv[0]).filename() == "stellar") {
        std::error_code error;
        const auto here = std::filesystem::current_path(error);
        if (const auto request = stellar::shell_request({argv + 1, argv + argc}, here)) return open_from_shell(*request, argv[0]);
    }
    // `stellar-ide serve …` runs the core for a workspace without a window (see remote.hpp).
    if (argc > 1 && std::string(argv[1]) == "serve") {
        std::error_code error;
        const std::filesystem::path installed = STELLAR_IDE_INSTALLED_KNOWLEDGE_BIN;
        stellar::hold_running_version(stellar::default_update_options());
        return stellar::serve_main(argc - 2, argv + 2, stellar::beside_executable("stellar-ide-knowledge",
            std::filesystem::exists(installed, error) ? installed : std::filesystem::path(STELLAR_IDE_KNOWLEDGE_BIN)));
    }
    if (argc > 1 && std::string(argv[1]) == "update") return stellar::update_main(argc - 2, argv + 2);
    if (argc > 3 && std::string(argv[1]) == "shot") return shot_main(argv[2], argv[3]);
    std::filesystem::path workspace = std::filesystem::current_path();
    bool workspace_given = false;
    std::string prompt;
    std::string draft;
    std::string workflow_task;
    std::filesystem::path open_file;
    std::optional<stellar::Harness> harness;
    std::optional<int> theme;
    std::optional<int> mode;
    bool watch = false;
    bool endurance = false;
    bool memory = false;
    bool tesseract = false;
    bool compare = false;
    bool demo = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--workspace" && i + 1 < argc) { workspace = argv[++i]; workspace_given = true; }
        else if (argument == "--prompt" && i + 1 < argc) prompt = argv[++i];
        else if (argument == "--draft" && i + 1 < argc) draft = argv[++i];
        else if (argument == "--workflow-task" && i + 1 < argc) workflow_task = argv[++i];
        else if (argument == "--open-file" && i + 1 < argc) open_file = argv[++i];
        else if (argument == "--theme" && i + 1 < argc) {
            const std::string value = argv[++i];
            if (value == "earth") theme = 12;
            else if (value == "earth-light") theme = 13;
            else if (value == "earth-glass") theme = 14;
            else if (value == "miller") theme = 3;
            else if (value == "miller-light") theme = 8;
            else if (value == "miller-glass") theme = 15;
            else if (value == "mann") theme = 4;
            else if (value == "mann-dark") theme = 9;
            else if (value == "mann-glass") theme = 16;
            else if (value == "edmunds") theme = 5;
            else if (value == "edmunds-dark") theme = 10;
            else if (value == "edmunds-glass") theme = 17;
            else if (value == "gargantua") theme = 6;
            else if (value == "gargantua-light") theme = 11;
            else if (value == "gargantua-glass") theme = 18;
            else if (value == "wormhole") theme = 19;
            else if (value == "wormhole-light") theme = 20;
            else if (value == "wormhole-glass") theme = 21;
            else {
                std::cerr << "Unknown theme: " << value << " (expected a supported planet variant, for example earth, mann-dark, or miller-glass)\n";
                return 2;
            }
        }
        else if (argument == "--harness" && i + 1 < argc) {
            const std::string value = argv[++i];
            if (value == "kimi") harness = stellar::Harness::KimiCode;
            else if (value == "copilot") harness = stellar::Harness::Copilot;
            else if (value == "codex") harness = stellar::Harness::Codex;
            else if (value == "grok") harness = stellar::Harness::Grok;
            else if (value == "cursor") harness = stellar::Harness::Cursor;
            else if (value == "antigravity") harness = stellar::Harness::Antigravity;
            else if (value == "claude") harness = stellar::Harness::ClaudeCode;
            else {
                std::cerr << "Unknown harness: " << value << " (expected claude, kimi, copilot, codex, grok, cursor or antigravity)\n";
                return 2;
            }
        }
        else if (argument == "--mode" && i + 1 < argc) {
            const std::string value = argv[++i];
            if (value == "build") mode = 0;
            else if (value == "ask") mode = 1;
            else if (value == "review") mode = 2;
            else {
                std::cerr << "Unknown mode: " << value << " (expected build, ask, or review)\n";
                return 2;
            }
        }
        else if (argument == "--watch") watch = true;
        else if (argument == "--endurance") endurance = true;
        else if (argument == "--memory") memory = true;
        else if (argument == "--tesseract") tesseract = true;
        else if (argument == "--compare") compare = true;
        else if (argument == "--demo") demo = true;
        else if (argument == "--help") {
            std::cout << "stellar [FOLDER]   open a folder in the Stellar already open, or start it\n"
                         "stellar solo [FOLDER]   a new chat in solo that works in the folder (this one when none is given)\n"
                         "stellar-ide [--workspace PATH] [--harness claude|kimi] [--mode build|ask|review] [--watch] [--endurance] [--memory] [--tesseract] [--compare] [--theme earth|earth-light|earth-glass|miller|miller-light|miller-glass|mann|mann-dark|mann-glass|edmunds|edmunds-dark|edmunds-glass|gargantua|gargantua-light|gargantua-glass|wormhole|wormhole-light|wormhole-glass] [--prompt TEXT] [--draft TEXT] [--workflow-task TEXT] [--open-file PATH] [--demo]\n";
            return 0;
        } else if (!argument.empty() && argument[0] != '-') {
            workspace = argument;
            workspace_given = true;
        }
    }
    // Started without a folder (the launcher does that, from the home directory): come back to the
    // tab that was open last, and never add the current directory as a workspace nobody asked for.
    // Solo is one desk now: the chats of the time it opened a folder a day come to it, and the tabs
    // that stood on one of those days stand on the desk. Before any workspace is open.
    if (!demo) {
        try {
            stellar::SessionStore session(stellar::SessionStore::default_file());
            session.load();
            if (stellar::solo_move_in(stellar::solo_home(), session)) session.save();
        } catch (const std::exception& error) {
            std::cerr << "Solo could not bring its earlier days to the desk: " << error.what() << "\n";
        }
    }
    if (!workspace_given && !demo) {
        stellar::SessionStore session(stellar::SessionStore::default_file());
        session.load();
        if (session.active() >= 0) workspace = session.tabs()[static_cast<std::size_t>(session.active())];
        else if (const auto start = stellar::SessionStore::start_place(); !start.empty()) {
            // Nothing was open before (a first launch): a place of Stellar's own, where the chat asks for a folder.
            std::error_code error;
            std::filesystem::create_directories(start, error);
            if (!error) workspace = start;
        }
    }
    if (!workflow_task.empty() && !prompt.empty()) {
        std::cerr << "--workflow-task and --prompt are mutually exclusive\n";
        return 2;
    }

    stellar::extend_search_path();
    handle_termination_signals();
    Rerror_set_callback(on_error);
    stellar::platform::prepare_windowing();
    RInitDesc desc{};
    desc.backend = R_BACKEND_VULKAN;
    desc.app_name = "Stellar";
    if (!Rinit_ex(&desc)) {
        std::cerr << "Cannot start Stellar. Check the display (Wayland or X11) and the Vulkan driver.\n";
        return 1;
    }
    // Agent output and other core work arriving on worker threads wakes Raven's event loop.
    stellar::set_wake_handler([] { Rwake_up(); });
    // Scrollbars show only while the content moves, over it: nothing re-wraps when they come and go.
    Rset_overlay_scrollbars(R_TRUE);
    RAccessibilitySettings accessibility;
    Raccessibility_get_system_settings(&accessibility);
    Raccessibility_set_reduce_motion(accessibility.reduce_motion);
    const std::filesystem::path ui_dir = stellar::ui_dir();
    static const char* theme_files[] = {
        "earth-planet.xml",
        "earth-planet-light.xml",
        "earth-planet-glass.xml",
        "miller-planet.xml",
        "miller-planet-light.xml",
        "miller-planet-glass.xml",
        "mann-planet.xml",
        "mann-planet-dark.xml",
        "mann-planet-glass.xml",
        "edmunds-planet.xml",
        "edmunds-planet-dark.xml",
        "edmunds-planet-glass.xml",
        "gargantua.xml",
        "gargantua-light.xml",
        "gargantua-glass.xml",
        "wormhole.xml",
        "wormhole-light.xml",
        "wormhole-glass.xml"
    };
    for (const auto* file : theme_files) {
        const auto path = ui_dir / "themes" / file;
        if (!Rtheme_load(path.c_str())) {
            Rshutdown();
            return 1;
        }
    }
    if (!Rtheme_use("EarthPlanet")) {
        Rshutdown();
        return 1;
    }

    const char* again = std::getenv("STELLAR_IDE_RESTARTED");
    const bool updated = again && std::string(again) == "update";
    const bool restarted = again && !updated;
    unsetenv("STELLAR_IDE_RESTARTED");
    int result = 0;
    bool restart = false;
    {
        stellar::App app(workspace, demo);
        if (!app.create()) {
            result = 1;
        } else {
            stellar::platform::fit_main_window_to_display();
            stellar::watchdog::start();
#ifdef __linux__
            // Once: a driver that fails again right after the start is not worth a loop.
            static bool just_restarted = restarted;
            Rset_device_stuck_callback([](void*) {
                if (just_restarted && Rget_time() < 60.0) {
                    std::fprintf(stderr, "Stellar: the GPU driver is stuck again right after the start; closing\n");
                    std::_Exit(1);
                }
                on_device_stuck(nullptr);
            }, nullptr);
#endif
            stellar::SleepWatch computer;
            sleep_watch = &computer;
            computer.start([](bool sleeping) { Rtask_post(sleeping ? before_sleep : after_sleep, nullptr); });
            if (harness) app.select_harness(*harness);
            if (mode) app.select_run_mode(*mode);
            if (watch) app.select_watch_checks(true);
            if (theme) app.select_theme(*theme);
            if (!open_file.empty()) app.open_code_file(open_file);
            if (!workflow_task.empty()) app.start_endurance_with_task(workflow_task);
            else if (endurance && prompt.empty()) app.open_endurance();
            else if (memory && prompt.empty()) app.open_memory();
            else if (tesseract && prompt.empty()) app.open_tesseract();
            else if (compare && prompt.empty()) app.open_compare();
            if (!prompt.empty()) {
                if (tesseract) app.start_tesseract_with_prompt(prompt);
                else app.start_with_prompt(prompt);
            }
            else if (!draft.empty()) app.draft_prompt(draft);
            else if (updated) Raction_fire("splash.skip", R_INVALID_ID);   // straight back to the work
            else if (!restarted && workflow_task.empty() && !memory && !tesseract && !compare) app.play_opening_score();
            // After the first view has set its own status, so the notice is the one left showing.
            app.announce_watchdog_reports(restarted);
            app.announce_update();
            stellar::HandoffListener shell;
            if (!demo) shell.start([] { Rwake_up(); });
            const auto answer_shell = [&] { for (const auto& folder : shell.take()) app.open_from_shell(folder); };
            // Unattended runs for tests and screenshots: STELLAR_IDE_FRAMES draws a number of frames,
            // STELLAR_IDE_RUN_MS runs for a time instead (frame pacing depends on the display), and
            // STELLAR_IDE_ACTIONS="1500:workspace.next,4000:nav.files" fires actions at the given
            // milliseconds. STELLAR_IDE_CAPTURE then writes the last frame as a binary PPM.
            const char* frames = std::getenv("STELLAR_IDE_FRAMES");
            const char* run_ms = std::getenv("STELLAR_IDE_RUN_MS");
            if (frames || run_ms) {
                std::vector<std::pair<long, std::string>> scripted;
                if (const char* actions = std::getenv("STELLAR_IDE_ACTIONS")) {
                    std::stringstream input(actions);
                    std::string item;
                    while (std::getline(input, item, ',')) {
                        const auto colon = item.find(':');
                        if (colon != std::string::npos) scripted.emplace_back(std::atol(item.substr(0, colon).c_str()), item.substr(colon + 1));
                    }
                    std::stable_sort(scripted.begin(), scripted.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                }
                const int count = frames ? std::atoi(frames) : std::numeric_limits<int>::max();
                const long limit = run_ms ? std::atol(run_ms) : std::numeric_limits<long>::max();
                const auto begin = std::chrono::steady_clock::now();
                size_t next = 0;
                for (int i = 0; i < count && Ris_running(); ++i) {
                    const long elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count();
                    if (elapsed >= limit) break;
                    while (next < scripted.size() && scripted[next].first <= elapsed) {
                        const auto& action = scripted[next++].second;
                        // Not an action of the app: the driver stays inside a call for ever (once, not again after the restart).
                        if (action == "gpu.stuck") { if (!restarted) Rvulkan_simulate_stuck(3600.0f); }
                        else Raction_fire(action.c_str(), R_INVALID_ID);
                    }
                    Rwindow_request_redraw(app.window());
                    Rwait_frame(0.02);
                    answer_shell();
                    // STELLAR_IDE_CAPTURE_FROM=ms also writes every frame after that time, up to 40,
                    // as CAPTURE.N.ppm: a transition can be checked frame by frame.
                    static int sequence_frames = 0;
                    if (const char* from = std::getenv("STELLAR_IDE_CAPTURE_FROM"); from && elapsed >= std::atol(from) && sequence_frames < 40) {
                        if (const char* path = std::getenv("STELLAR_IDE_CAPTURE")) {
                            capture(app.window(), (std::string(path) + "." + std::to_string(sequence_frames++) + ".ppm").c_str());
                        }
                    }
                }
                if (const char* path = std::getenv("STELLAR_IDE_CAPTURE")) capture(app.window(), path);
            } else {
                while (Rwait_frame(app.has_animation_frames() ? 1.0 / 30.0 : app.has_run_timers() ? 0.25 : -1.0)) {
                    if (quit_requested.load()) Rquit(0);
                    answer_shell();
                }
            }
            main_loop_finished.store(true);
            stellar::watchdog::stop();
            sleep_watch = nullptr;
            // An update still downloading must not wake a window that is closing.
            stellar::set_wake_handler(nullptr);
            restart = app.restart_requested();
        }
    }
    if (restart && !graphics_stuck && !quit_requested.load()) start_again(true);
    if (graphics_stuck && !quit_requested.load()) start_again();
    if (graphics_stuck) std::_Exit(1);
    main_loop_finished.store(true);
    stellar::watchdog::stop();
    Rshutdown();
    return result;
}
