cmake_minimum_required(VERSION 3.22)
project(AgentPet VERSION 0.23.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(AGENT_PET_PORTABLE_CORE "Build portable libraries and tests only (no application or native services)" OFF)
if(NOT AGENT_PET_PORTABLE_CORE AND NOT CMAKE_SYSTEM_NAME MATCHES "^(Linux|Darwin|Windows)$")
    message(FATAL_ERROR "The full Agent Pet application supports Linux, macOS and Windows. Use -DAGENT_PET_PORTABLE_CORE=ON for core libraries/tests.")
endif()
if(WIN32)
    # Wide Win32 APIs, without windows.h's min/max macros; sources are UTF-8.
    add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    if(MSVC)
        add_compile_options(/utf-8)
    endif()
endif()
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui)
get_target_property(agent_pet_qt_type Qt6::Core TYPE)
if(NOT AGENT_PET_PORTABLE_CORE AND agent_pet_qt_type STREQUAL "STATIC_LIBRARY")
    message(FATAL_ERROR "Release packaging requires shared Qt libraries so users can replace them under LGPLv3.")
endif()
find_package(ZLIB REQUIRED)
if(NOT AGENT_PET_PORTABLE_CORE)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network LinguistTools)
    if(NOT APPLE AND NOT WIN32)
        find_package(Qt6 6.5 REQUIRED COMPONENTS DBus)
        find_package(LibArchive REQUIRED)
        find_package(X11 REQUIRED)
        # Native Wayland through layer-shell (adr/0043); optional, and the pet falls back to XWayland without it.
        option(AGENT_PET_WAYLAND "Use native Wayland on compositors with layer-shell (needs LayerShellQt and libwayland-client)" ON)
        if(AGENT_PET_WAYLAND)
            find_package(LayerShellQt 6.6 QUIET)
            find_package(PkgConfig QUIET)
            if(PkgConfig_FOUND)
                pkg_check_modules(WAYLAND_CLIENT QUIET IMPORTED_TARGET wayland-client)
            endif()
            if(LayerShellQt_FOUND AND WAYLAND_CLIENT_FOUND)
                set(AGENT_PET_HAVE_WAYLAND ON)
                message(STATUS "Native Wayland (layer-shell) support: enabled")
            else()
                message(STATUS "Native Wayland (layer-shell) support: disabled (LayerShellQt or wayland-client not found)")
            endif()
        endif()
    endif()
endif()
qt_standard_project_setup()
include(GNUInstallDirs)

