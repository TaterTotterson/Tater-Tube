cmake_minimum_required(VERSION 3.21)
project(TaterTube VERSION 2.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

include(GNUInstallDirs)
include(CTest)

option(TATER_TUBE_HANDHELD "Build the experimental Linux handheld edition" OFF)
option(TATER_TUBE_STEAM "Build the portable Linux x86_64 / Steam Deck app" OFF)
if(TATER_TUBE_STEAM)
    if(TATER_TUBE_HANDHELD OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR
       NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
        message(FATAL_ERROR "Steam requires a separate Linux x86_64 build directory")
    endif()
    add_compile_definitions(TATER_TUBE_STEAM_BUILD=1)
    set(STEAM_UPDATE_SOURCE src/platform/SteamUpdate.cpp)
endif()
if(TATER_TUBE_HANDHELD)
    add_compile_definitions(TATER_TUBE_HANDHELD=1)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Qml Network Svg Concurrent)
find_package(SDL2 CONFIG REQUIRED) # gamepad input (InputManager)

# libdrm is used on Linux/RPi to save and restore the KMS CRTC state
# around mpv playback so Qt EGLFS can resume cleanly after mpv exits.
if(NOT APPLE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(Libdrm REQUIRED libdrm)
endif()

if(BUILD_TESTING)
    find_package(Qt6 QUIET COMPONENTS Test)
    if(TARGET Qt6::Test)
        if(TATER_TUBE_STEAM)
            add_executable(steam-updater-test tests/SteamUpdaterCapabilityTest.cpp src/AppCore.cpp ${STEAM_UPDATE_SOURCE})
            target_include_directories(steam-updater-test PRIVATE src)
            target_link_libraries(steam-updater-test PRIVATE Qt6::Test Qt6::Network Qt6::Qml Qt6::Concurrent)
            add_test(NAME steam-updater COMMAND steam-updater-test)
        endif()

        add_executable(feature-settings-test tests/FeatureSettingsTest.cpp src/AppCore.cpp ${STEAM_UPDATE_SOURCE} src/audio/MenuSoundPlayer.cpp
            src/modules/usenet/UsenetBackend.cpp src/media/CommercialLibrary.cpp
            src/modules/youtube_playlist/YouTubePlaylistBackend.cpp
            src/modules/retro/GameServer.cpp src/modules/retro/ServerGames.cpp
            src/modules/retro/RetroBackend.cpp src/modules/retro/RetroControls.cpp src/modules/retro/GamePortCatalog.cpp
            src/modules/retro/RomCache.cpp)
        target_compile_definitions(feature-settings-test PRIVATE TATER_TUBE_TEST_APP_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
        target_include_directories(feature-settings-test PRIVATE src ${Libdrm_INCLUDE_DIRS})
        target_link_libraries(feature-settings-test PRIVATE Qt6::Test Qt6::Quick Qt6::Network SDL2::SDL2
            Qt6::Concurrent ${Libdrm_LIBRARIES})
        add_test(NAME feature-settings COMMAND feature-settings-test)
        set_tests_properties(feature-settings PROPERTIES ENVIRONMENT
            "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QSG_RENDER_LOOP=basic")

        add_executable(game-server-test tests/GameServerTest.cpp
            src/modules/retro/GameServer.cpp src/modules/retro/ServerGames.cpp
            src/modules/retro/RetroBackend.cpp src/modules/retro/RetroControls.cpp src/modules/retro/GamePortCatalog.cpp
            src/modules/retro/RomCache.cpp)
        target_compile_definitions(game-server-test PRIVATE TATER_TUBE_TEST_APP_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
        target_include_directories(game-server-test PRIVATE src ${Libdrm_INCLUDE_DIRS})
        target_link_libraries(game-server-test PRIVATE Qt6::Test Qt6::Quick Qt6::Network
            Qt6::Concurrent ${Libdrm_LIBRARIES})
        add_test(NAME game-server COMMAND game-server-test)
        set_tests_properties(game-server PROPERTIES ENVIRONMENT
            "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QSG_RENDER_LOOP=basic")

        add_executable(handheld-update-test tests/HandheldUpdateTest.cpp)
        target_include_directories(handheld-update-test PRIVATE src)
        target_link_libraries(handheld-update-test PRIVATE Qt6::Core Qt6::Test)
        add_test(NAME handheld-update COMMAND handheld-update-test)
        add_executable(device-settings-ui-test tests/DeviceSettingsUiTest.cpp
            src/platform/DeviceSettingsBackend.cpp src/platform/DeviceSettingsBackend.h)
        target_include_directories(device-settings-ui-test PRIVATE src)
        target_compile_definitions(device-settings-ui-test PRIVATE
            TATER_TUBE_TEST_APP_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(device-settings-ui-test PRIVATE Qt6::Quick Qt6::Test)
        add_test(NAME device-settings-ui COMMAND device-settings-ui-test)
        set_tests_properties(device-settings-ui PROPERTIES ENVIRONMENT
            "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QSG_RENDER_LOOP=basic")
        add_executable(runtime-platform-test tests/RuntimePlatformTest.cpp)
        target_include_directories(runtime-platform-test PRIVATE src)
        target_link_libraries(runtime-platform-test PRIVATE Qt6::Core Qt6::Test)
        add_test(NAME runtime-platform COMMAND runtime-platform-test)
        add_executable(detached-process-test tests/DetachedProcessTest.cpp)
        target_include_directories(detached-process-test PRIVATE src)
        target_compile_definitions(detached-process-test PRIVATE TATER_TUBE_HANDHELD=1)
        target_link_libraries(detached-process-test PRIVATE Qt6::Core Qt6::Test)
        add_test(NAME detached-process COMMAND detached-process-test)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            foreach(display_test device-settings-ui-test runtime-platform-test detached-process-test)
                target_include_directories(${display_test} PRIVATE ${Libdrm_INCLUDE_DIRS})
                target_link_libraries(${display_test} PRIVATE ${Libdrm_LIBRARIES})
            endforeach()
            add_executable(drm-display-test tests/DrmDisplayStateTest.cpp)
            target_include_directories(drm-display-test PRIVATE src ${Libdrm_INCLUDE_DIRS})
            target_link_libraries(drm-display-test PRIVATE Qt6::Core Qt6::Test ${Libdrm_LIBRARIES})
            add_test(NAME drm-display COMMAND drm-display-test)
        endif()
        add_executable(mpv-ipc-test tests/MpvIpcTest.cpp)
        target_include_directories(mpv-ipc-test PRIVATE src)
        target_link_libraries(mpv-ipc-test PRIVATE Qt6::Core Qt6::Test)
        add_test(NAME mpv-ipc COMMAND mpv-ipc-test)
        add_executable(tube-tv-lineup-test tests/TubeTvLineupTest.cpp)
        target_include_directories(tube-tv-lineup-test PRIVATE src)
        target_link_libraries(tube-tv-lineup-test PRIVATE Qt6::Core Qt6::Test)
        add_test(NAME tube-tv-lineup COMMAND tube-tv-lineup-test)
        add_executable(tube-tv-mode-test tests/TubeTvModeTest.cpp
            src/modules/usenet/UsenetBackend.cpp src/media/CommercialLibrary.cpp)
        target_compile_definitions(tube-tv-mode-test PRIVATE TATER_TUBE_TEST_APP_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
        target_include_directories(tube-tv-mode-test PRIVATE src)
        target_link_libraries(tube-tv-mode-test PRIVATE Qt6::Test Qt6::Quick Qt6::Network)
        add_test(NAME tube-tv-mode COMMAND tube-tv-mode-test)
        set_tests_properties(tube-tv-mode PROPERTIES ENVIRONMENT
            "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QSG_RENDER_LOOP=basic")
        add_executable(hdhomerun-discovery-test tests/HdHomeRunDiscoveryTest.cpp
            src/network/HdHomeRunDiscovery.h)
        target_include_directories(hdhomerun-discovery-test PRIVATE src)
        target_link_libraries(hdhomerun-discovery-test PRIVATE Qt6::Core Qt6::Network Qt6::Test)
        add_test(NAME hdhomerun-discovery COMMAND hdhomerun-discovery-test)

        if(UNIX)
            add_executable(youtube-playlist-test
                tests/YouTubePlaylistTest.cpp
                src/modules/youtube_playlist/YouTubePlaylistBackend.cpp
                src/media/CommercialLibrary.cpp)
            target_include_directories(youtube-playlist-test PRIVATE src)
            target_link_libraries(youtube-playlist-test PRIVATE Qt6::Core Qt6::Test Qt6::Network)
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                target_include_directories(youtube-playlist-test PRIVATE ${Libdrm_INCLUDE_DIRS})
                target_link_libraries(youtube-playlist-test PRIVATE ${Libdrm_LIBRARIES})
            endif()
            add_test(NAME youtube-playlist COMMAND youtube-playlist-test)
        endif()

        add_executable(rom-download-ui-test tests/RomDownloadUiTest.cpp)
        add_executable(static-background-test tests/StaticBackgroundTest.cpp src/ui/StaticBackgroundProvider.cpp)
        target_include_directories(static-background-test PRIVATE src)
        target_compile_definitions(static-background-test PRIVATE TATER_TUBE_TEST_APP_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(static-background-test PRIVATE Qt6::Quick Qt6::Test)
        add_test(NAME static-background COMMAND static-background-test)
        set_tests_properties(static-background PROPERTIES ENVIRONMENT
            "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QSG_RENDER_LOOP=basic")
        target_include_directories(rom-download-ui-test PRIVATE src)
        target_compile_definitions(rom-download-ui-test PRIVATE TATER_TUBE_TEST_APP_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(rom-download-ui-test PRIVATE Qt6::Quick Qt6::Test)
        add_test(NAME rom-download-ui COMMAND rom-download-ui-test)
        set_tests_properties(rom-download-ui PROPERTIES ENVIRONMENT
            "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QSG_RENDER_LOOP=basic")

        add_executable(usability-test tests/UsabilityTest.cpp src/input/InputManager.cpp
            src/platform/SystemToolsBackend.cpp src/platform/DeviceSettingsBackend.cpp src/modules/retro/RomCache.cpp)
        target_include_directories(usability-test PRIVATE src)
        target_compile_definitions(usability-test PRIVATE TATER_TUBE_TEST_APP_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(usability-test PRIVATE Qt6::Quick Qt6::Network Qt6::Concurrent Qt6::Test SDL2::SDL2)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            target_include_directories(usability-test PRIVATE ${Libdrm_INCLUDE_DIRS})
            target_link_libraries(usability-test PRIVATE ${Libdrm_LIBRARIES})
        endif()
        add_test(NAME usability COMMAND usability-test)
        set_tests_properties(usability PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
        add_executable(rom-cache-test tests/RomCacheTest.cpp src/modules/retro/RomCache.cpp)
        add_executable(json-file-cache-test tests/JsonFileCacheTest.cpp)
        target_include_directories(json-file-cache-test PRIVATE src)
        target_link_libraries(json-file-cache-test PRIVATE Qt6::Core Qt6::Test)
        add_test(NAME json-file-cache COMMAND json-file-cache-test)
        target_include_directories(rom-cache-test PRIVATE src)
        target_link_libraries(rom-cache-test PRIVATE Qt6::Core Qt6::Test)
        add_test(NAME rom-cache COMMAND rom-cache-test)

        add_executable(game-port-catalog-test
            tests/GamePortCatalogTest.cpp
            src/modules/retro/RomCache.cpp
            src/modules/retro/GamePortCatalog.cpp
        )
        target_include_directories(game-port-catalog-test PRIVATE src)
        target_compile_definitions(game-port-catalog-test PRIVATE
            TATER_TUBE_TEST_APP_ROOT="${CMAKE_CURRENT_SOURCE_DIR}"
        )
        target_link_libraries(game-port-catalog-test PRIVATE Qt6::Core Qt6::Test)
        add_test(NAME game-port-catalog COMMAND game-port-catalog-test)
    endif()
endif()

if(APPLE)
    enable_language(OBJCXX)
endif()

add_executable(240mp
    src/main.cpp
    src/platform/DeviceSettingsBackend.cpp
    src/platform/DeviceSettingsBackend.h
    src/platform/SystemToolsBackend.cpp
    src/platform/SystemToolsBackend.h
    src/network/HdHomeRunDiscovery.h
    src/AppCore.cpp ${STEAM_UPDATE_SOURCE}
    src/modules/retro/RomCache.cpp
    src/modules/retro/GamePortCatalog.cpp
    src/modules/retro/RetroBackend.cpp src/modules/retro/RetroControls.cpp
    src/modules/retro/ServerGames.cpp
    src/modules/retro/GameServer.cpp
    src/modules/youtube_playlist/YouTubePlaylistBackend.cpp
    src/modules/moonlight/MoonlightBackend.cpp
    src/modules/usenet/UsenetBackend.cpp
    src/media/CommercialLibrary.cpp
    src/audio/MenuSoundPlayer.cpp
    src/ui/StaticBackgroundProvider.cpp
    src/player/MpvController.cpp
    src/input/InputManager.cpp
    src/api/ControlApiServer.cpp
    $<$<BOOL:${APPLE}>:src/macos_utils.mm>
)

target_link_libraries(240mp PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::Network
    Qt6::Svg
    Qt6::Concurrent
    SDL2::SDL2
    $<$<NOT:$<BOOL:${APPLE}>>:${Libdrm_LIBRARIES}>
)

if(APPLE)
    target_link_libraries(240mp PRIVATE "-framework AppKit")
endif()

if(NOT APPLE)
    target_include_directories(240mp PRIVATE ${Libdrm_INCLUDE_DIRS})
endif()

target_include_directories(240mp PRIVATE
    src
)

target_compile_definitions(240mp PRIVATE
    TATER_TUBE_VERSION="${PROJECT_VERSION}"
)

# ── macOS bundle metadata ──────────────────────────────────────────────────────
set_target_properties(240mp PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "Tater Tube"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.tatertotterson.tatertube"
    MACOSX_BUNDLE_ICON_FILE "assets/images/240-mp"
    INSTALL_RPATH_USE_LINK_PATH TRUE
)

if(TATER_TUBE_STEAM)
    set_target_properties(240mp PROPERTIES
        OUTPUT_NAME "tater-tube"
        INSTALL_RPATH "$ORIGIN/../lib;$ORIGIN/../lib/tater-tube"
        INSTALL_RPATH_USE_LINK_PATH FALSE)
endif()

# ── Dev bundle symlink (macOS only, non-CI) ───────────────────────────────────
# Makes double-clicking build/240mp.app work during development by symlinking
# Contents/Resources → repo root so resolveAppRoot() finds the QML files.
# Skipped in CI (ENV{CI} is set by GitHub Actions) because cmake --install
# populates Resources with real files — a symlink in the build tree would be
# captured by any packaging step pointing to a CI path that doesn't exist.
if(APPLE AND NOT DEFINED ENV{CI})
    add_custom_command(TARGET 240mp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E remove -f
            "$<TARGET_BUNDLE_CONTENT_DIR:240mp>/Resources"
        COMMAND ${CMAKE_COMMAND} -E create_symlink
            "${CMAKE_SOURCE_DIR}"
            "$<TARGET_BUNDLE_CONTENT_DIR:240mp>/Resources"
        COMMENT "Symlinking repo root as bundle Resources (dev build)"
    )
endif()

# ── Install rules ──────────────────────────────────────────────────────────────
if(APPLE)
    install(TARGETS 240mp BUNDLE DESTINATION . COMPONENT Runtime)

    # Use a hardcoded relative path — $<TARGET_BUNDLE_CONTENT_DIR> resolves to
    # the build tree, not the install prefix, inside install() rules.
    install(FILES
        "${CMAKE_SOURCE_DIR}/Main.qml"
        "${CMAKE_SOURCE_DIR}/update-manifest.json"
        DESTINATION "240mp.app/Contents/Resources"
        COMPONENT Runtime)

    install(DIRECTORY
        "${CMAKE_SOURCE_DIR}/views"
        "${CMAKE_SOURCE_DIR}/modules"
        "${CMAKE_SOURCE_DIR}/assets"
        DESTINATION "240mp.app/Contents/Resources"
        COMPONENT Runtime
        PATTERN "steam" EXCLUDE
        PATTERN "emby_jellyfin" EXCLUDE
        PATTERN "local_files" EXCLUDE)

    install(DIRECTORY
        "${CMAKE_SOURCE_DIR}/scripts"
        DESTINATION "240mp.app/Contents/Resources"
        USE_SOURCE_PERMISSIONS
        COMPONENT Runtime
        PATTERN "*steam*" EXCLUDE
        PATTERN "__pycache__" EXCLUDE)

    # macdeployqt is NOT run here — it requires Qt frameworks to be present and
    # is environment-specific. Run it manually in CI after cmake --install.
else()
    install(TARGETS 240mp
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        COMPONENT Runtime)

    install(FILES "${CMAKE_SOURCE_DIR}/Main.qml"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/240mp" COMPONENT Runtime)
    if(TATER_TUBE_STEAM)
        configure_file(packaging/steam/steam-update-manifest.json.in steam-update-manifest.json @ONLY)
        install(FILES "${CMAKE_CURRENT_BINARY_DIR}/steam-update-manifest.json"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/240mp" RENAME update-manifest.json COMPONENT Runtime)
    else()
        install(FILES "${CMAKE_SOURCE_DIR}/update-manifest.json"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/240mp" COMPONENT Runtime)
    endif()

    install(DIRECTORY
        "${CMAKE_SOURCE_DIR}/views"
        "${CMAKE_SOURCE_DIR}/modules"
        "${CMAKE_SOURCE_DIR}/assets"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/240mp"
        COMPONENT Runtime
        PATTERN "steam" EXCLUDE
        PATTERN "emby_jellyfin" EXCLUDE
        PATTERN "local_files" EXCLUDE)

    if(TATER_TUBE_STEAM)
        install(DIRECTORY scripts/ DESTINATION "${CMAKE_INSTALL_DATADIR}/240mp/scripts"
            COMPONENT Runtime FILES_MATCHING PATTERN "*.lua"
            PATTERN "pi-image" EXCLUDE PATTERN "arm64-ports" EXCLUDE)
        install(PROGRAMS scripts/install-steam-deck.sh
            DESTINATION "${CMAKE_INSTALL_DATADIR}/240mp/scripts" COMPONENT Runtime)
    else()
        install(DIRECTORY
            "${CMAKE_SOURCE_DIR}/scripts"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/240mp"
            USE_SOURCE_PERMISSIONS
            COMPONENT Runtime
            PATTERN "*steam*" EXCLUDE
            PATTERN "__pycache__" EXCLUDE)
    endif()
endif()

# ── CPack ──────────────────────────────────────────────────────────────────────
# Releases are Linux arm64 tarballs for Raspberry Pi. macOS builds remain a local
# development smoke-test path and are not packaged by CPack.
if(NOT APPLE)
    set(CPACK_PACKAGE_NAME "Tater Tube")
    set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Tater Tube Media Player")
    set(CPACK_PACKAGE_VENDOR "Tater Tube")
    set(CPACK_GENERATOR "TGZ")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/usr/local")
    include(CPack)
endif()
