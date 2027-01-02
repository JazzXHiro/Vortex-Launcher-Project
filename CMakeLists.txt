cmake_minimum_required(VERSION 3.16)
project(Vortex VERSION 1.6.3 LANGUAGES C CXX)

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

# A build to test updating with: its own mutexes, windows and folders
# (source/instance_names.h), so it runs beside the real Vortex, and an update
# feed and key taken from the environment (ui/update_manager.cpp). Never set for
# a release: package_release.ps1 refuses one.
set(VORTEX_TEST_NAME "" CACHE STRING "Name of an isolated test build; empty for the real one")
# What that build calls itself, so one source tree gives an old and a new one.
set(VORTEX_TEST_VERSION "" CACHE STRING "Version an isolated test build reports")
set(VORTEX_APP_VERSION "${PROJECT_VERSION}")
if(VORTEX_TEST_NAME)
    add_compile_definitions(VORTEX_TEST_NAME="${VORTEX_TEST_NAME}")
    if(VORTEX_TEST_VERSION)
        set(VORTEX_APP_VERSION "${VORTEX_TEST_VERSION}")
    endif()
endif()

# 2b. libchdr (third_party/libchdr): reads .chd disc images, and its miniz the
# raw-deflate blocks of a .cso, so a compressed PSP image's PARAM.SFO can be
# read (see playstation_common.h). Trimmed to decoding only, and built once
# as one unit (unity.c) for all three executables instead of once per exe
# like VORTEX_ENGINE_SOURCES. It is the only C in the project, so the C flags
# below are its own: optimised in every config, since a Debug build has no
# reason to step through zstd. /Zl leaves the C runtime out of its objects:
# in Debug the launcher links the release runtime and the CLI and tray the
# debug one, and each pulls its own in. C is enabled in project() above: enabled
# here, after find_package(Qt6), it leaves Qt's imported tools without a Debug
# location ("IMPORTED_LOCATION not set ... configuration Debug").
if(MSVC)
    set(CMAKE_C_FLAGS_DEBUG "/O2 /Zi")
    set(CMAKE_C_FLAGS_RELWITHDEBINFO "/O2 /Zi /DNDEBUG")
    set(CMAKE_C_FLAGS_RELEASE "/O2 /DNDEBUG")