# Release builds pass -DAGENT_PET_REVISION=<git commit>; local builds say "local".
set(AGENT_PET_REVISION "local" CACHE STRING "Source revision shown in About")
configure_file(src/version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h" @ONLY)
# The cue vocabulary (docs/pets.md), embedded so the catalog needs no resource file to read it.
file(READ src/animation/cues.json PET_CUES)
configure_file(src/animation/cues.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/cues.h" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/animation/cues.json)
# The pet's own triggers and their built-in rules (docs/plugins.md), embedded the same way.
file(READ src/animation/triggers.json PET_TRIGGERS)
configure_file(src/animation/triggers.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/triggers.h" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/animation/triggers.json)

# Capture/codecs link independently of focus coordination and native activation.
qt_add_library(pet_host_capture STATIC src/hosts/context.cpp src/hosts/registry.cpp
    src/hosts/adapters/konsole.cpp src/hosts/adapters/tmux.cpp src/hosts/adapters/herdr.cpp src/hosts/adapters/generic.cpp)
target_include_directories(pet_host_capture PUBLIC src)
target_link_libraries(pet_host_capture PUBLIC Qt6::Core)
qt_add_library(pet_hosts STATIC src/hosts/focus_service.cpp
    src/hosts/adapters/tmux_focus.cpp src/hosts/adapters/herdr_focus.cpp src/hosts/adapters/daemon_clients.cpp
    src/platform/desktop/window_match.cpp)
target_include_directories(pet_hosts PUBLIC src)
target_link_libraries(pet_hosts PUBLIC pet_host_capture)
qt_add_library(pet_core STATIC
    src/sessions/state.cpp src/sessions/alerts.cpp src/sessions/presence.cpp src/sessions/recap.cpp src/sessions/process_watch.cpp
    src/settings/preferences.cpp src/providers/adapters.cpp src/providers/registry.cpp src/providers/extended_adapters.cpp)
target_include_directories(pet_core PUBLIC src)
target_link_libraries(pet_core PUBLIC Qt6::Core pet_host_capture)
# Todo lists in Markdown, one per project (docs/adr/0066-todo-lists.md).
qt_add_library(pet_todo STATIC src/todo/document.cpp src/todo/due.cpp src/todo/projects.cpp src/todo/schedule.cpp src/todo/store.cpp)
target_include_directories(pet_todo PUBLIC src)
target_link_libraries(pet_todo PUBLIC Qt6::Core)
# Which of the pet's competing behaviors may show (docs/adr/0031-behavior-runtime.md); no timers, no Player.
qt_add_library(pet_behavior STATIC src/behavior/runtime.cpp)
target_include_directories(pet_behavior PUBLIC src)
target_link_libraries(pet_behavior PUBLIC Qt6::Core)
# Direct agent interactions (docs/design/agent-interactions-spec.md): models, request state machine,
# command arbitration and the bounded store. Qt Core only, so it tests without a display or a socket.
qt_add_library(pet_interactions STATIC
    src/interactions/model.cpp src/interactions/frame.cpp src/interactions/service.cpp src/interactions/host.cpp
    src/interactions/bridge_launcher.cpp)
target_include_directories(pet_interactions PUBLIC src)
target_link_libraries(pet_interactions PUBLIC Qt6::Core)
qt_add_library(pet_animation STATIC
    src/packs/archive.cpp src/packs/installer.cpp src/packs/vpet_mod.cpp src/packs/steam_workshop.cpp
    src/animation/catalog.cpp src/animation/pet_library.cpp src/animation/local_pet.cpp src/animation/player.cpp src/animation/ambient.cpp src/animation/activity.cpp
    src/animation/mood.cpp src/animation/easter_eggs.cpp src/animation/stage.cpp src/animation/plugins.cpp src/animation/event_rules.cpp)
qt_add_resources(pet_animation vpet_conversion PREFIX "/vpet-conversion"
    FILES assets/vpet/animations.json src/animation/cues.json)
target_include_directories(pet_animation PUBLIC src PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(pet_animation PUBLIC Qt6::Gui pet_behavior pet_core ZLIB::ZLIB)

if(NOT AGENT_PET_PORTABLE_CORE)
# Every pet folder under assets/ (docs/pets.md): one stable pack per frame folder, so additions never repack
# unrelated artwork, and the small index (artwork.rcc) of every pet's metadata, catalog, preview and packs.
include(cmake/pets.cmake)
# VPet is the only pet in the application source; gallery pets load from user folders.
add_pets(pet_artwork SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/assets" OUTPUT "${CMAKE_CURRENT_BINARY_DIR}" INSTALL)
file(GLOB pet_notices CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "licenses/*")
list(APPEND pet_notices THIRD_PARTY_NOTICES.md LICENSE NOTICE)
# Translations. English is the source language; each .ts compiles to a .qm embedded at :/i18n/ in every
# binary that links pet_i18n. `cmake --build build --target update_translations` refreshes the .ts files
# from all sources (both platforms', so the result does not depend on where it runs).
qt_add_library(pet_i18n STATIC src/i18n/language.cpp)
target_include_directories(pet_i18n PUBLIC src)
target_link_libraries(pet_i18n PUBLIC Qt6::Core)
set(pet_ts_files translations/agent-pet_vi.ts)
file(GLOB_RECURSE pet_translated_sources CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "src/*.cpp" "src/*.h")
list(SORT pet_translated_sources)
qt_add_lupdate(pet_i18n TS_FILES ${pet_ts_files} SOURCES ${pet_translated_sources} OPTIONS -locations none -no-ui-lines -no-obsolete)
qt_add_lrelease(pet_i18n TS_FILES ${pet_ts_files} QM_FILES_OUTPUT_VARIABLE pet_qm_files)
qt_add_resources(pet_i18n pet_translations PREFIX "/i18n" BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES ${pet_qm_files})
qt_add_library(pet_sources STATIC src/packs/sources.cpp src/packs/updater.cpp)
target_include_directories(pet_sources PUBLIC src PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(pet_sources PUBLIC Qt6::Network pet_animation)
qt_add_library(pet_ui STATIC
    src/desktop/pet_window.cpp src/desktop/pack_controls.cpp src/desktop/vpet_import.cpp src/desktop/source_browser.cpp src/desktop/overlay.cpp
    src/desktop/pet_picker.cpp src/desktop/plugin_list.cpp src/desktop/restart.cpp
    src/desktop/touch.cpp src/desktop/wander.cpp src/desktop/wellness.cpp src/desktop/snooze.cpp src/desktop/alert_bubble.cpp src/desktop/monitor.cpp
    src/desktop/session_list.cpp src/desktop/quota_panel.cpp src/quota/service.cpp src/updates/controller.cpp
    src/desktop/conversation_text.cpp src/desktop/conversation_bubbles.cpp src/desktop/conversation_panel.cpp src/desktop/conversations.cpp
    src/desktop/todo_composer.cpp src/desktop/todo_note.cpp src/desktop/todo_menu.cpp src/desktop/todo_overview.cpp src/desktop/todo_panel.cpp
    src/desktop/todo_switcher.cpp src/desktop/todos.cpp)
target_include_directories(pet_ui PUBLIC src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(pet_ui PUBLIC Qt6::Widgets pet_sources pet_animation pet_events pet_updates pet_i18n pet_interactions Qt6::Network PRIVATE pet_native)
qt_add_resources(pet_ui pet_assets PREFIX "/" FILES ${pet_notices} packaging/agent-pet.png)
add_dependencies(pet_ui pet_artwork)
# Headless platform services shared by the hook and the pet: POSIX event transport, hook input,
# detached launch and the QProcess command runner, plus process inspection (/proc on Linux,
# sysctl on macOS) and login registration (XDG autostart on Linux, launchd on macOS). Windows
# has its own: a named-pipe transport, Toolhelp processes, CreateProcess and the Run key.
if(WIN32)
    set(pet_platform_sources src/platform/windows/event_transport.cpp src/platform/windows/hook_input.cpp
        src/platform/windows/hook_command.cpp src/platform/windows/launch.cpp src/platform/windows/login.cpp
        src/platform/windows/process.cpp src/platform/windows/headless.cpp src/platform/windows/session_identity.cpp)
elseif(APPLE)
    set(pet_platform_sources src/platform/posix/commands.cpp src/platform/posix/event_transport.cpp
        src/platform/posix/hook_input.cpp src/platform/posix/hook_command.cpp src/platform/posix/launch.cpp
        src/platform/macos/process.cpp src/platform/macos/headless.cpp src/platform/macos/login.cpp src/platform/macos/session_identity.cpp)
else()
    set(pet_platform_sources src/platform/posix/commands.cpp src/platform/posix/event_transport.cpp
        src/platform/posix/hook_input.cpp src/platform/posix/hook_command.cpp src/platform/posix/launch.cpp
        src/platform/linux/process.cpp src/platform/linux/headless.cpp src/platform/linux/input_method.cpp
        src/platform/linux/startup.cpp src/platform/linux/session_identity.cpp)
endif()
# The private bidirectional stream of the interaction protocol (Qt's local sockets: a Unix socket or a named pipe).
qt_add_library(pet_interaction_stream STATIC
    src/platform/local_stream/interaction_transport.cpp src/platform/local_stream/interaction_client.cpp)
target_include_directories(pet_interaction_stream PUBLIC src)
target_link_libraries(pet_interaction_stream PUBLIC Qt6::Network pet_interactions)
qt_add_library(pet_platform STATIC ${pet_platform_sources})
target_include_directories(pet_platform PUBLIC src)
target_link_libraries(pet_platform PUBLIC Qt6::Core)
# The Claude Code interaction bridge's hook runtime and session host (docs/adr/0049-claude-interaction-hooks.md).
qt_add_library(pet_claude_bridge STATIC src/providers/claude_hook.cpp src/providers/claude_host.cpp)
target_include_directories(pet_claude_bridge PUBLIC src)
target_link_libraries(pet_claude_bridge PUBLIC pet_events pet_platform pet_interaction_stream)
if(WIN32)
    target_link_libraries(pet_platform PRIVATE user32) # The hook reads the agent's console window.
endif()
if(AGENT_PET_HAVE_WAYLAND)
    target_sources(pet_platform PRIVATE src/platform/linux/layer_shell_probe.cpp)
    target_link_libraries(pet_platform PRIVATE PkgConfig::WAYLAND_CLIENT)
    target_compile_definitions(pet_platform PRIVATE AGENT_PET_HAVE_WAYLAND)
endif()
# Native desktop services and their composition (platform/native.h). On Linux: X11 and KWin backends,
# Konsole's D-Bus tab selection, pointer queries and the screen-lock watcher; only this target links
# X11 and D-Bus. On macOS: Core Graphics pointer and screen-lock queries, no window backend yet.
# On Windows: a Win32 window backend, pointer and screen-lock queries.
if(WIN32)
    qt_add_library(pet_native STATIC src/platform/windows/native.cpp)
    target_link_libraries(pet_native PUBLIC pet_hosts PRIVATE pet_platform Qt6::Gui user32)
elseif(APPLE)
    qt_add_library(pet_native STATIC src/platform/macos/native.cpp)
    target_link_libraries(pet_native PUBLIC pet_hosts PRIVATE pet_platform Qt6::Gui "-framework CoreGraphics" "-framework CoreFoundation")
else()
    qt_add_library(pet_native STATIC src/platform/linux/native.cpp
        src/platform/desktop/x11/connection.cpp src/platform/desktop/x11/pointer.cpp src/platform/desktop/x11/x11_desktop.cpp
        src/platform/desktop/kwin/kwin_desktop.cpp src/platform/desktop/screensaver/screen_lock.cpp
        src/platform/desktop/layer/layer_window.cpp
        src/hosts/adapters/konsole_dbus.cpp)
    target_link_libraries(pet_native PUBLIC pet_hosts PRIVATE pet_platform Qt6::Gui Qt6::DBus X11::X11)
    if(AGENT_PET_HAVE_WAYLAND)
        target_link_libraries(pet_native PRIVATE LayerShellQt::Interface PkgConfig::WAYLAND_CLIENT)
        target_compile_definitions(pet_native PRIVATE AGENT_PET_HAVE_WAYLAND)
    endif()
endif()
target_include_directories(pet_native PUBLIC src)
# Headless code shared by the pet and its display-free commands (hook, integration, autostart).
file(READ src/providers/opencode-plugin.js OPENCODE_PLUGIN)
file(READ src/providers/opencode-plugin-0.23.js OPENCODE_023_PLUGIN)
file(READ src/providers/opencode-plugin-0.18.js OPENCODE_PREVIOUS_PLUGIN)
file(READ src/providers/opencode-plugin-legacy.js OPENCODE_LEGACY_PLUGIN)
configure_file(src/providers/opencode_plugin.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/opencode_plugin.h" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    src/providers/opencode-plugin.js src/providers/opencode-plugin-0.23.js src/providers/opencode-plugin-0.18.js
    src/providers/opencode-plugin-legacy.js)
qt_add_library(pet_events STATIC src/ipc/local.cpp src/ipc/todo_command.cpp src/ipc/session_store.cpp src/ipc/autostart.cpp src/providers/integrations.cpp
    src/providers/claude_registration.cpp)
target_include_directories(pet_events PUBLIC src PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(pet_events PUBLIC pet_core pet_todo PRIVATE pet_platform)
if(WIN32)
    # Verified setup programs install Windows upgrades.
    qt_add_library(pet_update_platform STATIC src/platform/windows/update_install.cpp src/platform/windows/update_layout.cpp)
    target_link_libraries(pet_update_platform PUBLIC Qt6::Core)
elseif(APPLE)
    # Releases are announced and downloaded manually; nothing is extracted or installed in place.
    qt_add_library(pet_update_platform STATIC src/platform/macos/update_install.cpp src/platform/macos/update_layout.cpp)
    target_link_libraries(pet_update_platform PUBLIC Qt6::Core)
else()
    qt_add_library(pet_update_platform STATIC src/platform/linux/update_install.cpp src/platform/linux/update_layout.cpp)
    target_link_libraries(pet_update_platform PUBLIC Qt6::Core PRIVATE LibArchive::LibArchive)
endif()
target_include_directories(pet_update_platform PUBLIC src PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
qt_add_library(pet_updates STATIC src/updates/release.cpp src/updates/components.cpp)
target_include_directories(pet_updates PUBLIC src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(pet_updates PUBLIC Qt6::Core PRIVATE pet_update_platform)
qt_add_executable(agent-pet src/main.cpp)
target_link_libraries(agent-pet PRIVATE pet_ui pet_events pet_native pet_i18n pet_interaction_stream pet_claude_bridge)
set(pet_cli_target agent-pet) # The executable tests run as hooks and commands.
if(WIN32)
    # agent-pet.exe opens no console window; agent-pet-cli.exe, the same program as a console
    # application, runs hooks and commands with working standard streams.
    set(AGENT_PET_ICON "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/agent-pet.ico")
    configure_file(packaging/windows/agent-pet.rc.in "${CMAKE_CURRENT_BINARY_DIR}/generated/agent-pet.rc" @ONLY)
    target_sources(agent-pet PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/agent-pet.rc")
    set_target_properties(agent-pet PROPERTIES WIN32_EXECUTABLE ON)
    qt_add_executable(agent-pet-cli src/main.cpp "${CMAKE_CURRENT_BINARY_DIR}/generated/agent-pet.rc")
    target_link_libraries(agent-pet-cli PRIVATE pet_ui pet_events pet_native pet_i18n pet_interaction_stream pet_claude_bridge)
    set(pet_cli_target agent-pet-cli)
    qt_add_executable(agent-pet-updater src/platform/windows/update_helper.cpp)
    target_link_libraries(agent-pet-updater PRIVATE pet_updates pet_events pet_i18n)
    set_target_properties(agent-pet-updater PROPERTIES WIN32_EXECUTABLE ON)
    # scripts/package_windows.py assembles the installation directory and the setup program.
elseif(APPLE)
    # A plain executable, so local builds find artwork.rcc beside it; scripts/package_macos.py assembles the
    # application bundle from it.
    set_target_properties(agent-pet PROPERTIES MACOSX_BUNDLE OFF)
else()
    qt_add_executable(agent-pet-updater src/updates/helper.cpp)
    target_link_libraries(agent-pet-updater PRIVATE pet_updates pet_events pet_i18n)
    set_target_properties(agent-pet-updater PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
    install(TARGETS agent-pet-updater RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    set_target_properties(agent-pet PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
    install(TARGETS agent-pet RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES THIRD_PARTY_NOTICES.md LICENSE NOTICE DESTINATION ${CMAKE_INSTALL_DATADIR}/agent-pet)
    install(FILES packaging/agent-pet.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
    install(FILES packaging/agent-pet.desktop.in DESTINATION ${CMAKE_INSTALL_DATADIR}/agent-pet)
    install(FILES packaging/tui.sh packaging/dialogrc DESTINATION ${CMAKE_INSTALL_DATADIR}/agent-pet) # Prompts for install.sh and uninstall.sh
    install(PROGRAMS packaging/install.sh packaging/uninstall.sh DESTINATION .)
    install(FILES packaging/INSTALL.txt DESTINATION .)
    install(DIRECTORY licenses DESTINATION ${CMAKE_INSTALL_DATADIR}/agent-pet)
    # The OpenCode and Codex interaction bridges, which the pet starts when agent conversations are on.
    install(FILES src/providers/opencode-bridge.mjs src/providers/opencode-presence.mjs src/providers/opencode-tui.js
                  src/providers/codex-bridge.mjs DESTINATION ${CMAKE_INSTALL_DATADIR}/agent-pet/bridges)
    # scripts/package.py copies only the required plugins and their library closure.
endif() # Platform installation

endif() # Application

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_test(NAME release-blobs COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_release_blobs.py)
    add_test(NAME qt-licenses COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_qt_licenses.py)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(provider-tests tests/provider_tests.cpp)
    target_link_libraries(provider-tests PRIVATE pet_core Qt6::Test)
    target_compile_definitions(provider-tests PRIVATE PROVIDER_FIXTURE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/providers.json"
        PROVIDER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src/providers")
    add_test(NAME providers COMMAND provider-tests)
    find_program(PET_NODE_EXECUTABLE node)
    if(PET_NODE_EXECUTABLE)
        add_test(NAME opencode-plugin COMMAND "${PET_NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/opencode_plugin_test.mjs"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/providers/opencode-plugin.js")
    endif()
    qt_add_executable(event-tests tests/event_tests.cpp)
    target_link_libraries(event-tests PRIVATE pet_core Qt6::Test)
    target_compile_definitions(event-tests PRIVATE FIXTURE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/concurrent.json")
    add_test(NAME events COMMAND event-tests)
    qt_add_executable(alert-tests tests/alert_tests.cpp)
    target_link_libraries(alert-tests PRIVATE pet_core pet_hosts Qt6::Test)
    add_test(NAME alerts COMMAND alert-tests)
    # Focus contracts with fake adapters and backends; needs no desktop, D-Bus or terminal.
    qt_add_executable(focus-tests tests/focus_tests.cpp)
    target_link_libraries(focus-tests PRIVATE pet_hosts pet_core Qt6::Test)
    add_test(NAME focus COMMAND focus-tests)
    # Todo lists: the line-preserving model, project matching and the store.
    qt_add_executable(todo-tests tests/todo_tests.cpp)
    target_link_libraries(todo-tests PRIVATE pet_todo Qt6::Test)
    add_test(NAME todo COMMAND todo-tests)
    # The behavior runtime's policy with a hand-set clock and a fake presentation.
    qt_add_executable(behavior-tests tests/behavior_tests.cpp)
    target_link_libraries(behavior-tests PRIVATE pet_behavior Qt6::Test)
    add_test(NAME behavior COMMAND behavior-tests)
    # The interaction service against a scriptable fake bridge; needs no display, socket or provider.
    qt_add_executable(interaction-tests tests/interaction_tests.cpp)
    target_link_libraries(interaction-tests PRIVATE pet_interactions Qt6::Test)
    add_test(NAME interactions COMMAND interaction-tests)
    if(NOT WIN32) # The launcher test runs a shell script as Node.
        qt_add_executable(bridge-launcher-tests tests/bridge_launcher_tests.cpp)
        target_link_libraries(bridge-launcher-tests PRIVATE pet_interactions Qt6::Test)
        add_test(NAME bridge-launcher COMMAND bridge-launcher-tests)
    endif()
    if(NOT AGENT_PET_PORTABLE_CORE)
        qt_add_executable(interaction-transport-tests tests/interaction_transport_tests.cpp)
        target_link_libraries(interaction-transport-tests PRIVATE pet_interaction_stream Qt6::Test)
        add_test(NAME interaction-transport COMMAND interaction-transport-tests)
        if(PET_NODE_EXECUTABLE)
            # The OpenCode interaction bridge: its own behavior against fakes, then against the real service.
            add_test(NAME opencode-bridge COMMAND "${PET_NODE_EXECUTABLE}" --test
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/opencode_bridge_test.mjs")
            qt_add_executable(interaction-bridge-tests tests/interaction_bridge_tests.cpp)
            target_link_libraries(interaction-bridge-tests PRIVATE pet_interaction_stream Qt6::Test)
            target_compile_definitions(interaction-bridge-tests PRIVATE NODE_PATH="${PET_NODE_EXECUTABLE}"
                DRIVER_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/bridge_e2e_driver.mjs")
            add_test(NAME interaction-bridge COMMAND interaction-bridge-tests)
        endif()
        if(PET_NODE_EXECUTABLE AND NOT WIN32)
            # The Codex interaction bridge (a unix-socket WebSocket to the app-server daemon): against a fake daemon, then the real service.
            add_test(NAME codex-bridge COMMAND "${PET_NODE_EXECUTABLE}" --test
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/codex_bridge_test.mjs")
            qt_add_executable(interaction-codex-bridge-tests tests/interaction_codex_bridge_tests.cpp)
            target_link_libraries(interaction-codex-bridge-tests PRIVATE pet_interaction_stream Qt6::Test)
            target_compile_definitions(interaction-codex-bridge-tests PRIVATE NODE_PATH="${PET_NODE_EXECUTABLE}"
                DRIVER_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/codex_bridge_e2e_driver.mjs")
            add_test(NAME interaction-codex-bridge COMMAND interaction-codex-bridge-tests)
        endif()
        if(NOT WIN32)
            # The Claude Code interaction bridge: hook handlers, registration, and the real hooks + session host against the real service.
            qt_add_executable(claude-bridge-tests tests/claude_bridge_tests.cpp)
            target_link_libraries(claude-bridge-tests PRIVATE pet_claude_bridge pet_interaction_stream Qt6::Test)
            target_compile_definitions(claude-bridge-tests PRIVATE APP_PATH="$<TARGET_FILE:${pet_cli_target}>")
            add_dependencies(claude-bridge-tests ${pet_cli_target})
            add_test(NAME claude-bridge COMMAND claude-bridge-tests)
        endif()
        if(WIN32)
            qt_add_executable(session-process-fixture tests/session_process_fixture.cpp)
            target_link_libraries(session-process-fixture PRIVATE Qt6::Core)
            target_compile_definitions(event-tests PRIVATE SESSION_PROCESS_PATH=\"$<TARGET_FILE:session-process-fixture>\")
            add_dependencies(event-tests session-process-fixture)
        endif()
        # PET_TEST_NATIVE sections run with every platform's services; PET_TEST_POSIX and PET_TEST_WINDOWS ones with one family.
        if(WIN32)
            set(pet_test_platform PET_TEST_WINDOWS)
        else()
            set(pet_test_platform PET_TEST_POSIX)
        endif()
        # `agent-pet todo` against a temporary data folder and a real receiver.
        target_link_libraries(todo-tests PRIVATE pet_events)
        target_compile_definitions(todo-tests PRIVATE PET_TEST_NATIVE APP_PATH="$<TARGET_FILE:${pet_cli_target}>")
        add_dependencies(todo-tests ${pet_cli_target})
        foreach(target provider-tests event-tests alert-tests focus-tests)
            target_link_libraries(${target} PRIVATE pet_events pet_platform)
            target_compile_definitions(${target} PRIVATE PET_TEST_NATIVE ${pet_test_platform} APP_PATH="$<TARGET_FILE:${pet_cli_target}>")
        endforeach()
        add_dependencies(provider-tests ${pet_cli_target})
        add_dependencies(event-tests ${pet_cli_target})
        qt_add_executable(prototype-tests tests/prototype_tests.cpp)
        target_link_libraries(prototype-tests PRIVATE pet_ui Qt6::Test)
        qt_add_executable(quota-tests tests/quota_tests.cpp)
        target_link_libraries(quota-tests PRIVATE pet_ui Qt6::Test)
        add_test(NAME quota COMMAND quota-tests)
        set_tests_properties(quota PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        # The slowest suite runs as shards, so ctest -j spreads it over the cores (prototype-1 … prototype-N).
        set(AGENT_PET_PROTOTYPE_SHARDS 4 CACHE STRING "Parallel CTest shards for prototype-tests")
        foreach(shard RANGE 1 ${AGENT_PET_PROTOTYPE_SHARDS})
            add_test(NAME prototype-${shard} COMMAND prototype-tests --shard ${shard}/${AGENT_PET_PROTOTYPE_SHARDS})
            set_tests_properties(prototype-${shard} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        endforeach()
        qt_add_executable(conversation-tests tests/conversation_tests.cpp)
        target_link_libraries(conversation-tests PRIVATE pet_ui Qt6::Test)
        add_test(NAME conversations COMMAND conversation-tests)
        set_tests_properties(conversations PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        qt_add_executable(todo-ui-tests tests/todo_ui_tests.cpp)
        target_link_libraries(todo-ui-tests PRIVATE pet_ui Qt6::Test)
        add_test(NAME todo-ui COMMAND todo-ui-tests)
        set_tests_properties(todo-ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        qt_add_executable(i18n-tests tests/i18n_tests.cpp)
        target_link_libraries(i18n-tests PRIVATE pet_i18n Qt6::Test)
        target_compile_definitions(i18n-tests PRIVATE TS_PATH="${CMAKE_CURRENT_SOURCE_DIR}/translations/agent-pet_vi.ts")
        add_test(NAME i18n COMMAND i18n-tests)
        # Pet packs: the catalog and its core state contract, the pet library over fixture pets, choosing a pet.
        add_pets(pet_test_artwork SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pets" OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/test-pets")
        qt_add_executable(pack-updates-tests tests/pack_updates_tests.cpp)
        target_link_libraries(pack-updates-tests PRIVATE pet_sources Qt6::Test)
        target_compile_definitions(pack-updates-tests PRIVATE PET_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}" PYTHON="${Python3_EXECUTABLE}")
        add_test(NAME pack-updates COMMAND pack-updates-tests)
        qt_add_executable(sources-tests tests/sources_tests.cpp)
        target_link_libraries(sources-tests PRIVATE pet_sources Qt6::Test)
        add_test(NAME pack-sources COMMAND sources-tests)
        qt_add_executable(pack-tests tests/pack_tests.cpp)
        target_link_libraries(pack-tests PRIVATE pet_animation Qt6::Test)
        target_compile_definitions(pack-tests PRIVATE PET_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME pack-transactions COMMAND pack-tests)
        qt_add_executable(pets-tests tests/pets_tests.cpp)
        target_link_libraries(pets-tests PRIVATE pet_ui Qt6::Test)
        target_compile_definitions(pets-tests PRIVATE PET_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}"
            PET_INDEX="${CMAKE_CURRENT_BINARY_DIR}/artwork.rcc" FIXTURE_INDEX="${CMAKE_CURRENT_BINARY_DIR}/test-pets/artwork.rcc"
            RCC="$<TARGET_FILE:Qt6::rcc>" PYTHON="${Python3_EXECUTABLE}")
        add_dependencies(pets-tests pet_test_artwork)
        add_test(NAME pets COMMAND pets-tests)
        set_tests_properties(pets PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        # Plugin packs: scanning, merging fragments into a catalog, the library, preferences and Settings' list.
        qt_add_executable(plugin-tests tests/plugin_tests.cpp)
        target_link_libraries(plugin-tests PRIVATE pet_ui Qt6::Test)
        target_compile_definitions(plugin-tests PRIVATE PET_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}"
            FIXTURE_INDEX="${CMAKE_CURRENT_BINARY_DIR}/test-pets/artwork.rcc")
        add_dependencies(plugin-tests pet_test_artwork)
        add_test(NAME plugins COMMAND plugin-tests)
        set_tests_properties(plugins PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        find_package(Python3 COMPONENTS Interpreter REQUIRED)
        # This integration suite isolates QStandardPaths with XDG_DATA_HOME.
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            add_test(NAME pack-import COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_pack.py $<TARGET_FILE:agent-pet>)
        endif()
        qt_add_executable(vpet-convert-fixture tests/vpet_convert_fixture.cpp)
        target_link_libraries(vpet-convert-fixture PRIVATE pet_animation)
        qt_add_executable(steam-workshop-tests tests/steam_workshop_tests.cpp)
        target_link_libraries(steam-workshop-tests PRIVATE pet_animation Qt6::Test)
        add_test(NAME steam-workshop COMMAND steam-workshop-tests)
        add_test(NAME vpet-converter COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_convert_vpet_mod.py $<TARGET_FILE:${pet_cli_target}> $<TARGET_FILE:vpet-convert-fixture>)
        add_test(NAME pet-scaffold COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_new_pet.py)
    endif()
    if(NOT AGENT_PET_PORTABLE_CORE AND NOT APPLE AND NOT WIN32)
        qt_add_executable(update-tests tests/update_tests.cpp)
        target_link_libraries(update-tests PRIVATE pet_ui Qt6::Test)
        add_test(NAME updates COMMAND update-tests)
        set_tests_properties(updates PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        find_package(Python3 COMPONENTS Interpreter REQUIRED)
        add_test(NAME update-install COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_update.py $<TARGET_FILE:agent-pet-updater>)
        qt_add_executable(startup-tests tests/startup_tests.cpp)
        target_link_libraries(startup-tests PRIVATE pet_events pet_platform Qt6::Test)
        target_compile_definitions(startup-tests PRIVATE APP_PATH="$<TARGET_FILE:agent-pet>")
        add_dependencies(startup-tests agent-pet)
        add_test(NAME startup COMMAND startup-tests)
        # Explicitly invoked desktop test: it moves the real pointer on X11/XWayland.
        if(TARGET X11::Xtst)
            qt_add_executable(desktop-tests tests/desktop_tests.cpp)
            target_link_libraries(desktop-tests PRIVATE pet_ui pet_native Qt6::Test X11::X11 X11::Xtst)
        endif()
    endif() # Linux tests
    if(NOT AGENT_PET_PORTABLE_CORE AND WIN32)
        qt_add_executable(windows-update-tests tests/windows_update_tests.cpp)
        target_link_libraries(windows-update-tests PRIVATE pet_updates Qt6::Test)
        add_test(NAME windows-updates COMMAND windows-update-tests -o -,txt)
    endif()
endif()
