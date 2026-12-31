cmake_minimum_required(VERSION 3.20)
project(stellar_ide VERSION 0.1.0 LANGUAGES C CXX)

include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(RAVEN_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(RAVEN_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(RAVEN_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
# (the HTML preview in Files: it drives the Chromium-based browser that is installed)
set(RAVEN_BUILD_WEB ON CACHE BOOL "" FORCE)
add_subdirectory(third_party/Raven EXCLUDE_FROM_ALL)
set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_CONTRIB OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/yaml-cpp EXCLUDE_FROM_ALL)

find_program(GLSLANG_VALIDATOR glslangValidator REQUIRED)
find_package(SDL2 REQUIRED CONFIG)
set(STELLAR_IDE_PLANET_SHADER "${CMAKE_CURRENT_BINARY_DIR}/shaders/planet.spv")
add_custom_command(
    OUTPUT "${STELLAR_IDE_PLANET_SHADER}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders"
    COMMAND "${GLSLANG_VALIDATOR}" -V -I"${CMAKE_CURRENT_SOURCE_DIR}/third_party/Raven/include/raven/shaders"
            "${CMAKE_CURRENT_SOURCE_DIR}/ui/shaders/planet.frag" -o "${STELLAR_IDE_PLANET_SHADER}"
    DEPENDS ui/shaders/planet.frag third_party/Raven/include/raven/shaders/raven_effect.glsl
)
set(STELLAR_IDE_LIGHT_SHADER "${CMAKE_CURRENT_BINARY_DIR}/shaders/light.spv")
add_custom_command(
    OUTPUT "${STELLAR_IDE_LIGHT_SHADER}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders"
    COMMAND "${GLSLANG_VALIDATOR}" -V -I"${CMAKE_CURRENT_SOURCE_DIR}/third_party/Raven/include/raven/shaders"
            "${CMAKE_CURRENT_SOURCE_DIR}/ui/shaders/light.frag" -o "${STELLAR_IDE_LIGHT_SHADER}"
    DEPENDS ui/shaders/light.frag third_party/Raven/include/raven/shaders/raven_effect.glsl
)
set(STELLAR_IDE_FALL_SHADER "${CMAKE_CURRENT_BINARY_DIR}/shaders/fall.spv")
add_custom_command(
    OUTPUT "${STELLAR_IDE_FALL_SHADER}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders"
    COMMAND "${GLSLANG_VALIDATOR}" -V -I"${CMAKE_CURRENT_SOURCE_DIR}/third_party/Raven/include/raven/shaders"
            "${CMAKE_CURRENT_SOURCE_DIR}/ui/shaders/fall.frag" -o "${STELLAR_IDE_FALL_SHADER}"
    DEPENDS ui/shaders/fall.frag third_party/Raven/include/raven/shaders/raven_effect.glsl
)
add_custom_target(stellar_ide_planet_shader DEPENDS "${STELLAR_IDE_PLANET_SHADER}" "${STELLAR_IDE_LIGHT_SHADER}" "${STELLAR_IDE_FALL_SHADER}")

# The core: workspace, agents and their runs, threads, missions, Compare, Endurance, knowledge and
# the Tesseract document. It never includes a toolkit, so a headless server and the tests build on
# it alone; the desktop UI below is one client of it.
add_library(stellar_ide_core
    src/core/antigravity.cpp
    src/core/captain.cpp
    src/core/agent_maker.cpp
    src/core/solo.cpp
    src/core/store.cpp
    src/core/live.cpp
    src/core/voice.cpp
    src/core/catalog.cpp
    src/core/insignia.cpp
    src/core/commands.cpp
    src/core/chatter.cpp
    src/core/checkpoints.cpp
    src/core/claude.cpp
    src/core/compare.cpp
    src/core/composer.cpp
    src/core/diff.cpp
    src/core/encore.cpp
    src/core/endurance.cpp
    src/core/endurance_controller.cpp
    src/core/file_tree.cpp
    src/core/folders.cpp
    src/core/handoff.cpp
    src/core/knowledge.cpp
    src/core/markdown_lines.cpp
    src/core/code_outline.cpp
    src/core/review.cpp
    src/core/page_notes.cpp
    src/core/place.cpp
    src/core/missions.cpp
    src/core/new_project.cpp
    src/core/music.cpp
    src/core/milestone.cpp
    src/core/level.cpp
    src/core/soundmap.cpp
    src/core/builds.cpp
    src/core/ship.cpp
    src/core/story.cpp
    src/core/sprite.cpp
    src/core/studio.cpp
    src/core/direction.cpp
    src/core/handback.cpp
    src/core/codex.cpp
    src/core/spaces.cpp
    src/core/local_pages.cpp
    src/core/notifications.cpp
    src/core/pricing.cpp
    src/core/profile.cpp
    src/core/recall.cpp
    src/core/recovery.cpp
    src/core/remote.cpp
    src/core/remote_client.cpp
    src/core/automata.cpp
    src/core/sandbox.cpp
    src/core/egress.cpp
    src/core/terminal.cpp
    src/core/remote_devices.cpp
    src/core/remote_serve.cpp
    src/core/remote_server.cpp
    src/core/run_digest.cpp
    src/core/run_prompt.cpp
    src/core/scheduler_lock.cpp
    src/core/search_path.cpp
    src/core/service.cpp
    src/core/session.cpp
    src/core/sleep_watch.cpp
    src/core/shortcut_text.cpp
    src/core/tailscale.cpp
    src/core/tesseract_document.cpp
    src/core/tesseract_export.cpp
    src/core/threads.cpp
    src/core/turns.cpp
    src/core/universe.cpp
    src/core/update.cpp
    src/core/verification.cpp
    src/core/wake.cpp
    src/core/web_client.cpp
    src/core/websocket.cpp
    src/core/workspace.cpp
)
target_include_directories(stellar_ide_core PUBLIC src/core third_party)
# What a build knows about itself (src/core/update.hpp): its version, its commit, where releases are
# published and the key they are signed with. Without the key file a build never updates itself.
set(STELLAR_IDE_RELEASES_URL "https://github.com/karluiz/stellar-ide/releases" CACHE STRING "Where releases are published")
set(STELLAR_IDE_RELEASE_KEY_FILE "${CMAKE_CURRENT_SOURCE_DIR}/packaging/release-key.pub" CACHE FILEPATH "The public key releases are signed with")
if(NOT DEFINED STELLAR_IDE_COMMIT)
    execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE STELLAR_IDE_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()
set(STELLAR_IDE_RELEASE_KEY "")
if(EXISTS "${STELLAR_IDE_RELEASE_KEY_FILE}")
    file(STRINGS "${STELLAR_IDE_RELEASE_KEY_FILE}" STELLAR_IDE_RELEASE_KEY LIMIT_COUNT 1)
endif()
configure_file(src/core/build_info.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/build_info.hpp" @ONLY)
# Nebula's understanding of a game, in the binary (src/core/nebula/taxonomy.json).
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/core/nebula/taxonomy.json)
file(READ src/core/nebula/taxonomy.json NEBULA_TAXONOMY)
configure_file(src/core/nebula/taxonomy.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/nebula_taxonomy.hpp" @ONLY)
# The sprite skill, in the binary (ui/catalog/skills/sprite/SKILL.md): /sprite carries it when a workspace has no copy.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ui/catalog/skills/sprite/SKILL.md)
file(READ ui/catalog/skills/sprite/SKILL.md SPRITE_SKILL)
configure_file(src/core/sprite_skill.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/sprite_skill.hpp" @ONLY)
# And the score skill (ui/catalog/skills/score/SKILL.md), for /score.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ui/catalog/skills/score/SKILL.md)
file(READ ui/catalog/skills/score/SKILL.md SCORE_SKILL)
configure_file(src/core/score_skill.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/score_skill.hpp" @ONLY)
# And the look skill (ui/catalog/skills/look/SKILL.md), for /look.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ui/catalog/skills/look/SKILL.md)
file(READ ui/catalog/skills/look/SKILL.md LOOK_SKILL)
configure_file(src/core/look_skill.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/look_skill.hpp" @ONLY)
target_include_directories(stellar_ide_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(stellar_ide_core PUBLIC yaml-cpp)
# The store (src/core/store.cpp): an encrypted database per workspace. SQLCipher is SQLite whose whole file is
# ciphertext; libsecret keeps the key in the system keyring (without it the key comes from STELLAR_STORE_KEY).
find_package(PkgConfig REQUIRED)
pkg_check_modules(SQLCIPHER REQUIRED IMPORTED_TARGET sqlcipher)
target_link_libraries(stellar_ide_core PUBLIC PkgConfig::SQLCIPHER)
pkg_check_modules(LIBSECRET QUIET IMPORTED_TARGET libsecret-1)
if(LIBSECRET_FOUND)
    target_link_libraries(stellar_ide_core PUBLIC PkgConfig::LIBSECRET)
    target_compile_definitions(stellar_ide_core PRIVATE STELLAR_HAVE_LIBSECRET)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(stellar_ide_core PUBLIC pthread)
endif()

# The desktop UI: Raven widgets, canvases, the opening, platform glue and the UI watchdog.
add_library(stellar_ide_ui
    src/ui/living_light.cpp
    src/ui/memory.cpp
    src/ui/opening_audio.cpp
    src/ui/cue_audio.cpp
    src/ui/cue_player.cpp
    src/ui/app_milestones.cpp
    src/ui/app_rooms.cpp
    src/ui/app_builds.cpp
    src/ui/app_levels.cpp
    src/ui/app_story.cpp
    src/ui/app_ship.cpp
    src/ui/planet_art.cpp
    src/ui/platform.cpp
    src/ui/splash.cpp
    src/ui/tesseract.cpp
    src/ui/theme_gallery.cpp
    src/ui/empty_signs.cpp
    src/ui/nav_icons.cpp
    src/ui/app_code.cpp
    src/ui/app_place.cpp
    src/ui/app_review.cpp
    src/ui/app_watch.cpp
    src/ui/app_origin.cpp
    src/ui/agent_card.cpp
    src/ui/moments.cpp
    src/ui/run_orbit.cpp
    src/ui/app_note_rename.cpp
    src/ui/app_insignia.cpp
    src/ui/app_studio.cpp
    src/ui/app_game_steps.cpp
    src/ui/app_music.cpp
    src/ui/app_sprites.cpp
    src/ui/app_stage.cpp
    src/ui/app_voice.cpp
    src/ui/voice_local.cpp
    src/ui/app_direction.cpp
    src/ui/app_handback.cpp
    src/ui/app_proposal.cpp
    src/ui/app_knowledge_kinds.cpp
    src/ui/app_commands.cpp
    src/ui/app_take.cpp
    src/ui/captain_mark.cpp
    src/ui/crew_orbit.cpp
    src/ui/watchdog.cpp
)
add_dependencies(stellar_ide_ui stellar_ide_planet_shader)
target_compile_definitions(stellar_ide_ui PRIVATE STELLAR_IDE_BUILD_PLANET_SHADER="${STELLAR_IDE_PLANET_SHADER}"
    STELLAR_IDE_BUILD_LIGHT_SHADER="${STELLAR_IDE_LIGHT_SHADER}"
    STELLAR_IDE_BUILD_FALL_SHADER="${STELLAR_IDE_FALL_SHADER}")
target_include_directories(stellar_ide_ui PUBLIC src/ui)
target_link_libraries(stellar_ide_ui PUBLIC stellar_ide_core raven::raven raven::web SDL2::SDL2)
# Voice without Voxtype (macOS, Windows, a Linux without it): Stellar hears the microphone on this
# computer (src/ui/voice_local.cpp). With cargo and zlib the ear is tinyasr (third_party/tinyasr, its
# commit c2e03f2: a 38 MB download that writes as one speaks); else whisper.cpp where it is installed.
# Without either Stellar builds all the same, and voice is Voxtype's alone.
option(STELLAR_VOICE "Build Stellar's own dictation in (needs cargo and zlib, or whisper.cpp)" ON)
option(STELLAR_VOICE_TINYASR "Hear with tinyasr and not whisper.cpp where it can be built" ON)
if(STELLAR_VOICE)
    set(STELLAR_VOICE_EAR "")
    if(STELLAR_VOICE_TINYASR)
        find_program(STELLAR_CARGO cargo)
        find_package(ZLIB QUIET)
        find_package(Threads QUIET)
        if(STELLAR_CARGO AND ZLIB_FOUND AND Threads_FOUND)
            set(TINYASR_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tinyasr")
            if(MSVC)
                set(TINYASR_LIBRARY "${CMAKE_BINARY_DIR}/tinyasr/release/tinyasr.lib")
            else()
                set(TINYASR_LIBRARY "${CMAKE_BINARY_DIR}/tinyasr/release/libtinyasr.a")
            endif()
            file(GLOB_RECURSE TINYASR_FILES CONFIGURE_DEPENDS "${TINYASR_SOURCE}/src/*.rs")
            # It has no crates of its own, so it builds with no network. (No compiler cache either: one
            # that is named in the environment and not installed would stop the build.)
            add_custom_command(OUTPUT "${TINYASR_LIBRARY}"
                COMMAND "${CMAKE_COMMAND}" -E env RUSTC_WRAPPER= "CARGO_TARGET_DIR=${CMAKE_BINARY_DIR}/tinyasr"
                    "${STELLAR_CARGO}" build --release --offline --features c-api --manifest-path "${TINYASR_SOURCE}/Cargo.toml"
                DEPENDS ${TINYASR_FILES} "${TINYASR_SOURCE}/Cargo.toml"
                COMMENT "Building tinyasr" VERBATIM)
            add_custom_target(stellar_tinyasr DEPENDS "${TINYASR_LIBRARY}")
            add_dependencies(stellar_ide_ui stellar_tinyasr)
            target_include_directories(stellar_ide_ui PRIVATE "${TINYASR_SOURCE}/include")
            target_link_libraries(stellar_ide_ui PUBLIC "${TINYASR_LIBRARY}" ZLIB::ZLIB Threads::Threads ${CMAKE_DL_LIBS})
            if(WIN32)
                target_link_libraries(stellar_ide_ui PUBLIC ws2_32 userenv ntdll bcrypt)
            endif()
            target_compile_definitions(stellar_ide_ui PRIVATE STELLAR_VOICE=1 STELLAR_VOICE_TINY=1)
            set(STELLAR_VOICE_EAR "tinyasr")
            message(STATUS "Voice: tinyasr built in")
        endif()
    endif()
    if(NOT STELLAR_VOICE_EAR)
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(WHISPER QUIET IMPORTED_TARGET whisper)
        endif()
        if(TARGET PkgConfig::WHISPER)
            target_link_libraries(stellar_ide_ui PUBLIC PkgConfig::WHISPER)
            target_compile_definitions(stellar_ide_ui PRIVATE STELLAR_VOICE=1)
            message(STATUS "Voice: whisper.cpp ${WHISPER_VERSION} built in")
        else()
            message(STATUS "Voice: neither tinyasr nor whisper.cpp can be built in, Voxtype only")
        endif()
    endif()
endif()
if(APPLE)
    target_link_libraries(stellar_ide_ui PUBLIC "-framework AppKit" "-framework Carbon" "-framework CoreGraphics")
endif()

add_executable(stellar-ide src/ui/main.cpp src/ui/app.cpp src/ui/app_endurance.cpp src/ui/app_compare.cpp src/ui/app_encore.cpp src/ui/app_composer.cpp src/ui/app_paste.cpp src/ui/app_turn.cpp src/ui/app_chat_rail.cpp src/ui/app_reactions.cpp src/ui/app_fit.cpp src/ui/app_files.cpp src/ui/app_remote.cpp src/ui/app_automata.cpp src/ui/app_update.cpp src/ui/app_captain.cpp src/ui/app_agent_maker.cpp src/ui/app_solo.cpp src/ui/app_live.cpp src/ui/app_project.cpp src/ui/app_space.cpp src/ui/app_browse.cpp src/ui/app_terminal.cpp src/ui/app_canvas_pages.cpp src/ui/app_storage.cpp src/ui/app_notes.cpp src/ui/app_universe.cpp src/ui/controls.cpp)
target_link_libraries(stellar-ide PRIVATE stellar_ide_ui)
# Exported symbols let the watchdog's backtraces name the functions they pass through.
set_target_properties(stellar-ide PROPERTIES ENABLE_EXPORTS ON)
target_compile_definitions(stellar-ide PRIVATE
    STELLAR_IDE_UI_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui"
    STELLAR_IDE_BUILD_DIR="${CMAKE_BINARY_DIR}"
    STELLAR_IDE_KNOWLEDGE_BIN="${CMAKE_BINARY_DIR}/stellar-ide-knowledge"
    STELLAR_IDE_INSTALLED_UI_DIR="${CMAKE_INSTALL_FULL_DATADIR}/stellar-ide/ui"
    STELLAR_IDE_INSTALLED_KNOWLEDGE_BIN="${CMAKE_INSTALL_FULL_BINDIR}/stellar-ide-knowledge"
)

install(TARGETS stellar-ide RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# `stellar .` in a terminal: the same binary under a shorter name. Another program's `stellar` stays.
install(CODE [[
    set(link "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/bin/stellar")
    if(IS_SYMLINK "${link}" OR NOT EXISTS "${link}")
        set(target "stellar-ide")
        if(IS_SYMLINK "${link}")
            file(READ_SYMLINK "${link}" target)
        endif()
        if(target STREQUAL "stellar-ide")
            file(CREATE_LINK "stellar-ide" "${link}" SYMBOLIC)
        else()
            message(STATUS "Left ${link} alone: it belongs to another program")
        endif()
    else()
        message(STATUS "Left ${link} alone: it belongs to another program")
    endif()
]])
install(DIRECTORY ui/ DESTINATION ${CMAKE_INSTALL_DATADIR}/stellar-ide/ui)
# Live's voice (tools/live): the script that sets it up once, and the program it installs.
install(PROGRAMS tools/live/setup.sh tools/live/voice.py DESTINATION ${CMAKE_INSTALL_DATADIR}/stellar-ide/live)
install(FILES "${STELLAR_IDE_PLANET_SHADER}" "${STELLAR_IDE_LIGHT_SHADER}" "${STELLAR_IDE_FALL_SHADER}" DESTINATION ${CMAKE_INSTALL_DATADIR}/stellar-ide/ui/shaders)
install(FILES assets/stellar-ide.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/128x128/apps)
install(DIRECTORY assets/icons/ DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor)
install(FILES packaging/stellar-ide.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

# Stellar's core served to paired clients, with no window and no toolkit (see src/core/remote.hpp).
add_executable(stellar-ide-server src/core/server_main.cpp)
target_link_libraries(stellar-ide-server PRIVATE stellar_ide_core)
target_compile_definitions(stellar-ide-server PRIVATE
    STELLAR_IDE_KNOWLEDGE_BIN="${CMAKE_BINARY_DIR}/stellar-ide-knowledge"
    STELLAR_IDE_INSTALLED_KNOWLEDGE_BIN="${CMAKE_INSTALL_FULL_BINDIR}/stellar-ide-knowledge"
)
install(TARGETS stellar-ide-server RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

add_executable(stellar-ide-knowledge src/core/knowledge_main.cpp)
target_link_libraries(stellar-ide-knowledge PRIVATE stellar_ide_core)
install(TARGETS stellar-ide-knowledge RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# The store's six verbs for an agent in a terminal.
add_executable(stellar-ide-store src/core/store_main.cpp)
target_link_libraries(stellar-ide-store PRIVATE stellar_ide_core)
install(TARGETS stellar-ide-store RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

include(CTest)
if(BUILD_TESTING)
    add_executable(stellar-ide-core-tests tests/core_tests.cpp)
    target_link_libraries(stellar-ide-core-tests PRIVATE stellar_ide_core)
target_compile_definitions(stellar-ide-core-tests PRIVATE STELLAR_IDE_UI_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui")
    add_test(NAME stellar-ide-core-tests COMMAND stellar-ide-core-tests)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME stellar-ide-theme-contrast COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tests/theme_contrast.py)
        add_test(NAME stellar-ide-theme-roles COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tests/theme_roles.py)
    endif()
    add_executable(stellar-ide-service-tests tests/service_tests.cpp)
    target_link_libraries(stellar-ide-service-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-service-tests COMMAND stellar-ide-service-tests)
    add_executable(stellar-ide-captain-tests tests/captain_tests.cpp)
    target_link_libraries(stellar-ide-captain-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-captain-tests COMMAND stellar-ide-captain-tests)
    add_executable(stellar-ide-new-project-tests tests/new_project_tests.cpp)
    target_link_libraries(stellar-ide-new-project-tests PRIVATE stellar_ide_core)
    target_include_directories(stellar-ide-new-project-tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
    add_test(NAME stellar-ide-new-project-tests COMMAND stellar-ide-new-project-tests)
    add_executable(stellar-ide-local-pages-tests tests/local_pages_tests.cpp)
    target_link_libraries(stellar-ide-local-pages-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-local-pages-tests COMMAND stellar-ide-local-pages-tests)
    add_executable(stellar-ide-page-notes-tests tests/page_notes_tests.cpp)
    target_link_libraries(stellar-ide-page-notes-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-page-notes-tests COMMAND stellar-ide-page-notes-tests)
    add_executable(stellar-ide-universe-tests tests/universe_tests.cpp)
    target_link_libraries(stellar-ide-universe-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-universe-tests COMMAND stellar-ide-universe-tests)
    add_executable(stellar-ide-turns-tests tests/turns_tests.cpp)
    target_link_libraries(stellar-ide-turns-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-turns-tests COMMAND stellar-ide-turns-tests)
    add_executable(stellar-ide-sprite-tests tests/sprite_tests.cpp)
    target_link_libraries(stellar-ide-sprite-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-sprite-tests COMMAND stellar-ide-sprite-tests)
    add_executable(stellar-ide-music-tests tests/music_tests.cpp)
    target_link_libraries(stellar-ide-music-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-music-tests COMMAND stellar-ide-music-tests)
    add_executable(stellar-ide-story-tests tests/story_tests.cpp)
    target_link_libraries(stellar-ide-story-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-story-tests COMMAND stellar-ide-story-tests)
    add_executable(stellar-ide-level-tests tests/level_tests.cpp)
    target_link_libraries(stellar-ide-level-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-level-tests COMMAND stellar-ide-level-tests)
    add_executable(stellar-ide-builds-tests tests/builds_tests.cpp)
    target_link_libraries(stellar-ide-builds-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-builds-tests COMMAND stellar-ide-builds-tests)
    add_executable(stellar-ide-ship-tests tests/ship_tests.cpp)
    target_link_libraries(stellar-ide-ship-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-ship-tests COMMAND stellar-ide-ship-tests)
    add_executable(stellar-ide-store-tests tests/store_tests.cpp)
    target_link_libraries(stellar-ide-store-tests PRIVATE stellar_ide_core)
    add_test(NAME store COMMAND stellar-ide-store-tests)
    add_executable(stellar-ide-automata-tests tests/automata_tests.cpp)
    target_link_libraries(stellar-ide-automata-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-automata-tests COMMAND stellar-ide-automata-tests)
    add_executable(stellar-ide-remote-tests tests/remote_tests.cpp)
    target_link_libraries(stellar-ide-remote-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-remote-tests COMMAND stellar-ide-remote-tests)
    add_executable(stellar-ide-update-tests tests/update_tests.cpp)
    target_link_libraries(stellar-ide-update-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-update-tests COMMAND stellar-ide-update-tests)
    add_executable(stellar-ide-ui-tests tests/ui_tests.cpp)
    target_link_libraries(stellar-ide-ui-tests PRIVATE stellar_ide_ui)
    add_test(NAME stellar-ide-ui-tests COMMAND stellar-ide-ui-tests)
    add_executable(stellar-ide-endurance-tests tests/endurance_tests.cpp)
    target_link_libraries(stellar-ide-endurance-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-endurance-tests COMMAND stellar-ide-endurance-tests)
    add_executable(stellar-ide-endurance-runtime-tests tests/endurance_runtime_tests.cpp)
    target_link_libraries(stellar-ide-endurance-runtime-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-endurance-runtime-tests COMMAND stellar-ide-endurance-runtime-tests)
    add_executable(stellar-ide-compare-runtime-tests tests/compare_runtime_tests.cpp)
    target_link_libraries(stellar-ide-compare-runtime-tests PRIVATE stellar_ide_core)
    add_test(NAME stellar-ide-compare-runtime-tests COMMAND stellar-ide-compare-runtime-tests)
endif()
