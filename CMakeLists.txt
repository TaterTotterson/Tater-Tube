cmake_minimum_required(VERSION 3.21)
project(TaterTube VERSION 1.9.10 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

include(GNUInstallDirs)
include(CTest)

option(TATER_TUBE_HANDHELD "Build the experimental Linux handheld edition" OFF)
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
            target_link_libraries(youtube-playlist-test PRIVATE Qt6::Core Qt6::Test)
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                target_include_directories(youtube-playlist-test PRIVATE ${Libdrm_INCLUDE_DIRS})
                target_link_libraries(youtube-playlist-test PRIVATE ${Libdrm_LIBRARIES})
            endif()
            add_test(NAME youtube-playlist COMMAND youtube-playlist-test)
        endif()

        add_executable(rom-download-ui-test tests/RomDownloadUiTest.cpp)
        target_include_directories(rom-download-ui-test PRIVATE src)
        target_compile_definitions(rom-download-ui-test PRIVATE TATER_TUBE_TEST_APP_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(rom-download-ui-test PRIVATE Qt6::Quick Qt6::Test)
        add_test(NAME rom-download-ui COMMAND rom-download-ui-test)
        set_tests_properties(rom-download-ui PROPERTIES ENVIRONMENT
            "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QSG_RENDER_LOOP=basic")

        add_executable(rom-cache-test tests/RomCacheTest.cpp src/modules/retro/RomCache.cpp)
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
    src/network/HdHomeRunDiscovery.h
    src/AppCore.cpp
    src/modules/local_files/LocalFilesBackend.cpp
    src/modules/emby_jellyfin/EmbyJellyfinBackend.cpp
    src/modules/retro/RomCache.cpp
    src/modules/retro/GamePortCatalog.cpp
    src/modules/retro/RetroBackend.cpp
    src/modules/youtube_playlist/YouTubePlaylistBackend.cpp
    src/modules/moonlight/MoonlightBackend.cpp
    src/modules/usenet/UsenetBackend.cpp
    src/media/CommercialLibrary.cpp
    src/audio/MenuSoundPlayer.cpp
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
        COMPONENT Runtime)

    install(DIRECTORY
        "${CMAKE_SOURCE_DIR}/scripts"
        DESTINATION "240mp.app/Contents/Resources"
        USE_SOURCE_PERMISSIONS
        COMPONENT Runtime)

    # macdeployqt is NOT run here — it requires Qt frameworks to be present and
    # is environment-specific. Run it manually in CI after cmake --install.
else()
    install(TARGETS 240mp
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        COMPONENT Runtime)

    install(FILES
        "${CMAKE_SOURCE_DIR}/Main.qml"
        "${CMAKE_SOURCE_DIR}/update-manifest.json"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/240mp"
        COMPONENT Runtime)

    install(DIRECTORY
        "${CMAKE_SOURCE_DIR}/views"
        "${CMAKE_SOURCE_DIR}/modules"
        "${CMAKE_SOURCE_DIR}/assets"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/240mp"
        COMPONENT Runtime)

    install(DIRECTORY
        "${CMAKE_SOURCE_DIR}/scripts"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/240mp"
        USE_SOURCE_PERMISSIONS
        COMPONENT Runtime)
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
