cmake_minimum_required(VERSION 3.16)
project(Vortex VERSION 1.5.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ADD THESE THREE LINES:
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# 0. Debug builds run on the release Qt libraries.
# Qt's debug WebEngine is all of Chromium unoptimised (an 822 MB DLL), and a
# YouTube trailer in it freezes for a third of a second every few seconds.
# WebEngine cannot be swapped on its own -- it has to sit on the Qt it was
# built against -- so a Debug build links every Qt library in its release
# form, and the release C++ runtime with it, since two runtimes in one process
# do not mix. Vortex's own code stays unoptimised with full debug info; what
# goes is stepping into Qt and Qt's internal asserts. Turn this off to go back
# to debug Qt.
option(VORTEX_DEBUG_WITH_RELEASE_QT "Link Debug builds against the release Qt libraries" ON)
if(MSVC AND VORTEX_DEBUG_WITH_RELEASE_QT)
    # Read when the imported Qt targets are created, so before find_package.
    set(CMAKE_MAP_IMPORTED_CONFIG_DEBUG Release)
endif()

# 1. Find the Qt6 packages used by the C++ entry point and QML files.
find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 QuickLayouts QuickDialogs2 QuickEffects QuickShapes Multimedia WebEngineQuick WebView WebViewQuick)

# 2. Tell the compiler to look in the 'source' folder for your friend's headers (.h)
include_directories(source)

option(VORTEX_DEPLOY_QT "Run windeployqt after building VortexLauncher" ON)

set(VORTEX_ENGINE_SOURCES
    source/app_paths.cpp
    source/ea_manager.cpp
    source/epic_manager.cpp
    source/game_manager.cpp
    source/idle_tracker.cpp
    source/igdb_manager.cpp
    source/json_text.cpp
    source/metadata_manager.cpp
    source/preference_manager.cpp
    source/riot_manager.cpp
    source/secrets.cpp
    source/stats_manager.cpp
    source/switch_emulators.cpp
    source/steam_client_internal.cpp
    source/steam_manager.cpp
    source/steamgriddb_manager.cpp
    source/vortex_log.cpp
)