endif()
add_library(vortex_chd STATIC third_party/libchdr/unity.c)
target_include_directories(vortex_chd PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libchdr/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libchdr/deps/lzma-26.02/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libchdr/deps/miniz-3.1.2")
# Only header sectors are read, so no ECC, subcode or CRC check is needed.
# The same three are defined for every user of chd.h (PUBLIC), so the headers
# agree with how the library was built.
target_compile_definitions(vortex_chd
    PUBLIC WANT_RAW_DATA_SECTOR=0 WANT_SUBCODE=0 VERIFY_BLOCK_CRC=0
           MINIZ_NO_ARCHIVE_APIS MINIZ_NO_DEFLATE_APIS MINIZ_NO_STDIO MINIZ_NO_TIME
    PRIVATE _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    target_compile_options(vortex_chd PRIVATE /W0 /Zl)
    set_property(TARGET vortex_chd PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
endif()

set(VORTEX_ENGINE_SOURCES
    source/app_paths.cpp
    source/atari2600_emulators.cpp
    source/atari5200_emulators.cpp
    source/atari7800_emulators.cpp
    source/atarijaguar_emulators.cpp
    source/genesis_emulators.cpp
    source/saturn_emulators.cpp
    source/dreamcast_emulators.cpp
    source/philips_cdi_emulators.cpp
    source/sega_disc.cpp
    source/dolphin_common.cpp
    source/ds_emulators.cpp
    source/ea_manager.cpp
    source/emulator_common.cpp
    source/epic_manager.cpp
    source/game_manager.cpp
    source/gameboy_emulators.cpp
    source/gamecube_emulators.cpp
    source/idle_tracker.cpp
    source/igdb_manager.cpp
    source/json_text.cpp
    source/mesen.cpp
    source/metadata_manager.cpp
    source/n3ds_emulator.cpp
    source/n64_emulators.cpp
    source/nes_emulators.cpp
    source/playstation_common.cpp
    source/preference_manager.cpp
    source/ps1_emulators.cpp
    source/ps2_emulators.cpp
    source/ps3_emulator.cpp
    source/ps4_emulator.cpp
    source/psp_emulators.cpp
    source/retroarch.cpp
    source/riot_manager.cpp
    source/rom_uninstall.cpp
    source/secrets.cpp
    source/seven_zip.cpp
    source/snes_emulators.cpp
    source/stats_manager.cpp
    source/switch_emulators.cpp
    source/steam_client_internal.cpp
    source/steam_manager.cpp
    source/steamgriddb_manager.cpp
    source/vita_emulator.cpp
    source/vortex_log.cpp
    source/wii_emulators.cpp
    source/wiiu_emulators.cpp
    source/xbox_emulator.cpp
    source/xbox360_emulator.cpp
    source/xdvdfs.cpp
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
    # The "change image" button: which image a press shows, and what it keeps.
    ui/art_swap.cpp
    ui/art_swap.h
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
    # The Library tab's filter panel: rows, sizes, dates added, metadata.
    ui/vortex_bridge_library.cpp
    ui/library_facts.cpp
    ui/library_facts.h
    ui/library_query.cpp
    ui/library_query.h
    # The profile page: its figures, and which Steam apps are not games.
    ui/vortex_bridge_profile.cpp
    ui/profile_stats.cpp
    ui/profile_stats.h
    # Updates to Vortex itself: what a release says, and fetching one.
    ui/update_feed.cpp
    ui/update_feed.h
    ui/update_key.h
    ui/update_manager.cpp
    ui/update_manager.h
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

# 3d. What installs an update once the launcher has closed: runs the installer
# and draws its progress. No Qt, which is among the files it replaces, and the
# C runtime linked in, since it runs from a folder of its own where the DLLs
# beside the launcher are not found; see source/updater_main.cpp.
add_executable(VortexUpdater WIN32
    source/updater_main.cpp
    source/updater.rc
    source/app_paths.cpp
    ${VORTEX_MANIFEST}
)
set_target_properties(VortexUpdater PROPERTIES
    AUTOMOC OFF
    AUTOUIC OFF
    AUTORCC OFF
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
)
target_include_directories(VortexUpdater PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/schibsted-grotesk")
add_dependencies(VortexLauncher VortexUpdater)

# 4. Silence policy warnings and set the modern prefix behavior
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

# 5. Define the QML module with an explicit prefix
# Theme.qml is the palette every view imports. It has to be marked a singleton
# before qt_add_qml_module sees it, or the generated qmldir declares it as an
# ordinary type and "Theme.bgWindow" fails to resolve at load time.
set_source_files_properties(ui/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(ui/ClassicTheme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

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
        ui/AiBlockedPage.qml
        ui/TileMenu.qml
        ui/VortexScrollBar.qml
        ui/FilterPanel.qml
        ui/LibraryFilter.qml
        ui/SortMenu.qml
        ui/SideMenu.qml
        ui/RailHeader.qml
        ui/SegmentedPicker.qml
        ui/LineIcon.qml
        ui/RoundButton.qml
        ui/PillButton.qml
        ui/PillSwitch.qml
        ui/SwitchTrack.qml
        ui/TextLink.qml
        ui/HintLabel.qml
        ui/HoverFill.qml
        ui/Swirling.qml
        ui/FolderIcon.qml
        ui/SearchField.qml
        ui/BrowsePage.qml
        ui/BrowseRail.qml
        ui/BrowseDetails.qml
        ui/ClassicGameDetails.qml
        ui/ClassicBrowseDetails.qml
        ui/ClassicDetailsPadFocus.qml
        ui/ClassicReviewsSection.qml
        ui/ClassicDetailsSectionTitle.qml
        ui/ClassicFactsSection.qml
        ui/ClassicAboutSection.qml
        ui/ClassicStickyTitle.qml
        ui/ClassicActionButton.qml
        ui/ClassicActionRow.qml
        ui/ClassicPlayButton.qml
        ui/ClassicStat.qml
        ui/ClassicStats.qml
        ui/ClassicIconButton.qml
        ui/ClassicInfoRow.qml
        ui/ClassicChoiceChip.qml
        ui/ClassicTextLink.qml
        ui/ClassicCloseButton.qml
        ui/ClassicDock.qml
        ui/FrostedHero.qml
        ui/TrailerStrip.qml
        ui/FinishedToggle.qml
        ui/GlossPanel.qml
        ui/GlassChip.qml
        ui/ScreenshotStrip.qml
        ui/ClassicTheme.qml
        ui/BannerGlass.qml
        ui/ImpactStage.qml
        ui/GameHero.qml
        ui/BarTitle.qml
        ui/ActionPill.qml
        ui/CardOverflowButton.qml
        ui/ArtSwapButton.qml
        ui/ArtSwapSpot.qml
        ui/LoadingBar.qml
        ui/LoadingGamepad.qml
        ui/HeartIcon.qml
        ui/HeartBoxIcon.qml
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
        ui/DetailsPanel.qml
        ui/DetailsColumns.qml
        ui/AboutSection.qml
        ui/FactsSection.qml
        ui/MediaGrid.qml
        ui/ReviewsSection.qml
        ui/ScreenshotLightbox.qml
        ui/TrailerLightbox.qml
        ui/LaunchToast.qml
        ui/UpdateToast.qml
        ui/UpdatePrompt.qml
        ui/UpdateBar.qml
        ui/SessionAssignPrompt.qml
        ui/ProfilePage.qml
        ui/ProfileWindow.qml
        ui/ProfileSilhouette.qml
        ui/ActivityChart.qml
        ui/AdjustPicture.qml
        ui/FittedPicture.qml
        ui/PictureFit.js
    RESOURCES
        ui/assets/steam.png
        ui/assets/filter.png
        ui/assets/local.png
        ui/assets/ea.png
        ui/assets/riot.png
        ui/assets/epic.png
        ui/assets/switch.png
        ui/assets/3ds.png
        ui/assets/ds.png
        ui/assets/ps2.png
        ui/assets/thumb_up.png
        ui/assets/thumb_down.png
        ui/assets/arrow_left.png
        ui/assets/arrow_right.png
        ui/assets/close.png
        ui/assets/shuffle.png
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
        # The interface font, loaded in main_ui.cpp.
        third_party/schibsted-grotesk/SchibstedGrotesk.ttf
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
    # MultiEffect, for the details-page banner in GameHero.qml.
    Qt6::QuickEffects
    # The line icons, LineIcon.qml.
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
# The engine sources read compressed disc images (see 2b).
target_link_libraries(VortexLauncher PRIVATE vortex_chd)
target_link_libraries(VortexCLI PRIVATE vortex_chd)
target_link_libraries(VortexTray PRIVATE vortex_chd)
# Windows' own SQLite: atari2600_emulators.cpp reads Stella's settings with it.
if(WIN32)
    target_link_libraries(VortexLauncher PRIVATE winsqlite3)
    target_link_libraries(VortexCLI PRIVATE winsqlite3)
    target_link_libraries(VortexTray PRIVATE winsqlite3)
endif()

# The settings panel shows this as Qt.application.version (see main_ui.cpp).
# Taken from project() so there is one number to bump in this file; the
# installer reads the same value (scripts/package_release.ps1).
target_compile_definitions(VortexLauncher PRIVATE VORTEX_VERSION="${VORTEX_APP_VERSION}")

if(MSVC)
    # /utf-8 makes MSVC read these sources as UTF-8 instead of the system code
    # page. No string literal here is non-ASCII, so this changes no behaviour on
    # its own -- it keeps the toolchain consistent with the UTF-8 manifest above
    # and silences C4819 on the box-drawing characters in the comment banners.
    # /bigobj: vortex_bridge.cpp and the compiled SettingsWindow.qml outgrow
    # the 65,536 sections an object file holds by default under RelWithDebInfo
    # (C1128).
    target_compile_options(VortexLauncher PRIVATE /EHsc /utf-8 /bigobj)
    target_compile_options(VortexCLI PRIVATE /EHsc /utf-8)
    target_compile_options(VortexTray PRIVATE /EHsc /utf-8)
    target_compile_options(VortexUpdater PRIVATE /EHsc /utf-8)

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
option(VORTEX_BUILD_TESTS "Build VortexEpicTest, VortexRomUninstallTest, VortexLibraryQueryTest, VortexArtSwapTest, VortexProfileStatsTest, VortexIdleTrackerTest and VortexUpdateTest" OFF)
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

    # Uninstalling emulated games (tests/rom_uninstall_test.cpp), on made-up
    # games in a temporary folder. Run VortexRomUninstallTest.exe; with
    # --plan <installed_games.txt> it prints what each game would lose.
    add_executable(VortexRomUninstallTest
        tests/rom_uninstall_test.cpp
        ${VORTEX_ENGINE_SOURCES}
        ${VORTEX_MANIFEST}
    )
    set_target_properties(VortexRomUninstallTest PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_link_libraries(VortexRomUninstallTest PRIVATE vortex_chd)
    if(WIN32)
        target_link_libraries(VortexRomUninstallTest PRIVATE winsqlite3 winhttp)
    endif()
    if(MSVC)
        target_compile_options(VortexRomUninstallTest PRIVATE /EHsc /utf-8)
    endif()

    # The Library tab's sorting, filtering, dates added and sizes
    # (tests/library_query_test.cpp), on made-up games in a temporary folder.
    add_executable(VortexLibraryQueryTest
        tests/library_query_test.cpp
        ui/library_facts.cpp
        ui/library_facts.h
        ui/library_query.cpp
        ui/library_query.h
        ${VORTEX_MANIFEST}
    )
    target_include_directories(VortexLibraryQueryTest PRIVATE ui)
    target_link_libraries(VortexLibraryQueryTest PRIVATE Qt6::Core)
    if(MSVC)
        target_compile_options(VortexLibraryQueryTest PRIVATE /EHsc /utf-8)
        if(VORTEX_DEBUG_WITH_RELEASE_QT)
            set_property(TARGET VortexLibraryQueryTest PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
        endif()
    endif()

    # The profile page's figures (tests/profile_stats_test.cpp), on made-up
    # sessions and saved answers from Steam's store.
    add_executable(VortexProfileStatsTest
        tests/profile_stats_test.cpp
        ui/profile_stats.cpp
        ui/profile_stats.h
        source/stats_manager.cpp
        source/app_paths.cpp
        ${VORTEX_MANIFEST}
    )
    target_include_directories(VortexProfileStatsTest PRIVATE ui source)
    target_link_libraries(VortexProfileStatsTest PRIVATE Qt6::Core)
    if(MSVC)
        target_compile_options(VortexProfileStatsTest PRIVATE /EHsc /utf-8)
        if(VORTEX_DEBUG_WITH_RELEASE_QT)
            set_property(TARGET VortexProfileStatsTest PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
        endif()
    endif()

    # What counts as idle in a play session (tests/idle_tracker_test.cpp), on
    # made-up clocks and a made-up controller. It includes idle_tracker.cpp.
    add_executable(VortexIdleTrackerTest
        tests/idle_tracker_test.cpp
        source/secrets.cpp
        source/vortex_log.cpp
        source/app_paths.cpp
        ${VORTEX_MANIFEST}
    )
    set_target_properties(VortexIdleTrackerTest PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(VortexIdleTrackerTest PRIVATE source)
    if(MSVC)
        target_compile_options(VortexIdleTrackerTest PRIVATE /EHsc /utf-8)
    endif()

    # The "change image" button's rules (tests/art_swap_test.cpp), on made-up
    # images in a temporary folder.
    add_executable(VortexArtSwapTest
        tests/art_swap_test.cpp
        ui/art_swap.cpp
        ui/art_swap.h
        ${VORTEX_ENGINE_SOURCES}
        ${VORTEX_MANIFEST}
    )
    target_include_directories(VortexArtSwapTest PRIVATE ui)
    target_link_libraries(VortexArtSwapTest PRIVATE Qt6::Core Qt6::Gui vortex_chd)
    if(WIN32)
        target_link_libraries(VortexArtSwapTest PRIVATE winsqlite3 winhttp)
    endif()
    if(MSVC)
        target_compile_options(VortexArtSwapTest PRIVATE /EHsc /utf-8)
        if(VORTEX_DEBUG_WITH_RELEASE_QT)
            set_property(TARGET VortexArtSwapTest PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
        endif()
    endif()

    # Checking for, fetching and verifying an update (tests/update_test.cpp),
    # against a server in the test that can be made to fail every way one does.
    add_executable(VortexUpdateTest
        tests/update_test.cpp
        ui/update_feed.cpp
        ui/update_feed.h
        ui/update_manager.cpp
        ui/update_manager.h
        source/vortex_log.cpp
        source/secrets.cpp
        source/app_paths.cpp
        ${VORTEX_MANIFEST}
    )
    target_include_directories(VortexUpdateTest PRIVATE ui source)
    target_link_libraries(VortexUpdateTest PRIVATE Qt6::Core Qt6::Network)
    if(WIN32)
        target_link_libraries(VortexUpdateTest PRIVATE bcrypt)
    endif()
    if(MSVC)
        target_compile_options(VortexUpdateTest PRIVATE /EHsc /utf-8)
        if(VORTEX_DEBUG_WITH_RELEASE_QT)
            set_property(TARGET VortexUpdateTest PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
        endif()
    endif()
endif()

if(WIN32)
    target_link_libraries(VortexLauncher PRIVATE winhttp bcrypt)
    target_link_libraries(VortexUpdater PRIVATE bcrypt comctl32 d2d1 dwmapi dwrite ole32 shell32 user32 advapi32)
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
