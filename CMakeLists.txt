cmake_minimum_required(VERSION 3.20)
project(stellar_ide VERSION 0.1.0 LANGUAGES C CXX)

include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(RAVEN_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(RAVEN_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(RAVEN_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(RAVEN_BUILD_WEB OFF CACHE BOOL "" FORCE)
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
add_custom_target(stellar_ide_planet_shader DEPENDS "${STELLAR_IDE_PLANET_SHADER}")

add_library(stellar_ide_core
    src/checkpoints.cpp
    src/compare.cpp
    src/claude.cpp
    src/composer.cpp
    src/diff.cpp
    src/encore.cpp
    src/endurance.cpp
    src/endurance_controller.cpp
    src/file_tree.cpp
    src/knowledge.cpp
    src/memory.cpp
    src/missions.cpp
    src/notifications.cpp
    src/opening_audio.cpp
    src/planet_art.cpp
    src/pricing.cpp
    src/profile.cpp
    src/recall.cpp
    src/recovery.cpp
    src/run_digest.cpp
    src/catalog.cpp
    src/chatter.cpp
    src/session.cpp
    src/shortcut_text.cpp
    src/splash.cpp
    src/theme_gallery.cpp
    src/tesseract.cpp
    src/tesseract_export.cpp
    src/threads.cpp
    src/verification.cpp
    src/workspace.cpp
    src/platform.cpp
    src/watchdog.cpp
)
add_dependencies(stellar_ide_core stellar_ide_planet_shader)
target_compile_definitions(stellar_ide_core PRIVATE STELLAR_IDE_BUILD_PLANET_SHADER="${STELLAR_IDE_PLANET_SHADER}")
target_include_directories(stellar_ide_core PUBLIC src third_party)
target_link_libraries(stellar_ide_core PUBLIC raven::raven SDL2::SDL2 yaml-cpp)
if(UNIX AND NOT APPLE)
    target_link_libraries(stellar_ide_core PUBLIC pthread)
endif()
if(APPLE)
    target_link_libraries(stellar_ide_core PUBLIC "-framework AppKit" "-framework Carbon" "-framework CoreGraphics")
endif()

add_executable(stellar-ide src/main.cpp src/app.cpp src/app_endurance.cpp src/app_compare.cpp src/app_encore.cpp src/app_composer.cpp src/app_chat_rail.cpp src/app_reactions.cpp src/app_fit.cpp)
target_link_libraries(stellar-ide PRIVATE stellar_ide_core)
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
install(DIRECTORY ui/ DESTINATION ${CMAKE_INSTALL_DATADIR}/stellar-ide/ui)
install(FILES "${STELLAR_IDE_PLANET_SHADER}" DESTINATION ${CMAKE_INSTALL_DATADIR}/stellar-ide/ui/shaders)
install(FILES assets/stellar-ide.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/128x128/apps)
install(DIRECTORY assets/icons/ DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor)
install(FILES packaging/stellar-ide.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

add_executable(stellar-ide-knowledge src/knowledge_main.cpp)
target_link_libraries(stellar-ide-knowledge PRIVATE stellar_ide_core)
install(TARGETS stellar-ide-knowledge RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

include(CTest)
if(BUILD_TESTING)
    add_executable(stellar-ide-core-tests tests/core_tests.cpp)
    target_link_libraries(stellar-ide-core-tests PRIVATE stellar_ide_core)
target_compile_definitions(stellar-ide-core-tests PRIVATE STELLAR_IDE_UI_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui")
    add_test(NAME stellar-ide-core-tests COMMAND stellar-ide-core-tests)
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