# 2b. Both executables carry game names through std::string as UTF-8, so the
# process code page has to be UTF-8 as well or std::filesystem mangles any
# non-ASCII title on the way to disk. MSVC merges this into the manifest it
# already generates. See vortex.manifest for the full story.
if(MSVC)
    set(VORTEX_MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/vortex.manifest")
else()
    set(VORTEX_MANIFEST "")
endif()

# 3. Create the UI executable.
# Note: We exclude source/main.cpp because ui/main_ui.cpp is the Qt entry point.
qt_add_executable(VortexLauncher
    ui/main_ui.cpp
    ui/vortex_bridge.cpp
    ui/vortex_bridge.h
    ui/cover_http_cache.cpp
    ui/cover_http_cache.h
    ui/cover_thumb_provider.cpp
    ui/cover_thumb_provider.h
    ui/background_trim.cpp
    ui/background_trim.h
    # Gamepad navigation. Declares its QObject inline and includes its own .moc,
    # so AUTOMOC has to see this file — it is deliberately not part of
    # VORTEX_ENGINE_SOURCES, which the CLI builds with AUTOMOC off.
    ui/controller_support.cpp
    ui/trailer_playlist_server.cpp
    ui/trailer_playlist_server.h
    # Epic: the bridge's Epic half, and the only code that runs Legendary.
    ui/vortex_bridge_epic.cpp
    ui/legendary_runner.cpp
    ui/legendary_runner.h
    # Times games started outside Vortex while the launcher is open.
    source/library_watch.cpp
    source/library_watch.h
    ${VORTEX_ENGINE_SOURCES}
    ${VORTEX_MANIFEST}
)

# 3b. Create the original console executable.
add_executable(VortexCLI
    source/main.cpp
    ${VORTEX_ENGINE_SOURCES}
    ${VORTEX_MANIFEST}
)
set_target_properties(VortexCLI PROPERTIES
    AUTOMOC OFF
    AUTOUIC OFF
    AUTORCC OFF
)

# 3c. The background tracker the launcher hands over to when it is closed with
# "Keep tracking in the system tray" on. Plain Win32 and no Qt, so it runs in a
# few MB; see source/tray_main.cpp. WIN32 makes it a GUI-subsystem exe with no
# console window.
add_executable(VortexTray WIN32
    source/tray_main.cpp
    source/tray.rc
    ${VORTEX_ENGINE_SOURCES}
    ${VORTEX_MANIFEST}
)
set_target_properties(VortexTray PROPERTIES
    AUTOMOC OFF
    AUTOUIC OFF
    AUTORCC OFF
)
# vortex.ico, for tray.rc.
target_include_directories(VortexTray PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets")
# Building the launcher builds the tray it starts.
add_dependencies(VortexLauncher VortexTray)

# 4. Silence policy warnings and set the modern prefix behavior
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

# 5. Define the QML module with an explicit prefix
# Theme.qml is the palette every view imports. It has to be marked a singleton
# before qt_add_qml_module sees it, or the generated qmldir declares it as an
# ordinary type and "Theme.bgWindow" fails to resolve at load time.
set_source_files_properties(ui/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(VortexLauncher
    URI Vortex
    VERSION 1.0
    RESOURCE_PREFIX /
    IMPORTS
        QtQuick
        QtQuick.Controls
        QtQuick.Dialogs
        QtQuick.Effects
        QtQuick.Shapes
        QtQuick.Layouts
        QtMultimedia
        QtWebEngine
        QtWebView
    QML_FILES
        ui/Theme.qml
        ui/main.qml
        ui/GameDetails.qml
        ui/FirstRunWizard.qml
        ui/SettingsWindow.qml
        ui/TileMenu.qml
        ui/VortexScrollBar.qml
        ui/SearchField.qml
        ui/BrowsePage.qml
        ui/BrowseRail.qml
        ui/BrowseDetails.qml
        ui/FrostedHero.qml
        ui/BannerGlass.qml
        ui/LoadingBar.qml
        ui/LoadingGamepad.qml
        ui/Swirling.qml
        ui/HeartIcon.qml
        ui/HeartBoxIcon.qml
        ui/FolderIcon.qml
        ui/ComicBurst.qml
        ui/CoverGlow.qml
        ui/CoverImage.qml
        ui/WheelScroller.qml
        ui/RoundedCorners.qml
        ui/TrailerPlayer.qml
        ui/Ripple.qml
        ui/YouTubePlayer.qml
        ui/SteamLogin.qml
        ui/EpicLogin.qml
        ui/ImpactStage.qml
        ui/LightSweep.qml
        ui/InstallSweep.qml
        ui/InstallPicker.qml
        ui/DetailsFormat.js
        ui/DetailsSectionTitle.qml
        ui/DetailsMedia.qml
        ui/DetailsPadFocus.qml
        ui/PadGlyph.qml
        ui/PadHint.qml
        ui/PadHintBar.qml
        ui/GlossPanel.qml
        ui/GlassChip.qml
        ui/AboutSection.qml
        ui/FactsSection.qml
        ui/TrailerStrip.qml
        ui/ScreenshotStrip.qml
        ui/ReviewsSection.qml
        ui/ScreenshotLightbox.qml
        ui/TrailerLightbox.qml
        ui/LaunchToast.qml
        ui/SessionAssignPrompt.qml
    RESOURCES
        ui/assets/steam.png
        ui/assets/local.png
        ui/assets/ea.png
        ui/assets/riot.png
        ui/assets/epic.png
        ui/assets/switch.png
        ui/assets/thumb_up.png
        ui/assets/thumb_down.png
        ui/assets/arrow_left.png
        ui/assets/arrow_right.png
        ui/assets/close.png
        ui/assets/trash.png
        ui/assets/trash_open.png
        ui/assets/play.png
        ui/assets/play_hover.png
        ui/assets/quit.png
        ui/assets/quit_hover.png
        ui/assets/settings_roll.png
        ui/assets/launch_cat.png
        # A / B / X / Y face buttons, rendered by tools/make_pad_buttons.py.
        ui/assets/pad_a.png
        ui/assets/pad_b.png
        ui/assets/pad_x.png
        ui/assets/pad_y.png
        # The page YouTubePlayer.qml plays in, served by TrailerPlaylistServer.
        ui/youtube_player.html
)

# 6. Link everything
target_link_libraries(VortexLauncher PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::QuickDialogs2
    # MultiEffect, for the frosted details-page banner in FrostedHero.qml.
    Qt6::QuickEffects
    # RadialGradient behind each Steam review card in BrowseDetails.qml.
    Qt6::QuickShapes
    Qt6::QuickLayouts
    # Steam trailers on the details page (TrailerPlayer.qml).
    Qt6::Multimedia
    # The Steam sign-in page (SteamLogin.qml).
    Qt6::WebEngineQuick
    # YouTube trailers for games Steam has none for (YouTubePlayer.qml), on
    # Edge's WebView2 -- see main_ui.cpp.
    Qt6::WebView
    Qt6::WebViewQuick
)

# The settings panel shows this as Qt.application.version (see main_ui.cpp).
# Taken from project() so there is one number to bump in this file; the
# installer reads the same value (scripts/package_release.ps1).
target_compile_definitions(VortexLauncher PRIVATE VORTEX_VERSION="${PROJECT_VERSION}")

if(MSVC)
    # /utf-8 makes MSVC read these sources as UTF-8 instead of the system code
    # page. No string literal here is non-ASCII, so this changes no behaviour on
    # its own -- it keeps the toolchain consistent with the UTF-8 manifest above
    # and silences C4819 on the box-drawing characters in the comment banners.
    target_compile_options(VortexLauncher PRIVATE /EHsc /utf-8)
    target_compile_options(VortexCLI PRIVATE /EHsc /utf-8)
    target_compile_options(VortexTray PRIVATE /EHsc /utf-8)

    # The release runtime to match release Qt (see VORTEX_DEBUG_WITH_RELEASE_QT).
    if(VORTEX_DEBUG_WITH_RELEASE_QT)
        set_property(TARGET VortexLauncher PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
    endif()
endif()

# The launcher runs the analytics scripts from "analytics/" next to the executable
# (see app_paths.h — all runtime data resolves against the exe directory), so keep
# that copy in sync with the sources on every build.
# This is a target rather than a POST_BUILD step because POST_BUILD only runs
# when VortexLauncher relinks, so an edit to a .py file alone never reached the
# build tree. A custom target with no outputs runs on every build, and
# VortexLauncher depends on it so building only that target still syncs.
# Only scripts and templates are copied (see cmake/SyncAnalytics.cmake). The
# database, model files, recommendations, .env and token cache beside the exe
# are the user's runtime state, and a stale copy left in the source folder by a
# test run must never overwrite them. Files removed from the source are not
# deleted from the build tree.
# The destination is spelled out instead of $<TARGET_FILE_DIR:VortexLauncher>:
# under cmake_minimum_required(3.16) that expression would make this target
# depend on VortexLauncher, which is a cycle.
add_custom_target(sync_analytics ALL
    COMMAND "${CMAKE_COMMAND}"
            "-DSRC=${CMAKE_CURRENT_SOURCE_DIR}/analytics"
            "-DDST=${CMAKE_CURRENT_BINARY_DIR}/analytics"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/SyncAnalytics.cmake"
    COMMENT "Syncing analytics scripts next to VortexLauncher"
    VERBATIM
)
add_dependencies(VortexLauncher sync_analytics)

# Legendary (tools/legendary/: legendary.exe, its GPLv3 LICENSE and the
# VERSION.txt it was pinned with), next to the launcher where
# legendary_runner.cpp looks for it. A target for the same reason as
# sync_analytics. Missing from the source tree is not an error: Epic games
# still list and launch through the Epic Games Launcher without it.
add_custom_target(sync_legendary ALL
    COMMAND "${CMAKE_COMMAND}"
            "-DSRC=${CMAKE_CURRENT_SOURCE_DIR}/tools/legendary"
            "-DDST=${CMAKE_CURRENT_BINARY_DIR}/tools/legendary"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/SyncLegendary.cmake"
    COMMENT "Syncing Legendary next to VortexLauncher"
    VERBATIM
)
add_dependencies(VortexLauncher sync_legendary)

# Epic sign-in tests (tests/epic_signin_test.cpp): the Legendary runner's code
# parsing, launcher-session detection, clipboard watch and sign-in paths, run
# against the real legendary.exe. Off by default; configure with
# -DVORTEX_BUILD_TESTS=ON and run VortexEpicTest.exe from the build folder.
option(VORTEX_BUILD_TESTS "Build VortexEpicTest" OFF)
if(VORTEX_BUILD_TESTS)
    add_executable(VortexEpicTest
        tests/epic_signin_test.cpp
        ui/legendary_runner.cpp
        ui/legendary_runner.h
        source/app_paths.cpp
        source/epic_manager.cpp
        source/json_text.cpp
        source/secrets.cpp
        source/vortex_log.cpp
        ${VORTEX_MANIFEST}
    )
    target_include_directories(VortexEpicTest PRIVATE ui)
    target_link_libraries(VortexEpicTest PRIVATE Qt6::Core Qt6::Gui)
    if(MSVC)
        target_compile_options(VortexEpicTest PRIVATE /EHsc /utf-8)
        if(VORTEX_DEBUG_WITH_RELEASE_QT)
            set_property(TARGET VortexEpicTest PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
        endif()
    endif()
    add_dependencies(VortexEpicTest sync_legendary)
endif()

if(WIN32)
    target_link_libraries(VortexLauncher PRIVATE winhttp)
    target_link_libraries(VortexCLI PRIVATE winhttp)
    # The engine sources reach the network, the tray never does: delay-loaded,
    # winhttp.dll is never mapped into it.
    target_link_libraries(VortexTray PRIVATE winhttp delayimp)
    if(MSVC)
        target_link_options(VortexTray PRIVATE /DELAYLOAD:winhttp.dll)
    endif()

    # Locate windeployqt next to the Qt installation we actually configured
    # against; QTDIR is only a fallback since it is rarely set.
    get_target_property(VORTEX_QMAKE_EXECUTABLE Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(VORTEX_QT_BIN_DIR "${VORTEX_QMAKE_EXECUTABLE}" DIRECTORY)

    find_program(WINDEPLOYQT_EXECUTABLE
        NAMES windeployqt
        HINTS "${VORTEX_QT_BIN_DIR}" "$ENV{QTDIR}/bin"
    )

    if(VORTEX_DEPLOY_QT AND WINDEPLOYQT_EXECUTABLE)
        # Without this the exe cannot start: the Qt DLLs it links do not exist
        # beside the binary. A Debug build takes the release ones unless
        # VORTEX_DEBUG_WITH_RELEASE_QT is off, when it links the "d"-suffixed
        # Qt6Cored.dll and friends.
        if(VORTEX_DEBUG_WITH_RELEASE_QT)
            set(VORTEX_DEPLOY_CONFIG --release)
        else()
            set(VORTEX_DEPLOY_CONFIG "$<IF:$<CONFIG:Debug>,--debug,--release>")
        endif()
        add_custom_command(TARGET VortexLauncher POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                "${VORTEX_DEPLOY_CONFIG}"
                --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/ui"
                --no-translations
                # Copies msvcp140.dll / vcruntime140*.dll beside the binary so a
                # packaged Release build starts on a machine that has never had
                # the VC++ redistributable installed. Harmless for Debug, where
                # the debug CRT it copies is already unshippable -- only the
                # Release package is ever handed to anyone else.
                --compiler-runtime
                "$<TARGET_FILE:VortexLauncher>"
            COMMENT "Deploying Qt runtime files for VortexLauncher"
            VERBATIM
        )
    elseif(VORTEX_DEPLOY_QT)
        message(WARNING "windeployqt not found; VortexLauncher.exe will not start "
                        "unless the Qt bin directory is on PATH.")
    endif()
endif()
