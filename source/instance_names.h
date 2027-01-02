#pragma once

// The names Vortex's processes find each other by: the launcher, VortexTray.exe,
// VortexUpdater.exe and the installer (installer/vortex.iss spells its own).
//
// A build configured with -DVORTEX_TEST_NAME=<name> gets a set of its own, so a
// test copy can be updated, closed and killed beside the real Vortex without
// the two mistaking each other for themselves.
#ifdef VORTEX_TEST_NAME
#define VORTEX_WIDEN_(s) L##s
#define VORTEX_WIDEN(s) VORTEX_WIDEN_(s)
#define VORTEX_NAMED(base) base L"." VORTEX_WIDEN(VORTEX_TEST_NAME)
#else
#define VORTEX_NAMED(base) base
#endif

// Held for as long as each is running.
#define VORTEX_LAUNCHER_MUTEX VORTEX_NAMED(L"Local\\Vortex.Launcher")
#define VORTEX_TRAY_MUTEX     VORTEX_NAMED(L"Local\\Vortex.Tray")
#define VORTEX_UPDATER_MUTEX  VORTEX_NAMED(L"Local\\Vortex.Updater")
#define VORTEX_SETUP_MUTEX    VORTEX_NAMED(L"Local\\Vortex.Setup")
// Held by whoever has the one live GameWatcher.
#define VORTEX_WATCHER_MUTEX  VORTEX_NAMED(L"Local\\Vortex.Watcher")
// Round each read and write of the files the launcher and the tray share.
#define VORTEX_STATS_MUTEX    VORTEX_NAMED(L"Local\\Vortex.StatsFile")
#define VORTEX_SESSIONS_MUTEX VORTEX_NAMED(L"Local\\Vortex.Sessions")

// Asks the tray to do a last sweep and leave.
#define VORTEX_HAND_OVER_MESSAGE VORTEX_NAMED(L"Vortex.Tray.HandOver")
#define VORTEX_TRAY_CLASS     VORTEX_NAMED(L"VortexTrayWindow")
#define VORTEX_TRAY_TITLE     L"Vortex Tray"
#define VORTEX_UPDATER_CLASS  VORTEX_NAMED(L"VortexUpdaterWindow")
